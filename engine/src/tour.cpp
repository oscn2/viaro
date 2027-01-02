// Following a given line, like a GPX file, and making up round trips.
#include "api.h"
#include "geom.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
namespace viaro {
namespace {
double apart(Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); }
double toLine(Pt p, std::vector<Pt> const& l) {  // metres
  double best = l.empty() ? 1e18 : std::hypot(double(p.x) - l[0].x, double(p.y) - l[0].y);
  for (size_t i = 1; i < l.size(); ++i) { double const ax = l[i - 1].x, ay = l[i - 1].y, dx = l[i].x - ax, dy = l[i].y - ay, n = dx * dx + dy * dy, t = n > 0 ? std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / n, 0., 1.) : 0; best = std::min(best, std::hypot(p.x - ax - t * dx, p.y - ay - t * dy)); }
  return best * metresPerUnit(p.y);
}
double bearing(Pt a, Pt b) { return std::atan2(double(b.x) - a.x, double(a.y) - b.y) * 57.29578; }
// The place at this share of a road.
Pt on(Roads const& r, Half h, double share, double* way = nullptr) {
  std::vector<Pt> s; r.shape(h, s); double full = 0; for (size_t k = 1; k < s.size(); ++k) full += std::hypot(double(s[k].x) - s[k - 1].x, double(s[k].y) - s[k - 1].y);
  double left = full * std::clamp(share, 0., 1.); if (way) *way = s.size() > 1 ? bearing(s[s.size() - 2], s.back()) : 0;
  for (size_t k = 1; k < s.size(); ++k) { double const dx = double(s[k].x) - s[k - 1].x, dy = double(s[k].y) - s[k - 1].y, d = std::hypot(dx, dy); if (left <= d && d > 0) { if (way) *way = bearing(s[k - 1], s[k]); return {int32_t(std::lround(s[k - 1].x + dx * left / d)), int32_t(std::lround(s[k - 1].y + dy * left / d))}; } left -= d; }
  return s.back();
}
double len(Atlas const& a, RoutePart const& q) { return a.roads[q.layer]->length(q.half) * (q.to - q.from); }
// Adds one leg; where it goes on along the same road, both pieces become one.
void join(std::vector<RoutePart>& all, std::vector<RoutePart> const& q) {
  size_t skip = 0; if (!all.empty() && !q.empty() && all.back().half == q[0].half && all.back().layer == q[0].layer && std::abs(all.back().to - q[0].from) < .02) { all.back().to = q[0].to; all.back().seconds += q[0].seconds; skip = 1; }
  all.insert(all.end(), q.begin() + long(skip), q.end());
}
}  // namespace

Tour::Tour(std::shared_ptr<Atlas const> a, std::vector<double> const& p, RouteOptions const& o) : atlas(std::move(a)), options(o) {
  if (atlas->roads.empty()) throw Error("no road data");
  std::vector<Pt> raw; for (size_t i = 0; i + 1 < p.size(); i += 2) if (std::isfinite(p[i]) && std::isfinite(p[i + 1]) && std::abs(p[i]) <= 85 && std::abs(p[i + 1]) <= 180) { Pt const q = project(p[i], p[i + 1]); if (raw.empty() || apart(raw.back(), q) > 1) raw.push_back(q); }
  double all = 0; for (size_t i = 1; i < raw.size(); ++i) all += apart(raw[i - 1], raw[i]); if (raw.size() < 2 || all < 50) throw Error("the line is too short"); if (all > 2e6) throw Error("the line is too long");
  // Only a few places far from each other, as some planners write them: the usual way from one to the next.
  if (all / double(raw.size() - 1) > 300 && raw.size() <= 300) { std::vector<double> v; for (Pt q : raw) { double la, lo; unproject(q, la, lo); v.push_back(la); v.push_back(lo); } *this = Tour(Trip(atlas, v, -1, o)); options = o; return; }
  // A point every 15 m, so that everything below can count in points.
  double const step = std::max(15., all / 30000); pts.push_back(raw[0]); dist.push_back(0);
  for (size_t i = 1; i < raw.size(); ++i) { double const d = apart(raw[i - 1], raw[i]); int const n = std::max(1, int(std::ceil(d / step))); for (int k = 1; k <= n; ++k) { pts.push_back({int32_t(raw[i - 1].x + (double(raw[i].x) - raw[i - 1].x) * k / n), int32_t(raw[i - 1].y + (double(raw[i].y) - raw[i - 1].y) * k / n)}); dist.push_back(dist.back() + d / n); } }
  match();
}
// The usual best way between two places of the line is mostly the line itself. Where it is not, a place in between is added, until it fits.
void Tour::match() {
  Net& net = *atlas->net; std::lock_guard busy(net.busy); double const tolerance = 28; size_t const last = pts.size() - 1;
  auto index = [&](double m) { return size_t(std::lower_bound(dist.begin(), dist.end(), m) - dist.begin()); };
  auto way = [&](size_t i, double reach) { size_t const a = index(std::max(0., dist[i] - reach)), b = std::min(last, index(dist[i] + reach)); return bearing(pts[a], pts[b]); };
  auto turnsBack = [&](size_t i) { size_t const a = index(std::max(0., dist[i] - 40)), b = std::min(last, index(dist[i] + 40)); return a < i && i < b && std::abs(std::remainder(bearing(pts[a], pts[i]) - bearing(pts[i], pts[b]), 360)) > 130; };
  // Near the point `i` a place that lies clearly on one road, going the same way.
  auto choose = [&](size_t i, size_t low, size_t high, Pt& at) {
    double best = 1e18; size_t which = i; at = pts[i]; size_t const a = std::max(low, index(dist[i] - 60)), b = std::min(high, index(dist[i] + 60));
    for (size_t k = a; k <= b; ++k) { double const w = way(k, 20), far = std::abs(dist[k] - dist[i]) * .1;
      for (uint32_t l = 0; l < atlas->roads.size(); ++l) for (auto const& s : net.router(l).snap(pts[k], 30, 3)) { Roads const& r = *atlas->roads[l]; double dir, side = std::min(s.along, 1 - s.along) * r.length(s.edge * 2); on(r, s.edge * 2, s.along, &dir);
        double off = std::abs(std::remainder(dir - w, 360)); off = std::min(off, 180 - off); double const score = s.metres + off * .4 + (side < 12 ? 12 - side : 0) + far; if (score < best) { best = score; which = k; at = s.p; } } }
    return best < 1e17 ? which : SIZE_MAX; };
  std::vector<std::pair<size_t, Pt>> todo{{last, pts[last]}};  // from the end to the beginning
  for (double m = dist[last] - 2000; m > 1000; m -= 2000) { Pt q; if (size_t const i = choose(index(m), 1, last - 1, q); i != SIZE_MAX && i < todo.back().first) todo.push_back({i, q}); }
  size_t from = 0, low = 0; Pt here = pts[0]; bool going = false; Going go{}; size_t work = 0;
  while (!todo.empty()) {
    auto const [j, to] = todo.back(); if (j <= from) { todo.pop_back(); continue; }
    double const want = dist[j] - dist[from]; bool const back = turnsBack(from); if (++work > 20000) throw Error("no route");
    size_t worst = (from + j) / 2;
    // How far the line is from a way at most; a way that is much longer does not fit either.
    auto fit = [&](RouteResult const& q, size_t& far) { far = (from + j) / 2; if (q.parts.empty()) return 1e9; std::vector<Pt> s{here}; for (auto const& x : q.parts) atlas->roads[x.layer]->shape(x.half, s); s.push_back(to);
      double off = 0; for (size_t n = from; n <= j; ++n) if (double const d = toLine(pts[n], s); d > off) { off = d; far = n; } if (off <= tolerance && q.metres > want * 1.25 + 60) { off = tolerance + 1; far = (from + j) / 2; } return off; };
    auto free = [&] { auto q = net.route(here, to, -1, options); if (going && !q.parts.empty() && (q.parts[0].layer != go.layer || q.parts[0].half >> 1 != go.half >> 1)) q.parts.clear(); return q; };  // turning round must happen on the road one is on
    RouteResult q; if (going && !back) q = net.route(here, to, -1, options, {}, nullptr, &go); else q = free(); if (going && back && q.parts.empty()) q = net.route(here, to, -1, options, {}, nullptr, &go);
    if (q.parts.empty() && going) q = net.route(here, to, -1, options);  // stuck by the rules of the map: on from the same place
    double off = fit(q, worst); if (off > tolerance && going && !back && options.mode != Mode::Car) { size_t w2; auto q2 = free(); if (double const o2 = fit(q2, w2); o2 <= tolerance || o2 < off * .7) { q = std::move(q2); off = o2; worst = w2; } }
    size_t const base = std::max(from, low);
    if (off > tolerance && j > base + 3) {  // add a place: where the line is furthest away, or half way
      size_t k = worst > base + 1 && worst + 1 < j ? worst : (base + j) / 2; Pt at; size_t c = choose(k, base + 1, j - 1, at);
      for (size_t n = 8; c == SIZE_MAX && (k > base + n || k + n < j); n += 8) { if (k > base + n) c = choose(k - n, base + 1, j - 1, at); if (c == SIZE_MAX && k + n < j) c = choose(k + n, base + 1, j - 1, at); }  // on a ferry, or where the map has nothing
      if (c != SIZE_MAX) { todo.push_back({c, at}); continue; } }
    todo.pop_back();
    if (off > tolerance && (q.parts.empty() || q.metres > want * 2.5 + 150) && !todo.empty()) { low = j; continue; }  // the map has no way here: on to the next place
    if (q.parts.empty()) break;
    if (off > tolerance) missing += want; 
    // The place was a little off the way: in and out again is left out.
    auto const end = q.parts.back(); if (!back) for (double cut = 0; !parts.empty() && !q.parts.empty() && parts.back().layer == q.parts[0].layer && parts.back().half == (q.parts[0].half ^ 1) && std::abs(parts.back().to + q.parts[0].from - 1) < .02;) {
      auto& a = parts.back(); auto const& b = q.parts[0]; cut += std::min(len(*atlas, a), len(*atlas, b)); if (cut > 150 || (q.parts.size() == 1 && 1 - b.to > a.from)) break;
      if (1 - b.to > a.from + 1e-6) { double const to2 = 1 - b.to; a.seconds *= (to2 - a.from) / std::max(1e-9, a.to - a.from); a.to = to2; q.parts.erase(q.parts.begin()); break; }
      if (parts.size() == 1) break; parts.pop_back(); at.pop_back(); q.parts.erase(q.parts.begin()); }
    if (q.parts.empty()) { from = low = j; here = to; going = !parts.empty(); if (going) go = {parts.back().layer, parts.back().half, parts.back().to}; continue; }
    q.metres = 0; for (auto const& x : q.parts) q.metres += len(*atlas, x);
    double const full = std::max(q.metres, 1.); double m = 0; size_t const had = parts.size(); join(parts, q.parts);
    size_t const merged = q.parts.size() - (parts.size() - had); for (size_t k = 0; k < q.parts.size(); ++k) { if (k >= merged) at.push_back(dist[from] + want * m / full); m += len(*atlas, q.parts[k]); }
    from = low = j; here = to; going = true; go = {end.layer, end.half, end.to};
  }
  if (parts.empty()) throw Error("no route"); if (from < last) missing += dist[last] - dist[from];
}
Tour::Tour(Trip const& t) : atlas(t.atlas()), parts(t.parts()) {
  options.mode = t.guide().mode; auto const& g = t.guide(); pts = g.pts; dist = g.dist; double m = 0; for (auto const& q : parts) { at.push_back(m); m += len(*atlas, q); }
}
size_t Tour::find(Pt p, double done) const {
  auto best = [&](double to) { double d = 1e18; for (size_t i = 0; i < pts.size() && dist[i] <= to; ++i) if (dist[i] >= done) d = std::min(d, apart(pts[i], p)); return d; };
  double to = done + 3000, d = best(to); if (d > 1500 || done <= 0) { to = 1e18; d = best(to); }  // a tour comes past the same place again: not its end, but what comes next
  size_t i = 0; while (i < pts.size() && !(dist[i] >= done && apart(pts[i], p) <= d + 50)) ++i; if (i == pts.size()) return parts.size();
  if (done <= 0 && d > 300) return 0;  // not there yet: to its beginning
  while (i + 1 < pts.size() && apart(pts[i + 1], p) < apart(pts[i], p)) ++i;
  double const want = dist[i] + (done > 0 && d > 30 ? std::min(d, 300.) : 0); return size_t(std::lower_bound(at.begin(), at.end(), want) - at.begin());  // who has left it comes back a little further on
}

Trip::Trip(Tour const& tour, std::vector<double> const& p, double heading, double done, Trip const* before) : m_all(tour.atlas) {
  RouteOptions const& o = tour.options; Net& net = *m_all->net; std::vector<Said> log; if (before && before->m_guide->mode == o.mode) { std::lock_guard l(before->m_m); log = before->m_nav->log(); }
  if (p.size() < 2 || p.size() % 2) throw Error("a place is needed"); auto place = [&](size_t i) { if (std::abs(p[i]) > 85 || std::abs(p[i + 1]) > 180 || !std::isfinite(p[i] + p[i + 1])) throw Error("position out of range"); return project(p[i], p[i + 1]); };
  RouteResult all; std::vector<double> stops; Pt here = place(0); double h = heading;
  { std::lock_guard l(net.busy);
    auto leg = [&](Pt to, bool needed) { auto q = net.route(here, to, h, o); if (q.parts.empty()) { if (needed) throw Error("no route"); return; } if (o.mode == Mode::Car && all.parts.empty()) turnFirst(*m_all->roads[q.parts[0].layer], net.router(q.parts[0].layer), q, h); join(all.parts, q.parts); here = to; h = -1; };
    auto sum = [&] { double m = 0; for (auto const& q : all.parts) m += len(*m_all, q); return m; };
    for (size_t i = 2; i < p.size(); i += 2) { leg(place(i), true); stops.push_back(sum()); }
    size_t const k = tour.find(here, done);
    if (k >= tour.parts.size()) { leg(tour.pts.back(), true); m_join = sum(); m_base = tour.dist.back(); }
    else { auto const& q = tour.parts[k]; Pt const start = on(*m_all->roads[q.layer], q.half, q.from); if (apart(here, start) > 25 || !stops.empty()) leg(start, k > 0 || all.parts.empty()); m_join = sum(); m_base = tour.at[k]; join(all.parts, {tour.parts.begin() + long(k), tour.parts.end()}); }
    all.metres = sum(); stops.push_back(all.metres);
  }
  m_tour = tour.dist.back(); m_up = m_down = 0;
  for (auto const& q : all.parts) { all.seconds += q.seconds; if (o.mode == Mode::Car) continue; Roads const& r = *m_all->roads[q.layer]; auto const& a = r.attr(q.half); if (a.cls == Ferry || a.cls == CarTrain || a.flags & Tunnel) continue; double const c = net.router(q.layer).climb(q.half) * (q.to - q.from); (c > 0 ? m_up : m_down) += std::abs(c); }
  m_guide = std::make_unique<Guide>(m_all->roads, all, stops, std::vector<uint8_t>(stops.size(), 0), o.mode); m_parts = all.parts; turnRound(o.mode, heading); equip(all, o.mode);
  m_nav = std::make_unique<Navigator>(*m_guide); if (!log.empty()) m_nav->adopt(std::move(log));
}

// Round trips of about this length: over the corners of a square, each leg off the roads of the ones before, in several directions.
std::vector<std::shared_ptr<Trip>> roundTrips(std::shared_ptr<Atlas const> atlas, double la, double lo, double metres, RouteOptions const& o, bool flat, uint32_t seed) {
  if (atlas->roads.empty()) throw Error("no road data"); if (std::abs(la) > 80 || std::abs(lo) > 180 || !std::isfinite(la + lo)) throw Error("position out of range"); metres = std::clamp(metres, 1000., 300000.);
  Net& net = *atlas->net; Pt const start = project(la, lo); double const mpu = metresPerUnit(start.y); std::mt19937 rnd(seed); double const turn = rnd() % 360;
  struct Found { std::shared_ptr<Trip> trip; double score; }; std::vector<Found> found;
  for (int dir = 0; dir < 7; ++dir) {
    double const way = (turn + dir * 360. / 7) / 57.29578; bool const right = (rnd() & 1) != 0; double side = metres / 4 / 1.35; std::vector<RoutePart> best; double miss = 1e18, twice = 0;
    for (int round = 0; round < 3; ++round) {
      std::lock_guard l(net.busy); std::vector<RoutePart> all; std::vector<Extra> extra(atlas->roads.size()); std::map<std::pair<uint32_t, Half>, uint32_t> cost; Pt here = start; bool good = true;
      static constexpr double corner[3][2] = {{1, -.785398}, {1.41421, 0}, {1, .785398}};
      for (int i = 0; i < 4 && good; ++i) {
        Pt to = start; if (i < 3) { auto const& c = corner[right ? 2 - i : i]; double const a = way + c[1], r = side * c[0] / mpu; to = {int32_t(start.x + std::sin(a) * r), int32_t(start.y - std::cos(a) * r)}; Snap s{0, 0, to, 1e18}; for (uint32_t k = 0; k < atlas->roads.size(); ++k) for (auto const& x : net.router(k).snap(to, std::min(side * .5, 4000.), 1)) if (x.metres < s.metres) s = x; if (s.metres > 1e17) { good = false; break; } to = s.p; }
        for (auto& e : extra) e.clear(); for (auto const& [k, c] : cost) extra[k.first].push_back({k.second, c});
        auto q = net.route(here, to, -1, o, extra); if (q.parts.empty()) { good = false; break; }
        for (auto const& x : q.parts) for (Half h : {x.half, x.half ^ 1}) { uint32_t const c = uint32_t(x.seconds * 200) + 100; cost[{x.layer, h}] += c; net.alike(x.layer, h, [&](uint32_t k, Half g) { cost[{k, g}] += c; }); }
        for (auto const& x : q.parts) {  // into a dead end and out again to a corner that nobody wants to see: left out
          if (!all.empty() && all.back().layer == x.layer && all.back().half == x.half && std::abs(all.back().to - x.from) < .02) { all.back().to = x.to; all.back().seconds += x.seconds; }
          else if (i && !all.empty() && all.back().layer == x.layer && all.back().half == (x.half ^ 1)) { if (all.back().from > .001 || x.to < .999) { double const back = 1 - x.to; if (back > all.back().from + .001) { all.back().seconds *= (back - all.back().from) / std::max(1e-9, all.back().to - all.back().from); all.back().to = back; continue; } } all.pop_back(); }
          else all.push_back(x); }
        here = to; }
      if (!good || all.size() < 3) { side *= .7; continue; }
      if (o.mode == Mode::Car) for (size_t k = 1; k < all.size(); ++k) if (all[k].layer == all[k - 1].layer && net.router(all[k].layer).turnCost(all[k - 1].half, all[k].half) >= Router::kNever) good = false;
      for (size_t k = 1; k < all.size(); ++k) if (all[k].layer == all[k - 1].layer && atlas->roads[all[k].layer]->tail(all[k].half) != atlas->roads[all[k - 1].layer]->head(all[k - 1].half)) good = false;
      double m = 0, again = 0; std::set<std::pair<uint32_t, uint32_t>> seen; for (auto const& x : all) { double const d = len(*atlas, x); m += d; if (!seen.insert({x.layer, x.half >> 1}).second) again += d; }
      if (good && std::abs(m - metres) < miss) { miss = std::abs(m - metres); best = all; twice = again / m; } if (miss < metres * .08 || m < 1) break; side *= std::clamp(metres / m, .5, 1.8);
    }
    if (best.empty() || miss > metres * .35) continue;
    RouteResult r; r.parts = best; std::shared_ptr<Trip> t; try { t = std::make_shared<Trip>(Tour(atlas, r.parts, o), std::vector<double>{la, lo}, -1., 0., nullptr); } catch (Error const&) { continue; }
    found.push_back({t, miss / metres + twice * 2 + (flat ? t->up() / metres * 25 : 0)});
  }
  std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.score < b.score; }); std::vector<std::shared_ptr<Trip>> out;
  for (auto const& f : found) { if (out.size() == 3) break; if (std::none_of(out.begin(), out.end(), [&](auto& x) { return f.trip->shared(*x) > f.trip->guide().metres() * .6; })) out.push_back(f.trip); }
  return out;
}
Tour::Tour(std::shared_ptr<Atlas const> a, std::vector<RoutePart> p, RouteOptions const& o) : atlas(std::move(a)), options(o), parts(std::move(p)) {
  double m = 0; for (auto const& q : parts) { at.push_back(m); Roads const& r = *atlas->roads[q.layer]; double const d = len(*atlas, q); int const n = std::max(1, int(d / 15)); if (pts.empty()) { pts.push_back(on(r, q.half, q.from)); dist.push_back(0); } for (int k = 1; k <= n; ++k) { pts.push_back(on(r, q.half, q.from + (q.to - q.from) * k / n)); dist.push_back(m + d * k / n); } m += d; }
  if (pts.size() < 2) throw Error("no route");
}
}  // namespace viaro
