#include "pbf.h"
#include <zlib.h>

namespace viaro::pbf {

static constexpr uint64_t kMaxBlob = 64u << 20;

File::File(std::string const& path) : m_file(path, true) {
  uint64_t pos = 0;
  while (pos < m_file.size()) {
    auto lenBytes = m_file.view(pos, 4);
    uint32_t hlen = 0;
    for (char c : lenBytes) hlen = hlen << 8 | uint8_t(c);
    if (hlen > (64u << 10)) throw Error("not an OSM PBF file");
    Reader r(m_file.view(pos + 4, hlen));
    std::string_view type; uint64_t dataSize = 0; uint32_t f, w;
    while (r.field(f, w)) {
      if (f == 1 && w == 2) type = r.lenBytes();
      else if (f == 3 && w == 0) dataSize = r.varint();
      else r.skip(w);
    }
    if (dataSize > kMaxBlob) throw Error("PBF blob too large");
    pos += 4 + hlen;
    m_file.view(pos, dataSize);  // a truncated download fails here
    if (type == "OSMData") m_blobs.push_back({pos, uint32_t(dataSize)});
    else if (type == "OSMHeader") {
      std::string h = inflate({pos, uint32_t(dataSize)});
      Reader hr(h);
      while (hr.field(f, w)) {
        if (f == 4 && w == 2) {
          auto feat = hr.lenBytes();
          if (feat != "OsmSchema-V0.6" && feat != "DenseNodes")
            throw Error("unsupported PBF feature " + std::string(feat));
        } else hr.skip(w);
      }
    }
    pos += dataSize;
  }
  if (m_blobs.empty()) throw Error("PBF file has no data");
  auto lower = [&](size_t lo, int kind) {
    size_t hi = m_blobs.size();
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (firstKind(mid) < kind) lo = mid + 1; else hi = mid; }
    return lo;
  };
  m_ways = lower(0, 1);
  m_relations = lower(m_ways, 2);
}

// Neighbouring kinds can share a blob, so ranges overlap by one blob; visitors ignore other kinds.
std::pair<size_t, size_t> File::range(Kind k) const {
  auto before = [](size_t i) { return i ? i - 1 : 0; };
  switch (k) {
    case Kind::Nodes: return {0, m_ways};
    case Kind::Ways: return {before(m_ways), m_relations};
    case Kind::Relations: return {before(m_relations), m_blobs.size()};
  }
  return {};
}

std::string File::inflate(Blob const& b) const {
  Reader r(m_file.view(b.offset, b.size));
  uint32_t f, w; uint64_t rawSize = 0; std::string_view z, raw;
  while (r.field(f, w)) {
    if (f == 1 && w == 2) raw = r.lenBytes();
    else if (f == 2 && w == 0) rawSize = r.varint();
    else if (f == 3 && w == 2) z = r.lenBytes();
    else if (f >= 4 && f <= 7 && w == 2) throw Error("unsupported PBF compression");
    else r.skip(w);
  }
  if (!raw.empty()) return std::string(raw);
  if (rawSize > kMaxBlob) throw Error("PBF blob too large");
  std::string out(size_t(rawSize), '\0');
  uLongf n = uLongf(rawSize);
  if (::uncompress(reinterpret_cast<Bytef*>(out.data()), &n, reinterpret_cast<Bytef const*>(z.data()), uLong(z.size())) != Z_OK
      || n != rawSize) throw Error("damaged PBF blob");
  return out;
}

int File::firstKind(size_t blob) const {
  std::string d = inflate(m_blobs[blob]);
  Reader r(d); uint32_t f, w;
  while (r.field(f, w)) {
    if (f == 2 && w == 2) {
      Reader g(r.lenBytes());
      if (g.field(f, w)) return f <= 2 ? 0 : f == 3 ? 1 : 2;
    } else r.skip(w);
  }
  return 0;
}

namespace {
struct Block {
  std::vector<std::string_view> strings;
  int64_t gran = 100, latOff = 0, lonOff = 0;
  std::string_view str(uint64_t i) const { if (i >= strings.size()) throw Error("bad string index"); return strings[size_t(i)]; }
  double deg(int64_t v, int64_t off) const { return 1e-9 * double(off + gran * v); }
};

void readTags(Block const& b, std::string_view keys, std::string_view vals, Tags& out) {
  Reader k(keys), v(vals);
  while (k.more()) { auto a = b.str(k.varint()); out.items.push_back({a, b.str(v.varint())}); }
}

void dense(Block const& b, std::string_view d, Visitor& vis) {
  std::string_view ids, lats, lons, kv;
  Reader r(d); uint32_t f, w;
  while (r.field(f, w)) {
    if (w != 2) { r.skip(w); continue; }
    auto s = r.lenBytes();
    if (f == 1) ids = s; else if (f == 8) lats = s; else if (f == 9) lons = s; else if (f == 10) kv = s;
  }
  Reader i(ids), la(lats), lo(lons), t(kv);
  int64_t id = 0, lat = 0, lon = 0; Tags tags;
  while (i.more()) {
    id += i.svarint(); lat += la.svarint(); lon += lo.svarint();
    tags.items.clear();
    while (t.more()) {
      uint64_t k = t.varint();
      if (!k) break;
      auto ks = b.str(k); tags.items.push_back({ks, b.str(t.varint())});
    }
    vis.node({id, b.deg(lat, b.latOff), b.deg(lon, b.lonOff), tags});
  }
}

void plainNode(Block const& b, std::string_view d, Visitor& vis) {
  Reader r(d); uint32_t f, w; int64_t id = 0, lat = 0, lon = 0; std::string_view k, v; Tags tags;
  while (r.field(f, w)) {
    if (f == 1 && w == 0) id = r.svarint();
    else if (f == 2 && w == 2) k = r.lenBytes();
    else if (f == 3 && w == 2) v = r.lenBytes();
    else if (f == 8 && w == 0) lat = r.svarint();
    else if (f == 9 && w == 0) lon = r.svarint();
    else r.skip(w);
  }
  readTags(b, k, v, tags);
  vis.node({id, b.deg(lat, b.latOff), b.deg(lon, b.lonOff), tags});
}

struct Scratch { Tags tags; std::vector<int64_t> refs; std::vector<Member> members; };

void way(Block const& b, std::string_view d, Scratch& s, Visitor& vis) {
  Reader r(d); uint32_t f, w; int64_t id = 0; std::string_view k, v, refs;
  while (r.field(f, w)) {
    if (f == 1 && w == 0) id = int64_t(r.varint());
    else if (f == 2 && w == 2) k = r.lenBytes();
    else if (f == 3 && w == 2) v = r.lenBytes();
    else if (f == 8 && w == 2) refs = r.lenBytes();
    else r.skip(w);
  }
  s.tags.items.clear(); s.refs.clear();
  readTags(b, k, v, s.tags);
  Reader rr(refs); int64_t ref = 0;
  while (rr.more()) s.refs.push_back(ref += rr.svarint());
  vis.way({id, s.tags, s.refs});
}

void relation(Block const& b, std::string_view d, Scratch& s, Visitor& vis) {
  Reader r(d); uint32_t f, w; int64_t id = 0; std::string_view k, v, roles, mem, types;
  while (r.field(f, w)) {
    if (f == 1 && w == 0) id = int64_t(r.varint());
    else if (f == 2 && w == 2) k = r.lenBytes();
    else if (f == 3 && w == 2) v = r.lenBytes();
    else if (f == 8 && w == 2) roles = r.lenBytes();
    else if (f == 9 && w == 2) mem = r.lenBytes();
    else if (f == 10 && w == 2) types = r.lenBytes();
    else r.skip(w);
  }
  s.tags.items.clear(); s.members.clear();
  readTags(b, k, v, s.tags);
  Reader ro(roles), m(mem), t(types); int64_t ref = 0;
  while (m.more()) { ref += m.svarint(); int ty = int(t.varint()); s.members.push_back({ref, ty, b.str(ro.varint())}); }
  vis.relation({id, s.tags, s.members});
}
}  // namespace

void File::decode(size_t blob, Visitor& vis) const {
  std::string d = inflate(m_blobs.at(blob));
  Block b; std::vector<std::string_view> groups;
  Reader r(d); uint32_t f, w;
  while (r.field(f, w)) {
    if (f == 1 && w == 2) {
      Reader st(r.lenBytes());
      while (st.field(f, w)) { if (f == 1 && w == 2) b.strings.push_back(st.lenBytes()); else st.skip(w); }
    } else if (f == 2 && w == 2) groups.push_back(r.lenBytes());
    else if (f == 17 && w == 0) b.gran = int64_t(r.varint());
    else if (f == 19 && w == 0) b.latOff = int64_t(r.varint());
    else if (f == 20 && w == 0) b.lonOff = int64_t(r.varint());
    else r.skip(w);
  }
  Scratch s;
  for (auto g : groups) {
    Reader gr(g);
    while (gr.field(f, w)) {
      if (w != 2) { gr.skip(w); continue; }
      auto e = gr.lenBytes();
      if (f == 1) plainNode(b, e, vis);
      else if (f == 2) dense(b, e, vis);
      else if (f == 3) way(b, e, s, vis);
      else if (f == 4) relation(b, e, s, vis);
    }
  }
}

}  // namespace viaro::pbf
