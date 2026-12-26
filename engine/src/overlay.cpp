#include "overlay.h"
#include "router.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <queue>
namespace viaro {

std::vector<uint32_t> partition(std::vector<RoadNode> const& nodes, std::vector<RoadEdge> const& edges, std::vector<uint32_t>& leafStart, unsigned threads) {
  uint32_t const n = uint32_t(nodes.size() - 1); int depth = 0; while ((n >> depth) > 420 && depth < 16) ++depth;
  std::vector<uint32_t> adjStart(n + 2, 0), adj(edges.size() * 2);
  for (auto const& e : edges) { ++adjStart[e.from + 2]; ++adjStart[e.to + 2]; }
  for (size_t i = 2; i < adjStart.size(); ++i) adjStart[i] += adjStart[i - 1];
  for (auto const& e : edges) { adj[adjStart[e.from + 1]++] = e.to; adj[adjStart[e.to + 1]++] = e.from; }
  std::vector<uint32_t> order(n); std::iota(order.begin(), order.end(), 0u);
  struct Part { uint32_t b, e; }; std::vector<Part> parts{{0, n}}; std::vector<uint32_t> rank(n), group(n, 0);
  for (int d = 0; d < depth; ++d) {
    std::vector<Part> next(parts.size() * 2);
    parallelFor(parts.size(), threads, [&](size_t pi, unsigned) {
      auto [b, e] = parts[pi]; uint32_t const len = e - b; uint32_t const mid = b + len / 2;
      if (len < 4) { next[pi * 2] = {b, mid}; next[pi * 2 + 1] = {mid, e}; return; }
      // Try cuts in four directions and take the place where the fewest roads are cut.
      std::vector<std::pair<int64_t, uint32_t>> key(len), bestKey; uint32_t bestCut = UINT32_MAX, bestAt = len / 2;
      for (int dir = 0; dir < 4; ++dir) {
        for (uint32_t i = 0; i < len; ++i) { auto const& q = nodes[order[b + i]]; int64_t x = q.x, y = q.y; key[i] = {dir == 0 ? x : dir == 1 ? y : dir == 2 ? x + y : x - y, order[b + i]}; }
        std::sort(key.begin(), key.end()); for (uint32_t i = 0; i < len; ++i) rank[key[i].second] = i;
        int64_t cut = 0; uint32_t lo = len * 3 / 8, hi = len * 5 / 8; bool better = false;
        for (uint32_t i = 0; i < hi; ++i) {
          uint32_t v = key[i].second; for (uint32_t k = adjStart[v]; k < adjStart[v + 1]; ++k) if (uint32_t t = adj[k]; group[t] == group[v] && t != v) cut += rank[t] > i ? 1 : -1;
          if (i >= lo && uint32_t(cut) < bestCut) { bestCut = uint32_t(cut); bestAt = i + 1; better = true; }
        }
        if (better) bestKey = key;
      }
      for (uint32_t i = 0; i < len; ++i) order[b + i] = bestKey[i].second;
      next[pi * 2] = {b, b + bestAt}; next[pi * 2 + 1] = {b + bestAt, e};
    });
    parts.swap(next);
    parallelFor(parts.size(), threads, [&](size_t i, unsigned) { for (uint32_t k = parts[i].b; k < parts[i].e; ++k) group[order[k]] = uint32_t(i); });
  }
  leafStart.clear(); for (auto const& p : parts) { leafStart.push_back(p.b); std::sort(order.begin() + p.b, order.begin() + p.e); }  // inside a cell keep the old, local order
  leafStart.push_back(n);
  std::vector<uint32_t> place(n); for (uint32_t i = 0; i < n; ++i) place[order[i]] = i;
  return place;
}

void Overlay::fillLeaves(uint32_t n) {
  leaf.assign(n, 0);
  for (size_t i = 0; i + 1 < leafStart.size(); ++i) { if (leafStart[i] > leafStart[i + 1] || leafStart[i + 1] > n) throw Error("damaged road data"); std::fill(leaf.begin() + leafStart[i], leaf.begin() + leafStart[i + 1], uint16_t(i)); }
}
template <class T> static std::span<T const> spanOf(std::string_view d) { if (d.size() % sizeof(T)) throw Error("damaged road data"); return {reinterpret_cast<T const*>(d.data()), d.size() / sizeof(T)}; }
Overlay::Overlay(Pack const& p, Roads const& r) {
  if (p.section("olevels").empty()) return;
  leafStart = spanOf<uint32_t>(p.section("oleaf")); levels = spanOf<OverlayLevel>(p.section("olevels")); cells = spanOf<OverlayCell>(p.section("ocells"));
  entries = spanOf<uint32_t>(p.section("oentry")); exits = spanOf<uint32_t>(p.section("oexit")); matrix = spanOf<uint32_t>(p.section("omatrix"));
  if (cells.empty() || cells.back().entry != entries.size() || cells.back().exit != exits.size() || cells.back().matrix != matrix.size()) throw Error("damaged road data");
  fillLeaves(r.meta.nodes);
}

void buildOverlay(Roads const& r, std::vector<uint32_t> const& leafStart, PackWriter& out, unsigned threads) {
  Overlay o; o.leafStart = leafStart; o.fillLeaves(r.meta.nodes);
  uint32_t const leaves = uint32_t(leafStart.size() - 1); std::vector<OverlayLevel> levels; uint32_t total = 0;
  for (uint32_t shift : {0u, 4u, 7u, 10u, 13u}) { if (shift && (leaves >> shift) < 4) break; levels.push_back({shift, total, ((leaves - 1) >> shift) + 1, 0}); total += levels.back().cells; }
  std::vector<OverlayCell> cells(total + 1, OverlayCell{}); std::vector<uint32_t> entries, exits;
  // Roads crossing a cell border, per level. Counting first, then filling.
  auto crossing = [&](auto&& fn) {
    for (Half h = 0; h < r.edges.size() * 2; ++h) { if (!r.open(h)) continue; uint32_t a = o.leaf[r.tail(h)], b = o.leaf[r.head(h)]; if (a == b) continue;
      for (auto const& l : levels) if ((a >> l.shift) != (b >> l.shift)) fn(l.firstCell + (a >> l.shift), l.firstCell + (b >> l.shift), h); }
  };
  crossing([&](uint32_t a, uint32_t b, Half) { ++cells[a + 1].exit; ++cells[b + 1].entry; });
  for (size_t i = 1; i < cells.size(); ++i) { cells[i].entry += cells[i - 1].entry; cells[i].exit += cells[i - 1].exit;
    cells[i].matrix = cells[i - 1].matrix + (cells[i].entry - cells[i - 1].entry) * (cells[i].exit - cells[i - 1].exit); }
  entries.resize(cells.back().entry); exits.resize(cells.back().exit); std::vector<uint32_t> matrix(cells.back().matrix, Router::kNever);
  { std::vector<uint32_t> fe(total), fx(total); for (uint32_t i = 0; i < total; ++i) { fe[i] = cells[i].entry; fx[i] = cells[i].exit; } crossing([&](uint32_t a, uint32_t b, Half h) { exits[fx[a]++] = h; entries[fe[b]++] = h; }); }
  o.levels = levels; o.cells = cells; o.entries = entries; o.exits = exits; o.matrix = matrix;
  std::vector<std::unique_ptr<Router>> routers; for (unsigned i = 0; i < threads; ++i) { routers.push_back(std::make_unique<Router>(r, i ? routers[0].get() : nullptr)); routers.back()->overlay = &o; }
  routers[0]->weighAll();
  for (size_t l = 0; l < levels.size(); ++l)
    parallelFor(levels[l].cells, threads, [&](size_t k, unsigned w) {
      uint32_t c = levels[l].firstCell + uint32_t(k); auto const& a = cells[c]; auto const& b = cells[c + 1]; uint32_t const nx = b.exit - a.exit;
      for (uint32_t i = a.entry; i < b.entry; ++i) routers[w]->through(int(l), c, entries[i], {matrix.data() + a.matrix + size_t(i - a.entry) * nx, nx});
    });
  auto bytes = [](auto const& v) { return std::string_view(reinterpret_cast<char const*>(v.data()), v.size() * sizeof(v[0])); };
  out.addSection("oleaf", bytes(leafStart)); out.addSection("olevels", bytes(levels)); out.addSection("ocells", bytes(cells)); out.addSection("oentry", bytes(entries)); out.addSection("oexit", bytes(exits)); out.addSection("omatrix", bytes(matrix));
}
}  // namespace viaro
