#include "net.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_map>
namespace viaro {
namespace {
struct Key { RoadNode const *a, *b; uint32_t length, edge; auto tie() const { return std::tie(a->x, a->y, b->x, b->y, length); } };
struct Cells {  // the parts of the ground that a network has roads in
  std::vector<uint32_t> id; std::vector<size_t> at;
  explicit Cells(Roads const& r) { for (auto i = r.cells.begin(); i != r.cells.end();) { uint32_t const c = i->cell; id.push_back(c); at.push_back(size_t(i - r.cells.begin())); while (i != r.cells.end() && i->cell == c) ++i; } at.push_back(r.cells.size()); }
};
void keys(Roads const& r, Cells const& c, size_t k, std::vector<Key>& out) {
  out.clear(); for (size_t i = c.at[k]; i < c.at[k + 1]; ++i) { uint32_t const n = r.cells[i].edge; auto const& e = r.edges[n]; out.push_back({&r.nodes[e.from], &r.nodes[e.to], e.lengthCm, n}); }
  std::sort(out.begin(), out.end(), [](Key const& a, Key const& b) { return a.tie() < b.tie() || (a.tie() == b.tie() && a.edge < b.edge); });
}
struct Piece { Half half; std::vector<Pt> line; };  // a road in driving direction
uint64_t spot(Pt p) { return uint64_t(uint32_t(p.x)) << 32 | uint32_t(p.y); }
auto order(Link const& x) { return std::tuple(x.mine, x.layer, x.other, x.kind, x.go); }
}  // namespace

Net::Net(std::vector<Source> const& s) {
  std::vector<Cells> cells;
  for (auto const& x : s) {
    m_routers.push_back(std::make_unique<Router>(*x.roads)); m_routers.back()->overlay = x.overlay; m_layers.push_back({m_routers.back().get(), {}, {}}); if (s.size() > 1) cells.emplace_back(*x.roads);
  }
  std::vector<Key> ka, kb;
  auto join = [&](uint32_t a, Half h, uint32_t b, Half g, bool go, bool come, Link::Kind k, float part, uint32_t turn, Half via) { m_layers[a].links.push_back({h, g, uint16_t(b), go, come, k, part, turn, via, 0}); m_layers[b].links.push_back({g, h, uint16_t(a), come, go, k, part, turn, via, 0}); };
  for (uint32_t a = 0; a < s.size(); ++a) for (uint32_t b = a + 1; b < s.size(); ++b) {
    Roads const &ra = *s[a].roads, &rb = *s[b].roads; Cells const &ca = cells[a], &cb = cells[b]; Twins ab;
    for (size_t i = 0, j = 0; i < ca.id.size() && j < cb.id.size();) {
      if (ca.id[i] != cb.id[j]) { if (ca.id[i] < cb.id[j]) i = size_t(std::lower_bound(ca.id.begin() + long(i), ca.id.end(), cb.id[j]) - ca.id.begin()); else j = size_t(std::lower_bound(cb.id.begin() + long(j), cb.id.end(), ca.id[i]) - cb.id.begin()); continue; }
      keys(ra, ca, i++, ka); keys(rb, cb, j++, kb);
      for (size_t p = 0, q = 0; p < ka.size() && q < kb.size();) { if (ka[p].tie() == kb[q].tie()) ab.push_back({ka[p++].edge, kb[q++].edge}); else if (ka[p].tie() < kb[q].tie()) ++p; else ++q; }
    }
    // A road lies in several cells; every road has one partner at most.
    auto single = [](Twins& v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end(), [](auto& x, auto& y) { return x.first == y.first; }), v.end()); };
    auto turned = [](Twins const& v) { Twins o; o.reserve(v.size()); for (auto [x, y] : v) o.push_back({y, x}); return o; };
    single(ab); Twins ba = turned(ab); single(ba); ab = turned(ba); single(ab);
    // Changing over is only needed where the other file goes on with roads that this one does not have.
    auto more = [](Roads const& r, Twins const& own, Half h) { for (Half g : r.out(r.head(h))) { auto i = std::lower_bound(own.begin(), own.end(), std::pair{g >> 1, 0u}); if ((i == own.end() || i->first != g >> 1) && r.open(g)) return true; } return false; };
    for (auto [x, y] : ab) for (uint32_t d = 0; d < 2; ++d) {
      Half const h = x * 2 + d, g = y * 2 + d; if (!ra.open(h) || !rb.open(g)) continue; bool const there = more(rb, ba, g), here = more(ra, ab, h); if (!there && !here) continue;
      join(a, h, b, g, there, here, Link::Same, 1, 0, kNoHalf - 1);
    }
    // Roads that the two files cut differently, or that only one of them has.
    auto lone = [](Twins const& own, uint32_t e) { auto i = std::lower_bound(own.begin(), own.end(), std::pair{e, 0u}); return i == own.end() || i->first != e; };
    std::vector<Piece> pieces; std::vector<Pt> line; std::unordered_multimap<uint64_t, std::pair<uint32_t, uint32_t>> at;
    // From network l to m: where a road of l ends on a road that m alone knows in this form.
    auto seams = [&](uint32_t l, Roads const& rl, Cells const& cl, size_t i, Twins const& tl, uint32_t m, Roads const& rm, Cells const& cm, size_t j, Twins const& tm) {
      pieces.clear(); at.clear();
      for (size_t k = cm.at[j]; k < cm.at[j + 1]; ++k) if (uint32_t const e = rm.cells[k].edge; lone(tm, e)) for (Half h : {e * 2, e * 2 + 1}) if (rm.open(h)) { Piece p{h, {}}; rm.shape(h, p.line); for (uint32_t n = 0; n + 1 < p.line.size(); ++n) if (cellOf(p.line[n]) == cm.id[j]) at.insert({spot(p.line[n]), {uint32_t(pieces.size()), n}}); pieces.push_back(std::move(p)); }
      if (at.empty()) return;
      for (size_t k = cl.at[i]; k < cl.at[i + 1]; ++k) for (Half h : {rl.cells[k].edge * 2, rl.cells[k].edge * 2 + 1}) {
        if (!rl.open(h)) continue; uint32_t const v = rl.head(h); auto [u, e] = at.equal_range(spot({rl.nodes[v].x, rl.nodes[v].y})); if (u == e) continue;
        line.clear(); rl.shape(h, line); Pt const before = line[line.size() - 2];
        for (; u != e; ++u) {
          auto const& y = pieces[u->second.first]; uint32_t const n = u->second.second; if (y.line[n + 1] == before || (!n && !lone(tl, h >> 1))) continue;
          Half via = kNoHalf; for (Half g : rl.out(v)) if (g != (h ^ 1) && rl.open(g) && lone(tl, g >> 1)) { line.clear(); rl.shape(g, line); if (line[1] == y.line[n + 1]) { via = g; break; } }
          uint32_t const turn = via == kNoHalf ? 0 : m_routers[l]->turnCost(h, via); if (turn >= Router::kNever) continue;
          double all = 0, rest = 0; for (size_t q = 1; q < y.line.size(); ++q) { double const d = std::hypot(double(y.line[q].x) - y.line[q - 1].x, double(y.line[q].y) - y.line[q - 1].y); all += d; if (q > n) rest += d; }
          join(l, h, m, y.half, true, false, Link::Next, all > 0 ? float(rest / all) : 1.f, turn, via);
          if (via != kNoHalf) for (auto [x, z] : {std::pair{std::pair{l, via}, std::pair{m, y.half}}, std::pair{std::pair{m, y.half}, std::pair{l, via}}}) { auto [p, q] = m_shared.equal_range(x); if (std::none_of(p, q, [&](auto const& w) { return w.second == z; })) m_shared.insert({x, z}); }
        }
      }
    };
    for (size_t i = 0, j = 0; i < ca.id.size() && j < cb.id.size();) {
      if (ca.id[i] < cb.id[j]) { ++i; continue; } if (cb.id[j] < ca.id[i]) { ++j; continue; }
      seams(a, ra, ca, i, ab, b, rb, cb, j, ba); seams(b, rb, cb, j, ba, a, ra, ca, i, ab); ++i; ++j;
    }
    m_twins[{a, b}] = std::move(ab); m_twins[{b, a}] = std::move(ba);
  }
  for (size_t l = 0; l < s.size(); ++l) {
    auto& y = m_layers[l]; std::sort(y.links.begin(), y.links.end(), [](Link const& x, Link const& z) { return order(x) < order(z); });
    y.links.erase(std::unique(y.links.begin(), y.links.end(), [](Link const& x, Link const& z) { return order(x) == order(z); }), y.links.end());  // seen in several cells
    if (auto const* o = s[l].overlay; o && !o->empty()) { y.shut.assign(o->cells.size(), 0); for (auto const& x : y.links) { auto const& e = s[l].roads->edges[x.mine >> 1]; for (int k = 0; k < int(o->levels.size()); ++k) y.shut[o->cell(k, e.from)] = y.shut[o->cell(k, e.to)] = 1; } }
  }
  for (uint32_t l = 0; l < s.size(); ++l) for (auto& x : m_layers[l].links) {
    auto const& v = m_layers[x.layer].links; auto const want = std::tuple(x.other, uint16_t(l), x.mine, x.kind, x.come); auto i = std::lower_bound(v.begin(), v.end(), want, [](Link const& z, auto const& w) { return order(z) < w; });
    if (i == v.end() || order(*i) != want) throw Error("damaged road data"); x.back = uint32_t(i - v.begin());
  }
}
RouteResult Net::route(Pt a, Pt b, double heading, RouteOptions const& o, std::span<Extra const> extra, Area const* area, Going const* going) { return routeAcross(m_layers, a, b, heading, o, extra, settled, area, going); }
}  // namespace viaro
