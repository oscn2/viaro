#pragma once
#include "nodestore.h"
namespace viaro {
using Line = std::vector<Pt>;
struct Polygon { Line outer; std::vector<Line> inner; };  // rings are closed (first == last)
struct Box { int32_t x0, y0, x1, y1; };

double ringArea2(Line const& r);                    // twice the signed area; > 0 clockwise on screen
Box bounds(Line const& l);
bool inside(Pt p, Line const& ring);
void simplify(Line const& in, double tol, Line& out);  // Douglas-Peucker; keeps end points
void clipLine(Line const& in, Box const& b, std::vector<Line>& out);
void clipRing(Line const& in, Box const& b, Line& out);  // result closed or empty
// Joins member ways into closed rings; open leftovers are dropped.
std::vector<Line> assembleRings(std::vector<Line> parts);
std::vector<Polygon> buildPolygons(std::vector<Line> outer, std::vector<Line> inner);
}  // namespace viaro
