#include "traffic.h"
#include "geom.h"
#include <algorithm>
#include <ctime>
#include <charconv>
#include <cmath>
#include <map>
namespace viaro {
using SV = std::string_view;
char const* const kTroubleNames[] = {"jam", "slow", "accident", "closure", "lane_closed", "roadworks", "obstacle", "people", "animals", "wrong_way", "slippery", "fog", "danger"};

namespace {
int toInt(SV s) { int v = 0; if (!s.empty() && s[0] == '+') s.remove_prefix(1); std::from_chars(s.data(), s.data() + s.size(), v); return v; }

// Rows of a ';' separated table, columns by name.
template <class F> void table(std::string const& path, std::vector<SV> const& want, F&& row) {
  MappedFile f(path); SV s(reinterpret_cast<char const*>(f.data()), f.size()); if (s.starts_with("\xef\xbb\xbf")) s.remove_prefix(3);
  std::vector<SV> cols; std::vector<size_t> at; std::vector<SV> out(want.size()); bool head = true;
  while (!s.empty()) {
    size_t e = s.find('\n'); SV line = s.substr(0, e); s = e == SV::npos ? SV{} : s.substr(e + 1); if (line.ends_with('\r')) line.remove_suffix(1); if (line.empty()) continue;
    cols.clear(); for (;;) { size_t c = line.find(';'); cols.push_back(line.substr(0, c)); if (c == SV::npos) break; line = line.substr(c + 1); }
    if (head) { head = false; for (SV w : want) { auto i = std::find(cols.begin(), cols.end(), w); if (i == cols.end()) throw Error("location table has no column " + std::string(w)); at.push_back(size_t(i - cols.begin())); } continue; }
    for (size_t i = 0; i < at.size(); ++i) out[i] = at[i] < cols.size() ? cols[at[i]] : SV{};
    row(out);
  }
}
}  // namespace

TmcTable::TmcTable(std::string const& dir) {
  std::unordered_map<int, int> nameOf, segRoad; std::unordered_map<int, uint32_t> names; std::unordered_map<int, std::string> number; std::unordered_map<std::string, uint32_t> pool;
  auto keep = [&](std::string const& s) { if (s.empty()) return 0u; auto [i, fresh] = pool.try_emplace(s, uint32_t(m_text.size())); if (fresh) m_text.push_back(s); return i->second; };
  table(dir + "/NAMES.DAT", {"NID", "NAME"}, [&](auto& c) { names.emplace(toInt(c[0]), keep(std::string(c[1]))); });  // the first language is the local one
  table(dir + "/ROADS.DAT", {"LCD", "ROADNUMBER"}, [&](auto& c) { number[toInt(c[0])] = c[1]; });
  table(dir + "/SEGMENTS.DAT", {"LCD", "ROADNUMBER", "ROA_LCD"}, [&](auto& c) { int l = toInt(c[0]); segRoad[l] = toInt(c[2]); if (!c[1].empty()) number[l] = c[1]; });
  table(dir + "/POINTS.DAT", {"LCD", "N1ID", "SEG_LCD", "ROA_LCD", "XCOORD", "YCOORD"}, [&](auto& c) {
    TmcPoint p; p.lon = toInt(c[4]) / 1e5; p.lat = toInt(c[5]) / 1e5; if (p.lat == 0 || std::abs(p.lat) > 85 || std::abs(p.lon) > 180) return;
    if (auto n = names.find(toInt(c[1])); n != names.end()) p.name = n->second;
    std::string road; if (int s = toInt(c[2])) { if (auto i = number.find(s); i != number.end()) road = i->second; if (road.empty()) if (auto i = segRoad.find(s); i != segRoad.end()) road = number[i->second]; }
    if (road.empty()) if (int r = toInt(c[3])) road = number[r];
    p.road = keep(road); m_points[toInt(c[0])] = p;
  });
  table(dir + "/POFFSETS.DAT", {"LCD", "NEG_OFF_LCD", "POS_OFF_LCD"}, [&](auto& c) { if (auto i = m_points.find(toInt(c[0])); i != m_points.end()) { i->second.back = toInt(c[1]); i->second.ahead = toInt(c[2]); } });
  if (m_points.empty()) throw Error("location table is empty");
}

double parseIsoTime(SV s) {
  auto digits = [&](size_t at, size_t n) { int v = 0; if (at + n > s.size()) return -1; for (size_t i = at; i < at + n; ++i) { if (s[i] < '0' || s[i] > '9') return -1; v = v * 10 + s[i] - '0'; } return v; };
  int const y = digits(0, 4), mo = digits(5, 2), d = digits(8, 2), h = digits(11, 2), mi = digits(14, 2), se = digits(17, 2);
  if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || mi < 0 || se < 0) return 0;
  int const a = mo <= 2 ? y - 1 : y; int const era = a / 400, yoe = a - era * 400, doy = (153 * (mo > 2 ? mo - 3 : mo + 9) + 2) / 5 + d - 1;
  double t = (era * 146097. + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600 + mi * 60 + se;
  size_t i = 19; while (i < s.size() && (s[i] == '.' || (s[i] >= '0' && s[i] <= '9'))) ++i;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) if (int zh = digits(i + 1, 2), zm = digits(i + 4, 2); zh >= 0) t -= (s[i] == '+' ? 1 : -1) * (zh * 3600 + std::max(zm, 0) * 60);
  return t;
}

namespace {
// Smallest XML reader that is enough: elements, attributes, text, the five entities and numbers. Prefixes are dropped.
class Xml {
public:
  explicit Xml(SV s) : m_s(s) {}
  std::vector<SV> path; SV name, attrs; std::string text;
  enum What { Open, Close, End };
  What next() {
    if (m_closeNow) { m_closeNow = false; return close(); }
    if (m_pop) { path.pop_back(); m_pop = false; }
    for (;;) {
      size_t const lt = m_s.find('<', m_i); if (lt == SV::npos) { if (!path.empty()) throw Error("traffic data is cut off"); return End; }
      text.append(m_s.substr(m_i, lt - m_i)); m_i = lt;
      if (skip("<!--", "-->") || skip("<?", "?>")) continue;
      if (m_s.substr(m_i).starts_with("<![CDATA[")) { size_t e = m_s.find("]]>", m_i); if (e == SV::npos) throw Error("traffic data is cut off"); text.append(m_s.substr(m_i + 9, e - m_i - 9)); m_i = e + 3; continue; }
      if (skip("<!", ">")) continue;
      size_t gt = m_i; char q = 0; while (++gt < m_s.size() && (q || m_s[gt] != '>')) { char c = m_s[gt]; if (q) { if (c == q) q = 0; } else if (c == '"' || c == '\'') q = c; }
      if (gt >= m_s.size()) throw Error("traffic data is cut off");
      SV t = m_s.substr(m_i + 1, gt - m_i - 1); m_i = gt + 1; if (t.starts_with('/')) return close();
      m_closeNow = t.ends_with('/'); if (m_closeNow) t.remove_suffix(1);
      size_t e = t.find_first_of(" \t\r\n"); name = local(t.substr(0, e)); attrs = e == SV::npos ? SV{} : t.substr(e); text.clear(); if (path.size() > 200) throw Error("traffic data is nested too deeply"); path.push_back(name); return Open;
    }
  }
  std::string attr(SV key) const {
    for (size_t i = 0; (i = attrs.find(key, i)) != SV::npos; i += key.size()) {
      if (i && attrs[i - 1] != ' ' && attrs[i - 1] != ':' && attrs[i - 1] != '\n' && attrs[i - 1] != '\t') continue;
      size_t j = i + key.size(); if (j + 1 >= attrs.size() || attrs[j] != '=') continue; size_t e = attrs.find(attrs[j + 1], j + 2); if (e != SV::npos) return std::string(local(attrs.substr(j + 2, e - j - 2)));
    }
    return {};
  }
  std::string value() const { std::string o; SV s = text; size_t a = s.find_first_not_of(" \t\r\n"); if (a == SV::npos) return o; s = s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
    for (size_t i = 0; i < s.size(); ++i) { if (s[i] != '&') { o += s[i]; continue; } size_t e = s.find(';', i); if (e == SV::npos || e - i > 8) { o += '&'; continue; } SV n = s.substr(i + 1, e - i - 1); i = e;
      if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "amp") o += '&'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\''; else o += ' '; }
    return o; }
  bool in(SV n) const { return std::find(path.begin(), path.end(), n) != path.end(); }
private:
  static SV local(SV n) { size_t c = n.rfind(':'); return c == SV::npos ? n : n.substr(c + 1); }
  What close() { if (path.empty()) throw Error("traffic data is damaged"); name = path.back(); m_pop = true; return Close; }
  bool skip(SV a, SV b) { if (!m_s.substr(m_i).starts_with(a)) return false; size_t e = m_s.find(b, m_i + a.size()); if (e == SV::npos) throw Error("traffic data is cut off"); m_i = e + b.size(); return true; }
  SV m_s; size_t m_i = 0; bool m_closeNow = false, m_pop = false;
};
bool any(SV v, std::initializer_list<SV> l) { return std::find(l.begin(), l.end(), v) != l.end(); }
}  // namespace

std::vector<ParsedSituation> parseSituations(SV xml) {
  std::vector<ParsedSituation> out; Xml x(xml); ParsedSituation s; int rank = 0; bool fault = false; std::string comment, lang; std::string de, fr, it; double from = 0; bool open = false;
  struct Rec { std::string type; bool car = true, vehicles = false; int primary = 0, secondary = 0; bool both = false, positive = true; } rec; bool first = true;
  // The strongest record names the whole situation.
  auto is = [&](Trouble t, int r) { if (r > rank) { rank = r; s.incident.kind = t; } };
  int mgmtClosed = 0;
  for (;;) {
    auto w = x.next(); if (w == Xml::End) break;
    if (w == Xml::Open) {
      if (x.name == "Fault") fault = true;
      if (x.name == "situation") { s = {}; s.incident.id = x.attr("id"); rank = 0; first = true; open = false; }
      else if (x.name == "situationRecord") { rec = {}; rec.type = x.attr("type"); mgmtClosed = 0; }
      else if (x.name == "generalPublicComment") { comment.clear(); de.clear(); fr.clear(); it.clear(); }
      else if (x.name == "value" && x.in("generalPublicComment")) lang = x.attr("lang");
      continue;
    }
    std::string const v = x.value(); SV const n = x.name; auto& i = s.incident; x.text.clear();
    if (n == "situation") { if (!i.id.empty() && (s.revoked || i.from)) { if (open) i.periods.clear(); out.push_back(std::move(s)); } s = {}; }
    else if (n == "situationRecord") {
      if (mgmtClosed && (!rec.vehicles || rec.car)) is(Trouble::Closure, 100); else if (mgmtClosed) is(Trouble::Danger, 1);
      if (rec.type == "Accident") is(Trouble::Accident, 80);
      else if (any(rec.type, {"MaintenanceWorks", "ConstructionWorks", "Roadworks"})) is(Trouble::Roadworks, 40);
      else if (rec.type == "AnimalPresenceObstruction") is(Trouble::Animals, 75);
      else if (any(rec.type, {"GeneralObstruction", "VehicleObstruction", "EnvironmentalObstruction", "InfrastructureDamageObstruction"})) is(Trouble::Obstacle, 60);
      else if (any(rec.type, {"WeatherRelatedRoadConditions", "NonWeatherRelatedRoadConditions"})) is(Trouble::Slippery, 45);
      if (!i.from && rec.primary) {  // flow goes from the secondary to the primary location
        i.both = rec.both; i.positive = rec.positive; i.to = rec.primary; i.from = rec.secondary ? rec.secondary : rec.primary;
      }
      first = false;
    }
    else if (n == "specificLocation") { int c = toInt(v); bool sec = false; for (SV p : x.path) sec |= p.find("Secondary") != SV::npos; (sec ? rec.secondary : rec.primary) = c; }
    else if (n == "alertCDirectionCoded") { rec.both = v == "both" || v == "unknown"; rec.positive = v != "negative"; }
    else if (n == "cancel") s.revoked |= v == "true";
    else if (n == "overallStartTime") { double t = parseIsoTime(v); if (first) i.start = t; }
    else if (n == "overallEndTime") { double t = parseIsoTime(v); if (first) i.end = t; }
    else if (n == "startOfPeriod") from = parseIsoTime(v);
    else if (n == "endOfPeriod") { if (first && from) i.periods.push_back({from, parseIsoTime(v)}); from = 0; }
    else if (n == "value" && first && v == "untilFurtherNotice") open = true;  // the period is only a forecast
    else if (n == "value" && x.in("generalPublicComment")) { if (lang.starts_with("de")) de = v; else if (lang.starts_with("fr")) fr = v; else if (lang.starts_with("it")) it = v; }
    else if (n == "commentType") comment = v;
    else if (n == "generalPublicComment") { if (comment == "description" && i.de.empty()) { i.de = de; i.fr = fr; i.it = it; } }
    else if (n == "delayTimeValue") { double d = 0; std::from_chars(v.data(), v.data() + v.size(), d); if (d > 0 && d <= 6 * 3600) i.delay = std::max(i.delay, int(d)); }
    else if (n == "abnormalTrafficType") { if (any(v, {"stationaryTraffic", "queuingTraffic", "stopAndGo"})) is(Trouble::Jam, 70); else if (any(v, {"slowTraffic", "heavyTraffic"})) is(Trouble::Slow, 50); }
    else if (n == "roadOrCarriagewayOrLaneManagementType") { if (any(v, {"roadClosed", "carriagewayClosures", "closedPermanentlyForTheWinter"})) mgmtClosed = 1; else if (any(v, {"laneClosures", "narrowLanes", "singleAlternateLineTraffic", "contraflow"})) is(Trouble::LaneClosed, 42); }
    else if (n == "vehicleType") { if (!rec.vehicles) rec.car = false; rec.vehicles = true; rec.car |= any(v, {"car", "anyVehicle", "motorVehicle", "allVehicles"}); }
    else if (n == "causeType") { if (v == "accident") is(Trouble::Accident, 65); }
    else if (n == "obstructionType" || n == "poorEnvironmentType" || n == "value") {  // values outside the standard come as extensions
      if (any(v, {"peopleOnRoadway", "childrenOnRoadway", "cyclistsOnRoadway"})) is(Trouble::People, 78);
      else if (any(v, {"animalsOnTheRoad", "largeAnimalsOnTheRoad"})) is(Trouble::Animals, 75);
      else if (v.find("fog") != std::string::npos || v.find("Fog") != std::string::npos) is(Trouble::Fog, 46);
      else if (any(v, {"vehicleOnWrongCarriageway", "wrongWayDriver", "vehiclesOnWrongCarriageway"})) is(Trouble::WrongWay, 120);
    }
  }
  if (fault) throw Error("the traffic service answered with an error");
  return out;
}

namespace {
double toDouble(SV s) { double v = 0; if (!s.empty() && s[0] == '+') s.remove_prefix(1); std::from_chars(s.data(), s.data() + s.size(), v); return std::isfinite(v) ? v : 0; }
bool placeOk(double la, double lo) { return std::isfinite(la) && std::isfinite(lo) && std::abs(la) <= 85 && std::abs(lo) <= 180 && (la != 0 || lo != 0); }
// Belgian Lambert 72 to WGS 84: conic projection on the ellipsoid of 1924, then a shift between the two ellipsoids. Good to a few metres.
std::pair<double, double> fromLambert72(double x, double y) {
  double const n = .7716421928, f = 1.81329763, a = 6378388, e = .08199188998, x0 = 150000.01256, y0 = 5400088.4378, lon0 = 4.367486666666666 / 57.29577951308232;
  double const dx = x - x0, dy = y0 - y, r = std::hypot(dx, dy), t = std::pow(r / (a * f), 1 / n), lon = std::atan2(dx, dy) / n + lon0; double lat = 1.5707963267948966 - 2 * std::atan(t);
  for (int i = 0; i < 6; ++i) lat = 1.5707963267948966 - 2 * std::atan(t * std::pow((1 - e * std::sin(lat)) / (1 + e * std::sin(lat)), e / 2));
  double const h = 100, da = -251, df = -.000014192702, ee = e * e, f0 = 1 / 297., sla = std::sin(lat), cla = std::cos(lat), slo = std::sin(lon), clo = std::cos(lon), rn = a / std::sqrt(1 - ee * sla * sla), rm = a * (1 - ee) / std::pow(1 - ee * sla * sla, 1.5), X = -125.8, Y = 79.9, Z = -100.5;
  double const dla = (-X * sla * clo - Y * sla * slo + Z * cla + da * (rn * ee * sla * cla) / a + df * (rm / (1 - f0) + rn * (1 - f0)) * sla * cla) / (rm + h), dlo = (-X * slo + Y * clo) / ((rn + h) * cla);
  return {(lat + dla) * 57.29577951308232, (lon + dlo) * 57.29577951308232};
}
}  // namespace

// Every record stands for itself: in these countries one situation has records at different places.
std::vector<Incident> parsePlaced(SV xml, bool lambert) {
  std::vector<Incident> out; Xml x(xml); std::string sit, lang; Incident i; int rank = 0; size_t firstOf = 0; std::vector<int> ranks;
  bool car = true, vehicles = false, limits = false, closed = false, ramp = false, open = false, seenDir = false, off = false; double from = 0, la = 0; std::pair<double, double> a{}, b{}, one{}; std::vector<std::pair<double, double>> line;
  auto is = [&](Trouble t, int r) { if (r > rank) { rank = r; i.kind = t; } };
  auto fix = [&](double p, double q) { return lambert ? fromLambert72(p, q) : std::pair{p, q}; };
  for (;;) {
    auto w = x.next(); if (w == Xml::End) break;
    if (w == Xml::Open) {
      if (x.name == "Fault") throw Error("the traffic service answered with an error");
      if (x.name == "situation") { sit = x.attr("id"); firstOf = out.size(); ranks.clear(); }
      else if (x.name == "situationRecord") {
        i = {}; i.id = x.attr("id"); if (i.id.empty()) i.id = sit; rank = 0; car = true; vehicles = limits = closed = ramp = open = seenDir = off = false; from = 0; a = b = one = {}; line.clear();
        std::string const t = x.attr("type");
        if (t == "Accident") is(Trouble::Accident, 80); else if (any(t, {"MaintenanceWorks", "ConstructionWorks", "Roadworks"})) is(Trouble::Roadworks, 40); else if (t == "AnimalPresenceObstruction") is(Trouble::Animals, 75);
        else if (any(t, {"GeneralObstruction", "VehicleObstruction", "EnvironmentalObstruction", "InfrastructureDamageObstruction"})) is(Trouble::Obstacle, 60);
        else if (any(t, {"WeatherRelatedRoadConditions", "NonWeatherRelatedRoadConditions"})) is(Trouble::Slippery, 45);
      }
      else if (x.name == "value") lang = x.attr("lang");
      continue;
    }
    std::string const v = x.value(); SV const n = x.name; x.text.clear();
    if (n == "situationRecord") {
      if (off || (vehicles && !car) || (limits && !vehicles)) continue;  // over, or only for lorries
      if (closed) { if (ramp) continue; is(Trouble::Closure, 100); }
      if (!rank) continue; if (open) i.periods.clear(); if (!seenDir && line.size() < 2) i.both = true;
      if (line.size() > 1) i.lines.push_back(line); else if (placeOk(a.first, a.second) && placeOk(b.first, b.second) && a != b) { i.lines.push_back({a, b}); i.reach = 60; }
      else { auto const p = placeOk(one.first, one.second) ? one : placeOk(b.first, b.second) ? b : a; if (!placeOk(p.first, p.second)) continue; i.lines.push_back({p}); i.reach = 45; }
      // Several records say the same about one place: the strongest stays.
      auto const p = i.lines[0][0]; bool less = false; for (size_t k = firstOf; k < out.size() && !less;) { auto const q = out[k].lines[0][0]; if (std::hypot((p.first - q.first) * 111200, (p.second - q.second) * 111200 * std::cos(p.first / 57.3)) > 600) { ++k; continue; }
        if (ranks[k - firstOf] >= rank) less = true; else { out.erase(out.begin() + long(k)); ranks.erase(ranks.begin() + long(k - firstOf)); } }
      if (!less) { out.push_back(std::move(i)); ranks.push_back(rank); }
      continue;
    }
    if (!x.in("situationRecord")) continue;
    if (n == "latitude") la = toDouble(v);
    else if (n == "longitude") { auto const p = fix(la, toDouble(v)); (x.in("to") ? b : x.in("from") ? a : one) = p; }
    else if (n == "posList") { if (line.empty()) { SV s = v; double k = 0; bool half = false; while (!s.empty() && line.size() < 5000) { size_t const e = s.find_first_of(" \t\r\n"); if (e != 0) { double const d = toDouble(s.substr(0, e)); if (half) { auto const p = fix(k, d); if (placeOk(p.first, p.second)) line.push_back(p); } k = d; half = !half; } if (e == SV::npos) break; s.remove_prefix(e + 1); } } }
    else if (n == "tpegDirection" || n == "alertCDirectionCoded" || n == "directionOnLinearSection") {
      static constexpr std::pair<SV, int> kDir[] = {{"northBound", 0}, {"northEastBound", 45}, {"eastBound", 90}, {"southEastBound", 135}, {"southBound", 180}, {"southWestBound", 225}, {"westBound", 270}, {"northWestBound", 315}};
      seenDir = true; if (v == "both" || v == "bothWays" || v == "allDirections" || (v == "unknown" && line.empty())) i.both = true; for (auto [k, d] : kDir) if (v == k) i.heading = d;
    }
    else if (n == "carriageway") { if (any(v, {"exitSlipRoad", "entrySlipRoad", "slipRoads", "connectingCarriageway", "parallelCarriageway", "serviceRoad", "leftHandParallelCarriageway", "rightHandParallelCarriageway", "roundabout"})) ramp = true; }
    else if ((n == "roadNumber" || n == "roadName") && i.road.empty()) i.road = v;
    else if (n == "cancel" || n == "end") off |= v == "true";
    else if (n == "validityStatus") off |= v == "suspended" || v == "planned";
    else if (n == "overallStartTime") i.start = parseIsoTime(v);
    else if (n == "overallEndTime") i.end = parseIsoTime(v);
    else if (n == "startOfPeriod") from = parseIsoTime(v);
    else if (n == "endOfPeriod") { if (from) i.periods.push_back({from, parseIsoTime(v)}); from = 0; }
    else if (n == "value" && x.in("generalPublicComment") && i.text.empty() && v.size() > 25) i.text = v.substr(0, 600);
    else if (n == "delayTimeValue") { double const d = toDouble(v); if (d > 0 && d <= 6 * 3600) i.delay = std::max(i.delay, int(d)); }
    else if (n == "abnormalTrafficType") { if (any(v, {"stationaryTraffic", "queuingTraffic", "stopAndGo"})) is(Trouble::Jam, 70); else if (any(v, {"slowTraffic", "heavyTraffic"})) is(Trouble::Slow, 50); }
    else if (n == "roadOrCarriagewayOrLaneManagementType") { if (any(v, {"roadClosed", "carriagewayClosures", "closedPermanentlyForTheWinter"})) closed = true; else if (any(v, {"laneClosures", "narrowLanes", "singleAlternateLineTraffic", "contraflow"})) is(Trouble::LaneClosed, 42); }
    else if (n == "vehicleType") { if (!vehicles) car = false; vehicles = true; car |= any(v, {"car", "anyVehicle", "motorVehicle", "allVehicles"}); }
    else if (n == "grossVehicleWeight" || n == "vehicleHeight" || n == "vehicleWidth" || n == "vehicleLength" || n == "vehicleUsage" || n == "loadType") limits = true;
    else if (n == "causeType" && v == "accident") is(Trouble::Accident, 65);
    else if (n == "obstructionType" || n == "poorEnvironmentType" || n == "vehicleObstructionType" || n == "abnormalTrafficExtensionType") {
      if (any(v, {"peopleOnRoadway", "childrenOnRoadway", "cyclistsOnRoadway"})) is(Trouble::People, 78); else if (any(v, {"animalsOnTheRoad", "largeAnimalsOnTheRoad"})) is(Trouble::Animals, 75);
      else if (v.find("fog") != std::string::npos || v.find("Fog") != std::string::npos) is(Trouble::Fog, 46); else if (any(v, {"vehicleOnWrongCarriageway", "wrongWayDriver", "vehiclesOnWrongCarriageway"})) is(Trouble::WrongWay, 120);
    }
  }
  return out;
}
std::vector<Incident> parseLines(SV s) {
  std::vector<Incident> out;
  while (!s.empty()) {
    size_t const e = s.find('\n'); SV l = s.substr(0, e); s = e == SV::npos ? SV{} : s.substr(e + 1); SV c[11]; int n = 0; while (n < 11) { size_t const t = l.find('\t'); c[n++] = l.substr(0, t); if (t == SV::npos) break; l = l.substr(t + 1); }
    if (n < 11) continue; Incident i; i.id = c[0]; auto k = std::find(std::begin(kTroubleNames), std::end(kTroubleNames), c[1]); if (k == std::end(kTroubleNames)) continue; i.kind = Trouble(k - std::begin(kTroubleNames));
    i.start = toDouble(c[2]); i.end = toDouble(c[3]); i.delay = std::clamp(toInt(c[4]), 0, 6 * 3600); i.both = c[5] == "1"; i.whole = c[5] == "2"; i.road = c[7]; i.text = c[8]; i.reach = std::clamp(toDouble(c[9]), 20.0, 200.0);
    for (SV p = c[6]; !p.empty();) { size_t const t = p.find(','); SV q = p.substr(0, t); p = t == SV::npos ? SV{} : p.substr(t + 1); if (size_t const m = q.find('-'); m != SV::npos) i.periods.push_back({toDouble(q.substr(0, m)), toDouble(q.substr(m + 1))}); }
    for (SV g = c[10]; !g.empty();) { size_t const t = g.find(';'); SV one = g.substr(0, t); g = t == SV::npos ? SV{} : g.substr(t + 1); i.lines.emplace_back();
      while (!one.empty()) { size_t const b = one.find(' '); SV q = one.substr(0, b); one = b == SV::npos ? SV{} : one.substr(b + 1); if (size_t const m = q.find(','); m != SV::npos) { double const la = toDouble(q.substr(0, m)), lo = toDouble(q.substr(m + 1)); if (placeOk(la, lo)) i.lines.back().push_back({la, lo}); } }
      if (i.lines.back().empty()) i.lines.pop_back(); }
    if (!i.id.empty() && !i.lines.empty()) out.push_back(std::move(i));
  }
  return out;
}
size_t Traffic::put(std::string const& source, std::vector<Incident> l) {
  for (auto& i : l) { i.source = source; i.id = source + ":" + i.id; } std::lock_guard g(m_m); std::erase_if(m_placed, [&](auto const& i) { return i.source == source; }); size_t const n = l.size(); for (auto& i : l) m_placed.push_back(std::move(i)); return n;
}
size_t Traffic::feedDatex(std::string const& source, SV xml, bool lambert) { return put(source, parsePlaced(xml, lambert)); }
size_t Traffic::feedLines(std::string const& source, SV text) { return put(source, parseLines(text)); }

bool Incident::active(double now) const {
  if (start && start > now + 900) return false;
  if (end && end < now) return false;
  if (periods.empty()) return true;
  for (auto const& [a, b] : periods) if (a <= now + 900 && (!b || b > now)) return true;
  return false;
}

size_t Traffic::feed(SV xml, bool full) {
  auto l = parseSituations(xml); std::lock_guard g(m_m); if (full) m_all.clear();
  for (auto& s : l) { std::string id = s.incident.id; if (s.revoked) m_all.erase(id); else m_all[id] = std::move(s.incident); }
  double const old = double(std::time(nullptr)) - 86400; std::erase_if(m_all, [&](auto const& x) { return x.second.end > 0 && x.second.end < old; });  // over for a day
  return m_all.size();
}
std::shared_ptr<TrafficNow const> Traffic::now(double time) const {
  std::lock_guard g(m_m); if (!m_table && m_placed.empty()) return nullptr;
  auto t = std::make_shared<TrafficNow>(); t->table = m_table; t->time = time; for (auto const& [id, i] : m_all) if (i.active(time)) t->list.push_back(i);
  for (auto const& i : m_placed) if (i.active(time)) t->list.push_back(i);
  std::sort(t->list.begin(), t->list.end(), [](auto& a, auto& b) { return a.id < b.id; }); return t;
}

int lostSeconds(Incident const& i, double metres) {
  if (i.kind == Trouble::Closure) return 4 * 3600;
  if (i.delay) return i.delay;
  double const s = metres / 1000 * 60;  // a minute per kilometre is a crawl next to a motorway's 30 seconds
  if (i.kind == Trouble::Jam) return int(std::clamp(s * 2, 240.0, 900.0));
  if (i.kind == Trouble::Slow) return int(std::clamp(s, 60.0, 300.0));
  return 0;
}

namespace {
// Messages with coordinates: where their line runs along the route, in its direction.
void placed(TrafficNow const& t, Guide const& g, std::vector<OnRoute>& out) {
  if (std::none_of(t.list.begin(), t.list.end(), [](auto const& i) { return !i.lines.empty(); })) return;
  double const mpu = metresPerUnit(g.pts[g.pts.size() / 2].y); int32_t const cell = std::max(1, int32_t(250 / mpu)); auto key = [&](int32_t x, int32_t y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); };
  std::unordered_map<uint64_t, std::vector<uint32_t>> grid;  // pieces of the route by place
  for (uint32_t i = 1; i < g.pts.size(); ++i) { double const dx = double(g.pts[i].x) - g.pts[i - 1].x, dy = double(g.pts[i].y) - g.pts[i - 1].y; int const n = 1 + int(std::hypot(dx, dy) / cell * 2); uint64_t last = 0;
    for (int k = 0; k <= n; ++k) { uint64_t const c = key(int32_t(g.pts[i - 1].x + dx * k / n) / cell, int32_t(g.pts[i - 1].y + dy * k / n) / cell); if (k && c == last) continue; last = c; grid[c].push_back(i); } }
  auto find = [&](std::pair<double, double> const& q, double reach, int heading) {
    if (!placeOk(q.first, q.second)) return -1.0; Pt const p = project(q.first, q.second); double best = reach * reach / (metresPerUnit(p.y) * metresPerUnit(p.y)), at = -1;
    for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) if (auto c = grid.find(key(p.x / cell + dx, p.y / cell + dy)); c != grid.end()) for (uint32_t i : c->second) {
      double const ax = g.pts[i - 1].x, ay = g.pts[i - 1].y, vx = g.pts[i].x - ax, vy = g.pts[i].y - ay, l = vx * vx + vy * vy, u = l > 0 ? std::clamp(((p.x - ax) * vx + (p.y - ay) * vy) / l, 0.0, 1.0) : 0, ex = p.x - ax - u * vx, ey = p.y - ay - u * vy, d = ex * ex + ey * ey;
      if (d >= best || (heading >= 0 && l > 0 && std::abs(std::remainder(std::atan2(vx, -vy) * 57.29578 - heading, 360)) > 100)) continue;
      best = d; at = g.dist[i - 1] + u * (g.dist[i] - g.dist[i - 1]); }
    return at;
  };
  auto digits = [](SV v) { while (!v.empty() && (v[0] < '0' || v[0] > '9')) v.remove_prefix(1); return v; };
  auto sameRoad = [&](Incident const& i, double at) {  // another road close by does not count
    if (digits(i.road).empty()) return true; auto const& s = g.stretch(at); if (s.ref.empty()) return s.cls > TrunkLink ? i.road[0] != 'A' : true;
    for (SV z = s.ref; !z.empty();) { size_t const c = z.find(';'); if (digits(z.substr(0, c)) == digits(i.road)) return true; z = c == SV::npos ? SV{} : z.substr(c + 1); } return false;
  };
  for (uint32_t n = 0; n < t.list.size(); ++n) {
    auto const& in = t.list[n]; double lo = 1e18, hi = -1;
    for (auto const& l : in.lines) {
      if (l.empty()) continue;
      if (l.size() == 1) { double const at = find(l[0], in.reach, in.heading); if (at >= 0 && sameRoad(in, at)) { lo = std::min(lo, at); hi = std::max(hi, at); } continue; }
      double all = 0; std::vector<double> len{0}; for (size_t i = 1; i < l.size(); ++i) { all += std::hypot((l[i].first - l[i - 1].first) * 111200, (l[i].second - l[i - 1].second) * 111200 * std::cos(l[i].first / 57.29578)); len.push_back(all); }
      if (!std::isfinite(all)) continue;
      if (l.size() == 2 && all > 150) {  // only the ends are known
        double const a = find(l[0], in.reach, -1), e = find(l[1], in.reach, -1); if (a < 0 || e < 0) continue; double const x = std::min(a, e), y = std::max(a, e); if ((e < a && !in.both) || y - x > all * 1.7 + 500 || !sameRoad(in, (x + y) / 2)) continue;
        lo = std::min(lo, x); hi = std::max(hi, y); continue; }
      int const steps = std::clamp(int(all / 100), 4, 80); int up = 0, down = 0, hits = 0, first = -1, last = -1; double was = -1, x = 1e18, y = -1; size_t k = 1;
      for (int j = 0; j <= steps; ++j) { double const w = all * j / steps; while (k + 1 < len.size() && len[k] < w) ++k; double const q = len[k] > len[k - 1] ? std::clamp((w - len[k - 1]) / (len[k] - len[k - 1]), 0., 1.) : 0;
        double const at = find({l[k - 1].first + (l[k].first - l[k - 1].first) * q, l[k - 1].second + (l[k].second - l[k - 1].second) * q}, in.reach, -1); if (at < 0) continue;
        ++hits; if (first < 0) first = j; last = j; if (was >= 0) { up += at > was; down += at < was; } was = at; x = std::min(x, at); y = std::max(y, at); }
      if (hits < 2 || (in.whole && (first > 0 || last < steps))) continue; double const part = all * (last - first) / steps;  // so much of the line lies on the route
      if (part < std::min(all * .5, 200.0) || hits * 10 < (last - first + 1) * 7 || y - x > part * 1.4 + 200 || y - x < part * .6 - 60) continue;
      if ((down > up && !in.both) || !sameRoad(in, (x + y) / 2)) continue;
      lo = std::min(lo, x); hi = std::max(hi, y);
    }
    if (hi >= 0) out.push_back({n, lo, hi});
  }
}
}  // namespace

std::vector<OnRoute> onRoute(TrafficNow const& t, Guide const& g) {
  std::vector<OnRoute> out; if (g.pts.size() < 2) return out;
  placed(t, g, out); auto const sorted = [&] { std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.from < b.from; }); return out; }; if (!t.table) return sorted();
  double const mpu = metresPerUnit(g.pts[g.pts.size() / 2].y), reach = 450 / mpu; Box b{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
  for (Pt p : g.pts) { b.x0 = std::min(b.x0, p.x); b.y0 = std::min(b.y0, p.y); b.x1 = std::max(b.x1, p.x); b.y1 = std::max(b.y1, p.y); }
  std::unordered_map<int, double> known;  // code -> metres on the route, -1 when it is not near
  auto place = [&](int code) {
    auto [k, fresh] = known.try_emplace(code, -1); auto const* q = t.table->find(code); if (!fresh || !q) return k->second;
    Pt const p = project(q->lat, q->lon); if (p.x < b.x0 - reach || p.x > b.x1 + reach || p.y < b.y0 - reach || p.y > b.y1 + reach) return -1.0;
    double best = reach * reach;
    for (size_t i = 1; i < g.pts.size(); ++i) {
      double const ax = g.pts[i - 1].x, ay = g.pts[i - 1].y, dx = g.pts[i].x - ax, dy = g.pts[i].y - ay, l = dx * dx + dy * dy; double const u = l > 0 ? std::clamp(((p.x - ax) * dx + (p.y - ay) * dy) / l, 0.0, 1.0) : 0;
      double const ex = p.x - ax - u * dx, ey = p.y - ay - u * dy, d = ex * ex + ey * ey; if (d < best) { best = d; k->second = g.dist[i - 1] + u * (g.dist[i] - g.dist[i - 1]); }
    }
    return k->second;
  };
  auto plain = [](SV s) { std::string o; for (char c : s) if (c != ' ') o += c; return o; };
  // The route really runs on this road between two neighbouring points, in this direction.
  auto runs = [&](int from, int to, double& a, double& e) {
    if (!from || !to || from == to) return false; a = place(from); e = place(to); if (a < 0 || e <= a) return false;
    auto const *p = t.table->find(from), *q = t.table->find(to); double const air = std::hypot((p->lat - q->lat) * 111.2, (p->lon - q->lon) * 111.2 * std::cos(p->lat / 57.2958)) * 1000;
    if (e - a > air * 2 + 1500 || e - a < air * 0.5 - 600) return false;
    std::string const& road = t.table->text(q->road ? q->road : p->road); if (road.empty()) return true;
    int hit = 0; for (int i = 1; i < 10; ++i) { auto const& s = g.stretch(a + (e - a) * i / 10); std::string ref = plain(s.ref); bool const mw = s.cls <= TrunkLink;
      if (road[0] == 'A' || road[0] == 'N') { if (!mw) continue; } SV num = road; while (!num.empty() && (num[0] < '0' || num[0] > '9')) num.remove_prefix(1); if (num.empty()) return true;
      for (SV z = ref; !z.empty();) { size_t c = z.find(';'); SV one = z.substr(0, c); z = c == SV::npos ? SV{} : z.substr(c + 1); while (!one.empty() && (one[0] < '0' || one[0] > '9')) one.remove_prefix(1); if (one == num) { ++hit; break; } } }
    return hit >= 5;
  };
  for (uint32_t n = 0; n < t.list.size(); ++n) {
    auto const& in = t.list[n]; if (!in.lines.empty() || !t.table->find(in.from) || !t.table->find(in.to)) continue;
    double lo = 1e18, hi = -1;
    auto chain = [&](int from, int to, bool positive) {
      double a, e; auto step = [&](int c) { auto const* p = t.table->find(c); return !p ? 0 : positive ? p->ahead : p->back; }; auto prev = [&](int c) { auto const* p = t.table->find(c); return !p ? 0 : positive ? p->back : p->ahead; };
      if (from == to) { if (runs(prev(to), to, a, e)) { lo = std::min(lo, e); hi = std::max(hi, e); } else if (runs(to, step(to), a, e)) { lo = std::min(lo, a); hi = std::max(hi, a); } return; }
      std::vector<int> c{from}; while (c.back() != to && c.back() && c.size() < 200) c.push_back(step(c.back()));
      if (c.back() != to) c = {from, to};  // the table does not join them
      for (size_t i = 1; i < c.size(); ++i) if (runs(c[i - 1], c[i], a, e)) { lo = std::min(lo, a); hi = std::max(hi, e); }
    };
    chain(in.from, in.to, in.positive); if (in.both) chain(in.to, in.from, !in.positive);
    if (hi >= 0) out.push_back({n, lo, hi});
  }
  return sorted();
}
}  // namespace viaro
