// Riders who never see the map: they do only what is said, and otherwise go straight on. Shows whether spoken guidance alone is enough.
#pragma once
#include "../src/api.h"
#include "../src/geom.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
namespace viaro::ear {
struct Tally { int rides = 0, clean = 0, lost = 0, said = 0, again = 0, arrived = 0; double planned = 0, ridden = 0; int wrong = 0, solved = 0, flips = 0, words = 0; double wait = 0, extra = 0, least = 0; std::vector<double> lots, waits; };  // wrong: turned the wrong way on purpose; solved: back on the way; wait: seconds until the first word; extra: metres ridden for nothing; least: what would have been enough
inline double field(std::string const& j, char const* k) { size_t const i = j.find(std::string("\"") + k + "\":"); return i == std::string::npos ? 0. : std::atof(j.c_str() + i + std::strlen(k) + 3); }
inline double want(Turn t) {
  switch (t) { case Turn::SlightLeft: return -42; case Turn::KeepLeft: return -25; case Turn::Left: return -88; case Turn::SharpLeft: return -140; case Turn::SlightRight: return 42; case Turn::KeepRight: return 25; case Turn::Right: return 88; case Turn::SharpRight: return 140; default: return 0; }
}
inline int angle(Roads const& r, Half a, Half b) { return seenAngle(r, a, b); }
// How inviting a way is for someone who just goes on: 1e9 when nobody would.
inline double drawn(Roads const& r, Half in, Half o, Mode m) {
  if (o == (in ^ 1)) return 1e9; auto const& a = r.attr(o); if (a.cls == Ferry || a.cls == CarTrain) return 1e9; double k = std::abs(angle(r, in, o));
  if (m == Mode::Car) { if (!usable(a, int(o & 1), m) || a.cls > Service) return 1e9; if (a.cls == Service) k += 30; if (a.flags & Restricted) k += 45; return k; }
  if (m == Mode::Bike) { if (a.flags & Steps) return 1e9; if (!(a.flags & (o & 1 ? BikeBackward : BikeForward))) return 1e9; if (a.cls == PathWay && a.flags & Push) k += 45; } else if (!(a.flags & Foot)) return 1e9;
  if (a.cls == PathWay && r.attr(in).cls != PathWay) k += 15;
  if (a.flags & Urban) k += 25; if (a.cls == Service || a.cls == Track) k += 8; return k;
}
// the kind of way as the words name it
inline int shown0(RoadAttr const& a, Mode m) { if (a.flags & Steps) return 7; if (a.cls <= TertiaryLink) return 0; if (a.cls == Track) return 3; if (a.cls == PathWay) return a.flags & Push || (m == Mode::Foot && !(a.flags & (BikeForward | BikeBackward))) ? 6 : a.flags & Cycleway ? 4 : 5; return 1; }
inline void ride(std::shared_ptr<Atlas const> const& all, std::vector<double> const& p, RouteOptions const& o, unsigned seed, Tally& sum, bool tell) {
  Roads const& r = *all->roads[0]; std::mt19937 rng(seed); std::normal_distribution<double> err(0, 1);
  std::unique_ptr<Trip> trip; try { trip = std::make_unique<Trip>(all, p, -1, o); } catch (Error const&) { return; }
  Router q(r); Half h = 0; double at = 0; std::vector<Pt> l;
  auto place = [&](Guide const& g, double from) {  // onto the road of the route there, in its direction
    Pt const s = g.pointAt(from), ahead = g.pointAt(std::min(from + 15, g.metres())); double best = 1e18, stride = std::min(15., g.metres() - from);
    for (auto const& x : q.snap(s, 15, 12)) for (uint32_t d = 0; d < 2; ++d) {
      l.clear(); r.shape(x.edge * 2 + d, l); double const len = r.length(x.edge * 2), a = (d ? 1 - x.along : x.along) * len; double full = 0; for (size_t i = 1; i < l.size(); ++i) full += std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y);
      double w = std::min(1., (a + stride) / std::max(len, 1.)) * full; Pt e = l.back(); for (size_t i = 1; i < l.size(); ++i) { double const m = std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y); if (w <= m && m > 0) { e = {int32_t(l[i - 1].x + (l[i].x - l[i - 1].x) * w / m), int32_t(l[i - 1].y + (l[i].y - l[i - 1].y) * w / m)}; break; } w -= m; }
      double const k = x.metres + std::hypot(double(e.x) - ahead.x, double(e.y) - ahead.y) * metresPerUnit(s.y); if (k < best) { best = k; h = x.edge * 2 + d; at = a; }
    }
  };
  place(trip->guide(), 0); double todoDist = 1e9, todoRoute = 0, afterRoute = 0;
  Pt roundAt{}, stuck{}; double roundFrom = -1; int still = 0; int nth = 1, kind = -1; bool const plain = std::getenv("VIARO_PLAIN"); int const wrongs = std::getenv("VIARO_WRONG") ? std::atoi(std::getenv("VIARO_WRONG")) : 0; double errAt = -1, errLeft = 0, errGone = 0, errBest = -1, errTold = -1, errRoute = -1; Turn errLast = Turn::Merge; double errLastAt = -99;
  double const speed = o.mode == Mode::Foot ? 1.35 : o.mode == Mode::Car ? 10 : 5, planned = trip->guide().metres(); double nx = 0, ny = 0, gone = 0, last = -99, heard = -99; bool crossed = false; int lost = 0, said = 0, again = 0, exits = 0, turnedBack = 0; Turn todo = Turn::Merge, after = Turn::Merge; Pt todoAt{}, afterAt{}, didAt{}; double didTime = -99; int todoExit = 0, afterExit = 0; struct Old { Pt p; Turn t; double time; int metres; }; std::vector<Old> old; bool done = false, routed = false; double lastOff = -999; Trip const* shown = nullptr;
  for (double t = 0; t < planned / speed * 3 + 120 && !done; ++t) {
    double step = speed;
    while (step > 0) {
      double const len = r.length(h), rest = len - at; if (rest > step) { at += step; step = 0; break; }
      step -= rest; Half next = 0; double least = 1e8; bool found = false; auto const outs = r.out(r.head(h)); bool const round = r.attr(h).flags & Roundabout;
      for (Half x : outs) if (double const k = drawn(r, h, x, o.mode); k < least) { least = k; next = x; found = true; }
      if (round && exits > 0) {  // going round, counting
        Half leave = 0; bool can = false; for (Half x : outs) if (x != (h ^ 1) && !(r.attr(x).flags & Roundabout) && r.attr(x).cls <= Service && drawn(r, h, x, o.mode) < 1e8) { leave = x; can = true; }
        Half on = 0; bool more = false; for (Half x : outs) if (x != (h ^ 1) && r.attr(x).flags & Roundabout && r.open(x) && drawn(r, h, x, o.mode) < 1e8) { on = x; more = true; }
        if (can && --exits == 0) { next = leave; found = true; } else if (more) { next = on; found = true; }
      } else if (todo != Turn::Merge && t - heard >= 1) {
        if (todo == Turn::Roundabout) { for (Half x : outs) if (r.attr(x).flags & Roundabout && r.open(x) && drawn(r, h, x, o.mode) < 1e8) { next = x; found = true; exits = todoExit; didTime = t; didAt = todoAt; todoAt = afterAt; todoRoute = afterRoute; todoDist = 1e9; todo = after; todoExit = afterExit; after = Turn::Merge; heard = t; break; } }
        else if (outs.size() > 2 || (outs.size() == 2 && least > 50)) {
          // Everything one sees in the next 25 m: the street that fits the words best is meant.
          double const w = want(todo); auto fit = [&](Half in, Half& b) { double off = 1e9; for (Half x : r.out(r.head(in))) if (drawn(r, in, x, o.mode) < 1e8) { int const d = angle(r, in, x); if (double const e = std::abs(d - w) + (r.attr(x).flags & Push && r.attr(x).cls == PathWay ? 40 : 0) + (r.attr(x).flags & Urban ? 15 : 0) + (o.mode == Mode::Car && r.attr(x).cls == Service ? 25 : 0) + (kind >= 0 && kind != shown0(r.attr(x), o.mode) ? 30 : 0); e < off) { off = e; b = x; } } return off; };
          auto on = [&](Half in) { Half b = 0; double k = 1e8; for (Half x : r.out(r.head(in))) if (double const d = drawn(r, in, x, o.mode); d < k) { k = d; b = x; } return b; };
          Half b = 0; double const off = fit(h, b); bool later = false; double ahead = 0; Half in = h; for (int n = 0; n < 6 && ahead < 25; ++n) { Half const x = on(in); if (!x) break; ahead += r.length(x); if (ahead > 25) break; in = x; if (r.out(r.head(in)).size() > 2) { Half z = 0; later |= fit(in, z) + 8 < off && z != on(in); } }
          bool const here = std::hypot(double(r.nodes[r.head(h)].x) - todoAt.x, double(r.nodes[r.head(h)].y) - todoAt.y) * metresPerUnit(todoAt.y) < 6;
          if (off < 48 && nth > 1) { --nth; heard = t; }  // not this one yet
          else if (off < 48 && !later && (b != next || here)) { next = b; found = true;
            if (wrongs && errAt < 0 && int(rng() % 100) < wrongs && trip->guide().metres() - todoRoute > 300) {  // on purpose
              Half bad = 0; double k = 1e8; for (Half x : outs) if (x != b && x != (h ^ 1) && std::abs(angle(r, b ^ 1, x)) > 0) if (double const d = drawn(r, h, x, o.mode) + double(rng() % 90); d < 1e8 && d < k && std::abs(std::remainder(double(angle(r, h, x)) - angle(r, h, b), 360)) > 35) { k = d; bad = x; }
              if (bad) { next = bad; errAt = t; errLeft = trip->guide().metres() - todoRoute; errGone = gone; ++sum.wrong; errBest = errTold = errRoute = -1; errLast = Turn::Merge; errLastAt = -99; after = Turn::Merge; if (tell) std::printf("  %5.0f s WRONG ON PURPOSE\n", t); }
            } didTime = t; didAt = todoAt; todoAt = afterAt; todoRoute = afterRoute; todoDist = 1e9; todo = after; todoExit = afterExit; after = Turn::Merge; heard = t; }
        }
        if ((t - heard) * speed > (o.mode == Mode::Car ? 120 : 45) && todo != Turn::Merge) { todo = after = Turn::Merge; }
      }
      if (least > 50 && next && todo == Turn::Merge && !round && r.attr(h).cls == PathWay && std::abs(angle(r, h, next)) > 50) {  // the cycle path or pavement ends, the street beside it goes on
        auto const& n = r.nodes[r.head(h)]; double const dir = r.arriving(h) * 360. / 256; for (auto const& x : q.snap({n.x, n.y}, 16, 10)) for (uint32_t d = 0; d < 2; ++d) { Half const g = x.edge * 2 + d; double const left = (d ? x.along : 1 - x.along) * r.length(g); if (g >> 1 == h >> 1 || left < 15 || !usable(r.attr(g), int(d), o.mode) || (o.mode == Mode::Bike && r.attr(g).cls == PathWay && r.attr(g).flags & Push)) continue; if (std::abs(std::remainder(r.leaving(g) * 360. / 256 - dir, 360)) < 30 && std::abs(std::remainder(r.arriving(g) * 360. / 256 - dir, 360)) < 60) { h = g; at = r.length(g) - left; crossed = true; break; } if (crossed) break; }
        if (crossed) { crossed = false; continue; }
      }
      if (!found || least > 1e7) { if (!found) { next = h ^ 1; ++turnedBack; } }  // a dead end
      h = next; at = 0;
    }
    if (todo != Turn::Merge && todo != Turn::Roundabout && t - heard > 1) {  // the street is there, but begins on the other side of the road: one rides across
      l.clear(); r.shape(h, l); auto const& n = r.nodes[r.head(h)]; double const k = std::min(1., at / std::max(.1, r.length(h))); Pt const u{int32_t(l[0].x + (double(n.x) - l[0].x) * k), int32_t(l[0].y + (double(n.y) - l[0].y) * k)};
      double const d = std::hypot(double(u.x) - todoAt.x, double(u.y) - todoAt.y) * metresPerUnit(u.y); if (d > todoDist && todoDist < 18) { place(trip->guide(), std::min(todoRoute + 6, trip->guide().metres() - 1)); didTime = t; didAt = todoAt; todoAt = afterAt; todoRoute = afterRoute; todoDist = 1e9; todo = after; todoExit = afterExit; after = Turn::Merge; heard = t; } else todoDist = d;
    }
    if (roundFrom >= 0) { l.clear(); r.shape(h, l); auto const& n = r.nodes[r.head(h)]; double const k = std::min(1., at / std::max(.1, r.length(h))); double const d = std::hypot(l[0].x + (double(n.x) - l[0].x) * k - roundAt.x, l[0].y + (double(n.y) - l[0].y) * k - roundAt.y) * metresPerUnit(n.y);
      if (d < 11 || t - roundFrom > 9) { if (usable(r.attr(h), int(~h & 1), o.mode)) { h ^= 1; at = r.length(h) - at; } else { todo = after = Turn::Left; todoAt = roundAt; todoDist = 1e9; heard = t - 1; nth = 1; kind = -1; } roundFrom = -1; } }
    if (int(t) % 90 == 0) { Pt const z{r.nodes[r.head(h)].x, r.nodes[r.head(h)].y}; if (std::hypot(double(z.x) - stuck.x, double(z.y) - stuck.y) * metresPerUnit(z.y) < 60 && ++still > 1) return; else if (std::hypot(double(z.x) - stuck.x, double(z.y) - stuck.y) * metresPerUnit(z.y) >= 60) still = 0; stuck = z; }  // trapped by the map: says nothing about the voice
    gone += speed;
    l.clear(); r.shape(h, l); double full = 0; for (size_t i = 1; i < l.size(); ++i) full += std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y);
    double w = full * std::min(1., at / std::max(.1, r.length(h))), br = 0; Pt q = l.back(); for (size_t i = 1; i < l.size(); ++i) { double const dx = double(l[i].x) - l[i - 1].x, dy = double(l[i].y) - l[i - 1].y, m = std::hypot(dx, dy); if (m > 0) { br = std::atan2(dx, -dy) * 57.29578; if (w <= m) { q = {int32_t(l[i - 1].x + dx * w / m), int32_t(l[i - 1].y + dy * w / m)}; break; } } w -= m; }
    if (br < 0) br += 360; nx = nx * .9 + err(rng) * 1.3; ny = ny * .9 + err(rng) * 1.3; double const mpu = metresPerUnit(q.y); q.x += int32_t(nx / mpu); q.y += int32_t(ny / mpu); double la, lo; unproject(q, la, lo); Fix f{la, lo, speed, std::fmod(br + err(rng) * 6 + 360, 360), 6, t};
    if (tell) { std::printf("  . %.0f %.6f,%.6f\n", t, la, lo); if (shown != trip.get()) { shown = trip.get(); std::printf("  route %.0f", t); for (double x = 0; x < std::min(400., trip->guide().metres()); x += 4) { double xa, xo; unproject(trip->guide().pointAt(x), xa, xo); std::printf(" %.6f,%.6f", xa, xo); } std::printf("\n"); } }
    for (int k = 0; k < 2 && !done; ++k) {
      std::string const j = trip->update(f); auto const& g = trip->guide(); if (field(j, "done") > 0) { done = true; break; }
      size_t i = j.find("\"say\":[") + 7; for (; j[i] == '['; i = j.find(']', i) + 1 + (j[j.find(']', i) + 1] == ',')) {
        int n, m, z; std::sscanf(j.c_str() + i, "[%d,%d,%d", &n, &m, &z); std::string w; if (size_t const a0 = j.find('"', i), a1 = j.find('"', a0 + 1); !plain) w = j.substr(a0 + 1, a1 - a0 - 1); if (n < 0) { ++said; if (errAt >= 0) { ++sum.words; if (errTold < 0 && errRoute >= 0) { errTold = t; sum.waits.push_back(t - errAt); } } if (tell) std::printf("  %5.0f s straight on\n", t); todo = after = Turn::Merge; continue; } auto const& x = g.turns[size_t(n)]; if (x.turn == Turn::Arrive || x.turn == Turn::Merge) continue; ++said; Pt const u = g.pointAt(x.at);
        if (errAt >= 0) { ++sum.words; if (errTold < 0 && t > errAt && errRoute >= 0) { errTold = t; sum.waits.push_back(t - errAt); } auto side = [](Turn a) { return a == Turn::UTurn ? 3 : a == Turn::Left || a == Turn::SharpLeft || a == Turn::SlightLeft || a == Turn::KeepLeft ? 1 : a == Turn::Right || a == Turn::SharpRight || a == Turn::SlightRight || a == Turn::KeepRight ? 2 : 0; }; if (side(errLast) && side(x.turn) && side(x.turn) != side(errLast) && t - errLastAt < 8 && errRoute > errLastAt) { ++sum.flips; if (tell) std::printf("  ^ the opposite\n"); } errLast = x.turn; errLastAt = t; }
        for (auto const& e : old) if (e.t == x.turn && t - e.time < 40 && std::hypot(double(e.p.x) - u.x, double(e.p.y) - u.y) * mpu < 25 && m >= e.metres) { ++again; break; }
        old.push_back({u, x.turn, t, m}); if (tell) std::printf("  %5.0f s %.5f,%.5f in %d m %s (%d)%s%s\n", t, la, lo, m, kTurnNames[size_t(x.turn)], x.exit ? x.exit : x.angle, z >= 0 ? " then " : "", z >= 0 ? kTurnNames[size_t(g.turns[size_t(z)].turn)] : "");
        if (!m && !(didAt.x == u.x && didAt.y == u.y && t - didTime < 12)) { if (x.turn == Turn::UTurn && o.mode == Mode::Car) { roundAt = u; roundFrom = t; todo = after = Turn::Merge; exits = 0; } else if (x.turn == Turn::UTurn) { h ^= 1; at = r.length(h) - at; todo = after = Turn::Merge; exits = 0; if (z >= 0 && g.turns[size_t(z)].turn != Turn::Arrive) { auto const& y = g.turns[size_t(z)]; todo = y.turn; todoAt = g.pointAt(y.at); todoRoute = y.at; todoDist = 1e9; todoExit = y.exit; heard = t - 1; nth = 1; kind = -1; } if (o.mode == Mode::Car && !usable(r.attr(h), int(h & 1), o.mode)) { h ^= 1; at = r.length(h) - at; } } else { todo = x.turn; nth = !w.empty() && w[0] > '0' && w[0] < '5' ? w[0] - '0' : 1; kind = -1; for (int q0 = 0; q0 < 8; ++q0) if (w.ends_with(kWayNames[q0]) && nth == 1) kind = q0; todoAt = u; afterAt = z >= 0 ? g.pointAt(g.turns[size_t(z)].at) : Pt{}; todoRoute = x.at; afterRoute = z >= 0 ? g.turns[size_t(z)].at : 0; todoDist = 1e9; todoExit = x.exit; heard = t; after = z >= 0 && g.turns[size_t(z)].turn != Turn::Arrive ? g.turns[size_t(z)].turn : Turn::Merge; afterExit = z >= 0 ? g.turns[size_t(z)].exit : 0; } }
      }
      if (errAt >= 0 && errRoute >= 0 && field(j, "off") < 1) if (double const now = field(j, "left"); now < errLeft - 15 && t > errRoute) {  // nearer to the destination than where it went wrong
        double const extra = std::max(0., gone - errGone - (errLeft - now)); ++sum.solved; sum.extra += extra; sum.least += std::max(0., errBest); sum.lots.push_back(extra - std::max(0., errBest)); if (tell) std::printf("  %5.0f s BACK: %.0f m for nothing, %.0f m needed\n", t, extra, errBest); else if (std::getenv("VIARO_FAR") && extra - errBest > std::atof(std::getenv("VIARO_FAR"))) std::printf("far: seed %u, %.0f m instead of %.0f\n", seed, extra, errBest); errAt = -1; }
      bool const off = field(j, "off") > 0; if (!off || t - last < 5) break; last = t; if (t - lastOff > 20) ++lost; lastOff = t; routed = true; if (tell) std::printf("  %5.0f s %.5f,%.5f LOST\n", t, la, lo);
      std::vector<double> u = p; u[0] = la; u[1] = lo; try { trip = std::make_unique<Trip>(all, u, br, o, nullptr, std::vector<double>{}, trip.get()); } catch (Error const&) {}
      if (tell) { auto const& g1 = trip->guide(); std::printf("        new: %s at %.0f, %.0f m in all\n", kTurnNames[size_t(g1.turns[0].turn)], g1.turns[0].at, g1.metres()); }
      if (errAt >= 0) { errRoute = t; if (errBest < 0) { RouteOptions free = o; free.back = 0; try { Trip best(all, u, o.mode == Mode::Car ? br : -1, free); errBest = std::max(0., best.guide().metres() + gone - errGone - errLeft); } catch (Error const&) {} } }
    }
  }
  (void)routed; (void)turnedBack; ++sum.rides; sum.clean += done && !lost; sum.arrived += done; sum.lost += lost; sum.said += said; sum.again += again; sum.planned += planned; sum.ridden += gone;
  if (tell) std::printf("  planned %.0f m, ridden %.0f m, lost %d times, %s\n", planned, gone, lost, done ? "arrived" : "NOT arrived");
}
inline Tally many(std::shared_ptr<Region const> const& reg, Mode mode, int n, unsigned seed) {
  Tally sum; auto all = std::make_shared<Atlas const>(std::vector{reg}, mode != Mode::Car); Roads const& r = mode == Mode::Car ? reg->roads : reg->paths; if (r.empty()) return sum;
  std::mt19937 rng(seed); auto any = [&] { for (;;) { uint32_t const e = uint32_t(rng() % r.edges.size()); auto const& a = r.attr(e * 2); if (a.cls <= Residential && a.cls > TrunkLink && !(r.edges[e].flags & Island) && !(a.flags & Push)) return r.nodes[r.edges[e].from]; } };
  RouteOptions o; o.mode = mode; double const lo = mode == Mode::Foot ? 500 : 1500, hi = mode == Mode::Foot ? 1800 : mode == Mode::Car ? 8000 : 5000;
  for (int i = 0; i < n; ++i) {
    auto const a = any(); auto b = a; for (;;) { b = any(); double const d = std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); if (d > lo && d < hi) break; }
    std::vector<double> p(4); unproject({a.x, a.y}, p[0], p[1]); unproject({b.x, b.y}, p[2], p[3]); bool const tell = std::getenv("VIARO_TELL") && std::atoi(std::getenv("VIARO_TELL")) == i; if (tell) std::printf("ride %d: %.5f,%.5f %.5f,%.5f\n", i, p[0], p[1], p[2], p[3]);
    Tally one{}; ride(all, p, o, seed + unsigned(i), one, tell); if (std::getenv("VIARO_EACH")) std::printf("%d: %.0f m, lost %d, said %d, arrived %d\n", i, one.planned, one.lost, one.said, one.arrived);
    sum.rides += one.rides; sum.clean += one.clean; sum.lost += one.lost; sum.said += one.said; sum.again += one.again; sum.arrived += one.arrived; sum.planned += one.planned; sum.ridden += one.ridden; sum.wrong += one.wrong; sum.solved += one.solved; sum.flips += one.flips; sum.words += one.words; sum.waits.insert(sum.waits.end(), one.waits.begin(), one.waits.end()); sum.extra += one.extra; sum.least += one.least; sum.lots.insert(sum.lots.end(), one.lots.begin(), one.lots.end());
  }
  return sum;
}
inline int main(Mode mode, int n, unsigned seed, std::string const& file) {
  Tally const sum = many(std::make_shared<Region const>(file), mode, n, seed); if (!sum.rides) return 1;
  std::printf("%d rides, %.0f km: %d %% without a mistake, %d %% arrived, lost %.2f times per 10 km, %.1f sentences per km, %d said again, ridden %.2f x as far\n", sum.rides, sum.planned / 1000, sum.clean * 100 / std::max(1, sum.rides), sum.arrived * 100 / std::max(1, sum.rides), sum.lost / sum.planned * 1e4, sum.said / sum.planned * 1e3, sum.again, sum.ridden / sum.planned);
  double sum_wait = 0; if (sum.wrong) { auto v = sum.lots, w = sum.waits; std::sort(v.begin(), v.end()); std::sort(w.begin(), w.end()); sum_wait = w.empty() ? 0 : w[w.size() / 2]; double const n = std::max<double>(1, double(v.size())); std::printf("  wrong on purpose %d times: back %d %%, first word after %.0f s, %.1f sentences, %.1f times the opposite per 10; %.0f m for nothing (%.0f m needed), worst tenth %.0f m more than needed\n", sum.wrong, sum.solved * 100 / sum.wrong, sum_wait, double(sum.words) / sum.wrong, sum.flips * 10. / sum.wrong, sum.extra / n, sum.least / n, v.empty() ? 0 : v[size_t(double(v.size()) * .9)]); }
  return 0;
}
}  // namespace viaro::ear
