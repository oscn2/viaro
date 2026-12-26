#include "../src/importer.h"
#include "../src/api.h"
#include "../src/guide.h"
#include "../src/pack.h"
#include "../src/router.h"
#include "../src/search.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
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
  if (cmd == "track" && c >= 5) {  // track file lat,lon lat,lon : "seconds lat lon speed bearing tunnel" once per second, for simulated drives
    Region r(v[2]); double a, b, x, y; std::sscanf(v[3], "%lf,%lf", &a, &b); std::sscanf(v[4], "%lf,%lf", &x, &y); auto q = r.ready().route(project(a, b), project(x, y), -1, {}); if (q.parts.empty()) return 1; Guide g(r.roads, q, {});
    for (double t = 0; t < g.seconds(); ++t) { size_t i = size_t(std::lower_bound(g.time.begin(), g.time.end(), t) - g.time.begin()); i = std::clamp<size_t>(i, 1, g.time.size() - 1); double l = g.time[i] - g.time[i - 1], d = g.dist[i - 1] + (g.dist[i] - g.dist[i - 1]) * (l > 0 ? std::clamp((t - g.time[i - 1]) / l, 0., 1.) : 0), sp = l > 0 ? (g.dist[i] - g.dist[i - 1]) / l : 0, br, la, lo; unproject(g.pointAt(d, &br), la, lo); std::printf("%.0f %.6f %.6f %.1f %.0f %d\n", t, la, lo, std::min(sp, 40.), br, (g.stretch(d).flags & Tunnel) != 0); }
    return 0;
  }
  if (cmd == "search" && c >= 5) {  // search file lat,lon query...
    Pack p(v[2]); Search s(p); double a, b; std::sscanf(v[3], "%lf,%lf", &a, &b);
    for (int i = 4; i < c; ++i) { auto t0 = std::chrono::steady_clock::now(); auto r = s.find(v[i], project(a, b), 6); std::printf("\"%s\"  %.1f ms\n", v[i], std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); for (auto const& h : r) std::printf("   %-34s %-20s %-12s %7.1f km  %.2f\n", (h.name + (h.number.empty() ? "" : " " + h.number)).c_str(), h.city.c_str(), h.cls.c_str(), h.metres / 1000, h.score); }
    return 0;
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
