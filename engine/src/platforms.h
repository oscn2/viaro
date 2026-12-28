// Platforms of trains, trams and buses with their number ("7", "B2"): taken from the raw data during the import (section "plat";
// its first entry is empty and only says that this file was made with platforms).
#pragma once
#include "common.h"
#include "geom.h"
#include "pack.h"
#include "pbf.h"
namespace viaro {
struct Platform {
  enum : uint8_t { Rail = 1, OnTrack = 2 };  // OnTrack: where the train stops, not where people stand
  int32_t x, y; uint32_t uic; uint8_t flags; char ref[11];  // uic: international number of the station, 0 unknown
  std::string_view number() const { size_t n = 0; while (n < sizeof ref && ref[n]) ++n; return {ref, n}; }
};
static_assert(sizeof(Platform) == 24);
bool isPlatform(pbf::Tags const& t);
bool isStairs(pbf::Tags const& t);  // stairs and ramps, the ways up to a platform
/// The end of a way up that lies on this platform, the closest to [middle]; [middle] when there is none. [stairs] sorted by x.
Pt wayUp(std::vector<Pt> const& stairs, Line const& ring, Pt middle);
void addPlatforms(pbf::Tags const& t, Pt p, std::vector<Platform>& out);  // one for each number, "4;7" are two
void sortPlatforms(std::vector<Platform>& v);
/// Where to go for this number at the station near p. Also understands "7A-C" (sectors). False when it is not known.
bool findPlatform(std::string_view section, Pt p, std::string_view number, uint32_t uic, bool rail, Pt& out);
}  // namespace viaro
