#include "nodestore.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace viaro {

static constexpr double kWorld = double(1 << kWorldBits);

Pt project(double lat, double lon) {
  lat = std::clamp(lat, -85.05112878, 85.05112878);
  double const s = std::sin(lat * std::numbers::pi / 180);
  double const x = (lon + 180) / 360, y = 0.5 - std::log((1 + s) / (1 - s)) / (4 * std::numbers::pi);
  auto q = [](double v) { return int32_t(std::clamp(std::lround(v * kWorld), 0L, long(kWorld) - 1)); };
  return {q(x), q(y)};
}
void unproject(Pt p, double& lat, double& lon) {
  lon = p.x / kWorld * 360 - 180;
  lat = std::atan(std::sinh(std::numbers::pi * (1 - 2 * p.y / kWorld))) * 180 / std::numbers::pi;
}

void NodeStore::ChunkWriter::add(int64_t id, Pt p) {
  if (m_n && id <= m_id) throw Error("PBF nodes are not sorted");
  if (m_n % kBlock == 0) {
    m_c.ids.push_back(uint64_t(id)); m_c.offsets.push_back(m_buf.size());
    m_buf.append(reinterpret_cast<char const*>(&p), sizeof p);
  } else {
    putVarint(m_buf, uint64_t(id - m_id));
    putVarint(m_buf, zigzag(int64_t(p.x) - m_p.x)); putVarint(m_buf, zigzag(int64_t(p.y) - m_p.y));
  }
  m_id = id; m_p = p; ++m_n;
}
NodeStore::Chunk NodeStore::ChunkWriter::finish(AppendFile& out) {
  if (m_n % kBlock) putVarint(m_buf, 0);  // id step 0 ends a short block
  uint64_t base = out.append(m_buf);
  for (auto& o : m_c.offsets) o += base;
  m_buf.clear(); m_n = 0;
  return std::exchange(m_c, {});
}

NodeStore::NodeStore(std::string const& path, std::vector<Chunk>&& chunks) : m_file(path) {
  size_t n = 0; for (auto const& c : chunks) n += c.ids.size();
  m_ids.reserve(n); m_offsets.reserve(n);
  for (auto& c : chunks) {
    if (!c.ids.empty() && !m_ids.empty() && c.ids.front() <= m_ids.back()) throw Error("PBF nodes are not sorted");
    m_ids.insert(m_ids.end(), c.ids.begin(), c.ids.end());
    m_offsets.insert(m_offsets.end(), c.offsets.begin(), c.offsets.end());
    drop(c.ids, c.offsets);
  }
}

void NodeStore::Cursor::load(size_t b) {
  uint64_t off = m_s.m_offsets[b];
  Reader r(m_s.m_file.view(off, m_s.m_file.size() - off));
  m_ids[0] = int64_t(m_s.m_ids[b]); m_pts[0] = r.raw<Pt>();
  m_count = 1;
  while (m_count < kBlock) {
    uint64_t d = r.varint(); if (!d) break;
    m_ids[m_count] = m_ids[m_count - 1] + int64_t(d);
    auto prev = m_pts[m_count - 1];
    int32_t x = int32_t(prev.x + r.svarint()); int32_t y = int32_t(prev.y + r.svarint());
    m_pts[m_count++] = {x, y};
  }
  m_block = b;
}

int64_t const* NodeStore::Cursor::seek(int64_t id) {
  auto const& ids = m_s.m_ids; uint64_t u = uint64_t(id);
  bool const here = m_block != SIZE_MAX && u >= ids[m_block] && (m_block + 1 == ids.size() || u < ids[m_block + 1]);
  if (!here) {
    auto it = std::upper_bound(ids.begin(), ids.end(), u);
    if (it == ids.begin()) return nullptr;
    load(size_t(it - ids.begin()) - 1);
  }
  auto e = m_ids + m_count, i = std::lower_bound(m_ids, e, id);
  return i == e || *i != id ? nullptr : i;
}
bool NodeStore::Cursor::find(int64_t id, Pt& out) { auto i = seek(id); if (i) out = m_pts[i - m_ids]; return i; }
bool NodeStore::Cursor::number(int64_t id, uint64_t& out) { auto i = seek(id); if (i) out = m_block * kBlock + uint64_t(i - m_ids); return i; }
bool NodeStore::Cursor::at(uint64_t n, int64_t& id, Pt& out) {
  size_t const b = size_t(n / kBlock), k = size_t(n % kBlock); if (b >= m_s.m_ids.size()) return false;
  if (b != m_block) load(b);
  if (k >= m_count) return false;
  id = m_ids[k]; out = m_pts[k]; return true;
}

}  // namespace viaro
