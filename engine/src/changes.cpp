#include "changes.h"
#include <zlib.h>
#include <algorithm>
#include <charconv>

namespace viaro::pbf {

struct ChangeState {
  Changes::Item item{}; int kind = -1; bool gone = false, root = false, end = false; std::string tags, parts; uint64_t tagCount = 0, partCount = 0;
  std::vector<std::pair<std::string_view, std::string_view>> attrs; std::string text;
};

namespace {
std::string_view attr(ChangeState const& s, std::string_view k) { for (auto const& [a, b] : s.attrs) if (a == k) return b; return {}; }
int64_t number(std::string_view t) { int64_t v = 0; auto [p, e] = std::from_chars(t.data(), t.data() + t.size(), v); if (e != std::errc() || p != t.data() + t.size()) throw Error("damaged change file"); return v; }
// Exact: the raw data holds the same whole numbers.
int32_t degrees(std::string_view t) {
  bool const minus = !t.empty() && t[0] == '-'; if (minus) t.remove_prefix(1);
  int64_t v = 0; int after = -1;
  for (char c : t) { if (c == '.') { if (after >= 0) throw Error("damaged change file"); after = 0; } else if (c >= '0' && c <= '9') { if (after >= 7) continue; v = v * 10 + (c - '0'); if (after >= 0) ++after; if (v > 4'000'000'000) throw Error("damaged change file"); } else throw Error("damaged change file"); }
  if (t.empty()) throw Error("damaged change file");
  for (int i = std::max(after, 0); i < 7; ++i) v *= 10;
  if (v > 1'800'000'000) throw Error("damaged change file");
  return int32_t(minus ? -v : v);
}
void utf8(std::string& o, uint32_t c) {
  if (c < 0x80) o += char(c); else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
  else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
  else { o += char(0xF0 | (c >> 18 & 7)); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
}
void text(std::string& o, std::string_view t) {
  for (size_t i = 0; i < t.size(); ++i) {
    if (t[i] != '&') { o += t[i]; continue; }
    size_t const e = t.find(';', i); if (e == t.npos || e - i > 10) throw Error("damaged change file");
    auto n = t.substr(i + 1, e - i - 1); i = e;
    if (n == "amp") o += '&'; else if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\'';
    else if (n.size() > 1 && n[0] == '#') { n.remove_prefix(1); int base = 10; if (n[0] == 'x') { base = 16; n.remove_prefix(1); } uint32_t c = 0; auto [p, x] = std::from_chars(n.data(), n.data() + n.size(), c, base); if (x != std::errc() || p != n.data() + n.size() || !c || c > 0x10FFFF) throw Error("damaged change file"); utf8(o, c); }
    else throw Error("damaged change file");
  }
}
// The end of a tag; a > inside quotes does not count.
size_t closing(std::string const& b, size_t i) { char q = 0; for (; i < b.size(); ++i) { char const c = b[i]; if (q) { if (c == q) q = 0; } else if (c == '"' || c == '\'') q = c; else if (c == '>') return i; } return b.npos; }
void put(std::string& o, std::string_view t, std::string& scratch) { scratch.clear(); text(scratch, t); putVarint(o, scratch.size()); o += scratch; }
}  // namespace

// One tag without its brackets.
void Changes::parse(std::string_view t, ChangeState& s) {
  if (t.empty() || t[0] == '?' || t[0] == '!') return;
  bool const close = t[0] == '/'; if (close) t.remove_prefix(1);
  bool alone = !close && t.back() == '/'; if (alone) t.remove_suffix(1);
  size_t p = t.find_first_of(" \t\r\n"); auto name = t.substr(0, p); s.attrs.clear();
  while (p != t.npos && (p = t.find_first_not_of(" \t\r\n", p)) != t.npos) {
    size_t const q = t.find('=', p); if (q == t.npos || q + 1 >= t.size() || (t[q + 1] != '"' && t[q + 1] != '\'')) throw Error("damaged change file");
    size_t const e = t.find(t[q + 1], q + 2); if (e == t.npos) throw Error("damaged change file");
    s.attrs.push_back({t.substr(p, q - p), t.substr(q + 2, e - q - 2)}); p = e + 1;
  }
  int const kind = name == "node" ? 0 : name == "way" ? 1 : name == "relation" ? 2 : -1;
  if (name == "osmChange") { if (close) s.end = true; else { s.root = true; s.end = alone; } }
  else if (name == "delete") s.gone = !close && !alone;
  else if (name == "create" || name == "modify") s.gone = false;
  else if (kind >= 0) {
    if (!close) { s.kind = kind; s.item = {number(attr(s, "id")), 0, 0, 0, s.gone}; s.tags.clear(); s.parts.clear(); s.tagCount = s.partCount = 0; if (kind == 0 && !s.gone) { s.item.lat = degrees(attr(s, "lat")); s.item.lon = degrees(attr(s, "lon")); } }
    if (close || alone) {
      if (s.kind != kind) throw Error("damaged change file");
      if (!s.gone && (s.tagCount || s.partCount)) { s.item.data = m_data.size() + 1; putVarint(m_data, s.tagCount); m_data += s.tags; putVarint(m_data, s.partCount); m_data += s.parts; }
      m_all[kind].push_back(s.item); s.kind = -1;
    }
  } else if (s.kind < 0 || close) return;
  else if (name == "tag") { put(s.tags, attr(s, "k"), s.text); put(s.tags, attr(s, "v"), s.text); ++s.tagCount; }
  else if (name == "nd" && s.kind == 1) { putVarint(s.parts, zigzag(number(attr(s, "ref")))); ++s.partCount; }
  else if (name == "member" && s.kind == 2) { auto y = attr(s, "type"); putVarint(s.parts, zigzag(number(attr(s, "ref")))); putVarint(s.parts, y == "node" ? 0 : y == "way" ? 1 : 2); put(s.parts, attr(s, "role"), s.text); ++s.partCount; }
}

void Changes::read(std::string const& path) {
  MappedFile f(path, true); auto d = f.view(0, f.size()); z_stream z{};
  if (inflateInit2(&z, 15 + 16) != Z_OK) throw Error("out of memory");
  struct End { z_stream& z; ~End() { inflateEnd(&z); } } guard{z};
  z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(d.data())); z.avail_in = uInt(d.size());
  std::string buf; size_t from = 0; ChangeState s; int r = Z_OK;
  while (r != Z_STREAM_END) {
    buf.erase(0, from); from = 0; size_t const had = buf.size(); if (had > (16u << 20)) throw Error("damaged change file");
    buf.resize(had + (1u << 18)); z.next_out = reinterpret_cast<Bytef*>(buf.data() + had); z.avail_out = 1u << 18;
    r = inflate(&z, Z_NO_FLUSH); if (r != Z_OK && r != Z_STREAM_END) throw Error("damaged change file");  // also a download cut short
    buf.resize(buf.size() - z.avail_out);
    for (;;) { size_t const a = buf.find('<', from); if (a == buf.npos) { from = buf.size(); break; } size_t const b = closing(buf, a); if (b == buf.npos) { from = a; break; } parse(std::string_view(buf).substr(a + 1, b - a - 1), s); from = b + 1; }
    if (r == Z_STREAM_END && z.avail_in) { if (inflateReset(&z) != Z_OK) throw Error("damaged change file"); r = Z_OK; }  // several gzip parts in one file
  }
  if (!s.root || !s.end || s.kind >= 0) throw Error("damaged change file");
}

void Changes::finish() {
  for (auto& l : m_all) {
    std::stable_sort(l.begin(), l.end(), [](auto const& a, auto const& b) { return a.id < b.id; });
    size_t n = 0; for (size_t i = 0; i < l.size(); ++i) if (i + 1 == l.size() || l[i + 1].id != l[i].id) l[n++] = l[i];  // the last one counts
    l.resize(n); l.shrink_to_fit();
  }
}

}  // namespace viaro::pbf
