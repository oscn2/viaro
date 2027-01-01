#include "router.h"
#include <algorithm>
#include <unordered_set>
#include <cmath>
#include <queue>
namespace viaro {

double edgeSpeed(RoadAttr const& a, int dir, uint8_t curve, Mode mode) {
  if (mode == Mode::Foot) return a.cls == Ferry ? 15 : a.flags & Steps ? 2.2 : a.flags & Unpaved ? 4.3 : 4.8;
  if (mode == Mode::Bike) return a.cls == Ferry ? 15 : a.flags & Steps ? 1.5 : a.flags & Push ? 4 : a.flags & Unpaved ? 13 : a.cls == PathWay && !(a.flags & Cycleway) ? 14 : 18;
  // Typical free-flow speed per class, without and with a known limit.
  static constexpr double base[] = {100, 57, 82, 48, 58, 40, 53, 38, 47, 34, 36, 26, 8, 13, 11, 18, 40, 8};
  static constexpr double share[] = {.85, .77, .84, .75, .80, .72, .78, .70, .75, .69, .68, .68, .5, .5, .4, 1, 1, 1};
  double v = base[a.cls]; int const lim = a.speed[dir];
  if (lim == 255) v = std::max(v, 125.0);
  else if (lim) v = a.cls >= Unclassified ? std::min(lim * share[a.cls], a.cls == Unclassified ? 55.0 : a.cls == Residential ? 34.0 : base[a.cls]) : lim * share[a.cls];
  if (a.flags & Unpaved) v = std::min(v, 18.0);
  if (a.cls > TrunkLink && a.cls < Ferry) v /= 1 + curve * 4 / 550.0;  // mountain roads: 200 degrees per 100 m costs about a third
  return std::max(v, 4.0);
}

Router::Router(Roads const& r, Router const* share) : m_r(r) { if (share) m_weights = share->m_weights; else { m_weights = std::make_shared<Weights>(); m_weights->w = ZeroArray<uint32_t>(r.edges.size() * 2); } }

void Router::weigh(RouteOptions const& wish) {
  RouteOptions o = wish; o.back = 0;  // matters only where a route starts
  uint32_t const v = o.mode == Mode::Car ? 0 : heights().version.load(); if (o == m_o && v == m_seen) return; m_seen = v; m_o = o; m_weights->w.release(); m_avoid.clear(); }

static bool avoided(RoadAttr const& a, RouteOptions const& o) { return (o.noMotorway && a.cls <= MotorwayLink) || (o.noToll && a.flags & Toll) || (o.noUnpaved && a.flags & Unpaved) || (o.noFerry && (a.cls == Ferry || a.cls == CarTrain)); }

// How much longer a way feels than it is: quiet ways are worth a detour, big roads without a cycle lane are not nice.
static double dislike(RoadAttr const& a, Mode m) {
  double const big = a.cls <= TrunkLink ? 3 : a.cls <= PrimaryLink ? 2 : a.cls <= SecondaryLink ? 1.6 : a.cls <= TertiaryLink ? 1.2 : 1;
  double k = m == Mode::Foot ? 1 + (big - 1) * .4 : a.flags & Cycleway ? .9 + (big - 1) * .25 : big;
  if (m == Mode::Bike && a.flags & Push) k *= 1.3;
  return a.flags & Urban ? k * 2 : k;
}

// Ferries and trains for cars. Waiting and loading count once, when driving on: the line is often cut into pieces where others cross it.
static bool carried(RoadAttr const& a) { return a.cls == Ferry || a.cls == CarTrain; }
static constexpr uint32_t kBoarding = 90000;
// The time is that of the whole line: a short piece of it takes no longer than at 5 km/h.
static double sailing(RoadAttr const& a, double metres, double usual) { return a.minutes ? std::min(a.minutes * 60.0, metres / 1.39) : usual; }

double Router::climb(Half h) const {
  auto const &a = m_r.nodes[m_r.tail(h)], &b = m_r.nodes[m_r.head(h)]; double const x = heights().at({a.x, a.y}), y = heights().at({b.x, b.y}); if (x <= Heights::kUnknown || y <= Heights::kUnknown) return 0;
  double const most = m_r.length(h) * (m_r.attr(h).flags & Steps ? .7 : .3); return std::clamp(y - x, -most, most);  // the grid is coarse: nothing is steeper
}
// Extra seconds for climbing, and on foot for going down steeply.
static double effort(double climb, double length, Mode m) { return climb > 0 ? climb * 4.5 : m == Mode::Bike ? std::max(climb * 1.5, -length * .06) : -climb > length * .12 ? -climb * 1.5 : 0; }

uint32_t Router::price(Half h) const {
  if (m_o.mode != Mode::Car) {
    auto const& e = m_r.edges[h >> 1]; auto const& a = m_r.attrs[e.attr]; if (!usable(a, int(h & 1), m_o.mode)) return kNever;
    double s = e.lengthCm * 0.036 / edgeSpeed(a, int(h & 1), 0, m_o.mode) * dislike(a, m_o.mode); if (a.cls != Ferry && !(a.flags & Tunnel)) s += effort(climb(h), m_r.length(h), m_o.mode); if (carried(a)) s = sailing(a, m_r.length(h), s); s += (e.flags >> 4) * 5.0;
    if (avoided(a, m_o)) s = s * 8 + 5;
    return uint32_t(std::clamp(s * 100, 1.0, 2e7));
  }
  auto const& e = m_r.edges[h >> 1]; auto const& a = m_r.attrs[e.attr]; if (!(a.flags & (h & 1 ? Backward : Forward))) return kNever;
  double s = e.lengthCm * 0.036 / edgeSpeed(a, int(h & 1), e.curve);
  if (carried(a)) s = sailing(a, m_r.length(h), s);
  s += (e.flags >> 4) * 6.0;
  if (a.flags & Restricted) s = s * 2;
  if (avoided(a, m_o)) s = s * 8 + 5;  // stays possible when there is no other way
  return uint32_t(std::clamp(s * 100, 1.0, 2e7));
}

std::vector<uint8_t> const& Router::avoidedCells() {
  if (!m_avoid.empty()) return m_avoid;
  m_avoid.assign(overlay->cells.size(), 0); std::vector<uint8_t> bad(m_r.attrs.size()); for (size_t i = 0; i < bad.size(); ++i) bad[i] = avoided(m_r.attrs[i], m_o);
  for (auto const& e : m_r.edges) if (bad[e.attr]) for (int l = 0; l < int(overlay->levels.size()); ++l) m_avoid[overlay->cell(l, e.from)] = m_avoid[overlay->cell(l, e.to)] = 1;
  return m_avoid;
}

std::vector<uint8_t> const& Router::ferryCells() {
  if (!m_ferry.empty()) return m_ferry;
  m_ferry.assign(overlay->cells.size(), 0);
  for (auto const& e : m_r.edges) if (carried(m_r.attrs[e.attr])) for (int l = 0; l < int(overlay->levels.size()); ++l) m_ferry[overlay->cell(l, e.from)] = m_ferry[overlay->cell(l, e.to)] = 1;
  return m_ferry;
}

void Router::release() { for (Side* s : {&m_f, &m_b, &m_u}) { s->label.release(); s->stamp.release(); s->now = 0; } }

uint32_t Router::turnCost(Half a, Half b) const {
  uint32_t const v = m_r.head(a); auto const outs = m_r.out(v); uint32_t const board = carried(m_r.attr(b)) && !carried(m_r.attr(a)) ? kBoarding : 0;
  if (m_o.mode != Mode::Car) {
    if ((a ^ b) == 1) return outs.size() == 1 ? 1000 : kNever;
    if (board) return board; if (outs.size() == 2) return 0;
    int const deg = std::abs(int8_t(uint8_t(m_r.leaving(b) - m_r.arriving(a)))) * 45 / 32; bool const bike = m_o.mode == Mode::Bike; uint32_t c = m_r.nodes[v].info >> 31 ? 800 : 0;
    if (deg > 40) c += bike ? 400 : 100;  // fewer turns are easier to follow
    if (!c || deg <= 40) { uint8_t top = 255; for (Half o : outs) if (o != b && o != (a ^ 1)) top = std::min(top, m_r.attr(o).cls); if (top <= SecondaryLink && m_r.attr(a).cls > SecondaryLink && m_r.attr(b).cls > SecondaryLink) c += 500; }  // crossing a big road
    return c;
  }
  if ((a ^ b) == 1) return outs.size() == 1 ? 4000 : kNever;  // turning round only at a dead end
  if (!m_r.bans.empty() && m_r.banned(a, b)) return kNever;
  auto const& x = m_r.attr(a); auto const& y = m_r.attr(b);
  uint32_t c = board;
  if ((y.flags & Restricted) && !(x.flags & Restricted)) c += 30000;  // residents only: never as a short cut
  if (outs.size() == 2) return c;
  bool const signal = m_r.nodes[v].info >> 31;
  int d = int8_t(uint8_t(m_r.leaving(b) - m_r.arriving(a))); if (m_r.meta.leftHand) d = -d;  // > 0: away from oncoming traffic
  int const deg = std::abs(d) * 45 / 32;
  if (x.cls <= TrunkLink && y.cls <= TrunkLink) return c + (signal ? 800 : 0);
  if ((x.flags & Roundabout) || (y.flags & Roundabout)) return c + ((y.flags & Roundabout) && !(x.flags & Roundabout) ? 350 : 0);
  if (deg > 150) c += 1500; else if (deg > 60) c += d > 0 ? 300 : 500; else if (deg > 30) c += 150;
  if (signal) return c + (d < 0 && deg > 60 ? 1200 : 800);
  uint8_t top = 255; for (Half o : outs) if (o != b && o != (a ^ 1)) top = std::min(top, m_r.attr(o).cls);
  if (y.cls + 1 < x.cls && !isLink(x.cls)) c += d < 0 && deg > 45 ? 500 : 250;       // joining a bigger road
  else if (top + 1 < x.cls && top + 1 < y.cls && !isLink(top)) c += 450;               // crossing one
  return c;
}

std::vector<Snap> Router::snap(Pt p, double maxM, size_t count) const {
  double const mpu = metresPerUnit(p.y); int const reach = int(maxM / mpu) >> kCellShift; std::vector<Snap> found; std::vector<Pt> pts; std::unordered_set<uint32_t> seen;
  int const cx = p.x >> kCellShift, cy = p.y >> kCellShift, rings = std::min(reach + 1, 40);
  for (int r = 0; r <= rings; ++r) {
    // Everything in ring r is at least (r - 1) cells away: stop once enough is closer than that.
    if (found.size() >= count && r > 1) { std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.metres < b.metres; }); if (found[count - 1].metres < (r - 1) * (1 << kCellShift) * mpu) break; }
    for (int x = cx - r; x <= cx + r; ++x) for (int y = cy - r; y <= cy + r; ++y) {
      if (std::max(std::abs(x - cx), std::abs(y - cy)) != r || x < 0 || y < 0) continue;
      auto gap = [](int32_t v, int c) { double const lo = double(c) * (1 << kCellShift); return std::max({0.0, lo - v, v - lo - (1 << kCellShift)}); };
      if (std::hypot(gap(p.x, x), gap(p.y, y)) * mpu > maxM) continue;  // the whole cell is too far away
      uint32_t cell = uint32_t(x) << 15 | uint32_t(y);
      for (auto it = std::lower_bound(m_r.cells.begin(), m_r.cells.end(), CellEdge{cell, 0}); it != m_r.cells.end() && it->cell == cell; ++it) {
        auto const& e = m_r.edges[it->edge]; if (e.flags & Island) continue;
        auto const& a = m_r.attrs[e.attr]; if (a.cls == Ferry || a.cls == CarTrain || (!usable(a, 0, m_o.mode) && !usable(a, 1, m_o.mode))) continue;
        if (!seen.insert(it->edge).second) continue;
        pts.clear(); m_r.shape(it->edge * 2, pts); double best = 1e18, at = 0, len = 0; Pt bp{};
        for (size_t i = 1; i < pts.size(); ++i) {
          double ax = pts[i - 1].x, ay = pts[i - 1].y, dx = pts[i].x - ax, dy = pts[i].y - ay, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / l, 0.0, 1.0) : 0;
          double qx = ax + t * dx, qy = ay + t * dy, d = std::hypot(p.x - qx, p.y - qy);
          if (d < best) { best = d; at = len + t * std::sqrt(l); bp = {int32_t(std::lround(qx)), int32_t(std::lround(qy))}; }
          len += std::sqrt(l);
        }
        double m = best * mpu; if (m <= maxM) found.push_back({it->edge, len > 0 ? at / len : 0, bp, m});
      }
    }
  }
  std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.metres < b.metres; });
  if (found.size() > count) found.resize(count);
  return found;
}

std::vector<uint32_t> Router::inside(Area const& a) const {
  double const mpu = metresPerUnit(a.middle.y), reach = std::max(a.metres, 1.) / mpu; std::vector<uint32_t> near, big; std::vector<Pt> pts; auto cell = [](double v) { return int(std::clamp(v, 0., double((1u << kWorldBits) - 1))) >> kCellShift; };
  int const y0 = cell(a.middle.y - reach), y1 = cell(a.middle.y + reach);
  for (int x = cell(a.middle.x - reach), end = cell(a.middle.x + reach); x <= end; ++x)
    for (auto it = std::lower_bound(m_r.cells.begin(), m_r.cells.end(), CellEdge{uint32_t(x) << 15 | uint32_t(y0), 0}); it != m_r.cells.end() && it->cell <= (uint32_t(x) << 15 | uint32_t(y1)); ++it) near.push_back(it->edge);
  std::sort(near.begin(), near.end()); near.erase(std::unique(near.begin(), near.end()), near.end());
  std::erase_if(near, [&](uint32_t e) {
    auto const& x = m_r.edges[e]; auto const& t = m_r.attrs[x.attr]; if (x.flags & Island || t.cls == Ferry || t.cls == CarTrain || t.flags & Restricted || (!usable(t, 0, m_o.mode) && !usable(t, 1, m_o.mode))) return true;
    pts.clear(); m_r.shape(e * 2, pts); double best = 1e18;
    for (size_t i = 1; i < pts.size(); ++i) { double const ax = pts[i - 1].x, ay = pts[i - 1].y, dx = pts[i].x - ax, dy = pts[i].y - ay, l = dx * dx + dy * dy, k = l > 0 ? std::clamp(((a.middle.x - ax) * dx + (a.middle.y - ay) * dy) / l, 0., 1.) : 0; best = std::min(best, std::hypot(a.middle.x - ax - k * dx, a.middle.y - ay - k * dy)); }
    if (best > reach) return true;
    if (t.cls <= TertiaryLink) big.push_back(e); return false;
  });
  // By car: through the place on a road that leads through, not into the first side street to turn round there.
  if (m_o.mode == Mode::Car && !big.empty()) return big;
  if (near.empty()) { for (auto const& s : snap(a.middle, 5000, 4)) near.push_back(s.edge); std::sort(near.begin(), near.end()); }
  return near;
}

void Router::next(Side& s) {
  if (s.label.size() != m_r.edges.size() * 2) { s.label = ZeroArray<Label>(m_r.edges.size() * 2); s.stamp = ZeroArray<uint32_t>(m_r.edges.size() * 2); s.now = 0; }
  if (++s.now == 0) { s.stamp.release(); s.now = 1; }
}

// level < 0: single roads. Otherwise the whole cell is crossed at once. relax(road, cost added, was a jump)
template <class Relax> void Router::leave(Half h, int level, bool back, Relax&& relax) const {
  if (level < 0) {
    if (!back) { for (Half g : m_r.out(m_r.head(h))) { if (cost(g) >= kNever) continue; uint32_t t = turnCost(h, g); if (t < kNever) relax(g, t + cost(g), false); } }
    else for (Half r : m_r.out(m_r.tail(h))) { Half g = r ^ 1; if (cost(g) >= kNever) continue; uint32_t t = turnCost(g, h); if (t < kNever) relax(g, t + cost(g), false); }
    return;
  }
  auto const& o = *overlay; uint32_t const c = o.cell(level, back ? m_r.tail(h) : m_r.head(h)); auto const& a = o.cells[c]; auto const& b = o.cells[c + 1]; uint32_t const nx = b.exit - a.exit;
  if (!back) {
    auto it = std::lower_bound(o.entries.begin() + a.entry, o.entries.begin() + b.entry, h); if (it == o.entries.begin() + b.entry || *it != h) return;
    uint32_t const* row = &o.matrix[a.matrix] + size_t(it - (o.entries.begin() + a.entry)) * nx;
    for (uint32_t i = 0; i < nx; ++i) if (row[i] < kNever) relax(o.exits[a.exit + i], row[i], true);
  } else {
    auto it = std::lower_bound(o.exits.begin() + a.exit, o.exits.begin() + b.exit, h); if (it == o.exits.begin() + b.exit || *it != h) return;
    uint32_t const* col = &o.matrix[a.matrix] + (it - (o.exits.begin() + a.exit));
    for (uint32_t i = 0; i < b.entry - a.entry; ++i, col += nx) if (*col < kNever) { Half g = o.entries[a.entry + i]; relax(g, *col - cost(h) + cost(g), true); }
  }
}

using Queue = std::priority_queue<std::pair<uint32_t, uint32_t>, std::vector<std::pair<uint32_t, uint32_t>>, std::greater<>>;

void Router::through(int level, uint32_t c, Half from, std::span<uint32_t> res) {
  // Only one cell is searched at a time: memory used for others is given back now and then.
  if (m_touched > 2'000'000) { m_u.label.release(); m_u.stamp.release(); m_u.now = 0; m_touched = 0; }
  next(m_u); Queue q; auto const& o = *overlay; uint32_t const x0 = o.cells[c].exit; size_t open = res.size();
  m_u.label[from] = {0, kRoot}; m_u.stamp[from] = m_u.now; q.push({0, from});
  while (!q.empty() && open) {
    auto [k, h] = q.top(); q.pop(); if (k != m_u.label[h].cost) continue;
    if (h != from || k) if (o.cell(level, m_r.head(h)) != c) {
      auto b = o.exits.begin() + x0, e = b + long(res.size()), i = std::lower_bound(b, e, h); if (i != e && *i == h && res[size_t(i - b)] >= kNever) { res[size_t(i - b)] = k; --open; }
      continue;
    }
    leave(h, level - 1, false, [&, k = k, h = h](Half g, uint32_t w, bool jump) { if (m_u.has(g) && m_u.label[g].cost <= k + w) return; m_u.stamp[g] = m_u.now; ++m_touched; m_u.label[g] = {k + w, h | (jump ? kJump : 0)}; q.push({k + w, g}); });
  }
}

// Appends the roads after `from` up to and including `to`, which are joined by a jump over a cell of this level.
void Router::unpack(Half from, Half to, int level, std::vector<Half>& out) {
  next(m_u); Queue q; uint32_t const c = overlay->cell(level, m_r.head(from));
  m_u.label[from] = {0, kRoot}; m_u.stamp[from] = m_u.now; q.push({0, from});
  while (!q.empty()) {
    auto [k, h] = q.top(); q.pop(); if (k != m_u.label[h].cost) continue; if (h == to) break;
    if (h != from && overlay->cell(level, m_r.head(h)) != c) continue;
    leave(h, level - 1, false, [&, k = k, h = h](Half g, uint32_t w, bool jump) { if (m_u.has(g) && m_u.label[g].cost <= k + w) return; m_u.stamp[g] = m_u.now; m_u.label[g] = {k + w, h | (jump ? kJump : 0)}; q.push({k + w, g}); });
  }
  if (!m_u.has(to)) throw Error("damaged road data");
  std::vector<std::pair<Half, bool>> steps; for (uint32_t h = to; h != from;) { uint32_t p = m_u.label[h].parent; steps.push_back({h, p >> 31}); h = p & ~kJump; }
  Half at = from; for (size_t i = steps.size(); i--;) { if (steps[i].second) unpack(at, steps[i].first, level - 1, out); else out.push_back(steps[i].first); at = steps[i].first; }
}

RouteResult Router::route(Pt from, Pt to, double heading, RouteOptions const& o, std::span<std::pair<Half, uint32_t> const> extra, Area const* area) {
  NetLayer one{this, {}, {}}; Extra const e(extra.begin(), extra.end()); return routeAcross({&one, 1}, from, to, heading, o, {&e, 1}, settled, area);
}

// Search from both ends through all networks at once. Where the same road is in two of them, it changes over at no cost.
RouteResult routeAcross(std::span<NetLayer> layers, Pt from, Pt to, double heading, RouteOptions const& o, std::span<Extra const> extra, size_t& settled, Area const* area, Going const* going) {
  constexpr Half kSame = kNoHalf - 1; constexpr uint32_t kNever = Router::kNever, kRoot = Router::kRoot, kJump = Router::kJump, kLink = 0xf0000000;  // parents: a road, a road before a jump, kLink + number of the link, or kRoot
  auto linked = [](uint32_t p) { return p >= kLink && p != kRoot; }; settled = 0; size_t const n = layers.size(); if (!n || n > 250) return {};
  struct At { uint32_t layer; Snap s; }; std::vector<At> a, b;
  // The weights are changed for this one search and always put back.
  struct Restore { std::vector<std::pair<uint32_t*, uint32_t>> old; ~Restore() { for (auto i = old.size(); i--;) *old[i].first = old[i].second; } } restore;
  bool const plain = o == RouteOptions{}; std::vector<std::vector<uint8_t>> shut(n); std::vector<uint8_t> jump(n);
  auto shutNode = [&](size_t l, uint32_t node) { auto const& ov = *layers[l].router->overlay; for (int k = 0; k < int(ov.levels.size()); ++k) shut[l][ov.cell(k, node)] = 1; };
  auto shutEdge = [&](size_t l, uint32_t e) { if (jump[l]) { auto const& x = layers[l].router->m_r.edges[e]; shutNode(l, x.from); shutNode(l, x.to); } };
  for (size_t l = 0; l < n; ++l) {
    Router& r = *layers[l].router; r.weigh(o); r.next(r.m_f); r.next(r.m_b); jump[l] = r.overlay && !r.overlay->empty();
    if (jump[l]) { shut[l] = layers[l].shut; shut[l].resize(r.overlay->cells.size()); auto const& f = r.ferryCells(); for (size_t c = 0; c < f.size(); ++c) shut[l][c] |= f[c]; }
    if (l < extra.size()) for (auto [h, c] : extra[l]) if (h < r.m_r.edges.size() * 2 && r.cost(h) < kNever) { uint32_t& w = r.m_weights->w[h]; restore.old.push_back({&w, w}); w += std::min(c, 2000000u); shutEdge(l, h >> 1); }  // the shortcuts do not know these costs
    if (!going) for (auto const& s : r.snap(from, 3000, 4)) a.push_back({uint32_t(l), s});
    for (auto const& s : r.snap(to, 3000, 4)) b.push_back({uint32_t(l), s});
  }
  if (going) a.push_back({going->layer, {going->half >> 1, going->half & 1 ? 1 - going->at : going->at, from, 0}});
  // With an area the two searches may only meet on its roads, and each goes on until it knows all of them.
  std::vector<std::vector<uint32_t>> in(area ? n : 0); size_t open[2] = {0, 0};
  for (size_t l = 0; l < in.size(); ++l) { Router const& r = *layers[l].router; in[l] = r.inside(*area); for (uint32_t e : in[l]) { shutEdge(l, e); size_t const k = size_t(r.cost(e * 2) < kNever) + size_t(r.cost(e * 2 + 1) < kNever); open[0] += k; open[1] += k; } }
  auto meets = [&](uint32_t l, uint32_t e) { return !area || std::binary_search(in[l].begin(), in[l].end(), e); };
  if (a.empty() || b.empty()) return {};
  // Several candidates only if they are about equally near.
  for (auto* v : {&a, &b}) { double lim = 1e18; for (auto const& x : *v) lim = std::min(lim, x.s.metres + 12); std::erase_if(*v, [&](At const& x) { return x.s.metres > lim; }); for (auto const& x : *v) shutEdge(x.layer, x.s.edge); }
  struct Item { uint32_t cost, layer; Half h; bool operator<(Item const& x) const { return std::tie(cost, layer, h) > std::tie(x.cost, x.layer, x.h); } };
  std::priority_queue<Item> qf, qb; uint32_t best = kNever, bestL = 0; Half bestF = kRoot; bool direct = false;
  // Cells with links, a start or destination road, or avoided roads are searched road by road, all others are jumped at the highest possible level.
  std::vector<std::vector<uint8_t> const*> avoid(n, nullptr);
  auto levelAt = [&](uint32_t l, uint32_t node) {
    if (!jump[l]) return -1; auto const& ov = *layers[l].router->overlay; if (!plain && !avoid[l]) avoid[l] = &layers[l].router->avoidedCells();
    for (int k = int(ov.levels.size()); k--;) { uint32_t const c = ov.cell(k, node); if (!shut[l][c] && (plain || !(*avoid[l])[c])) return k; }
    return -1;
  };
  auto linksOf = [&](uint32_t l, Half h) { auto const& v = layers[l].links; auto i = std::lower_bound(v.begin(), v.end(), h, [](Link const& x, Half y) { return x.mine < y; }), e = i; while (e != v.end() && e->mine == h) ++e; return std::span<Link const>(v.data() + (i - v.begin()), size_t(e - i)); };
  auto linkAt = [&](uint32_t l, uint32_t p) -> Link const& { return layers[l].links[p - kLink]; };
  auto side = [&](uint32_t l, bool back) -> Router::Side& { return back ? layers[l].router->m_b : layers[l].router->m_f; };
  // Where a side begins on this road: the forward one may join it halfway from another network, and a drive may start or end on it.
  struct Use { bool part, root; double at; };
  auto use = [&](uint32_t l, Half h, bool back) -> Use {
    uint32_t p; for (int n = 0; (p = side(l, back).label[h].parent) >= kLink && p != kRoot; ++n) {
      auto const& x = linkAt(l, p); if (x.kind == Link::Next) return {!back && x.part < 1, false, 1 - double(x.part)}; if (n > 300) throw Error("damaged road data"); h = x.other; l = x.layer;
    }
    if (p == kRoot) for (auto const& x : back ? b : a) if (x.layer == l && x.s.edge == h >> 1) return {true, true, h & 1 ? 1 - x.s.along : x.s.along};
    return {p == kRoot, p == kRoot, 0};
  };
  auto fits = [&](uint32_t l, Half h) { Use const f = use(l, h, false); if (!f.part) return true; Use const g = use(l, h, true); return !g.root || (!f.root && f.at <= g.at); };
  auto relax = [&](auto&& self, bool back, uint32_t l, Half h, uint32_t cost, uint32_t parent) -> void {
    auto& s = side(l, back); if (s.has(h) && s.label[h].cost <= cost) return;
    s.stamp[h] = s.now; s.label[h] = {cost, parent}; (back ? qb : qf).push({cost, l, h}); Router const& r = *layers[l].router;
    auto const& t = side(l, !back); if (t.has(h)) if (uint64_t c = uint64_t(cost) + t.label[h].cost - r.cost(h); c < best && meets(l, h >> 1) && fits(l, h)) { best = uint32_t(c); bestF = h; bestL = l; direct = false; }
    if (layers[l].links.empty()) return;
    for (auto const& x : linksOf(l, h)) if (back ? x.come : x.go) {
      Router const& q = *layers[x.layer].router; uint32_t const mine = r.cost(h), its = q.cost(x.other); if (its >= kNever) continue; int64_t c = cost;
      // Costs include the whole road; of a later one only the part ahead counts.
      if (x.kind == Link::Same) { if (back) c += int64_t(its) - mine; } else if (back) c += int64_t(mine * double(x.part)) - mine + x.turn + its; else c += x.turn + int64_t(its * double(x.part));
      self(self, back, x.layer, x.other, uint32_t(std::max<int64_t>(c, 0)), kLink + x.back);
    }
  };
  auto off = [](double m) { return uint32_t(m * 30); };  // walking distance to the road counts a little
  for (auto const& [l, s] : a) for (uint32_t d = 0; d < 2; ++d) {
    Router const& r = *layers[l].router; Half h = s.edge * 2 + d; uint32_t const w = r.cost(h); if (w >= kNever || (going && h != going->half)) continue; double left = d ? s.along : 1 - s.along; uint32_t c = uint32_t(w * left) + off(s.metres);
    if (heading >= 0 && !going) { std::vector<Pt> pts; r.m_r.shape(h, pts); size_t k = 0; double bd = 1e18; for (size_t i = 0; i + 1 < pts.size(); ++i) { double q = std::hypot(double(pts[i].x + pts[i + 1].x) / 2 - s.p.x, double(pts[i].y + pts[i + 1].y) / 2 - s.p.y); if (q < bd) { bd = q; k = i; } }
      double br = std::atan2(double(pts[k + 1].x) - pts[k].x, double(pts[k].y) - pts[k + 1].y) * 57.29578; double df = std::abs(std::remainder(br - heading, 360)); if (o.mode != Mode::Car) c += df > 100 ? (o.back ? o.back : 30) * 100u : df > 50 ? 500 : 0; else if (df > 100) c += r.m_r.open(h ^ 1) ? 9000 : 400000;  // nobody drives the wrong way on a one-way road: it is the other carriageway
      else if (df > 50) c += 2000; }
    relax(relax, false, l, h, c, kRoot);
    for (auto const& [m, t] : b) if (m == l && t.edge == s.edge && meets(l, s.edge)) { double e = d ? 1 - t.along : t.along, st = d ? 1 - s.along : s.along; if (e >= st) { uint32_t x = c - uint32_t(w * left) + uint32_t(w * (e - st)) + off(t.metres); if (x < best) { best = x; bestF = h; bestL = l; direct = true; } } }
  }
  for (auto const& [l, s] : b) for (uint32_t d = 0; d < 2; ++d) { Half h = s.edge * 2 + d; uint32_t const w = layers[l].router->cost(h); if (w < kNever) relax(relax, true, l, h, uint32_t(w * (d ? 1 - s.along : s.along)) + off(s.metres), kRoot); }
  while (!qf.empty() || !qb.empty()) {
    uint32_t tf = qf.empty() ? kNever : qf.top().cost, tb = qb.empty() ? kNever : qb.top().cost;
    if (area) { if (!open[0] || tf >= best) tf = kNever; if (!open[1] || tb >= best) tb = kNever; } else if (uint64_t(tf) + tb >= best) break;
    if (tf == kNever && tb == kNever) break;
    bool const back = tb < tf; auto& q = back ? qb : qf; auto const x = q.top(); q.pop(); if (x.cost != side(x.layer, back).label[x.h].cost) continue;
    if (area && meets(x.layer, x.h >> 1)) --open[back];
    ++settled; Router const& r = *layers[x.layer].router;
    r.leave(x.h, levelAt(x.layer, back ? r.m_r.tail(x.h) : r.m_r.head(x.h)), back, [&](Half g, uint32_t w, bool j) { relax(relax, back, x.layer, g, x.cost + w, x.h | (j ? kJump : 0)); });
  }
  struct Tidy { std::span<NetLayer> l; ~Tidy() { if (l.size() > 1) for (auto& x : l) x.router->release(); } } tidy{layers};  // many networks would keep much memory
  if (best >= kNever) return {};
  size_t most = 0; for (auto const& l : layers) most += l.router->m_r.edges.size() * 2; auto grown = [&](size_t have) { if (have > most) throw Error("damaged road data"); };  // a circle must not go on for ever
  // over: the share of this road that the one before it covers too, seen from another network.
  struct Step { uint32_t layer; Half h; bool jump; double over = 0; Half via = kNoHalf; }; std::vector<Step> chain, path;
  for (uint32_t l = bestL, h = bestF;;) {
    grown(chain.size()); uint32_t const p = side(l, false).label[h].parent; bool const k = linked(p); chain.push_back({l, h, p != kRoot && !k && (p >> 31)}); if (k) { chain.back().over = linkAt(l, p).part; chain.back().via = linkAt(l, p).via; if (linkAt(l, p).kind == Link::Next) chain.back().jump = false; } if (p == kRoot) break;
    if (k) { auto const& x = linkAt(l, p); h = x.other; l = x.layer; } else h = p & ~kJump;
  }
  std::reverse(chain.begin(), chain.end());
  if (!direct) for (uint32_t l = bestL, h = bestF, p; (p = side(l, true).label[h].parent) != kRoot;) {
    grown(chain.size()); if (linked(p)) { auto const& x = linkAt(l, p); h = x.other; l = x.layer; chain.push_back({l, h, false, double(x.part), x.via}); } else { h = p & ~kJump; chain.push_back({l, h, (p >> 31) != 0}); }
  }
  std::vector<Half> inner;
  for (size_t i = 0; i < chain.size(); ++i) {
    // At a border junction the earlier network still knows the start of the next road: so the turn into it is not lost.
    if (Step& x = chain[i]; i && x.layer != chain[i - 1].layer && x.via != kSame) { if (x.via != kNoHalf) path.push_back({chain[i - 1].layer, x.via, false}); path.push_back(x); if (x.via == kNoHalf) path.back().over = -x.over; continue; }
    if (!chain[i].jump) { path.push_back(chain[i]); continue; }
    Router& r = *layers[chain[i].layer].router; Half const f = chain[i - 1].h; inner.clear(); r.unpack(f, chain[i].h, levelAt(chain[i].layer, r.m_r.head(f)), inner); for (Half h : inner) path.push_back({chain[i].layer, h, false});
  }
  RouteResult res; res.cost = best; auto where = [](std::vector<At> const& v, Step const& p, double dflt) { for (auto const& x : v) if (x.layer == p.layer && x.s.edge == p.h >> 1) return p.h & 1 ? 1 - x.s.along : x.s.along; return dflt; };
  std::vector<std::pair<double, double>> span(path.size(), {0, 1}); if (!path.empty()) { span[0].first = where(a, path[0], 0); span.back().second = where(b, path.back(), 1); }
  for (size_t i = 1; i < path.size(); ++i) if (double const part = path[i].over; part < 0) span[i].first = std::min(1 + part, span[i].second); else if (part > 0) {  // both networks know this stretch: they meet in the middle of it
    double const lp = layers[path[i - 1].layer].router->m_r.length(path[i - 1].h), lq = layers[path[i].layer].router->m_r.length(path[i].h); auto &p = span[i - 1], &q = span[i];
    double const from = p.first * lp, to = std::max(from, std::min(lp, (part - 1 + q.second) * lq)), mid = (from + to) / 2; p.second = std::clamp(lp > 0 ? mid / lp : 1, p.first, 1.); q.first = std::clamp(1 - part + (lq > 0 ? mid / lq : 0), 0., q.second);
  }
  for (size_t i = 0; i < path.size(); ++i) {
    Router const& q = *layers[path[i].layer].router; Roads const& r = q.m_r; RoutePart p{path[i].h, span[i].first, span[i].second, 0, path[i].layer};
    auto const& at = r.attr(p.half); double full = r.length(p.half) * 3.6 / edgeSpeed(at, p.half & 1, r.edges[p.half >> 1].curve, o.mode);  // real time, without detour penalties
    if (o.mode != Mode::Car && !carried(at)) { double const c = q.climb(p.half), k = p.to - p.from; if (!(at.flags & Tunnel)) full += effort(c, r.length(p.half), o.mode); (c > 0 ? res.up : res.down) += std::abs(c) * k; }
    if (carried(at)) full = sailing(at, r.length(p.half), full);
    p.seconds = full * (p.to - p.from) + (path[i].over > 0 ? 0 : r.signals(p.half) * 6);
    if (i && path[i - 1].layer == path[i].layer) { uint32_t t = q.turnCost(path[i - 1].h, path[i].h); if (auto const& was = r.attr(path[i - 1].h); o.mode == Mode::Car && t < kNever && at.flags & Restricted && !(was.flags & Restricted)) t -= 30000; p.seconds += t / 100.0; }
    res.seconds += p.seconds; res.metres += r.length(p.half) * (p.to - p.from); res.parts.push_back(p);
  }
  if (area) { size_t i = 0; while (i < res.parts.size() && !meets(res.parts[i].layer, res.parts[i].half >> 1)) ++i; res.pass = i < res.parts.size() ? i : res.parts.size() / 2; }  // there is one, unless a border swallowed it
  return res;
}
int seenAngle(Roads const& r, Half a, Half b) {
  auto aim = [&](Half h, double want) {  // from the start of h
    std::vector<Pt> l; r.shape(h, l); Pt const from = l[0]; double const mpu = metresPerUnit(from.y); Pt to = l.back(); double left = want / mpu;
    for (int n = 0;; ++n) {
      bool full = false; for (size_t i = 1; i < l.size(); ++i) { double const dx = double(l[i].x) - l[i - 1].x, dy = double(l[i].y) - l[i - 1].y, m = std::hypot(dx, dy); if (m >= left) { to = {int32_t(l[i - 1].x + dx * left / std::max(m, 1e-9)), int32_t(l[i - 1].y + dy * left / std::max(m, 1e-9))}; full = true; break; } left -= m; to = l[i]; }
      if (full || n > 3) break; auto const o = r.out(r.head(h)); if (o.size() != 2) break; h = o[0] == (h ^ 1) ? o[1] : o[0]; l.clear(); r.shape(h, l);
    }
    return std::atan2(double(to.x) - from.x, double(from.y) - to.y) * 57.29578;
  };
  return int(std::lround(std::remainder(aim(b, 20) - (aim(a ^ 1, 15) + 180), 360)));
}

// The driver cannot turn on the spot: first a bit further ahead, then round, then back over the same road.
void turnFirst(Roads const& r, Router const& q, RouteResult& res, double heading) {
  if (heading < 0 || res.parts.empty()) return; RoutePart const first = res.parts[0]; Half h = first.half ^ 1; if (!r.open(h)) return;
  std::vector<Pt> s; r.shape(first.half, s); double all = 0, w; for (size_t i = 1; i < s.size(); ++i) all += std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y);
  w = all * first.from; size_t k = 1; for (; k + 1 < s.size(); ++k) { double const l = std::hypot(double(s[k].x) - s[k - 1].x, double(s[k].y) - s[k - 1].y); if (w <= l) break; w -= l; }
  if (std::abs(std::remainder(std::atan2(double(s[k].x) - s[k - 1].x, double(s[k - 1].y) - s[k].y) * 57.29578 - heading, 360)) <= 100) return;
  // To the next junction if it is 80 to 400 m away, otherwise about 200 m.
  std::vector<RoutePart> out; double from = 1 - first.from, gone = 0;
  for (;;) {
    double const len = r.length(h), rest = len * (1 - from), to = gone + rest > 400 ? std::min(1., from + (200 - std::min(gone, 150.)) / std::max(len, 1.)) : 1;
    out.push_back({h, from, to, 0, first.layer}); gone += len * (to - from); if (gone >= 80) break;
    Half on = kNoHalf; double least = 50; for (Half g : r.out(r.head(h))) if (g != (h ^ 1) && r.open(g) && r.open(g ^ 1) && !(r.attr(g).flags & (Restricted | Roundabout)) && r.attr(g).cls < Ferry && q.turnCost(h, g) < Router::kNever && q.turnCost(g ^ 1, h ^ 1) < Router::kNever) if (double const d = std::abs(int8_t(uint8_t(r.leaving(g) - r.arriving(h)))) * 45 / 32.; d < least) { least = d; on = g; }
    if (on == kNoHalf || out.size() > 8) break;
    h = on; from = 0;
  }
  size_t const n = out.size(); for (size_t i = n; i--;) { RoutePart const& x = out[i]; if (i) out.push_back({x.half ^ 1, 1 - x.to, 1 - x.from, 0, x.layer}); }
  double const back = 1 - out[0].to, more = r.length(first.half) * (first.from - back); res.parts[0].from = back;
  auto time = [&](RoutePart const& x) { return r.length(x.half) * (x.to - x.from) * 3.6 / edgeSpeed(r.attr(x.half), int(x.half & 1), r.edges[x.half >> 1].curve); };
  res.parts[0].seconds += more * 3.6 / edgeSpeed(r.attr(first.half), int(first.half & 1), r.edges[first.half >> 1].curve); res.metres += more; res.seconds += more * 3.6 / edgeSpeed(r.attr(first.half), int(first.half & 1), r.edges[first.half >> 1].curve);
  for (size_t i = 0; i < out.size(); ++i) { out[i].seconds = time(out[i]) + (i + 1 == n ? 20 : 0); res.seconds += out[i].seconds; res.metres += r.length(out[i].half) * (out[i].to - out[i].from); }
  res.parts.insert(res.parts.begin(), out.begin(), out.end());
}
}  // namespace viaro
