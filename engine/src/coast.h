// Sea and land near the shore. OSM only has the shoreline itself (water on its right), so the surfaces are built per tile.
#pragma once
#include "geom.h"
namespace viaro {
struct CoastTile { uint32_t x, y; bool shore, sea; std::vector<Line> water, islands; };  // shore: has shoreline; else all sea or all land
// `ways` in units of the zoom level's tiles, `bits`: size of a tile. Tiles where the line breaks off (edge of a region) are left out.
std::vector<CoastTile> coastTiles(std::vector<Line> const& ways, int bits, int buffer, double tolerance, int reach);
std::vector<Line> joinLines(std::vector<Line> parts);  // end to start, keeps the direction
}  // namespace viaro
