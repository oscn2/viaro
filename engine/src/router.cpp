#include "router.h"
#include <algorithm>
#include <cmath>
#include <queue>
namespace viaro {

double edgeSpeed(RoadAttr const& a, int dir, uint8_t curve) {
  // Typical free-flow speed per class, without and with a known limit.
  static constexpr double base[] = {100, 57, 82, 48, 58, 40, 53, 38, 47, 34, 36, 26, 8, 13, 11, 18, 40};
  static constexpr double share[] = {.85, .77, .84, .75, .80, .72, .78, .70, .75, .69, .68, .68, .5, .5, .4, 1, 1};
  double v = base[a.cls]; int const lim = a.speed[dir];
  if (lim == 255) v = std::max(v, 125.0);
  else if (lim) v = a.cls >= Unclassified ? std::min(lim * share[a.cls], a.cls == Unclassified ? 55.0 : a.cls == Residential ? 34.0 : base[a.cls]) : lim * share[a.cls];
  if (a.flags & Unpaved) v = std::min(v, 18.0);
  if (a.cls > TrunkLink && a.cls < Ferry) v /= 1 + curve * 4 / 550.0;  // mountain roads: 200 degrees per 100 m costs about a third
  return std::max(v, 4.0);
}

Router::Router(Roads const& r, Router const* share) : m_r(r) { if (share) m_weights = share->m_weights; weigh({}); }

void Router::weigh(RouteOptions const& o) {
  if (m_weights && (!m_cost || o == m_o)) { m_cost = m_weights->data(); return; }
  m_o = o; m_weights = std::make_shared<std::vector<uint32_t>>(m_r.edges.size() * 2, kNever); auto& w = *m_weights; m_cost = w.data();
  for (size_t i = 0; i < m_r.edges.size(); ++i) {
    auto const& e = m_r.edges[i]; auto const& a = m_r.attrs[e.attr];
    for (uint32_t d = 0; d < 2; ++d) {
      if (!(a.flags & (d ? Backward : Forward))) continue;
      double s = e.lengthCm * 0.036 / edgeSpeed(a, int(d), e.curve);
      if (a.cls == Ferry || a.cls == CarTrain) s = (a.minutes ? a.minutes * 60.0 : s) + 900;  // loading and waiting
      s += (e.flags >> 4) * 6.0;
      if (a.flags & Restricted) s = s * 2;
      // Avoided roads stay possible when there is no other way.
      if ((o.noMotorway && a.cls <= MotorwayLink) || (o.noToll && a.flags & Toll) || (o.noUnpaved && a.flags & Unpaved) || (o.noFerry && (a.cls == Ferry || a.cls == CarTrain))) s = s * 8 + 5;
      w[i * 2 + d] = uint32_t(std::clamp(s * 100, 1.0, 2e7));
    }
  }
}

uint32_t Router::turnCost(Half a, Half b) const {
  uint32_t const v = m_r.head(a); auto const outs = m_r.out(v);
  if ((a ^ b) == 1) return outs.size() == 1 ? 4000 : kNever;  // turning round only at a dead end
  if (!m_r.bans.empty() && m_r.banned(a, b)) return kNever;
  auto const& x = m_r.attr(a); auto const& y = m_r.attr(b);
  uint32_t c = 0;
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
  double const mpu = metresPerUnit(p.y); int const reach = int(maxM / mpu) >> kCellShift; std::vector<Snap> found; std::vector<Pt> pts; std::vector<uint32_t> seen;
  int const cx = p.x >> kCellShift, cy = p.y >> kCellShift, rings = std::min(reach + 1, 40);
  for (int r = 0; r <= rings; ++r) {
    // Everything in ring r is at least (r - 1) cells away: stop once enough is closer than that.
    if (found.size() >= count && r > 1) { std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.metres < b.metres; }); if (found[count - 1].metres < (r - 1) * (1 << kCellShift) * mpu) break; }
    for (int x = cx - r; x <= cx + r; ++x) for (int y = cy - r; y <= cy + r; ++y) {
      if (std::max(std::abs(x - cx), std::abs(y - cy)) != r || x < 0 || y < 0) continue;
      uint32_t cell = uint32_t(x) << 15 | uint32_t(y);
      for (auto it = std::lower_bound(m_r.cells.begin(), m_r.cells.end(), CellEdge{cell, 0}); it != m_r.cells.end() && it->cell == cell; ++it) {
        auto const& e = m_r.edges[it->edge]; if (e.flags & Island) continue;
        auto const& a = m_r.attrs[e.attr]; if (a.cls == Ferry || a.cls == CarTrain) continue;
        if (std::find(seen.begin(), seen.end(), it->edge) != seen.end()) continue;
        seen.push_back(it->edge);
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

void Router::next(Side& s) {
  if (s.label.size() != m_r.edges.size() * 2) { s.label = ZeroArray<Label>(m_r.edges.size() * 2); s.stamp = ZeroArray<uint32_t>(m_r.edges.size() * 2); s.now = 0; }
  if (++s.now == 0) { s.stamp.release(); s.now = 1; }
}

// level < 0: single roads. Otherwise the whole cell is crossed at once. relax(road, cost added, was a jump)
template <class Relax> void Router::leave(Half h, int level, bool back, Relax&& relax) const {
  if (level < 0) {
    if (!back) { for (Half g : m_r.out(m_r.head(h))) { if (m_cost[g] >= kNever) continue; uint32_t t = turnCost(h, g); if (t < kNever) relax(g, t + m_cost[g], false); } }
    else for (Half r : m_r.out(m_r.tail(h))) { Half g = r ^ 1; if (m_cost[g] >= kNever) continue; uint32_t t = turnCost(g, h); if (t < kNever) relax(g, t + m_cost[g], false); }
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
    for (uint32_t i = 0; i < b.entry - a.entry; ++i, col += nx) if (*col < kNever) { Half g = o.entries[a.entry + i]; relax(g, *col - m_cost[h] + m_cost[g], true); }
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

RouteResult Router::route(Pt from, Pt to, double heading, RouteOptions const& o, std::span<std::pair<Half, uint32_t> const> extra) {
  weigh(o); settled = 0;
  // The weights are changed for this one search and always put back.
  struct Restore { std::vector<uint32_t>& w; std::vector<std::pair<Half, uint32_t>> old; ~Restore() { for (auto i = old.size(); i--;) w[old[i].first] = old[i].second; } } restore{*m_weights, {}};
  restore.old.reserve(extra.size()); for (auto [h, c] : extra) if (h < m_weights->size() && (*m_weights)[h] < kNever) { auto& w = (*m_weights)[h]; restore.old.push_back({h, w}); w += std::min(c, 2000000u); }
  next(m_f); next(m_b);
  auto a = snap(from, 3000, 4), b = snap(to, 3000, 4); if (a.empty() || b.empty()) return {};
  // Several candidates only if they are about equally near.
  auto trim = [](std::vector<Snap>& s) { double lim = s[0].metres + 12; std::erase_if(s, [&](Snap const& x) { return x.metres > lim; }); };
  trim(a); trim(b);
  Queue qf, qb; uint32_t best = kNever, bestF = kRoot; bool direct = false;
  // Cells with a start or destination road are searched road by road, all others are jumped at the highest possible level.
  std::vector<uint32_t> ends; bool const jump = overlay && !overlay->empty() && m_o == RouteOptions{};
  if (jump) for (auto* v : {&a, &b}) for (auto const& s : *v) { ends.push_back(m_r.edges[s.edge].from); ends.push_back(m_r.edges[s.edge].to); }
  if (jump) { for (auto const& [h, c] : restore.old) { ends.push_back(m_r.edges[h >> 1].from); ends.push_back(m_r.edges[h >> 1].to); } }  // the shortcuts do not know these costs
  std::vector<std::vector<uint32_t>> slow(jump ? overlay->levels.size() : 0); for (size_t l = 0; l < slow.size(); ++l) { for (uint32_t e : ends) slow[l].push_back(overlay->cell(int(l), e)); std::sort(slow[l].begin(), slow[l].end()); slow[l].erase(std::unique(slow[l].begin(), slow[l].end()), slow[l].end()); }
  auto levelAt = [&](uint32_t node) {
    if (!jump) return -1;
    for (int l = int(overlay->levels.size()); l--;) if (!std::binary_search(slow[size_t(l)].begin(), slow[size_t(l)].end(), overlay->cell(l, node))) return l;
    return -1;
  };
  auto relax = [&](bool back, uint32_t h, uint32_t cost, uint32_t parent) {
    Side& s = back ? m_b : m_f; if (s.has(h) && s.label[h].cost <= cost) return;
    s.stamp[h] = s.now; s.label[h] = {cost, parent}; (back ? qb : qf).push({cost, h});
    Side const& t = back ? m_f : m_b; if (t.has(h)) if (uint64_t c = uint64_t(cost) + t.label[h].cost - m_cost[h]; c < best && !(m_f.label[h].parent == kRoot && m_b.label[h].parent == kRoot)) { best = uint32_t(c); bestF = h; direct = false; }
  };
  auto off = [](double m) { return uint32_t(m * 30); };  // walking distance to the road counts a little
  for (auto const& s : a) for (uint32_t d = 0; d < 2; ++d) {
    Half h = s.edge * 2 + d; if (m_cost[h] >= kNever) continue; double left = d ? s.along : 1 - s.along; uint32_t c = uint32_t(m_cost[h] * left) + off(s.metres);
    if (heading >= 0) { std::vector<Pt> pts; m_r.shape(h, pts); size_t k = 0; double bd = 1e18; for (size_t i = 0; i + 1 < pts.size(); ++i) { double q = std::hypot(double(pts[i].x + pts[i + 1].x) / 2 - s.p.x, double(pts[i].y + pts[i + 1].y) / 2 - s.p.y); if (q < bd) { bd = q; k = i; } }
      double br = std::atan2(double(pts[k + 1].x) - pts[k].x, double(pts[k].y) - pts[k + 1].y) * 57.29578; double df = std::abs(std::remainder(br - heading, 360)); if (df > 100) c += 6000; }
    relax(false, h, c, kRoot);
    for (auto const& t : b) if (t.edge == s.edge) { double e = d ? 1 - t.along : t.along, st = d ? 1 - s.along : s.along; if (e >= st) { uint32_t w = c - uint32_t(m_cost[h] * left) + uint32_t(m_cost[h] * (e - st)) + off(t.metres); if (w < best) { best = w; bestF = h; direct = true; } } }
  }
  for (auto const& s : b) for (uint32_t d = 0; d < 2; ++d) { Half h = s.edge * 2 + d; if (m_cost[h] < kNever) relax(true, h, uint32_t(m_cost[h] * (d ? 1 - s.along : s.along)) + off(s.metres), kRoot); }
  while (!qf.empty() || !qb.empty()) {
    uint32_t tf = qf.empty() ? kNever : qf.top().first, tb = qb.empty() ? kNever : qb.top().first;
    if (uint64_t(tf) + tb >= best || (tf == kNever && tb == kNever)) break;
    bool const back = tb < tf; auto& q = back ? qb : qf; auto [c, h] = q.top(); q.pop(); if (c != (back ? m_b : m_f).label[h].cost) continue;
    ++settled;
    leave(h, levelAt(back ? m_r.tail(h) : m_r.head(h)), back, [&, c = c, h = h](Half g, uint32_t w, bool j) { relax(back, g, c + w, h | (j ? kJump : 0)); });
  }
  if (best >= kNever) return {};
  // Collect the found chain, then replace every jump by the roads it stands for.
  struct Step { Half h; bool jump; bool back; }; std::vector<Step> chain;
  for (uint32_t h = bestF; h != kRoot;) { uint32_t p = m_f.label[h].parent; chain.push_back({h, p != kRoot && (p >> 31), false}); h = p == kRoot ? kRoot : p & ~kJump; }
  std::reverse(chain.begin(), chain.end());
  if (!direct) for (uint32_t h = bestF, p = m_b.label[h].parent; p != kRoot; p = m_b.label[h].parent) { bool j = p >> 31; h = p & ~kJump; chain.push_back({h, j, true}); }
  std::vector<Half> path; for (size_t i = 0; i < chain.size(); ++i) { if (chain[i].jump) { Half f = chain[i - 1].h; unpack(f, chain[i].h, levelAt(m_r.head(f)), path); } else path.push_back(chain[i].h); }
  RouteResult res; res.cost = best; auto where = [](std::vector<Snap> const& s, Half h, double dflt) { for (auto const& x : s) if (x.edge == h >> 1) return h & 1 ? 1 - x.along : x.along; return dflt; };
  for (size_t i = 0; i < path.size(); ++i) {
    RoutePart p{path[i], i ? 0 : where(a, path[i], 0), i + 1 < path.size() ? 1 : where(b, path[i], 1), 0};
    auto const& at = m_r.attr(p.half); double full = m_r.length(p.half) * 3.6 / edgeSpeed(at, p.half & 1, m_r.edges[p.half >> 1].curve);  // real time, without detour penalties
    if (at.cls == Ferry || at.cls == CarTrain) full = (at.minutes ? at.minutes * 60.0 : full) + 900;
    p.seconds = full * (p.to - p.from) + m_r.signals(p.half) * 6;
    if (i) { uint32_t t = turnCost(path[i - 1], path[i]); if (t >= 30000 && t < kNever) t -= 30000; p.seconds += t / 100.0; }
    res.seconds += p.seconds; res.metres += m_r.length(p.half) * (p.to - p.from); res.parts.push_back(p);
  }
  return res;
}
}  // namespace viaro
