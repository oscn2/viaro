// Heights of the ground, given by the app from the relief it has loaded; for bicycle and foot, where hills matter.
#pragma once
#include "nodestore.h"
#include <atomic>
#include <shared_mutex>
#include <unordered_map>
#include <vector>
namespace viaro {
class Heights {  // safe to use from several threads
public:
  static constexpr int kZoom = 11, kSize = 256, kUnknown = -32768;
  void put(uint32_t x, uint32_t y, std::vector<int16_t> metres);  // kSize x kSize values of one map tile
  bool has(uint32_t x, uint32_t y) const { std::shared_lock l(m_m); return m_t.contains(key(x, y)); }
  double at(Pt p) const;  // kUnknown where nothing is loaded
  void clear() { std::unique_lock l(m_m); m_t.clear(); ++version; }
  size_t tiles() const { std::shared_lock l(m_m); return m_t.size(); }
  std::atomic<uint32_t> version{1};
private:
  static uint32_t key(uint32_t x, uint32_t y) { return x << 16 | y; }
  std::shared_mutex mutable m_m; std::unordered_map<uint32_t, std::vector<int16_t>> m_t;
};
Heights& heights();
}  // namespace viaro
