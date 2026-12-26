#include "tiles.h"
#include <algorithm>
#include <cmath>
#include <map>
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
}  // namespace viaro
