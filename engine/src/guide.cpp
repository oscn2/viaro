#include "guide.h"
#include "geom.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace viaro {
using SV = std::string_view;
char const* const kTurnNames[] = {"straight", "slight_left", "left", "sharp_left", "slight_right", "right", "sharp_right", "uturn", "keep_left", "keep_right", "exit_left", "exit_right", "merge", "roundabout", "ferry", "car_train", "arrive"};

std::vector<Lane> parseLanes(SV s) {
  std::vector<Lane> v; if (s.empty()) return v;
  static constexpr std::pair<SV, uint16_t> names[] = {{"left", ALeft}, {"slight_left", ASlightLeft}, {"sharp_left", ASharpLeft}, {"through", AThrough}, {"right", ARight}, {"slight_right", ASlightRight}, {"sharp_right", ASharpRight}, {"reverse", AReverse}, {"merge_to_left", AMergeLeft}, {"merge_to_right", AMergeRight}};
  Lane l; std::string w; auto word = [&] { for (auto& n : names) if (n.first == w) l.arrows |= n.second; w.clear(); };
  for (char c : s) { if (c == '|') { word(); v.push_back(l); l = {}; } else if (c == ';') word(); else if (c != ' ') w += c; }
  word(); v.push_back(l); if (v.size() > 9) v.clear(); return v;
}

namespace {
int angle(Roads const& r, Half a, Half b) { return int8_t(uint8_t(r.leaving(b) - r.arriving(a))) * 45 / 32; }  // > 0 right
bool drivable(Roads const& r, Half h) { auto const& a = r.attr(h); return r.open(h) && !(a.flags & Restricted) && (a.cls <= Service || a.flags & (Foot | BikeForward | BikeBackward)); }
bool fast(uint8_t c) { return c <= TrunkLink; }

class Builder {
public:
  Builder(Roads const& r, std::vector<RoutePart> const& parts, Guide& g) : r(r), p(parts), g(g) {}
  void run(std::vector<double> const& start) {
    for (size_t i = 1; i < p.size(); ++i) { step(i, start[i]); }
    for (size_t i = 0; i + 1 < g.turns.size();) {  // two bends of one junction are one instruction
      auto &a = g.turns[i], &b = g.turns[i + 1]; double gap = b.at - a.at; bool const plain = simple(a.turn) && simple(b.turn);
      if (plain && gap < 28 && a.angle * b.angle > 0 && a.turn != Turn::UTurn && (g.mode == Mode::Car || std::abs(a.angle + b.angle) < 130)) { a.angle += b.angle; a.turn = std::abs(a.angle) > 160 ? Turn::UTurn : byAngle(a.angle); a.name = b.name; a.ref = b.ref; a.sign = b.sign; g.turns.erase(g.turns.begin() + long(i) + 1); }
      else if (plain && gap < 16 && std::abs(a.angle + b.angle) < 35 && !a.needed && !b.needed) g.turns.erase(g.turns.begin() + long(i), g.turns.begin() + long(i) + 2);
      else ++i;
    }
  }
  // By car the turn is announced while other streets still lie before it: remember them, the words are chosen when it is said.
  void byCar(std::vector<double> const& start, size_t first) {
    for (size_t t = first; t < g.turns.size(); ++t) {
      auto& m = g.turns[t]; if (!simple(m.turn) && m.turn != Turn::KeepLeft && m.turn != Turn::KeepRight) continue; if (m.turn == Turn::UTurn) continue;
      size_t const k = size_t(std::lower_bound(start.begin(), start.end(), m.at - .01) - start.begin()); if (!k || k >= p.size() || r.head(p[k - 1].half) != r.tail(p[k].half)) continue;
      Half const in = p[k - 1].half, to = p[k].half; if (fast(r.attr(in).cls) && fast(r.attr(to).cls)) continue; bool const right = m.angle > 0;
      auto see = [&](Half from, Half next, double back) {  // the node at the end of from, where the road goes on with next
        if (r.nodes[r.head(from)].info >> 31) m.sides.push_back({back, 2});
        for (Half o : r.out(r.head(from))) { if (o == (from ^ 1) || (o >> 1) == (next >> 1)) continue; int const a = angle(r, from, o); if ((a > 0) != right || std::abs(a) < 30 || std::abs(a) > 155) continue;
          auto const& x = r.attr(o); if (x.cls == Ferry || x.cls == CarTrain || !r.open(o)) continue;  // nobody turns into a one-way street from behind
          m.sides.push_back({back, uint8_t(x.cls <= LivingStreet && !(x.flags & Restricted) ? 0 : 1)}); }
      };
      for (size_t i = k; i-- > 0 && i + 1 < p.size();) { double const back = m.at - (start[i] + r.length(p[i].half) * (p[i].to - p[i].from)); if (back > 260 || (i + 1 < k && r.head(p[i].half) != r.tail(p[i + 1].half))) break;
        if (i + 1 < k) see(p[i].half, p[i + 1].half, back); else { if (r.nodes[r.head(in)].info >> 31) m.sides.push_back({0, 2}); } if (int const lights = r.edges[p[i].half >> 1].flags >> 4; lights && i) m.sides.push_back({back + (i + 1 == k && r.length(p[i].half) < 120 ? 0 : 41), 2}); }
      // what follows if one drives on
      Half at = in; double gone = 0; bool open = false; for (int n = 0; n < 6 && gone < 45; ++n) { Half best = kNoHalf; int least = 40; for (Half o : r.out(r.head(at))) if (o != (at ^ 1) && !(n == 0 && o == to) && r.attr(o).cls <= Service && std::abs(angle(r, at, o)) < least) { least = std::abs(angle(r, at, o)); best = o; }
        if (n == 0) { int ways = 0; for (Half o : r.out(r.head(in))) ways += o != (in ^ 1) && r.attr(o).cls <= LivingStreet; open = best != kNoHalf; m.end = !open && ways >= 2 && std::abs(m.angle) > 50; } if (best == kNoHalf) break; gone += r.length(best); if (gone > 45) break; see(best, kNoHalf, -gone); at = best; }
      Pt const c = g.pointAt(m.at), x = g.pointAt(std::max(0., m.at - 20)); if (x.x == c.x && x.y == c.y) continue; double const mpu = metresPerUnit(c.y), radius = 30, last = start.back() + r.length(p.back().half) * (p.back().to - p.back().from); double e = m.at; auto away = [&] { Pt const u = g.pointAt(e); return std::hypot(double(u.x) - c.x, double(u.y) - c.y) * mpu; };
      while (e < last && e < m.at + 80 && away() < radius) e += 1; if (away() < radius - 1) continue;
      size_t const l = std::min(size_t(std::upper_bound(start.begin(), start.end(), e) - start.begin()), p.size()) - 1; m.scene = sceneAt(r, r.head(in), std::atan2(double(c.x) - x.x, double(x.y) - c.y) * 57.29578, g.pointAt(e), p[l].half, radius, Mode::Car, in); m.way = phraseKey(phraseFor(m.scene, Mode::Car));
    }
  }
  // By bicycle and on foot one is led by ear, and many streets are drawn as several lines: the road, a cycle path on each side, pavements.
  // Only what someone must hear stays: who goes straight on and is still beside the route needs no word, who would get away from it needs one.
  void byEar(std::vector<double> const& start, size_t first) {
    auto part = [&](double at) { return size_t(std::lower_bound(start.begin(), start.end(), at - .01) - start.begin()); };
    std::vector<Maneuver> out(g.turns.begin() + long(first), g.turns.end()); g.turns.resize(first); double const end = start.back() + r.length(p.back().half) * (p.back().to - p.back().from);
    auto const firm = [&](double at) { for (auto const& m : out) if (m.at > at && !simple(m.turn) && m.turn != Turn::KeepLeft && m.turn != Turn::KeepRight) return m.at; return end; };
    for (size_t i = 0; i < out.size(); ++i) if (auto& m = out[i]; simple(m.turn) && m.turn != Turn::UTurn) {  // the angle as one sees it
      double b0, b1, from = m.at - 15, to = m.at + 20; if (i && out[i - 1].at > from) from = std::min(out[i - 1].at, m.at - 4); if (i + 1 < out.size() && out[i + 1].at < to) to = std::max(out[i + 1].at, m.at + 4);
      Pt const x = g.pointAt(std::max(0., from)), y = g.pointAt(m.at), z = g.pointAt(std::min(to, end)); if ((x.x == y.x && x.y == y.y) || (z.x == y.x && z.y == y.y)) continue;
      b0 = std::atan2(double(y.x) - x.x, double(x.y) - y.y); b1 = std::atan2(double(z.x) - y.x, double(y.y) - z.y); int const d = int(std::lround(std::remainder((b1 - b0) * 57.29578, 360))); if (std::abs(d) < 15) continue;
      m.angle = d; m.turn = std::abs(d) < 25 ? (d < 0 ? Turn::KeepLeft : Turn::KeepRight) : std::abs(d) > 165 ? (d < 0 ? Turn::SharpLeft : Turn::SharpRight) : byAngle(d);
    }
    for (size_t i = 0; i < out.size();) {
      if (out[i].turn == Turn::UTurn || (!simple(out[i].turn) && out[i].turn != Turn::KeepLeft && out[i].turn != Turn::KeepRight)) { ++i; continue; }
      size_t const k = part(out[i].at); if (!k || k >= p.size()) { ++i; continue; }
      double const stop = firm(out[i].at); double back; double const far = beside(k, out[i].at, stop, back); double upTo = far >= std::max(stop - 5, out[i].at + 10) ? far : back - .5; for (auto const& m : out) if (m.at > out[i].at && m.at > far - 30 && m.at < far + 8) { upTo = std::max(upTo, std::min(m.at - .1, far - 30)); break; }
      size_t e = i; while (e < out.size() && out[e].at < stop && out[e].at <= upTo) ++e;  // beside it until a turn that is said anyway, or until both are one again
      if (e > i) { out.erase(out.begin() + long(i), out.begin() + long(e)); continue; }
      // Left and at once right across a street: what counts is where one goes after it.
      if (i + 1 < out.size() && simple(out[i].turn) && simple(out[i + 1].turn) && out[i + 1].turn != Turn::UTurn && out[i + 1].at - out[i].at < 18 && out[i].angle * out[i + 1].angle < 0) {
        int const net = out[i].angle + out[i + 1].angle; Maneuver m = out[i + 1]; m.angle = net; m.needed = true; if (std::abs(net) >= 25) { m.at = m.laneStart = net * out[i].angle > 0 ? out[i].at : out[i + 1].at; m.turn = byAngle(net); out[i] = m; out.erase(out.begin() + long(i) + 1); continue; }
      }
      ++i;
    }
    // Places where nothing is said although straight on leads away.
    std::vector<Maneuver> add; size_t n = 0;
    for (size_t k = 1; k < p.size(); ++k) {
      double const at = start[k]; while (n < out.size() && out[n].at < at - .01) ++n; if (n < out.size() && out[n].at < at + 12) continue; if (n && at - out[n - 1].at < 4) continue;
      Half const a = p[k - 1].half, b = p[k].half; if (r.head(a) != r.tail(b) || (r.attr(a).flags | r.attr(b).flags) & Roundabout || r.out(r.head(a)).size() < 3) continue;
      bool clear; Half const s = straight(a, clear); if (s == b && clear) continue; if (s == kNoHalf) continue;
      double const then = n < out.size() ? out[n].at : end; double back; if (beside(k, at, then, back) >= std::max(then - 30, std::min(then - 5, at + 25)) || back > at + 1) continue;
      int const d = seenAngle(r, a, b); int other = s != b ? seenAngle(r, a, s) : 0; if (s == b) { int near = 999; for (Half o : r.out(r.head(a))) if (o != b && o != (a ^ 1) && inviting(a, o) < 1e8 && std::abs(seenAngle(r, a, o) - d) < near) { near = std::abs(seenAngle(r, a, o) - d); other = seenAngle(r, a, o); } }
      Maneuver m{std::abs(d) >= 35 ? byAngle(d) : d < other ? Turn::KeepLeft : Turn::KeepRight, at, at}; m.angle = d; m.needed = true; describe(m, b); add.push_back(m);
    }
    out.insert(out.end(), add.begin(), add.end()); std::stable_sort(out.begin(), out.end(), [](auto& x, auto& y) { return x.at < y.at; });
    for (auto& m : out) if (simple(m.turn) || m.turn == Turn::KeepLeft || m.turn == Turn::KeepRight) if (size_t const k = part(m.at); k && k < p.size() && r.head(p[k - 1].half) == r.tail(p[k].half)) {
      Pt const c = g.pointAt(m.at), x = g.pointAt(std::max(0., m.at - 15)); if (x.x == c.x && x.y == c.y) continue; double const mpu = metresPerUnit(c.y); double to = m.at; double const radius = 22; auto gone = [&] { Pt const u = g.pointAt(to); return std::hypot(double(u.x) - c.x, double(u.y) - c.y) * mpu; };
      while (to < end && to < m.at + 60 && gone() < radius) to += 1; if (gone() < radius - 1) continue;
      size_t const l = std::min(size_t(std::upper_bound(start.begin(), start.end(), to) - start.begin()), p.size()) - 1; m.scene = sceneAt(r, r.head(p[k - 1].half), std::atan2(double(c.x) - x.x, double(x.y) - c.y) * 57.29578, g.pointAt(to), p[l].half, radius, g.mode, p[k - 1].half); m.way = phraseKey(phraseFor(m.scene, g.mode));
    }
    for (auto& m : out) if ((simple(m.turn) || m.turn == Turn::KeepLeft || m.turn == Turn::KeepRight) && m.turn != Turn::UTurn) for (size_t k = part(m.at); k-- > 1 && m.at - start[k] < 60;) {
      Half const a = p[k - 1].half, b = p[k].half; if (r.head(a) != r.tail(b)) break; bool decoy = false; for (Half o : r.out(r.head(a))) if (o != b && inviting(a, o) < 1e8 && !(g.mode == Mode::Bike && r.attr(o).cls == PathWay && r.attr(o).flags & Push)) { int const d = seenAngle(r, a, o); decoy |= d * m.angle > 0 && std::abs(d) > 20 && std::abs(d - m.angle) < 60; }
      if (decoy) { m.alone = m.at - start[k]; break; }
    } g.turns.insert(g.turns.end(), out.begin(), out.end());
  }
private:
  // How little a way attracts someone who just goes on: degrees and more, 1e9 when it is none.
  double inviting(Half in, Half o) const {
    if (o == (in ^ 1)) return 1e9; auto const& a = r.attr(o); if (a.cls >= Ferry && a.cls != PathWay) return 1e9; if (!usable(a, int(o & 1), g.mode) || (g.mode == Mode::Bike && a.flags & Steps)) return 1e9;
    return std::abs(seenAngle(r, in, o)) + (g.mode == Mode::Bike && a.cls == PathWay && a.flags & Push ? 45 : 0) + (a.cls == PathWay && r.attr(in).cls != PathWay ? 15 : 0) + (a.flags & Urban ? 25 : 0) + (a.cls == Service || a.cls == Track ? 8 : 0);
  }
  Half straight(Half in, bool& clear) const {
    Half best = kNoHalf; double least = 1e8, second = 1e8; for (Half o : r.out(r.head(in))) { double const k = inviting(in, o); if (k < least) { second = least; least = k; best = o; } else second = std::min(second, k); }
    clear = second > least + 20; return best;
  }
  // Someone goes straight on before part k instead of following the route: up to where (metres on the route) are they still beside it?
  // back: where both were the same way again for the last time.
  double beside(size_t k, double const from, double const stop, double& back) const {
    Half const in = p[k - 1].half; double least = 1e8; for (Half o : r.out(r.head(in))) least = std::min(least, inviting(in, o)); if (least > 1e7) { back = from; return from; }
    double far = 1e9, last = 1e9; for (Half o : r.out(r.head(in))) if (inviting(in, o) <= least + 20) { double b; far = std::min(far, goOn(k, o, from, stop, b)); last = std::min(last, b); }  // where two ways look equally straight, either may be taken
    back = last; return far;
  }
  double goOn(size_t k, Half const begin, double const from, double const stop, double& back) const {
    back = from; size_t at0 = k;
    Half h = p[k - 1].half; double reached = from, gone = 0; std::vector<Pt> l; double const mpu = metresPerUnit(r.nodes[r.head(h)].y);
    for (int n = 0; n < 120 && gone < 1200; ++n) {
      bool clear = true; Half const s = n ? straight(h, clear) : begin; if (s == kNoHalf || std::abs(seenAngle(r, h, s)) > 50 || (r.attr(s).flags & Roundabout)) return reached;
      if (!clear) return reached;
      l.clear(); r.shape(s, l);
      for (size_t i = 1; i < l.size(); ++i) {
        double const dx = double(l[i].x) - l[i - 1].x, dy = double(l[i].y) - l[i - 1].y, m = std::hypot(dx, dy) * mpu; int const c = std::max(1, int(m / 8));
        for (int q = 1; q <= c; ++q) {
          gone += m / c; double at, d = off({int32_t(l[i - 1].x + dx * q / c), int32_t(l[i - 1].y + dy * q / c)}, reached - 15, reached + 40, mpu, at);
          if (d > 20 || at - from < gone * .6 - 15) return reached; reached = std::max(reached, at); if (reached >= stop - 5) return reached;
        }
      }
      h = s; for (size_t q = at0; q < p.size() && q < at0 + 40; ++q) if (p[q].half == s) { at0 = q; back = reached; if (gone > 150) return reached; break; }
    }
    return reached;
  }
  double off(Pt u, double from, double to, double mpu, double& at) const {
    auto const& D = g.dist; size_t i = std::max<size_t>(1, size_t(std::upper_bound(D.begin(), D.end(), std::max(0., from)) - D.begin())); double best = 1e9; at = from;
    for (; i < D.size() && D[i - 1] <= to; ++i) {
      double const ax = g.pts[i - 1].x, ay = g.pts[i - 1].y, dx = g.pts[i].x - ax, dy = g.pts[i].y - ay, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((u.x - ax) * dx + (u.y - ay) * dy) / l, 0., 1.) : 0, d = std::hypot(u.x - ax - t * dx, u.y - ay - t * dy) * mpu;
      if (d < best - .5) { best = d; at = D[i - 1] + (D[i] - D[i - 1]) * t; }
    }
    return best;
  }
  Roads const& r; std::vector<RoutePart> const& p; Guide& g;
  static bool simple(Turn t) { return t <= Turn::UTurn; }
  static Turn byAngle(int d) {
    int a = std::abs(d); if (a > 165) return Turn::UTurn; if (a < 25) return Turn::Straight;
    if (d > 0) return a < 50 ? Turn::SlightRight : a < 125 ? Turn::Right : Turn::SharpRight;
    return a < 50 ? Turn::SlightLeft : a < 125 ? Turn::Left : Turn::SharpLeft;
  }
  bool way(Half h) const { return g.mode == Mode::Car ? r.open(h) : usable(r.attr(h), int(h & 1), g.mode); }  // one may go there; in the network for bicycle and foot a one-way road is open to those on foot
  std::string text(uint32_t o) const { return std::string(r.str(o)); }

  // What the sign above this road says: the first destination on it before the next fork.
  Sign signOf(Half h) const {
    Sign s; double walked = 0; auto const& first = r.attr(h); s.motorway = first.cls <= MotorwayLink; bool trunk = first.cls == Trunk || first.cls == TrunkLink;
    for (int n = 0; n < 40 && walked < 1500; ++n) {
      auto const& a = r.attr(h); int d = h & 1;
      if (s.to.empty()) { s.to = text(a.dest[d]); if (s.to.empty() && a.destLanes[d]) { SV l = r.str(a.destLanes[d]); for (char c : l) s.to += c == '|' ? ';' : c; } }
      if (s.ref.empty()) s.ref = text(a.destRef[d]);
      if (a.cls <= MotorwayLink) s.motorway = s.motorway || a.cls == Motorway; trunk = trunk || a.cls == Trunk;
      if (!s.to.empty() || (!isLink(a.cls) && n)) break;
      walked += r.length(h); Half nxt = 0; int c = 0; for (Half o : r.out(r.head(h))) if (o != (h ^ 1) && (way(o) && drivable(r, o))) { nxt = o; ++c; }
      if (c != 1) break; h = nxt;
    }
    if (s.ref.empty() && first.ref) s.ref = text(first.ref);
    // "a;b;a" -> "a;b"
    std::string out; std::vector<std::string> seen; size_t b = 0;
    while (b <= s.to.size()) { size_t e = std::min(s.to.find(';', b), s.to.size()); std::string x = s.to.substr(b, e - b); while (!x.empty() && x[0] == ' ') x.erase(0, 1); if (!x.empty() && std::find(seen.begin(), seen.end(), x) == seen.end()) { out += (out.empty() ? "" : ";") + x; seen.push_back(x); } b = e + 1; }
    s.to = out; s.trunk = trunk && !s.motorway; return s;
  }
  void describe(Maneuver& m, Half b) const { auto const& a = r.attr(b); m.name = text(a.name); m.ref = text(a.ref); }

  static uint16_t wanted(Turn t) {
    switch (t) {
      case Turn::Straight: return AThrough; case Turn::SlightLeft: case Turn::KeepLeft: case Turn::ExitLeft: return ASlightLeft | ALeft; case Turn::Left: return ALeft | ASlightLeft;
      case Turn::SharpLeft: return ASharpLeft | ALeft; case Turn::SlightRight: case Turn::KeepRight: case Turn::ExitRight: return ASlightRight | ARight; case Turn::Right: return ARight | ASlightRight;
      case Turn::SharpRight: return ASharpRight | ARight; case Turn::UTurn: return AReverse | ALeft; default: return 0;
    }
  }
  static bool mark(std::vector<Lane>& l, Turn t) {
    uint16_t w = wanted(t); bool any = false, all = true;
    for (auto& x : l) { uint16_t a = x.arrows ? x.arrows : uint16_t(AThrough); x.use = a & w; any |= x.use; all &= x.use; }
    if (!any && (t == Turn::KeepLeft || t == Turn::KeepRight || t == Turn::SlightLeft || t == Turn::SlightRight)) for (auto& x : l) { x.use = !x.arrows || (x.arrows & AThrough); any |= x.use; all &= x.use; }
    return any && !(all && l.size() == 1);
  }
  // Lanes on the road before junction i, and where they begin to differ (the start of an exit lane).
  void lanes(size_t i, double at, Turn t, std::vector<Lane>& out, double* laneStart, bool* guessed, Half other) const {
    Half a = p[i - 1].half; auto const& x = r.attr(a); out = parseLanes(r.str(x.turn[a & 1]));
    if (!out.empty() && mark(out, t)) {
      if (laneStart) {
        uint16_t const w = wanted(t); double s = at;
        for (size_t k = i; k-- > 0 && at - s < 2500;) {
          auto l = parseLanes(r.str(r.attr(p[k].half).turn[p[k].half & 1])); bool own = false, through = false;
          for (auto& z : l) { own |= (z.arrows & w) != 0; through |= !(z.arrows & w); }
          if (!own || !through) break;
          s -= r.length(p[k].half) * (p[k].to - p[k].from);
        }
        *laneStart = s;
      }
      return;
    }
    out.clear(); if (!fast(x.cls) || !other) return;
    // Nothing tagged: work it out from the number of lanes before and after a motorway fork.
    int n = x.lanes[a & 1]; Half b = p[i].half; int nb = std::max<int>(1, r.attr(b).lanes[b & 1]), no = std::max<int>(1, r.attr(other).lanes[other & 1]); if (n < 2 || n > 8) return;
    bool const right = angle(r, a, b) > angle(r, a, other); if (nb + no < n) return; int own = nb, share = nb + no - n;  // share: lanes leading both ways
    if (no >= n && isLink(r.attr(b).cls)) own = 1; if (nb >= n && isLink(r.attr(other).cls)) own = n;
    own = std::min(own, n); out.resize(size_t(n));
    for (int k = 0; k < n; ++k) {
      bool mine = right ? k >= n - own : k < own; bool both = share > 0 && (right ? k == n - own : k == own - 1); if (nb >= n) both = right ? k == 0 : k == n - 1;
      uint16_t me = isLink(r.attr(b).cls) || !isLink(r.attr(other).cls) ? uint16_t(right ? ASlightRight : ASlightLeft) : uint16_t(AThrough), oth = isLink(r.attr(other).cls) || !isLink(r.attr(b).cls) ? uint16_t(right ? ASlightLeft : ASlightRight) : uint16_t(AThrough);
      out[size_t(k)] = {uint16_t((mine ? me : 0) | (!mine || both ? oth : 0)), mine};
    }
    *guessed = true;
  }

  void step(size_t i, double at) {
    Half const a = p[i - 1].half, b = p[i].half; uint32_t const v = r.head(a); if (v != r.tail(b)) return;  // a stop on the way
    auto const &x = r.attr(a), &y = r.attr(b); int const d = angle(r, a, b);
    if ((a ^ b) == 1) { Maneuver m{Turn::UTurn, at, at}; m.angle = 180; describe(m, b); g.turns.push_back(m); return; }
    if ((y.cls == Ferry || y.cls == CarTrain) && x.cls != y.cls) { Maneuver m{y.cls == Ferry ? Turn::Ferry : Turn::CarTrain, at, at}; describe(m, b); g.turns.push_back(m); return; }
    if (y.flags & Roundabout) { if (!(x.flags & Roundabout)) roundabout(i, at); return; }
    if (x.flags & Roundabout) return;
    // The other ways one could take here.
    std::vector<Half> alt; bool const small = y.cls >= Service || (y.flags & Restricted);
    for (Half o : r.out(v)) if (o != b && o != (a ^ 1) && way(o) && ((way(o) && drivable(r, o)) || (small && !r.banned(a, o)))) alt.push_back(o);
    if (fast(x.cls)) { fork(i, at, alt); return; }
    if (fast(y.cls) && !isLink(x.cls) && alt.empty()) return;
    Maneuver m{byAngle(d), at, at}; m.angle = d; describe(m, b);
    if (isLink(y.cls) && !isLink(x.cls)) {  // slip road: what counts is the direction after it
      double len = 0; size_t k = i; while (k + 1 < p.size() && isLink(r.attr(p[k].half).cls)) len += r.length(p[k++].half);
      auto const& end = r.attr(p[k].half);
      if (fast(end.cls) || end.cls == MotorwayLink || y.cls <= TrunkLink) m.sign = signOf(b);
      else if (len < 260) { int t = int8_t(uint8_t(r.leaving(p[k].half) - r.arriving(a))) * 45 / 32; if (d * t > 0 || std::abs(t) < 25) { if (std::abs(t) > std::abs(d)) { m.angle = t; m.turn = byAngle(t); } } describe(m, p[k].half); }
      if (m.sign.to.empty()) m.sign = signOf(b);
      if (m.turn == Turn::Straight && !alt.empty()) m.turn = d >= 0 ? Turn::SlightRight : Turn::SlightLeft;
    } else if (isLink(x.cls) && !isLink(y.cls) && std::abs(d) < 50) {
      bool cross = false; for (Half o : alt) cross |= std::abs(angle(r, a, o)) > 60; if (!cross || std::abs(d) < 25) return;  // end of a slip road
    } else {
      int const ad = std::abs(d); bool rival = false, straighter = false; int nearest = 180;
      for (Half o : alt) { int q = angle(r, a, o), aq = std::abs(q); nearest = std::min(nearest, aq); auto c = r.attr(o).cls; rival |= aq < 45 && std::abs(q - d) < 55 && c <= y.cls + 1; straighter |= aq + 12 < ad && c <= y.cls + 3; }
      bool const same = (y.name && y.name == x.name) || (y.ref && y.ref == x.ref) || (y.cls == x.cls && !y.name && !x.name);
      if (ad < 30) {
        if (!(rival && (!same || straighter))) { hint(i, at, alt); return; }
        bool right = true; for (Half o : alt) if (int q = angle(r, a, o); std::abs(q) < 45 && q > d) right = false;
        m.turn = right ? Turn::KeepRight : Turn::KeepLeft;
      } else if (alt.empty() || (same && !straighter && ad < 65 && !(rival && nearest < ad))) return;
      m.needed = straighter; if (y.destRef[b & 1] || y.dest[b & 1]) m.sign = signOf(b);
    }
    lanes(i, at, m.turn, m.lanes, nullptr, &m.lanesGuessed, 0); g.turns.push_back(m);
  }

  void fork(size_t i, double at, std::vector<Half> const& alt) {
    Half const a = p[i - 1].half, b = p[i].half; auto const &x = r.attr(a), &y = r.attr(b); int const d = angle(r, a, b);
    if (isLink(x.cls) && y.cls <= Trunk && !isLink(y.cls)) { Maneuver m{Turn::Merge, at, at}; m.angle = d; describe(m, b); m.sign = signOf(b); g.turns.push_back(m); return; }
    if (alt.empty()) return;
    Half other = alt[0]; for (Half o : alt) if (r.attr(o).cls < r.attr(other).cls) other = o;
    int const od = angle(r, a, other); auto const& o = r.attr(other);
    bool const crossing = !fast(y.cls) && (std::abs(d) > 40 || std::abs(od) > 60);
    if (crossing || (!fast(y.cls) && !fast(o.cls))) {  // the ramp meets an ordinary road
      Maneuver m{byAngle(d), at, at}; m.angle = d; describe(m, b); if (m.turn == Turn::Straight && std::abs(od) > 35) { hint(i, at, alt); return; } if (m.turn == Turn::Straight) m.turn = d > od ? Turn::KeepRight : Turn::KeepLeft;
      m.sign = signOf(b); lanes(i, at, m.turn, m.lanes, nullptr, &m.lanesGuessed, 0); g.turns.push_back(m); return;
    }
    if (isLink(o.cls) && !isLink(y.cls) && !isLink(x.cls)) { hint(i, at, alt); return; }  // stay on the motorway
    if (o.cls >= Service || (std::abs(od) > 70 && std::abs(d) < 30)) return;
    bool const right = d > od || (d == od && isLink(y.cls)); bool leaves = isLink(y.cls) && !isLink(x.cls);
    if (leaves) { size_t k = i; while (k + 1 < p.size() && fast(r.attr(p[k].half).cls) && isLink(r.attr(p[k].half).cls)) ++k; auto end = r.attr(p[k].half).cls; leaves = !(end == Motorway || (end == Trunk && x.cls == Trunk)); }
    Maneuver m{leaves ? (right ? Turn::ExitRight : Turn::ExitLeft) : (right ? Turn::KeepRight : Turn::KeepLeft), at, at}; m.angle = d; describe(m, b); m.sign = signOf(b); m.other = signOf(other);
    if (uint32_t info = r.nodes[r.head(a)].info & 0x7fffffff) { std::string s = text(info); size_t c = s.find('\x1f'); m.exitRef = s.substr(0, c); if (c != std::string::npos) m.exitName = s.substr(c + 1); }
    lanes(i, at, m.turn, m.lanes, isLink(x.cls) ? nullptr : &m.laneStart, &m.lanesGuessed, other); g.turns.push_back(m);
  }

  void hint(size_t i, double at, std::vector<Half> const& alt) {
    LaneHint h{at, {}, {}, {}, {}, {}}; bool guess = false; Half other = 0; for (Half o : alt) if (fast(r.attr(o).cls)) other = o;
    lanes(i, at, Turn::Straight, h.lanes, nullptr, &guess, other); if (h.lanes.size() < 2) return;
    bool all = true; for (auto const& l : h.lanes) all &= l.use; if (all && !other) return;
    if (other) { h.through = signOf(p[i].half); h.exit = signOf(other); if (uint32_t n = r.nodes[r.head(p[i - 1].half)].info & 0x7fffffff) { std::string s = text(n); size_t c = s.find('\x1f'); h.exitRef = s.substr(0, c); if (c != std::string::npos) h.exitName = s.substr(c + 1); } }
    g.hints.push_back(std::move(h));
  }

  void roundabout(size_t i, double at) {
    Maneuver m{Turn::Roundabout, at, at}; size_t k = i; int n = 0; Half const in = p[i - 1].half;
    for (; k < p.size() && (r.attr(p[k].half).flags & Roundabout); ++k) {
      for (Half o : r.out(r.head(p[k].half))) if (!(r.attr(o).flags & Roundabout) && o != (p[k].half ^ 1) && way(o) && ((k + 1 < p.size() && o == p[k + 1].half) || ((way(o) && drivable(r, o)) && r.attr(o).cls <= Service))) { ++n; break; }
    }
    m.exit = std::max(1, n); if (k < p.size()) { describe(m, p[k].half); m.angle = int8_t(uint8_t(r.leaving(p[k].half) - r.arriving(in))) * 45 / 32; m.sign = signOf(p[k].half); if (m.sign.to.empty()) m.sign = {}; }
    m.lanes = parseLanes(r.str(r.attr(in).turn[in & 1])); if (!m.lanes.empty() && !mark(m.lanes, byAngle(m.angle))) m.lanes.clear();
    g.turns.push_back(m);
  }
};
void quote(std::string& o, SV s) {
  o += '"';
  for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (uint8_t(c) < 0x20) o += ' '; else o += c; }
  o += '"';
}
std::string num(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
void lanesJson(std::string& o, std::vector<Lane> const& l) { o += '['; for (size_t i = 0; i < l.size(); ++i) { if (i) o += ','; o += std::to_string(l[i].use ? int(l[i].arrows) + 4096 : int(l[i].arrows)); } o += ']'; }
void signJson(std::string& o, char const* k, Sign const& s) { if (s.to.empty() && s.ref.empty()) return; o += ",\""; o += k; o += "\":{\"to\":"; quote(o, s.to); o += ",\"ref\":"; quote(o, s.ref); o += s.motorway ? ",\"mw\":1}" : s.trunk ? ",\"mw\":2}" : ",\"mw\":0}"; }
}  // namespace

Guide::Guide(Roads const& r, RouteResult const& q, std::vector<double> const& st) : Guide(std::array<Roads const*, 1>{&r}, q, st) {}
Guide::Guide(std::span<Roads const* const> layers, RouteResult const& q, std::vector<double> const& st, std::vector<uint8_t> const& quiet, Mode way) : stops(st), mode(way) {
  std::vector<double> start; double at = 0, t = 0; std::vector<Pt> s;
  for (auto const& p : q.parts) {
    Roads const& r = *layers[p.layer]; start.push_back(at); double const len = r.length(p.half) * (p.to - p.from); s.clear(); r.shape(p.half, s);
    if (p.from > 0 || p.to < 1) {  // first and last road are driven only in part
      double full = 0; for (size_t i = 1; i < s.size(); ++i) full += std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y);
      std::vector<Pt> c; double a = full * p.from, b = full * p.to, w = 0;
      for (size_t i = 1; i < s.size(); ++i) { double l = std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y); auto pos = [&](double x) { double k = l > 0 ? (x - w) / l : 0; return Pt{int32_t(std::lround(s[i - 1].x + k * (double(s[i].x) - s[i - 1].x))), int32_t(std::lround(s[i - 1].y + k * (double(s[i].y) - s[i - 1].y)))}; };
        if (c.empty() && w + l >= a) c.push_back(pos(a)); if (!c.empty() && w + l >= b) { c.push_back(pos(b)); break; } if (!c.empty()) c.push_back(s[i]); w += l; }
      if (c.size() >= 2) s = c;
    }
    double full = 0; for (size_t i = 1; i < s.size(); ++i) full += std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y);
    double w = 0; auto const& a = r.attr(p.half); Stretch z{at, a.cls, a.speed[p.half & 1], a.flags, r.str(a.name), r.str(a.ref), a.cls == Ferry || a.cls == CarTrain ? SV() : r.str(a.minutes), uint8_t(p.half & 1)};
    if (stretches.empty() || std::tie(stretches.back().cls, stretches.back().limit, stretches.back().flags, stretches.back().name, stretches.back().ref, stretches.back().hours, stretches.back().direction) != std::tie(z.cls, z.limit, z.flags, z.name, z.ref, z.hours, z.hours.empty() ? stretches.back().direction : z.direction)) stretches.push_back(z);
    for (size_t i = pts.empty() ? 0 : 1; i < s.size(); ++i) { if (i) w += std::hypot(double(s[i].x) - s[i - 1].x, double(s[i].y) - s[i - 1].y); double k = full > 0 ? w / full : 1; pts.push_back(s[i]); dist.push_back(at + len * k); time.push_back(t + p.seconds * k); }
    at += len; t += p.seconds;
  }
  // Piece by piece, each with its own network. They meet in the middle of a road, so no junction is lost.
  for (size_t i = 0, e; i < q.parts.size(); i = e) {
    for (e = i + 1; e < q.parts.size() && q.parts[e].layer == q.parts[i].layer;) ++e;
    std::vector<RoutePart> const piece(q.parts.begin() + long(i), q.parts.begin() + long(e)); std::vector<double> const from(start.begin() + long(i), start.begin() + long(e)); Builder b(*layers[q.parts[i].layer], piece, *this); size_t const had = turns.size(); b.run(from); if (mode != Mode::Car) b.byEar(from, had); else b.byCar(from, had);
  }
  for (size_t i = 0; i < stops.size(); ++i) if (i >= quiet.size() || !quiet[i]) turns.push_back({Turn::Arrive, stops[i], stops[i]});
  if (stops.empty() || stops.back() < at - 1) { turns.push_back({Turn::Arrive, at, at}); stops.push_back(at); }
  std::stable_sort(turns.begin(), turns.end(), [](auto& a, auto& b) { return a.at < b.at; });
}
bool Guide::covered(double at) const {
  double from = -1e9, to = -1e9; auto inside = [&] { return to - from >= 250 && at >= from && at < to; };
  for (size_t i = 0; i < stretches.size(); ++i) {
    if (!(stretches[i].flags & Tunnel)) continue;
    if (stretches[i].from - to > 120) { if (inside()) return true; from = stretches[i].from; }  // short gaps do not make it light again
    to = i + 1 < stretches.size() ? stretches[i + 1].from : metres();
  }
  return inside();
}
Stretch const& Guide::stretch(double at) const { auto i = std::upper_bound(stretches.begin(), stretches.end(), at, [](double v, Stretch const& s) { return v < s.from; }); return i == stretches.begin() ? stretches.front() : *(i - 1); }
Pt Guide::pointAt(double at, double* br) const {
  size_t i = size_t(std::lower_bound(dist.begin(), dist.end(), at) - dist.begin()); i = std::clamp<size_t>(i, 1, dist.size() - 1); while (i + 1 < dist.size() && pts[i] == pts[i - 1]) ++i;
  double l = dist[i] - dist[i - 1], k = l > 0 ? std::clamp((at - dist[i - 1]) / l, 0.0, 1.0) : 0, dx = double(pts[i].x) - pts[i - 1].x, dy = double(pts[i].y) - pts[i - 1].y;
  if (br) { *br = std::atan2(dx, -dy) * 57.29578; if (*br < 0) *br += 360; }
  return {int32_t(std::lround(pts[i - 1].x + dx * k)), int32_t(std::lround(pts[i - 1].y + dy * k))};
}
double Guide::timeAt(double at) const { size_t i = size_t(std::lower_bound(dist.begin(), dist.end(), at) - dist.begin()); i = std::clamp<size_t>(i, 1, dist.size() - 1); double l = dist[i] - dist[i - 1], k = l > 0 ? std::clamp((at - dist[i - 1]) / l, 0.0, 1.0) : 1; return time[i - 1] + (time[i] - time[i - 1]) * k; }
std::string Guide::json() const {
  std::string o = "{\"m\":" + num(metres()) + ",\"s\":" + num(seconds()) + ",\"turns\":["; bool f = true;
  for (auto const& m : turns) {
    if (!f) o += ',';
    f = false; o += "{\"t\":\""; o += kTurnNames[size_t(m.turn)]; o += "\",\"at\":" + num(m.at) + ",\"lane\":" + num(m.laneStart) + ",\"exit\":" + std::to_string(m.exit) + ",\"angle\":" + std::to_string(m.angle) + ",\"way\":"; quote(o, m.way); o += ",\"name\":"; quote(o, m.name); o += ",\"ref\":"; quote(o, m.ref);
    o += ",\"nr\":"; quote(o, m.exitRef); o += ",\"junction\":"; quote(o, m.exitName); o += ",\"lanes\":"; lanesJson(o, m.lanes); signJson(o, "sign", m.sign); signJson(o, "other", m.other); o += '}';
  }
  o += "],\"hints\":["; f = true;
  for (auto const& h : hints) { if (!f) o += ','; f = false; o += "{\"at\":" + num(h.at) + ",\"nr\":"; quote(o, h.exitRef); o += ",\"junction\":"; quote(o, h.exitName); o += ",\"lanes\":"; lanesJson(o, h.lanes); signJson(o, "sign", h.through); signJson(o, "other", h.exit); o += '}'; }
  return o + "]}";
}

// ---- following the position ----
Navigator::Hit Navigator::nearest(Pt p, double from, double to, double bearing) const {
  auto const& D = m_g.dist; size_t i = size_t(std::upper_bound(D.begin(), D.end(), std::max(0.0, from)) - D.begin()); i = std::max<size_t>(i, 1); Hit best{0, 1e18, 0}; double bestScore = 1e18; double const mpu = metresPerUnit(p.y);
  for (; i < D.size() && D[i - 1] <= to; ++i) {
    double ax = m_g.pts[i - 1].x, ay = m_g.pts[i - 1].y, dx = m_g.pts[i].x - ax, dy = m_g.pts[i].y - ay, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / l, 0.0, 1.0) : 0;
    double d = std::hypot(p.x - ax - t * dx, p.y - ay - t * dy) * mpu, at = D[i - 1] + (D[i] - D[i - 1]) * t, h = 0;
    if (bearing >= 0 && l > 0) h = std::abs(std::remainder(std::atan2(dx, -dy) * 57.29578 - bearing, 360));
    double const jump = std::abs(at - m_since), sure = 1 / (1 + m_blind * .02); double score = d + h * .25 + jump * .02 + std::max(0.0, jump - 20) * .1 * sure; if (score < bestScore) { bestScore = score; best = {at, d, h}; }
  }
  return best;
}
// Usual speed at this place, m/s.
double Navigator::expected(double at) const { double a = std::max(0.0, at - 60), b = std::min(m_g.metres(), at + 60), t = m_g.timeAt(b) - m_g.timeAt(a); return t > .1 ? std::clamp((b - a) / t, m_g.mode == Mode::Car ? 3.0 : 1.0, 45.0) : 14; }
State Navigator::update(Fix const& f) {
  Pt p = project(f.lat, f.lon); double const dt = m_time < 0 ? 1 : std::clamp(f.time - m_time, 0.0, 30.0); double const acc = std::clamp(f.accuracy, 0.0, 100.0);
  double v = f.speed; if (v < 0 && m_fixTime >= 0 && f.time - m_fixTime > .5 && f.time - m_fixTime < 5) v = std::hypot(double(p.x) - m_last.x, double(p.y) - m_last.y) * metresPerUnit(p.y) / (f.time - m_fixTime);
  if (v < 0 || v > 90) v = m_speed;
  double const sure = m_g.mode == Mode::Car ? 2.5 : m_g.mode == Mode::Bike ? 1.5 : .9, wrong = m_g.mode == Mode::Car ? 4 : sure;  // from which speed the direction of the receiver holds, and from which it can be a wrong one
  if (v > sure) m_bearing = f.bearing; else if (v > sure * .4) m_bearing = -1;
  double const br = m_bearing;  // a standing car still points where it did
  m_since = m_started ? m_at + v * dt : 0;  // where we should be by now
  // The window reaches ahead as far as one can have driven; after a gap (tunnel) it is wider.
  double const back = 60 + m_blind * .5;
  Hit h = nearest(p, m_started ? m_at - back : 0, m_started ? m_since + 150 + acc * 2 + m_blind * .8 : std::min(3000.0, m_g.metres()), br);
  bool wide = m_blind > 0;
  if ((h.d > 45 + acc || (br >= 0 && h.heading > 100 && v > wrong)) && m_started) { Hit w = nearest(p, m_at - 5000, m_at + 8000, br); if (w.d < 20 + acc * .5 && w.heading < 45) { h = w; wide = true; } }  // lost and found again elsewhere on the route
  if (m_blind > 100) m_exit = f.time;  // the first positions after a tunnel are often far off
  double const settle = m_exit >= 0 ? std::clamp(1 - (f.time - m_exit) / 25, 0., 1.) * 40 : 0;
  if (m_first < 0) m_first = f.time; bool const turning = m_g.mode != Mode::Car && !m_g.turns.empty() && m_g.turns[0].turn == Turn::UTurn && m_at < 15 && f.time - m_first < 12;  // was just told to turn round
  bool leaving = false; if (br >= 0 && h.d > 5) { Pt const u = m_g.pointAt(h.at); double const x = double(p.x) - u.x, y = double(u.y) - p.y, l = std::hypot(x, y); leaving = l > 0 && (x * std::sin(br / 57.29578) + y * std::cos(br / 57.29578)) / l > .75; }  // straight away from the closest point: past a corner
  bool const away = br >= 0 && v > wrong && (h.heading > 50 || leaving) && !turning && m_blind == 0 && settle == 0 && h.d > (m_g.mode == Mode::Car ? 16 : m_g.mode == Mode::Bike ? 11 : 9) + acc * .8;  // not far yet, but going somewhere else
  bool const bad = away || h.d > 28 + acc * 1.2 + settle || (br >= 0 && h.heading > 100 && v > wrong && !turning);
  m_off = bad ? m_off + (h.d > 120 + acc ? 2 : 1) : 0;
  m_speed = v; m_last = p; m_fixTime = m_time = f.time; m_est = false; m_started = true;
  if (!bad) {
    if (wide && h.at < m_at - 60) while (m_next > 0 && m_g.turns[size_t(m_next) - 1].at > h.at + 3) m_said[size_t(--m_next)] = -1;
    m_at = wide ? h.at : std::max(h.at, m_at - (v < 1 ? 0 : 30)); m_blind = 0;
    m_pace = m_pace * .97 + .03 * std::clamp(v / expected(m_at), .5, 1.4);
  }
  State s = make(f.time); s.offRoute = m_off >= 3;
  if (bad) { s.p = p; if (br >= 0) s.bearing = br; }
  return s;
}
State Navigator::tick(double time) {
  if (m_started && m_time >= 0 && m_off == 0) {
    double const dt = std::clamp(time - m_time, 0.0, 5.0);
    if (m_speed > 2.5 && time - m_fixTime < 1200) {
      // Keep the last speed at first, then drive like before relative to what is usual on each stretch.
      double guess = std::clamp(expected(m_at) * m_pace, m_speed * .5, m_speed * 1.6); auto const& s = m_g.stretch(m_at);
      if (s.limit >= 30 && s.limit < 200 && m_speed > s.limit / 3.6 * .6) guess = std::clamp(guess, s.limit / 3.6 * .88, s.limit / 3.6 * .98);  // free road: people drive near the limit
      double const w = std::clamp((time - m_fixTime) / 15, 0.0, 1.0), v = m_speed * (1 - w) + guess * w;
      double const step = std::min(v * dt, m_g.metres() - m_at); m_at += step; m_blind += step; m_est = true;
    }
  }
  m_time = time; return make(time);
}
std::atomic<bool> Navigator::miles{false};
std::string Navigator::wordsAt(Maneuver const& m, double d, int level) const {
  if (m_g.mode != Mode::Car) return m.way;
  if (level < 2 || d > 140) return m.way.starts_with("fork") ? m.way : "";  // from far away the distance says enough
  int before = 0, blur = 0, after = 0, lights = 0, early = 0; double close = 1e9;
  for (auto const& s : m.sides) { bool const between = s.back > 7 && s.back < d - 4; if (s.kind == 2) { (s.back < 35 ? lights : early) += s.back > -5 && s.back < d - 2; continue; } if (between) { ++(s.kind ? blur : before); if (!s.kind) close = std::min(close, s.back); } else if ((s.back < -7 || (s.back >= d - 4 && s.back < d + 30)) && !s.kind) ++after; }  // also one that was just passed
  for (auto const& s : m.sides) if (s.kind == 2 && s.back > close - 12 && s.back < 35) lights = 0;  // these may belong to the street before
  if (!before && !blur && !after) return m.way;
  if (lights && !early) return "lights+" + m.way;
  if (m.end) return "end+" + m.way;
  if ((blur && !before) || before > 2 || std::abs(m.angle) < 40) return m.way;
  return std::to_string(before + 1) + (m.angle < 0 ? "_left_street" : "_right_street");
}
State Navigator::make(double) {
  State s; s.at = m_at; s.p = m_g.pointAt(m_at, &s.bearing); s.estimated = m_est; s.road = m_g.stretch(m_at); s.covered = m_g.covered(m_at); s.left = m_g.metres() - m_at; s.seconds = m_g.seconds() - m_g.timeAt(m_at); s.arrived = s.left < (m_g.mode == Mode::Foot ? 12 : 25);
  if (m_g.mode != Mode::Car && s.left < 45 && m_started && !m_est && std::hypot(double(m_last.x) - m_g.pts.back().x, double(m_last.y) - m_g.pts.back().y) * metresPerUnit(m_last.y) < 18) s.arrived = true;  // beside it, maybe on the other side of the street
  for (double x : m_g.stops) s.stopsLeft += x > m_at + 25;
  while (m_next < int(m_g.turns.size()) && m_g.turns[size_t(m_next)].at <= m_at + 3) {  // never announce a passed turn again
    auto const& m = m_g.turns[size_t(m_next)]; int& said = m_said[size_t(m_next)];
    if (m_g.mode != Mode::Car && (said >= 1 || m_fresh) && said < 3 && m.turn != Turn::Arrive && m_at - m.at < 8 && s.say.empty()) { said = 3; s.say.push_back({m_next, 0, -1}); m_log.push_back({m_g.pointAt(m.at), m.turn, 0, m_time}); }  // the position jumped over the place where it had to be said
    ++m_next;
  }
  auto it = m_g.turns.begin() + m_next;
  if (it != m_g.turns.end()) {
    s.next = int(it - m_g.turns.begin()); s.inLane = it->laneStart < it->at && m_at >= it->laneStart; s.toNext = (s.inLane ? it->at : it->laneStart) - m_at;
    // Announcements. Each turn: early, middle, close, now. Distances are ones people say.
    bool const quick = fast(s.road.cls) && m_speed > 17; double const d = s.inLane ? std::min(s.toNext, m_speed * 4) : s.toNext; int& said = m_said[size_t(s.next)];
    double const now = std::max(28.0, m_speed * (quick ? 5 : 4)); double lim[4] = {quick ? 2000. : m_speed > 17 ? 1000. : 0, quick ? 1000. : m_speed > 17 ? 400. : 300, quick ? 400. : 100, now};
    bool const mi = miles; if (mi) { lim[0] = quick ? 1640 : m_speed > 17 ? 820 : 0; lim[1] = quick ? 820 : m_speed > 17 ? 370 : 280; lim[2] = quick ? 370 : 95; }
    if (m_g.mode != Mode::Car) { bool const bike = m_g.mode == Mode::Bike; lim[0] = 0; lim[1] = bike ? 200 : 0; lim[2] = bike ? 80 : 50; lim[3] = bike ? std::max(18.0, m_speed * 4) : 12; }
    if (m_g.mode != Mode::Car && !it->way.empty()) lim[3] += m_speed * .7;  // a longer sentence
    if (m_g.mode != Mode::Car && it->alone < lim[3] + 8) lim[3] = std::max(it->alone - 4, m_g.mode == Mode::Bike ? 11. : 9.);  // a street before it where one would turn by mistake: speak behind it
    if (it->turn == Turn::Merge) lim[0] = lim[1] = lim[2] = 0; if (it->turn == Turn::Merge) lim[3] = 0;
    int level = -1; for (int k = 0; k < 4; ++k) if (lim[k] > 0 && d <= lim[k] && said < k) level = k;
    if (m_g.mode != Mode::Car && level == 1 && d - lim[2] < m_speed * 6) level = 2;  // the next sentence would follow at once
    if (level >= 2 && m_g.mode == Mode::Car && !quick) for (auto const& x : it->sides) if (x.kind == 0 && x.back > 7 && x.back < d + 3 && x.back > d - 12 && x.back - 5 > std::max(20., m_speed * 2.3)) { level = -1; break; }  // right at another street: speak when it is behind the car
    if (m_g.mode == Mode::Car && level >= 0 && level < 2 && lim[level + 1] > 0 && d - lim[level + 1] < m_speed * 5) ++level;  // the same here: two sentences in a row say the same
    if (level >= 0 && level < 3 && m_next > 0 && d > 60) { auto const& gone = m_g.turns[size_t(m_next) - 1]; if (gone.turn != Turn::Arrive && m_at < gone.at + (m_g.mode == Mode::Car ? 25 : 14)) level = -1; }  // first see whether the last turn was taken
    if (level >= 0) {
      Spoken y{s.next, 0, -1}; said = level;
      if (level < 3) { static constexpr int say[] = {50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000, 1500, 2000, 2500}, yards[] = {46, 91, 183, 274, 366, 805, 1207, 1609, 2414, 3219}; double b = 1e9; for (int q : mi ? std::span<int const>(yards) : std::span<int const>(say)) if (std::abs(q - d) < b) { b = std::abs(q - d); y.metres = q; } }
      auto n = it + 1; while (n != m_g.turns.end() && n->turn == Turn::Merge) ++n;
      if (n != m_g.turns.end() && level >= 2 && n->at - it->at < (m_g.mode == Mode::Car ? std::max(120.0, m_speed * 9) : m_g.mode == Mode::Bike ? 45 : 25)) y.then = int(n - m_g.turns.begin());
      if (level == 2 && d < (m_g.mode == Mode::Car ? now : lim[3]) * 1.5 && (m_g.mode == Mode::Car || it->alone > d)) { said = 3; y.metres = 0; }  // too close for two sentences
      y.way = wordsAt(*it, d, level);
      if (y.then >= 0) m_said[size_t(y.then)] = std::max(m_said[size_t(y.then)], 2);  // its next word is the one that counts
      Pt const where = m_g.pointAt(it->at); bool old = false;
      for (auto const& x : m_log) old |= it->turn == Turn::UTurn && x.turn == it->turn ? m_time - x.time < 20 : x.turn == it->turn && m_time - x.time < (y.metres ? 40 : 10) && y.metres >= x.metres && std::hypot(double(x.p.x) - where.x, double(x.p.y) - where.y) * metresPerUnit(where.y) < 25;  // a new route, but the same turn
      if (!old || m_g.mode == Mode::Car) { s.say.push_back(y); m_log.push_back({where, it->turn, y.metres, m_time}); if (m_log.size() > 12) m_log.erase(m_log.begin()); }
    }
  }
  if (m_fresh && m_started && !m_est && m_off == 0) {  // a new route and nothing to say yet: silence would leave them in doubt
    m_fresh = false; bool told = !s.say.empty(); for (auto const& x : m_log) told |= m_time - x.time < (x.turn == Turn::Straight ? 25 : x.metres ? 0 : 5);
    if (!told && s.next == 0 && s.toNext > (m_g.mode == Mode::Car ? 60 : 25)) { s.say.push_back({-1, 0, -1, "straight"}); m_log.push_back({m_last, Turn::Straight, 0, m_time}); }
  }
  auto h = std::find_if(m_g.hints.begin(), m_g.hints.end(), [&](LaneHint const& x) { return x.at > m_at + 3; });
  if (h != m_g.hints.end() && h->at - m_at < (fast(s.road.cls) ? 1000 : 250) && (s.next < 0 || h->at < m_g.turns[size_t(s.next)].at)) { s.hint = int(h - m_g.hints.begin()); s.toHint = h->at - m_at; }
  return s;
}
std::string Navigator::json(State const& s) {
  double la, lo; unproject(s.p, la, lo); char b[400];
  std::snprintf(b, sizeof b, "{\"lat\":%.6f,\"lon\":%.6f,\"brg\":%.0f,\"at\":%.1f,\"off\":%d,\"est\":%d,\"done\":%d,\"stops\":%d,\"next\":%d,\"to\":%.0f,\"inlane\":%d,\"hint\":%d,\"tohint\":%.0f,\"left\":%.0f,\"sec\":%.0f,\"limit\":%d,\"cls\":%d,\"tunnel\":%d,\"covered\":%d,\"name\":",
                la, lo, s.bearing, s.at, s.offRoute, s.estimated, s.arrived, s.stopsLeft, s.next, s.toNext, s.inLane, s.hint, s.toHint, s.left, s.seconds, s.road.limit, s.road.cls, (s.road.flags & Tunnel) != 0, s.covered);
  std::string o = b; quote(o, s.road.name); o += ",\"ref\":"; quote(o, s.road.ref); o += ",\"say\":["; bool f = true;
  for (auto const& y : s.say) { if (!f) o += ','; f = false; o += "[" + std::to_string(y.turn) + "," + std::to_string(y.metres) + "," + std::to_string(y.then) + ",\"" + y.way + "\"]"; }
  return o + "]}";
}
}  // namespace viaro
