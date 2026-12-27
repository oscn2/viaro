// Finished vector tiles from several sources put together: regions that meet at a border, and the world map around them.
#pragma once
#include "nodestore.h"
namespace viaro {
std::string mergeTiles(std::vector<std::string> const& tiles);
// Leaves out what lies completely in `covered` places, except the sea. Positions are world units (kWorldBits).
std::string withoutCovered(std::string_view tile, int z, uint32_t x, uint32_t y, std::function<bool(Pt)> const& covered);
// OSM cuts every road into short ways, up to 13000 in one tile. Here those that look the same become one feature of long lines:
// the same picture, but far less work for the map view. `tolerance` in tile units, 0: keep every point.
std::string joinLines(std::string_view tile, double tolerance);
}  // namespace viaro
