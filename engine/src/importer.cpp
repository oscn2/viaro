#include "importer.h"
#include "cameras.h"
#include "platforms.h"
#include "coast.h"
#include "geom.h"
#include "pack.h"
#include "roads.h"
#include "schema.h"
#include "search.h"
#include "zones.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <tuple>
#include <unistd.h>
#include <unordered_map>

// Stages: 1 node positions -> file, 2 relations, 3 ways + areas -> tile records in bucket files,
// 4 each bucket is sorted in memory and written as finished tiles. RAM is bounded by one bucket per thread.
namespace viaro {
namespace {
constexpr size_t kBuckets = 128, kFlush = 96 << 10;
int extentBits(int z) { return z == 14 ? 13 : 12; }

struct RecordHead { uint64_t key; int64_t rank; uint64_t id; uint32_t size; uint8_t layer, geom; uint16_t part; };

class Buckets {
public:
  explicit Buckets(std::string const& dir) {
    for (size_t i = 0; i < kBuckets; ++i) { paths.push_back(dir + "/b" + std::to_string(i)); files.push_back(std::make_unique<AppendFile>(paths.back())); }
  }
  static size_t of(int z, uint32_t x, uint32_t y) {  // neighbours stay together, so clipping output is local
    int s = std::max(0, z - 11); uint64_t h = (uint64_t(z - s) << 50 ^ uint64_t(x >> s) << 25 ^ (y >> s)) * 0x9E3779B97F4A7C15ull;
    return size_t(h >> 57);
  }
  std::vector<std::string> paths; std::vector<std::unique_ptr<AppendFile>> files;
};

class TileSink {
public:
  explicit TileSink(Buckets& b) : m_b(b), m_buf(kBuckets) {}
  uint64_t records = 0;

  void point(Feature const& f, uint64_t id, Pt p) {
    for (int z = f.minZoom; z <= f.maxZoom; ++z) {
      int const eb = extentBits(z), sh = kWorldBits - z - eb; int32_t x = p.x >> sh, y = p.y >> sh;
      m_geom.clear(); putVarint(m_geom, 9); putVarint(m_geom, zigzag(x & ((1 << eb) - 1))); putVarint(m_geom, zigzag(y & ((1 << eb) - 1)));
      emit(f, z, uint32_t(x >> eb), uint32_t(y >> eb), 1, id);
    }
  }
  void line(Feature const& f, uint64_t id, Line const& w) {
    Line g, s; std::vector<Line> parts;
    for (int z = f.minZoom; z <= f.maxZoom; ++z) {
      scale(w, z, g); if (g.size() < 2) continue;
      Box b = bounds(g);
      if (z < 14 && f.layer != Layer::Road && std::max(b.x1 - b.x0, b.y1 - b.y0) < 12) continue;
      simplify(g, z == 14 ? 1.0 : 4.0, s);
      eachTile(bounds(s), z, [&](uint32_t tx, uint32_t ty, Box const& tb) {
        parts.clear(); clipLine(s, tb, parts); if (parts.empty()) return;
        begin(z, tx, ty); for (auto const& p : parts) path(p, false);
        emit(f, z, tx, ty, 2, id);
      });
    }
  }
  void area(Feature const& f, uint64_t id, std::vector<Polygon> const& polys) {
    Line g; std::vector<Polygon> sp;
    for (int z = f.minZoom; z <= f.maxZoom; ++z) {
      double const minArea = z == 14 ? 8 : z == 13 && f.layer == Layer::Building ? 2 * 220 : 2 * 200;
      sp.clear(); Box all{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
      auto ring = [&](Line const& in, Line& out) {
        scale(in, z, g); if (g.size() < 4 || std::abs(ringArea2(g)) < minArea) return false;
        simplifyRing(g, z == 14 ? 1.0 : 5.0, out); return out.size() >= 4 && ringArea2(out) != 0;
      };
      for (auto const& p : polys) {
        Polygon q; if (!ring(p.outer, q.outer)) continue;
        for (auto const& h : p.inner) { Line l; if (ring(h, l)) q.inner.push_back(std::move(l)); }
        Box b = bounds(q.outer); all = {std::min(all.x0, b.x0), std::min(all.y0, b.y0), std::max(all.x1, b.x1), std::max(all.y1, b.y1)};
        sp.push_back(std::move(q));
      }
      if (sp.empty()) continue;
      // Cut into columns first: a big lake is not walked once for every tile.
      int const eb = extentBits(z), n = 1 << eb, buf = n >> 6;
      Line t;
      for (int32_t tx = std::max(0, (all.x0 - buf) >> eb); tx <= std::min((1 << z) - 1, (all.x1 + buf) >> eb); ++tx) {
        std::vector<Polygon> col; Box cb{(tx << eb) - buf, INT32_MIN / 2, (tx << eb) + n + buf, INT32_MAX / 2}; int32_t y0 = INT32_MAX, y1 = INT32_MIN;
        cut(sp, cb, col, t); for (auto& c : col) { Box b = bounds(c.outer); y0 = std::min(y0, b.y0); y1 = std::max(y1, b.y1); }
        if (col.empty()) continue;
        for (int32_t ty = std::max(0, (y0 - buf) >> eb); ty <= std::min((1 << z) - 1, (y1 + buf) >> eb); ++ty) {
          std::vector<Polygon> cell; cut(col, {cb.x0, (ty << eb) - buf, cb.x1, (ty << eb) + n + buf}, cell, t);
          if (cell.empty()) continue;
          begin(z, uint32_t(tx), uint32_t(ty));
          for (auto& c : cell) { orient(c.outer, true); path(c.outer, true); for (auto& h : c.inner) { orient(h, false); path(h, true); } }
          emit(f, z, uint32_t(tx), uint32_t(ty), 3, id);
        }
      }
    }
  }
  void cell(Feature const& f, uint64_t id, int z, uint32_t tx, uint32_t ty, std::vector<Line>& rings) {
    begin(z, tx, ty); for (auto& r : rings) { orient(r, true); path(r, true); } emit(f, z, tx, ty, 3, id);
  }
  void flushAll() { for (size_t i = 0; i < kBuckets; ++i) flush(i); }

  static void scale(Line const& w, int z, Line& g) {
    int const sh = kWorldBits - z - extentBits(z), half = sh ? 1 << (sh - 1) : 0; g.clear();
    for (Pt p : w) { Pt q{(p.x + half) >> sh, (p.y + half) >> sh}; if (g.empty() || !(g.back() == q)) g.push_back(q); }
  }
private:
  static void simplifyRing(Line const& r, double tol, Line& out) {
    // Split at the point farthest from the start, otherwise a ring collapses to its closing point.
    size_t far = 0; double best = -1;
    for (size_t i = 0; i < r.size(); ++i) { double dx = double(r[i].x) - r[0].x, dy = double(r[i].y) - r[0].y, d = dx * dx + dy * dy; if (d > best) { best = d; far = i; } }
    Line a(r.begin(), r.begin() + long(far) + 1), b(r.begin() + long(far), r.end()), sb;
    simplify(a, tol, out); simplify(b, tol, sb); out.insert(out.end(), sb.begin() + 1, sb.end());
  }
  static void cut(std::vector<Polygon> const& in, Box const& b, std::vector<Polygon>& out, Line& t) {
    for (auto const& p : in) {
      clipRing(p.outer, b, t); if (t.size() < 4 || ringArea2(t) == 0) continue;
      Polygon q; q.outer = t;
      for (auto const& h : p.inner) { clipRing(h, b, t); if (t.size() >= 4 && ringArea2(t) != 0) q.inner.push_back(t); }
      out.push_back(std::move(q));
    }
  }
  static void orient(Line& r, bool outer) { if ((ringArea2(r) > 0) != outer) std::reverse(r.begin(), r.end()); }
  template <class Fn> static void eachTile(Box const& b, int z, Fn&& fn) {
    int const eb = extentBits(z), n = 1 << eb, buf = n >> 6;
    for (int32_t tx = std::max(0, (b.x0 - buf) >> eb); tx <= std::min((1 << z) - 1, (b.x1 + buf) >> eb); ++tx)
      for (int32_t ty = std::max(0, (b.y0 - buf) >> eb); ty <= std::min((1 << z) - 1, (b.y1 + buf) >> eb); ++ty)
        fn(uint32_t(tx), uint32_t(ty), Box{(tx << eb) - buf, (ty << eb) - buf, (tx << eb) + n + buf, (ty << eb) + n + buf});
  }
  void begin(int z, uint32_t tx, uint32_t ty) { m_geom.clear(); m_cur = {int32_t(tx) << extentBits(z), int32_t(ty) << extentBits(z)}; }
  void path(Line const& l, bool ring) {
    size_t const n = l.size() - (ring ? 1 : 0);
    auto d = [&](Pt p) { putVarint(m_geom, zigzag(p.x - m_cur.x)); putVarint(m_geom, zigzag(p.y - m_cur.y)); m_cur = p; };
    putVarint(m_geom, 9); d(l[0]); putVarint(m_geom, (n - 1) << 3 | 2);
    for (size_t i = 1; i < n; ++i) d(l[i]);
    if (ring) putVarint(m_geom, 15);
  }
  void emit(Feature const& f, int z, uint32_t tx, uint32_t ty, uint8_t type, uint64_t id) {
    m_rec.clear();
    size_t n = 0; for (auto const& p : f.props) n += z >= p.minZoom;
    putVarint(m_rec, n);
    for (auto const& p : f.props) if (z >= p.minZoom) {
      putVarint(m_rec, uint64_t(p.key) << 1 | p.isInt);
      if (p.isInt) putVarint(m_rec, zigzag(p.num)); else { putVarint(m_rec, p.str.size()); m_rec += p.str; }
    }
    m_rec += m_geom;
    RecordHead h{tileKey(z, tx, ty), f.rank, id, uint32_t(m_rec.size()), uint8_t(f.layer), type, 0};
    size_t b = Buckets::of(z, tx, ty); auto& o = m_buf[b];
    o.append(reinterpret_cast<char const*>(&h), sizeof h); o += m_rec; ++records;
    if (o.size() > kFlush) flush(b);
  }
  void flush(size_t b) { if (!m_buf[b].empty()) { m_b.files[b]->append(m_buf[b]); m_buf[b].clear(); } }

  Buckets& m_b; std::vector<std::string> m_buf; std::string m_geom, m_rec; Pt m_cur{};
};

struct NodeVisitor : pbf::Visitor {
  NodeStore::ChunkWriter chunk; TileSink sink; std::vector<Feature> fs; uint64_t count = 0; std::vector<Camera> cams; std::vector<Platform> plats;
  RoadBuilder& roads; RoadBuilder* paths = nullptr; SearchBuilder& search; unsigned worker;
  NodeVisitor(Buckets& b, RoadBuilder& r, SearchBuilder& s, unsigned w) : sink(b), roads(r), search(s), worker(w) {}
  void node(pbf::Node const& n) override {
    roads.node(n, worker); if (paths) paths->node(n, worker);
    Pt p = project(n.lat, n.lon); chunk.add(n.id, p); ++count;
    if (n.tags.items.empty()) return;
    if (n.tags.get("highway") == "speed_camera") cams.push_back({p.x, p.y, cameraLimit(n.tags.get("maxspeed"))});
    addPlatforms(n.tags, p, plats);
    if (!interesting(n.tags)) return;
    search.point(n.tags, p, true, worker);
    fs.clear(); nodeFeatures(n.tags, fs); for (auto const& f : fs) sink.point(f, uint64_t(n.id), p);
  }
};

struct AreaRelation { int64_t id; std::vector<std::pair<std::string, std::string>> tags; std::vector<Feature> fill, label; std::vector<std::pair<int64_t, bool>> ways; bool zone = false; };  // bool: inner

struct RelationVisitor : pbf::Visitor {
  RoadBuilder* roads = nullptr; unsigned worker = 0;
  std::vector<AreaRelation> areas; std::vector<std::pair<int64_t, int>> borders; uint64_t count = 0;
  void relation(pbf::Relation const& r) override {
    ++count; roads->relation(r, worker); auto type = r.tags.get("type");
    if (type == "boundary" && r.tags.get("boundary") == "administrative") {
      auto l = r.tags.get("admin_level"); int level = l.size() == 1 ? l[0] - '0' : 99;
      if (level == 2 || level == 4) for (auto const& m : r.members) if (m.type == 1) borders.push_back({m.id, level});
    }
    if (ZoneBuilder::wanted(r.tags)) { AreaRelation a{r.id, {}, {}, {}, {}, true}; for (auto const& t : r.tags.items) a.tags.push_back({std::string(t.key), std::string(t.value)}); for (auto const& m : r.members) if (m.type == 1) a.ways.push_back({m.id, m.role == "inner"}); areas.push_back(std::move(a)); return; }
    if (type != "multipolygon") return;
    AreaRelation a{r.id, {}, {}, {}, {}}; areaFeatures(r.tags, a.fill); areaLabelFeatures(r.tags, a.label);
    if (a.fill.empty() && a.label.empty() && !isPlatform(r.tags)) return;
    for (auto const& t : r.tags.items) a.tags.push_back({std::string(t.key), std::string(t.value)});
    for (auto const& m : r.members) if (m.type == 1) a.ways.push_back({m.id, m.role == "inner"});
    areas.push_back(std::move(a));
  }
};

Pt labelPoint(Line const& r) {  // centroid; for odd shapes where it lies outside, a corner
  double a = 0, cx = 0, cy = 0;
  for (size_t i = 1; i < r.size(); ++i) {
    double x0 = double(r[i - 1].x) - r[0].x, y0 = double(r[i - 1].y) - r[0].y, x1 = double(r[i].x) - r[0].x, y1 = double(r[i].y) - r[0].y, c = x0 * y1 - x1 * y0;
    a += c; cx += (x0 + x1) * c; cy += (y0 + y1) * c;
  }
  if (a == 0) return r[0];
  Pt p{int32_t(r[0].x + cx / (3 * a)), int32_t(r[0].y + cy / (3 * a))};
  return inside(p, r) ? p : r[0];
}

struct Saved { int64_t id; uint64_t offset; uint32_t count; };

struct WayVisitor : pbf::Visitor {
  TileSink sink; NodeStore::Cursor nodes; std::vector<int64_t> const& wanted; std::unordered_map<int64_t, int> const& borders;
  ZoneBuilder* zones = nullptr; AppendFile& saveFile; std::vector<Saved> saved; std::vector<Feature> fs; Line line; uint64_t count = 0; std::vector<Line> coast; std::vector<Platform> plats; std::vector<Pt> stairs; std::vector<std::pair<std::vector<Platform>, Line>> areas;
  RoadBuilder& roads; RoadBuilder* paths = nullptr; SearchBuilder& search; unsigned worker;
  WayVisitor(Buckets& b, NodeStore const& n, std::vector<int64_t> const& w, std::unordered_map<int64_t, int> const& bo, AppendFile& s, RoadBuilder& r, SearchBuilder& se, unsigned wi)
    : sink(b), nodes(n), wanted(w), borders(bo), saveFile(s), roads(r), search(se), worker(wi) {}
  void way(pbf::Way const& w) override {
    ++count; roads.way(w, worker); if (paths) paths->way(w, worker);
    bool const member = std::binary_search(wanted.begin(), wanted.end(), w.id), use = interesting(w.tags), platform = isPlatform(w.tags), up = isStairs(w.tags), zone = zones && ZoneBuilder::wanted(w.tags); auto border = borders.find(w.id);
    if (!member && !use && !platform && !up && !zone && border == borders.end()) return;
    line.clear();
    for (int64_t r : w.refs) { Pt p; if (nodes.find(r, p) && (line.empty() || !(line.back() == p))) line.push_back(p); }
    if (line.size() < 2) return;
    uint64_t const id = uint64_t(w.id);
    if (member) saved.push_back({w.id, saveFile.append({reinterpret_cast<char const*>(line.data()), line.size() * sizeof(Pt)}), uint32_t(line.size())});
    if (border != borders.end()) sink.line(boundaryFeature(border->second), id, line);
    if (zone && w.refs.front() == w.refs.back() && line.size() >= 4) zones->add(w.tags, {{line, {}}});
    if (up) { stairs.push_back(line.front()); stairs.push_back(line.back()); }
    if (platform) { if (w.refs.front() == w.refs.back() && line.size() >= 4) { std::vector<Platform> x; addPlatforms(w.tags, labelPoint(line), x); if (!x.empty()) areas.push_back({std::move(x), line}); } else addPlatforms(w.tags, line[line.size() / 2], plats); }
    if (!use) return;
    if (w.tags.get("natural") == "coastline") coast.push_back(line);
    bool const closed = w.refs.front() == w.refs.back() && line.size() >= 4;
    search.line(w.tags, line, worker);
    fs.clear(); lineFeatures(w.tags, closed, fs); for (auto const& f : fs) sink.line(f, id, line);
    if (closed && isArea(w.tags)) {
      fs.clear(); areaFeatures(w.tags, fs);
      if (!fs.empty()) { std::vector<Polygon> p{{line, {}}}; for (auto const& f : fs) sink.area(f, id, p); }
      search.point(w.tags, labelPoint(line), false, worker);
      fs.clear(); areaLabelFeatures(w.tags, fs);
      if (!fs.empty()) { Pt c = labelPoint(line); for (auto const& f : fs) sink.point(f, id, c); }
    }
  }
};

// ---- finished tiles (Mapbox Vector Tile 2.1) ----
void pbBytes(std::string& o, uint32_t f, std::string_view d) { putVarint(o, f << 3 | 2); putVarint(o, d.size()); o += d; }

std::string buildTile(int z, std::vector<std::pair<RecordHead, std::string_view>>::const_iterator b, std::vector<std::pair<RecordHead, std::string_view>>::const_iterator e) {
  std::string tile;
  while (b != e) {
    auto le = b; while (le != e && le->first.layer == b->first.layer) ++le;
    std::string layer, keys, vals, feat, tags; pbBytes(layer, 1, kLayerNames[b->first.layer]);
    std::unordered_map<int, uint32_t> kid; std::unordered_map<std::string, uint32_t> vid;
    for (; b != le; ++b) {
      Reader r(b->second); tags.clear();
      for (uint64_t n = r.varint(); n--;) {
        uint64_t k = r.varint(); std::string v;
        if (k & 1) { putVarint(v, 6 << 3); putVarint(v, r.varint()); } else pbBytes(v, 1, r.lenBytes());
        auto [ki, kn] = kid.try_emplace(int(k >> 1), uint32_t(kid.size())); if (kn) pbBytes(keys, 3, kKeyNames[k >> 1]);
        auto [vi, vn] = vid.try_emplace(v, uint32_t(vid.size())); if (vn) pbBytes(vals, 4, v);
        putVarint(tags, ki->second); putVarint(tags, vi->second);
      }
      feat.clear(); putVarint(feat, 1 << 3); putVarint(feat, b->first.id);
      if (!tags.empty()) pbBytes(feat, 2, tags);
      putVarint(feat, 3 << 3); putVarint(feat, b->first.geom); pbBytes(feat, 4, {reinterpret_cast<char const*>(r.p), size_t(r.end - r.p)});
      pbBytes(layer, 2, feat);
    }
    layer += keys; layer += vals; putVarint(layer, 5 << 3); putVarint(layer, uint64_t(1) << extentBits(z)); putVarint(layer, 15 << 3); putVarint(layer, 2);
    pbBytes(tile, 3, layer);
  }
  return tile;
}

uint64_t drawCoast(std::vector<Line> const& coast, Buckets& buckets, unsigned th) {
  constexpr int kFrom = 8; std::atomic<uint64_t> n{0};
  parallelFor(15 - kFrom, std::min(th, 4u), [&](size_t i, unsigned) {
    int const z = 14 - int(i), eb = extentBits(z); TileSink sink(buckets); std::vector<Line> scaled(coast.size()); for (size_t k = 0; k < coast.size(); ++k) TileSink::scale(coast[k], z, scaled[k]);
    std::erase_if(scaled, [](Line const& l) { return l.size() < 2; });
    for (auto& t : coastTiles(scaled, eb, 1 << eb >> 6, z == 14 ? 1.0 : 4.0, 3)) {
      int32_t const n = 1 << eb, b = n >> 6, x0 = (int32_t(t.x) << eb) - b, y0 = (int32_t(t.y) << eb) - b; std::vector<Line> full{{{x0, y0}, {x0 + n + 2 * b, y0}, {x0 + n + 2 * b, y0 + n + 2 * b}, {x0, y0 + n + 2 * b}, {x0, y0}}};
      Feature land(Layer::Land, z), sea(Layer::Ocean, z), island(Layer::Land, z); auto const c = t.shore ? "shore" : "open"; land.add(Key::Class, c); sea.add(Key::Class, c); island.add(Key::Class, "shore_island"); island.rank = 1;
      if (t.shore || !t.sea) sink.cell(land, 1, z, t.x, t.y, full);
      if (!t.shore && t.sea) sink.cell(sea, 2, z, t.x, t.y, full);
      if (!t.water.empty()) sink.cell(sea, 2, z, t.x, t.y, t.water);
      if (!t.islands.empty()) sink.cell(island, 3, z, t.x, t.y, t.islands);
    }
    sink.flushAll(); n += sink.records;
  });
  return n;
}

// Each bucket is sorted in memory and written as finished tiles.
template <class Report> void writeTiles(Buckets& buckets, PackWriter& pack, unsigned th, ImportStats& st, Report&& report) {
  {
    std::atomic<uint64_t> tiles{0}, big{0}; std::atomic<size_t> done{0};
    parallelFor(kBuckets, th, [&](size_t i, unsigned) {
      {
        MappedFile f(buckets.paths[i], true); Reader r(f.data(), f.size()); std::vector<std::pair<RecordHead, std::string_view>> recs;
        while (r.more()) { auto h = r.raw<RecordHead>(); recs.push_back({h, r.bytes(h.size)}); }
        std::sort(recs.begin(), recs.end(), [](auto const& a, auto const& b) {
          auto t = [](RecordHead const& h) { return std::tuple(h.key, h.layer, h.rank, h.id); };
          auto x = t(a.first), y = t(b.first); return x != y ? x < y : a.second < b.second;  // same input -> same file content
        });
        for (auto b = recs.cbegin(); b != recs.cend();) {
          auto e = b; while (e != recs.cend() && e->first.key == b->first.key) ++e;
          auto t = buildTile(int(b->first.key >> 56), b, e); uint64_t prev = big; while (t.size() > prev && !big.compare_exchange_weak(prev, t.size())) {}
          pack.addTile(b->first.key, deflate(t)); ++tiles; b = e;
        }
      }
      ::unlink(buckets.paths[i].c_str()); report(76 + 23.0 * double(++done) / kBuckets, "tiles");
    });
    pack.finish(); st.tiles = tiles; st.biggestTile = big;
  }
}

struct TempFiles {
  std::vector<std::string> paths; ~TempFiles() { for (auto const& p : paths) ::unlink(p.c_str()); }
};
}  // namespace

ImportStats importRegion(ImportOptions const& o) {
  unsigned const th = o.threads ? o.threads : std::max(1u, std::thread::hardware_concurrency());
  ImportStats st; TempFiles tmp; std::mutex progressLock; int last = -1;
  auto report = [&](double pct, char const* stage) {
    if (!o.progress) return;
    std::lock_guard l(progressLock); int p = std::max(last, int(pct)); if (p == last) return; last = p;
    if (!o.progress(p, stage)) throw Cancelled();
  };
  pbf::File in(o.input); pbf::Changes changes;
  if (!o.changes.empty()) { for (auto const& c : o.changes) { changes.read(c); report(0, "changes"); } changes.finish(); in.lay(changes, th); }
  std::string const nodePath = o.tempDir + "/nodes", wayPath = o.tempDir + "/ways", partPath = o.output + ".part";
  tmp.paths = {nodePath, wayPath, partPath};
  Buckets buckets(o.tempDir); tmp.paths.insert(tmp.paths.end(), buckets.paths.begin(), buckets.paths.end());

  RoadBuilder roads(o.tempDir, th); std::unique_ptr<RoadBuilder> paths; if (o.paths) paths = std::make_unique<RoadBuilder>(o.tempDir, th, true); auto searchPtr = std::make_unique<SearchBuilder>(o.tempDir, th); auto& search = *searchPtr;
  auto [n0, n1] = in.range(pbf::Kind::Nodes);
  ZoneBuilder zoneBuilder; std::vector<NodeStore::Chunk> chunks(n1 - n0); std::vector<Camera> cams; std::vector<Platform> plats; std::atomic<size_t> done{0};
  {
    AppendFile nf(nodePath); std::vector<std::unique_ptr<NodeVisitor>> v; for (unsigned i = 0; i < th; ++i) { v.push_back(std::make_unique<NodeVisitor>(buckets, roads, search, i)); v.back()->paths = paths.get(); }
    parallelFor(n1 - n0, th, [&, n0 = n0, n1 = n1](size_t i, unsigned w) { in.decode(n0 + i, *v[w]); chunks[i] = v[w]->chunk.finish(nf); report(30.0 * double(++done) / double(n1 - n0), "nodes"); });
    for (auto& x : v) { x->sink.flushAll(); st.nodes += x->count; st.records += x->sink.records; cams.insert(cams.end(), x->cams.begin(), x->cams.end()); plats.insert(plats.end(), x->plats.begin(), x->plats.end()); }
    std::sort(cams.begin(), cams.end(), [](auto& a, auto& b) { return std::tie(a.x, a.y, a.limit) < std::tie(b.x, b.y, b.limit); }); cams.insert(cams.begin(), Camera{0, 0, 0});
    st.tempBytes += nf.size();
  }
  NodeStore nodes(nodePath, std::move(chunks));

  std::vector<AreaRelation> areas; std::unordered_map<int64_t, int> borders; std::vector<int64_t> wanted;
  {
    auto [r0, r1] = in.range(pbf::Kind::Relations); std::vector<RelationVisitor> v(th); for (unsigned i = 0; i < th; ++i) { v[i].roads = &roads; v[i].worker = i; }
    parallelFor(r1 - r0, th, [&, r0 = r0](size_t i, unsigned w) { in.decode(r0 + i, v[w]); });
    for (auto& x : v) {
      st.relations += x.count; for (auto& a : x.areas) areas.push_back(std::move(a));
      for (auto [id, l] : x.borders) { auto [it, fresh] = borders.try_emplace(id, l); if (!fresh) it->second = std::min(it->second, l); }
    }
    for (auto const& a : areas) for (auto [id, _] : a.ways) wanted.push_back(id);
    std::sort(wanted.begin(), wanted.end()); wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
    report(32, "areas");
  }
  std::vector<Saved> saved; std::vector<Line> coast; std::vector<Pt> stairs;
  {
    auto [w0, w1] = in.range(pbf::Kind::Ways); AppendFile wf(wayPath); std::vector<std::unique_ptr<WayVisitor>> v; done = 0;
    for (unsigned i = 0; i < th; ++i) { v.push_back(std::make_unique<WayVisitor>(buckets, nodes, wanted, borders, wf, roads, search, i)); v.back()->paths = paths.get(); v.back()->zones = &zoneBuilder; }
    parallelFor(w1 - w0, th, [&, w0 = w0, w1 = w1](size_t i, unsigned w) { in.decode(w0 + i, *v[w]); report(32 + 33.0 * double(++done) / double(w1 - w0), "ways"); });
    for (auto& x : v) { x->sink.flushAll(); st.ways += x->count; st.records += x->sink.records; saved.insert(saved.end(), x->saved.begin(), x->saved.end()); for (auto& l : x->coast) coast.push_back(std::move(l)); plats.insert(plats.end(), x->plats.begin(), x->plats.end()); stairs.insert(stairs.end(), x->stairs.begin(), x->stairs.end()); }
    std::sort(stairs.begin(), stairs.end(), [](Pt a, Pt b) { return std::tie(a.x, a.y) < std::tie(b.x, b.y); });
    for (auto& x : v) for (auto& [p, ring] : x->areas) { Pt const q = wayUp(stairs, ring, {p[0].x, p[0].y}); for (auto& y : p) { y.x = q.x; y.y = q.y; plats.push_back(y); } }
    st.tempBytes += wf.size();
  }
  {
    std::sort(saved.begin(), saved.end(), [](auto& a, auto& b) { return a.id < b.id; });
    MappedFile wf(wayPath); std::vector<std::unique_ptr<TileSink>> sinks; for (unsigned i = 0; i < th; ++i) sinks.push_back(std::make_unique<TileSink>(buckets));
    done = 0; std::mutex platLock;
    parallelFor(areas.size(), th, [&](size_t i, unsigned w) {
      auto const& a = areas[i]; std::vector<Line> outer, inner;
      for (auto [id, isInner] : a.ways) {
        auto s = std::lower_bound(saved.begin(), saved.end(), id, [](Saved const& x, int64_t v) { return x.id < v; });
        if (s == saved.end() || s->id != id) continue;
        auto d = wf.view(s->offset, uint64_t(s->count) * sizeof(Pt)); Line l(s->count); std::memcpy(l.data(), d.data(), d.size());
        (isInner ? inner : outer).push_back(std::move(l));
      }
      auto polys = buildPolygons(assembleRings(std::move(outer)), assembleRings(std::move(inner)));
      uint64_t const id = uint64_t(a.id);
      if (a.zone) { if (!polys.empty()) { pbf::Tags tags; for (auto const& [k, x] : a.tags) tags.items.push_back({k, x}); zoneBuilder.add(tags, polys); } }
      else if (!polys.empty()) {
        for (auto const& f : a.fill) sinks[w]->area(f, id, polys);
        Pt c = labelPoint(polys[0].outer); pbf::Tags tags; for (auto const& [k, x] : a.tags) tags.items.push_back({k, x}); search.point(tags, c, false, w);
        if (isPlatform(tags)) { std::lock_guard l(platLock); addPlatforms(tags, wayUp(stairs, polys[0].outer, c), plats); }
        for (auto const& f : a.label) sinks[w]->point(f, id, c);
      }
      report(65 + 5.0 * double(++done) / double(areas.size()), "areas");
    });
    for (auto& s : sinks) { s->flushAll(); st.records += s->records; }
  }
  drop(stairs); drop(areas); drop(borders); drop(wanted); drop(saved);
  if (!coast.empty()) { st.records += drawCoast(coast, buckets, th); report(70, "coast"); drop(coast); }
  trimMemory();
  ::unlink(wayPath.c_str());
  PackWriter pack(partPath);
  // One after the other, each with the memory for itself.
  pack.addSection("zones", zoneBuilder.build()); pack.addSection("cams", {reinterpret_cast<char const*>(cams.data()), cams.size() * sizeof(Camera)});
  sortPlatforms(plats); pack.addSection("plat", {reinterpret_cast<char const*>(plats.data()), plats.size() * sizeof(Platform)}); drop(plats);
  report(70, "search"); search.build(pack); searchPtr.reset(); trimMemory(); report(71, "roads"); if (paths) { paths->build(nodes, pack, th); paths.reset(); trimMemory(); report(73, "roads"); } roads.build(nodes, pack, th); trimMemory(); report(76, "tiles");
  ::unlink(nodePath.c_str());
  for (auto& f : buckets.files) st.tempBytes += f->size();
  buckets.files.clear();
  writeTiles(buckets, pack, th, st, report);
  { Pack check(partPath); }  // never publish a file that cannot be opened
  if (std::rename(partPath.c_str(), o.output.c_str()) != 0) throw Error("cannot move the finished region file");
  st.bytes = MappedFile(o.output).size(); report(100, "done");
  return st;
}

ImportStats importWorld(ImportOptions const& o) {
  unsigned const th = o.threads ? o.threads : std::max(1u, std::thread::hardware_concurrency()); ImportStats st; TempFiles tmp; std::string const partPath = o.output + ".part"; Buckets buckets(o.tempDir); tmp.paths = buckets.paths; tmp.paths.push_back(partPath);
  { // kind|class|min zoom|name|German name|rank|lon lat lon lat;ring;ring
    MappedFile f(o.input); std::string_view all(reinterpret_cast<char const*>(f.data()), f.size()); TileSink sink(buckets); uint64_t id = 0;
    while (!all.empty()) {
      auto nl = all.find('\n'); auto line = all.substr(0, nl); all.remove_prefix(nl == all.npos ? all.size() : nl + 1); std::string_view c[7]; for (int i = 0; i < 7; ++i) { auto b = i < 6 ? line.find('|') : line.npos; c[i] = line.substr(0, b); line.remove_prefix(b == line.npos ? line.size() : b + 1); }
      std::vector<Line> parts(1); std::string const g(c[6]); char const* p = g.c_str(); while (*p) { if (*p == ';') { parts.emplace_back(); ++p; continue; } char* e; double lo = std::strtod(p, &e); if (e == p) throw Error("world file"); double la = std::strtod(e, &e); Pt q = project(la, lo); if (parts.back().empty() || !(parts.back().back() == q)) parts.back().push_back(q); p = e; while (*p == ' ') ++p; }
      Layer const l = c[0] == "ocean" ? Layer::Ocean : c[0] == "water" ? Layer::Water : c[0] == "landcover" ? Layer::Landcover : c[0] == "landuse" ? Layer::Landuse : c[0] == "waterway" ? Layer::Waterway : c[0] == "boundary" ? Layer::Boundary : c[0] == "road" ? Layer::Road : Layer::Place;
      Feature x(l, std::atoi(std::string(c[2]).c_str())); x.maxZoom = 7; int64_t const rank = std::atoll(std::string(c[5]).c_str()); ++id; x.add(Key::Class, c[1]);
      if (l == Layer::Place) { x.rank = -rank; x.add(Key::Name, c[3]).add(Key::NameDe, c[4]).add(Key::Pop, rank); for (auto& q : parts) for (Pt u : q) sink.point(x, id, u); }
      else if (l == Layer::Waterway || l == Layer::Boundary || l == Layer::Road) { if (l == Layer::Boundary) x.add(Key::Level, rank); for (auto& q : parts) if (q.size() > 1) sink.line(x, id, q); }
      else { if (l == Layer::Water) x.add(Key::Name, c[3]); std::vector<Line> out, in; for (size_t i = 0; i < parts.size(); ++i) (i ? in : out).push_back(std::move(parts[i])); sink.area(x, id, buildPolygons(std::move(out), std::move(in))); }
    }
    sink.flushAll(); st.records = sink.records;
  }
  for (auto& f : buckets.files) f->size(); buckets.files.clear(); PackWriter pack(partPath); writeTiles(buckets, pack, th, st, [](double, char const*) {});
  { Pack check(partPath); } if (std::rename(partPath.c_str(), o.output.c_str()) != 0) throw Error("cannot move the world file"); st.bytes = MappedFile(o.output).size(); return st;
}
}  // namespace viaro
