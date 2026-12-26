#include "schema.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
namespace viaro {
using SV = std::string_view;
char const* const kLayerNames[] = {"landcover", "landuse", "water", "waterway", "boundary", "aeroway", "road", "rail", "building", "peak", "poi", "housenumber", "place", "land", "ocean"};
char const* const kKeyNames[] = {"class", "name", "ref", "tunnel", "bridge", "oneway", "ramp", "h", "mh", "level", "rank", "ele", "nr", "pop", "name_de"};

static bool in(SV v, std::initializer_list<SV> l) { return std::find(l.begin(), l.end(), v) != l.end(); }
static bool yes(SV v) { return !v.empty() && v != "no"; }

double parseMetres(SV v, double fallback) {
  double r = 0, frac = 0; bool digit = false;
  size_t i = 0;
  for (; i < v.size(); ++i) {
    char c = v[i];
    if (c >= '0' && c <= '9') { digit = true; if (frac > 0) { r += (c - '0') * frac; frac /= 10; } else r = r * 10 + (c - '0'); }
    else if (c == '.' && frac == 0) frac = 0.1;
    else break;
  }
  if (!digit || r > 9000) return fallback;
  while (i < v.size() && v[i] == ' ') ++i;
  if (v.substr(i) == "ft" || v.substr(i) == "'") r *= 0.3048;
  return r;
}

struct PoiRule { SV key, value, cls; int zoom; int rank; };
static constexpr PoiRule kPois[] = {
    {"railway", "station", "station", 11, 1}, {"railway", "halt", "station", 12, 2}, {"railway", "tram_stop", "tram", 14, 30},
    {"aeroway", "aerodrome", "airport", 10, 1}, {"highway", "services", "services", 11, 3}, {"highway", "rest_area", "rest_area", 12, 5},
    {"highway", "bus_stop", "bus", 14, 40}, {"amenity", "bus_station", "bus", 13, 12}, {"amenity", "ferry_terminal", "ferry", 12, 6},
    {"amenity", "fuel", "fuel", 13, 5}, {"amenity", "charging_station", "charging", 13, 8}, {"amenity", "parking", "parking", 14, 20},
    {"amenity", "hospital", "hospital", 12, 2}, {"amenity", "pharmacy", "pharmacy", 14, 12}, {"amenity", "doctors", "doctor", 14, 22},
    {"amenity", "police", "police", 13, 9}, {"amenity", "fire_station", "fire_station", 14, 18}, {"amenity", "post_office", "post", 14, 14},
    {"amenity", "bank", "bank", 14, 18}, {"amenity", "atm", "atm", 14, 26}, {"amenity", "toilets", "toilets", 14, 26},
    {"amenity", "restaurant", "restaurant", 14, 15}, {"amenity", "fast_food", "fast_food", 14, 17}, {"amenity", "cafe", "cafe", 14, 17},
    {"amenity", "bar", "bar", 14, 19}, {"amenity", "pub", "bar", 14, 19}, {"amenity", "school", "school", 14, 16},
    {"amenity", "university", "school", 13, 8}, {"amenity", "library", "library", 14, 18}, {"amenity", "theatre", "theatre", 14, 14},
    {"amenity", "cinema", "cinema", 14, 14}, {"amenity", "place_of_worship", "worship", 14, 16}, {"amenity", "townhall", "townhall", 14, 12},
    {"amenity", "car_wash", "car_wash", 14, 24}, {"tourism", "hotel", "hotel", 14, 13}, {"tourism", "hostel", "hotel", 14, 15},
    {"tourism", "guest_house", "hotel", 14, 16}, {"tourism", "museum", "museum", 13, 9}, {"tourism", "attraction", "attraction", 13, 10},
    {"tourism", "viewpoint", "viewpoint", 13, 11}, {"tourism", "camp_site", "camping", 13, 10}, {"tourism", "alpine_hut", "hut", 12, 6},
    {"tourism", "zoo", "zoo", 12, 6}, {"shop", "supermarket", "supermarket", 14, 10}, {"shop", "mall", "shop", 13, 8},
    {"shop", "bakery", "bakery", 14, 18}, {"shop", "convenience", "supermarket", 14, 18}, {"shop", "car_repair", "car_repair", 14, 24},
    {"leisure", "swimming_pool", "swimming", 14, 22}, {"leisure", "water_park", "swimming", 13, 12}, {"leisure", "stadium", "stadium", 13, 9},
    {"leisure", "playground", "playground", 14, 28}, {"historic", "castle", "castle", 12, 6}, {"mountain_pass", "yes", "pass", 11, 3},
    {"highway", "traffic_signals", "signals", 14, 60}, {"shop", "", "shop", 14, 25}};

// Everything else that has a name can be found too, except what only helps on foot at that spot or is technical.
static SV anyPlace(pbf::Tags const& t, int& rank) {
  if (t.get("name").empty() || !t.get("highway").empty() || !t.get("boundary").empty() || !t.get("route").empty() || !t.get("waterway").empty() || !t.get("place").empty() || !t.get("public_transport").empty() || !t.get("power").empty()) return {};
  SV const a = t.get("amenity"), l = t.get("leisure"), h = t.get("historic"), u = t.get("landuse"), o = t.get("tourism"), m = t.get("man_made"), n = t.get("natural");
  if (in(a, {"parking_space", "parking_entrance", "bench", "waste_basket", "waste_disposal", "vending_machine", "telephone", "clock", "hunting_stand", "grit_bin", "letter_box", "post_box", "loading_dock", "bicycle_parking", "motorcycle_parking"})) return {};
  if (in(h, {"boundary_stone", "milestone", "wayside_cross", "stone"}) || (o == "information" && !in(t.get("information"), {"office", "visitor_centre"})) || in(m, {"street_cabinet", "charge_point", "manhole", "survey_point", "surveillance", "utility_pole", "cairn"}) || in(n, {"tree", "tree_row", "stone", "rock"})) return {};
  rank = 30;
  if (in(a, {"nightclub", "casino", "stripclub", "gambling", "hookah_lounge", "swingerclub"}) || in(l, {"dance", "adult_gaming_centre", "amusement_arcade", "escape_game", "hackerspace"})) { rank = 19; return "nightlife"; }
  if (in(a, {"dentist", "clinic", "veterinary", "nursing_home"}) || yes(t.get("healthcare"))) { rank = 23; return "health"; }
  if (in(a, {"kindergarten", "childcare", "college", "music_school", "driving_school", "language_school", "prep_school", "research_institute"})) { rank = 24; return "school"; }
  if (in(l, {"park", "garden", "nature_reserve", "dog_park", "picnic_table"}) || in(u, {"recreation_ground", "cemetery", "allotments", "village_green"}) || in(o, {"picnic_site"})) return "park";
  if (!l.empty() || !t.get("sport").empty() || t.get("club") == "sport") { rank = 24; return "sport"; }
  if (in(a, {"arts_centre", "community_centre", "social_facility", "social_centre", "conference_centre", "events_venue", "exhibition_centre", "music_venue", "studio", "public_bookcase", "fountain", "monastery"}) || in(o, {"gallery", "artwork", "theme_park", "aquarium"}) || !h.empty() || !t.get("club").empty()) { rank = h.empty() && o != "artwork" ? 25 : 36; return "culture"; }
  if (in(o, {"apartment", "chalet", "motel", "wilderness_hut", "caravan_site"})) { rank = 26; return o == "wilderness_hut" ? "hut" : o == "caravan_site" ? "camping" : "hotel"; }
  if (yes(t.get("office")) || yes(t.get("craft")) || in(a, {"courthouse", "embassy", "prison", "customs", "coworking_space", "car_rental", "bicycle_rental", "car_sharing", "vehicle_inspection", "marketplace", "food_court", "ice_cream", "biergarten", "money_transfer", "bureau_de_change"})) { rank = a.empty() ? 32 : 22; return a == "food_court" || a == "biergarten" ? "restaurant" : a == "ice_cream" ? "cafe" : "office"; }
  if (in(u, {"forest", "vineyard", "winter_sports", "orchard"})) { rank = 36; return "nature"; }
  if (!n.empty()) { if (n == "water") return {}; rank = 34; return "nature"; }
  if (!a.empty() || !o.empty() || !m.empty() || !t.get("aerialway").empty() || !t.get("aeroway").empty() || !t.get("military").empty() || !t.get("emergency").empty() || !t.get("building").empty() || in(u, {"industrial", "commercial", "retail", "religious", "military", "farmyard", "education"}) || !t.get("website").empty() || !t.get("contact:website").empty() || !t.get("phone").empty() || !t.get("opening_hours").empty()) { rank = a.empty() ? 38 : 32; return "place"; }
  return {};
}

static void poi(pbf::Tags const& t, std::vector<Feature>& out) {
  if (yes(t.get("disused")) || yes(t.get("abandoned"))) return;
  for (auto const& r : kPois) {
    SV v = t.get(r.key);
    if (v.empty() || v == "no" || (!r.value.empty() && v != r.value)) continue;
    SV name = t.get("name");
    if (r.cls == "swimming" && name.empty()) return;  // private pools
    if (r.cls == "parking" && in(t.get("access"), {"private", "no", "customers"})) return;
    Feature f(Layer::Poi, r.zoom); f.rank = r.rank + (name.empty() ? 10 : 0);
    f.add(Key::Class, r.cls).add(Key::Name, name).add(Key::Rank, f.rank);
    if (r.cls == "pass") f.add(Key::Ele, t.get("ele"));
    out.push_back(std::move(f)); return;
  }
  int rank = 0; if (SV c = anyPlace(t, rank); !c.empty()) { Feature f(Layer::Poi, 14); f.rank = rank; f.add(Key::Class, c).add(Key::Name, t.get("name")).add(Key::Rank, rank); out.push_back(std::move(f)); }
}
std::string_view poiClass(pbf::Tags const& t, int* rank) {
  if (yes(t.get("disused")) || yes(t.get("abandoned"))) return {};
  for (auto const& r : kPois) { SV v = t.get(r.key); if (v.empty() || v == "no" || (!r.value.empty() && v != r.value)) continue; if (rank) *rank = r.rank; return r.cls; }
  int k = 0; SV c = anyPlace(t, k); if (rank && !c.empty()) *rank = k; return c;
}
static void houseNumber(pbf::Tags const& t, std::vector<Feature>& out) {
  if (SV n = t.get("addr:housenumber"); !n.empty()) { Feature f(Layer::HouseNumber, 14); f.add(Key::Number, n); out.push_back(std::move(f)); }
}

void nodeFeatures(pbf::Tags const& t, std::vector<Feature>& out) {
  SV place = t.get("place"), name = t.get("name");
  if (!place.empty() && !name.empty()) {
    int z = place == "city" ? 5 : place == "town" ? 8 : place == "village" ? 10 : place == "suburb" ? 11
          : in(place, {"hamlet", "quarter", "neighbourhood", "isolated_dwelling", "locality"}) ? 13 : -1;
    if (z > 0) {
      int64_t pop = int64_t(std::min(9e8, std::atof(std::string(t.get("population")).c_str())));
      if (!pop) pop = place == "city" ? 100000 : place == "town" ? 10000 : place == "village" ? 1000 : 100;
      if (z == 8 && pop >= 40000) z = 7;
      Feature f(Layer::Place, z); f.rank = -pop;
      f.add(Key::Class, place).add(Key::Name, name).add(Key::Pop, pop);
      if (yes(t.get("capital"))) f.add(Key::Level, t.get("capital") == "yes" ? 2 : 4);
      out.push_back(std::move(f));
    }
  }
  if (t.get("natural") == "peak" && !name.empty()) {
    double e = parseMetres(t.get("ele"), 0);
    Feature f(Layer::Peak, e > 4000 ? 9 : e > 3000 ? 10 : e > 2000 ? 11 : 12); f.rank = -int64_t(e);
    f.add(Key::Name, name); if (e > 0) f.add(Key::Ele, int64_t(std::lround(e)));
    out.push_back(std::move(f));
  }
  poi(t, out); houseNumber(t, out);
}

struct RoadRule { SV value, cls; int zoom; };
static constexpr RoadRule kRoads[] = {
    {"motorway", "motorway", 5}, {"trunk", "trunk", 6}, {"primary", "primary", 7}, {"secondary", "secondary", 9}, {"tertiary", "tertiary", 10},
    {"unclassified", "minor", 12}, {"residential", "minor", 12}, {"living_street", "minor", 12}, {"road", "minor", 12},
    {"service", "service", 13}, {"track", "track", 13}, {"pedestrian", "pedestrian", 13}, {"footway", "path", 14}, {"path", "path", 13},
    {"cycleway", "path", 13}, {"steps", "path", 14}, {"bridleway", "path", 14}, {"busway", "service", 13}};

void lineFeatures(pbf::Tags const& t, bool closed, std::vector<Feature>& out) {
  if (SV h = t.get("highway"); !h.empty() && !(closed && t.get("area") == "yes")) {
    bool ramp = h.ends_with("_link"); if (ramp) h.remove_suffix(5);
    for (auto const& r : kRoads) if (r.value == h) {
      int z = ramp ? std::max(r.zoom, 11) : r.zoom;
      if (r.cls == "service" && in(t.get("service"), {"parking_aisle", "driveway"})) z = 14;
      Feature f(Layer::Road, z); f.rank = -(&r - kRoads);  // big roads are drawn last
      f.add(Key::Class, r.cls).add(Key::Name, t.get("name"), 12).add(Key::Ref, t.get("ref").substr(0, t.get("ref").find(';')), 8);  // first of several numbers
      if (ramp) f.add(Key::Ramp, 1);
      if (yes(t.get("tunnel")) || yes(t.get("covered"))) f.add(Key::Tunnel, 1, 9);
      if (yes(t.get("bridge"))) f.add(Key::Bridge, 1, 12);
      if (SV o = t.get("oneway"); in(o, {"yes", "1", "true"}) || (o.empty() && (h == "motorway" || t.get("junction") == "roundabout"))) f.add(Key::Oneway, 1, 14);
      else if (o == "-1") f.add(Key::Oneway, -1, 14);
      if (r.cls == "path") f.add(Key::Level, h, 14);
      out.push_back(std::move(f)); break;
    }
  }
  if (SV r = t.get("railway"); !r.empty()) {
    int z = in(r, {"rail", "narrow_gauge"}) ? 9 : in(r, {"light_rail", "subway", "tram", "funicular", "monorail"}) ? 12 : 0;
    if (z) {
      if (z == 9 && t.has("service")) z = 13;
      Feature f(Layer::Rail, z); f.add(Key::Class, z == 9 || r == "rail" || r == "narrow_gauge" ? SV("rail") : r);
      if (yes(t.get("tunnel"))) f.add(Key::Tunnel, 1);
      if (yes(t.get("bridge"))) f.add(Key::Bridge, 1, 12);
      out.push_back(std::move(f));
    }
  }
  if (in(t.get("aerialway"), {"cable_car", "gondola", "chair_lift", "mixed_lift"})) { Feature f(Layer::Rail, 12); f.add(Key::Class, "aerialway"); out.push_back(std::move(f)); }
  if (t.get("route") == "ferry") { Feature f(Layer::Rail, 9); f.add(Key::Class, "ferry").add(Key::Name, t.get("name"), 11); out.push_back(std::move(f)); }
  if (SV w = t.get("waterway"); in(w, {"river", "canal", "stream"})) {
    Feature f(Layer::Waterway, w == "river" ? 8 : w == "canal" ? 11 : 13);
    f.add(Key::Class, w).add(Key::Name, t.get("name"), 11); if (yes(t.get("tunnel"))) f.add(Key::Tunnel, 1);
    out.push_back(std::move(f));
  }
  if (SV a = t.get("aeroway"); !closed && in(a, {"runway", "taxiway"})) { Feature f(Layer::Aeroway, a == "runway" ? 10 : 12); f.add(Key::Class, a); out.push_back(std::move(f)); }
}

struct AreaRule { SV key, value; Layer layer; SV cls; int zoom; };
static constexpr AreaRule kAreas[] = {
    {"natural", "water", Layer::Water, "lake", 5}, {"waterway", "riverbank", Layer::Water, "river", 8}, {"landuse", "reservoir", Layer::Water, "lake", 7},
    {"landuse", "basin", Layer::Water, "lake", 12}, {"leisure", "swimming_pool", Layer::Water, "pool", 14},
    {"natural", "glacier", Layer::Landcover, "ice", 6}, {"landuse", "forest", Layer::Landcover, "wood", 7}, {"natural", "wood", Layer::Landcover, "wood", 7},
    {"natural", "bare_rock", Layer::Landcover, "rock", 10}, {"natural", "scree", Layer::Landcover, "rock", 10}, {"natural", "wetland", Layer::Landcover, "wetland", 11},
    {"natural", "sand", Layer::Landcover, "sand", 11}, {"natural", "beach", Layer::Landcover, "sand", 11}, {"natural", "scrub", Layer::Landcover, "scrub", 12},
    {"natural", "heath", Layer::Landcover, "scrub", 12}, {"natural", "grassland", Layer::Landcover, "grass", 12}, {"landuse", "grass", Layer::Landcover, "grass", 13},
    {"landuse", "meadow", Layer::Landcover, "grass", 12}, {"landuse", "vineyard", Layer::Landcover, "farm", 12}, {"landuse", "orchard", Layer::Landcover, "farm", 12},
    {"landuse", "residential", Layer::Landuse, "residential", 9}, {"landuse", "commercial", Layer::Landuse, "commercial", 11}, {"landuse", "retail", Layer::Landuse, "commercial", 11},
    {"landuse", "industrial", Layer::Landuse, "industrial", 11}, {"landuse", "railway", Layer::Landuse, "industrial", 12}, {"landuse", "quarry", Layer::Landuse, "industrial", 11},
    {"landuse", "cemetery", Layer::Landuse, "park", 12}, {"leisure", "park", Layer::Landuse, "park", 11}, {"leisure", "garden", Layer::Landuse, "park", 13},
    {"leisure", "golf_course", Layer::Landuse, "park", 11}, {"leisure", "pitch", Layer::Landuse, "pitch", 13}, {"leisure", "stadium", Layer::Landuse, "pitch", 13},
    {"amenity", "school", Layer::Landuse, "school", 13}, {"amenity", "university", Layer::Landuse, "school", 13}, {"amenity", "hospital", Layer::Landuse, "hospital", 12},
    {"amenity", "parking", Layer::Landuse, "parking", 14}, {"aeroway", "apron", Layer::Aeroway, "apron", 11}, {"aeroway", "runway", Layer::Aeroway, "runway_area", 10},
    {"highway", "pedestrian", Layer::Landuse, "plaza", 13}};

void areaFeatures(pbf::Tags const& t, std::vector<Feature>& out) {
  if (SV b = t.get("building"); yes(b) && t.get("location") != "underground") {
    double levels = parseMetres(t.get("building:levels"), 0), roof = parseMetres(t.get("roof:levels"), 0);
    double dflt = levels > 0 ? levels * 3 + roof * 2 + 1 : in(b, {"garage", "garages", "shed", "hut", "carport", "roof", "greenhouse"}) ? 3
                : in(b, {"house", "detached", "semidetached_house", "terrace", "farm", "cabin"}) ? 7 : 9;
    double h = std::min(parseMetres(t.get("height"), dflt), 900.0);
    double mh = parseMetres(t.get("min_height"), parseMetres(t.get("building:min_level"), 0) * 3);
    Feature f(Layer::Building, 13); f.add(Key::Height, std::max<int64_t>(1, std::lround(h)), 14);
    if (mh > 0 && mh < h) f.add(Key::MinHeight, int64_t(std::lround(mh)), 14);
    out.push_back(std::move(f)); return;
  }
  for (auto const& r : kAreas) if (t.get(r.key) == r.value) {
    if (r.cls == "plaza" && t.get("area") != "yes" && t.get("type") != "multipolygon") continue;
    if (r.cls == "parking" && in(t.get("parking"), {"underground", "multi-storey"})) return;
    Feature f(r.layer, r.zoom); f.add(Key::Class, r.cls);
    if (r.cls == "lake") f.add(Key::Name, t.get("name"), 9);
    out.push_back(std::move(f)); return;
  }
}
void areaLabelFeatures(pbf::Tags const& t, std::vector<Feature>& out) { poi(t, out); houseNumber(t, out); }

bool isArea(pbf::Tags const& t) {
  SV a = t.get("area"); if (a == "yes") return true; if (a == "no") return false;
  if (yes(t.get("building"))) return true;
  if (!t.get("highway").empty() || !t.get("barrier").empty()) return false;
  for (SV k : {"natural", "landuse", "leisure", "amenity", "tourism", "shop", "aeroway", "historic", "office", "craft", "healthcare", "club", "sport", "man_made", "military"}) if (!t.get(k).empty()) return true;
  return t.get("waterway") == "riverbank";
}
bool interesting(pbf::Tags const& t) {
  for (auto const& i : t.items)
    if (in(i.key, {"building", "highway", "landuse", "natural", "leisure", "amenity", "waterway", "railway", "aeroway", "tourism", "shop", "route",
                   "aerialway", "historic", "addr:housenumber", "place", "mountain_pass", "office", "craft", "healthcare", "club", "sport", "man_made", "emergency", "military"})) return true;
  return false;
}
Feature boundaryFeature(int level) { Feature f(Layer::Boundary, level <= 2 ? 5 : 7); f.add(Key::Level, level); return f; }
}  // namespace viaro
