// Lines of equal height as a vector tile, worked out on the phone from the pieces of the relief.
#pragma once
#include "common.h"
#include <span>
#include <vector>
namespace viaro {
// `heights`: (n + 4) x (n + 4) metres, row by row; the tile itself is the inner n x n, the rim makes lines meet at the edges. NAN: unknown.
// Layer "contour", per height one feature with "ele" and, for every fifth line, "main". Empty when there is nothing to draw.
std::string contourTile(std::span<float const> heights, int n, int step);
}  // namespace viaro
