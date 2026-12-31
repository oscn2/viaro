// Zones where driving in costs a charge, like the middle of London.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
namespace viaro {
struct Zone {
  std::string_view name; std::span<float const> line; struct { uint8_t days; int from, to; } hours[2];  // line: lat, lon, ...; days: bit 0 Monday; minutes of the day
  int freeFrom, freeTo;                                                                                  // days without a charge around New Year, month * 100 + day
  bool charged(int minuteOfWeek, int monthDay) const; bool inside(double lat, double lon) const;
};
std::span<Zone const> zones();
}  // namespace viaro
