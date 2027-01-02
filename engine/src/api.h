// What an app needs, in one place: an open region and a trip through it. Answers are JSON or plain numbers.
#pragma once
#include "cameras.h"
#include "platforms.h"
#include "guide.h"
#include "net.h"
#include "search.h"
#include "traffic.h"
#include "zones.h"
#include <atomic>
#include <mutex>
namespace viaro {
class Region {
public:
  bool covers(double lat, double lon) const { Pt p = project(lat, lon); return covers(p); }
  bool covers(Pt p) const { return pack.has(10, uint32_t(p.x) >> (kWorldBits - 10), uint32_t(p.y) >> (kWorldBits - 10)); }
  // Finer than covers(): the tiles of a region reach a little over its border.
  bool detailed(double lat, double lon) const { Pt p = project(lat, lon); int const x = p.x >> (kWorldBits - 14), y = p.y >> (kWorldBits - 14); for (int i = -1; i < 2; ++i) for (int j = -1; j < 2; ++j) if (x + i >= 0 && y + j >= 0 && pack.has(14, uint32_t(x + i), uint32_t(y + j))) return true; return false; }
  explicit Region(std::string const& path) : pack(path), roads(pack), overlay(pack, roads), search(pack), paths(pack, true), zones(readZones(pack.section("zones"))) {}
  Pack const pack; Roads const roads; Overlay const overlay; Search const search; Roads const paths; std::vector<MapZone> const zones;  // paths: for bicycle and foot, empty when made without
  std::vector<Hit> hits(std::string_view q, Pt near, size_t limit) const;                    // names and addresses
  std::string find(std::string_view q, double lat, double lon, size_t limit) const;
  std::string nearest(std::string_view classes, double lat, double lon, size_t limit) const;  // "fuel,charging"
  std::string address(double lat, double lon, double maxMetres) const;                       // the nearest house number, "" when there is none
  std::string describe(double lat, double lon, double maxMetres) const;                      // "" when nothing is there
  std::string roadAt(double lat, double lon, double heading) const;                          // name and limit of the road driven on
  bool hasPlatforms() const { return !pack.section("plat").empty(); }
  bool platform(double lat, double lon, std::string_view number, uint32_t uic, bool rail, double& la, double& lo) const { Pt q; if (!findPlatform(pack.section("plat"), project(lat, lon), number, uic, rail, q)) return false; unproject(q, la, lo); return true; }
  bool hasCameras() const { return !pack.section("cams").empty(); }                          // false: made by an older version
  std::mutex mutable routing; std::unique_ptr<Router> mutable router;                        // made when first needed
  Router& ready() const;
};
// All loaded regions as one road network. Made once for a set of regions, then used for every route.
class Atlas {
public:
  explicit Atlas(std::vector<std::shared_ptr<Region const>> r, bool paths = false);  // without those that have no roads
  std::vector<std::shared_ptr<Region const>> regions; std::vector<Roads const*> roads; std::unique_ptr<Net> net;
};
class Trip;
// A line somebody wants to follow, laid onto the roads and paths of the map.
class Tour {
public:
  Tour(std::shared_ptr<Atlas const> a, std::vector<double> const& line, RouteOptions const& o);  // lat, lon, ...; throws Error when there is nothing to follow
  Tour(std::shared_ptr<Atlas const> a, std::vector<RoutePart> parts, RouteOptions const& o);
  explicit Tour(Trip const& t);
  std::shared_ptr<Atlas const> atlas; RouteOptions options; std::vector<Pt> pts; std::vector<double> dist;  // the line, and metres from its start
  std::vector<RoutePart> parts; std::vector<double> at;  // the roads, and where on the line each begins
  double missing = 0;  // metres of the line for which the map has no way
  size_t find(Pt p, double done) const;  // the part to go on with from here, when `done` metres of the line are behind
private:
  void match();
};
class Trip {
public:
  // Along a tour. points: here, and places to go to first. done: metres of the tour that are behind.
  Trip(Tour const& tour, std::vector<double> const& points, double heading, double done, Trip const* before);
  Trip(std::shared_ptr<Region const> r, std::vector<double> const& points, double heading, RouteOptions const& o, std::shared_ptr<TrafficNow const> traffic = nullptr, std::vector<double> const& areas = {}) : Trip(std::make_shared<Atlas const>(std::vector{std::move(r)}), points, heading, o, std::move(traffic), areas) {}
  // points: lat, lon, ... start, stops, destination. Throws Error with "no route" when there is none.
  // areas: for each place after the start 0, or the metres around it that are enough to come through (never the last).
  Trip(std::shared_ptr<Atlas const> all, std::vector<double> const& points, double heading, RouteOptions const& o, std::shared_ptr<TrafficNow const> traffic = nullptr, std::vector<double> const& areas = {}, Trip const* before = nullptr, std::vector<Trip const*> const& unlike = {});
  // unlike: routes that are known already; the new one stays off their roads where that costs little.
  // before: the trip that was left by mistake; by bicycle and on foot the new one does not say the same again, and does not insist on turning back.
  // Messages ahead of the driver as JSON; `new` marks those the route was not calculated with.
  std::string troubles(TrafficNow const& t, double at) const;
  std::string json() const;  // with "cams": [[metres from the start, limit, number], ...]
  std::vector<double> line() const;                                     // lat, lon, metres from the start, ...
  std::string update(Fix const& f); std::string tick(double time);
  std::string along(std::string_view classes, double fromMetres, size_t limit) const;
  Guide const& guide() const { return *m_guide; }
  std::vector<RoutePart> const& parts() const { return m_parts; }
  double shared(Trip const& o) const;  // metres of this route on roads of the other one
  std::shared_ptr<Atlas const> atlas() const { return m_all; }
  double up() const { return m_up; }
  static std::atomic<int64_t> clock;  // seconds since 1970 instead of now, for tests
private:
  void straighten(RouteResult& r, Trip const& o) const; std::vector<RoutePart> m_parts;
  void turnRound(Mode m, double heading); void equip(RouteResult const& all, Mode m);
  double m_join = 0, m_base = 0, m_tour = 0;  // following a tour: where on this trip it begins, where on the tour that is, and its length
  std::string fees() const;  // tolls and charged zones on the way, as JSON
  std::shared_ptr<Atlas const> m_all; std::unique_ptr<Guide> m_guide; std::mutex mutable m_m; std::unique_ptr<Navigator> m_nav; double m_up = 0, m_down = 0; int m_ignored = 0; bool m_round = false; std::vector<std::string> m_known; std::string m_avoided; std::vector<CameraAhead> m_cams; std::vector<std::shared_ptr<Region const>> m_used;
};
// Up to two other ways from the same start to the same place, worth choosing between: clearly different, and not much slower.
std::vector<std::shared_ptr<Trip>> otherWays(Trip const& best, std::vector<double> const& points, double heading, RouteOptions const& o, std::shared_ptr<TrafficNow const> traffic);
// Up to three round trips from here of about this length, the best first. flat: rather without hills. Another seed gives others.
std::vector<std::shared_ptr<Trip>> roundTrips(std::shared_ptr<Atlas const> atlas, double lat, double lon, double metres, RouteOptions const& o, bool flat, uint32_t seed);
}  // namespace viaro
