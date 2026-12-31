// Road network of a region: how it is built during import and how it is read from the region file.
#pragma once
#include "nodestore.h"
#include "pack.h"
#include "pbf.h"
#include <memory>
#include <span>
#include <unordered_map>

namespace viaro {
uint8_t parseSpeed(std::string_view maxspeed);  // km/h, 0: not known, 255: no limit

enum RoadClass : uint8_t { Motorway, MotorwayLink, Trunk, TrunkLink, Primary, PrimaryLink, Secondary, SecondaryLink, Tertiary, TertiaryLink,
                           Unclassified, Residential, LivingStreet, Service, Track, Ferry, CarTrain, PathWay, kNoRoad = 255 };
inline bool isLink(uint8_t c) { return c <= TertiaryLink && (c & 1); }

enum RoadFlag : uint16_t { Forward = 1, Backward = 2, Tunnel = 4, Bridge = 8, Roundabout = 16, Toll = 32, Restricted = 64, Unpaved = 128, MotorRoad = 256, Urban = 512,
  // only in the network for bicycle and foot, where Forward and Backward mean: open to at least one of them
  Foot = 1024, BikeForward = 2048, BikeBackward = 4096, Cycleway = 8192, Steps = 16384, Push = 32768 };  // Push: bicycles only pushed
enum class Mode : uint8_t { Car, Bike, Foot };

struct RoadAttr {  // shared by all edges with equal properties; index 0 = forward, 1 = backward
  uint8_t cls; uint8_t speed[2];  // km/h, 0 unknown, 255 no limit
  uint8_t lanes[2]; uint8_t pad; uint16_t flags;
  uint32_t name, ref, dest[2], destRef[2], turn[2], destLanes[2];  // offsets into the string pool, 0 = none
  uint32_t minutes;  // ferries; on other roads the hours when it is closed (string pool, see hours.h), 0 = none
};
struct RoadNode { int32_t x, y; uint32_t firstHalf; uint32_t info; };  // info: string "ref\x1fname" of a motorway junction; bit 31 signals
struct RoadEdge { uint32_t from, to, geom, attr; uint32_t lengthCm; uint8_t flags, curve, bearing[2]; };
// flags: bit 0 island, bits 4-7 number of traffic signals along the edge.
// bearing: direction in which the edge leaves its start [0] and its end [1], 256 steps clockwise from north.
enum EdgeFlag : uint8_t { Island = 1 };
struct Ban { uint32_t from, to; auto operator<=>(Ban const&) const = default; };  // half-edges
struct CellEdge { uint32_t cell, edge; auto operator<=>(CellEdge const&) const = default; };
struct RoadMeta { uint32_t nodes, edges, attrs, leftHand; };

// A half-edge is an edge in one direction: edge * 2 + (0 forward | 1 backward).
using Half = uint32_t;
constexpr int kCellShift = 13;
inline uint32_t cellOf(Pt p) { return uint32_t(p.x >> kCellShift) << 15 | uint32_t(p.y >> kCellShift); }
double metresPerUnit(int32_t y);  // ground length of one grid unit

// ---- import side ----
class RoadBuilder {
public:
  RoadBuilder(std::string const& tempDir, unsigned threads, bool paths = false);  // paths: the second network, for bicycle and foot
  ~RoadBuilder();
  // Called from the import workers; w is the worker number.
  void node(pbf::Node const& n, unsigned w);
  void way(pbf::Way const& v, unsigned w);
  void relation(pbf::Relation const& r, unsigned w);
  void build(NodeStore& nodes, PackWriter& out, unsigned threads);
private:
  struct Impl; std::unique_ptr<Impl> m;
};

// ---- read side ----
class Roads {
public:
  Roads() = default;
  explicit Roads(Pack const& p, bool paths = false);
  bool empty() const { return !meta.nodes; }
  RoadMeta meta{};
  std::span<RoadNode const> nodes; std::span<uint32_t const> halves; std::span<RoadEdge const> edges; std::span<RoadAttr const> attrs;
  std::span<Ban const> bans; std::span<CellEdge const> cells; std::span<uint32_t const> timed;  // timed: edges closed at certain hours
  std::string_view str(uint32_t off) const;
  RoadAttr const& attr(Half h) const { return attrs[edges[h >> 1].attr]; }
  uint32_t head(Half h) const { auto const& e = edges[h >> 1]; return h & 1 ? e.from : e.to; }
  uint32_t tail(Half h) const { auto const& e = edges[h >> 1]; return h & 1 ? e.to : e.from; }
  std::span<uint32_t const> out(uint32_t node) const { return halves.subspan(nodes[node].firstHalf, nodes[node + 1].firstHalf - nodes[node].firstHalf); }
  bool open(Half h) const { return attr(h).flags & (h & 1 ? Backward : Forward); }
  bool banned(Half from, Half to) const;
  uint8_t leaving(Half h) const { return edges[h >> 1].bearing[h & 1]; }
  uint8_t arriving(Half h) const { return uint8_t(edges[h >> 1].bearing[~h & 1] + 128); }
  int signals(Half h) const { return edges[h >> 1].flags >> 4; }
  double length(Half h) const { return edges[h >> 1].lengthCm / 100.0; }
  void shape(Half h, std::vector<Pt>& out, bool skipFirst = false) const;  // appended in driving direction
private:
  std::string_view m_geom, m_str;
};

}  // namespace viaro
