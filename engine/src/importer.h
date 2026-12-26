#pragma once
#include "common.h"
namespace viaro {
struct ImportOptions {
  std::string input, output, tempDir;  // output appears only when complete
  unsigned threads = 0;                // 0: all cores
  std::function<bool(int percent, char const* stage)> progress;  // return false to cancel
};
struct ImportStats { uint64_t nodes = 0, ways = 0, relations = 0, records = 0, tiles = 0, bytes = 0, tempBytes = 0, biggestTile = 0; };
ImportStats importRegion(ImportOptions const& o);
}  // namespace viaro
