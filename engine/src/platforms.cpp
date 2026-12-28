#include "platforms.h"
#include "geom.h"
#include "roads.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <tuple>

namespace viaro {
using SV = std::string_view;
static bool rail(pbf::Tags const& t) { SV const r = t.get("railway"); return r == "stop" || r == "platform" || r == "platform_edge" || t.get("train") == "yes" || t.get("light_rail") == "yes" || t.get("subway") == "yes"; }
static bool onTrack(pbf::Tags const& t) { return t.get("public_transport") == "stop_position" || t.get("railway") == "stop"; }

bool isPlatform(pbf::Tags const& t) {
  SV const p = t.get("public_transport"), r = t.get("railway"), h = t.get("highway");
  return p == "platform" || p == "stop_position" || r == "platform" || r == "platform_edge" || r == "stop" || h == "platform" || h == "bus_stop";
}
bool isStairs(pbf::Tags const& t) {
  SV const h = t.get("highway"); if (h == "steps" || h == "elevator") return true;
  return (h == "footway" || h == "path" || h == "corridor" || h == "pedestrian") && (!t.get("tunnel").empty() || !t.get("level").empty() || !t.get("layer").empty() || !t.get("incline").empty() || !t.get("bridge").empty() || !t.get("ramp").empty());
}
Pt wayUp(std::vector<Pt> const& stairs, Line const& ring, Pt middle) {
  int32_t x0 = INT32_MAX, x1 = INT32_MIN; for (Pt p : ring) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); }
  double best = 1e18; Pt out = middle; auto i = std::lower_bound(stairs.begin(), stairs.end(), x0, [](Pt p, int32_t x) { return p.x < x; });
  for (; i != stairs.end() && i->x <= x1; ++i) if (double const d = std::hypot(double(i->x) - middle.x, double(i->y) - middle.y); d < best && (inside(*i, ring) || std::find(ring.begin(), ring.end(), *i) != ring.end())) { best = d; out = *i; }
  return out;
}
void addPlatforms(pbf::Tags const& t, Pt p, std::vector<Platform>& out) {
  if (!isPlatform(t)) return;
  SV ref = t.get("local_ref"); if (ref.empty()) ref = t.get("railway:track_ref"); if (ref.empty()) ref = t.get("ref"); if (ref.empty()) return;
  uint32_t uic = 0; if (SV u = t.get("uic_ref"); u.size() == 7) for (char c : u) { if (c < '0' || c > '9') { uic = 0; break; } uic = uic * 10 + uint32_t(c - '0'); }
  while (!ref.empty()) {
    size_t const n = ref.find_first_of(";/,"); SV one = ref.substr(0, n); ref.remove_prefix(n == SV::npos ? ref.size() : n + 1);
    while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
    while (!one.empty() && one.back() == ' ') one.remove_suffix(1);
    if (one.empty() || one.size() > sizeof(Platform::ref)) continue;  // a long number is not one that stands on a sign
    Platform x{p.x, p.y, uic, uint8_t((rail(t) ? Platform::Rail : 0) | (onTrack(t) ? Platform::OnTrack : 0)), {}}; std::memcpy(x.ref, one.data(), one.size()); out.push_back(x);
  }
}
void sortPlatforms(std::vector<Platform>& v) {
  std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return std::tuple(a.x, a.y, a.uic, a.flags, a.number()) < std::tuple(b.x, b.y, b.uic, b.flags, b.number()); });
  v.insert(v.begin(), Platform{INT32_MIN, 0, 0, 0, {}});
}

static bool same(SV a, SV b) { return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return (x | 32) == (y | 32); }); }

bool findPlatform(SV s, Pt p, SV number, uint32_t uic, bool rail, Pt& out) {
  size_t const n = s.size() / sizeof(Platform); if (n < 2 || number.empty()) return false;
  auto at = [&](size_t i) { Platform x; std::memcpy(&x, s.data() + i * sizeof x, sizeof x); return x; };
  double const mpu = metresPerUnit(p.y), wide = 1500 / mpu; size_t lo = 0, hi = n;
  while (lo < hi) { size_t m = (lo + hi) / 2; if (double(at(m).x) < p.x - wide) lo = m + 1; else hi = m; }
  std::vector<Platform> near; for (size_t i = lo; i < n; ++i) { auto x = at(i); if (x.x > p.x + wide) break; if (bool(x.flags & Platform::Rail) == rail && std::abs(double(x.y) - p.y) <= wide) near.push_back(x); }
  auto metres = [&](Platform const& a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * mpu; };
  auto look = [&](SV want) {
    // First the station: by its number when both sides know it, otherwise the closest platform with this number.
    double best = 1e18; Platform const* hit = nullptr;
    for (auto const& x : near) if (same(x.number(), want)) { bool const sure = uic && x.uic == uic; double const m = metres(x, p); if (!sure && (m > (rail ? 500 : 250) || (uic && x.uic))) continue; double const cost = m + (sure ? 0 : 1e6); if (cost < best) { best = cost; hit = &x; } }
    if (!hit) return false;
    // Then the place where people stand, if it is drawn.
    out = {hit->x, hit->y}; if (!(hit->flags & Platform::OnTrack)) return true;
    double close = 150; for (auto const& x : near) if (!(x.flags & Platform::OnTrack) && same(x.number(), want) && (!uic || !x.uic || x.uic == uic)) if (double const m = metres(x, {hit->x, hit->y}); m < close) { close = m; out = {x.x, x.y}; }
    return true;
  };
  if (look(number)) return true;
  size_t d = 0; while (d < number.size() && number[d] >= '0' && number[d] <= '9') ++d;  // "7A-C", "4AB": track and sectors
  return d > 0 && d < number.size() && look(number.substr(0, d));
}
}  // namespace viaro
