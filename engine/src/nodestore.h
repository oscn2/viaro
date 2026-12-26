// Node id -> position for a whole region. The table lives in a file; RAM holds only a small directory.
#pragma once
#include "common.h"

namespace viaro {

constexpr int kWorldBits = 28;  // positions are Web Mercator on a 2^28 grid (15 cm at the equator)
struct Pt { int32_t x, y; bool operator==(Pt const&) const = default; };

Pt project(double lat, double lon);
void unproject(Pt p, double& lat, double& lon);

class NodeStore {
public:
  static constexpr size_t kBlock = 32;
  struct Chunk { std::vector<uint64_t> ids, offsets; };  // directory part of one PBF blob

  class ChunkWriter {
  public:
    void add(int64_t id, Pt p);
    Chunk finish(AppendFile& out);
  private:
    Chunk m_c; std::string m_buf; size_t m_n = 0; int64_t m_id = 0; Pt m_p{};
  };

  NodeStore(std::string const& path, std::vector<Chunk>&& chunks);  // chunks in file order

  uint64_t slots() const { return m_ids.size() * kBlock; }
  void forget() { drop(m_ids, m_offsets); }  // frees the directory; nothing can be found any more

  // One per thread; neighbouring nodes of a way are mostly in the same block.
  class Cursor {
  public:
    explicit Cursor(NodeStore const& s) : m_s(s) {}
    bool find(int64_t id, Pt& out);
    bool number(int64_t id, uint64_t& out);  // position in the store, below slots()
    bool at(uint64_t number, int64_t& id, Pt& out);
  private:
    void load(size_t block); int64_t const* seek(int64_t id);
    NodeStore const& m_s; size_t m_block = SIZE_MAX; size_t m_count = 0;
    int64_t m_ids[kBlock]; Pt m_pts[kBlock];
  };
private:
  MappedFile m_file; std::vector<uint64_t> m_ids, m_offsets;
};

}  // namespace viaro
