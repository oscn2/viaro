// Fixed speed cameras: taken from the raw data during the import (section "cams"; its first entry is empty and only
// says that this file was made with cameras), matched to a route later.
#pragma once
#include "guide.h"
namespace viaro {
struct Camera { int32_t x, y; uint32_t limit; };          // km/h, 0 unknown
struct CameraAhead { double at; uint32_t limit, index; };  // metres from the start of the route
uint32_t cameraLimit(std::string_view maxspeed);           // "80", "50 mph"
std::vector<CameraAhead> camerasOn(Pack const& p, Guide const& g, Roads const& roads, Router const& router);
}  // namespace viaro
