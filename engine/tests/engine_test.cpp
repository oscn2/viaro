// Self-contained tests: viaro_test <small.osm.pbf> <tempdir>
#include "hours.h"
#include "zones.h"
#include "changes_test.h"
#include "../tools/limit.h"
#include "../tools/ear.h"
#include "../src/api.h"
#include "../src/geom.h"
#include "../src/guide.h"
#include "../src/importer.h"
#include "../src/pack.h"
#include "../src/schema.h"
#include "../src/search.h"
#include "../src/coast.h"
#include "../src/tiles.h"
#include "../src/traffic.h"
#include "../src/contours.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <unistd.h>
using namespace viaro;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
static int turned = 0;
template <class F> bool throws(F&& f) { try { f(); } catch (Error const&) { return true; } return false; }
static std::string slurp(std::string const& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void spit(std::string const& p, std::string const& d) { std::ofstream f(p, std::ios::binary); f << d; }

// Everything a phone does with a region: route, follow, search. Must end or throw, whatever is in the file.
static int useAll(Pack const& p, std::mt19937& rnd, int trips) {
  Roads r(p); Overlay ov(p, r); Router fast(r), plain(r); fast.overlay = &ov; Search s(p); int found = 0;
  if (r.nodes.size() < 10) return 0;
  for (int i = 0; i < trips; ++i) {
    auto a = r.nodes[rnd() % (r.nodes.size() - 1)], b = r.nodes[rnd() % (r.nodes.size() - 1)]; Pt pa{a.x, a.y}, pb{b.x, b.y};
    auto q = fast.route(pa, pb, -1, {}), w = plain.route(pa, pb, -1, {});
    CHECK(q.parts.empty() == w.parts.empty()); if (q.parts.empty()) continue;
    ++found; CHECK(std::abs(double(q.cost) - double(w.cost)) <= 2 + double(w.cost) * 1e-3);
    Guide g(r, q, {}); CHECK(g.turns.back().turn == Turn::Arrive && std::abs(g.metres() - q.metres) < 5); CHECK(g.json().size() > 20);
    for (size_t k = 1; k < g.turns.size(); ++k) CHECK(g.turns[k].at >= g.turns[k - 1].at);
    Navigator n(g); State st{}; double t = 0; for (double at = 0; at < g.metres() + 12; at += 12, ++t) { double la, lo, br; unproject(g.pointAt(std::min(at, g.metres()), &br), la, lo); st = n.update({la, lo, 12, br, 5, t}); CHECK(!st.offRoute); }
    CHECK(st.arrived); CHECK(Navigator::json(st).size() > 20);
    { Guide w = g; double const m = g.metres(); if (m > 900) { auto z = w.stretches.front(); z.flags = 0; auto put = [&](double from, bool t) { z.from = from; z.flags = t ? Tunnel : 0; w.stretches.push_back(z); };
      w.stretches.clear(); put(0, false); put(100, true); put(200, false); put(400, true); put(500, false); put(560, true); put(700, false);  // 100 m alone; 300 m with a gap of 60 m
      CHECK(!w.covered(150)); CHECK(!w.covered(300)); CHECK(w.covered(450)); CHECK(w.covered(530)); CHECK(w.covered(690)); CHECK(!w.covered(710)); } }
    // Driving the other way when the route is asked for: the way must begin ahead, with an instruction to turn round.
    { double br; g.pointAt(1, &br); double const mine = std::fmod(br + 180, 360); auto z = fast.route(pa, pb, mine, {}); double const had = z.metres; size_t const parts = z.parts.size(); turnFirst(r, fast, z, mine); CHECK(!z.parts.empty()); double sum = 0;
      for (size_t k = 0; k < z.parts.size(); ++k) { auto const& x = z.parts[k]; CHECK(x.from >= 0 && x.to <= 1 && x.from <= x.to); sum += r.length(x.half) * (x.to - x.from); if (k) { auto const& y = z.parts[k - 1]; CHECK(r.head(y.half) == r.tail(x.half)); if (x.half == (y.half ^ 1)) CHECK(std::abs(y.to + x.from - 1) < 1e-6); } }
      CHECK(std::abs(sum - z.metres) < 1 && z.metres >= had - 1); if (z.parts.size() > parts) { Guide w(r, z, {}); CHECK(w.turns.front().turn == Turn::UTurn || w.turns.front().at < 450); CHECK(std::any_of(w.turns.begin(), w.turns.end(), [](auto const& m) { return m.turn == Turn::UTurn; })); ++turned; } }
    double la, lo; unproject(pa, la, lo); Navigator away(g); for (int k = 0; k < 6; ++k) st = away.update({la + .02, lo + .02 * k, 14, -1, 5, double(k)}); CHECK(st.offRoute);
  }
  for (char const* q : {"a", "bahnhof", "strasse 5", "sanct galen", "\xff\xfe", "   ", "1 2 3 4 5 6 7 8 9 10"}) s.find(q, {r.nodes[0].x, r.nodes[0].y}, 8);
  s.nearest("restaurant", {r.nodes[0].x, r.nodes[0].y}, 5); s.describe({r.nodes[0].x, r.nodes[0].y}, 100);
  return found;
}

static void hoursTest() {
  auto pack = [](std::vector<pbf::Tag> t) { pbf::Tags x; x.items = std::move(t); return packHours(x); }; constexpr int tue = 1440, sat = 5 * 1440, sun = 6 * 1440;
  auto h = pack({{"motor_vehicle:conditional", "no @ (Mo-Fr 08:15-09:15,14:45-15:45; SH off)"}}); CHECK(closedAt(h, 0, tue + 500)); CHECK(closedAt(h, 1, tue + 900)); CHECK(!closedAt(h, 0, tue + 600)); CHECK(!closedAt(h, 0, sat + 500));
  h = pack({{"motor_vehicle:conditional", "no @ (Mo-Fr 07:00-10:00;15:00-19:00); yes @ permit"}}); CHECK(closedAt(h, 0, tue + 16 * 60)); CHECK(!closedAt(h, 0, sun + 16 * 60));
  h = pack({{"motor_vehicle:backward:conditional", "no @ (Mo-Sa 08:00-19:00)"}}); CHECK(!closedAt(h, 0, tue + 700)); CHECK(closedAt(h, 1, tue + 700));
  h = pack({{"vehicle:conditional", "destination @ (Mo-Su 20:00-04:00)"}}); CHECK(closedAt(h, 0, tue + 60)); CHECK(closedAt(h, 0, tue + 1300)); CHECK(!closedAt(h, 0, tue + 300)); CHECK(closedAt(h, 0, 60));  // Monday 1:00 belongs to Sunday
  h = pack({{"motor_vehicle:conditional", "no @ (07:00-22:00); yes @ (Sa,Su 10:00-12:00)"}}); CHECK(!closedAt(h, 0, sat + 660)); CHECK(closedAt(h, 0, sat + 800)); CHECK(closedAt(h, 0, tue + 660));
  CHECK(pack({{"motor_vehicle:conditional", "no @ (weight>3.5)"}}).empty()); CHECK(pack({{"motor_vehicle:conditional", "no @ (Mo-Fr 07:00-19:00 AND weight>7.5)"}}).empty()); CHECK(pack({{"motor_vehicle:conditional", "no @ (Nov-May)"}}).empty()); CHECK(pack({{"motor_vehicle:conditional", "yes @ (08:00-10:00)"}}).empty()); CHECK(pack({{"motor_vehicle:conditional", "no @ ("}, {"access:conditional", "@@;;(("}}).empty());
  h = pack({{"access:conditional", "no @ (Su)"}}); CHECK(closedAt(h, 0, sun + 5)); CHECK(!closedAt(h, 0, sat + 700)); CHECK(weeklyMinutes("(Mo-Sa 07:00-19:00)") == 72 * 60); CHECK(weeklyMinutes("(24/7)") == 10080);
  auto const& z = zones()[0]; CHECK(z.inside(51.5113, -.1281)); CHECK(!z.inside(51.5308, -.1238)); CHECK(!z.inside(51.4627, -.1145)); CHECK(z.charged(tue + 700, 105)); CHECK(!z.charged(tue + 1200, 105)); CHECK(!z.charged(sat + 600, 109)); CHECK(!z.charged(tue + 700, 1228));
}
static void moreTests() {
  {  // the words for a way
    auto say = [](std::vector<SeenWay> w, bool across = false, WayKind on = WayKind::Street) { Scene s; s.ways = std::move(w); s.across = across; s.on = on; return phraseKey(phraseFor(s, Mode::Bike)); }; auto way = [](int a, WayKind k, bool taken = false, double at = 1e9) { SeenWay w; w.angle = a; w.kind = k; w.taken = taken; w.at = at; return w; };
    using K = WayKind; CHECK(say({way(-45, K::MainRoad), way(0, K::CyclePath, true), way(45, K::MainRoad)}) == "between_cycle_path_main_road"); CHECK(say({way(-90, K::Street), way(0, K::Street), way(90, K::Street, true)}) == "");
    CHECK(say({way(-20, K::Street, true), way(15, K::Street)}) == "fork_left"); CHECK(say({way(-90, K::Street, true, 0), way(-85, K::Street, false, -15), way(0, K::MainRoad)}) == "2_left_street");
    CHECK(say({way(-90, K::Street), way(90, K::CyclePath, true), way(80, K::Street)}) == "right_cycle_path"); CHECK(say({way(-88, K::MainRoad), way(5, K::Street, true), way(92, K::MainRoad)}, true) == "cross+"); CHECK(say({}) == "");
  }
  for (auto [t, n] : {std::pair{"DE:urban", 50}, {"FR:rural", 80}, {"BE:motorway", 120}, {"DK:motorway", 130}, {"PL:motorway", 140}, {"DE:motorway", 255}, {"BE-VLG:rural", 70}, {"BE-WAL:rural", 90}, {"DE:zone:30", 30}, {"DE:zone30", 30}, {"AT:zone:20", 20}, {"DE:20", 20}, {"AT:city_limit40", 40}, {"AT:shared_zone20", 20}, {"CZ:urban_trunk", 80}, {"CZ:", 0}, {"DE:sign", 0}, {":", 0}, {"RU:urban", 60}, {"GB:nsl_single", 97}, {"50", 50}, {"30 mph", 48}, {"signals", 0}, {"NL:living_street", 15}}) CHECK(parseSpeed(t) == n);
  CHECK(foldText("Ștefan cel Mare") == "stefan cel mare"); CHECK(foldText("Αθήνα") == foldText("ΑΘΗΝΑ")); CHECK(foldText("Орёл") == foldText("орел"));
  auto tags = [](std::vector<pbf::Tag> t) { pbf::Tags x; x.items = std::move(t); return x; };
  CHECK(ZoneBuilder::wanted(tags({{"boundary", "low_emission_zone"}, {"name", "A"}}))); CHECK(!ZoneBuilder::wanted(tags({{"boundary", "low_emission_zone"}, {"name", "A"}, {"hgv", "no"}}))); CHECK(!ZoneBuilder::wanted(tags({{"boundary", "low_emission_zone"}, {"name", "A"}, {"motorcar", "yes"}}))); CHECK(!ZoneBuilder::wanted(tags({{"boundary", "administrative"}, {"name", "A"}})));
  Pt const m = project(45, 9), n = project(45.01, 9.01); Line sq{{m.x, m.y}, {n.x, m.y}, {n.x, n.y}, {m.x, n.y}, {m.x, m.y}}; ZoneBuilder b; b.add(tags({{"boundary", "limited_traffic_zone"}, {"name", "ZTL"}, {"vehicle", "permit"}, {"vehicle:conditional", "yes @ (20:00-07:00)"}}), {{sq, {}}}); std::string const d = b.build(); auto z = readZones(d);
  CHECK(z.size() == 1 && z[0].name == "ZTL" && z[0].kind == MapZone::Permit && z[0].inside(project(45.005, 9.005)) && !z[0].inside(project(45.02, 9.005)) && !z[0].inside(project(45.005, 9.00001))); CHECK(z[0].holds(1440 + 600)); CHECK(!z[0].holds(1440 + 1300));
  for (size_t i = 0; i < d.size(); ++i) throws([&] { readZones(std::string_view(d).substr(0, i)); }); CHECK(readZones({}).empty());
}
int main(int c, char** v) {
  hoursTest(); moreTests();
  memoryLimit(); if (c < 3) return 2;
  std::string const pbf = v[1], dir = v[2], out = dir + "/t.viaro";
  changestest::run(pbf, dir, [](bool ok) { CHECK(ok); });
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
  CHECK(foldText("Zürich-Œx ÉÇ") == "zurich-oex ec"); CHECK(splitWords("a-b  c1").size() == 3);
  { auto l = parseLanes("left|through|through;right"); CHECK(l.size() == 3 && l[2].arrows == (AThrough | ARight)); CHECK(parseLanes("").empty() && parseLanes("|").size() == 2); }
  CHECK(cameraLimit("80") == 80 && cameraLimit("50 mph") == 80 && cameraLimit("none") == 0 && cameraLimit("") == 0 && cameraLimit("9999") == 0 && cameraLimit("80;60") == 0);
  {  // platforms: numbers of the station first, the place where people stand before the track
    std::vector<Platform> v; Pt const o = project(47.35, 7.9); double const m = 1 / metresPerUnit(o.y); auto at = [&](double dx, double dy) { return Pt{int32_t(o.x + dx * m), int32_t(o.y + dy * m)}; };
    pbf::Tags stop{{{"public_transport", "stop_position"}, {"railway", "stop"}, {"local_ref", "7"}, {"uic_ref", "8500218"}}}, area{{{"railway", "platform"}, {"ref", "4;7"}}}, bus{{{"highway", "bus_stop"}, {"local_ref", "B2"}}}, other{{{"railway", "stop"}, {"ref", "7"}, {"uic_ref", "8500999"}}}, none{{{"railway", "platform"}}}, street{{{"highway", "residential"}, {"ref", "7"}}};
    addPlatforms(stop, at(300, 0), v); addPlatforms(area, at(330, 6), v); addPlatforms(bus, at(40, 40), v); addPlatforms(other, at(20, 0), v); { Line const ring{at(0, 0), at(200, 0), at(200, 9), at(0, 9), at(0, 0)}; std::vector<Pt> const st{at(-5, 4), at(20, 5), at(90, 20), at(150, 4)}; CHECK(wayUp(st, ring, at(100, 4)) == at(150, 4)); CHECK(wayUp({}, ring, at(100, 4)) == at(100, 4)); }
    addPlatforms(none, o, v); addPlatforms(street, o, v); CHECK(v.size() == 5); sortPlatforms(v);
    std::string_view const s(reinterpret_cast<char const*>(v.data()), v.size() * sizeof(Platform)); Pt q; auto is = [&](Pt e) { return q == e; };
    CHECK(findPlatform(s, o, "7", 8500218, true, q) && is(at(330, 6))); CHECK(findPlatform(s, o, "7A-C", 8500218, true, q) && is(at(330, 6))); CHECK(findPlatform(s, o, "7", 8500999, true, q) && is(at(20, 0)));
    CHECK(findPlatform(s, o, "4", 8500218, true, q) && is(at(330, 6))); CHECK(findPlatform(s, o, "b2", 0, false, q) && is(at(40, 40))); CHECK(!findPlatform(s, o, "B2", 0, true, q)); CHECK(!findPlatform(s, o, "9", 8500218, true, q)); CHECK(!findPlatform({}, o, "7", 0, true, q));
  }
  // import, twice with different thread counts: identical files
  importRegion({pbf, out, dir, 4, {}}); importRegion({pbf, dir + "/t1.viaro", dir, 1, {}});
  Pack a(out), b(dir + "/t1.viaro"); a.verify(); CHECK(a.tileCount() > 100 && a.tileCount() == b.tileCount()); std::string x, y;
  for (size_t i = 0; i < a.tileCount(); ++i) { auto k = a.entry(i).key; int z = int(k >> 56); uint32_t tx = uint32_t(k >> 28) & 0xfffffff, ty = uint32_t(k) & 0xfffffff; CHECK(a.tile(z, tx, ty, x) && b.tile(z, tx, ty, y) && x == y); }
  CHECK(!a.section("plat").empty() && a.section("plat") == b.section("plat"));
  CHECK(!a.tile(14, 1, 1, x));
  CHECK(a.section("cams").size() >= sizeof(Camera) && a.section("cams") == b.section("cams"));
  for (char const* n : {"rnodes", "rhalf", "redges", "rattr", "rban", "rgeom", "rstr", "sdocs", "swords", "sposts", "saddr", "sstr", "omatrix"}) CHECK(!a.section(n).empty() || std::string(n) == "rban");
  for (char const* n : {"rnodes", "rhalf", "redges", "rgeom", "rstr", "sdocs", "swords", "sstr"}) CHECK(a.section(n).size() == b.section(n).size());  // text numbering depends on thread order
  std::mt19937 trips(4); CHECK(useAll(a, trips, 40) >= 25);
  { Search s(a); CHECK(!s.empty()); auto d = s.ofClass("village"); if (d.empty()) d = s.ofClass("city"); CHECK(!d.empty()); if (!d.empty()) { auto h = s.find(s.nameOf(d[0]), {d[0].x, d[0].y}, 5); CHECK(!h.empty() && h[0].metres < 2000); } }
  { auto rg = std::make_shared<Region>(out); auto const& n = rg->roads.nodes; double la[3], lo[3]; bool ok = false; std::mt19937 q(9);
    for (int i = 0; i < 30 && !ok; ++i) { for (int k = 0; k < 3; ++k) { auto& z = n[q() % (n.size() - 1)]; unproject({z.x, z.y}, la[k], lo[k]); }
      try { Trip tr(rg, {la[0], lo[0], la[1], lo[1], la[2], lo[2]}, -1, {}); ok = tr.guide().stops.size() == 2 && tr.line().size() > 6 && tr.along("fuel,restaurant", 0, 9).front() == '[' && !tr.update({la[0], lo[0], 0, -1, 5, 1}).empty(); } catch (Error const&) {} }
    CHECK(ok); CHECK(throws([&] { Trip x(rg, {la[0], lo[0]}, -1, {}); })); CHECK(throws([&] { rg->find("x", NAN, 0, 3); })); CHECK(rg->find("vaduz", 47.1, 9.5, 5).size() > 20);
    // A name typed in full comes before others that only contain the words.
    { auto first = [&](char const* q) { std::string const r = rg->find(q, 47.14, 9.52, 5); size_t const b = r.find("\"name\":\""); return b == std::string::npos ? std::string() : r.substr(b + 8, r.find('"', b + 8) - b - 8); }; for (char const* q : {"Schloss Vaduz", "Liechtensteinisches Landesmuseum Vaduz", "Vaduz"}) CHECK(first(q) == q); }
    CHECK(rg->find("schloss qwrtz vaduz", 47.1, 9.5, 5).find("aduz") != std::string::npos); CHECK(rg->find("qwrtz", 47.1, 9.5, 5).size() < 5);
    // Addresses in every spelling; what the map does not have is estimated and says so.
    { auto one = [&](std::string const& q, double la, double lo, double within, bool about, char const* name = "") { auto v = rg->hits(q, project(47.14, 9.52), 5); bool const ok = !v.empty() && std::hypot(double(v[0].p.x) - project(la, lo).x, double(v[0].p.y) - project(la, lo).y) * metresPerUnit(v[0].p.y) < within && v[0].about == about && v[0].name.find(name) != std::string::npos; if (!ok) std::fprintf(stderr, "address: %s -> %s %s\n", q.c_str(), v.empty() ? "nothing" : v[0].name.c_str(), v.empty() ? "" : v[0].number.c_str()); CHECK(ok); };
      for (char const* q : {"47.14, 9.52", "47.1400 9.5200", "geo:47.14,9.52?z=3", "47\u00b008'24\"N 9\u00b031'12\"E", "https://maps.google.com/?q=47.1400,9.5200", "https://www.openstreetmap.org/?mlat=47.1400&mlon=9.5200", "N 47.1400 E 9.5200"}) one(q, 47.14, 9.52, 30, false);
      one("4GR9+M3 Vaduz", 47.14169, 9.51772, 60, false); one("8FVF4GR9+M3", 47.14169, 9.51772, 60, false);
      for (char const* q : {"Poststrasse / Landstrasse", "poststrasse y landstrasse", "Landstrasse esq. Poststrasse", "poststr. & landstr.", "Poststrasse und Landstrasse"}) { auto v = rg->hits(q, project(47.2407, 9.5243), 5); CHECK(!v.empty() && v[0].metres < 2500 && v[0].name.find(" / ") != std::string::npos); }
      one("200 m norte de Schloss Vaduz", 47.1412, 9.5244, 150, true, "Schloss");
      int near = 0, all = 0; for (auto const& d : rg->search.ofClass("street")) { std::vector<std::pair<std::string, Pt>> h; rg->search.houses(d, h); if (h.size() < 20) continue; auto const& [nr, at] = h[h.size() / 2]; std::string const q = std::string(rg->search.nameOf(d)) + " " + nr;
        auto good = [&](std::vector<Hit> const& v) { return !v.empty() && std::hypot(double(v[0].p.x) - at.x, double(v[0].p.y) - at.y) * metresPerUnit(at.y) < 150; }; ++all; CHECK(good(rg->hits(q, at, 5))); Search::hide = true; near += good(rg->hits(q, at, 5)); Search::hide = false; }
      if (all < 20 || near < all * 7 / 10) std::fprintf(stderr, "estimates: %d of %d\n", near, all); CHECK(all >= 20 && near >= all * 7 / 10); }
    std::mt19937 z(9); static char const* const bits[] = {" calle ", "cra", " # ", " y ", " esq ", " entre ", " e/ ", "av. ", " norte", " m ", "100 ", " de ", "4gr9+m3", "47.1", "\xc2\xb0", "'", " apto ", "landstrasse", " vaduz", "&", "2c al sur ","12", "7", "9490", "/", "-", " ", " ", "a", "bis", " k-6", "k", "no:", "strasse", "land", "1/2", "\xd0\xba", "\xc3", "\xe0\xb8", ",", ";", "00-950", "#", "99999", "123456789", "\"", " s street", "."};
    for (int i = 0; i < 4000; ++i) { std::string q; for (unsigned k = 0; k < 1 + z() % 9; ++k) q += bits[z() % std::size(bits)]; std::string const heap(q); rg->find(heap, 47.1, 9.5, 5); } }
  {  // other ways: really different, not much slower, every step allowed
    auto at = std::make_shared<Atlas const>(std::vector{std::make_shared<Region const>(out)}); auto const& r = *at->roads[0]; std::mt19937 q(3); int found = 0;
    for (int i = 0; i < 40; ++i) { std::vector<double> p(4); for (size_t k = 0; k < 4; k += 2) { auto const& z = r.nodes[q() % r.nodes.size()]; unproject({z.x, z.y}, p[k], p[k + 1]); }
      std::unique_ptr<Trip> best; try { best = std::make_unique<Trip>(at, p, -1, RouteOptions{}); } catch (Error const&) { continue; }
      auto const l = otherWays(*best, p, -1, {}, nullptr); CHECK(l.size() <= 2); found += int(l.size());
      for (auto const& t : l) { auto const& x = t->parts(); double m = 0; for (size_t k = 0; k < x.size(); ++k) { m += r.length(x[k].half) * (x[k].to - x[k].from); if (k) CHECK(r.tail(x[k].half) == r.head(x[k - 1].half) && at->net->router(0).turnCost(x[k - 1].half, x[k].half) < Router::kNever); }
        CHECK(std::abs(m - t->guide().metres()) < 5 + m * .01); CHECK(t->guide().stops.size() == 1 && std::abs(t->guide().stops[0] - m) < 5 + m * .01); CHECK(t->guide().seconds() <= best->guide().seconds() * 1.35 + 121); CHECK(t->shared(*best) < t->guide().metres() * .81); CHECK(t->json().find("\"roads\":[") != std::string::npos); } }
    CHECK(found > 5);
  }
  {  // the address of a place: the nearest house, none in the lake or for nonsense
    Region const r(out); auto const x = r.address(47.1392, 9.5217, 80); CHECK(x.find("\"nr\":\"") != std::string::npos && x.find("94") != std::string::npos); CHECK(r.address(46, 8, 60).empty()); CHECK(throws([&] { (void)r.address(NAN, 9, 60); }));
  }
  {  // a given line is followed, also after leaving it; nonsense is refused
    auto at = std::make_shared<Atlas const>(std::vector{std::make_shared<Region const>(out)}); std::vector<double> const p{47.2, 9.52, 47.166, 9.51, 47.07, 9.5}; Trip const t(at, p, -1, RouteOptions{}); auto const l = t.line(); { Tour const few(at, p, {}); CHECK(std::abs(few.dist.back() - t.guide().metres()) < 1 && few.find(few.pts[0], 0) == 0); } std::vector<double> g; std::mt19937 q(8);
    for (size_t k = 0; k < l.size(); k += 3) { g.push_back(l[k] + (double(q() % 100) - 50) * 1e-6); g.push_back(l[k + 1] + (double(q() % 100) - 50) * 1e-6); }
    Tour const u(at, g, {}); CHECK(u.missing < 300 && u.parts.size() == u.at.size() && std::is_sorted(u.at.begin(), u.at.end())); Trip const f(u, {g[0], g[1]}, -1, 0, nullptr); CHECK(t.shared(f) > t.guide().metres() * .97 && std::abs(f.guide().metres() - t.guide().metres()) < 400); CHECK(f.json().find("\"tour\":") != std::string::npos);
    size_t const m = g.size() / 4 * 2; Trip const r(u, {g[m] + .004, g[m + 1]}, -1, f.guide().metres() * .3, &f); CHECK(r.guide().metres() > f.guide().metres() * .2 && r.guide().metres() < f.guide().metres() * .9 && r.guide().stops.size() == 1);
    Trip const over(u, {47.17, 9.5, g[m], g[m + 1]}, -1, f.guide().metres() * .3, nullptr); CHECK(over.guide().stops.size() == 2); Trip const end(u, {47.1, 9.5}, -1, 1e9, nullptr); CHECK(end.guide().metres() > 100); Tour const again(f); CHECK(again.parts.size() == f.parts().size());
    for (std::vector<double> const& x : {std::vector<double>{}, {47.1, 9.5}, {47.1, 9.5, 47.1, 9.5}, {NAN, 9.5, 47, NAN}, {0., 0., 89., 170.}, {10., 10., 10.1, 10.1}}) CHECK(throws([&] { Tour y(at, x, {}); })); CHECK(throws([&] { Trip y(u, {NAN, 1}, -1, 0, nullptr); }));
    int rounds = 0; for (uint32_t seed = 1; seed < 6; ++seed) for (auto const& x : roundTrips(at, 47.166, 9.51, 12000, {}, seed & 1, seed)) { ++rounds; CHECK(x->guide().metres() > 7500 && x->guide().metres() < 16500); auto const e = x->line(); CHECK(std::hypot(e[0] - e[e.size() - 3], e[1] - e[e.size() - 2]) < .004); // start and end are the same place: one arrival, at the end, and no instruction missed
      Guide const& gd = x->guide(); Navigator n(gd); State st{}; double time = 0; for (double at = 0; at < gd.metres() + 12; at += 12, ++time) { double la, lo, br; unproject(gd.pointAt(std::min(at, gd.metres()), &br), la, lo); st = n.update({la, lo, 12, br, 5, time}); CHECK(!st.offRoute && (!st.arrived || at > gd.metres() - 60) && std::abs(st.at - at) < 80); } CHECK(st.arrived); }
    CHECK(rounds > 2); CHECK(throws([&] { roundTrips(at, NAN, 9, 1000, {}, false, 1); })); CHECK(roundTrips(at, 10, 10, 5000, {}, false, 1).empty());
  }
  {  // through areas: in order, without an arrival there, and one way without gaps
    auto rg = std::make_shared<Region>(out); auto const& n = rg->roads.nodes; std::mt19937 q(3); int good = 0;
    for (int i = 0; i < 60; ++i) {
      std::vector<double> p, wide; for (int k = 0; k < 5; ++k) { auto& z = n[q() % (n.size() - 1)]; double la, lo; unproject({z.x, z.y}, la, lo); p.push_back(la); p.push_back(lo); if (k) wide.push_back(k == 4 || (i & 1 && k == 2) ? 0 : 200. + q() % 1500); }
      try { Trip t(rg, p, -1, {}, nullptr, wide); auto const& g = t.guide(); ++good; CHECK(g.stops.size() == 4 && std::is_sorted(g.stops.begin(), g.stops.end()) && std::abs(g.stops[3] - g.metres()) < 2); CHECK(std::count_if(g.turns.begin(), g.turns.end(), [](auto const& m) { return m.turn == Turn::Arrive; }) == (i & 1 ? 2 : 1));
        for (size_t k = 1; k < g.pts.size(); ++k) CHECK(std::abs(std::hypot(double(g.pts[k].x) - g.pts[k - 1].x, double(g.pts[k].y) - g.pts[k - 1].y) * metresPerUnit(g.pts[k].y) - (g.dist[k] - g.dist[k - 1])) < 60);
        CHECK(t.json().find("\"stops\":[") != std::string::npos); } catch (Error const&) {}
    }
    CHECK(good > 30);
  }
  {  // the same region twice as one network: every road is known to both, routes stay as cheap
    auto r1 = std::make_shared<Region const>(out), r2 = std::make_shared<Region const>(dir + "/t1.viaro"); Atlas two({r1, r2}); std::mt19937 q(5); auto const& n = r1->roads.nodes; int seen = 0;
    for (int i = 0; i < 30; ++i) { auto &a1 = n[q() % (n.size() - 1)], &b1 = n[q() % (n.size() - 1)]; auto one = r1->ready().route({a1.x, a1.y}, {b1.x, b1.y}, -1, {}), both = two.net->route({a1.x, a1.y}, {b1.x, b1.y}, -1, {}); CHECK(one.cost == both.cost); { auto& m = n[q() % (n.size() - 1)]; Area const w{{m.x, m.y}, 800}; auto x = r1->ready().route({a1.x, a1.y}, {b1.x, b1.y}, -1, {}, {}, &w), y = two.net->route({a1.x, a1.y}, {b1.x, b1.y}, -1, {}, {}, &w); CHECK(x.cost == y.cost && x.parts.empty() == y.parts.empty() && x.cost >= one.cost); } seen += !both.parts.empty(); int alike = 0; if (!both.parts.empty()) { two.net->alike(both.parts[0].layer, both.parts[0].half, [&](uint32_t, Half) { ++alike; }); CHECK(alike == 1); } }
    CHECK(seen > 15); Atlas none({}); CHECK(none.net->route({1, 1}, {2, 2}, -1, {}).parts.empty());
  }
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
  // Road and search data are read in place without checks, so verify() has to notice any damage first.
  for (int i = 0; i < 60; ++i) {
    std::string d = before; for (int k = 0; k < 200; ++k) d[rnd() % d.size()] ^= char(1 + rnd() % 255);
    spit(bad, d); int const f0 = failed; int bad3 = 0; try { Pack p(bad); p.verify(); useAll(p, rnd, 3); bad3 = failed - f0; } catch (Error const&) {} CHECK(bad3 == 0);
  }
  CHECK(noticed == 150); CHECK(throws([] { Pack p("/nonexistent"); }));
  // traffic messages: times, a revoked message, damage of any kind
  CHECK(parseIsoTime("1970-01-02T00:00:00Z") == 86400); CHECK(parseIsoTime("2026-12-26T13:00:00.5+01:00") == parseIsoTime("2026-12-26T12:00:00Z")); CHECK(parseIsoTime("nonsense") == 0);
  { auto msg = [](char const* id, char const* type, char const* extra, bool cancel) { return std::string("<a:Envelope xmlns:a='x'><situation id=\"") + id + "\"><situationRecord xsi:type=\"b:" + type + "\"><generalPublicComment><comment><values><value lang=\"de-CH\">A1 &lt;-&gt; <![CDATA[B]]></value></values></comment><commentType>description</commentType></generalPublicComment><groupOfLocations><alertCLinear><alertCDirection><alertCDirectionCoded>negative</alertCDirectionCoded></alertCDirection><alertCMethod4PrimaryPointLocation><alertCLocation><specificLocation>11</specificLocation></alertCLocation></alertCMethod4PrimaryPointLocation><alertCMethod4SecondaryPointLocation><alertCLocation><specificLocation>12</specificLocation></alertCLocation></alertCMethod4SecondaryPointLocation></alertCLinear></groupOfLocations>" + extra + (cancel ? "<management><lifeCycleManagement><cancel>true</cancel></lifeCycleManagement></management>" : "") + "</situationRecord></situation></a:Envelope>"; };
    std::string const closed = "<roadOrCarriagewayOrLaneManagementType>roadClosed</roadOrCarriagewayOrLaneManagementType>", good = msg("s1", "RoadOrCarriagewayOrLaneManagement", closed.c_str(), false);
    auto v = parseSituations(good); CHECK(v.size() == 1 && v[0].incident.kind == Trouble::Closure && v[0].incident.from == 12 && v[0].incident.to == 11 && !v[0].incident.positive && v[0].incident.de == "A1 <-> B");
    CHECK(parseSituations(msg("s1", "RoadOrCarriagewayOrLaneManagement", (closed + "<forVehiclesWithCharacteristicsOf><vehicleType>lorry</vehicleType></forVehiclesWithCharacteristicsOf>").c_str(), false))[0].incident.kind == Trouble::Danger);  // lorries only
    Traffic t; CHECK(t.feed(good, true) == 1); CHECK(t.feed(msg("s2", "Accident", "", false), false) == 2); CHECK(t.feed(msg("s1", "Accident", "", true), false) == 1); CHECK(throws([&] { t.feed("<Envelope><Fault>no</Fault></Envelope>", true); })); CHECK(t.feed("<a/>", false) == 1); CHECK(!t.now(0));
    for (size_t k = 1; k < good.size(); ++k) throws([&] { parseSituations(std::string_view(good).substr(0, k)); });
    for (int k = 0; k < 3000; ++k) { std::string d = good; for (int q = 0; q < 6; ++q) d[rnd() % d.size()] = "<>/&;\"'= a!-]["[rnd() % 14]; std::string const heap(d); throws([&] { parseSituations(heap); }); }
    Incident i; i.start = 1000; i.end = 5000; CHECK(i.active(2000) && !i.active(6000) && !i.active(50)); i.periods = {{1000, 1500}, {4000, 0}}; CHECK(!i.active(2000) && i.active(4500)); }
  // bicycle and foot: the second network
  { std::string const pf = dir + "/paths.viaro"; importRegion({pbf, pf, dir, 4, {}, true}); importRegion({pbf, dir + "/paths1.viaro", dir, 1, {}, true}); { MappedFile a(pf), b(dir + "/paths1.viaro"); CHECK(a.size() == b.size()); }
    auto reg = std::make_shared<Region const>(pf); reg->pack.verify(); CHECK(!reg->paths.empty() && reg->paths.edges.size() > reg->roads.edges.size()); { auto plain = std::make_shared<Region const>(out); CHECK(plain->paths.empty() && plain->roads.edges.size() == reg->roads.edges.size()); Atlas none({plain}, true); CHECK(none.roads.empty()); }
    auto all = std::make_shared<Atlas const>(std::vector<std::shared_ptr<Region const>>{reg}, true); auto cars = std::make_shared<Atlas const>(std::vector<std::shared_ptr<Region const>>{reg});
    RouteOptions f, b; f.mode = Mode::Foot; b.mode = Mode::Bike; std::vector<double> const pq{47.1410, 9.5215, 47.1660, 9.5100}; int legal = 0, bad = 0;
    for (auto const& o : {f, b}) for (int k = 0; k < 40; ++k) { auto rnd2 = [&] { auto const& n = reg->paths.nodes[rnd() % reg->paths.meta.nodes]; return Pt{n.x, n.y}; }; auto res = all->net->route(rnd2(), rnd2(), -1, o); uint32_t before = kNoHalf; for (auto const& p : res.parts) { (usable(reg->paths.attr(p.half), int(p.half & 1), o.mode) ? legal : bad)++; if (before != kNoHalf && reg->paths.head(before) != reg->paths.tail(p.half)) ++bad; before = p.half; } }
    CHECK(legal > 2000 && !bad); double const flat = Trip(all, pq, -1, f).guide().seconds(); CHECK(flat > 1500 && flat < 4000); CHECK(Trip(cars, pq, -1, {}).guide().seconds() < flat / 3);
    Pt const at = project(pq[0], pq[1]); uint32_t const tx = uint32_t(at.x) >> 17, ty = uint32_t(at.y) >> 17; std::vector<int16_t> hill(65536); for (int i = 0; i < 65536; ++i) hill[size_t(i)] = int16_t(500 + (255 - i / 256) * 4); for (uint32_t i = 0; i < 9; ++i) heights().put(tx - 1 + i % 3, ty - 1 + i / 3, hill);
    CHECK(std::abs(heights().at(at) - 500) < 1100 && heights().at({5, 5}) == Heights::kUnknown); Trip up(all, pq, -1, f); CHECK(up.guide().seconds() > flat + 60); CHECK(up.json().find("\"up\":0,") == std::string::npos); heights().clear(); CHECK(std::abs(Trip(all, pq, -1, f).guide().seconds() - flat) < 1); CHECK(throws([] { heights().put(1, 1, std::vector<int16_t>(5)); }));
    Trip w(all, pq, -1, f); auto const l = w.line(); int off = 0, said = 0; double t = 0; for (size_t i = 0; i + 3 < l.size(); i += 3, t += 8) { auto j = w.update({l[i], l[i + 1], 1.3, -1, 6, t}); off += j.find("\"off\":1") != std::string::npos; said += j.find("\"say\":[[") != std::string::npos; }CHECK(!off && said > 1);
    // who rides away from the route is told once to turn round, and who goes on all the same gets another way
    { Trip r1(all, pq, -1, b); auto const& g = r1.guide(); double br, la, lo; Pt const mid = g.pointAt(g.metres() / 2, &br); unproject(mid, la, lo); std::vector<double> const from{la, lo, pq[2], pq[3]}; double const back = std::fmod(br + 180, 360);
      Trip fwd(all, from, br, b), r2(all, from, back, b); CHECK(fwd.guide().turns[0].turn != Turn::UTurn); int rounds = r2.guide().turns[0].turn == Turn::UTurn; std::string const j = r2.update({la, lo, 5, back, 6, 1}); CHECK(rounds == (j.find("\"say\":[[0,0") != std::string::npos));
      Trip r3(all, from, back, b, nullptr, {}, &r2); std::string const j3 = r3.update({la, lo, 5, back, 6, 6}); if (rounds && r3.guide().turns[0].turn == Turn::UTurn) CHECK(j3.find("\"say\":[[0,0") == std::string::npos); CHECK(r3.guide().metres() >= r2.guide().metres() - 1); }
    // one that replaces another route says so, also when nothing else is to say; and past a corner one is off the route soon
    { Trip one(all, pq, -1, b); auto const& g = one.guide(); double const at0 = g.metres() * .4; double br, la, lo; unproject(g.pointAt(at0, &br), la, lo); one.update({la, lo, 5, br, 5, 1}); Trip two(all, {la, lo, pq[2], pq[3]}, br, b, nullptr, {}, &one); std::string const j2 = two.update({la, lo, 5, br, 5, 2}); double const next = two.guide().turns[0].at; if (next > 30) CHECK(j2.find("\"say\":[[") != std::string::npos);
      for (auto const& m : g.turns) if (std::abs(m.angle) > 70 && std::abs(m.angle) < 110 && m.at > 60 && m.at < g.metres() - 100) { Trip x(all, pq, -1, b); double t1 = 0; int off1 = -1; for (double w = m.at - 50; w < m.at; w += 5) { unproject(g.pointAt(w, &br), la, lo); x.update({la, lo, 5, br, 5, t1++}); } Pt const c = g.pointAt(m.at); g.pointAt(m.at - 3, &br); double const k = 1 / metresPerUnit(c.y);
        for (int i = 1; i < 14 && off1 < 0; ++i) { unproject({int32_t(c.x + std::sin(br / 57.29578) * i * 5 * k), int32_t(c.y - std::cos(br / 57.29578) * i * 5 * k)}, la, lo); if (x.update({la, lo, 5, br, 5, t1++}).find("\"off\":1") != std::string::npos) off1 = i; } CHECK(off1 > 0 && off1 < 9); break; } }
    // by the voice alone
    for (Mode m : {Mode::Bike, Mode::Foot}) { auto const e = ear::many(reg, m, m == Mode::Foot ? 100 : 60, 5); std::printf("by ear: %d rides, %d without a mistake, %d arrived, lost %d times\n", e.rides, e.clean, e.arrived, e.lost); CHECK(e.rides > 35 && e.arrived * 100 > e.rides * 88 && e.clean * 100 > e.rides * 45); } }
  // lines of equal height: a cone, a plain, holes and nonsense
  { int const n = 64, m = n + 4; std::vector<float> h(size_t(m * m)); for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x) h[size_t(y * m + x)] = float(1010 - 12 * std::hypot(x - m / 2., y - m / 2.));
    std::string const t = contourTile(h, n, 100); CHECK(t.size() > 200 && t.find("contour") != std::string::npos && t.find("ele") != std::string::npos); CHECK(mergeTiles({t}).size() > 100);
    std::fill(h.begin(), h.end(), 433.3f); CHECK(contourTile(h, n, 20).empty()); std::fill(h.begin(), h.end(), NAN); CHECK(contourTile(h, n, 20).empty()); CHECK(throws([&] { contourTile(h, n + 1, 20); })); CHECK(throws([&] { contourTile(h, n, 0); }));
    for (int k = 0; k < 60; ++k) { for (auto& v : h) v = k % 3 ? float(rnd() % 3000) / float(1 + k % 7) : rnd() % 9 ? float(rnd() % 90) : k % 2 ? NAN : 1e30f; contourTile(h, n, k % 2 ? 20 : 100); } }
  // messages with coordinates: in the direction of the route, not against it, whatever the input looks like
  { std::string const rec = "<p><situation id='s'><situationRecord xsi:type='sit:RoadOrCarriagewayOrLaneManagement' id='r1'><validity><validityStatus>active</validityStatus></validity><loc><roadName>A-1</roadName><tpegDirection>eastBound</tpegDirection><from><latitude>47.1</latitude><longitude>9.5</longitude></from><to><latitude>47.2</latitude><longitude>9.6</longitude></to></loc><roadOrCarriagewayOrLaneManagementType>roadClosed</roadOrCarriagewayOrLaneManagementType></situationRecord><situationRecord type='Accident' id='r2'><posList>47.3 9.5 47.31 9.51 47.32 9.52</posList></situationRecord></situation></p>";
    auto v = parsePlaced(rec, false); CHECK(v.size() == 2 && v[0].kind == Trouble::Closure && !v[0].both && v[0].heading == 90 && v[0].road == "A-1" && v[0].lines[0][1].second == 9.6 && v[1].kind == Trouble::Accident && v[1].lines[0].size() == 3);
    v = parsePlaced("<situationRecord type='Accident' id='l'><posList>251763.20 153034.13 251800 153100</posList></situationRecord>", true); CHECK(v.size() == 1 && std::abs(v[0].lines[0][0].first - 50.6795) < .002 && std::abs(v[0].lines[0][0].second - 5.8073) < .002);
    std::string const own = "a\tjam\t0\t0\t600\t0\t100000-200000,300000-400000\tA 1\ttext\t35\t47.1,9.5 47.2,9.6;47.3,9.7\nb\tnonsense\t0\t0\t0\t0\t\t\t\t35\t47,9\nshort\tjam\n"; v = parseLines(own); CHECK(v.size() == 1 && v[0].delay == 600 && v[0].periods.size() == 2 && v[0].lines.size() == 2 && v[0].road == "A 1");
    Traffic t; CHECK(t.feedLines("x", own) == 1 && t.now(150000) && t.now(150000)->list.size() == 1 && t.now(250000)->list.empty()); CHECK(t.feedDatex("y", rec) == 2 && t.now(150000)->list.size() == 3); t.drop("x"); CHECK(t.now(150000)->list.size() == 2); t.drop("y"); CHECK(!t.now(150000));
    for (int k = 0; k < 4000; ++k) { std::string d = k % 2 ? rec : own; for (int q = 0; q < 5; ++q) d[rnd() % d.size()] = "<>/&;\"'= -.,9\t\ne"[rnd() % 16]; std::string const heap(d); throws([&] { parsePlaced(heap, k % 4 == 1); }); parseLines(heap); }
    auto rg = std::make_shared<Region const>(out); std::unique_ptr<Trip> go, back; try { go = std::make_unique<Trip>(rg, std::vector<double>{47.2, 9.52, 47.07, 9.5}, -1, RouteOptions{}); back = std::make_unique<Trip>(rg, std::vector<double>{47.07, 9.5, 47.2, 9.52}, -1, RouteOptions{}); } catch (Error const&) {} CHECK(go && back);
    if (go && back) { auto l = go->line(); double const all = go->guide().metres(); TrafficNow now; now.list.resize(1); auto& i = now.list[0]; i.kind = Trouble::Jam; i.lines.resize(1); for (size_t k = 0; k + 2 < l.size(); k += 3) if (l[k + 2] > all * .4 && l[k + 2] < all * .6) i.lines[0].push_back({l[k], l[k + 1]});
      auto o = onRoute(now, go->guide()); CHECK(o.size() == 1 && std::abs(o[0].from - all * .4) < 300 && std::abs(o[0].to - all * .6) < 300); std::reverse(i.lines[0].begin(), i.lines[0].end()); CHECK(onRoute(now, go->guide()).empty()); i.both = true; CHECK(onRoute(now, go->guide()).size() == 1); i.whole = true; CHECK(onRoute(now, go->guide()).size() == 1); i.lines[0].insert(i.lines[0].begin(), {i.lines[0][0].first + .003, i.lines[0][0].second + .003}); CHECK(onRoute(now, go->guide()).empty()); i.whole = false; CHECK(onRoute(now, go->guide()).size() == 1);
      i.lines[0].assign(3, {NAN, 1e300}); onRoute(now, go->guide()); i.lines[0].clear(); onRoute(now, go->guide()); } }
  // shoreline: water on the right of the line
  { Line up{{100, 5000}, {100, -1000}}, island{{2000, 2000}, {2000, 2600}, {2600, 2600}, {2600, 2000}, {2000, 2000}};  // northwards at x = 100: water in the east
    auto v = coastTiles({up, island}, 12, 64, 1, 2); auto at = [&](uint32_t x, uint32_t y) { for (auto& t : v) if (t.x == x && t.y == y) return &t; return (CoastTile*)nullptr; };
    auto t = at(0, 0); CHECK(t && t->shore && t->water.size() == 1 && t->islands.size() == 1); if (t) { CHECK(inside({3000, 3000}, t->water[0]) && !inside({50, 3000}, t->water[0])); CHECK(inside({2300, 2300}, t->islands[0])); }
    CHECK(at(1, 0) == nullptr);  // the line ends in the tile below: nothing is guessed near an open end
    Line ring = island; std::reverse(ring.begin(), ring.end()); auto lagoon = coastTiles({ring}, 12, 64, 1, 1); CHECK(lagoon.size() == 3 && lagoon[0].shore && lagoon[0].water.size() == 1 && !lagoon[1].sea);
    auto sea = coastTiles({island}, 12, 64, 1, 2); CHECK(!sea.empty() && sea[0].islands.size() == 1); for (size_t k = 1; k < sea.size(); ++k) CHECK(sea[k].sea);
    for (int k = 0; k < 400; ++k) { std::vector<Line> l(1 + rnd() % 6); for (auto& w : l) { Pt p{int32_t(rnd() % 20000), int32_t(rnd() % 20000)}; for (int q = 0; q < 12; ++q) { w.push_back(p); p.x += int32_t(rnd() % 3000) - 1500; p.y += int32_t(rnd() % 3000) - 1500; } if (rnd() % 2) w.push_back(w[0]); } coastTiles(l, 12, 64, 4, 3); } }
  // tiles put together: the same way in both regions once, damage noticed or harmless
  { Pack p(out); std::string a, b; size_t mid = p.tileCount() / 2; for (size_t k = 0; k < 40; ++k) { auto e = p.entry(mid + k).key; p.tile(int(e >> 56), uint32_t(e >> 28) & 0xfffffff, uint32_t(e) & 0xfffffff, a); auto twice = mergeTiles({a, a}); CHECK(twice.size() <= a.size() + 64 && mergeTiles({twice, a}) == twice);
      CHECK(withoutCovered(a, 14, 0, 0, [](Pt) { return true; }).empty()); CHECK(withoutCovered(a, 14, 0, 0, [](Pt) { return false; }).size() == a.size()); 
      for (int q = 0; q < 20; ++q) { b = a; for (int w = 0; w < 5; ++w) b[rnd() % b.size()] ^= char(1 + rnd() % 255); throws([&] { mergeTiles({b, a}); }); throws([&] { withoutCovered(b, 14, 1, 1, [](Pt) { return true; }); }); } } }
  // short ways joined to long lines: every metre is still there, one-way roads keep their direction, damage noticed or harmless
  { auto parts = [](std::string_view t) {  // per tile: features with lines, length, sum of the steps of one-way roads, everything else
      struct { size_t lines = 0, others = 0; double metres = 0; int64_t dx = 0, dy = 0; } o; auto un = [](uint64_t v) { return int64_t(v >> 1) ^ -int64_t(v & 1); }; Reader a(t);
      while (a.more()) { a.varint(); auto const layer = a.lenBytes(); std::vector<std::string_view> keys, fs; Reader l(layer); while (l.more()) { auto k = l.varint(); if ((k & 7) == 2) { auto d = l.lenBytes(); if (k >> 3 == 2) fs.push_back(d); if (k >> 3 == 3) keys.push_back(d); } else l.varint(); }
        for (auto d : fs) { Reader f(d); uint64_t type = 0; std::string_view tags, geom; while (f.more()) { auto k = f.varint(); if ((k & 7) == 2) (k >> 3 == 2 ? tags : geom) = f.lenBytes(); else { auto v = f.varint(); if (k >> 3 == 3) type = v; } }
          if (type != 2) { o.others += d.size(); continue; }
          ++o.lines; bool one = false; Reader g(tags); while (g.more()) { auto k = g.varint(); g.varint(); one |= keys[k] == "oneway"; }
          Reader r(geom); while (r.more()) { auto c = r.varint(); for (auto n = c >> 3; n--;) { auto x = un(r.varint()), y = un(r.varint()); if ((c & 7) == 2) { o.metres += std::hypot(double(x), double(y)); if (one) { o.dx += x; o.dy += y; } } } } } }
      return o; };
    Pack p(out); std::string a, b; size_t before = 0, after = 0;
    for (size_t k = 0; k < p.tileCount(); k += std::max<size_t>(1, p.tileCount() / 300)) { auto e = p.entry(k).key; p.tile(int(e >> 56), uint32_t(e >> 28) & 0xfffffff, uint32_t(e) & 0xfffffff, a);
      auto j = joinLines(a, 0); auto x = parts(a), y = parts(j); before += x.lines; after += y.lines; CHECK(std::abs(x.metres - y.metres) < 1e-6 * (1 + x.metres)); CHECK(x.dx == y.dx && x.dy == y.dy && x.others == y.others && y.lines <= x.lines); CHECK(parts(joinLines(j, 0)).lines == y.lines);
      auto thin = parts(joinLines(a, 4)); CHECK(thin.metres <= y.metres + 1e-6 && thin.others == x.others);
      for (int q = 0; q < 6 && !a.empty(); ++q) { b = a; for (int w = 0; w < 5; ++w) b[rnd() % b.size()] ^= char(1 + rnd() % 255); throws([&] { joinLines(b, 4); }); } }
    CHECK(after < before); }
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
