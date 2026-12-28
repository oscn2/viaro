#include "contours.h"
#include "geom.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_map>
namespace viaro {
namespace {
void varint(std::string& o, uint64_t v) { while (v > 127) { o += char(v | 128); v >>= 7; } o += char(v); }
void block(std::string& o, int field, std::string const& s) { varint(o, uint64_t(field) << 3 | 2); varint(o, s.size()); o += s; }
void number(std::string& o, int field, uint64_t v) { varint(o, uint64_t(field) << 3); varint(o, v); }
uint32_t zigzag(int32_t v) { return uint32_t(v) << 1 ^ uint32_t(v >> 31); }
struct Piece { uint32_t a, b; };  // from one side of a cell to another
}  // namespace

std::string contourTile(std::span<float const> raw, int n, int step) {
  int const m = n + 4, w = n + 2; if (n < 2 || n > 1024 || step < 1 || raw.size() != size_t(m) * size_t(m)) throw Error("wrong size of heights");
  std::vector<float> h(size_t(w) * size_t(w));  // slightly smoothed: single stones do not make a line
  for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x) { float s = 0; for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) s += raw[size_t((y + j) * m + x + i)] * float((i == 1 ? 2 : 1) * (j == 1 ? 2 : 1)); h[size_t(y * w + x)] = s / 16; }
  std::map<int, std::vector<Piece>> levels;
  for (int y = 0; y + 1 < w; ++y) for (int x = 0; x + 1 < w; ++x) {
    uint32_t const at = uint32_t(y * w + x); float const c[4] = {h[at], h[at + 1], h[at + uint32_t(w) + 1], h[at + uint32_t(w)]}; float const lo = std::min({c[0], c[1], c[2], c[3]}), hi = std::max({c[0], c[1], c[2], c[3]});
    if (!(lo > -500 && hi < 9500) || std::isnan(c[0] + c[1] + c[2] + c[3])) continue;
    uint32_t const side[4] = {at * 2, (at + 1) * 2 + 1, (at + uint32_t(w)) * 2, at * 2 + 1};  // top, right, bottom, left
    for (int l = int(std::floor(lo / float(step))) + 1; float(l * step) <= hi; ++l) {
      float const v = float(l * step); uint32_t cut[4]; int k = 0; for (int s = 0; s < 4; ++s) if ((c[s] >= v) != (c[(s + 1) % 4] >= v)) cut[k++] = side[s];
      if (k == 2) levels[l].push_back({cut[0], cut[1]});
      else if (k == 4) { bool const mid = (c[0] + c[1] + c[2] + c[3]) / 4 >= v; if (mid == (c[0] >= v)) { levels[l].push_back({cut[0], cut[1]}); levels[l].push_back({cut[2], cut[3]}); } else { levels[l].push_back({cut[3], cut[0]}); levels[l].push_back({cut[1], cut[2]}); } }
    }
  }
  auto place = [&](uint32_t side, float v) { uint32_t const p = side / 2; bool const down = side & 1; float const a = h[p], b = h[down ? p + uint32_t(w) : p + 1], t = b != a ? std::clamp((v - a) / (b - a), 0.f, 1.f) : 0; double const x = double(p % uint32_t(w)) + (down ? 0 : t), y = double(p / uint32_t(w)) + (down ? t : 0); return Pt{int32_t(std::lround((x - .5) * 4096 / n)), int32_t(std::lround((y - .5) * 4096 / n))}; };
  std::string features, values; int count = 0;
  for (auto const& [l, pieces] : levels) {
    std::unordered_map<uint32_t, std::array<int, 2>> ends; ends.reserve(pieces.size() * 2);  // the one or two pieces that meet at a side
    for (int i = 0; i < int(pieces.size()); ++i) for (uint32_t s : {pieces[size_t(i)].a, pieces[size_t(i)].b}) { auto [e, fresh] = ends.try_emplace(s, std::array<int, 2>{i, -1}); if (!fresh) e->second[1] = i; }
    std::vector<char> used(pieces.size()); std::string geo; Pt cur{0, 0}; float const v = float(l * step);
    auto draw = [&](int first, uint32_t from) {
      Line line{place(from, v)}; uint32_t s = from; for (int i = first; i >= 0 && !used[size_t(i)];) { used[size_t(i)] = 1; s = pieces[size_t(i)].a == s ? pieces[size_t(i)].b : pieces[size_t(i)].a; line.push_back(place(s, v)); auto const& e = ends[s]; i = e[0] == i ? e[1] : e[0]; }
      if (line.size() < 6 && line.front() != line.back()) { bool const rim = std::any_of(line.begin(), line.end(), [](Pt p) { return p.x <= 0 || p.y <= 0 || p.x >= 4096 || p.y >= 4096; }); if (!rim) return; }
      if (line.size() < 9 && line.front() == line.back()) return;  // a tiny ring says nothing
      Line out; simplify(line, 1.5, out); if (out.size() < 2) return;
      varint(geo, 1 << 3 | 1); auto go = [&](Pt p) { varint(geo, zigzag(p.x - cur.x)); varint(geo, zigzag(p.y - cur.y)); cur = p; }; go(out[0]); varint(geo, (out.size() - 1) << 3 | 2); for (size_t i = 1; i < out.size(); ++i) go(out[i]); };
    for (auto const& [s, e] : ends) if (e[1] < 0 && !used[size_t(e[0])]) draw(e[0], s);  // open lines from their end
    for (int i = 0; i < int(pieces.size()); ++i) if (!used[size_t(i)]) draw(i, pieces[size_t(i)].a);
    if (geo.empty()) continue;
    std::string f, tags; varint(tags, 0); varint(tags, uint64_t(count) + 1); if (l % 5 == 0) { varint(tags, 1); varint(tags, 0); } block(f, 2, tags); number(f, 3, 2); block(f, 4, geo); block(features, 2, f);
    std::string value; number(value, 6, uint64_t(int64_t(zigzag(l * step)))); block(values, 4, value); ++count;  // sint
  }
  if (!count) return {};
  std::string layer, yes, tile; number(layer, 15, 2); block(layer, 1, "contour"); layer += features; block(layer, 3, "ele"); block(layer, 3, "main"); number(yes, 7, 1); block(layer, 4, yes); layer += values; number(layer, 5, 4096); block(tile, 3, layer); return tile;
}
}  // namespace viaro
