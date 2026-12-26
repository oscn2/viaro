#include "../src/importer.h"
#include "../src/pack.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sys/resource.h>
using namespace viaro;
int main(int c, char** v) try {
  std::string cmd = c > 1 ? v[1] : "";
  if (cmd == "import" && c >= 5) {
    ImportOptions o{v[2], v[3], v[4], c > 5 ? unsigned(std::atoi(v[5])) : 0, {}}; auto t0 = std::chrono::steady_clock::now(); std::string stage;
    auto sec = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    o.progress = [&](int p, char const* s) { if (stage != s) { stage = s; std::printf("%6.1fs %3d%% %s\n", sec(), p, s); std::fflush(stdout); } return true; };
    auto s = importRegion(o); rusage u{}; getrusage(RUSAGE_SELF, &u);
    std::printf("nodes %lu ways %lu relations %lu records %lu\ntiles %lu (biggest %lu KB) file %.1f MB temp %.1f MB\ntime %.1fs cpu %.1fs peak RSS %ld MB (incl. mapped files)\n",
                s.nodes, s.ways, s.relations, s.records, s.tiles, s.biggestTile >> 10, double(s.bytes) / 1e6, double(s.tempBytes) / 1e6, sec(), double(u.ru_utime.tv_sec + u.ru_stime.tv_sec), u.ru_maxrss >> 10);
    return 0;
  }
  if (cmd == "tile" && c == 6) { std::string t; if (!Pack(v[2]).tile(std::atoi(v[3]), uint32_t(std::atoi(v[4])), uint32_t(std::atoi(v[5])), t)) return 2; std::fwrite(t.data(), 1, t.size(), stdout); return 0; }
  if (cmd == "check" && c == 3) {
    Pack p(v[2]); std::string t; uint64_t n[16]{}, b[16]{}, m[16]{};
    for (size_t i = 0; i < p.tileCount(); ++i) { auto e = p.entry(i); int z = int(e.key >> 56) & 15; p.tile(z, uint32_t(e.key >> 28 & 0xfffffff), uint32_t(e.key & 0xfffffff), t); ++n[z]; b[z] += e.size; m[z] = std::max<uint64_t>(m[z], t.size()); }
    for (int z = 0; z < 16; ++z) if (n[z]) std::printf("z%-2d %7lu tiles %8.1f MB  biggest raw %lu KB\n", z, n[z], double(b[z]) / 1e6, m[z] >> 10);
    return 0;
  }
  std::fprintf(stderr, "viaro import in.osm.pbf out.viaro tempdir [threads] | tile file z x y | check file\n"); return 1;
} catch (std::exception const& e) { std::fprintf(stderr, "error: %s\n", e.what()); return 1; }
