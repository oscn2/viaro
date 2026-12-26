// Self-contained tests: viaro_test <small.osm.pbf> <tempdir>
#include "../src/geom.h"
#include "../src/importer.h"
#include "../src/pack.h"
#include "../src/schema.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <unistd.h>
using namespace viaro;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
template <class F> bool throws(F&& f) { try { f(); } catch (Error const&) { return true; } return false; }
static std::string slurp(std::string const& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void spit(std::string const& p, std::string const& d) { std::ofstream f(p, std::ios::binary); f << d; }

int main(int c, char** v) {
  if (c < 3) return 2;
  std::string const pbf = v[1], dir = v[2], out = dir + "/t.viaro";
  // geometry
  double la, lo; unproject(project(46.9480, 7.4474), la, lo); CHECK(std::abs(la - 46.9480) < 3e-6 && std::abs(lo - 7.4474) < 3e-6);
  Line sq{{0, 0}, {100, 0}, {100, 100}, {0, 100}, {0, 0}}, r; CHECK(ringArea2(sq) == 20000);
  clipRing(sq, {50, 50, 200, 200}, r); CHECK(std::abs(ringArea2(r)) == 5000 && r.front() == r.back());
  clipRing(sq, {10, 10, 20, 20}, r); CHECK(std::abs(ringArea2(r)) == 200);  // tile inside a forest
  clipRing(sq, {200, 200, 300, 300}, r); CHECK(r.empty());
  std::vector<Line> parts; clipLine({{-50, 50}, {150, 50}, {150, 60}, {-50, 60}}, {0, 0, 100, 100}, parts); CHECK(parts.size() == 2);
  auto rings = assembleRings({{{0, 0}, {9, 0}}, {{9, 9}, {9, 0}}, {{9, 9}, {0, 9}, {0, 0}}, {{50, 50}, {60, 60}}}); CHECK(rings.size() == 1 && rings[0].size() == 5);
  auto polys = buildPolygons({sq, {{200, 0}, {300, 0}, {300, 100}, {200, 0}}}, {{{10, 10}, {20, 10}, {20, 20}, {10, 10}}}); CHECK(polys[0].inner.size() == 1 && polys[1].inner.empty());
  // tags
  CHECK(parseMetres("12.5 m", 0) == 12.5); CHECK(std::abs(parseMetres("10 ft", 0) - 3.048) < 1e-9); CHECK(parseMetres("high", 7) == 7);
  pbf::Tags t{{{"highway", "motorway_link"}, {"ref", "A1"}}}; std::vector<Feature> f; lineFeatures(t, false, f); CHECK(f.size() == 1 && f[0].minZoom == 11);
  // import, twice with different thread counts: identical files
  importRegion({pbf, out, dir, 4, {}}); importRegion({pbf, dir + "/t1.viaro", dir, 1, {}});
  Pack a(out), b(dir + "/t1.viaro"); CHECK(a.tileCount() > 100 && a.tileCount() == b.tileCount()); std::string x, y;
  for (size_t i = 0; i < a.tileCount(); ++i) { auto k = a.entry(i).key; int z = int(k >> 56); uint32_t tx = uint32_t(k >> 28) & 0xfffffff, ty = uint32_t(k) & 0xfffffff; CHECK(a.tile(z, tx, ty, x) && b.tile(z, tx, ty, y) && x == y); }
  CHECK(!a.tile(14, 1, 1, x));
  // cancel keeps the old file and leaves nothing behind
  std::string const before = slurp(out); bool cancelled = false;
  try { importRegion({pbf, out, dir, 4, [](int p, char const*) { return p < 50; }}); } catch (Cancelled const&) { cancelled = true; }
  CHECK(cancelled && slurp(out) == before && ::access((out + ".part").c_str(), F_OK) != 0);
  // damaged region files: an error, never a crash
  std::mt19937 rnd(1); std::string const bad = dir + "/bad"; int noticed = 0;
  for (int i = 0; i < 150; ++i) {
    std::string d = before; if (i % 3 == 0) d.resize(rnd() % d.size()); else for (int k = 0; k < 20; ++k) d[rnd() % d.size()] ^= char(1 + rnd() % 255);
    spit(bad, d); noticed += throws([&] { Pack p(bad); for (size_t k = 0; k < p.tileCount(); ++k) { auto e = p.entry(k).key; p.tile(int(e >> 56), uint32_t(e >> 28) & 0xfffffff, uint32_t(e) & 0xfffffff, x); } });
  }
  CHECK(noticed == 150); CHECK(throws([] { Pack p("/nonexistent"); }));
  // damaged downloads
  std::string const src = slurp(pbf); noticed = 0;
  for (int i = 0; i < 25; ++i) {
    std::string d = src; if (i % 2) d.resize(rnd() % d.size()); else for (int k = 0; k < 40; ++k) d[rnd() % d.size()] ^= char(1 + rnd() % 255);
    spit(bad, d); noticed += throws([&] { importRegion({bad, dir + "/x.viaro", dir, 4, {}}); });
  }
  CHECK(noticed == 25); CHECK(::access((dir + "/x.viaro").c_str(), F_OK) != 0);
  for (auto n : {"/t.viaro", "/t1.viaro", "/bad"}) ::unlink((dir + n).c_str());
  std::printf(failed ? "%d checks failed\n" : "all tests passed\n", failed); return failed != 0;
}
