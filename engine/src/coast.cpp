#include "coast.h"
#include <algorithm>
#include <map>
#include <unordered_map>
namespace viaro {
namespace {
uint64_t key(Pt p) { return uint64_t(uint32_t(p.x)) << 32 | uint32_t(p.y); }

// Way round the box, clockwise on the screen, from the upper left corner; -1 inside.
int64_t round(Pt p, Box const& b) {
  int64_t const w = int64_t(b.x1) - b.x0, h = int64_t(b.y1) - b.y0;
  if (p.y == b.y0) return p.x - b.x0;
  if (p.x == b.x1) return w + p.y - b.y0;
  if (p.y == b.y1) return w + h + b.x1 - p.x;
  if (p.x == b.x0) return 2 * w + h + b.y1 - p.y;
  return -1;
}

struct Shore { std::vector<Line> water, islands; bool sea = false, broken = false; std::vector<std::pair<int64_t, bool>> marks;  // bool: the line enters here
  bool seaAt(int64_t at) const { if (marks.empty()) return sea; for (auto [p, in] : marks) if (p >= at) return in; return marks[0].second; } };

Shore closeShore(std::vector<Line> parts, Box const& b) {
  Shore s; std::vector<Line> open;
  // pieces that were cut in the middle of the tile belong together
  parts = joinLines(std::move(parts)); double nearest = -1; 
  for (auto& l : parts) {
    if (l.size() < 2) continue;
    if (l.front() == l.back()) { double const a = ringArea2(l); if (l.size() >= 4 && a != 0) { (a > 0 ? s.water : s.islands).push_back(l); if (std::abs(a) > nearest) { nearest = std::abs(a); s.sea = a < 0; } } continue; }
    if (round(l.front(), b) < 0 || round(l.back(), b) < 0) { s.broken = true; return s; }
    open.push_back(std::move(l));
  }
  if (open.empty()) { if (s.sea) s.water.push_back({{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}, {b.x0, b.y0}}); return s; }
  int64_t const w = int64_t(b.x1) - b.x0, h = int64_t(b.y1) - b.y0, all = 2 * (w + h); Pt const corner[4] = {{b.x0, b.y0}, {b.x1, b.y0}, {b.x1, b.y1}, {b.x0, b.y1}}; int64_t const at[4] = {0, w, w + h, 2 * w + h};
  std::vector<std::pair<int64_t, size_t>> in; for (size_t i = 0; i < open.size(); ++i) { in.push_back({round(open[i].front(), b), i}); s.marks.push_back({in.back().first, true}); s.marks.push_back({round(open[i].back(), b), false}); }
  std::sort(in.begin(), in.end()); std::sort(s.marks.begin(), s.marks.end());
  for (size_t i = 1; i < s.marks.size(); ++i) if (s.marks[i].second == s.marks[i - 1].second && s.marks[i].first != s.marks[i - 1].first) { s.broken = true; return s; }  // sea on both sides of a line
  std::vector<char> used(open.size(), 0);
  for (size_t first = 0; first < open.size(); ++first) {
    if (used[first]) continue;
    Line ring; size_t cur = first;
    while (true) {
      used[cur] = 1; ring.insert(ring.end(), open[cur].begin(), open[cur].end()); int64_t const out = round(open[cur].back(), b);
      auto n = std::lower_bound(in.begin(), in.end(), std::pair<int64_t, size_t>{out, 0}); int64_t to = n == in.end() ? in[0].first + all : n->first; size_t const next = n == in.end() ? in[0].second : n->second;
      for (int k = 0; k < 8; ++k) { int64_t c = at[k % 4] + (k / 4) * all; if (c > out && c < to) ring.push_back(corner[k % 4]); }
      if (next == first) break;
      if (used[next]) { s.broken = true; return s; }
      cur = next;
    }
    ring.erase(std::unique(ring.begin(), ring.end()), ring.end()); if (!(ring.front() == ring.back())) ring.push_back(ring.front());
    if (ring.size() >= 4) s.water.push_back(std::move(ring));
  }
  return s;
}
}  // namespace

std::vector<Line> joinLines(std::vector<Line> parts) {
  std::unordered_map<uint64_t, size_t> starts; std::vector<char> hasBefore(parts.size(), 0), used(parts.size(), 0); std::vector<size_t> next(parts.size(), SIZE_MAX); std::vector<Line> out;
  for (size_t i = 0; i < parts.size(); ++i) if (parts[i].size() > 1 && !(parts[i].front() == parts[i].back())) starts.try_emplace(key(parts[i].front()), i);
  for (size_t i = 0; i < parts.size(); ++i) if (parts[i].size() > 1 && !(parts[i].front() == parts[i].back())) if (auto n = starts.find(key(parts[i].back())); n != starts.end() && !hasBefore[n->second]) { next[i] = n->second; hasBefore[n->second] = 1; }
  auto follow = [&](size_t i) { Line l; for (; i != SIZE_MAX && !used[i]; i = next[i]) { used[i] = 1; l.insert(l.end(), parts[i].begin() + (l.empty() ? 0 : 1), parts[i].end()); } if (l.size() > 1) out.push_back(std::move(l)); };
  for (size_t i = 0; i < parts.size(); ++i) if (!hasBefore[i]) follow(i);
  for (size_t i = 0; i < parts.size(); ++i) if (!used[i]) follow(i);  // rings
  return out;
}

std::vector<CoastTile> coastTiles(std::vector<Line> const& ways, int bits, int buffer, double tolerance, int reach) {
  using T = std::pair<int32_t, int32_t>; struct Run { size_t line, from, to; };
  std::vector<Line> lines; for (auto const& w : joinLines(ways)) { Line s; if (w.front() == w.back() && w.size() > 4) { size_t m = w.size() / 2; Line a(w.begin(), w.begin() + long(m) + 1), b(w.begin() + long(m), w.end()), t; simplify(a, tolerance, s); simplify(b, tolerance, t); s.insert(s.end(), t.begin() + 1, t.end()); if (std::abs(ringArea2(s)) < 60) continue; } else simplify(w, tolerance, s); if (s.size() > 1) lines.push_back(std::move(s)); }
  std::map<T, std::vector<Run>> hit; int32_t const n = 1 << bits;
  for (size_t l = 0; l < lines.size(); ++l) for (size_t i = 1; i < lines[l].size(); ++i) {
    Pt a = lines[l][i - 1], b = lines[l][i]; int32_t x0 = (std::min(a.x, b.x) - buffer) >> bits, x1 = (std::max(a.x, b.x) + buffer) >> bits, y0 = (std::min(a.y, b.y) - buffer) >> bits, y1 = (std::max(a.y, b.y) + buffer) >> bits;
    if (int64_t(x1 - x0 + 1) * (y1 - y0 + 1) > 4096) continue;  // nonsense in the data
    for (int32_t x = std::max(0, x0); x <= x1; ++x) for (int32_t y = std::max(0, y0); y <= y1; ++y) { auto& r = hit[{x, y}]; if (!r.empty() && r.back().line == l && r.back().to == i - 1) r.back().to = i; else r.push_back({l, i - 1, i}); }
  }
  std::vector<CoastTile> out; std::map<T, int> known; std::vector<std::pair<T, bool>> edge;  // known: 1 shore, 2 filled, 3 unclear
  std::map<T, std::vector<Run>>::iterator h; std::vector<Line> parts; Line sub;
  for (h = hit.begin(); h != hit.end(); ++h) {
    auto [x, y] = h->first; Box const b{(x << bits) - buffer, (y << bits) - buffer, (x << bits) + n + buffer, (y << bits) + n + buffer};
    parts.clear(); for (auto const& r : h->second) { sub.assign(lines[r.line].begin() + long(r.from), lines[r.line].begin() + long(r.to) + 1); clipLine(sub, b, parts); }
    if (parts.empty()) continue;  // only near it
    auto s = closeShore(std::move(parts), b); parts = {}; known[{x, y}] = s.broken ? 3 : 1; if (s.broken) continue;
    int64_t const w = int64_t(n) + 2 * buffer; for (int k = 0; k < 4; ++k) { T t{x + (k == 1) - (k == 3), y + (k == 2) - (k == 0)}; edge.push_back({t, s.seaAt(k * w + w / 2)}); }
    out.push_back({uint32_t(x), uint32_t(y), true, false, std::move(s.water), std::move(s.islands)});
  }
  std::vector<T> gaps; for (auto [t, s] : known) if (s == 3) gaps.push_back(t);  // one could walk around the open end from sea to land: no guessing nearby
  for (T g : gaps) for (int32_t dx = -reach - 1; dx <= reach + 1; ++dx) for (int32_t dy = -reach - 1; dy <= reach + 1; ++dy) known.try_emplace({g.first + dx, g.second + dy}, 3);
  for (int k = 0; k < reach; ++k) {  // carry it on to the tiles around
    std::vector<std::pair<T, bool>> more; std::map<T, int> vote; for (auto const& [t, sea] : edge) vote[t] |= sea ? 1 : 2;
    for (auto const& [t, v] : vote) { if (t.first < 0 || t.second < 0 || v == 3 || !known.try_emplace(t, 2).second) continue; bool const sea = v == 1; out.push_back({uint32_t(t.first), uint32_t(t.second), false, sea, {}, {}});
      for (T d : {T{1, 0}, T{-1, 0}, T{0, 1}, T{0, -1}}) more.push_back({{t.first + d.first, t.second + d.second}, sea}); }
    edge.swap(more);
  }
  return out;
}
}  // namespace viaro
