#pragma once
#include "common.h"
namespace viaro {
struct ImportOptions {
  std::string input, output, tempDir;  // output appears only when complete
  unsigned threads = 0;                // 0: all cores
  std::function<bool(int percent, char const* stage)> progress;  // return false to cancel
  bool paths = false;                  // also the network for bicycle and foot
  std::vector<std::string> changes{};  // daily changes since the input, oldest first
};
struct ImportStats { uint64_t nodes = 0, ways = 0, relations = 0, records = 0, tiles = 0, bytes = 0, tempBytes = 0, biggestTile = 0; };
ImportStats importRegion(ImportOptions const& o);
// The built-in world map from a text file made by tools/make_world.py; only map tiles, zoom 0 to 7.
ImportStats importWorld(ImportOptions const& o);
}  // namespace viaro
