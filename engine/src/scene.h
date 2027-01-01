// What someone by bicycle or on foot sees at a crossing: all ways that lead on, and the one to take.
#pragma once
#include "router.h"
namespace viaro {
enum class WayKind : uint8_t { MainRoad, Street, Lane, Track, CyclePath, Path, Footpath, Steps };  // lane: a small service road
extern char const* const kWayNames[];
struct SeenWay { int angle; WayKind kind; bool taken = false, unpaved = false, tunnel = false, bridge = false, beside = false; std::string name; double at = 1e9; };  // angle: > 0 right; beside: a path along a bigger road that leads the same way; at: metres after the node where it leaves the line one rides on, 1e9: cannot be said
struct Scene { std::vector<SeenWay> ways; double radius = 0; bool across = false; WayKind on = WayKind::Street; };  // sorted from left to right; across: one has to cross a bigger road
// node: where it happens; in: the way one comes on; aim: where the route leaves the circle; last: the way it is on there
Scene sceneAt(Roads const& r, uint32_t node, double from, Pt aim, Half last, double radius, Mode mode, Half in);
// The words that are needed so that only one way fits, and not more.
enum class Aim : uint8_t { Left, Right, SlightLeft, SlightRight, SharpLeft, SharpRight, Straight, ForkLeft, ForkRight, CountLeft, CountRight, Between };
struct Phrase { bool any = false; Aim aim{}; int kind = -1, other = -1, count = 0; bool cross = false; };  // kind: the way to take; other: between two of these; count: the how many-th
Phrase phraseFor(Scene const& s, Mode mode);
std::string phraseKey(Phrase const& p);  // name of the recorded sentence, "" when the plain one says enough; "cross+" before it: a bigger road has to be crossed first
std::string english(Phrase const& p);  // for tests; the app has its own texts
}  // namespace viaro
