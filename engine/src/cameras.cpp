#include "cameras.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
namespace viaro {
namespace {
constexpr double kBeside = 35;  // metres
double toSegment(double px, double py, double ax, double ay, double bx, double by, double* k = nullptr) {
  double const dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((px - ax) * dx + (py - ay) * dy) / l, 0., 1.) : 0;
  if (k) *k = t; return std::hypot(px - ax - t * dx, py - ay - t * dy);
}
}  // namespace

uint32_t cameraLimit(std::string_view s) {
  uint32_t v = 0; size_t i = 0; for (; i < s.size() && i < 3 && s[i] >= '0' && s[i] <= '9'; ++i) v = v * 10 + uint32_t(s[i] - '0');
  if (s.find("mph") != s.npos) v = uint32_t(std::lround(v * 1.609344)); else if (i < s.size() && s[i] != ' ') return 0;
  return v >= 5 && v <= 200 ? v : 0;
}

std::vector<CameraAhead> camerasOn(Pack const& pack, Guide const& g, Roads const& roads, Router const& router) {
  std::vector<CameraAhead> out; auto const s = pack.section("cams"); size_t const n = s.size() / sizeof(Camera); if (!n || g.pts.size() < 2) return out;
  std::vector<Camera> cams(n); std::memcpy(cams.data(), s.data(), n * sizeof(Camera));
  constexpr int kShift = 8; auto key = [](int32_t x, int32_t y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); };
  std::unordered_map<uint64_t, std::vector<uint32_t>> grid; for (uint32_t i = 0; i < n; ++i) grid[key(cams[i].x >> kShift, cams[i].y >> kShift)].push_back(i);
  struct Best { double d, at; }; std::unordered_map<uint32_t, Best> best;
  for (size_t i = 1; i < g.pts.size(); ++i) {
    Pt const a = g.pts[i - 1], b = g.pts[i]; double const m = metresPerUnit(a.y); int32_t const r = int32_t(kBeside / m) + 1;
    // Long straight pieces are cut, so that only cells along the line are visited.
    int const parts = 1 + std::max(std::abs(b.x - a.x), std::abs(b.y - a.y)) / (4 << kShift);
    for (int q = 0; q < parts; ++q) {
      auto mid = [&](int32_t u, int32_t v, int k) { return int32_t(u + (int64_t(v) - u) * k / parts); };
      int32_t const x0 = mid(a.x, b.x, q), y0 = mid(a.y, b.y, q), x1 = mid(a.x, b.x, q + 1), y1 = mid(a.y, b.y, q + 1);
      for (int32_t cx = (std::min(x0, x1) - r) >> kShift; cx <= (std::max(x0, x1) + r) >> kShift; ++cx) for (int32_t cy = (std::min(y0, y1) - r) >> kShift; cy <= (std::max(y0, y1) + r) >> kShift; ++cy)
        if (auto it = grid.find(key(cx, cy)); it != grid.end()) for (uint32_t c : it->second) {
          double t; double const d = toSegment(cams[c].x, cams[c].y, a.x, a.y, b.x, b.y, &t) * m; if (d > kBeside) continue;
          auto [e, fresh] = best.try_emplace(c, Best{d, 0}); if (fresh || d < e->second.d) e->second = {d, g.dist[i - 1] + (g.dist[i] - g.dist[i - 1]) * t};
        }
    }
  }
  for (auto const& [c, b] : best) {
    // It stands beside another road, such as the other carriageway or a bridge: not for us.
    // Service lanes and tracks do not count, they often run along the road the camera is meant for.
    bool other = false; for (auto const& s : router.snap({cams[c].x, cams[c].y}, kBeside + 5, 6)) { uint8_t const k = roads.attr(s.edge * 2).cls; if (k != Service && k != Track && k != Ferry) { other = s.metres + 4 < b.d; break; } }
    if (other) continue;
    out.push_back({b.at, cams[c].limit, c});
  }
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.at < b.at; });
  // Often one box is entered twice, or one per lane.
  std::vector<CameraAhead> one; for (auto const& c : out) if (one.empty() || c.at - one.back().at > 60) one.push_back(c); else if (!one.back().limit) one.back().limit = c.limit;
  return one;
}
}  // namespace viaro
