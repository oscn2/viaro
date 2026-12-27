#include "tiles.h"
#include "geom.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
namespace viaro {
namespace {
void put(std::string& o, uint32_t f, std::string_view d) { putVarint(o, f << 3 | 2); putVarint(o, d.size()); o += d; }
struct LayerIn { std::string_view name; std::vector<std::string_view> features, keys, values; uint32_t extent = 4096; };
struct FeatureIn { uint64_t id = 0, type = 0; std::string_view tags, geom; };
template <class F> void fields(std::string_view d, F&& f) {
  Reader r(d);
  while (r.more()) { uint64_t t = r.varint(); if ((t & 7) == 2) f(uint32_t(t >> 3), 0, r.lenBytes()); else if ((t & 7) == 0) f(uint32_t(t >> 3), r.varint(), std::string_view()); else throw Error("damaged tile"); }
}
std::vector<LayerIn> layers(std::string_view tile) {
  std::vector<LayerIn> out;
  fields(tile, [&](uint32_t n, uint64_t, std::string_view d) { if (n != 3) return; LayerIn l; fields(d, [&](uint32_t k, uint64_t v, std::string_view x) { if (k == 1) l.name = x; else if (k == 2) l.features.push_back(x); else if (k == 3) l.keys.push_back(x); else if (k == 4) l.values.push_back(x); else if (k == 5) l.extent = uint32_t(v); }); out.push_back(std::move(l)); });
  return out;
}
FeatureIn feature(std::string_view d) { FeatureIn f; fields(d, [&](uint32_t k, uint64_t v, std::string_view x) { if (k == 1) f.id = v; else if (k == 2) f.tags = x; else if (k == 3) f.type = v; else if (k == 4) f.geom = x; }); return f; }
struct LayerOut { std::string features, keys, values; uint32_t extent = 4096; std::unordered_map<std::string, uint32_t> kid, vid; std::unordered_set<std::string> seen; };
std::string finish(std::vector<std::pair<std::string, LayerOut>>& all) {
  std::string tile;
  for (auto& [name, l] : all) if (!l.features.empty()) { std::string o; put(o, 1, name); o += l.features; o += l.keys; o += l.values; putVarint(o, 5 << 3); putVarint(o, l.extent); putVarint(o, 15 << 3); putVarint(o, 2); put(tile, 3, o); }
  return tile;
}
bool isShore(LayerIn const& l, FeatureIn const& f) { Reader r(f.tags); while (r.more()) { auto k = r.varint(), v = r.varint(); if (k < l.keys.size() && v < l.values.size() && l.keys[k] == "class" && l.values[v].find("shore") != std::string_view::npos) return true; } return false; }
}  // namespace

std::string mergeTiles(std::vector<std::string> const& tiles) {
  if (tiles.empty()) return {};
  if (tiles.size() == 1) return tiles[0];
  std::vector<std::pair<std::string, LayerOut>> all; std::vector<std::vector<LayerIn>> in; bool shore = false;
  for (auto const& t : tiles) { in.push_back(layers(t)); for (auto const& l : in.back()) if (l.name == "land") for (auto f : l.features) shore |= isShore(l, feature(f)); }
  for (auto const& t : in) for (auto const& l : t) {
    auto o = std::find_if(all.begin(), all.end(), [&](auto const& x) { return x.first == l.name; });
    if (o == all.end()) { all.push_back({std::string(l.name), {}}); o = all.end() - 1; o->second.extent = l.extent; }
    if (o->second.extent != l.extent) continue;
    LayerOut& q = o->second; std::vector<uint32_t> km, vm;
    for (auto k : l.keys) { auto [i, fresh] = q.kid.try_emplace(std::string(k), uint32_t(q.kid.size())); if (fresh) put(q.keys, 3, k); km.push_back(i->second); }
    for (auto v : l.values) { auto [i, fresh] = q.vid.try_emplace(std::string(v), uint32_t(q.vid.size())); if (fresh) put(q.values, 4, v); vm.push_back(i->second); }
    for (auto d : l.features) {
      auto f = feature(d); if (shore && (l.name == "land" || l.name == "ocean") && !isShore(l, f)) continue;  // the region that has the shoreline knows better
      std::string id(1, char(f.type)); id.append(reinterpret_cast<char const*>(&f.id), 8); id += f.geom; if (!q.seen.insert(std::move(id)).second) continue;  // both regions have the ways that cross the border
      std::string tags, o2; Reader r(f.tags); bool ok = true; while (r.more()) { auto k = r.varint(), v = r.varint(); if (k >= km.size() || v >= vm.size()) { ok = false; break; } putVarint(tags, km[k]); putVarint(tags, vm[v]); }
      if (!ok) throw Error("damaged tile");
      putVarint(o2, 1 << 3); putVarint(o2, f.id); if (!tags.empty()) put(o2, 2, tags); putVarint(o2, 3 << 3); putVarint(o2, f.type); put(o2, 4, f.geom); put(q.features, 2, o2);
    }
  }
  return finish(all);
}

std::string withoutCovered(std::string_view tile, int z, uint32_t x, uint32_t y, std::function<bool(Pt)> const& covered) {
  std::vector<std::pair<std::string, LayerOut>> all; auto un = [](uint64_t v) { return int64_t(v >> 1) ^ -int64_t(v & 1); };
  for (auto const& l : layers(tile)) {
    all.push_back({std::string(l.name), {}}); LayerOut& q = all.back().second; q.extent = l.extent; for (auto k : l.keys) put(q.keys, 3, k); for (auto v : l.values) put(q.values, 4, v);
    double const unit = std::ldexp(1.0, kWorldBits - z) / l.extent;
    for (auto d : l.features) {
      if (l.name != "ocean") {
        auto f = feature(d); Reader r(f.geom); int64_t px = 0, py = 0; bool in = f.geom.size() > 0;
        while (in && r.more()) { uint64_t c = r.varint(); if ((c & 7) == 7) continue; for (uint64_t n = c >> 3; n-- && in;) { px += un(r.varint()); py += un(r.varint()); in = covered({int32_t(std::clamp((double(x) * l.extent + double(px)) * unit, 0.0, 2147483000.0)), int32_t(std::clamp((double(y) * l.extent + double(py)) * unit, 0.0, 2147483000.0))}); } }
        if (in) continue;
      }
      put(q.features, 2, d);
    }
  }
  return finish(all);
}

namespace {
// Joins lines that meet at their ends, straight on where there is a choice.
std::vector<Line> chain(std::vector<Line>& in, bool turnable) {
  struct End { uint64_t at; uint32_t line; bool tail; };
  auto const key = [](Pt p) { return uint64_t(uint32_t(p.x)) << 32 | uint32_t(p.y); };
  std::vector<End> ends; ends.reserve(in.size() * 2);
  for (uint32_t i = 0; i < in.size(); ++i) { ends.push_back({key(in[i].front()), i, false}); ends.push_back({key(in[i].back()), i, true}); }
  std::sort(ends.begin(), ends.end(), [](End const& a, End const& b) { return std::tie(a.at, a.line, a.tail) < std::tie(b.at, b.line, b.tail); });
  std::vector<char> used(in.size(), 0); std::vector<Line> out;
  auto const grow = [&](Line& l, bool forward) {  // adds to the back of l; forward: in the direction of the lines
    while (true) {
      Pt const e = l.back(), before = l[l.size() - 2]; double const dx = double(e.x) - before.x, dy = double(e.y) - before.y; double best = -2; End const* next = nullptr;
      for (auto i = std::lower_bound(ends.begin(), ends.end(), key(e), [](End const& a, uint64_t k) { return a.at < k; }); i != ends.end() && i->at == key(e); ++i) {
        if (used[i->line] || (!turnable && i->tail == forward)) continue;
        Line const& c = in[i->line]; Pt const n = i->tail ? c[c.size() - 2] : c[1]; double const ex = double(n.x) - e.x, ey = double(n.y) - e.y;
        double const straight = (dx * ex + dy * ey) / std::max(1e-9, std::hypot(dx, dy) * std::hypot(ex, ey)); if (straight > best) { best = straight; next = &*i; }
      }
      if (!next) return;
      used[next->line] = 1; Line const& c = in[next->line]; if (next->tail) l.insert(l.end(), c.rbegin() + 1, c.rend()); else l.insert(l.end(), c.begin() + 1, c.end());
    }
  };
  for (uint32_t i = 0; i < in.size(); ++i) {
    if (used[i]) continue;
    used[i] = 1; Line l = std::move(in[i]); in[i] = {l.front(), l.back()};
    grow(l, true); std::reverse(l.begin(), l.end()); grow(l, false); std::reverse(l.begin(), l.end()); out.push_back(std::move(l));
  }
  return out;
}
}  // namespace

std::string joinLines(std::string_view tile, double tolerance) {
  std::string out; out.reserve(tile.size()); auto const un = [](uint64_t v) { return int32_t(uint32_t(v >> 1) ^ -uint32_t(v & 1)); };
  auto const zz = [](int32_t v) { return uint64_t((uint32_t(v) << 1) ^ uint32_t(v >> 31)); };
  fields(tile, [&](uint32_t n, uint64_t, std::string_view raw) {
    if (n != 3) return;
    struct Group { std::string_view tags; uint64_t id; std::vector<Line> lines; };
    std::vector<Group> groups; std::unordered_map<std::string_view, size_t> known; std::string o, rest; o.reserve(raw.size()); uint32_t keys = 0, oneway = ~0u; bool lines = false;
    fields(raw, [&](uint32_t k, uint64_t v, std::string_view d) {
      if (k == 3) { if (d == "oneway") oneway = keys; ++keys; }
      if (k != 2) { if (d.data()) put(rest, k, d); else { putVarint(rest, k << 3); putVarint(rest, v); } return; }
      auto f = feature(d); if (f.type != 2) { put(o, 2, d); return; }
      auto [g, fresh] = known.try_emplace(f.tags, groups.size()); if (fresh) groups.push_back({f.tags, f.id, {}});
      auto& to = groups[g->second].lines; Reader r(f.geom); Pt p{0, 0}; Line l; lines = true; auto const done = [&] { if (l.size() > 1) to.push_back(std::move(l)); l.clear(); };
      while (r.more()) {
        uint64_t const c = r.varint(); if ((c & 7) == 7) continue;
        if ((c & 7) != 1 && (c & 7) != 2) throw Error("damaged tile");
        for (uint64_t m = c >> 3; m--;) { p.x = int32_t(uint32_t(p.x) + uint32_t(un(r.varint()))); p.y = int32_t(uint32_t(p.y) + uint32_t(un(r.varint()))); if ((c & 7) == 1) done(); if (l.empty() || l.back().x != p.x || l.back().y != p.y) l.push_back(p); }
      }
      done();
    });
    if (!lines) { put(out, 3, raw); return; }
    Line thin; std::string f, geom;
    for (auto& g : groups) {
      bool directed = false; { Reader r(g.tags); while (r.more()) { auto k = r.varint(); r.varint(); directed |= k == oneway; } }
      auto all = chain(g.lines, !directed); if (all.empty()) continue;
      Pt at{0, 0}; geom.clear(); auto const to = [&](Pt p) { putVarint(geom, zz(int32_t(uint32_t(p.x) - uint32_t(at.x)))); putVarint(geom, zz(int32_t(uint32_t(p.y) - uint32_t(at.y)))); at = p; };
      for (auto const& l : all) {
        Line const* s = &l; if (tolerance > 0 && l.size() > 2) { simplify(l, tolerance, thin); s = &thin; } if (s->size() < 2) continue;
        putVarint(geom, 1 << 3 | 1); to((*s)[0]); putVarint(geom, (s->size() - 1) << 3 | 2); for (size_t i = 1; i < s->size(); ++i) to((*s)[i]);
      }
      f.clear(); putVarint(f, 1 << 3); putVarint(f, g.id); if (!g.tags.empty()) put(f, 2, g.tags); putVarint(f, 3 << 3); putVarint(f, 2); put(f, 4, geom); put(o, 2, f);
    }
    o += rest; put(out, 3, o);
  });
  return out;
}
}  // namespace viaro
