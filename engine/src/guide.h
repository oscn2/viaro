// From a route to driving instructions, and from GPS positions to the current instruction.
#pragma once
#include "router.h"
#include "scene.h"
#include <atomic>
namespace viaro {
enum class Turn : uint8_t { Straight, SlightLeft, Left, SharpLeft, SlightRight, Right, SharpRight, UTurn, KeepLeft, KeepRight, ExitLeft, ExitRight, Merge, Roundabout, Ferry, CarTrain, Arrive };
extern char const* const kTurnNames[];
struct Lane { uint16_t arrows = 0; bool use = false; };  // bits: see laneArrows
enum LaneArrow : uint16_t { ALeft = 1, ASlightLeft = 2, ASharpLeft = 4, AThrough = 8, ARight = 16, ASlightRight = 32, ASharpRight = 64, AReverse = 128, AMergeLeft = 256, AMergeRight = 512 };
std::vector<Lane> parseLanes(std::string_view turnLanes);

struct Sign { std::string to, ref; bool motorway = false, trunk = false; };  // to: "Bern;Olten"; trunk: a main road that is no motorway, British signs show that
struct Side { double back; uint8_t kind; };  // what the driver sees before or behind a turn, metres before it (negative: behind): 0 a street on the same side, 1 something that may look like one, 2 traffic lights
struct Maneuver {
  Turn turn; double at = 0; double laneStart = 0;                      // metres from the start; laneStart < at for exit lanes
  int exit = 0, angle = 0; std::string name, ref, exitRef, exitName;   // exit: number in a roundabout
  Sign sign, other; std::vector<Lane> lanes; bool lanesGuessed = false, needed = false; double alone = 1e9; Scene scene{}; std::string way; std::vector<Side> sides; bool end = false;  // alone: metres back to a place where the same words would fit too; needed: another road goes straighter here
};
struct LaneHint { double at; std::vector<Lane> lanes; Sign through, exit; std::string exitRef, exitName; };  // no manoeuvre, but choose the right lane
struct Stretch { double from; uint8_t cls, limit; uint16_t flags; std::string_view name, ref, hours{}; uint8_t direction = 0; };  // texts lie in the region files

class Guide {  // immutable; one per route
public:
  Guide(std::span<Roads const* const> layers, RouteResult const& route, std::vector<double> const& stops, std::vector<uint8_t> const& quiet = {}, Mode mode = Mode::Car);  // quiet: 1 for stops where nobody arrives, areas driven through
  Guide(Roads const& r, RouteResult const& route, std::vector<double> const& stops);
  std::vector<Pt> pts; std::vector<double> dist, time;  // cumulative metres and seconds per point
  std::vector<Maneuver> turns; std::vector<LaneHint> hints; std::vector<Stretch> stretches; std::vector<double> stops;
  Mode mode = Mode::Car;
  double metres() const { return dist.empty() ? 0 : dist.back(); }
  double seconds() const { return time.empty() ? 0 : time.back(); }
  Stretch const& stretch(double at) const;
  bool covered(double at) const;  // in a tunnel long enough for the map to turn dark
  Pt pointAt(double at, double* bearing = nullptr) const;
  double timeAt(double at) const;
  std::string json() const;
};

struct Fix { double lat, lon, speed, bearing, accuracy, time; };  // speed, bearing < 0 when unknown; time in seconds
struct Said { Pt p; Turn turn; int metres; double time; };       // what was said, for the next route after a wrong turn
struct Spoken { int turn, metres, then; std::string way{}; };                       // turn -1: just go straight on; metres 0: now; then: a second turn right after, or -1
struct State {
  double at = 0; Pt p{}; double bearing = 0; bool offRoute = false, estimated = false, arrived = false, covered = false; int stopsLeft = 0;
  int next = -1; double toNext = 0; bool inLane = false; int hint = -1; double toHint = 0; double left = 0, seconds = 0; Stretch road{}; std::vector<Spoken> say;
};
class Navigator {
public:
  explicit Navigator(Guide const& g) : m_g(g), m_said(g.turns.size(), -1) {}
  State update(Fix const& f);
  State tick(double time);  // no position arrived: move on along the route (tunnel)
  static std::string json(State const& s);
  void adopt(std::vector<Said> s) { m_log = std::move(s); m_fresh = true; }  // the route replaces another one on the way
  double speed() const { return m_speed; }
  std::vector<Said> const& log() const { return m_log; }
  double reached() const { return m_at; }
  static std::atomic<bool> miles;  // where signs are in miles: instructions come at round yards and miles
private:
  State make(double time); std::string wordsAt(Maneuver const& m, double d, int level) const; struct Hit { double at, d, heading; };
  Hit nearest(Pt p, double from, double to, double bearing) const;
  Guide const& m_g; double m_at = 0, m_speed = 0, m_time = -1, m_fixTime = -1, m_since = 0; Pt m_last{}; int m_off = 0; bool m_started = false, m_est = false; std::vector<int> m_said; double m_blind = 0, m_pace = 1, m_exit = -1, m_bearing = -1; int m_next = 0; bool m_fresh = false; std::vector<Said> m_log; double m_first = -1;
  double expected(double at) const;
};
}  // namespace viaro
