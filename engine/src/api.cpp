#include "api.h"
#include "address.h"
#include "geom.h"
#include "hours.h"
#include "zones.h"
#include <ctime>
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
namespace viaro {
using SV = std::string_view;
namespace {
void quote(std::string& o, SV s) { o += '"'; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (uint8_t(c) < 0x20) o += c == 0x1f ? "\\u001f" : " "; else o += c; } o += '"'; }
std::string upper(std::string s) { auto abc = [](char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }; for (size_t i = 1; i < s.size(); ++i) if (abc(s[i]) && !abc(s[i - 1]) && (i + 1 == s.size() || !abc(s[i + 1]))) s[i] = char(s[i] & ~32); return s; }
// "Carrera 15 # 93-20": how Colombia writes it.
std::string plateSign(Hit const& h) {
  auto const w = splitWords(foldText(h.name)); auto digits = [](SV x) { return !x.empty() && x[0] >= '0' && x[0] <= '9'; }; size_t i = 0; while (i < w.size() && (w[i] == "calle" || w[i] == "carrera" || w[i] == "avenida" || w[i] == "transversal" || w[i] == "diagonal")) ++i;
  return i && i < w.size() && digits(w[i]) && digits(h.number) && h.number.find('-') != std::string::npos ? "# " + upper(h.number) : h.number; }
void hitJson(std::string& o, Hit const& h) {
  double la, lo; unproject(h.p, la, lo); char b[160]; o += "{\"name\":"; quote(o, h.name); o += ",\"nr\":"; quote(o, plateSign(h)); o += ",\"city\":"; quote(o, h.city); o += ",\"cls\":"; quote(o, h.cls); o += ",\"extra\":"; quote(o, h.extra);
  std::snprintf(b, sizeof b, ",\"lat\":%.6f,\"lon\":%.6f,\"m\":%.0f,\"score\":%.3f", la, lo, h.metres, h.score); o += b; if (h.about) o += ",\"about\":1";
}
std::string hitsJson(std::vector<Hit> const& v) { std::string o = "["; for (auto const& h : v) { if (o.size() > 1) o += ','; hitJson(o, h); o += '}'; } return o + "]"; }
template <class F> void eachClass(SV s, F&& f) { while (!s.empty()) { size_t e = std::min(s.find(','), s.size()); f(s.substr(0, e)); s.remove_prefix(std::min(s.size(), e + 1)); } }
bool sane(double la, double lo) { return std::isfinite(la) && std::isfinite(lo) && std::abs(la) <= 85 && std::abs(lo) <= 180; }
Pt at(double la, double lo) { if (!sane(la, lo)) throw Error("position out of range"); return project(la, lo); }
}  // namespace

std::vector<Hit> Region::hits(SV q, Pt near, size_t n) const {
  // The town that was typed wins, also one that is no place of its own on the map and only known from its addresses.
  std::string const said = ' ' + foldText(q) + ' '; bool const nr = std::any_of(said.begin(), said.end(), [](char c) { return c >= '0' && c <= '9'; });
  auto town = [&](Hit const& h) { if (h.type != DocType::Street || h.city.empty()) return 0.; auto const part = h.city.rfind(", "); std::string c = foldText(part == std::string::npos ? SV(h.city) : SV(h.city).substr(part + 2)); for (SV x : {" d.c.", " d.c", " dc", " d c", ","}) if (c.size() > x.size() + 3 && c.ends_with(x)) c.resize(c.size() - x.size()); return c.size() > 2 && said.find(' ' + c + ' ') != std::string::npos && (' ' + foldText(h.name) + ' ').find(' ' + c + ' ') == std::string::npos ? .3 : 0.; };
  auto v = search.find(q, near, nr ? std::max<size_t>(n, 150) : n); auto a = findAddress(search, roads, paths, q, near);
  bool const from = !a.empty() && a[0].about && a[0].type != DocType::Street;  // "200 m north of the church": there the town belongs to the church
  if (!from) for (auto& h : v) h.score += town(h); std::stable_sort(v.begin(), v.end(), [](auto const& x, auto const& y) { return x.score > y.score; });
  if (a.empty()) { if (v.size() > n) v.resize(n); return v; } if (!from) for (auto& h : a) h.score += town(h);
  auto close = [](Hit const& x, Hit const& y) { return std::hypot(double(x.p.x) - y.p.x, double(x.p.y) - y.p.y) * metresPerUnit(x.p.y); };
  bool const exact = std::any_of(v.begin(), v.end(), [](Hit const& x) { return x.exact && x.score > 1.4; }) || std::any_of(a.begin(), a.end(), [](Hit const& x) { return !x.about && !x.number.empty(); }); if (exact) for (auto& h : a) if (h.about) h.score -= .15;
  for (auto& h : a) {  // the same house stays once; an estimate replaces the neighbour that was shown instead
    bool known = false; for (auto& x : v) if (x.name == h.name && x.type == h.type && !x.number.empty() && x.number == h.number && close(x, h) < 300) { known = true; x.score = std::max(x.score, h.score) + (h.about ? 0 : .06); } if (known) continue;
    if (h.about && h.type == DocType::Street) std::erase_if(v, [&](Hit const& x) { return x.name == h.name && x.type == h.type && x.number != h.number && !x.about && close(x, h) < 1200 && x.score < h.score + .3; }); v.push_back(std::move(h)); }
  std::stable_sort(v.begin(), v.end(), [](auto const& x, auto const& y) { return x.score > y.score; }); if (v.size() > n) v.resize(n); return v;
}
std::string Region::find(SV q, double la, double lo, size_t n) const { return hitsJson(hits(q, at(la, lo), n)); }
std::string Region::nearest(SV c, double la, double lo, size_t n) const {
  std::vector<Hit> v; Pt p = at(la, lo); eachClass(c, [&](SV k) { auto h = search.nearest(k, p, n); std::move(h.begin(), h.end(), std::back_inserter(v)); });
  std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.metres < b.metres; }); if (v.size() > n) v.resize(n); return hitsJson(v);
}
std::string Region::address(double la, double lo, double m) const { if (search.empty()) return {}; auto h = search.address(at(la, lo), m); if (h.number.empty()) return {}; std::string o; hitJson(o, h); return o + "}"; }
std::string Region::describe(double la, double lo, double m) const { if (search.empty()) return {}; auto h = search.describe(at(la, lo), m); if (h.name.empty()) return {}; std::string o; hitJson(o, h); return o + "}"; }
Router& Region::ready() const { if (!router) { router = std::make_unique<Router>(roads); router->overlay = &overlay; } return *router; }
std::string Region::roadAt(double la, double lo, double heading) const {
  if (roads.empty()) return {};
  std::vector<Snap> s; { std::lock_guard l(routing); s = ready().snap(at(la, lo), 35, 4); }
  Snap const* best = nullptr; double score = 1e9; int dir = 0;
  for (auto const& x : s) for (int d = 0; d < 2; ++d) { Half h = x.edge * 2 + uint32_t(d); if (!roads.open(h)) continue; double turn = heading < 0 ? 0 : std::abs(std::remainder(roads.leaving(h) * 360. / 256 - heading, 360)); double k = x.metres + turn * .3; if (k < score) { score = k; best = &x; dir = d; } }
  if (!best) return {};
  auto const& a = roads.attr(best->edge * 2); std::string o = "{\"name\":"; quote(o, roads.str(a.name)); o += ",\"ref\":"; quote(o, roads.str(a.ref)); return o + ",\"limit\":" + std::to_string(a.speed[dir]) + ",\"cls\":" + std::to_string(a.cls) + "}";
}

Atlas::Atlas(std::vector<std::shared_ptr<Region const>> r, bool paths) : regions(std::move(r)) {
  if (paths) { std::erase_if(regions, [](auto const& x) { return x->paths.empty(); }); std::vector<Net::Source> s; for (auto const& x : regions) { roads.push_back(&x->paths); s.push_back({&x->paths, nullptr}); } net = std::make_unique<Net>(s); return; }
  std::erase_if(regions, [](auto const& x) { return x->roads.empty(); }); std::vector<Net::Source> s; for (auto const& x : regions) { roads.push_back(&x->roads); s.push_back({&x->roads, &x->overlay}); }
  net = std::make_unique<Net>(s);
}

std::atomic<int64_t> Trip::clock{0};
static int64_t clockNow() { int64_t const t = Trip::clock; return t ? t : int64_t(std::time(nullptr)); }
static int monthDay(int64_t t) { std::time_t const x = std::time_t(t); std::tm l{}; localtime_r(&x, &l); return (l.tm_mon + 1) * 100 + l.tm_mday; }
// Roads that are closed when the car gets there, roughly; and with tolls avoided the roads leading into a charged zone.
static void closedRoads(Roads const& r, std::vector<MapZone> const& mapZones, std::vector<Pt> const& way, bool noToll, std::vector<Half>& out) {
  auto apart = [](Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); };
  int64_t const now = clockNow(); double whole = 0; std::vector<double> at{0}; for (size_t i = 1; i < way.size(); ++i) at.push_back(whole += apart(way[i - 1], way[i]));
  // When one can be there, or -1 far off the way.
  auto when = [&](Pt p) { double best = 1e18, t = -1; for (size_t i = 1; i < way.size(); ++i) { double const a = apart(way[i - 1], p), off = a + apart(p, way[i]) - (at[i] - at[i - 1]); if (off < best) { best = off; t = at[i - 1] + a; } } return best > whole * .6 + 15000 ? -1. : t * 1.35 / (t < 20000 ? 8 : 18); };
  for (uint32_t e : r.timed) {
    if (e >= r.edges.size()) throw Error("damaged road data"); auto const& a = r.attr(e * 2); auto const& n = r.nodes[r.edges[e].from]; double const t = when({n.x, n.y}); if (t < 0) continue; SV const h = r.str(a.minutes);
    for (int d = 0; d < 2; ++d) { bool shut = false; for (int s : {-240, 0, 420}) shut |= closedAt(h, d, minuteOfWeek(now + std::max(0, int(t) + s))); if (shut && r.open(e * 2 + uint32_t(d))) out.push_back(e * 2 + uint32_t(d)); }
  }
  // Edges that lead over a border, from outside to inside.
  auto entries = [&](auto&& border, auto&& inside, auto&& holds) {
    std::vector<uint32_t> edges; border([&](Pt a, Pt b) { int const steps = 1 + (std::max(std::abs(a.x - b.x), std::abs(a.y - b.y)) >> (kCellShift - 1));
      for (int s = 0; s <= steps; ++s) { uint32_t const c = cellOf({a.x + (b.x - a.x) / steps * s, a.y + (b.y - a.y) / steps * s}); for (auto k = std::lower_bound(r.cells.begin(), r.cells.end(), CellEdge{c, 0}); k != r.cells.end() && k->cell == c; ++k) edges.push_back(k->edge); } });
    std::sort(edges.begin(), edges.end()); edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    for (uint32_t e : edges) { auto const& x = r.nodes[r.edges[e].from]; auto const& y = r.nodes[r.edges[e].to]; bool const a = inside(Pt{x.x, x.y}), b = inside(Pt{y.x, y.y}); if (a == b) continue; if (holds(now + int(std::max(0., when({x.x, x.y}))))) out.push_back(e * 2 + (a ? 1 : 0)); }
  };
  if (noToll) for (auto const& z : zones()) { size_t const n = z.line.size() / 2;
    entries([&](auto&& f) { for (size_t i = 0; i < n; ++i) f(project(z.line[i * 2], z.line[i * 2 + 1]), project(z.line[(i + 1) % n * 2], z.line[(i + 1) % n * 2 + 1])); }, [&](Pt p) { double la, lo; unproject(p, la, lo); return z.inside(la, lo); }, [&](int64_t t) { return z.charged(minuteOfWeek(t), monthDay(t)); }); }
  for (auto const& z : mapZones) if (z.kind == MapZone::Permit) { Pt const mid{z.box.x0 / 2 + z.box.x1 / 2, z.box.y0 / 2 + z.box.y1 / 2}; if (when(mid) < 0) continue;
    entries([&](auto&& f) { for (auto const& l : z.rings) for (size_t i = 1; i < l.size(); ++i) f(l[i - 1], l[i]); }, [&](Pt p) { return z.inside(p); }, [&](int64_t t) { return z.holds(minuteOfWeek(t)); }); }
}
std::string Trip::fees() const {
  std::vector<std::pair<std::string, int>> v; auto add = [&](SV s, int zone) { std::string x(s.substr(0, s.find(';'))); if (std::find(v.begin(), v.end(), std::pair{x, zone}) == v.end() && v.size() < 5) v.push_back({x, zone}); };
  auto const& s = m_guide->stretches; auto toll = [&](size_t i) { return (s[i].flags & Toll) && s[i].cls != Ferry && s[i].cls != CarTrain; };
  for (size_t i = 0; i < s.size(); ++i) if (toll(i)) { SV name, tunnel; for (; i < s.size() && toll(i); ++i) { if (tunnel.empty() && s[i].flags & (Tunnel | Bridge) && !s[i].name.empty()) tunnel = s[i].name; if (name.empty()) name = s[i].ref.empty() ? s[i].name : s[i].ref; } add(tunnel.empty() ? name : tunnel, false); }
  int64_t const now = clockNow(); for (auto const& z : zones()) for (double a = 0; a < m_guide->metres(); a += 60) { double la, lo; unproject(m_guide->pointAt(a), la, lo); if (std::abs(la - z.line[0]) > .3 || std::abs(lo - z.line[1]) > .4) { a += 2000; continue; } int64_t const t = now + int64_t(m_guide->timeAt(a)); if (z.inside(la, lo) && z.charged(minuteOfWeek(t), monthDay(t))) { add(z.name, true); break; } }
  for (auto const& reg : m_all->regions) for (auto const& z : reg->zones) { double deep = 0; for (double x = 0; x < m_guide->metres() && deep < 90; x += 30) { Pt const p = m_guide->pointAt(x); double const off = std::max({double(z.box.x0) - p.x, double(p.x) - z.box.x1, double(z.box.y0) - p.y, double(p.y) - z.box.y1}) * metresPerUnit(p.y); if (off > 60) { x += off * .9 - 30; continue; } if (z.inside(p) && z.holds(minuteOfWeek(now + int64_t(m_guide->timeAt(x))))) deep += 30; } if (deep >= 90) add(z.name, z.kind); }
  std::string o = "["; for (auto const& [n, zone] : v) { if (o.size() > 1) o += ','; o += "{\"name\":"; quote(o, n); o += ",\"zone\":" + std::to_string(zone) + "}"; } return o + "]";
}

Trip::Trip(std::shared_ptr<Atlas const> all_, std::vector<double> const& p, double heading, RouteOptions const& wish, std::shared_ptr<TrafficNow const> traffic, std::vector<double> const& areas, Trip const* before, std::vector<Trip const*> const& unlike) : m_all(std::move(all_)) {
  RouteOptions o = wish; std::vector<Said> log; bool const car = o.mode == Mode::Car; double pace = 0; int soon = 0;
  if (car && before && before->m_guide->mode == o.mode) { std::lock_guard l(before->m_m); log = before->m_nav->log(); pace = before->m_nav->speed(); }
  if (!car) {  // they turn on the spot, but who goes on although told to turn round wants to go on: each time a way ahead may be longer
    traffic = nullptr; if (before && before->m_guide->mode == o.mode) { std::lock_guard l(before->m_m); double const at = before->m_nav->reached(); log = before->m_nav->log(); m_ignored = before->m_round && at < 15 ? before->m_ignored + 1 : at > 200 ? 0 : before->m_ignored; }
    Pt const here = at(p[0], p[1]); int round = 0; for (auto const& x : log) round += x.turn == Turn::UTurn && log.back().time - x.time < 180 && std::hypot(double(x.p.x) - here.x, double(x.p.y) - here.y) * metresPerUnit(here.y) < 200; if (round > 1) m_ignored = std::max(m_ignored, round);  // going to and fro at one place: better another way
    static constexpr uint16_t back[] = {30, 90, 240, 600}; o.back = back[std::min(m_ignored, 3)];
  }
  auto const& roads = m_all->roads; Net& net = *m_all->net; if (roads.empty()) throw Error("no road data"); if (p.size() < 4 || p.size() % 2) throw Error("two places are needed");
  std::vector<Extra> extra(roads.size()); std::map<std::pair<uint32_t, Half>, uint32_t> cost; std::map<std::string, Incident const*> met;
  if (o.mode == Mode::Car) {
    std::vector<Pt> way; for (size_t i = 0; i < p.size(); i += 2) way.push_back(at(p[i], p[i + 1]));
    for (uint32_t l = 0; l < roads.size(); ++l) { std::vector<Half> shut; closedRoads(*roads[l], m_all->regions[l]->zones, way, o.noToll, shut); for (Half h : shut) { cost[{l, h}] = 180000; net.alike(l, h, [&](uint32_t k, Half g) { cost[{k, g}] = 180000; }); } }
  }
  for (Trip const* t : unlike) for (auto const& q : t->m_parts) { uint32_t const c = uint32_t(q.seconds * 40) + 1; cost[{q.layer, q.half}] += c; net.alike(q.layer, q.half, [&](uint32_t k, Half g) { cost[{k, g}] += c; }); }
  for (auto const& [k, c] : cost) extra[k.first].push_back({k.second, c});
  // With traffic: look what lies on the route, make those roads cost more, look again. Ends when nothing new turns up.
  for (int round = 0;; ++round) {
    RouteResult all; std::vector<double> stops; std::vector<uint8_t> quiet; m_up = m_down = 0; double h = heading;
    { std::lock_guard l(net.busy);
      size_t const n = p.size() / 2 - 1; auto place = [&](size_t i) { return at(p[i * 2 + 2], p[i * 2 + 3]); }; auto area = [&](size_t i) { return i + 1 < n && i < areas.size() && areas[i] > 0 ? std::min(areas[i], 50000.) : 0.; };
      auto apart = [](Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); };
      Pt here = at(p[0], p[1]); Going going{}; bool on = false; quiet.assign(n, 0);
      for (size_t i = 0; i < n;) {
        double wide = area(i); quiet[i] = wide > 0; if (wide > 0 && apart(here, place(i)) <= wide) { stops.push_back(all.metres); ++i; continue; }  // already there
        // Through an area towards the place after it. If that is an area too, only the way to the first one counts, and from there it goes on.
        size_t const to = wide > 0 ? i + 1 : i; bool const more = to > i && area(to) > 0; Area const a{place(i), wide}; bool const within = to > i && !more && apart(place(to), a.middle) <= wide; bool const through = to > i && !within;
        auto q = net.route(here, place(to), h, o, extra, through ? &a : nullptr, on ? &going : nullptr); if (q.parts.empty()) throw Error("no route");
        if (car && all.parts.empty()) { uint32_t const l = q.parts[0].layer; size_t const had = q.parts.size(); turnFirst(*roads[l], net.router(l), q, h); q.pass += q.parts.size() - had; }
        double passed = 0; if (through) for (size_t k = 0; k <= q.pass; ++k) { auto const& x = q.parts[k]; passed += roads[x.layer]->length(x.half) * (x.to - x.from) * (k == q.pass ? .5 : 1); }
        if (more) {
          double const share = q.metres > 0 ? passed / q.metres : 0; q.parts.resize(q.pass + 1); auto& x = q.parts.back(); double const mid = (x.from + x.to) / 2; x.to = mid; x.seconds /= 2; going = {x.layer, x.half, mid}; q.seconds = 0; for (auto const& y : q.parts) q.seconds += y.seconds;
          q.metres = passed; q.up *= share; q.down *= share; q.cost = uint32_t(q.cost * share); std::vector<Pt> s; roads[x.layer]->shape(x.half, s); double full = 0, left; for (size_t k = 1; k < s.size(); ++k) full += std::hypot(double(s[k].x) - s[k - 1].x, double(s[k].y) - s[k - 1].y);
          left = full * mid; here = s.back(); for (size_t k = 1; k < s.size(); ++k) { double const d = std::hypot(double(s[k].x) - s[k - 1].x, double(s[k].y) - s[k - 1].y); if (left <= d && d > 0) { here = {int32_t(std::lround(s[k - 1].x + (double(s[k].x) - s[k - 1].x) * left / d)), int32_t(std::lround(s[k - 1].y + (double(s[k].y) - s[k - 1].y) * left / d))}; break; } left -= d; }
        }
        double const before = all.metres; size_t skip = 0;
        if (on && !all.parts.empty() && all.parts.back().half == q.parts[0].half && all.parts.back().layer == q.parts[0].layer) { all.parts.back().to = q.parts[0].to; all.parts.back().seconds += q.parts[0].seconds; skip = 1; }  // the same road goes on
        all.parts.insert(all.parts.end(), q.parts.begin() + long(skip), q.parts.end()); all.seconds += q.seconds; all.metres += q.metres; m_up += q.up; m_down += q.down; all.cost += q.cost;
        if (to > i) stops.push_back(within ? all.metres : before + passed);
        if (!more) { stops.push_back(all.metres); here = place(to); h = -1; if (car) h = roads[q.parts.back().layer]->arriving(q.parts.back().half) * 360. / 256; }
        on = more; i = more ? i + 1 : to + 1;
      } }
    if (!unlike.empty() && stops.size() == 1) { for (Trip const* t : unlike) straighten(all, *t); stops[0] = all.metres; }
    m_guide = std::make_unique<Guide>(roads, all, stops, quiet, o.mode); m_parts = all.parts;
    turnRound(o.mode, heading);
    if (car && pace > 4 && soon < 3) {  // a new route while driving: nobody can follow a turn that comes at once, if there is another way
      auto const& t = m_guide->turns; if (!t.empty() && t[0].turn != Turn::Arrive && t[0].turn != Turn::Merge && t[0].turn != Turn::KeepLeft && t[0].turn != Turn::KeepRight && t[0].at < std::max(20., pace * 3)) {
        double w = 0; for (auto const& q : all.parts) { if (&q != &all.parts[0] && w >= t[0].at - 1) { cost[{q.layer, q.half}] += 4500; break; } w += roads[q.layer]->length(q.half) * (q.to - q.from); }
        ++soon; for (auto& e : extra) e.clear(); for (auto const& [k, c] : cost) extra[k.first].push_back({k.second, c}); m_up = m_down = 0; continue; }
    }
    if (traffic) {
      auto const here = onRoute(*traffic, *m_guide); bool fresh = false;
      for (auto const& x : here) {
        auto const& in = traffic->list[x.incident]; int const lost = lostSeconds(in, x.to - x.from); if (!met.try_emplace(in.id, &in).second || !lost) continue;
        fresh = true; double at = 0; double const len = std::max(x.to - x.from, 1.0);
        for (auto const& q : all.parts) { Roads const& r = *roads[q.layer]; double const m = r.length(q.half) * (q.to - q.from), mid = at + m / 2, a = at; at += m; if (in.lines.empty() ? mid < x.from - 1 || mid > x.to + 1 : std::min(at, x.to) - std::max(a, x.from) < std::min({m * .5, 150.0, (x.to - x.from) * .5})) continue;  // coordinates are exact, and a piece of motorway can be long if (r.attr(q.half).cls == Ferry) continue;
          uint32_t const c = uint32_t(std::min(in.kind == Trouble::Closure ? 1800.0 : lost * m / len, 7200.0) * 100); cost[{q.layer, q.half}] += c; net.alike(q.layer, q.half, [&](uint32_t k, Half g) { cost[{k, g}] += c; }); }
      }
      if (fresh && round < 6) { for (auto& e : extra) e.clear(); for (auto const& [k, c] : cost) extra[k.first].push_back({k.second, c}); continue; }
      for (auto const& [id, in] : met) { m_known.push_back(id); if (std::none_of(here.begin(), here.end(), [&](auto& x) { return traffic->list[x.incident].id == id; }) && lostSeconds(*in, 0)) { m_avoided += m_avoided.empty() ? "" : ","; m_avoided += kTroubleNames[size_t(in->kind)]; } }
    }
    equip(all, o.mode);
    break;
  }
  m_nav = std::make_unique<Navigator>(*m_guide); if (before && before->m_guide->mode == o.mode) m_nav->adopt(std::move(log));
}
// By bicycle and on foot: whoever looks the other way is told to turn round first.
void Trip::turnRound(Mode mode, double heading) {
  if (mode != Mode::Car && heading >= 0) { double br; m_guide->pointAt(std::min(3., m_guide->metres()), &br); m_round = std::abs(std::remainder(br - heading, 360)) > 120; if (m_round) { Maneuver m{Turn::UTurn, 4, 4}; m.angle = 180; auto& t = m_guide->turns; while (t.size() > 1 && t[0].at < 8 && t[0].turn != Turn::Arrive) t.erase(t.begin()); m.name = std::string(m_guide->stretches[0].name); t.insert(t.begin(), m); } }
}
// What else is known about the roads taken.
void Trip::equip(RouteResult const& all, Mode mode) {
  auto const& roads = m_all->roads; Net const& net = *m_all->net;
    std::vector<uint8_t> used(roads.size()); for (auto const& x : all.parts) used[x.layer] = 1;
    for (uint32_t k = 0; k < used.size(); ++k) if (used[k]) { m_used.push_back(m_all->regions[k]); if (mode == Mode::Car) for (auto c : camerasOn(m_all->regions[k]->pack, *m_guide, *roads[k], net.router(k))) { c.index += k * 10000000; m_cams.push_back(c); } }
    if (m_used.size() > 1) {  // near a border both files know a camera
      std::sort(m_cams.begin(), m_cams.end(), [](auto& a, auto& b) { return a.at < b.at; }); m_cams.erase(std::unique(m_cams.begin(), m_cams.end(), [](auto& a, auto& b) { return b.at - a.at < 60; }), m_cams.end());
    }
}
double Trip::shared(Trip const& o) const {
  std::vector<std::pair<uint32_t, Half>> s; for (auto const& q : o.m_parts) { s.push_back({q.layer, q.half}); m_all->net->alike(q.layer, q.half, [&](uint32_t k, Half g) { s.push_back({k, g}); }); } std::sort(s.begin(), s.end());
  double m = 0; for (auto const& q : m_parts) if (std::binary_search(s.begin(), s.end(), std::pair{q.layer, q.half})) m += m_all->roads[q.layer]->length(q.half) * (q.to - q.from); return m;
}
// Little ways round the other route's roads are of no use to anybody: there it follows them again.
void Trip::straighten(RouteResult& r, Trip const& o) const {
  auto len = [&](RoutePart const& q) { return m_all->roads[q.layer]->length(q.half) * (q.to - q.from); };
  std::map<std::pair<uint32_t, Half>, size_t> at; for (size_t i = 0; i < o.m_parts.size(); ++i) at.emplace(std::pair{o.m_parts[i].layer, o.m_parts[i].half}, i);
  std::vector<RoutePart> out; size_t last = SIZE_MAX, from = 0; double const small = std::max(400., r.metres * .1);
  for (auto const& q : r.parts) {
    auto const i = at.find({q.layer, q.half});
    if (i != at.end()) {
      size_t const n = i->second;
      if (last != SIZE_MAX && n > last && out.size() > from) {
        double m = 0, s = 0, mine = 0; for (size_t k = last + 1; k < n; ++k) { m += len(o.m_parts[k]); s += o.m_parts[k].seconds; } for (size_t k = from; k < out.size(); ++k) mine += out[k].seconds;
        if (m < small && s < mine + 20) { out.resize(from); out.insert(out.end(), o.m_parts.begin() + long(last) + 1, o.m_parts.begin() + long(n)); }
      }
      last = n; out.push_back(q); from = out.size();
    } else out.push_back(q);
  }
  r.parts = std::move(out); r.metres = r.seconds = 0; for (auto const& q : r.parts) { r.metres += len(q); r.seconds += q.seconds; }
}
std::vector<std::shared_ptr<Trip>> otherWays(Trip const& best, std::vector<double> const& p, double heading, RouteOptions const& o, std::shared_ptr<TrafficNow const> traffic) {
  std::vector<std::shared_ptr<Trip>> good, seen; std::vector<Trip const*> known{&best}; double const s = best.guide().seconds(), m = best.guide().metres(); if (p.size() != 4 || m < 1000) return good;
  for (int i = 0; i < 4 && good.size() < 2; ++i) {
    std::shared_ptr<Trip> t; try { t = std::make_shared<Trip>(best.atlas(), p, heading, o, traffic, std::vector<double>{}, nullptr, known); } catch (Error const&) { break; }
    seen.push_back(t); known.push_back(t.get()); double const its = t->guide().metres();
    if (t->guide().seconds() > s * 1.35 + 120 || its > m * 1.8) continue;
    bool same = false; auto like = [&](Trip const& x) { return its - t->shared(x) < std::max(500., its * .2); }; same = like(best); for (auto const& x : good) same |= like(*x); if (!same) good.push_back(t);
  }
  std::sort(good.begin(), good.end(), [](auto& a, auto& b) { return a->guide().seconds() < b->guide().seconds(); }); return good;
}
std::string Trip::json() const {
  std::string o = m_guide->json(); o.pop_back(); o += ",\"cams\":["; bool f = true;
  for (auto const& c : m_cams) { if (!f) o += ','; f = false; o += "[" + std::to_string(int(c.at)) + "," + std::to_string(c.limit) + "," + std::to_string(c.index) + "]"; }
  o += "],\"stops\":["; for (size_t i = 0; i < m_guide->stops.size(); ++i) { if (i) o += ','; o += std::to_string(int(m_guide->stops[i])); }
  o += "],\"fees\":" + fees() + ",\"up\":" + std::to_string(int(m_up)) + ",\"down\":" + std::to_string(int(m_down)) + ",\"motorways\":"; std::string all; for (auto const& s : m_guide->stretches) if (s.cls <= MotorwayLink && !s.ref.empty() && (";" + all + ";").find(";" + std::string(s.ref) + ";") == std::string::npos) { if (!all.empty()) all += ';'; all += s.ref; }
  quote(o, all); o += ",\"roads\":["; std::vector<std::pair<double, std::string_view>> by; auto const& s = m_guide->stretches;  // the longest roads, to tell one route from another
  for (size_t i = 0; i < s.size(); ++i) { auto const n = s[i].ref.empty() ? s[i].name : s[i].ref; if (n.empty()) continue; double const m = (i + 1 < s.size() ? s[i + 1].from : m_guide->metres()) - s[i].from; auto k = std::find_if(by.begin(), by.end(), [&](auto& x) { return x.second == n; }); if (k == by.end()) by.push_back({m, n}); else k->first += m; }
  std::sort(by.begin(), by.end(), [](auto& a, auto& b) { return a.first > b.first; }); for (size_t i = 0; i < std::min<size_t>(by.size(), 8); ++i) { if (i) o += ','; o += '['; quote(o, std::string(by[i].second)); o += "," + std::to_string(int(by[i].first)) + "]"; }
  o += "]"; if (m_tour > 0) o += ",\"join\":" + std::to_string(int(m_join)) + ",\"base\":" + std::to_string(int(m_base)) + ",\"tour\":" + std::to_string(int(m_tour));
  return o + "}";
}
std::string Trip::troubles(TrafficNow const& t, double from) const {
  std::string o = "{\"avoided\":"; quote(o, m_avoided); o += ",\"list\":["; bool f = true;
  for (auto const& x : onRoute(t, *m_guide)) {
    if (x.to < from) continue; auto const& i = t.list[x.incident]; auto name = [&](int c) { auto const* q = t.table && c ? t.table->find(c) : nullptr; return q ? t.table->text(q->name) : std::string(); }; auto const* q = t.table && i.to ? t.table->find(i.to) : nullptr; double const lost = i.kind == Trouble::Closure ? 0 : lostSeconds(i, x.to - x.from);
    bool const known = std::find(m_known.begin(), m_known.end(), i.id) != m_known.end();
    if (!f) o += ','; f = false; o += "{\"id\":"; quote(o, i.id); o += ",\"kind\":\""; o += kTroubleNames[size_t(i.kind)]; o += "\",\"from\":" + std::to_string(int(x.from)) + ",\"to\":" + std::to_string(int(x.to)) + ",\"lost\":" + std::to_string(int(lost)) + ",\"stated\":" + (i.delay ? "1" : "0") + ",\"new\":" + (known ? "0" : "1");
    o += ",\"road\":"; quote(o, q ? t.table->text(q->road) : i.road); o += ",\"a\":"; quote(o, name(i.from)); o += ",\"b\":"; quote(o, name(i.to)); o += ",\"de\":"; quote(o, i.de); o += ",\"fr\":"; quote(o, i.fr); o += ",\"it\":"; quote(o, i.it); o += ",\"text\":"; quote(o, i.text); o += '}';
  }
  return o + "]}";
}
std::vector<double> Trip::line() const { auto const& g = *m_guide; std::vector<double> v; v.reserve(g.pts.size() * 3); for (size_t i = 0; i < g.pts.size(); ++i) { double la, lo; unproject(g.pts[i], la, lo); v.insert(v.end(), {la, lo, g.dist[i]}); } return v; }
std::string Trip::update(Fix const& f) { at(f.lat, f.lon); std::lock_guard l(m_m); return Navigator::json(m_nav->update(f)); }
std::string Trip::tick(double t) { std::lock_guard l(m_m); return Navigator::json(m_nav->tick(t)); }

std::string Trip::along(SV classes, double from, size_t limit) const {
  auto const& g = *m_guide; double const mpu = metresPerUnit(g.pts[0].y); int32_t const cell = std::max(1, int32_t(1000 / mpu)); auto key = [&](int32_t x, int32_t y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); };
  std::unordered_map<uint64_t, std::vector<std::pair<Pt, double>>> grid; for (double a = std::max(0.0, from); a < g.metres(); a += 60) { Pt p = g.pointAt(a); grid[key(p.x / cell, p.y / cell)].push_back({p, a}); }
  struct Found { double at, off; Hit h; }; std::vector<Found> v;
  eachClass(classes, [&](SV c) {
    double const reach = c == "rest_area" || c == "services" ? 250 : 700;
    for (auto const& region : m_used) for (auto const& d : region->search.ofClass(c)) {
      double best = 1e9, where = 0; for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) if (auto i = grid.find(key(d.x / cell + dx, d.y / cell + dy)); i != grid.end()) for (auto const& [p, a] : i->second) if (double m = std::hypot(double(p.x) - d.x, double(p.y) - d.y) * mpu; m < best) { best = m; where = a; }
      if (best <= reach && best > 12 && g.stretch(where).cls == Motorway) {  // the other carriageway cannot be reached
        double br; Pt a = g.pointAt(where, &br); double r = br / 57.29578, side = std::cos(r) * (double(d.x) - a.x) + std::sin(r) * (double(d.y) - a.y); if (region->roads.meta.leftHand ? side > 0 : side < 0) continue;
      }
      if (best <= reach && where > from + 150) { Hit h = region->search.hit(d, {d.x, d.y}); if (m_used.size() > 1 && std::any_of(v.begin(), v.end(), [&](Found const& x) { return x.h.p == h.p && x.h.cls == h.cls; })) continue; v.push_back({where, best, std::move(h)}); }
    }
  });
  std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.at < b.at; }); if (v.size() > limit) v.resize(limit);
  std::string o = "["; for (auto const& f : v) { if (o.size() > 1) o += ','; hitJson(o, f.h); o += ",\"at\":" + std::to_string(int(f.at)) + ",\"off\":" + std::to_string(int(f.off)) + "}"; } return o + "]";
}
}  // namespace viaro
