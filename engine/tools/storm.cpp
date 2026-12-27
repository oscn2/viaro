// Drives with real drivers' troubles: wrong turns, red lights, other speeds, drifting GPS, no GPS in tunnels and bad GPS after them.
// viaro_storm REGION.viaro [trips] [seed] [threads] [-v]   Counts what a driver would complain about.
#include "limit.h"
#include "../src/api.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <thread>
using namespace viaro;
namespace {
int g_trace = -1; double g_from = 0;  // VIARO_TRACE=seed,second shows 25 seconds of one drive
struct Sum { int trips = 0, none = 0, falseOff = 0, wrong = 0, noticed = 0, turns = 0, silent = 0, late = 0, back = 0, stuck = 0, reroutes = 0, astray = 0, twice = 0; double hours = 0, km = 0; std::vector<double> delay, metres, error; };
struct Car {  // where the car really is: a chain of roads
  Roads const& r; std::vector<RoutePart> parts; size_t k = 0; double in = 0;  // metres driven in the part
  double length(size_t i) const { return r.length(parts[i].half) * (parts[i].to - parts[i].from); }
  Pt place(double* br) const {
    std::vector<Pt> s; r.shape(parts[k].half, s); double all = 0; for (size_t i = 1; i < s.size(); ++i) all += std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y);
    double const len = std::max(.01, r.length(parts[k].half)); double w = all * std::clamp(parts[k].from + in / len, 0., 1.);
    for (size_t i = 1; i < s.size(); ++i) { double const dx = double(s[i].x) - s[i - 1].x, dy = double(s[i].y) - s[i - 1].y, l = std::hypot(dx, dy); if (l > 0 && (w <= l || i + 1 == s.size())) { double const q = std::min(1., w / l); *br = std::fmod(std::atan2(dx, -dy) * 57.29578 + 360, 360); return {int32_t(s[i - 1].x + dx * q), int32_t(s[i - 1].y + dy * q)}; } w -= l; }
    *br = 0; return s.back();
  }
};
std::vector<std::string> const kT{"47.39,8.05", "46.95,7.44", "46.20,6.14", "47.56,7.59", "47.05,8.31", "46.85,9.53", "46.01,8.96", "46.23,7.36", "47.42,9.37", "47.00,6.93", "46.52,6.63", "46.69,7.87", "47.70,8.63", "47.50,8.72", "47.37,8.54", "47.37,8.53", "46.94,7.45"};
void drive(Region const& reg, Router& q, unsigned seed, Sum& u, bool loud) {
  std::mt19937 g(seed); auto uni = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(g); }; std::normal_distribution<double> n01(0, 1); Roads const& r = reg.roads;
  double la, lo; std::sscanf(kT[g() % kT.size()].c_str(), "%lf,%lf", &la, &lo); la += uni(-.02, .02); lo += uni(-.03, .03); double const lb = la + uni(-.13, .13), ld = lo + uni(-.18, .18); Pt const goal = project(lb, ld);
  auto res = q.route(project(la, lo), goal, -1, {}); if (res.parts.empty() || res.metres < 1500) { ++u.none; return; } ++u.trips;
  auto guide = std::make_unique<Guide>(r, res, std::vector<double>{}); auto nav = std::make_unique<Navigator>(*guide); std::vector<double> said(guide->turns.size(), -1), also = said;
  Car car{r, res.parts}; double const style = uni(.75, 1.1); double t = 0, wait = 0, ex = 0, ey = 0, sinceTunnel = 1e9, v = 0, offAt = -1, offM = 0, onM = 0, newAt = -1, lastRe = -100; bool astray = false, planned = false; int inRow = 0; size_t passed = 0, decided = SIZE_MAX; double fair = 0;
  auto note = [&](char const* what, double x) { if (loud) { double b, a, o; unproject(car.place(&b), a, o); std::printf("%-9s seed %u  %6.0f s  %.5f,%.5f  %.0f\n", what, seed, t, a, o, x); } };
  for (; t < 4 * 3600; ++t) {
    // the car
    RoadAttr const& a = r.attr(car.parts[car.k].half); double want = edgeSpeed(a, int(car.parts[car.k].half & 1), 0) / 3.6 * style; if (wait > 0) { --wait; want = 0; }
    v = want < v ? std::max(want, v - 4) : std::min(want, v + 2.2); double go = v; bool ended = false;
    while (go > 0) {
      double const left = car.length(car.k) - car.in; if (left > go) { car.in += go; if (!astray) onM += go; else offM += go; break; }
      go -= std::max(0., left); if (!astray) onM += left; else offM += left;
      Half const h = car.parts[car.k].half; bool const last = car.k + 1 == car.parts.size();
      if (!astray && last) { ended = true; break; }
      std::vector<Half> can; for (Half x : r.out(r.head(h))) if (x != (h ^ 1) && r.open(x) && q.turnCost(h, x) < Router::kNever) can.push_back(x);
      if (!astray && decided != car.k) { decided = car.k; if (can.size() > 1 && uni(0, 1) < .12) wait = std::floor(uni(3, 40));
        if (can.size() > 1 && t - lastRe > 40 && onM > 200 && uni(0, 1) < .02) {  // wrong turn
          Half to = can[g() % can.size()]; if (to != car.parts[car.k + 1].half && r.length(to) > 60) { astray = planned = true; ++u.wrong; offAt = t; offM = 0; note("wrong", 0); car.parts.resize(car.k + 1); car.parts.push_back({to, 0, 1, 0}); } } }
      else if (astray && last) {  // straight on until there is a new route
        auto angle = [&](Half x) { return std::abs(std::remainder((double(r.leaving(x)) - r.arriving(h)) * 360 / 256, 360)); }; if (can.empty()) can.push_back(h ^ 1);
        car.parts.push_back({*std::min_element(can.begin(), can.end(), [&](Half x, Half y) { return angle(x) < angle(y); }), 0, 1, 0}); }
      ++car.k; car.in = 0;
    }
    if (ended) break;
    // what the phone sees
    double br; Pt p = car.place(&br); bool const tunnel = r.attr(car.parts[car.k].half).flags & Tunnel; sinceTunnel = tunnel ? 0 : sinceTunnel + 1; bool const town = a.speed[0] > 0 && a.speed[0] <= 50;
    double const sig = sinceTunnel < 6 ? 25 : town ? 9 : 4, keep = .93; ex = ex * keep + n01(g) * sig * std::sqrt(1 - keep * keep); ey = ey * keep + n01(g) * sig * std::sqrt(1 - keep * keep);
    State s; bool const seen = !tunnel && uni(0, 1) > .015; double const mpu = metresPerUnit(p.y);
    if (seen) { Fix f{0, 0, std::max(0., v + n01(g) * .4), v > 1 ? std::fmod(br + n01(g) * (v > 5 ? 5 : 15) + 360, 360) : -1, std::max(3., sig * uni(.8, 1.4)), t}; Pt m{int32_t(p.x + ex / mpu), int32_t(p.y + ey / mpu)}; unproject(m, f.lat, f.lon); s = nav->update(f); } else s = nav->tick(t);
    if (g_trace == int(seed) && t >= g_from && t < g_from + 25) { double b, la1, lo1, la2, lo2; unproject(car.place(&b), la1, lo1); unproject(s.p, la2, lo2); std::printf("  %5.0f true %.0f %.5f,%.5f br %.0f v %.1f err %.0f/%.0f %s| at %.0f %.5f,%.5f br %.0f off %d est %d astray %d next %d in %.0f %s\n", t, onM, la1, lo1, b, v, ex, ey, seen ? "" : "blind ", s.at, la2, lo2, s.bearing, s.offRoute, s.estimated, astray, s.next, s.toNext, s.road.name.empty() ? "-" : std::string(s.road.name).c_str()); }
    if (!astray) {
      if (seen && sinceTunnel > 10 && !s.offRoute) { double const e = std::abs(s.at - onM); u.error.push_back(e); if (e > 80) { ++u.astray; note("position", s.at - onM); } }
      for (auto const& y : s.say) if (y.metres == 0) { auto& x = said[size_t(y.turn)]; if (x >= 0) { ++u.twice; note("twice", y.turn); if (loud) std::printf("   before at %.0f, turn at %.0f, now %.0f lane %d\n", x, guide->turns[size_t(y.turn)].at, s.at, s.inLane); } x = t; if (y.then >= 0) also[size_t(y.then)] = t; }
      for (; passed < guide->turns.size() && guide->turns[passed].at < onM - 5; ++passed) { auto const& m = guide->turns[passed]; if (m.turn == Turn::Merge || m.turn == Turn::Arrive || m.at < fair) continue; ++u.turns; if (also[passed] >= 0 && said[passed] < 0) continue; if (said[passed] < 0) { ++u.silent; note("silent", m.at); } else if (t - said[passed] < 2.5 && also[passed] < 0) { ++u.late; note("late", t - said[passed]); } }
    }
    if (s.offRoute) {
      if (!astray) { ++u.falseOff; note("false", s.at - onM); } else if (planned) { planned = false; ++u.noticed; u.delay.push_back(t - offAt); u.metres.push_back(offM); }
      if (t - lastRe >= 5) {  // the app asks for a new route from the measured place
        Fix f; unproject({int32_t(p.x + ex / mpu), int32_t(p.y + ey / mpu)}, f.lat, f.lon); auto again = q.route(project(f.lat, f.lon), goal, v > 2 ? std::fmod(br + 360, 360) : -1, {}); if (!again.parts.empty()) turnFirst(r, q, again, v > 2 ? br : -1); lastRe = t; ++u.reroutes; if (again.parts.empty()) { ++u.stuck; note("noroute", 0); break; }
        // Does it begin on the road and in the direction the car is driving?
        Half const now = car.parts[car.k].half; size_t at = SIZE_MAX; for (size_t i = 0; i < std::min<size_t>(4, again.parts.size()); ++i) if (again.parts[i].half == now) { at = i; break; }
        guide = std::make_unique<Guide>(r, again, std::vector<double>{}); nav = std::make_unique<Navigator>(*guide); said.assign(guide->turns.size(), -1); also = said; passed = 0; decided = SIZE_MAX;
        if (at == SIZE_MAX) { if (++inRow > 8) { ++u.stuck; note("stuck", inRow); break; } bool rev = false; for (size_t i = 0; i < std::min<size_t>(2, again.parts.size()); ++i) rev |= again.parts[i].half == (now ^ 1); if (rev && v > 3) { ++u.back; note("back", 0); } if (!astray) { astray = true; planned = false; car.parts.resize(car.k + 1); } }
        else { double const len = r.length(now), here = car.parts[car.k].from * len + car.in; double before = 0; for (size_t i = 0; i < at; ++i) before += r.length(again.parts[i].half) * (again.parts[i].to - again.parts[i].from);
          double const start = again.parts[at].from * len; inRow = 0; car.parts = again.parts; car.k = at; car.in = std::max(0., here - start); onM = before + car.in; fair = onM + v * 6 + 20; astray = false; newAt = t; }
      }
    } else if (astray && !planned && t - lastRe > 90) { ++u.stuck; note("unaware", t - lastRe); break; }
    else if (astray && planned && t - offAt > 120) { ++u.stuck; note("unnoticed", t - offAt); break; }
    u.km += v / 1000;
  }
  (void)newAt; u.hours += t / 3600;
}
double part(std::vector<double> v, double q) { if (v.empty()) return 0; size_t i = std::min(v.size() - 1, size_t(double(v.size()) * q)); std::nth_element(v.begin(), v.begin() + long(i), v.end()); return v[i]; }
}  // namespace
int main(int c, char** v) try {
  memoryLimit(); if (c < 2) return 1; if (char const* e = std::getenv("VIARO_TRACE")) std::sscanf(e, "%d,%lf", &g_trace, &g_from); bool const loud = !std::strcmp(v[c - 1], "-v"); int const n = c > 2 ? std::atoi(v[2]) : 200; unsigned const seed = c > 3 ? unsigned(std::atoi(v[3])) : 1; int const w = c > 4 ? std::max(1, std::atoi(v[4])) : 6;
  Region reg(v[1]); std::vector<Sum> all(static_cast<size_t>(w)); std::atomic<int> next{0}; std::vector<std::thread> t;
  for (int i = 0; i < w; ++i) t.emplace_back([&, i] { Router q(reg.roads); q.overlay = &reg.overlay; for (int k; (k = next++) < n;) drive(reg, q, seed * 100000 + unsigned(k), all[size_t(i)], loud); });
  for (auto& x : t) x.join();
  Sum s; for (auto& x : all) { s.trips += x.trips; s.none += x.none; s.falseOff += x.falseOff; s.wrong += x.wrong; s.noticed += x.noticed; s.turns += x.turns; s.silent += x.silent; s.late += x.late; s.back += x.back; s.stuck += x.stuck; s.reroutes += x.reroutes; s.astray += x.astray; s.twice += x.twice; s.hours += x.hours; s.km += x.km; for (auto [a, b] : {std::pair{&s.delay, &x.delay}, std::pair{&s.metres, &x.metres}, std::pair{&s.error, &x.error}}) a->insert(a->end(), b->begin(), b->end()); }
  std::printf("%d drives, %.0f km, %.1f h (%d places without a route)\n", s.trips, s.km, s.hours, s.none);
  std::printf("wrong turns %d, noticed %d: after %.0f s / %.0f m (median), %.0f s / %.0f m (1 in 10 slower)\n", s.wrong, s.noticed, part(s.delay, .5), part(s.metres, .5), part(s.delay, .9), part(s.metres, .9));
  std::printf("off route by mistake %d (%.2f per 100 km)\nnew routes %d, starting backwards %d, gave up %d\n", s.falseOff, s.falseOff / std::max(1., s.km) * 100, s.reroutes, s.back, s.stuck);
  std::printf("turns %d, never announced at the turn %d, less than 2.5 s before %d, announced twice %d\nposition error %.0f m (median), %.0f m (1 in 100), seconds more than 80 m off %d\n", s.turns, s.silent, s.late, s.twice, part(s.error, .5), part(s.error, .99), s.astray); return 0;
} catch (std::exception const& e) { std::fprintf(stderr, "error: %s\n", e.what()); return 1; }
