#include "heights.h"
#include <algorithm>
namespace viaro {
Heights& heights() { static Heights h; return h; }
void Heights::put(uint32_t x, uint32_t y, std::vector<int16_t> v) {
  if (v.size() != size_t(kSize) * kSize || x >= 1u << kZoom || y >= 1u << kZoom) throw Error("wrong size of heights");
  std::unique_lock l(m_m); m_t[key(x, y)] = std::move(v); ++version;
}
double Heights::at(Pt p) const {
  constexpr int bits = kWorldBits - kZoom, cell = bits - 8; if (p.x < 0 || p.y < 0) return kUnknown;
  std::shared_lock l(m_m); auto i = m_t.find(key(uint32_t(p.x) >> bits, uint32_t(p.y) >> bits)); if (i == m_t.end()) return kUnknown;
  double const fx = std::clamp(double(p.x & ((1 << bits) - 1)) / (1 << cell) - .5, 0., kSize - 1.001), fy = std::clamp(double(p.y & ((1 << bits) - 1)) / (1 << cell) - .5, 0., kSize - 1.001);
  int const x = int(fx), y = int(fy); auto const* v = i->second.data() + y * kSize + x; double const a = fx - x, b = fy - y; if (std::min({v[0], v[1], v[kSize], v[kSize + 1]}) == kUnknown) return kUnknown;
  return (v[0] * (1 - a) + v[1] * a) * (1 - b) + (v[kSize] * (1 - a) + v[kSize + 1] * a) * b;
}
}  // namespace viaro
