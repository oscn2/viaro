#include "pack.h"
#include <algorithm>
#include <zlib.h>
namespace viaro {
static uint32_t crcOf(std::string_view d) {
  uLong c = 0;
  for (size_t i = 0; i < d.size(); i += 1u << 30) {  // zlib takes 32-bit lengths
    auto part = d.substr(i, 1u << 30); c = ::crc32(c, reinterpret_cast<Bytef const*>(part.data()), uInt(part.size()));
  }
  return uint32_t(c);
}
template <class T> static std::string_view asBytes(T const* p, size_t n = 1) { return {reinterpret_cast<char const*>(p), n * sizeof(T)}; }

std::string deflate(std::string_view raw) {
  uLongf n = ::compressBound(uLong(raw.size())); std::string out(n + 4, '\0');
  uint32_t len = uint32_t(raw.size()); std::memcpy(out.data(), &len, 4);
  if (::compress2(reinterpret_cast<Bytef*>(out.data() + 4), &n, reinterpret_cast<Bytef const*>(raw.data()), uLong(raw.size()), 5) != Z_OK) throw Error("compress failed");
  out.resize(n + 4); return out;
}
std::string inflate(std::string_view p) {
  Reader r(p); uint32_t len = r.raw<uint32_t>();
  if (len > (64u << 20)) throw Error("damaged block");
  std::string out(len, '\0'); uLongf n = len;
  if (::uncompress(reinterpret_cast<Bytef*>(out.data()), &n, r.p, uLong(r.end - r.p)) != Z_OK || n != len) throw Error("damaged block");
  return out;
}

PackWriter::PackWriter(std::string const& path) : m_path(path), m_f(path) { m_f.append(std::string(sizeof(PackHeader), '\0')); }
void PackWriter::addTile(uint64_t key, std::string_view c) {
  uint64_t off = m_f.append(c);
  std::lock_guard l(m_m); m_tiles.push_back({key, off, uint32_t(c.size()), crcOf(c)});
}
void PackWriter::addSection(std::string const& name, std::string_view d) {
  PackSection s{}; if (name.size() > 7) throw Error("section name too long");
  std::memcpy(s.name, name.data(), name.size()); s.size = d.size(); s.crc = crcOf(d); m_f.append(std::string(size_t(-int64_t(m_f.size()) & 7), '\0')); s.offset = m_f.append(d);  // aligned: read in place
  std::lock_guard l(m_m); m_sections.push_back(s);
}
std::string_view PackWriter::saved(MappedFile const& f, std::string const& name) const { for (auto const& s : m_sections) if (name == s.name) return f.view(s.offset, s.size); throw Error("section missing"); }
void PackWriter::finish() {
  std::sort(m_tiles.begin(), m_tiles.end(), [](auto& a, auto& b) { return a.key < b.key; });
  addSection("tiledir", asBytes(m_tiles.data(), m_tiles.size()));
  auto table = asBytes(m_sections.data(), m_sections.size());
  PackHeader h{}; std::memcpy(h.magic, kPackMagic, 8);
  h.version = kPackVersion; h.sections = uint32_t(m_sections.size()); h.tableCrc = crcOf(table); h.tableOffset = m_f.append(table);
  h.fileSize = m_f.size(); h.headerCrc = crcOf(asBytes(&h).substr(0, offsetof(PackHeader, headerCrc)));
  m_f.sync();  // data first, header last: an interrupted write is never a valid file
  m_f.writeAt(0, asBytes(&h)); m_f.sync();
}

Pack::Pack(std::string const& path) : m_f(path) {
  auto hv = m_f.view(0, sizeof(PackHeader)); PackHeader h; std::memcpy(&h, hv.data(), sizeof h);
  if (std::memcmp(h.magic, kPackMagic, 8) != 0) throw Error("not a region file");
  if (h.headerCrc != crcOf(hv.substr(0, offsetof(PackHeader, headerCrc)))) throw Error("damaged region file");
  if (h.version != kPackVersion) throw Error("region file has another version");
  if (h.fileSize != m_f.size()) throw Error("region file is incomplete");
  auto t = m_f.view(h.tableOffset, uint64_t(h.sections) * sizeof(PackSection));
  if (crcOf(t) != h.tableCrc) throw Error("damaged region file");
  Reader r(t);
  for (uint32_t i = 0; i < h.sections; ++i) { auto s = r.raw<PackSection>(); s.name[7] = 0; m_f.view(s.offset, s.size); m_s[s.name] = s; }
  auto d = m_s.find("tiledir"); if (d == m_s.end()) throw Error("region file has no tiles");
  m_dir = m_f.view(d->second.offset, d->second.size); m_f.soon(m_dir);
  if (crcOf(m_dir) != d->second.crc) throw Error("damaged region file");
  m_count = m_dir.size() / sizeof(TileEntry);
}
TileEntry Pack::entry(size_t i) const { TileEntry e; std::memcpy(&e, m_dir.data() + i * sizeof e, sizeof e); return e; }
void Pack::verify() const { for (auto const& [n, s] : m_s) if (crcOf(m_f.view(s.offset, s.size)) != s.crc) throw Error("damaged region file: " + n); }
std::string_view Pack::section(std::string const& n) const { auto i = m_s.find(n); return i == m_s.end() ? std::string_view{} : m_f.view(i->second.offset, i->second.size); }
bool Pack::has(int z, uint32_t x, uint32_t y) const {
  uint64_t const key = tileKey(z, x, y); size_t lo = 0, hi = m_count;
  while (lo < hi) { size_t m = (lo + hi) / 2; if (entry(m).key < key) lo = m + 1; else hi = m; }
  return lo < m_count && entry(lo).key == key;
}
std::vector<std::pair<uint32_t, uint32_t>> Pack::tilesAt(int z) const {
  size_t lo = 0, hi = m_count; while (lo < hi) { size_t m = (lo + hi) / 2; if (entry(m).key < tileKey(z, 0, 0)) lo = m + 1; else hi = m; }
  std::vector<std::pair<uint32_t, uint32_t>> v; for (; lo < m_count; ++lo) { uint64_t const k = entry(lo).key; if (int(k >> 56) != z) break; v.push_back({uint32_t(k >> 28 & 0xfffffff), uint32_t(k & 0xfffffff)}); } return v;
}
bool Pack::tile(int z, uint32_t x, uint32_t y, std::string& out) const {
  uint64_t const key = tileKey(z, x, y); size_t lo = 0, hi = m_count;
  while (lo < hi) { size_t m = (lo + hi) / 2; if (entry(m).key < key) lo = m + 1; else hi = m; }
  if (lo == m_count) return false;
  auto e = entry(lo); if (e.key != key) return false;
  auto d = m_f.view(e.offset, e.size); m_f.soon(d);
  if (crcOf(d) != e.crc) throw Error("damaged tile");
  out = inflate(d); return true;
}
}  // namespace viaro
