#include "geom.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
namespace viaro {

double ringArea2(Line const& r) {
  double a = 0;
  for (size_t i = 1; i < r.size(); ++i)
    a += double(r[i - 1].x - r[0].x) * double(r[i].y - r[0].y) - double(r[i].x - r[0].x) * double(r[i - 1].y - r[0].y);
  return a;
}
Box bounds(Line const& l) {
  Box b{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
  for (auto p : l) { b.x0 = std::min(b.x0, p.x); b.y0 = std::min(b.y0, p.y); b.x1 = std::max(b.x1, p.x); b.y1 = std::max(b.y1, p.y); }
  return b;
}
bool inside(Pt p, Line const& r) {
  bool in = false;
  for (size_t i = 1; i < r.size(); ++i) {
    Pt a = r[i - 1], b = r[i];
    if ((a.y > p.y) != (b.y > p.y) && p.x < double(b.x - a.x) * (double(p.y) - a.y) / (double(b.y) - a.y) + a.x) in = !in;
  }
  return in;
}

void simplify(Line const& in, double tol, Line& out) {
  out.clear();
  size_t const n = in.size();
  if (n < 3 || tol <= 0) { out = in; return; }
  std::vector<char> keep(n, 0); keep[0] = keep[n - 1] = 1;
  std::vector<std::pair<size_t, size_t>> st{{0, n - 1}};
  double const t2 = tol * tol;
  while (!st.empty()) {
    auto [a, b] = st.back(); st.pop_back();
    if (b - a < 2) continue;
    double const ax = in[a].x, ay = in[a].y, dx = in[b].x - ax, dy = in[b].y - ay, len = dx * dx + dy * dy;
    double best = -1; size_t bi = a;
    for (size_t i = a + 1; i < b; ++i) {
      double px = in[i].x - ax, py = in[i].y - ay;
      if (len > 0) { double t = std::clamp((px * dx + py * dy) / len, 0.0, 1.0); px -= t * dx; py -= t * dy; }
      double d = px * px + py * py;
      if (d > best) { best = d; bi = i; }
    }
    if (best > t2) { keep[bi] = 1; st.push_back({a, bi}); st.push_back({bi, b}); }
  }
  for (size_t i = 0; i < n; ++i) if (keep[i]) out.push_back(in[i]);
}

static int32_t lerp(int32_t a0, int32_t a1, int32_t b0, int32_t b1, int32_t b) {
  return int32_t(std::lround(a0 + (double(a1) - a0) * (double(b) - b0) / (double(b1) - b0)));
}

void clipLine(Line const& in, Box const& b, std::vector<Line>& out) {
  Line cur;
  auto flush = [&] { if (cur.size() > 1) out.push_back(std::move(cur)); cur.clear(); };
  for (size_t i = 1; i < in.size(); ++i) {
    double t0 = 0, t1 = 1; Pt p = in[i - 1], q = in[i];
    double dx = double(q.x) - p.x, dy = double(q.y) - p.y;
    auto edge = [&](double d, double num) {  // Liang-Barsky
      if (d == 0) return num >= 0;
      double t = num / d;
      if (d < 0) { if (t > t1) return false; t0 = std::max(t0, t); }
      else { if (t < t0) return false; t1 = std::min(t1, t); }
      return true;
    };
    if (!edge(-dx, double(p.x) - b.x0) || !edge(dx, double(b.x1) - p.x) ||
        !edge(-dy, double(p.y) - b.y0) || !edge(dy, double(b.y1) - p.y)) { flush(); continue; }
    auto at = [&](double t) { return Pt{int32_t(std::lround(p.x + t * dx)), int32_t(std::lround(p.y + t * dy))}; };
    Pt s = t0 > 0 ? at(t0) : p, e = t1 < 1 ? at(t1) : q;
    if (t0 > 0) flush();
    if (cur.empty()) cur.push_back(s);
    if (!(cur.back() == e)) cur.push_back(e);
    if (t1 < 1) flush();
  }
  flush();
}

void clipRing(Line const& in, Box const& b, Line& out) {
  Line tmp; out = in;
  if (!out.empty() && out.front() == out.back()) out.pop_back();
  for (int side = 0; side < 4 && !out.empty(); ++side) {
    tmp.clear();
    bool const xs = side < 2; int32_t const lim = side == 0 ? b.x0 : side == 1 ? b.x1 : side == 2 ? b.y0 : b.y1;
    bool const low = side % 2 == 0;
    auto ok = [&](Pt p) { int32_t v = xs ? p.x : p.y; return low ? v >= lim : v <= lim; };
    Pt prev = out.back(); bool prevOk = ok(prev);
    for (Pt p : out) {
      bool const o = ok(p);
      if (o != prevOk) tmp.push_back(xs ? Pt{lim, lerp(prev.y, p.y, prev.x, p.x, lim)} : Pt{lerp(prev.x, p.x, prev.y, p.y, lim), lim});
      if (o) tmp.push_back(p);
      prev = p; prevOk = o;
    }
    out.swap(tmp);
  }
  out.erase(std::unique(out.begin(), out.end()), out.end());
  while (out.size() > 1 && out.front() == out.back()) out.pop_back();
  if (out.size() < 3) { out.clear(); return; }
  out.push_back(out.front());
}

std::vector<Line> assembleRings(std::vector<Line> parts) {
  std::vector<Line> rings;
  auto key = [](Pt p) { return uint64_t(uint32_t(p.x)) << 32 | uint32_t(p.y); };
  std::unordered_multimap<uint64_t, size_t> ends;
  std::vector<char> used(parts.size(), 0);
  for (size_t i = 0; i < parts.size(); ++i) {
    auto& p = parts[i];
    if (p.size() < 2) { used[i] = 1; continue; }
    if (p.front() == p.back()) { used[i] = 1; if (p.size() >= 4) rings.push_back(std::move(p)); continue; }
    ends.emplace(key(p.front()), i); ends.emplace(key(p.back()), i);
  }
  for (size_t i = 0; i < parts.size(); ++i) {
    if (used[i]) continue;
    used[i] = 1;
    Line ring = parts[i];
    while (!(ring.front() == ring.back())) {
      auto [a, b] = ends.equal_range(key(ring.back()));
      auto it = std::find_if(a, b, [&](auto const& e) { return !used[e.second]; });
      if (it == b) break;
      auto& n = parts[it->second]; used[it->second] = 1;
      if (n.front() == ring.back()) ring.insert(ring.end(), n.begin() + 1, n.end());
      else ring.insert(ring.end(), n.rbegin() + 1, n.rend());
    }
    if (ring.front() == ring.back() && ring.size() >= 4) rings.push_back(std::move(ring));
  }
  return rings;
}

std::vector<Polygon> buildPolygons(std::vector<Line> outer, std::vector<Line> inner) {
  std::vector<Polygon> res;
  for (auto& o : outer) res.push_back({std::move(o), {}});
  std::vector<Box> bb; for (auto& p : res) bb.push_back(bounds(p.outer));
  for (auto& in : inner) {
    Box ib = bounds(in);
    for (size_t i = 0; i < res.size(); ++i) {
      if (ib.x0 < bb[i].x0 || ib.y0 < bb[i].y0 || ib.x1 > bb[i].x1 || ib.y1 > bb[i].y1) continue;
      // A hole may touch its outer ring, so the majority of a few points decides.
      size_t hit = 0, n = 0, step = std::max<size_t>(1, in.size() / 5);
      for (size_t k = 0; k < in.size(); k += step, ++n) hit += inside(in[k], res[i].outer);
      if (hit * 2 > n || res.size() == 1) { res[i].inner.push_back(std::move(in)); break; }
    }
  }
  return res;
}
}  // namespace viaro
