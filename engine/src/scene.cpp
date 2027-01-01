#include "scene.h"
#include <algorithm>
#include <cmath>
#include <map>
namespace viaro {
char const* const kWayNames[] = {"main_road", "street", "lane", "track", "cycle_path", "path", "footpath", "steps"};
static WayKind kindOf(RoadAttr const& a, Mode m) {
  if (a.flags & Steps) return WayKind::Steps;
  if (a.cls <= TertiaryLink) return WayKind::MainRoad;
  if (a.cls == Service) return WayKind::Lane;
  if (a.cls == Track) return WayKind::Track;
  if (a.cls == PathWay) return a.flags & Push || (m == Mode::Foot && !(a.flags & (BikeForward | BikeBackward))) ? WayKind::Footpath : a.flags & Cycleway ? WayKind::CyclePath : WayKind::Path;
  return WayKind::Street;
}
Scene sceneAt(Roads const& r, uint32_t node, double from, Pt aim, Half last, double radius, Mode mode, Half in) {
  Scene s; if (in != kNoHalf) s.on = kindOf(r.attr(in), mode); s.radius = radius; Pt const c{r.nodes[node].x, r.nodes[node].y}; double const mpu = metresPerUnit(c.y), reach = radius / mpu; auto far = [&](double x, double y) { return std::hypot(x - c.x, y - c.y); };
  auto angleTo = [&](double x, double y) { return int(std::lround(std::remainder(std::atan2(x - c.x, c.y - y) * 57.29578 - from, 360))); };
  struct Out { SeenWay w; uint32_t edge; }; std::vector<Out> v; std::map<uint32_t, bool> seen{{node, true}}; std::vector<uint32_t> todo{node}; std::vector<Pt> l; std::map<uint32_t, bool> used; double best = 1e18; size_t mine = 0;
  while (!todo.empty() && seen.size() < 200) {
    uint32_t const n = todo.back(); todo.pop_back();
    for (Half h : r.out(n)) {
      auto const& a = r.attr(h); if (a.cls == Ferry || a.cls == CarTrain || used.contains(h >> 1)) continue; used[h >> 1] = true; l.clear(); r.shape(h, l); bool out = false;
      for (size_t i = 1; i < l.size() && !out; ++i) if (far(l[i].x, l[i].y) > reach) {  // here it leaves the circle
        double lo = 0, hi = 1; for (int k = 0; k < 14; ++k) { double const m = (lo + hi) / 2; (far(l[i - 1].x + (l[i].x - l[i - 1].x) * m, l[i - 1].y + (l[i].y - l[i - 1].y) * m) > reach ? hi : lo) = m; }
        double const x = l[i - 1].x + (double(l[i].x) - l[i - 1].x) * hi, y = l[i - 1].y + (double(l[i].y) - l[i - 1].y) * hi; out = true;
        Out o{{angleTo(x, y), kindOf(a, mode)}, h >> 1}; o.w.unpaved = a.flags & Unpaved; o.w.tunnel = a.flags & Tunnel; o.w.bridge = a.flags & Bridge; o.w.name = std::string(r.str(a.name));
        double const fx = std::sin(from / 57.29578), fy = -std::cos(from / 57.29578), dx = double(l[i].x) - l[i - 1].x, dy = double(l[i].y) - l[i - 1].y, len = std::hypot(dx, dy), px = x - c.x, py = y - c.y, side = px * -fy + py * fx, ahead = px * fx + py * fy, ds = dx * -fy + dy * fx, da = dx * fx + dy * fy;
        if (len > 0 && ds * side > 0 && std::abs(ds) > .35 * len) o.w.at = (ahead - da / ds * side) * mpu;
        double const d = std::hypot(x - aim.x, y - aim.y) * mpu + ((h >> 1) == (last >> 1) ? 0 : 4); if (d < best) { best = d; mine = v.size(); } v.push_back(std::move(o));
      }
      uint32_t const e = r.head(h); if (!out && !seen[e]) { seen[e] = true; if (far(r.nodes[e].x, r.nodes[e].y) <= reach) todo.push_back(e); }
    }
  }
  if (v.empty() || best > 12) return {}; v[mine].w.taken = true;
  auto small = [](WayKind k) { return k == WayKind::Footpath || k == WayKind::CyclePath || k == WayKind::Path; }; auto road = [](WayKind k) { return k <= WayKind::Track; };
  std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.w.angle < b.w.angle; });
  // A street with its pavements and cycle paths is one way for the eye; both directions of a big road too.
  for (size_t i = 0; i < v.size(); ++i) for (size_t k = 0; k < v.size();) {
    auto &a = v[i].w, &b = v[k].w; int const d = std::abs(int(std::remainder(a.angle - b.angle, 360)));
    bool const along = k != i && small(b.kind) && road(a.kind) && d < 30 && (b.kind == WayKind::Footpath || d < 24), twin = k > i && road(a.kind) && a.kind == b.kind && d < 28 && a.name == b.name && !a.name.empty(), same = k > i && a.kind == b.kind && small(a.kind) && d < 12;
    if (!along && !twin && !same) { ++k; continue; }
    if (along && b.taken && b.kind != WayKind::Footpath) { b.beside = true; ++k; continue; }
    if (b.taken) { a.taken = true; if (twin || same) a.angle = b.angle; } v.erase(v.begin() + long(k)); if (k < i) --i;
  }
  for (auto& o : v) if (std::abs(o.w.angle) < 158 || o.w.taken) s.ways.push_back(std::move(o.w));  // where one comes from
  int t = 0; for (auto const& w : s.ways) if (w.taken) t = w.angle; int left = 0, right = 0; for (auto const& w : s.ways) if (w.kind == WayKind::MainRoad && !w.taken) (w.angle < t ? left : right)++; s.across = left && right && std::abs(t) < 60;
  return s;
}

Phrase phraseFor(Scene const& s, Mode mode) {
  Phrase p; SeenWay const* t = nullptr; for (auto const& w : s.ways) if (w.taken) t = &w; if (!t) return p;
  p.any = true; int const a = t->angle, side = a < 0 ? -1 : 1, size = std::abs(a); p.cross = s.across && size < 40;
  p.aim = size < 18 ? Aim::Straight : size < 50 ? (a < 0 ? Aim::SlightLeft : Aim::SlightRight) : size < 128 ? (a < 0 ? Aim::Left : Aim::Right) : a < 0 ? Aim::SharpLeft : Aim::SharpRight;
  auto word = [](WayKind k) { return k == WayKind::Lane ? WayKind::Street : k; };  // a small service road looks like a street
  std::vector<SeenWay const*> near, same;
  for (auto const& w : s.ways) {
    if (&w == t || (w.kind == WayKind::Footpath && t->kind != WayKind::Footpath && (mode == Mode::Bike || size < 128)) || (mode == Mode::Car && w.kind == WayKind::Lane && t->kind != WayKind::Lane)) continue;
    int const d = std::abs(int(std::remainder(w.angle - a, 360)));
    if (size < 50 ? d < 50 : d < 40 || (w.angle * side >= 25 && w.angle * side < 150)) { near.push_back(&w); if (word(w.kind) == word(t->kind)) same.push_back(&w); }
  }
  bool const path = t->kind >= WayKind::Track; if (!near.empty() || (path && word(s.on) != word(t->kind))) p.kind = int(word(t->kind));
  // Between two roads of one kind: the picture everybody sees at once.
  SeenWay const *l = nullptr, *r = nullptr; for (auto const& w : s.ways) if (&w != t && w.kind != WayKind::Footpath) { if (w.angle < a && a - w.angle < 75) l = &w; if (w.angle > a && w.angle - a < 75 && !r) r = &w; }
  if (size <= 50 && l && r && word(l->kind) == word(r->kind) && word(l->kind) != word(t->kind) && word(l->kind) <= WayKind::Street && l->angle * r->angle <= 0) { p.aim = Aim::Between; p.kind = int(word(t->kind)); p.other = int(word(l->kind)); p.cross = false; return p; }
  if (near.size() == 1 && size < 60 && std::abs(near[0]->angle) < 60) { p.aim = a < near[0]->angle ? Aim::ForkLeft : Aim::ForkRight; p.kind = -1; p.cross = false; return p; }
  if (same.empty()) return p;
  if (size < 50) return p;
  // One after the other on the same side: count them.
  bool row = t->at < 1e8 && mode != Mode::Car && size >= 65 && size < 130; int n = 1; for (auto const* w : same) { if (w->at > 1e8 || std::abs(w->angle) < 60 || std::abs(w->at - t->at) < 7) row = false; else n += w->at < t->at; }
  if (row) { p.aim = a < 0 ? Aim::CountLeft : Aim::CountRight; p.count = n; return p; }
  bool most = true, least = true; for (auto const* w : same) { if (std::abs(w->angle) > size - 25) most = false; if (std::abs(w->angle) < size + 25) least = false; }
  if (most && size > 95) p.aim = a < 0 ? Aim::SharpLeft : Aim::SharpRight; else if (least && size < 75) p.aim = a < 0 ? Aim::SlightLeft : Aim::SlightRight;
  return p;
}
std::string phraseKey(Phrase const& p) {
  if (!p.any) return ""; static char const* const aims[] = {"left", "right", "slight_left", "slight_right", "sharp_left", "sharp_right", "straight"};
  std::string const k = p.kind < 0 ? "" : kWayNames[p.kind], cross = p.cross ? "cross+" : "";
  if (p.aim == Aim::ForkLeft) return "fork_left"; if (p.aim == Aim::ForkRight) return "fork_right";
  if (p.aim == Aim::Between) return "between_" + k + "_" + kWayNames[std::min(p.other, 1)];
  if (p.aim == Aim::CountLeft || p.aim == Aim::CountRight) return p.count > 3 ? "" : std::to_string(p.count) + (p.aim == Aim::CountLeft ? "_left_" : "_right_") + k;
  return k.empty() ? cross : cross + aims[size_t(p.aim)] + "_" + k;
}
std::string english(Phrase const& p) {
  if (!p.any) return "";
  static char const* const kinds[] = {"main road", "street", "street", "track", "cycle path", "path", "footpath", "steps"}; static char const* const plural[] = {"main roads", "streets", "streets"}; static char const* const nth[] = {"", "first", "second", "third", "fourth", "fifth"};
  std::string const k = p.kind < 0 ? "" : kinds[p.kind], onto = k.empty() ? "" : " onto the " + k; std::string s;
  switch (p.aim) {
    case Aim::Left: s = "turn left" + onto; break; case Aim::Right: s = "turn right" + onto; break; case Aim::SlightLeft: s = "turn slightly left" + onto; break; case Aim::SlightRight: s = "turn slightly right" + onto; break;
    case Aim::SharpLeft: s = "turn sharp left" + onto; break; case Aim::SharpRight: s = "turn sharp right" + onto; break; case Aim::Straight: s = k.empty() ? "go straight on" : "go straight on along the " + k; break;
    case Aim::ForkLeft: s = "keep left at the fork"; break; case Aim::ForkRight: s = "keep right at the fork"; break;
    case Aim::CountLeft: case Aim::CountRight: s = std::string("take the ") + nth[std::min(p.count, 5)] + " " + k + (p.aim == Aim::CountLeft ? " on the left" : " on the right"); break;
    case Aim::Between: s = "take the " + k + " between the two " + plural[std::min(p.other, 2)]; break;
  }
  if (p.cross) s = "cross the main road, then " + s;
  s[0] = char(s[0] - 32); return s + ".";
}
}  // namespace viaro
