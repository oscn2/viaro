// Zones where driving in costs a charge, like the middle of London.
#pragma once
#include "geom.h"
#include "pbf.h"
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
namespace viaro {
struct Zone {
  std::string_view name; std::span<float const> line; struct { uint8_t days; int from, to; } hours[2];  // line: lat, lon, ...; days: bit 0 Monday; minutes of the day
  int freeFrom, freeTo;                                                                                  // days without a charge around New Year, month * 100 + day
  bool charged(int minuteOfWeek, int monthDay) const; bool inside(double lat, double lon) const;
};
std::span<Zone const> zones();

// Zones of the map: only clean cars (a sticker, a registration), or only those with a permit, like the ZTL in Italy.
struct MapZone {
  enum Kind : uint8_t { Clean = 2, Permit = 3 }; Kind kind; std::string name, hours; std::vector<Line> rings; Box box;
  bool inside(Pt p) const;              // more than a few metres: the road along the border is still free
  bool holds(int minuteOfWeek) const;  // at that time
};
class ZoneBuilder {
public:
  static bool wanted(pbf::Tags const& t);
  void add(pbf::Tags const& t, std::vector<Polygon> const& p);  // from any thread
  std::string build();                                            // the section "zones"
private:
  std::mutex m_m; std::vector<std::string> m_all;
};
std::vector<MapZone> readZones(std::string_view section);
}  // namespace viaro
