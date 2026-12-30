// Several region files as one road network. Neighbouring files overlap a little: ways across the border are in both.
// A search may change over from one file into the other on such a road, or where one goes on that the other ends with.
#pragma once
#include "router.h"
#include <algorithm>
#include <map>
#include <mutex>
namespace viaro {
class Net {
public:
  struct Source { Roads const* roads; Overlay const* overlay; };
  explicit Net(std::vector<Source> const& s);
  // extra: per network. A road that is in several files must be named in each: see alike().
  RouteResult route(Pt from, Pt to, double heading, RouteOptions const& o, std::span<Extra const> extra = {}, Area const* area = nullptr, Going const* going = nullptr);
  template <class F> void alike(uint32_t layer, Half h, F&& f) const {  // f(layer, half) for the same road elsewhere
    for (uint32_t k = 0; k < m_layers.size(); ++k) if (auto i = m_twins.find({layer, k}); i != m_twins.end()) { auto const& v = i->second; auto p = std::lower_bound(v.begin(), v.end(), std::pair{h >> 1, 0u}); if (p != v.end() && p->first == h >> 1) f(k, p->second * 2 + (h & 1)); }
for (auto i = m_shared.lower_bound({layer, h}); i != m_shared.end() && i->first == std::pair{layer, h}; ++i) f(i->second.first, i->second.second);
  }
  Router const& router(size_t i) const { return *m_routers[i]; }
  size_t links() const { size_t n = 0; for (auto const& l : m_layers) n += l.links.size(); return n; }
  size_t settled = 0; std::mutex mutable busy;  // one search at a time
private:
  using Twins = std::vector<std::pair<uint32_t, uint32_t>>;  // edges, sorted by the first
  std::vector<std::unique_ptr<Router>> m_routers; std::vector<NetLayer> m_layers; std::map<std::pair<uint32_t, uint32_t>, Twins> m_twins;
  std::multimap<std::pair<uint32_t, Half>, std::pair<uint32_t, Half>> m_shared;  // roads that two files cut differently
};
}  // namespace viaro
