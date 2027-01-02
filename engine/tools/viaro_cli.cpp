#include <fstream>
#include "limit.h"
#include "ear.h"
#include "hours.h"
#include <functional>
#include <map>
#include <set>
#include <random>
#include "../src/pbf.h"
#include "../src/importer.h"
#include "../src/pbf.h"
#include "../src/api.h"
#include "../src/guide.h"
#include "../src/pack.h"
#include "../src/router.h"
#include "../src/search.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <sys/resource.h>
using namespace viaro;
int main(int c, char** v) try {
  memoryLimit();
  std::string cmd = c > 1 ? v[1] : "";
  if (cmd == "raw" && c >= 3) {  // what the raw data holds, with changes laid over it: two files with the same content give the same numbers
    struct Sum : pbf::Visitor { uint64_t h[3] = {}, n[3] = {}; int64_t last[3] = {INT64_MIN, INT64_MIN, INT64_MIN}; bool sorted = true;
      void mix(int k, std::string_view t) { for (char x : t) h[k] = (h[k] ^ uint8_t(x)) * 1099511628211u; h[k] = (h[k] ^ 255) * 1099511628211u; }
      void mix(int k, int64_t x) { mix(k, std::string_view(reinterpret_cast<char const*>(&x), 8)); }
      void head(int k, int64_t id, pbf::Tags const& t) { sorted = sorted && id > last[k]; last[k] = id; ++n[k]; mix(k, id); for (auto const& x : t.items) { mix(k, x.key); mix(k, x.value); } }
      void node(pbf::Node const& x) override { head(0, x.id, x.tags); mix(0, std::string_view(reinterpret_cast<char const*>(&x.lat), 8)); mix(0, std::string_view(reinterpret_cast<char const*>(&x.lon), 8)); }
      void way(pbf::Way const& x) override { head(1, x.id, x.tags); for (auto r : x.refs) mix(1, r); }
      void relation(pbf::Relation const& x) override { head(2, x.id, x.tags); for (auto const& m : x.members) { mix(2, m.id); mix(2, int64_t(m.type)); mix(2, m.role); } } } s;
    pbf::File f(v[2]); pbf::Changes ch; for (int i = 3; i < c; ++i) ch.read(v[i]); ch.finish(); if (c > 3) f.lay(ch, 4);
    for (size_t i = 0; i < f.blobCount(); ++i) f.decode(i, s);
    for (int k = 0; k < 3; ++k) std::printf("%s %lu %016lx  ", k == 0 ? "nodes" : k == 1 ? "ways" : "relations", s.n[k], s.h[k]);
    std::printf("%s, %ld %s\n", s.sorted ? "sorted" : "NOT SORTED", long(f.sequence()), f.source().c_str()); return s.sorted ? 0 : 1;
  }
  if (cmd == "import" && c >= 5) {
    ImportOptions o{v[2], v[3], v[4], c > 5 ? unsigned(std::atoi(v[5])) : 0, {}, c > 6 && std::string_view(v[6]) != "0"}; for (int i = 7; i < c; ++i) o.changes.push_back(v[i]); auto t0 = std::chrono::steady_clock::now(); std::string stage;
    auto sec = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    o.progress = [&](int p, char const* s) { if (stage != s) { stage = s; std::printf("%6.1fs %3d%% %s\n", sec(), p, s); std::fflush(stdout); } return true; };
    auto s = importRegion(o); rusage u{}; getrusage(RUSAGE_SELF, &u);
    std::printf("nodes %lu ways %lu relations %lu records %lu\ntiles %lu (biggest %lu KB) file %.1f MB temp %.1f MB\ntime %.1fs cpu %.1fs peak RSS %ld MB (incl. mapped files)\n",
                s.nodes, s.ways, s.relations, s.records, s.tiles, s.biggestTile >> 10, double(s.bytes) / 1e6, double(s.tempBytes) / 1e6, sec(), double(u.ru_utime.tv_sec + u.ru_stime.tv_sec), u.ru_maxrss >> 10);
    return 0;
  }
  if (cmd == "world" && c == 5) { auto s = importWorld({v[2], v[3], v[4], 0, {}}); std::printf("%lu records, %lu tiles, %.1f MB\n", s.records, s.tiles, double(s.bytes) / 1e6); return 0; }
  if (cmd == "tile" && c == 6) { std::string t; if (!Pack(v[2]).tile(std::atoi(v[3]), uint32_t(std::atoi(v[4])), uint32_t(std::atoi(v[5])), t)) return 2; std::fwrite(t.data(), 1, t.size(), stdout); return 0; }
  if (cmd == "check" && c == 3) {
    Pack p(v[2]); std::string t; uint64_t n[16]{}, b[16]{}, m[16]{};
    for (size_t i = 0; i < p.tileCount(); ++i) { auto e = p.entry(i); int z = int(e.key >> 56) & 15; p.tile(z, uint32_t(e.key >> 28 & 0xfffffff), uint32_t(e.key & 0xfffffff), t); ++n[z]; b[z] += e.size; m[z] = std::max<uint64_t>(m[z], t.size()); }
    for (int z = 0; z < 16; ++z) if (n[z]) std::printf("z%-2d %7lu tiles %8.1f MB  biggest raw %lu KB\n", z, n[z], double(b[z]) / 1e6, m[z] >> 10);
    return 0;
  }
  if (cmd == "route" && c >= 4) {  // route file lat,lon lat,lon | route file - : pairs from stdin, one JSON line each
    Pack p(v[2]); auto t0 = std::chrono::steady_clock::now(); Roads r(p); Overlay ov(p, r); Router q(r); q.overlay = &ov; auto ms = [&] { auto n = std::chrono::steady_clock::now(); double d = std::chrono::duration<double, std::milli>(n - t0).count(); t0 = n; return d; };
    std::fprintf(stderr, "%u nodes %u edges %u attributes %zu bans, left-hand %u, open %.1f ms\n", r.meta.nodes, r.meta.edges, r.meta.attrs, r.bans.size(), r.meta.leftHand, ms());
    double a, b, x, y; auto one = [&] { ms(); auto s = q.route(project(a, b), project(x, y), -1, {}); double t = ms(); std::printf("{\"m\":%.0f,\"s\":%.0f,\"ms\":%.1f,\"settled\":%zu,\"pts\":[", s.metres, s.seconds, t, q.settled);
      std::vector<Pt> pts; for (auto const& e : s.parts) r.shape(e.half, pts, !pts.empty()); bool f = true; for (Pt u : pts) { double la, lo; unproject(u, la, lo); std::printf("%s[%.5f,%.5f]", f ? "" : ",", la, lo); f = false; } std::printf("]}\n"); };
    if (std::string(v[3]) == "-") { while (std::scanf("%lf,%lf %lf,%lf", &a, &b, &x, &y) == 4) one(); } else if (c > 4 && std::sscanf(v[3], "%lf,%lf", &a, &b) == 2 && std::sscanf(v[4], "%lf,%lf", &x, &y) == 2) one();
    return 0;
  }
  if (cmd == "tour" && c >= 5) {  // tour car|bike|foot n file... : a way somebody else would choose, as a line with the errors of a receiver; is it followed?
    std::vector<std::shared_ptr<Region const>> g; for (int i = 4; i < c; ++i) g.push_back(std::make_shared<Region>(v[i])); RouteOptions o; o.mode = *v[2] == 'f' ? Mode::Foot : *v[2] == 'b' ? Mode::Bike : Mode::Car; auto at = std::make_shared<Atlas const>(g, o.mode != Mode::Car);
    std::mt19937 rnd(5); std::normal_distribution<double> err(0, 4); int const n = std::atoi(v[3]); double worst = 0, sum = 0, all = 0, same = 0; int bad = 0, done = 0, poor = 0; double const reach = o.mode == Mode::Foot ? .03 : .1;
    for (int i = 0; i < n; ++i) { std::vector<double> q; auto const& r = *at->roads[rnd() % at->roads.size()]; auto const& e = r.nodes[rnd() % r.nodes.size()]; double la, lo; unproject({e.x, e.y}, la, lo); for (int k = 0; k < 5; ++k) { q.push_back(la + (k ? (double(rnd() % 2001) / 1000 - 1) * reach : 0)); q.push_back(lo + (k ? (double(rnd() % 2001) / 1000 - 1) * reach * 1.4 : 0)); }
      std::unique_ptr<Trip> t; try { t = std::make_unique<Trip>(at, q, -1, o); } catch (Error const&) { continue; }
      auto const l = t->line(); std::vector<double> p; double ea = 0, eo = 0; for (size_t k = 0; k < l.size(); k += 3) { ea = ea * .9 + err(rnd) * .43; eo = eo * .9 + err(rnd) * .43; p.push_back(l[k] + ea / 111195); p.push_back(l[k + 1] + eo / 111195 / std::cos(la / 57.3)); }
      auto t0 = std::chrono::steady_clock::now(); try { Tour u(at, p, o); double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); Trip f(u, {p[0], p[1]}, -1, 0, nullptr); auto t1 = std::chrono::steady_clock::now(); size_t const mid = p.size() / 4 * 2; Trip again(u, {p[mid] + .002, p[mid + 1]}, -1, t->guide().metres() * .4, &f); double const ms2 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        double const s = t->shared(f) / t->guide().metres(); ++done; worst = std::max(worst, ms); sum += ms; all += t->guide().metres(); same += t->shared(f); poor += s < .95;
        for (size_t k = 1; k < f.parts().size(); ++k) { auto const &a = f.parts()[k - 1], &b = f.parts()[k]; if (a.layer == b.layer && a.half != b.half && !(b.half == (a.half ^ 1) && std::abs(a.to + b.from - 1) < .03) && (at->roads[a.layer]->tail(b.half) != at->roads[a.layer]->head(a.half) || at->net->router(a.layer).turnCost(a.half, b.half) >= Router::kNever)) { ++bad; double y, x; auto const& e = at->roads[a.layer]->nodes[at->roads[a.layer]->head(a.half)]; unproject({e.x, e.y}, y, x); if (std::getenv("VIARO_WHY")) std::printf("   step %zu of %zu: %u %.2f-%.2f > %u %.2f-%.2f joined %d turn %u  %.5f,%.5f\n", k, f.parts().size(), a.half, a.from, a.to, b.half, b.from, b.to, at->roads[a.layer]->tail(b.half) == at->roads[a.layer]->head(a.half), at->net->router(a.layer).turnCost(a.half, b.half), y, x); } }
        if (i < 8 || s < .95) { std::printf("%5.1f km, followed %5.1f km, same roads %.1f %%, not on the map %.0f m, turns %zu/%zu, %.0f ms, again %.0f ms  %.5f,%.5f\n", t->guide().metres() / 1000, f.guide().metres() / 1000, s * 100, u.missing, t->guide().turns.size(), f.guide().turns.size(), ms, ms2, q[0], q[1]); } } catch (Error const& x) { std::printf("failed: %s %.5f,%.5f\n", x.what(), q[0], q[1]); ++bad; } }
    std::printf("%d tours, %.0f km, %.2f %% on the same roads, %d under 95 %%; %.0f ms on average, %.0f at most; %d steps that are not allowed\n", done, all / 1000, same / all * 100, poor, sum / std::max(done, 1), worst, bad); return 0;
  }
  if (cmd == "follow" && c >= 5) {  // follow car|bike|foot line.txt file... : a recorded line ("lat lon" per row) laid onto the roads
    std::vector<std::shared_ptr<Region const>> g; for (int i = 4; i < c; ++i) g.push_back(std::make_shared<Region>(v[i])); RouteOptions o; o.mode = *v[2] == 'f' ? Mode::Foot : *v[2] == 'b' ? Mode::Bike : Mode::Car; auto at = std::make_shared<Atlas const>(g, o.mode != Mode::Car);
    std::vector<double> p; std::ifstream f(v[3]); for (double x; f >> x;) p.push_back(x); if (p.size() < 4) return 1; auto t0 = std::chrono::steady_clock::now(); Tour u(at, p, o); Trip t(u, {p[0], p[1]}, -1, 0, nullptr);
    std::printf("line %.1f km, way %.1f km, not on the map %.0f m, %zu turns, %.0f ms\n", u.dist.back() / 1000, t.guide().metres() / 1000, u.missing, t.guide().turns.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); return 0;
  }
  if (cmd == "loops" && c >= 7) {  // loops car|bike|foot lat,lon km flat(0|1) file... : round trips
    std::vector<std::shared_ptr<Region const>> g; for (int i = 6; i < c; ++i) g.push_back(std::make_shared<Region>(v[i])); RouteOptions o; o.mode = *v[2] == 'f' ? Mode::Foot : *v[2] == 'b' ? Mode::Bike : Mode::Car; auto at = std::make_shared<Atlas const>(g, o.mode != Mode::Car); double a, b; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2) return 1;
    for (uint32_t seed = 1; seed < 4; ++seed) { auto t0 = std::chrono::steady_clock::now(); auto l = roundTrips(at, a, b, std::atof(v[4]) * 1000, o, v[5][0] == '1', seed); std::printf("seed %u: %zu, %.0f ms\n", seed, l.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      for (auto const& t : l) { std::set<std::pair<uint32_t, uint32_t>> s; double twice = 0; int bad = 0; auto const& p = t->parts(); for (size_t k = 0; k < p.size(); ++k) { if (!s.insert({p[k].layer, p[k].half >> 1}).second) twice += at->roads[p[k].layer]->length(p[k].half) * (p[k].to - p[k].from); if (k && p[k].layer == p[k - 1].layer && p[k].half != p[k - 1].half && at->roads[p[k].layer]->tail(p[k].half) != at->roads[p[k].layer]->head(p[k - 1].half)) ++bad; } auto j = t->json(); std::printf("  %5.1f km %4.0f min, up %4.0f m, twice %2.0f %%, turns %zu, gaps %d  %s\n", t->guide().metres() / 1000, t->guide().seconds() / 60, t->up(), twice / t->guide().metres() * 100, t->guide().turns.size(), bad, j.substr(j.find("\"roads\"") + 8, 90).c_str()); } }
    return 0;
  }
  if (cmd == "others" && c >= 5) {  // others car|bike|foot n|lat,lon[,lat,lon] file... : other ways, for random trips or a given one; every step of them must be allowed
    std::vector<std::shared_ptr<Region const>> g; for (int i = 4; i < c; ++i) g.push_back(std::make_shared<Region>(v[i])); Mode const mode = *v[2] == 'f' ? Mode::Foot : *v[2] == 'b' ? Mode::Bike : Mode::Car; auto at = std::make_shared<Atlas const>(g, mode != Mode::Car); RouteOptions o; o.mode = mode;
    std::vector<double> q(4); bool const one = std::sscanf(v[3], "%lf,%lf,%lf,%lf", &q[0], &q[1], &q[2], &q[3]) == 4; int const n = one ? 1 : std::atoi(v[3]); std::mt19937 rnd(7); int have[3] = {}, bad = 0; double worst = 0, sum = 0;
    for (int i = 0; i < n; ++i) {
      if (!one) for (int k = 0; k < 2; ++k) { auto const& r = *at->roads[rnd() % at->roads.size()]; auto const& e = r.nodes[rnd() % r.nodes.size()]; unproject({e.x, e.y}, q[size_t(k * 2)], q[size_t(k * 2 + 1)]); }
      std::shared_ptr<Trip> b; try { b = std::make_shared<Trip>(at, q, -1, o); } catch (Error const&) { continue; }
      auto t0 = std::chrono::steady_clock::now(); auto l = otherWays(*b, q, -1, o, nullptr); double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); worst = std::max(worst, ms); sum += ms; ++have[l.size()];
      auto say = [&](Trip const& t) { auto j = t.json(); std::printf("  %5.0f min %6.1f km  own %3.0f %%  %s\n", t.guide().seconds() / 60, t.guide().metres() / 1000, 100 - 100 * t.shared(*b) / t.guide().metres(), j.substr(j.find("\"roads\"") + 8, 110).c_str()); };
      if (one || i < 6) { std::printf("%.5f,%.5f %.5f,%.5f  %.0f ms\n", q[0], q[1], q[2], q[3], ms); say(*b); for (auto const& t : l) say(*t); }
      for (auto const& t : l) { auto const& p = t->parts(); for (size_t k = 1; k < p.size(); ++k) if (p[k].layer == p[k - 1].layer && (at->roads[p[k].layer]->tail(p[k].half) != at->roads[p[k].layer]->head(p[k - 1].half) || at->net->router(p[k].layer).turnCost(p[k - 1].half, p[k].half) >= Router::kNever)) ++bad; if (std::abs(t->guide().stops.back() - t->guide().metres()) > 2) ++bad; }
    }
    std::printf("none %d, one %d, two %d; %.0f ms on average, %.0f at most; %d steps that are not allowed\n", have[0], have[1], have[2], sum / n, worst, bad); return bad ? 1 : 0;
  }
  if (cmd == "zones" && c == 3) { Pack p(v[2]); for (auto const& z : readZones(p.section("zones"))) { double la, lo; unproject({z.box.x0 / 2 + z.box.x1 / 2, z.box.y0 / 2 + z.box.y1 / 2}, la, lo); std::printf("%s %-50s %.4f,%.4f %.1f km wide, %zu rings%s\n", z.kind == MapZone::Clean ? "clean " : "permit", z.name.c_str(), la, lo, (double(z.box.x1) - z.box.x0) * metresPerUnit(z.box.y0) / 1000, z.rings.size(), z.hours.empty() ? "" : " at hours"); } return 0; }
  if (cmd == "plat" && c == 3) { Pack p(v[2]); auto d = p.section("plat"); for (size_t i = 1; i < d.size() / sizeof(Platform); ++i) { Platform x; std::memcpy(&x, d.data() + i * sizeof x, sizeof x); double la, lo; unproject({x.x, x.y}, la, lo); std::printf("%.6f %.6f %u %d %s\n", la, lo, x.uic, x.flags, std::string(x.number()).c_str()); } return 0; }
  if (cmd == "plat" && c == 7) {  // plat file lat,lon number station-number rail(1|0) : where to go
    double a, b, x, y; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2) return 1; Region r(v[2]); if (!r.platform(a, b, v[4], uint32_t(std::atoi(v[5])), v[6][0] == '1', x, y)) { std::printf("not known\n"); return 2; } std::printf("%.6f,%.6f\n", x, y); return 0; }
  if (cmd == "cams" && c == 3) { Pack p(v[2]); auto d = p.section("cams"); for (size_t i = 1; i < d.size() / sizeof(Camera); ++i) { Camera x; std::memcpy(&x, d.data() + i * sizeof x, sizeof x); double la, lo; unproject({x.x, x.y}, la, lo); std::printf("%.6f %.6f %u\n", la, lo, x.limit); } return 0; }
  if (cmd == "cams" && c == 5) {  // cams file lat,lon lat,lon : the line of the route, then the cameras on it
    double a, b, x, y; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2 || std::sscanf(v[4], "%lf,%lf", &x, &y) != 2) return 1; Trip t(std::make_shared<Region const>(v[2]), {a, b, x, y}, -1, {}); auto l = t.line();
    for (size_t i = 0; i < l.size(); i += 3) std::printf("%.6f %.6f %.1f\n", l[i], l[i + 1], l[i + 2]); auto j = t.json(); std::printf("%s\n", j.substr(j.rfind("\"cams\"")).c_str()); return 0; }
  if (cmd == "guide" && c >= 5) {  // guide file lat,lon lat,lon [drive]
    Pack p(v[2]); Roads r(p); Overlay ov(p, r); Router q(r); q.overlay = &ov; double a, b, x, y; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2 || std::sscanf(v[4], "%lf,%lf", &x, &y) != 2) return 1;
    auto s = q.route(project(a, b), project(x, y), -1, {}); if (s.parts.empty()) { std::printf("no route\n"); return 1; } Guide g(r, s, {});
    auto lanes = [](std::vector<Lane> const& l) { std::string o; for (auto const& z : l) { static char const* n[] = {"l", "sl", "xl", "t", "r", "sr", "xr", "u", "ml", "mr"}; o += z.use ? " [" : " "; for (int i = 0; i < 10; ++i) if (z.arrows >> i & 1) o += std::string(n[i]) + (z.arrows >> (i + 1) ? "+" : ""); if (!z.arrows) o += "-"; if (z.use) o += "]"; } return o; };
    if (c == 5) for (auto const& m : g.turns) std::printf("%8.0f %-12s%s %4d %s|%s%s%s%s%s%s%s%s\n", m.at, kTurnNames[size_t(m.turn)], m.exit ? std::to_string(m.exit).c_str() : "", m.angle, m.ref.c_str(), m.name.c_str(), m.sign.to.empty() ? "" : ("  ->" + m.sign.ref + " " + m.sign.to).c_str(), m.exitName.empty() ? "" : ("  @" + m.exitRef + " " + m.exitName).c_str(), m.laneStart < m.at ? ("  lane " + std::to_string(int(m.at - m.laneStart)) + "m").c_str() : "", m.lanes.empty() ? "" : (std::string("  ") + (m.lanesGuessed ? "~" : "") + lanes(m.lanes)).c_str(), "", "", "");
    std::printf("%.1f km %.0f min, %zu turns, %zu lane hints\n", g.metres() / 1000, g.seconds() / 60, g.turns.size(), g.hints.size());
    Navigator::miles = std::getenv("VIARO_MILES") != nullptr;
    if (c > 5) { Navigator n(g); int off = 0; std::srand(3); for (double t = 0, at = 0; at < g.metres(); ++t) { auto const& z = g.stretch(at); double sp = edgeSpeed(RoadAttr{z.cls, {z.limit, z.limit}, {}, 0, z.flags, 0, 0, {}, {}, {}, {}, 0}, 0, 0) / 3.6; at += sp; double br; Pt u = g.pointAt(at, &br); u.x += std::rand() % 120 - 60; u.y += std::rand() % 120 - 60; double la, lo; unproject(u, la, lo); auto st = z.flags & Tunnel ? n.tick(t) : n.update({la, lo, sp, br, 8, t}); off += st.offRoute; if (std::abs(st.at - at) > (st.estimated ? 400 : 60)) std::printf("  !! position %.0f instead of %.0f%s\n", st.at, at, st.estimated ? " (tunnel)" : "");
        for (auto const& k : st.say) std::printf("%6.0fs %7.0f m  in %4d m: %s%s%s\n", t, at, k.metres, kTurnNames[size_t(g.turns[size_t(k.turn)].turn)], k.then >= 0 ? " then " : "", k.then >= 0 ? kTurnNames[size_t(g.turns[size_t(k.then)].turn)] : ""); } std::printf("off route %d times\n", off); }
    return 0;
  }
  if (cmd == "traffic" && c >= 7) {  // traffic file lat,lon lat,lon tables message.xml [time] : the route with these messages
    auto r = std::make_shared<Region const>(v[2]); double a, b, x, y; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2 || std::sscanf(v[4], "%lf,%lf", &x, &y) != 2) return 1;
    Traffic t; t.load(v[5]); MappedFile f(v[6]); std::printf("%zu messages\n", t.feed({reinterpret_cast<char const*>(f.data()), f.size()}, true)); double const now = c > 7 ? parseIsoTime(v[7]) : double(std::time(nullptr)); auto n = t.now(now);
    for (auto const& i : n->list) std::printf("%s %s %d->%d both %d delay %d %s\n", i.id.c_str(), kTroubleNames[size_t(i.kind)], i.from, i.to, i.both, i.delay, i.de.c_str());
    for (auto const& w : {std::shared_ptr<TrafficNow const>(), n}) { auto t0 = std::chrono::steady_clock::now(); Trip q(r, {a, b, x, y}, -1, {}, w); std::printf("%s: %.1f km %.0f min (%.0f ms) %s\n", w ? "with traffic" : "without", q.guide().metres() / 1000, q.guide().seconds() / 60, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1e3, q.troubles(*n, 0).c_str()); }
    return 0;
  }
  if (cmd == "ride" && c >= 5) {  // ride bike|foot|car fixes.txt file... : a real trip again, recalculated like the app does. Lines "seconds lat lon speed bearing accuracy"; what is said, when, and where the route was lost
    std::vector<std::shared_ptr<Region const>> r; for (int i = 4; i < c; ++i) r.push_back(std::make_shared<Region const>(v[i])); RouteOptions o; std::string const way = v[2]; o.mode = way == "foot" ? Mode::Foot : way == "bike" ? Mode::Bike : Mode::Car;
    if (char const* dir = std::getenv("VIARO_HEIGHTS")) for (auto const& e : std::filesystem::directory_iterator(dir)) { unsigned hx, hy; if (std::sscanf(e.path().filename().c_str(), "%u-%u.bin", &hx, &hy) != 2) continue; MappedFile f(e.path().string()); std::vector<int16_t> h(f.size() / 2); std::memcpy(h.data(), f.data(), h.size() * 2); heights().put(hx, hy, std::move(h)); }
    std::vector<Fix> fx; { std::ifstream in(v[3]); Fix f; while (in >> f.time >> f.lat >> f.lon >> f.speed >> f.bearing >> f.accuracy) fx.push_back(f); } if (fx.size() < 2) return 1;
    auto all = std::make_shared<Atlas const>(r, o.mode != Mode::Car); double tla = fx.back().lat, tlo = fx.back().lon; if (char const* t = std::getenv("VIARO_TO")) std::sscanf(t, "%lf,%lf", &tla, &tlo);
    std::unique_ptr<Trip> trip; double last = -99; int routes = 0, said = 0, lost = 0;
    auto plan = [&](Fix const& f) { try { trip = std::make_unique<Trip>(all, std::vector<double>{f.lat, f.lon, tla, tlo}, f.speed > (o.mode == Mode::Car ? 2 : 1) ? f.bearing : -1, o, nullptr, std::vector<double>{}, trip.get()); ++routes; } catch (Error const& e) { std::printf("%.0f no route: %s\n", f.time, e.what()); } };
    plan(fx[0]); if (!trip) return 1; if (std::getenv("VIARO_LIST")) for (auto const& m : trip->guide().turns) { double la, lo; unproject(trip->guide().pointAt(m.at), la, lo); std::printf("T %.0f %s %d %s %.5f,%.5f\n", m.at, kTurnNames[size_t(m.turn)], m.angle, m.name.c_str(), la, lo); }
    auto field = [](std::string const& j, char const* k) { size_t const i = j.find(std::string("\"") + k + "\":"); return i == std::string::npos ? 0. : std::atof(j.c_str() + i + std::strlen(k) + 3); };
    for (auto const& f : fx) for (int again = 0; again < 2; ++again) {
      std::string const j = trip->update(f); bool const off = field(j, "off") > 0; auto const& g = trip->guide();
      size_t i = j.find("\"say\":["); i += 7; while (j[i] == '[') { int t, m, n; std::sscanf(j.c_str() + i, "[%d,%d,%d", &t, &m, &n); if (t < 0) { std::printf("SAY %.0f %.6f %.6f %.1f | straight on\n", f.time, f.lat, f.lon, f.speed); ++said; i = j.find(']', i) + 1; if (j[i] == ',') ++i; continue; } auto const& x = g.turns[size_t(t)]; double la, lo; unproject(g.pointAt(x.at), la, lo); ++said;
        std::printf("SAY %.0f %.6f %.6f %.1f | %d %s %d | %s | %s %.0f | %.6f %.6f\n", f.time, f.lat, f.lon, f.speed, m, kTurnNames[size_t(x.turn)], x.angle, n >= 0 ? kTurnNames[size_t(g.turns[size_t(n)].turn)] : "-", x.name.empty() ? "-" : x.name.c_str(), field(j, "to"), la, lo); i = j.find(']', i) + 1; if (j[i] == ',') ++i; }
      if (std::getenv("VIARO_EACH")) std::printf("AT %.0f %.6f %.6f %.1f %.0f off %d at %.0f next %.0f\n", f.time, f.lat, f.lon, f.speed, f.bearing, off, field(j, "at"), field(j, "to"));
      if (field(j, "done") > 0) { std::printf("DONE %.0f\n", f.time); goto over; }
      if (!off || f.time - last < 5) break; last = f.time; ++lost; std::printf("LOST %.0f %.6f %.6f %.1f\n", f.time, f.lat, f.lon, f.speed); plan(f); }
    over: std::printf("SUM %zu fixes, %d sentences, %d routes, %d times lost\n", fx.size(), said, routes, lost); return 0;
  }
  if (cmd == "ear" && c == 6) return ear::main(*v[2] == 'f' ? Mode::Foot : *v[2] == 'c' ? Mode::Car : Mode::Bike, std::atoi(v[3]), unsigned(std::atoi(v[4])), v[5]);  // ear bike|foot n seed file : random rides led by the voice alone
  if (cmd == "scenes" && c == 6) {  // scenes bike|foot n seed file : crossings on random routes as JSON lines, with all lines around, turned so that one comes from below
    auto reg = std::make_shared<Region const>(v[5]); auto all = std::make_shared<Atlas const>(std::vector{reg}, true); Roads const& r = reg->paths; if (r.empty()) return 1; RouteOptions o; o.mode = *v[2] == 'f' ? Mode::Foot : Mode::Bike; std::mt19937 rng(unsigned(std::atoi(v[4]))); int left = std::atoi(v[3]);
    auto any = [&] { for (;;) { uint32_t const e = uint32_t(rng() % r.edges.size()); auto const& a = r.attr(e * 2); if (a.cls <= Residential && a.cls > TrunkLink && !(r.edges[e].flags & Island)) return r.nodes[r.edges[e].from]; } };
    for (int tries = 0; left > 0 && tries < 400; ++tries) {
      auto const a = any(), b = any(); double const d = std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); if (d < 1000 || d > 6000) continue; double la, lo, lb, lp; unproject({a.x, a.y}, la, lo); unproject({b.x, b.y}, lb, lp); std::unique_ptr<Trip> t; try { t = std::make_unique<Trip>(all, std::vector<double>{la, lo, lb, lp}, -1, o); } catch (Error const&) { continue; }
      auto const& g = t->guide(); std::vector<size_t> pick; for (size_t i = 0; i < g.turns.size(); ++i) if (g.turns[i].scene.ways.size() > 1) pick.push_back(i); std::shuffle(pick.begin(), pick.end(), rng); if (pick.size() > 3) pick.resize(3);
      for (size_t i : pick) if (left-- > 0) {
        auto const& m = g.turns[i]; Pt const c0 = g.pointAt(m.at), x = g.pointAt(std::max(0., m.at - 15)); double const br = std::atan2(double(c0.x) - x.x, double(x.y) - c0.y), mpu = metresPerUnit(c0.y); std::printf("{\"turn\":\"%s\",\"angle\":%d,\"ways\":[", kTurnNames[size_t(m.turn)], m.angle); bool f = true;
        for (auto const& w : m.scene.ways) { std::printf("%s{\"a\":%d,\"k\":\"%s\",\"taken\":%d,\"unpaved\":%d,\"tunnel\":%d,\"bridge\":%d,\"beside\":%d}", f ? "" : ",", w.angle, kWayNames[size_t(w.kind)], w.taken, w.unpaved, w.tunnel, w.bridge, w.beside); f = false; } std::printf("],\"say\":\"%s\",\"key\":\"%s\",\"lines\":[", english(phraseFor(m.scene, o.mode)).c_str(), phraseKey(phraseFor(m.scene, o.mode)).c_str()); f = true; std::vector<Pt> l; double const cs = std::cos(br), sn = std::sin(br);
        for (uint32_t e = 0; e < r.edges.size(); ++e) { auto const& n = r.nodes[r.edges[e].from]; if (std::abs(n.x - c0.x) * mpu > 500 || std::abs(n.y - c0.y) * mpu > 500) continue; l.clear(); r.shape(e * 2, l); bool close = false; for (size_t q = 1; q < l.size() && !close; ++q) { for (int z = 0; z <= 8; ++z) close |= std::hypot(l[q - 1].x + (double(l[q].x) - l[q - 1].x) * z / 8 - c0.x, l[q - 1].y + (double(l[q].y) - l[q - 1].y) * z / 8 - c0.y) * mpu < 45; } if (!close) continue;
          auto const& at = r.attr(e * 2); std::printf("%s[%d,%d", f ? "" : ",", at.cls, at.flags); f = false; for (Pt u : l) { double const px = (double(u.x) - c0.x) * mpu, py = (double(c0.y) - u.y) * mpu; std::printf(",%.1f,%.1f", px * cs - py * sn, px * sn + py * cs); } std::printf("]"); }
        std::printf("]}\n"); } }
    return 0;
  }
  if (cmd == "carscenes" && c == 5) {  // carscenes n seed file : turns on random drives with all that is said before them, as JSON lines, turned so that the car comes from below
    auto reg = std::make_shared<Region const>(v[4]); auto all = std::make_shared<Atlas const>(std::vector{reg}); Roads const& r = reg->roads; std::mt19937 rng(unsigned(std::atoi(v[3]))); int left = std::atoi(v[2]);
    auto any = [&] { for (;;) { uint32_t const e = uint32_t(rng() % r.edges.size()); auto const& a = r.attr(e * 2); if (a.cls <= Residential && a.cls > TrunkLink && !(r.edges[e].flags & Island)) return r.nodes[r.edges[e].from]; } };
    for (int tries = 0; left > 0 && tries < 400; ++tries) {
      auto const a = any(), b = any(); double const d = std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); if (d < 1500 || d > 12000) continue; double la, lo, lb, lp; unproject({a.x, a.y}, la, lo); unproject({b.x, b.y}, lb, lp); std::unique_ptr<Trip> t; try { t = std::make_unique<Trip>(all, std::vector<double>{la, lo, lb, lp}, -1, RouteOptions{}); } catch (Error const&) { continue; }
      auto const& g = t->guide(); struct Heard { double at; std::string text; }; std::vector<std::vector<Heard>> heard(g.turns.size()); Navigator nav(g); double at = 0, time = 0;
      while (at < g.metres() - 30) { double br, x, y; Pt const u = g.pointAt(at, &br); unproject(u, x, y); double const limit = g.stretch(at).limit && g.stretch(at).limit < 255 ? g.stretch(at).limit : 50; double gap = 1e9; for (auto const& m : g.turns) if (m.at > at) { gap = m.at - at; break; } double const sp = std::min({limit, 90., 20 + gap * .9}) / 3.6; auto const s = nav.update({x, y, sp, br, 5, time});
        for (auto const& y2 : s.say) { if (y2.turn < 0) continue; auto const& m = g.turns[size_t(y2.turn)]; auto plain = [&] { switch (m.turn) { case Turn::Left: return "Turn left."; case Turn::Right: return "Turn right."; case Turn::SharpLeft: return "Turn sharp left."; case Turn::SharpRight: return "Turn sharp right."; case Turn::SlightLeft: case Turn::KeepLeft: return "Keep left."; case Turn::SlightRight: case Turn::KeepRight: return "Keep right."; default: return "Go on."; } };
          std::string w = y2.way, pre; for (auto const& [k, e] : {std::pair<std::string, char const*>{"lights+", "At the traffic lights: "}, {"end+", "At the end of the road: "}, {"cross+", "Cross the main road, then: "}}) if (w.starts_with(k)) { w = w.substr(k.size()); pre = e; } std::string say = plain(); if (!std::getenv("VIARO_PLAIN") && !w.empty()) { say = w; } if (std::getenv("VIARO_PLAIN")) pre = "";
          heard[size_t(y2.turn)].push_back({at, (y2.metres ? "In " + std::to_string(y2.metres) + " metres: " : "") + pre + say}); }
        at += sp; time += 1; }
      std::vector<size_t> pick; for (size_t i = 0; i < g.turns.size(); ++i) if (!heard[i].empty() && uint8_t(g.turns[i].turn) >= 1 && g.turns[i].turn <= Turn::KeepRight && g.turns[i].turn != Turn::UTurn && g.turns[i].at > 150 && g.stretch(g.turns[i].at - 1).cls > TrunkLink) pick.push_back(i); std::shuffle(pick.begin(), pick.end(), rng); if (pick.size() > 4) pick.resize(4);
      for (size_t i : pick) if (left-- > 0) {
        auto const& m = g.turns[i]; Pt const o = g.pointAt(m.at), x = g.pointAt(m.at - 30); double const br = std::atan2(double(o.x) - x.x, double(x.y) - o.y), mpu = metresPerUnit(o.y), cs = std::cos(br), sn = std::sin(br);
        auto local = [&](double px, double py) { double const e = (px - o.x) * mpu, n = (o.y - py) * mpu; return std::pair{e * cs - n * sn, e * sn + n * cs}; }; auto spot = [&](double w) { Pt const u = g.pointAt(w); return local(u.x, u.y); };
        std::printf("{\"turn\":\"%s\",\"angle\":%d,\"end\":%d,\"heard\":[", kTurnNames[size_t(m.turn)], m.angle, m.end); bool f = true; for (auto const& h : heard[i]) { auto const u = spot(h.at); std::printf("%s{\"back\":%.0f,\"x\":%.1f,\"y\":%.1f,\"text\":\"%s\"}", f ? "" : ",", m.at - h.at, u.first, u.second, h.text.c_str()); f = false; }
        std::printf("],\"route\":["); f = true; for (double w = std::max(0., m.at - 220); w < m.at + 60; w += 4) { auto const u = spot(w); std::printf("%s[%.1f,%.1f]", f ? "" : ",", u.first, u.second); f = false; }
        std::printf("],\"lights\":["); f = true; for (auto const& s : m.sides) if (s.kind == 2 && s.back < 200) { std::printf("%s%.0f", f ? "" : ",", s.back); f = false; } std::printf("],\"lines\":["); f = true; std::vector<Pt> l;
        for (uint32_t e = 0; e < r.edges.size(); ++e) { auto const& n = r.nodes[r.edges[e].from]; if (std::abs(n.x - o.x) * mpu > 700 || std::abs(n.y - o.y) * mpu > 700) continue; l.clear(); r.shape(e * 2, l); bool close = false; for (size_t q = 1; q < l.size() && !close; ++q) for (int z = 0; z <= 8; ++z) close |= std::hypot(l[q - 1].x + (double(l[q].x) - l[q - 1].x) * z / 8 - o.x, l[q - 1].y + (double(l[q].y) - l[q - 1].y) * z / 8 - o.y) * mpu < 200; if (!close) continue;
          auto const& q = r.attr(e * 2); std::printf("%s[%d,%d,%d", f ? "" : ",", q.cls, q.flags, int(r.nodes[r.edges[e].from].info >> 31) + 2 * int(r.nodes[r.edges[e].to].info >> 31)); f = false; for (Pt u : l) { auto const w = local(u.x, u.y); std::printf(",%.1f,%.1f", w.first, w.second); } std::printf("]"); }
        std::printf("]}\n"); } }
    return 0;
  }
  if (cmd == "near" && c == 5) {  // near file lat,lon metres : the ways there for bicycle and foot, for drawing: class flags name | lat lon ...
    Region g(v[2]); Roads const& r = g.paths; double la, lo; if (r.empty() || std::sscanf(v[3], "%lf,%lf", &la, &lo) != 2) return 1; Pt const at = project(la, lo); double const reach = std::atof(v[4]) / metresPerUnit(at.y);
    for (uint32_t e = 0; e < r.edges.size(); ++e) {
      auto const& n = r.nodes[r.edges[e].from]; if (std::hypot(double(n.x) - at.x, double(n.y) - at.y) > reach + 500 / metresPerUnit(at.y)) continue;
      std::vector<Pt> l; r.shape(e * 2, l); if (std::none_of(l.begin(), l.end(), [&](Pt u) { return std::hypot(double(u.x) - at.x, double(u.y) - at.y) < reach; })) continue;
      auto const& a = r.attr(e * 2); std::printf("%d %d %s |", a.cls, a.flags, std::string(r.str(a.name)).c_str()); for (Pt u : l) { double x, y; unproject(u, x, y); std::printf(" %.6f %.6f", x, y); } std::printf("\n"); }
    return 0;
  }
  if (cmd == "track" && c >= 5) {  // track file lat,lon lat,lon [more files] : "seconds lat lon speed bearing tunnel" once per second, for simulated drives
    std::vector<std::shared_ptr<Region const>> all{std::make_shared<Region const>(v[2])}; for (int i = 5; i < c; ++i) all.push_back(std::make_shared<Region const>(v[i])); double a, b, x, y; std::sscanf(v[3], "%lf,%lf", &a, &b); std::sscanf(v[4], "%lf,%lf", &x, &y); char const* way = std::getenv("VIARO_WAY"); RouteOptions o; if (way) o.mode = *way == 'f' ? Mode::Foot : Mode::Bike;
    Trip trip(std::make_shared<Atlas const>(all, way != nullptr), {a, b, x, y}, -1, o); Guide const& g = trip.guide();
    for (double t = 0; t < g.seconds(); ++t) { size_t i = size_t(std::lower_bound(g.time.begin(), g.time.end(), t) - g.time.begin()); i = std::clamp<size_t>(i, 1, g.time.size() - 1); double l = g.time[i] - g.time[i - 1], d = g.dist[i - 1] + (g.dist[i] - g.dist[i - 1]) * (l > 0 ? std::clamp((t - g.time[i - 1]) / l, 0., 1.) : 0), sp = l > 0 ? (g.dist[i] - g.dist[i - 1]) / l : 0, br, la, lo; unproject(g.pointAt(d, &br), la, lo); std::printf("%.0f %.6f %.6f %.1f %.0f %d\n", t, la, lo, std::min(sp, 40.), br, (g.stretch(d).flags & Tunnel) != 0); }
    return 0;
  }
  if (cmd == "address" && c >= 4) {  // address file lat,lon... : the nearest house number
    Region const s(v[2]); for (int i = 3; i < c; ++i) { double a, b; if (std::sscanf(v[i], "%lf,%lf", &a, &b) != 2) return 1; auto t0 = std::chrono::steady_clock::now(); auto x = s.address(a, b, 60); std::printf("%.1f ms %s\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), x.c_str()); } return 0;
  }
  if (cmd == "search" && c >= 5) {  // search file lat,lon query...
    Region const s(v[2]); Search::hide = std::getenv("VIARO_HIDE"); double a, b; std::sscanf(v[3], "%lf,%lf", &a, &b);
    for (int i = 4; i < c; ++i) { auto t0 = std::chrono::steady_clock::now(); auto r = s.hits(v[i], project(a, b), 6); std::printf("\"%s\"  %.1f ms\n", v[i], std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); for (auto const& h : r) std::printf("   %-34s %-20s %-12s %7.1f km  %.2f\n", (h.name + (h.number.empty() ? "" : " " + h.number) + (h.about ? " ~" : "")).c_str(), h.city.c_str(), h.cls.c_str(), h.metres / 1000, h.score); }
    return 0;
  }
  if (cmd == "found" && c >= 5) {  // found file lat,lon query... : the search as JSON
    Region const s(v[2]); Search::hide = std::getenv("VIARO_HIDE"); double a, b; std::sscanf(v[3], "%lf,%lf", &a, &b); auto q = [](std::string_view x) { std::string o; for (char k : x) { if (k == '"' || k == '\\') o += '\\'; if (uint8_t(k) >= 32) o += k; } return o; }; std::printf("[");
    for (int i = 4; i < c; ++i) { auto t0 = std::chrono::steady_clock::now(); auto r = s.hits(v[i], project(a, b), 6); std::printf("%s{\"ms\":%.1f,\"l\":[", i > 4 ? "," : "", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); for (size_t k = 0; k < r.size(); ++k) { double la, lo; unproject(r[k].p, la, lo); std::printf("%s{\"n\":\"%s\",\"c\":\"%s\",\"k\":\"%s\",\"la\":%.6f,\"lo\":%.6f,\"a\":%d}", k ? "," : "", q(r[k].name + (r[k].number.empty() ? "" : " " + r[k].number)).c_str(), q(r[k].city).c_str(), q(r[k].cls).c_str(), la, lo, int(r[k].about)); } std::printf("]}"); }
    std::printf("]\n"); return 0;
  }
  if (cmd == "corners" && c >= 5) {  // corners file lat,lon n : random crossings of two streets with different names, up to 20 km away
    Pack p(v[2]); Roads r(p); double a, b; std::sscanf(v[3], "%lf,%lf", &a, &b); std::mt19937 rnd(5); int left = std::atoi(v[4]);
    for (int tries = 0; left && tries < 4000000; ++tries) { uint32_t const n = uint32_t(rnd() % (r.nodes.size() - 1)); double la, lo; unproject({r.nodes[n].x, r.nodes[n].y}, la, lo); if (std::hypot(la - a, lo - b) > .18) continue;
      std::vector<std::string_view> k; for (Half h : r.out(n)) if (auto const x = r.str(r.attr(h).name); !x.empty() && std::find(k.begin(), k.end(), x) == k.end()) k.push_back(x);
      if (k.size() == 2) { std::printf("%.6f\t%.6f\t%s\t%s\n", la, lo, std::string(k[0]).c_str(), std::string(k[1]).c_str()); --left; } }
    return 0;
  }
  if (cmd == "survey" && c >= 4) {  // survey raw.osm.pbf addresses : random addresses, then how often something is written that Viaro does not understand
    pbf::File f(v[2]); std::mt19937 rnd(11); size_t const want = size_t(std::atoi(v[3])); size_t seen = 0; std::vector<std::string> a; std::map<std::string, std::map<std::string, int>> n;
    struct V : pbf::Visitor { std::function<void(pbf::Node const&)> no; std::function<void(pbf::Way const&)> wa; std::function<void(pbf::Relation const&)> re; void node(pbf::Node const& x) override { if (no) no(x); } void way(pbf::Way const& x) override { if (wa) wa(x); } void relation(pbf::Relation const& x) override { if (re) re(x); } } q;
    auto str = [](std::string_view x) { return std::string(x); };
    double nearLa = 0, nearLo = 0; bool const close = std::getenv("VIARO_NEAR") && std::sscanf(std::getenv("VIARO_NEAR"), "%lf,%lf", &nearLa, &nearLo) == 2;
    auto address = [&](pbf::Tags const& t, double la, double lo) { if ((close && std::hypot(la - nearLa, lo - nearLo) > .18) || !t.has("addr:housenumber") || !t.has("addr:street")) return; ++seen; std::string l = "A\t" + std::to_string(la) + "\t" + std::to_string(lo); for (char const* k : {"addr:street", "addr:housenumber", "addr:postcode", "addr:city"}) l += "\t" + str(t.get(k)); if (a.size() < want) a.push_back(l); else if (size_t const i = rnd() % seen; i < want) a[i] = l; };
    auto zone = [&](pbf::Tags const& t, char const* kind, int64_t id) { auto const b = t.get("boundary"); if (b == "low_emission_zone" || b == "limited_traffic_zone" || t.get("toll:scheme") != "" || b == "toll" || t.get("type") == "toll") ++n["zone"][str(b) + " | " + str(t.get("name")) + " | " + kind + std::to_string(id)]; };
    q.no = [&](pbf::Node const& x) { address(x.tags, x.lat, x.lon); if (x.tags.get("highway") == "milestone") ++n["milestones"][x.tags.has("distance") ? (x.tags.has("ref") ? "with km and road" : "with km") : "without km"]; };
    q.wa = [&](pbf::Way const& w) { auto const& t = w.tags; zone(t, "w", w.id); auto const h = t.get("highway"); if (h.empty() || h == "footway" || h == "path" || h == "steps" || h == "cycleway" || h == "pedestrian") return;
      for (char const* k : {"maxspeed", "maxspeed:type", "source:maxspeed", "zone:maxspeed"}) if (auto const m = t.get(k); !m.empty() && !parseSpeed(m) && (std::string_view(k) == "maxspeed" || m.find(':') != m.npos)) ++n[k][str(m)];
      for (auto const& [k, m] : t.items) if (k.ends_with(":conditional") && (k.starts_with("access") || k.starts_with("motor") || k.starts_with("vehicle") || k.starts_with("oneway"))) ++n[packHours(t).empty() ? "hours not used" : "hours used"][str(k) + "=" + str(m)];
      if (t.get("toll") == "yes" || t.has("toll:motorcar")) ++n["toll"][str(t.get("name")) + " " + str(t.get("ref"))]; if (t.has("motor_vehicle") && t.get("motor_vehicle") != "no" && t.get("motor_vehicle") != "yes") ++n["motor_vehicle"][str(t.get("motor_vehicle"))]; ++n["roads"][t.has("maxspeed") ? "with limit" : "without limit"]; };
    q.re = [&](pbf::Relation const& r) { zone(r.tags, "r", r.id); };
    for (size_t i = 0; i < f.blobCount(); ++i) f.decode(i, q);
    for (auto const& l : a) std::printf("%s\n", l.c_str()); std::printf("addresses %zu\n", seen);
    for (auto const& [k, m] : n) { std::vector<std::pair<int, std::string>> o; int sum = 0; for (auto const& [x, y] : m) { o.push_back({-y, x}); sum += y; } std::sort(o.begin(), o.end()); std::printf("## %s: %d in %zu ways\n", k.c_str(), sum, o.size()); for (size_t i = 0; i < std::min<size_t>(o.size(), 14); ++i) std::printf("  %6d %s\n", -o[i].first, o[i].second.substr(0, 150).c_str()); }
    return 0;
  }
  auto atlas = [&](int from) { std::vector<std::shared_ptr<Region const>> r; for (int i = from; i < c; ++i) r.push_back(std::make_shared<Region const>(v[i])); return std::make_shared<Atlas const>(r); };
  auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  if (cmd == "path" && c >= 6) {  // path bike|foot lat,lon lat,lon file...
    double a, b, x, y; if (std::sscanf(v[3], "%lf,%lf", &a, &b) != 2 || std::sscanf(v[4], "%lf,%lf", &x, &y) != 2) return 1; std::vector<std::shared_ptr<Region const>> r; for (int i = 5; i < c; ++i) r.push_back(std::make_shared<Region const>(v[i]));
    if (char const* dir = std::getenv("VIARO_HEIGHTS")) for (auto const& e : std::filesystem::directory_iterator(dir)) {  // x-y.bin, 256 x 256 int16
      unsigned hx, hy; if (std::sscanf(e.path().filename().c_str(), "%u-%u.bin", &hx, &hy) != 2) continue; MappedFile f(e.path().string()); std::vector<int16_t> h(f.size() / 2); std::memcpy(h.data(), f.data(), h.size() * 2); heights().put(hx, hy, std::move(h)); }
    auto all = std::make_shared<Atlas const>(r, true); RouteOptions o; o.mode = std::string(v[2]) == "foot" ? Mode::Foot : Mode::Bike; auto t1 = now(); Trip t(all, {a, b, x, y}, -1, o); auto t2 = now();
    if (!std::getenv("VIARO_QUIET")) for (auto const& m : t.guide().turns) { double la, lo; unproject(t.guide().pointAt(m.at), la, lo); std::printf("%8.0f %-12s %s|%s  %.5f,%.5f\n", m.at, kTurnNames[size_t(m.turn)], m.ref.c_str(), m.name.c_str(), la, lo); }
    std::string const js = t.json(); std::printf("%s ", js.substr(js.find("\"up\""), 24).c_str());
    std::printf("%.2f km %.0f min, ends %.0f m away; %.0f ms, %zu steps, %zu turns\n", t.guide().metres() / 1000, t.guide().seconds() / 60, [&] { Pt e = t.guide().pts.back(), w = project(x, y); return std::hypot(double(e.x) - w.x, double(e.y) - w.y) * metresPerUnit(w.y); }(), t2 - t1, all->net->settled, t.guide().turns.size()); return 0;
  }
  if (cmd == "hours" && c >= 5) {  // hours file n seconds-since-1970 : random trips at that time, with and without looking at closing hours
    auto reg = std::make_shared<Region const>(v[2]); auto all = std::make_shared<Atlas const>(std::vector{reg}); int64_t const when = std::atoll(v[4]); std::mt19937 rnd(7); auto const& nd = reg->roads.nodes; double la, lo; int bad[2]{}, trips = 0, longer = 0; double ms[2]{}, sec[2]{}, worst = 0; double cla = 51.51, clo = -.1; if (char const* k = std::getenv("VIARO_NEAR")) std::sscanf(k, "%lf,%lf", &cla, &clo);
    std::printf("%zu roads with hours\n", reg->roads.timed.size()); try { Trip warm(all, {cla, clo, cla + .01, clo + .02}, -1, {}); } catch (Error const&) {}
    for (int i = 0; i < std::atoi(v[3]); ++i) {
      std::vector<double> p; for (int k = 0; k < 2; ++k) { do { unproject({nd[rnd() % (nd.size() - 1)].x, nd[rnd() % 1].y}, la, lo); auto const& q = nd[rnd() % (nd.size() - 1)]; unproject({q.x, q.y}, la, lo); } while (std::abs(la - cla) > .1 || std::abs(lo - clo) > .2); p.push_back(la); p.push_back(lo); }
      double s[2]{}; bool ok = true;
      for (int way = 0; way < 2 && ok; ++way) try {  // 0: as if it were Sunday, 3 in the morning
        Trip::clock = way ? when : 1798945200; auto t0 = now(); Trip t(all, p, -1, {}); double const took = now() - t0; ms[way] += took; if (way) worst = std::max(worst, took); s[way] = t.guide().seconds(); auto const& z = t.guide().stretches; bool hit = false;
        for (size_t k = 0; k < z.size(); ++k) if (!z[k].hours.empty()) { double const mid = (z[k].from + (k + 1 < z.size() ? z[k + 1].from : t.guide().metres())) / 2; if (closedAt(z[k].hours, z[k].direction, minuteOfWeek(when + int64_t(t.guide().timeAt(mid))))) { hit = true; if (way && c > 5) { double a, b; unproject(t.guide().pointAt(mid), a, b); std::printf("  through %s %.5f,%.5f\n", std::string(z[k].name).c_str(), a, b); } } }
        bad[way] += hit;
      } catch (Error const&) { ok = false; }
      if (!ok) continue; ++trips; sec[0] += s[0]; sec[1] += s[1]; longer += s[1] > s[0] + 1;
    }
    std::printf("%d trips: through closed roads %d before, %d now; %d trips changed, %.1f -> %.1f min; %.1f -> %.1f ms, worst %.1f\n", trips, bad[0], bad[1], longer, sec[0] / trips / 60, sec[1] / trips / 60, ms[0] / trips, ms[1] / trips, worst); return 0;
  }
  if (cmd == "through" && c >= 5) {  // through file lat,lon[:metres] ... : stops, with metres only an area to come through
    std::vector<double> pts, wide; for (int i = 3; i < c; ++i) { double a, b, m = 0; if (std::sscanf(v[i], "%lf,%lf:%lf", &a, &b, &m) < 2) return 1; pts.push_back(a); pts.push_back(b); if (i > 3) wide.push_back(m); }
    auto all = std::make_shared<Atlas const>(std::vector{std::make_shared<Region const>(v[2])}); RouteOptions o; o.noToll = std::getenv("VIARO_NOTOLL"); if (char const* k = std::getenv("VIARO_CLOCK")) Trip::clock = std::atoll(k); auto t1 = now(); Trip t(all, pts, -1, o, nullptr, wide); auto t2 = now(); auto const& g = t.guide();
    for (auto const& m : g.turns) { double la, lo; unproject(g.pointAt(m.at), la, lo); std::printf("%8.0f %-12s %s|%s  %.5f,%.5f\n", m.at, kTurnNames[size_t(m.turn)], m.ref.c_str(), m.name.c_str(), la, lo); }
    for (size_t i = 0; i < g.stops.size(); ++i) { double la, lo; Pt const at = g.pointAt(g.stops[i]), w = project(pts[i * 2 + 2], pts[i * 2 + 3]); unproject(at, la, lo); std::printf("stop %zu at %.0f m: %.5f,%.5f, %.0f m from its middle, road %s\n", i, g.stops[i], la, lo, std::hypot(double(at.x) - w.x, double(at.y) - w.y) * metresPerUnit(w.y), std::string(g.stretch(g.stops[i]).name).c_str()); }
    { auto j = t.json(); size_t const f = j.find("\"fees\""); std::printf("%s\n", j.substr(f, j.find(']', f) - f + 1).c_str()); } std::printf("%.1f km %.0f min, %.0f ms, %zu steps\n", g.metres() / 1000, g.seconds() / 60, t2 - t1, all->net->settled); return 0;
  }
  if (cmd == "areas" && c >= 4) {  // areas file n : random routes through an area. With shortcuts and without the same, never dearer than through single roads there
    Pack p(v[2]); Roads r(p); Overlay ov(p, r); Router fast(r), slow(r); fast.overlay = &ov; std::srand(c > 4 ? unsigned(std::atoi(v[4])) : 5); int const n = std::atoi(v[3]); int bad = 0, had = 0; double tf = 0, most = 0, td = 0; std::vector<Pt> l;
    for (int i = 0; i < n; ++i) {
      auto pick = [&] { auto const& x = r.nodes[(size_t(std::rand()) << 16 ^ size_t(std::rand())) % r.meta.nodes]; return Pt{x.x + 40, x.y - 60}; }; Pt const a = pick(), b = pick(); Area const m{pick(), 300. + std::rand() % 4000}; RouteOptions o; o.noMotorway = i % 4 == 3;
      auto t1 = now(); auto x = fast.route(a, b, -1, o, {}, &m); auto t2 = now(); auto y = slow.route(a, b, -1, o, {}, &m); auto t3 = now(); auto z = fast.route(a, b, -1, o); auto t4 = now(); tf += t2 - t1; td += t4 - t3; most = std::max(most, t2 - t1);
      if (x.parts.empty() != y.parts.empty() || x.cost != y.cost) { ++bad; std::printf("different: %u / %u\n", x.cost, y.cost); continue; } if (x.parts.empty()) continue; ++had;
      auto const in = fast.inside(m); if (!std::binary_search(in.begin(), in.end(), x.parts[x.pass].half >> 1) || x.cost < z.cost) { ++bad; std::printf("not through the area\n"); }
      for (size_t k = 1; k < x.parts.size(); ++k) if (r.head(x.parts[k - 1].half) != r.tail(x.parts[k].half) || fast.turnCost(x.parts[k - 1].half, x.parts[k].half) >= Router::kNever) { ++bad; std::printf("not joined\n"); break; }
      for (int k = 0; k < 6; ++k) { uint32_t const e = in[size_t(std::rand()) % in.size()]; l.clear(); r.shape(e * 2, l); if (l.size() < 3) continue; Pt const q = l[l.size() / 2]; auto u = fast.route(a, q, -1, o), w = fast.route(q, b, -1, o); if (u.parts.empty() || w.parts.empty() || u.parts.back().half != w.parts[0].half || u.parts.back().half >> 1 != e) continue; if (x.cost > u.cost + w.cost + 200) { ++bad; std::printf("cheaper through one road: %u, %u\n", x.cost, u.cost + w.cost); } }
    }
    std::printf("%d routes through areas, %d wrong; %.1f ms (worst %.1f), without an area %.1f ms\n", had, bad, tf / n, most, td / n); return bad != 0;
  }
  if (cmd == "across" && c >= 5) {  // across lat,lon lat,lon file... : instructions for a route through several files
    double a, b, x, y; if (std::sscanf(v[2], "%lf,%lf", &a, &b) != 2 || std::sscanf(v[3], "%lf,%lf", &x, &y) != 2) return 1; auto t0 = now(); auto all = atlas(4); auto t1 = now(); Trip t(all, {a, b, x, y}, -1, {}); auto t2 = now();
    for (auto const& m : t.guide().turns) { double la, lo; unproject(t.guide().pointAt(m.at), la, lo); std::printf("%8.0f %-12s %s|%s %s  %.5f,%.5f\n", m.at, kTurnNames[size_t(m.turn)], m.ref.c_str(), m.name.c_str(), m.sign.to.c_str(), la, lo); }
    std::printf("%.1f km %.0f min; open and join %.0f ms, %zu links, route %.0f ms, %zu steps\n", t.guide().metres() / 1000, t.guide().seconds() / 60, t1 - t0, all->net->links(), t2 - t1, all->net->settled); return 0;
  }
  if (cmd == "joined" && c >= 6) {  // joined n whole.viaro part... : routes through the parts against those in the one file that holds them all
    auto one = std::make_shared<Region const>(v[3]); auto t0 = now(); auto all = atlas(4); std::printf("%zu links, opened and joined in %.0f ms\n", all->net->links(), now() - t0); auto& w = one->ready(); std::srand(11); int n = std::atoi(v[2]), same = 0, close = 0, bad = 0, crossed = 0; double tw = 0, tj = 0, most = 0; size_t steps = 0;
    for (int i = 0; i < n; ++i) {
      auto pick = [&] { for (;;) { auto const& x = one->roads.nodes[(size_t(std::rand()) << 16 ^ size_t(std::rand())) % one->roads.meta.nodes]; for (auto const& r : all->regions) for (auto const& s : r->ready().snap({x.x, x.y}, 1, 1)) if (s.metres < 1) return Pt{x.x, x.y}; } };
      Pt a = pick(), b = pick(); RouteOptions o; if (i % 5 == 4) o.noMotorway = true; auto t1 = now(); auto x = w.route(a, b, -1, o); auto t2 = now(); auto y = all->net->route(a, b, -1, o); auto t3 = now(); if (!o.noMotorway) { tw += t2 - t1; tj += t3 - t2; most = std::max(most, t3 - t2); steps += all->net->settled; }
      bool joined = true, over = false; for (size_t k = 1; k < y.parts.size(); ++k) { auto const &p = y.parts[k - 1], &q = y.parts[k]; Roads const &r = *all->roads[p.layer], &z = *all->roads[q.layer];
        auto spot = [](Roads const& d, RoutePart const& w, bool end) { std::vector<Pt> l; d.shape(w.half, l); double all = 0, at = 0; for (size_t i = 1; i < l.size(); ++i) all += std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y); double const want = all * (end ? w.to : w.from); for (size_t i = 1; i < l.size(); ++i) { double const d2 = std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y); if (at + d2 >= want - 1e-6) { double const f = d2 > 0 ? (want - at) / d2 : 0; return std::pair(l[i - 1].x + f * (double(l[i].x) - l[i - 1].x), l[i - 1].y + f * (double(l[i].y) - l[i - 1].y)); } at += d2; } return std::pair(double(l.back().x), double(l.back().y)); };
        auto const e = spot(r, p, true), f = spot(z, q, false); joined &= std::hypot(e.first - f.first, e.second - f.second) * metresPerUnit(int32_t(e.second)) < 3; over |= p.layer != q.layer; }
      crossed += over; double const d = double(y.cost) - double(x.cost); if (x.parts.empty() != y.parts.empty() || !joined || std::abs(d) > 6000) { ++bad; double la, lo, lc, ld; unproject(a, la, lo); unproject(b, lc, ld); std::printf("different: %.5f,%.5f %.5f,%.5f cost %u / %u, %.0f / %.0f m, joined %d%s\n", la, lo, lc, ld, x.cost, y.cost, x.metres, y.metres, joined, o.noMotorway ? " (no motorway)" : ""); } else if (d == 0) ++same; else ++close;
    }
    std::printf("%d routes, %d through several files: %d the same, %d within a minute, %d different; one file %.1f ms, joined %.1f ms (worst %.1f, %zu steps)\n", n, crossed, same, close, bad, tw / n, tj / n, most, steps / size_t(n)); return bad != 0;
  }
  if (cmd == "verify" && c >= 3) {  // random routes: with shortcuts and without must cost exactly the same
    Pack p(v[2]); Roads r(p); Overlay ov(p, r); std::printf("levels:"); for (auto const& l : ov.levels) { size_t e = 0; for (uint32_t i = 0; i < l.cells; ++i) e = std::max<size_t>(e, ov.cells[l.firstCell + i + 1].entry - ov.cells[l.firstCell + i].entry); std::printf(" %u cells (max %zu ways in)", l.cells, e); } std::printf(", %.1f MB\n", double(ov.matrix.size()) * 4e-6);
    Router fast(r), slow(r); fast.overlay = &ov; std::srand(7); int bad = 0, n = c > 3 ? std::atoi(v[3]) : 100; double tf = 0, ts = 0, worst = 0; size_t sf = 0, ss = 0;
    for (int i = 0; i < n; ++i) {
      auto pick = [&] { auto const& x = r.nodes[(size_t(std::rand()) << 16 ^ size_t(std::rand())) % r.meta.nodes]; return Pt{x.x + 40, x.y - 60}; }; Pt a = pick(), b = pick();
      auto t0 = std::chrono::steady_clock::now(); auto x = fast.route(a, b, -1, {}); auto t1 = std::chrono::steady_clock::now(); auto y = slow.route(a, b, -1, {}); auto t2 = std::chrono::steady_clock::now();
      double d1 = std::chrono::duration<double, std::milli>(t1 - t0).count(); tf += d1; worst = std::max(worst, d1); ts += std::chrono::duration<double, std::milli>(t2 - t1).count(); sf += fast.settled; ss += slow.settled;
      bool joined = true; for (size_t k = 1; k < x.parts.size(); ++k) joined &= r.head(x.parts[k - 1].half) == r.tail(x.parts[k].half) && fast.turnCost(x.parts[k - 1].half, x.parts[k].half) < Router::kNever;
      if (c > 4 && !x.parts.empty()) {  // the same again with closed roads on the way
        std::vector<std::pair<Half, uint32_t>> ex; std::vector<Half> used; for (int k = 0; k < 12; ++k) { Half h = x.parts[size_t(std::rand()) % x.parts.size()].half; if (std::find(used.begin(), used.end(), h) == used.end()) { used.push_back(h); ex.push_back({h, k % 3 ? 180000u : 3000u}); } }
        t0 = std::chrono::steady_clock::now(); x = fast.route(a, b, -1, {}, ex); worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); y = slow.route(a, b, -1, {}, ex);
        if (fast.route(a, b, -1, {}).cost != slow.route(a, b, -1, {}).cost) { ++bad; std::printf("weights were not put back\n"); }
      }
      if (x.cost != y.cost || !joined || std::abs(x.metres - y.metres) > 500) { ++bad; if (bad < 6) std::printf("different: cost %u / %u, %.0f / %.0f m, joined %d\n", x.cost, y.cost, x.metres, y.metres, joined); }
    }
    std::printf("%d routes, %d different; with shortcuts %.1f ms (worst %.1f, %zu steps), without %.1f ms (%zu steps)\n", n, bad, tf / n, worst, sf / size_t(n), ts / n, ss / size_t(n)); return bad != 0;
  }
  std::fprintf(stderr, "viaro import in.osm.pbf out.viaro tempdir [threads] | tile file z x y | check file\n"); return 1;
} catch (std::exception const& e) { std::fprintf(stderr, "error: %s\n", e.what()); return 1; }
