// Finished vector tiles from several sources put together: regions that meet at a border, and the world map around them.
#pragma once
#include "nodestore.h"
namespace viaro {
std::string mergeTiles(std::vector<std::string> const& tiles);
// Leaves out what lies completely in `covered` places, except the sea. Positions are world units (kWorldBits).
std::string withoutCovered(std::string_view tile, int z, uint32_t x, uint32_t y, std::function<bool(Pt)> const& covered);
}  // namespace viaro
