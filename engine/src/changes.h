// Daily changes to a region (.osc.gz, https://wiki.openstreetmap.org/wiki/OsmChange), laid over its raw data while that is read.
#pragma once
#include "common.h"

namespace viaro::pbf {

// The last version of everything that changed. Texts and lists lie in one string each, so millions of changes stay small.
class Changes {
public:
  struct Item { int64_t id; int32_t lat, lon; uint64_t data; bool gone; };  // degrees * 1e7; data: 1 + place of the details, 0: none
  void read(std::string const& path);  // in the order of the days
  void finish();                       // after the last one
  bool empty() const { return m_all[0].empty() && m_all[1].empty() && m_all[2].empty(); }
  std::vector<Item> const& items(int kind) const { return m_all[kind]; }  // 0 nodes, 1 ways, 2 relations; sorted
  std::string const& details() const { return m_data; }
private:
  void parse(std::string_view xml, struct ChangeState& s);
  std::vector<Item> m_all[3]; std::string m_data;
};

}  // namespace viaro::pbf
