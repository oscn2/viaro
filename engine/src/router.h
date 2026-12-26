#pragma once
#include "overlay.h"
#include <memory>
namespace viaro {
struct RouteOptions { bool noMotorway = false, noToll = false, noFerry = false, noUnpaved = false; auto operator<=>(RouteOptions const&) const = default; };

struct Snap { uint32_t edge; double along; Pt p; double metres; };  // along: 0..1 from the edge's start

struct RoutePart { Half half; double from, to; double seconds; };  // from/to: 0..1 in driving direction; seconds include the turn into it
struct RouteResult { std::vector<RoutePart> parts; double seconds = 0, metres = 0; uint32_t cost = 0; };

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
  RouteResult route(Pt from, Pt to, double heading, RouteOptions const& o, std::span<std::pair<Half, uint32_t> const> extra = {});
  uint32_t turnCost(Half a, Half b) const;     // 1/100 s; kNever when not allowed
  static constexpr uint32_t kNever = UINT32_MAX / 4, kRoot = UINT32_MAX, kJump = 1u << 31;
  size_t settled = 0;                          // work done by the last search
  // Overlay building: cheapest costs from entering road h through cell c to each of its exits.
  void through(int level, uint32_t c, Half h, std::span<uint32_t> toExits);
private:
  void weigh(RouteOptions const& o);
  void next(Side& s);
  template <class Relax> void leave(Half h, int level, bool backward, Relax&& relax) const;  // steps of the search from one road
  void unpack(Half from, Half to, int level, std::vector<Half>& out);
  Roads const& m_r; RouteOptions m_o; std::shared_ptr<std::vector<uint32_t>> m_weights; uint32_t const* m_cost = nullptr; Side m_f, m_b, m_u; size_t m_touched = 0;
};
double edgeSpeed(RoadAttr const& a, int dir, uint8_t curve);  // expected km/h
}  // namespace viaro
