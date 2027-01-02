#pragma once
#include "heights.h"
#include "overlay.h"
#include <memory>
namespace viaro {
struct RouteOptions { bool noMotorway = false, noToll = false, noFerry = false, noUnpaved = false; Mode mode = Mode::Car; uint16_t back = 0; auto operator<=>(RouteOptions const&) const = default; };  // back: seconds that turning round at the start counts, 0: the usual

struct Snap { uint32_t edge; double along; Pt p; double metres; };  // along: 0..1 from the edge's start

struct RoutePart { Half half; double from, to; double seconds; uint32_t layer = 0; };  // layer: which of several networks;  // from/to: 0..1 in driving direction; seconds include the turn into it
struct RouteResult { std::vector<RoutePart> parts; double seconds = 0, metres = 0; uint32_t cost = 0; double up = 0, down = 0; size_t pass = 0; };  // up, down: metres of climbing, bicycle and foot only; pass: the first road in the area asked for
// A region to come through on the way, without a fixed place: any bigger road in this circle will do.
struct Area { Pt middle; double metres; };
// Go on from the middle of a road that is being driven on, in its direction.
struct Going { uint32_t layer; Half half; double at; };  // at: 0..1 in driving direction

class Router;
// Where a drive can change over between networks. go: from mine to other; come: from other to mine.
// Same: one road that both know. Next: the earlier road ends on the later one, of which `part` lies ahead from there (1: all).
// via: how the earlier network calls the start of that piece, kNoHalf when it does not know it; turn: cost of turning into it.
constexpr Half kNoHalf = UINT32_MAX;
struct Link { enum Kind : uint8_t { Same, Next }; Half mine, other; uint16_t layer; bool go, come; Kind kind; float part; uint32_t turn; Half via; uint32_t back; };  // back: the same link in the other list
// One of several networks that are searched together. shut: per overlay cell, 1 when it holds links and must not be jumped over.
struct NetLayer { Router* router; std::vector<Link> links; std::vector<uint8_t> shut; };
using Extra = std::vector<std::pair<Half, uint32_t>>;  // roads that cost more right now, in 1/100 s
RouteResult routeAcross(std::span<NetLayer> layers, Pt from, Pt to, double heading, RouteOptions const& o, std::span<Extra const> extra, size_t& settled, Area const* area = nullptr, Going const* going = nullptr);

class Router {
  struct Label { uint32_t cost, parent; };
  // Labels of one search. Old ones are recognised by their stamp, so nothing is cleared between searches.
  struct Side { ZeroArray<Label> label; ZeroArray<uint32_t> stamp; uint32_t now = 0; bool has(uint32_t h) const { return stamp[h] == now; } };
public:
  explicit Router(Roads const& r, Router const* shareWeights = nullptr);
  Overlay const* overlay = nullptr;            // optional; used while the default options apply
  // Best places on the network for a position. heading: degrees or < 0.
  std::vector<Snap> snap(Pt p, double maxMetres, size_t count = 1) const;
  // Cheapest route; empty when there is none. heading (degrees, < 0 unknown) avoids starting with a U-turn.
  // extra: roads that cost more right now (1/100 s): closures and jams. Must not hold a road twice.
  RouteResult route(Pt from, Pt to, double heading, RouteOptions const& o, std::span<std::pair<Half, uint32_t> const> extra = {}, Area const* area = nullptr);
  std::vector<uint32_t> inside(Area const& a) const;  // roads that count as coming through, sorted; the nearest ones when there are none
  double climb(Half h) const;                  // metres from its start to its end, 0 when unknown
  uint32_t turnCost(Half a, Half b) const;     // 1/100 s; kNever when not allowed
  void weighAll() { for (Half h = 0; h < m_r.edges.size() * 2; ++h) cost(h); }  // needed before several routers share the weights
  static constexpr uint32_t kNever = UINT32_MAX / 4, kRoot = UINT32_MAX, kJump = 1u << 31;
  size_t settled = 0;                          // work done by the last search
  // Overlay building: cheapest costs from entering road h through cell c to each of its exits.
  void through(int level, uint32_t c, Half h, std::span<uint32_t> toExits);
private:
  friend RouteResult routeAcross(std::span<NetLayer>, Pt, Pt, double, RouteOptions const&, std::span<Extra const>, size_t&, Area const*, Going const*);
  struct Weights { ZeroArray<uint32_t> w; };  // worked out when first looked at; 0: not yet
  uint32_t cost(Half h) const { uint32_t& x = m_weights->w[h]; return x ? x : x = price(h); }
  uint32_t price(Half h) const;
  uint32_t m_seen = 0;                         // state of the heights the weights were made with
  void weigh(RouteOptions const& o);
  std::vector<uint8_t> const& ferryCells();    // cells with ferries: their shortcuts may come from a version that counted the waiting differently
  std::vector<uint8_t> const& avoidedCells();  // cells with roads that the options avoid: their shortcuts do not hold
  void release();                              // gives the memory of the last searches back
  void next(Side& s);
  template <class Relax> void leave(Half h, int level, bool backward, Relax&& relax) const;  // steps of the search from one road
  void unpack(Half from, Half to, int level, std::vector<Half>& out);
  Roads const& m_r; RouteOptions m_o; std::shared_ptr<Weights> m_weights; std::vector<uint8_t> m_avoid, m_ferry; Side m_f, m_b, m_u; size_t m_touched = 0;
};
// A route that begins against the driving direction: adds the way to a place for turning round.
void turnFirst(Roads const& r, Router const& q, RouteResult& res, double heading);
double edgeSpeed(RoadAttr const& a, int dir, uint8_t curve, Mode mode = Mode::Car);  // expected km/h
// Degrees from road a into road b as someone sees it: where the next 20 m lead, not the first step. > 0: right.
int seenAngle(Roads const& r, Half a, Half b);
inline bool usable(RoadAttr const& a, int dir, Mode m) { return a.flags & (m == Mode::Car ? (dir ? Backward : Forward) : m == Mode::Foot ? Foot : (dir ? BikeBackward : BikeForward)); }
}  // namespace viaro
