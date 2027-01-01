// Reader for .osm.pbf files (https://wiki.openstreetmap.org/wiki/PBF_Format).
#pragma once
#include "changes.h"
#include "common.h"

namespace viaro::pbf {

struct Tag { std::string_view key, value; };

struct Tags {
  std::vector<Tag> items;
  std::string_view get(std::string_view k) const {
    for (auto const& t : items) if (t.key == k) return t.value;
    return {};
  }
  bool has(std::string_view k) const { return !get(k).empty(); }
};

struct Node { int64_t id; double lat, lon; Tags const& tags; };
struct Way { int64_t id; Tags const& tags; std::vector<int64_t> const& refs; };
struct Member { int64_t id; int type; std::string_view role; };  // type: 0 node, 1 way, 2 relation
struct Relation { int64_t id; Tags const& tags; std::vector<Member> const& members; };

struct Visitor {
  virtual ~Visitor() = default;
  virtual void node(Node const&) {}
  virtual void way(Way const&) {}
  virtual void relation(Relation const&) {}
};

enum class Kind { Nodes, Ways, Relations };

class File {
public:
  explicit File(std::string const& path);
  // Blob ranges per kind. Requires the usual order: nodes, ways, relations.
  std::pair<size_t, size_t> range(Kind k) const;
  // Decodes one blob. Thread-safe; visitor belongs to the calling thread.
  void decode(size_t blob, Visitor& v) const;
  size_t blobCount() const { return m_blobs.size(); }
  // From now on decode() gives the data as it is after these changes. They must outlive the file.
  void lay(Changes const& c, unsigned threads);
  // Where the next changes are, from the head of the file: number of the last one in it, and the address of the folder.
  int64_t sequence() const { return m_sequence; }
  std::string const& source() const { return m_source; }
private:
  struct Blob { uint64_t offset; uint32_t size; };
  std::string inflate(Blob const& b) const;
  int firstKind(size_t blob) const;
  MappedFile m_file;
  std::vector<Blob> m_blobs;
  void plain(size_t blob, Visitor& v) const;
  size_t m_ways = 0, m_relations = 0; int64_t m_sequence = -1; std::string m_source;
  Changes const* m_changes = nullptr;
  struct Span { size_t from = 0, to = 0; }; std::vector<std::array<Span, 3>> m_spans;  // for every blob: which changes belong to it
};

}  // namespace viaro::pbf
