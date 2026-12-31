// "no @ (Mo-Fr 08:15-09:15,14:45-15:45)": roads closed for cars only at certain hours, like school streets.
#pragma once
#include "pbf.h"
#include <cstdint>
#include <string>
namespace viaro {
// The hours from the tags of a road, packed; empty when it is always the same. Conditions about anything but time are left out.
std::string packHours(pbf::Tags const& t);
// direction 0 forward, 1 backward; minute of the week from Monday 0:00, local time.
bool closedAt(std::string_view hours, int direction, int minuteOfWeek);
// Minutes per week a condition like "(Mo-Sa 07:00-19:00)" holds; 0 when it is not only about time.
int weeklyMinutes(std::string_view condition);
int minuteOfWeek(int64_t secondsSince1970);  // in the time of this device
}  // namespace viaro
