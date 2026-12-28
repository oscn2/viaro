#include "api.h"
#include "geom.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
namespace viaro {
using SV = std::string_view;
namespace {
void quote(std::string& o, SV s) { o += '"'; for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (uint8_t(c) < 0x20) o += c == 0x1f ? "\\u001f" : " "; else o += c; } o += '"'; }
void hitJson(std::string& o, Hit const& h) {
  double la, lo; unproject(h.p, la, lo); char b[160]; o += "{\"name\":"; quote(o, h.name); o += ",\"nr\":"; quote(o, h.number); o += ",\"city\":"; quote(o, h.city); o += ",\"cls\":"; quote(o, h.cls); o += ",\"extra\":"; quote(o, h.extra);
  std::snprintf(b, sizeof b, ",\"lat\":%.6f,\"lon\":%.6f,\"m\":%.0f,\"score\":%.3f", la, lo, h.metres, h.score); o += b;
}
std::string hitsJson(std::vector<Hit> const& v) { std::string o = "["; for (auto const& h : v) { if (o.size() > 1) o += ','; hitJson(o, h); o += '}'; } return o + "]"; }
template <class F> void eachClass(SV s, F&& f) { while (!s.empty()) { size_t e = std::min(s.find(','), s.size()); f(s.substr(0, e)); s.remove_prefix(std::min(s.size(), e + 1)); } }
bool sane(double la, double lo) { return std::isfinite(la) && std::isfinite(lo) && std::abs(la) <= 85 && std::abs(lo) <= 180; }
Pt at(double la, double lo) { if (!sane(la, lo)) throw Error("position out of range"); return project(la, lo); }
}  // namespace

std::string Region::find(SV q, double la, double lo, size_t n) const { return hitsJson(search.find(q, at(la, lo), n)); }
std::string Region::nearest(SV c, double la, double lo, size_t n) const {
  std::vector<Hit> v; Pt p = at(la, lo); eachClass(c, [&](SV k) { auto h = search.nearest(k, p, n); std::move(h.begin(), h.end(), std::back_inserter(v)); });
  std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.metres < b.metres; }); if (v.size() > n) v.resize(n); return hitsJson(v);
}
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

Trip::Trip(std::shared_ptr<Atlas const> all_, std::vector<double> const& p, double heading, RouteOptions const& o, std::shared_ptr<TrafficNow const> traffic) : m_all(std::move(all_)) {
  if (o.mode != Mode::Car) { heading = -1; traffic = nullptr; }  // they turn on the spot
  auto const& roads = m_all->roads; Net& net = *m_all->net; if (roads.empty()) throw Error("no road data"); if (p.size() < 4 || p.size() % 2) throw Error("two places are needed");
  std::vector<Extra> extra(roads.size()); std::map<std::pair<uint32_t, Half>, uint32_t> cost; std::map<std::string, Incident const*> met;
  // With traffic: look what lies on the route, make those roads cost more, look again. Ends when nothing new turns up.
  for (int round = 0;; ++round) {
    RouteResult all; std::vector<double> stops; m_up = m_down = 0; double h = heading;
    { std::lock_guard l(net.busy);
      for (size_t i = 0; i + 3 < p.size(); i += 2) {
        auto q = net.route(at(p[i], p[i + 1]), at(p[i + 2], p[i + 3]), h, o, extra); if (q.parts.empty()) throw Error("no route");
        if (!i) { uint32_t const l = q.parts[0].layer; turnFirst(*roads[l], net.router(l), q, h); }
        for (auto const& x : q.parts) all.parts.push_back(x); all.seconds += q.seconds; all.metres += q.metres; m_up += q.up; m_down += q.down; all.cost += q.cost; stops.push_back(all.metres);
        if (o.mode == Mode::Car) h = roads[q.parts.back().layer]->arriving(q.parts.back().half) * 360. / 256;
      } }
    m_guide = std::make_unique<Guide>(roads, all, stops); m_guide->mode = o.mode;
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
    std::vector<uint8_t> used(roads.size()); for (auto const& x : all.parts) used[x.layer] = 1;
    for (uint32_t k = 0; k < used.size(); ++k) if (used[k]) { m_used.push_back(m_all->regions[k]); if (o.mode == Mode::Car) for (auto c : camerasOn(m_all->regions[k]->pack, *m_guide, *roads[k], net.router(k))) { c.index += k * 10000000; m_cams.push_back(c); } }
    if (m_used.size() > 1) {  // near a border both files know a camera
      std::sort(m_cams.begin(), m_cams.end(), [](auto& a, auto& b) { return a.at < b.at; }); m_cams.erase(std::unique(m_cams.begin(), m_cams.end(), [](auto& a, auto& b) { return b.at - a.at < 60; }), m_cams.end());
    }
    break;
  }
  m_nav = std::make_unique<Navigator>(*m_guide);
}
std::string Trip::json() const {
  std::string o = m_guide->json(); o.pop_back(); o += ",\"cams\":["; bool f = true;
  for (auto const& c : m_cams) { if (!f) o += ','; f = false; o += "[" + std::to_string(int(c.at)) + "," + std::to_string(c.limit) + "," + std::to_string(c.index) + "]"; }
  o += "],\"up\":" + std::to_string(int(m_up)) + ",\"down\":" + std::to_string(int(m_down)) + ",\"motorways\":"; std::string all; for (auto const& s : m_guide->stretches) if (s.cls <= MotorwayLink && !s.ref.empty() && (";" + all + ";").find(";" + std::string(s.ref) + ";") == std::string::npos) { if (!all.empty()) all += ';'; all += s.ref; }
  quote(o, all); return o + "}";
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
