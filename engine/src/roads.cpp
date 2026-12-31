#include "roads.h"
#include "geom.h"
#include "hours.h"
#include "overlay.h"
#include "schema.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <set>
#include <unistd.h>

namespace viaro {
using SV = std::string_view;
static bool in(SV v, std::initializer_list<SV> l) { return std::find(l.begin(), l.end(), v) != l.end(); }

double metresPerUnit(int32_t y) {
  double const m = std::numbers::pi * (1 - 2 * double(y) / (1 << kWorldBits));
  return 40075016.686 / (1 << kWorldBits) / std::cosh(m);
}

namespace {
struct ClassRule { SV value; RoadClass cls; };
constexpr ClassRule kClasses[] = {
    {"motorway", Motorway}, {"motorway_link", MotorwayLink}, {"trunk", Trunk}, {"trunk_link", TrunkLink}, {"primary", Primary}, {"primary_link", PrimaryLink},
    {"secondary", Secondary}, {"secondary_link", SecondaryLink}, {"tertiary", Tertiary}, {"tertiary_link", TertiaryLink}, {"unclassified", Unclassified},
    {"residential", Residential}, {"living_street", LivingStreet}, {"service", Service}, {"track", Track}, {"road", Unclassified}};

struct WayTags { RoadAttr a{}; SV name, ref, dest[2], destRef[2], turn[2], destLanes[2]; };

// Access for a private car: 0 no, 1 only to reach something there, 2 yes.
int accessOf(pbf::Tags const& t, SV suffix) {
  auto get = [&](std::string k) { k += suffix; return t.get(k); };
  for (SV key : {"motorcar", "motor_vehicle", "vehicle", "access"}) {
    SV v = get(std::string(key));
    if (v.empty()) continue;
    if (in(v, {"yes", "permissive", "designated", "official"})) return 2;
    if (in(v, {"destination", "private", "customers", "delivery", "permit", "residents"})) return 1;
    if (in(v, {"no", "agricultural", "forestry", "agricultural;forestry", "military", "emergency", "psv", "bus", "use_sidepath", "discouraged"})) return 0;
    return 1;  // something unusual: do not drive through
  }
  return -1;
}

}  // namespace
// What the signs "town", "country road", "motorway" mean where no number is written; km/h, 0: not known, 255: no limit.
uint8_t parseSpeed(SV v);
static uint8_t national(SV v) {
  struct Law { SV land; uint8_t town, country, trunk, motorway, home; };  // home: living street
  static constexpr Law laws[] = {{"AT", 50, 100, 100, 130, 7}, {"BE-VLG", 50, 70, 120, 120, 20}, {"BE-BRU", 30, 70, 120, 120, 20}, {"BE", 50, 90, 120, 120, 20}, {"BG", 50, 90, 120, 140, 20}, {"BY", 60, 90, 110, 110, 20}, {"CH", 50, 80, 100, 120, 20}, {"CZ", 50, 90, 110, 130, 20}, {"DE", 50, 100, 100, 255, 7}, {"DK", 50, 80, 80, 130, 15},
    {"EE", 50, 90, 90, 110, 20}, {"ES", 50, 90, 90, 120, 20}, {"FI", 50, 80, 100, 120, 20}, {"FR", 50, 80, 110, 130, 20}, {"GB", 48, 97, 113, 113, 32}, {"GR", 50, 90, 110, 130, 20}, {"HR", 50, 90, 110, 130, 10}, {"HU", 50, 90, 110, 130, 20}, {"IE", 50, 80, 100, 120, 20}, {"IT", 50, 90, 110, 130, 30}, {"LT", 50, 90, 120, 130, 20}, {"LU", 50, 90, 90, 130, 20},
    {"LV", 50, 90, 90, 130, 20}, {"NL", 50, 80, 100, 100, 15}, {"NO", 50, 80, 80, 110, 15}, {"PL", 50, 90, 120, 140, 20}, {"PT", 50, 90, 100, 120, 20}, {"RO", 50, 90, 100, 130, 20}, {"RS", 50, 80, 100, 130, 10}, {"RU", 60, 90, 110, 110, 20}, {"SE", 50, 70, 100, 110, 7}, {"SI", 50, 90, 110, 130, 10}, {"SK", 50, 90, 90, 130, 20}, {"TR", 50, 90, 110, 130, 20}, {"UA", 50, 90, 110, 130, 20}, {"UK", 48, 97, 113, 113, 32}};
  size_t const c = v.find(':'); if (c == SV::npos) return 0; SV const land = v.substr(0, c); SV kind = v.substr(c + 1); if (kind.empty()) return 0; Law const* l = nullptr;
  for (auto const& x : laws) if (land == x.land || (!l && land.size() > 2 && land.substr(0, 2) == x.land)) { l = &x; if (land == x.land) break; }
  if (kind.starts_with("zone")) { int n = 0; for (char ch : kind) if (ch >= '0' && ch <= '9' && n < 100) n = n * 10 + ch - '0'; return uint8_t(n <= 130 ? n : 0); }
  if (kind[0] >= '0' && kind[0] <= '9') return parseSpeed(kind); if (kind == "bicycle_road") return 30; if (kind == "urban" || kind == "local") return l ? l->town : 50;  if (kind == "rural") return l ? l->country : 80;
  if (kind == "pedestrian_zone") return 7; if (kind == "cyclestreet") return 30; if (land == "CZ" && kind.starts_with("urban_")) return 80;
  if (kind == "trunk" || kind == "expressway") return l ? l->trunk : 100; if (kind == "motorway") return l ? l->motorway : 120; if (kind == "living_street") return l ? l->home : 20;
  size_t d = kind.size(); while (d && kind[d - 1] >= '0' && kind[d - 1] <= '9') --d; if (d < kind.size() && kind.size() - d < 4 && (kind.find("limit") != SV::npos || kind.find("zone") != SV::npos || kind.starts_with("urban"))) return parseSpeed(kind.substr(d)); return 0;  // "city_limit40"
}
uint8_t parseSpeed(SV v) {
  if (v.empty()) return 0;
  if (v == "none") return 255;
  if (v == "walk") return 7;
  int n = 0; size_t i = 0;
  while (i < v.size() && v[i] >= '0' && v[i] <= '9' && n < 1000) n = n * 10 + (v[i++] - '0');
  if (!i) {
    if (v.find("nsl_restricted") != SV::npos) return 48; if (v.find("nsl_single") != SV::npos) return 97; if (v.find("nsl_dual") != SV::npos) return 113;  // British national limits
    if (uint8_t const x = national(v)) return x;
    return v.find("30") != SV::npos ? 30 : 0;
  }
  if (v.find("mph") != SV::npos) n = int(std::lround(n * 1.609));
  return uint8_t(std::min(n, 250));
}
namespace {
int count(SV v) { int n = 0; for (char c : v) { if (c < '0' || c > '9') break; n = n * 10 + (c - '0'); } return std::min(n, 12); }

bool classify(pbf::Tags const& t, WayTags& o) {
  RoadAttr& a = o.a; a.cls = kNoRoad;
  SV const h = t.get("highway");
  for (auto const& r : kClasses) if (r.value == h) a.cls = r.cls;
  if (a.cls == kNoRoad) {
    if (SV r = t.get("route"); r == "ferry" || r == "shuttle_train" || t.get("railway:traffic_mode") == "car_shuttle") {
      if (accessOf(t, "") == 0 || (r == "ferry" && accessOf(t, "") < 0)) return false;  // most ferries here carry people only
      a.cls = r == "ferry" ? Ferry : CarTrain;
      SV d = t.get("duration"); size_t c = d.find(':');
      a.minutes = uint32_t(c == SV::npos ? std::clamp(std::atoi(std::string(d).c_str()), 0, 6000) : std::atoi(std::string(d.substr(0, c)).c_str()) * 60 + std::atoi(std::string(d.substr(c + 1, 2)).c_str()));
    } else return false;
  }
  if (t.get("area") == "yes" || in(t.get("service"), {"emergency_access", "drive-through"}) || t.get("tracktype") == "grade5" || t.get("tracktype") == "grade4") return false;
  int const acc = accessOf(t, "");
  if (acc == 0) return false;
  uint16_t f = Forward | Backward;
  if (acc == 1 || in(t.get("service"), {"driveway", "parking_aisle"}) || (a.cls == Track && acc != 2)) f |= Restricted;
  SV const j = t.get("junction");
  if (j == "roundabout" || j == "circular") f = uint16_t((f & ~Backward) | (j == "roundabout" ? uint16_t(Roundabout) : uint16_t(0)));
  SV one = t.get("oneway:motorcar"); if (one.empty()) one = t.get("oneway:motor_vehicle"); if (one.empty()) one = t.get("oneway");
  if (in(one, {"yes", "true", "1"}) || (one.empty() && (a.cls == Motorway || a.cls == MotorwayLink))) f &= uint16_t(~Backward);
  else if (one == "-1" || one == "reverse") f &= uint16_t(~Forward);
  else if (one == "reversible" || one == "alternating") { if (one == "reversible") return false; }
  if (accessOf(t, ":forward") == 0) f &= uint16_t(~Forward);
  if (accessOf(t, ":backward") == 0) f &= uint16_t(~Backward);
  if (!(f & (Forward | Backward))) return false;
  auto yes = [&](SV k) { SV v = t.get(k); return !v.empty() && v != "no"; };
  if (yes("tunnel") && t.get("tunnel") != "building_passage") f |= Tunnel;
  if (yes("bridge")) f |= Bridge;
  if (yes("toll")) f |= Toll;
  if (yes("motorroad")) f |= MotorRoad;
  if (in(t.get("surface"), {"unpaved", "gravel", "fine_gravel", "dirt", "earth", "ground", "grass", "pebblestone", "compacted", "sand", "mud"}) || (a.cls == Track && !in(t.get("tracktype"), {"grade1"}) && t.get("surface") != "asphalt")) f |= Unpaved;
  a.flags = f;
  uint8_t s = parseSpeed(t.get("maxspeed"));
  if (!s) s = parseSpeed(t.get("maxspeed:type")); if (!s) s = parseSpeed(t.get("source:maxspeed")); if (!s) s = parseSpeed(t.get("zone:maxspeed"));
  uint8_t sf = parseSpeed(t.get("maxspeed:forward")), sb = parseSpeed(t.get("maxspeed:backward"));
  a.speed[0] = sf ? sf : s; a.speed[1] = sb ? sb : s;
  bool const both = (f & Forward) && (f & Backward);
  int const n = count(t.get("lanes")); int lf = count(t.get("lanes:forward")), lb = count(t.get("lanes:backward")), mid = count(t.get("lanes:both_ways"));
  if (!both) { lf = lb = n; } else if (n) { if (!lf && !lb) lf = lb = std::max(1, (n - mid) / 2); else if (!lf) lf = std::max(1, n - mid - lb); else if (!lb) lb = std::max(1, n - mid - lf); }
  a.lanes[0] = uint8_t(lf); a.lanes[1] = uint8_t(lb);
  o.name = t.get("name"); o.ref = t.get("ref"); if (o.ref.empty()) o.ref = t.get("int_ref");
  auto dir = [&](char const* k, SV out[2]) {
    std::string b(k); SV plain = t.get(b), fw = t.get(b + ":forward"), bw = t.get(b + ":backward");
    out[0] = !fw.empty() ? fw : (!both || SV(k) == "x") ? plain : SV{}; out[1] = !bw.empty() ? bw : !both ? plain : SV{};
  };
  dir("destination", o.dest); dir("destination:ref", o.destRef); dir("turn:lanes", o.turn); dir("destination:lanes", o.destLanes);
  return true;
}

// The same for bicycle and foot. Only what matters there is kept: shorter, and roads that look the same share it.
bool classifyPath(pbf::Tags const& t, WayTags& o) {
  RoadAttr& a = o.a; a.cls = kNoRoad; SV const h = t.get("highway"); auto no = [](SV v) { return in(v, {"no", "private", "use_sidepath", "military", "customers", "delivery"}); }; auto ok = [](SV v) { return in(v, {"yes", "designated", "permissive", "official", "destination"}); };
  for (auto const& r : kClasses) if (r.value == h) a.cls = r.cls;
  bool const path = in(h, {"path", "footway", "cycleway", "pedestrian", "steps", "bridleway", "platform", "corridor"}) || (h.empty() && (t.get("railway") == "platform" || t.get("public_transport") == "platform")); if (path) a.cls = PathWay;
  if (a.cls == kNoRoad) { if (t.get("route") != "ferry") return false; a.cls = Ferry; SV d = t.get("duration"); size_t c = d.find(':'); a.minutes = uint32_t(c == SV::npos ? std::clamp(std::atoi(std::string(d).c_str()), 0, 6000) : std::atoi(std::string(d.substr(0, c)).c_str()) * 60 + std::atoi(std::string(d.substr(c + 1, 2)).c_str())); }
  if (t.get("area") == "yes" && !path) return false;
  SV const all = t.get("access"), f = t.get("foot"); SV b = t.get("bicycle"); if (b.empty() && !t.get("vehicle").empty()) b = t.get("vehicle") == "no" || t.get("vehicle") == "private" ? SV("dismount") : SV();
  bool const closed = no(all), motor = a.cls <= MotorwayLink || t.get("motorroad") == "yes"; bool foot = f.empty() ? !closed && !motor && h != "cycleway" && a.cls != Trunk && a.cls != TrunkLink : ok(f);
  if (h == "cycleway" && f.empty() && !closed && t.get("segregated") != "no") foot = t.get("sidewalk").empty() || t.get("sidewalk") != "no";  // walking there is usual where nothing says otherwise
  bool bike = b.empty() ? !closed && !motor && h != "footway" && h != "steps" && h != "pedestrian" && h != "bridleway" && h != "platform" && h != "corridor" && a.cls != Trunk && a.cls != TrunkLink : ok(b), push = false;
  if (h == "steps") bike = false;
  if (!bike && foot && b != "no" && a.cls != Ferry) { bike = push = true; }  // one may always push where people walk
  SV const sac = t.get("sac_scale"); if (sac.find("alpine") != SV::npos) return false;  // climbing, not walking
  if (sac.find("mountain") != SV::npos || !t.get("via_ferrata_scale").empty() || in(t.get("mtb:scale"), {"3", "4", "5", "6"})) { if (!t.get("via_ferrata_scale").empty()) return false; if (!ok(b)) bike = push = false; }
  if (in(t.get("smoothness"), {"horrible", "very_horrible", "impassable"}) && bike) push = true;
  if (!foot && !bike) return false;
  uint16_t x = Forward | Backward; if (foot) x |= Foot; if (bike) x |= BikeForward | BikeBackward; if (push) x |= Push;
  SV const j = t.get("junction"); if (j == "roundabout") x |= Roundabout;
  SV one = t.get("oneway:bicycle"); if (one.empty()) { one = t.get("oneway"); if (one.empty() && (j == "roundabout" || j == "circular")) one = "yes"; for (SV k : {"cycleway", "cycleway:left", "cycleway:right", "cycleway:both"}) if (SV v = t.get(k); v.starts_with("opposite")) one = "no"; if (!t.get("cycleway:left:oneway").empty() && (t.get("cycleway:left:oneway") == "no" || t.get("cycleway:left:oneway") == "-1")) one = "no"; }
  if (!push) { if (in(one, {"yes", "true", "1"})) x &= uint16_t(~BikeBackward); else if (one == "-1" || one == "reverse") x &= uint16_t(~BikeForward); }
  if (!foot) { if (!(x & BikeForward)) x &= uint16_t(~Forward); if (!(x & BikeBackward)) x &= uint16_t(~Backward); }
  auto lane = [&] { for (SV k : {"cycleway", "cycleway:both", "cycleway:right", "cycleway:left"}) if (SV v = t.get(k); in(v, {"track", "lane", "share_busway", "opposite_track", "opposite_lane"})) return true; return h == "cycleway" || b == "designated" || t.get("bicycle_road") == "yes" || t.get("cyclestreet") == "yes"; };
  if (bike && !push && lane()) x |= Cycleway;
  if (h == "steps") x |= Steps;
  if (SV v = t.get("tunnel"); !v.empty() && v != "no" && v != "building_passage") x |= Tunnel;
  SV const su = t.get("surface"), tr = t.get("tracktype"); bool const hard = in(su, {"asphalt", "paved", "concrete", "paving_stones", "sett", "concrete:plates"});
  if (!hard && (in(su, {"unpaved", "gravel", "fine_gravel", "dirt", "earth", "ground", "grass", "pebblestone", "compacted", "sand", "mud", "rock", "woodchips"}) || (a.cls == Track && tr != "grade1") || (h == "path" && su.empty() && b != "designated"))) x |= Unpaved;
  if (all == "destination" || in(t.get("service"), {"driveway", "parking_aisle"})) x |= Urban;  // Urban here: no way through, only a last resort
  a.flags = x; o.name = t.get("name"); if (a.cls < Unclassified) o.ref = t.get("ref"); return true;
}

// Strings and attributes are few compared to roads, so they stay in memory.
class Pool {
public:
  uint32_t str(SV s) {
    if (s.empty()) return 0;
    std::lock_guard l(m_m); auto [i, fresh] = m_idx.try_emplace(std::string(s), uint32_t(m_data.size()));
    if (fresh) { putVarint(m_data, s.size()); m_data += s; }
    return i->second;
  }
  uint32_t attr(RoadAttr const& a) {
    std::string k(reinterpret_cast<char const*>(&a), sizeof a);
    std::lock_guard l(m_m); auto [i, fresh] = m_attrIdx.try_emplace(k, uint32_t(attrs.size())); if (fresh) attrs.push_back(a);
    return i->second;
  }
  std::string const& data() const { return m_data; }
  void clear() { drop(m_data); drop(m_idx); drop(m_attrIdx); drop(attrs); }
  std::vector<RoadAttr> attrs;
private:
  std::mutex m_m; std::string m_data = std::string(1, '\0'); std::unordered_map<std::string, uint32_t> m_idx, m_attrIdx;
};
// Direction of the first ~15 metres; the very first segment alone is often only a drawing detail.
template <class It> uint8_t bearingOf(It b, It e) {
  double const reach = 15 / metresPerUnit(b->y); It i = b; Pt p = *b; double got = 0;
  for (++i; i != e; p = *i, ++i) { got += std::hypot(double(i->x) - p.x, double(i->y) - p.y); if (got >= reach) { p = *i; break; } }
  double a = std::atan2(double(p.x) - b->x, double(b->y) - p.y) * 128 / std::numbers::pi;
  return uint8_t(int(std::lround(a)) & 255);
}
struct Restriction { int64_t from, via, to; bool only; };  // via: a node; its number once the junctions are known
template <class T> SV bytesOf(std::vector<T> const& v) { return {reinterpret_cast<char const*>(v.data()), v.size() * sizeof(T)}; }
uint64_t morton(Pt p) {
  auto s = [](uint64_t v) { v = (v | v << 16) & 0x0000FFFF0000FFFFull; v = (v | v << 8) & 0x00FF00FF00FF00FFull; v = (v | v << 4) & 0x0F0F0F0F0F0F0F0Full; v = (v | v << 2) & 0x3333333333333333ull; return (v | v << 1) & 0x5555555555555555ull; };
  return s(uint32_t(p.x)) | s(uint32_t(p.y)) << 1;
}
}  // namespace

struct RoadBuilder::Impl {
  std::string dir; bool paths; AppendFile ways; std::string path; Pool pool;
  struct Worker { std::string buf; std::vector<int64_t> signals, blocked; std::vector<std::pair<int64_t, std::string>> junctions; std::vector<Restriction> restr; WayTags t; };
  std::vector<Worker> w;
  Impl(std::string const& d, unsigned th, bool p) : dir(d), paths(p), ways(d + (p ? "/paths" : "/roads")), path(d + (p ? "/paths" : "/roads")), w(th) {}
  ~Impl() { ::unlink(path.c_str()); }
};
RoadBuilder::RoadBuilder(std::string const& d, unsigned th, bool p) : m(std::make_unique<Impl>(d, th, p)) {}
RoadBuilder::~RoadBuilder() = default;

void RoadBuilder::node(pbf::Node const& n, unsigned wi) {
  if (n.tags.items.empty()) return;
  auto& w = m->w[wi]; SV h = n.tags.get("highway");
  if (h == "traffic_signals") w.signals.push_back(n.id);
  else if (h == "motorway_junction") { std::string s(n.tags.get("ref")); s += '\x1f'; s += n.tags.get("name"); if (s.size() > 1) w.junctions.push_back({n.id, std::move(s)}); }
  if (SV b = n.tags.get("barrier"); !b.empty() && !m->paths) {
    int a = accessOf(n.tags, "");
    if (a == 0 || (a < 0 && in(b, {"bollard", "block", "jersey_barrier", "log", "debris", "cycle_barrier", "stile", "kissing_gate", "turnstile", "planter"}))) w.blocked.push_back(n.id);
  }
}
void RoadBuilder::way(pbf::Way const& v, unsigned wi) {
  auto& w = m->w[wi]; WayTags t;
  if (v.refs.size() < 2 || !(m->paths ? classifyPath(v.tags, t) : classify(v.tags, t))) return;
  auto& p = m->pool; if (!m->paths && t.a.cls != Ferry && t.a.cls != CarTrain) t.a.minutes = p.str(packHours(v.tags)); t.a.name = p.str(t.name); t.a.ref = p.str(t.ref);
  for (int i = 0; i < 2; ++i) { t.a.dest[i] = p.str(t.dest[i]); t.a.destRef[i] = p.str(t.destRef[i]); t.a.turn[i] = p.str(t.turn[i]); t.a.destLanes[i] = p.str(t.destLanes[i]); }
  putVarint(w.buf, uint64_t(v.id)); putVarint(w.buf, p.attr(t.a)); putVarint(w.buf, v.refs.size());
  int64_t prev = 0; for (int64_t r : v.refs) { putVarint(w.buf, zigzag(r - prev)); prev = r; }
  if (w.buf.size() > (256 << 10)) { m->ways.append(w.buf); w.buf.clear(); }
}
void RoadBuilder::relation(pbf::Relation const& r, unsigned wi) {
  if (m->paths || r.tags.get("type") != "restriction") return;
  SV v = r.tags.get("restriction:motorcar"); if (v.empty()) v = r.tags.get("restriction");
  if (v.empty()) {  // "no_right_turn @ (Mo-Sa 07:00-19:00)": kept as if it were always so when it holds most of the working day
    v = r.tags.get("restriction:conditional"); size_t const at = v.find('@'); if (at == SV::npos || weeklyMinutes(v.substr(at + 1)) < 35 * 60) return; v = v.substr(0, at); while (!v.empty() && v.back() == ' ') v.remove_suffix(1);
  }
  if (v.empty() || r.tags.get("except").find("motorcar") != SV::npos) return;
  bool const only = v.starts_with("only_"); if (!only && !v.starts_with("no_")) return;
  if (in(v, {"no_entry", "no_exit"})) return;
  Restriction x{0, 0, 0, only};
  for (auto const& e : r.members) {
    if (e.role == "from" && e.type == 1) x.from = e.id; else if (e.role == "to" && e.type == 1) x.to = e.id;
    else if (e.role == "via") { if (e.type != 0) return; x.via = e.id; }  // via ways are rare; not handled yet
  }
  if (x.from && x.to && x.via) m->w[wi].restr.push_back(x);
}

void RoadBuilder::build(NodeStore& store, PackWriter& out, unsigned th) {
  std::vector<int64_t> signals, blocked; std::vector<std::pair<int64_t, std::string>> junctions; std::vector<Restriction> restr;
  for (auto& w : m->w) {
    m->ways.append(w.buf); drop(w.buf);
    signals.insert(signals.end(), w.signals.begin(), w.signals.end()); blocked.insert(blocked.end(), w.blocked.begin(), w.blocked.end());
    junctions.insert(junctions.end(), w.junctions.begin(), w.junctions.end()); restr.insert(restr.end(), w.restr.begin(), w.restr.end());
  }
  std::sort(signals.begin(), signals.end()); std::sort(blocked.begin(), blocked.end()); std::sort(junctions.begin(), junctions.end());
  MappedFile file(m->path, true);
  auto eachWay = [&](auto&& fn) {
    Reader r(file.data(), file.size()); std::vector<int64_t> refs;
    while (r.more()) { int64_t id = int64_t(r.varint()); uint32_t a = uint32_t(r.varint()); refs.resize(size_t(r.varint())); int64_t p = 0; for (auto& x : refs) x = p += r.svarint(); fn(id, a, refs); }
  };
  // 1. Junctions: way ends and nodes used twice. Two bits per node of the region: used, used again.
  struct J { uint64_t code; int64_t id; Pt p; }; std::vector<J> js;
  {
    uint64_t const slots = store.slots(); ZeroArray<uint8_t> bits(size_t(slots / 4 + 1)); unsigned const n = std::min(th, 4u);
    parallelFor(n, n, [&](size_t mine, unsigned) {
      NodeStore::Cursor c(store); size_t k = 0;
      auto use = [&](int64_t id, bool end) { uint64_t at; if (!c.number(id, at)) return; std::atomic_ref<uint8_t> b(bits[size_t(at / 4)]); uint8_t const one = uint8_t(1 << (at % 4 * 2)), two = uint8_t(one << 1); if (end) b.fetch_or(two, std::memory_order_relaxed); else if (b.fetch_or(one, std::memory_order_relaxed) & one) b.fetch_or(two, std::memory_order_relaxed); };
      eachWay([&](int64_t, uint32_t, std::vector<int64_t> const& refs) { if (k++ / 256 % n != mine) return; for (int64_t r : refs) use(r, false); use(refs.front(), true); use(refs.back(), true); });
    });
    // 2. Number the junctions along a space-filling curve: neighbours on the ground are neighbours in the file.
    size_t count = 0; for (size_t i = 0; i < bits.size(); ++i) count += size_t(std::popcount(uint8_t(bits[i] & 0xaa)));
    js.reserve(count); NodeStore::Cursor c(store);
    for (size_t i = 0; i < bits.size(); ++i) if (bits[i] & 0xaa) for (unsigned q = 0; q < 4; ++q) if (bits[i] >> (q * 2 + 1) & 1) { int64_t id; Pt p; if (c.at(i * 4 + q, id, p)) js.push_back({morton(p), id, p}); }
  }
  std::sort(js.begin(), js.end(), [](J const& a, J const& b) { return std::tie(a.code, a.id) < std::tie(b.code, b.id); });
  std::vector<std::pair<int64_t, uint32_t>> index(js.size()); std::vector<RoadNode> nodes(js.size() + 1);
  for (size_t i = 0; i < js.size(); ++i) {
    index[i] = {js[i].id, uint32_t(i)}; nodes[i] = {js[i].p.x, js[i].p.y, 0, 0};
    auto j = std::lower_bound(junctions.begin(), junctions.end(), std::pair{js[i].id, std::string()});
    if (j != junctions.end() && j->first == js[i].id) nodes[i].info = m->pool.str(j->second);
    if (std::binary_search(signals.begin(), signals.end(), js[i].id)) nodes[i].info |= 1u << 31;
  }
  drop(js); std::sort(index.begin(), index.end());
  auto find = [&](int64_t id) { auto i = std::lower_bound(index.begin(), index.end(), std::pair{id, 0u}); return i != index.end() && i->first == id ? int64_t(i->second) : -1; };
  // 3. Edges. Remember the first and last edge piece of ways that take part in restrictions.
  std::sort(restr.begin(), restr.end(), [](auto& a, auto& b) { return a.via < b.via; });
  std::vector<int64_t> restrWays; for (auto& r : restr) { restrWays.push_back(r.from); restrWays.push_back(r.to); } std::sort(restrWays.begin(), restrWays.end());
  std::unordered_multimap<int64_t, uint32_t> restrEdges;
  // The shapes go to a file; they are only read once more, in order.
  struct Temp { std::string path; AppendFile f; ~Temp() { ::unlink(path.c_str()); } } shapes{m->dir + "/shapes", AppendFile(m->dir + "/shapes")};
  std::vector<RoadEdge> edges; std::string geom; uint64_t shaped = 0; std::vector<Pt> pts; double ringSum = 0;
  NodeStore::Cursor cur(store);
  eachWay([&](int64_t id, uint32_t attr, std::vector<int64_t> const& refs) {
    bool const watch = std::binary_search(restrWays.begin(), restrWays.end(), id); auto const& a = m->pool.attrs[attr];
    int64_t from = -1; int sig = 0; bool block = false; pts.clear(); Line ring;
    for (size_t i = 0; i < refs.size(); ++i) {
      Pt p; if (!cur.find(refs[i], p)) { from = -1; pts.clear(); block = false; sig = 0; continue; }
      if (a.flags & Roundabout) ring.push_back(p);
      pts.push_back(p); int64_t n = find(refs[i]);
      if (std::binary_search(blocked.begin(), blocked.end(), refs[i])) block = true;
      if (n < 0) { sig += std::binary_search(signals.begin(), signals.end(), refs[i]); continue; }
      if (from >= 0 && pts.size() > 1 && !block) {
        double len = 0, bend = 0; for (size_t k = 1; k < pts.size(); ++k) {
          double dx = double(pts[k].x) - pts[k - 1].x, dy = double(pts[k].y) - pts[k - 1].y; len += std::hypot(dx, dy);
          if (k > 1) { double ex = double(pts[k - 1].x) - pts[k - 2].x, ey = double(pts[k - 1].y) - pts[k - 2].y; bend += std::abs(std::atan2(ex * dy - ey * dx, ex * dx + ey * dy)); }
        }
        double const m0 = len * metresPerUnit(p.y);
        RoadEdge e{uint32_t(from), uint32_t(n), uint32_t(shaped + geom.size()), attr, uint32_t(std::clamp(m0 * 100, 1.0, 4e9)), uint8_t(std::min(sig, 15) << 4),
                   uint8_t(std::min(255.0, bend * 57.3 / std::max(m0, 50.0) * 100 / 4)), {bearingOf(pts.begin(), pts.end()), bearingOf(pts.rbegin(), pts.rend())}};  // curve: 4 degrees per 100 m
        putVarint(geom, pts.size() - 2); Pt q = pts[0];
        for (size_t k = 1; k + 1 < pts.size(); ++k) { putVarint(geom, zigzag(int64_t(pts[k].x) - q.x)); putVarint(geom, zigzag(int64_t(pts[k].y) - q.y)); q = pts[k]; }
        if (watch) restrEdges.emplace(id, uint32_t(edges.size()));
        edges.push_back(e);
        if (geom.size() > (1 << 20)) { shaped += geom.size(); shapes.f.append(geom); geom.clear(); if (shaped > 0xF0000000u) throw Error("region too large"); }
      }
      // A barrier standing exactly on a junction blocks this way there, on both sides.
      from = n; pts.assign(1, p); sig = 0; block = std::binary_search(blocked.begin(), blocked.end(), refs[i]);
    }
    if (ring.size() > 3 && ring.front() == ring.back()) ringSum += ringArea2(ring) > 0 ? 1 : -1;
  });
  shapes.f.append(geom); drop(geom);
  for (auto& r : restr) r.via = find(r.via);
  drop(index); if (!m->paths) store.forget(); drop(signals); drop(blocked); drop(junctions);
  // Renumber: nodes of one overlay cell become neighbours.
  std::vector<uint32_t> leafStart;
  {
    auto place = partition(nodes, edges, leafStart, th); std::vector<RoadNode> moved(nodes.size()); moved.back() = nodes.back();
    for (size_t i = 0; i < place.size(); ++i) moved[place[i]] = nodes[i];
    nodes.swap(moved); for (auto& e : edges) { e.from = place[e.from]; e.to = place[e.to]; } for (auto& x : restr) if (x.via >= 0) x.via = place[size_t(x.via)];
  }
  // 4. Sort edges by start node, adjacency, restrictions.
  std::vector<uint32_t> order(edges.size()), place(edges.size()); for (uint32_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return edges[a].from < edges[b].from; });
  for (uint32_t i = 0; i < order.size(); ++i) place[order[i]] = i;
  for (uint32_t i = 0; i < order.size(); ++i) {  // moved in place, round by round
    if (order[i] == i) continue;
    RoadEdge const first = edges[i]; uint32_t k = i; while (order[k] != i) { uint32_t const from = order[k]; edges[k] = edges[from]; order[k] = k; k = from; } edges[k] = first; order[k] = k;
  }
  drop(order);
  std::vector<uint32_t> halves(edges.size() * 2);
  for (auto const& e : edges) { ++nodes[e.from].firstHalf; ++nodes[e.to].firstHalf; }
  { uint32_t sum = 0; for (auto& n : nodes) { uint32_t c = n.firstHalf; n.firstHalf = sum; sum += c; } std::vector<uint32_t> fill(nodes.size()); for (size_t i = 0; i < nodes.size(); ++i) fill[i] = nodes[i].firstHalf;
    for (uint32_t i = 0; i < edges.size(); ++i) { halves[fill[edges[i].from]++] = i * 2; halves[fill[edges[i].to]++] = i * 2 + 1; } }
  std::vector<Ban> bans;
  for (auto const& r : restr) {
    int64_t v = r.via; if (v < 0) continue;
    std::vector<uint32_t> fromH, toH;
    auto collect = [&](int64_t way, bool arriving, std::vector<uint32_t>& o) { auto [a, b] = restrEdges.equal_range(way); for (; a != b; ++a) { uint32_t e = place[a->second]; if (edges[e].from == uint32_t(v)) o.push_back(e * 2 + arriving); if (edges[e].to == uint32_t(v)) o.push_back(e * 2 + !arriving); } };
    collect(r.from, true, fromH); collect(r.to, false, toH); if (fromH.empty() || toH.empty()) continue;
    for (uint32_t f : fromH) {
      if (!r.only) { for (uint32_t t : toH) bans.push_back({f, t}); continue; }
      for (uint32_t k = nodes[size_t(v)].firstHalf; k < nodes[size_t(v) + 1].firstHalf; ++k) if (std::find(toH.begin(), toH.end(), halves[k]) == toH.end() && (halves[k] >> 1) != (f >> 1)) bans.push_back({f, halves[k]});
    }
  }
  std::sort(bans.begin(), bans.end()); bans.erase(std::unique(bans.begin(), bans.end()), bans.end());
  // 5. Mark roads that cannot be reached from, or cannot reach, the main network (Tarjan, without recursion).
  {
    size_t const n = nodes.size() - 1; std::vector<uint32_t> low(n, 0), num(n, 0), comp(n, UINT32_MAX), stack, compSize; struct F { uint32_t v, k; }; std::vector<F> call; uint32_t cnt = 0;
    auto open = [&](uint32_t h) { return m->pool.attrs[edges[h >> 1].attr].flags & (h & 1 ? Backward : Forward); };
    for (uint32_t s = 0; s < n; ++s) if (!num[s]) {
      call.push_back({s, nodes[s].firstHalf}); num[s] = low[s] = ++cnt; stack.push_back(s);
      while (!call.empty()) {
        auto& f = call.back();
        if (f.k < nodes[f.v + 1].firstHalf) {
          uint32_t h = halves[f.k++]; if (!open(h)) continue; uint32_t t = h & 1 ? edges[h >> 1].from : edges[h >> 1].to;
          if (!num[t]) { num[t] = low[t] = ++cnt; stack.push_back(t); call.push_back({t, nodes[t].firstHalf}); } else if (comp[t] == UINT32_MAX) low[f.v] = std::min(low[f.v], num[t]);
        } else {
          uint32_t v = f.v; call.pop_back(); if (!call.empty()) low[call.back().v] = std::min(low[call.back().v], low[v]);
          if (low[v] == num[v]) { uint32_t c = uint32_t(compSize.size()), sz = 0, t; do { t = stack.back(); stack.pop_back(); comp[t] = c; ++sz; } while (t != v); compSize.push_back(sz); }
        }
      }
    }
    uint32_t big = 0; for (uint32_t s : compSize) big = std::max(big, s);
    for (auto& e : edges) if (comp[e.from] != comp[e.to] || compSize[comp[e.from]] < std::max(100u, big / 50)) e.flags |= Island;
  }
  // 6. Which roads pass a map cell, for finding the road next to a position.
  std::vector<CellEdge> cells; MappedFile const shapeFile(shapes.path); SV const shape(reinterpret_cast<char const*>(shapeFile.data()), shapeFile.size());
  for (uint32_t i = 0; i < edges.size(); ++i) {
    Reader r(shape.substr(edges[i].geom)); size_t k = size_t(r.varint()); Pt p{nodes[edges[i].from].x, nodes[edges[i].from].y}, last{nodes[edges[i].to].x, nodes[edges[i].to].y}; size_t const first = cells.size();
    auto add = [&](Pt q) { CellEdge c{cellOf(q), i}; if (std::find(cells.begin() + long(first), cells.end(), c) == cells.end()) cells.push_back(c); };
    add(p);
    for (size_t j = 0; j <= k; ++j) {
      Pt q = last; if (j < k) { q.x = int32_t(p.x + r.svarint()); q.y = int32_t(p.y + r.svarint()); }
      int steps = int(std::max(std::abs(q.x - p.x), std::abs(q.y - p.y)) >> (kCellShift - 2));
      for (int s = 1; s <= steps; ++s) add({int32_t(p.x + (int64_t(q.x) - p.x) * s / (steps + 1)), int32_t(p.y + (int64_t(q.y) - p.y) * s / (steps + 1))});
      add(q); p = q;
    }
  }
  std::sort(cells.begin(), cells.end());
  std::vector<RoadMeta> meta{{uint32_t(nodes.size() - 1), uint32_t(edges.size()), uint32_t(m->pool.attrs.size()), ringSum > 0 ? 1u : 0u}};  // roundabouts run clockwise where people drive on the left
  drop(place); drop(restrEdges);
  // Written and given back at once; the rest reads from the file, which the system may drop from memory at any time.
  auto name = [&](char const* n) { std::string s(n); if (m->paths) s[0] = 'p'; return s; };
  auto put = [&](char const* n0, auto& v) { std::string const n = name(n0); out.addSection(n, bytesOf(v)); drop(v); };
  RoadMeta const kept = meta[0]; { std::vector<uint32_t> timed; if (!m->paths) for (uint32_t i = 0; i < edges.size(); ++i) if (auto const& a = m->pool.attrs[edges[i].attr]; a.minutes && a.cls != Ferry && a.cls != CarTrain) timed.push_back(i); if (!timed.empty()) put("rtimed", timed); }
  put("rmeta", meta); put("rnodes", nodes); put("rhalf", halves); put("redges", edges); put("rattr", m->pool.attrs); put("rban", bans); put("rcells", cells);
  out.addSection(name("rgeom"), shape); out.addSection(name("rstr"), m->pool.data()); m->pool.clear(); if (m->paths) return;  // trips are short: no shortcuts needed
  MappedFile const back(out.path()); auto get = [&]<class T>(char const* n, std::span<T const>& s) { auto d = out.saved(back, n); s = {reinterpret_cast<T const*>(d.data()), d.size() / sizeof(T)}; };
  trimMemory(); Roads r; r.meta = kept; get("rnodes", r.nodes); get("rhalf", r.halves); get("redges", r.edges); get("rattr", r.attrs); get("rban", r.bans);
  buildOverlay(r, leafStart, out, std::min(th, 4u));  // each worker needs its own search memory
}

// ---- read side ----
template <class T> static std::span<T const> spanOf(SV d) {
  if (d.size() % sizeof(T) || reinterpret_cast<uintptr_t>(d.data()) % alignof(T)) throw Error("damaged road data");
  return {reinterpret_cast<T const*>(d.data()), d.size() / sizeof(T)};
}
Roads::Roads(Pack const& pack, bool paths) {
  struct { Pack const& p; bool paths; SV section(char const* n) const { std::string s(n); if (paths) s[0] = 'p'; return p.section(s); } } const p{pack, paths};
  auto mm = spanOf<RoadMeta>(p.section("rmeta")); if (mm.empty()) return;
  meta = mm[0]; nodes = spanOf<RoadNode>(p.section("rnodes")); halves = spanOf<uint32_t>(p.section("rhalf")); edges = spanOf<RoadEdge>(p.section("redges"));
  attrs = spanOf<RoadAttr>(p.section("rattr")); bans = spanOf<Ban>(p.section("rban")); cells = spanOf<CellEdge>(p.section("rcells")); timed = spanOf<uint32_t>(p.section("rtimed")); m_geom = p.section("rgeom"); m_str = p.section("rstr");
  if (nodes.size() != size_t(meta.nodes) + 1 || edges.size() != meta.edges || halves.size() != edges.size() * 2 || attrs.size() != meta.attrs) throw Error("damaged road data");
}
SV Roads::str(uint32_t off) const { if (!off) return {}; if (off >= m_str.size()) throw Error("damaged road data"); Reader r(m_str.substr(off)); return r.lenBytes(); }
bool Roads::banned(Half a, Half b) const { return std::binary_search(bans.begin(), bans.end(), Ban{a, b}); }
void Roads::shape(Half h, std::vector<Pt>& out, bool skipFirst) const {
  auto const& e = edges[h >> 1]; size_t const at = out.size(); Pt p{nodes[e.from].x, nodes[e.from].y}; out.push_back(p);
  if (e.geom >= m_geom.size()) throw Error("damaged road data");
  Reader r(m_geom.substr(e.geom)); for (uint64_t k = r.varint(); k--;) { p.x = int32_t(p.x + r.svarint()); p.y = int32_t(p.y + r.svarint()); out.push_back(p); }
  out.push_back({nodes[e.to].x, nodes[e.to].y});
  if (h & 1) std::reverse(out.begin() + long(at), out.end());
  if (skipFirst) out.erase(out.begin() + long(at));
}
}  // namespace viaro
