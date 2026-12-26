// Precomputed shortcuts through areas of the map (multi-level overlay). The network is divided into nested cells;
// for every cell the file knows the cost from each road leading in to each road leading out. A search only looks at
// single roads near start and destination and jumps over all other cells. Results are identical to the plain search.
#pragma once
#include "roads.h"
namespace viaro {
class Router;
struct OverlayCell { uint32_t entry, exit, matrix; };  // start positions; the next cell's values are the ends
struct OverlayLevel { uint32_t shift, firstCell, cells, pad; };

class Overlay {
public:
  Overlay() = default;
  Overlay(Pack const& p, Roads const& r);
  bool empty() const { return levels.empty(); }
  std::span<uint32_t const> leafStart; std::span<OverlayLevel const> levels; std::span<OverlayCell const> cells;
  std::span<uint32_t const> entries, exits, matrix;
  std::vector<uint16_t> leaf;  // of every node
  uint32_t cell(int level, uint32_t node) const { return levels[size_t(level)].firstCell + (leaf[node] >> levels[size_t(level)].shift); }
  void fillLeaves(uint32_t nodeCount);
};
// Orders the nodes so that each cell is a range; returns old number -> new number and the cell starts.
std::vector<uint32_t> partition(std::vector<RoadNode> const& nodes, std::vector<RoadEdge> const& edges, std::vector<uint32_t>& leafStart, unsigned threads);
void buildOverlay(Roads const& r, std::vector<uint32_t> const& leafStart, PackWriter& out, unsigned threads);
}  // namespace viaro
