#include "search.h"
#include <unistd.h>
#include "geom.h"
#include "roads.h"
#include "schema.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <unordered_map>
namespace viaro {
using SV = std::string_view;

// Classes in the order their documents are stored; the name is what the app shows an icon for.
static constexpr SV kClass[] = {"", "station", "tram", "airport", "services", "rest_area", "bus", "ferry", "fuel", "charging", "parking", "hospital", "pharmacy", "doctor", "police", "fire_station", "post", "bank", "atm", "toilets",
                                "restaurant", "fast_food", "cafe", "bar", "school", "library", "theatre", "cinema", "worship", "townhall", "car_wash", "hotel", "museum", "attraction", "viewpoint", "camping", "hut", "zoo", "supermarket", "shop", "bakery",
                                "car_repair", "swimming", "stadium", "playground", "castle", "pass", "city", "town", "village", "suburb", "hamlet", "street", "peak", "lake",
                                "nightlife", "sport", "park", "health", "office", "culture", "nature", "place", "postcode"};  // only ever add at the end: older files have fewer
// What people also type for such a place; counts less than its name.
static SV kindWords(SV c) {
  static constexpr std::pair<SV, SV> k[] = {{"station", "bahnhof station gare stazione hb"}, {"airport", "flughafen airport aeroport"}, {"hospital", "spital hospital krankenhaus hopital"}, {"pharmacy", "apotheke pharmacy pharmacie"}, {"restaurant", "restaurant"}, {"cafe", "cafe"}, {"bar", "bar pub"},
    {"nightlife", "club disco nightclub bar"}, {"hotel", "hotel"}, {"museum", "museum musee"}, {"theatre", "theater theatre"}, {"cinema", "kino cinema"}, {"school", "schule school ecole"}, {"worship", "kirche church eglise"}, {"stadium", "stadion stadium"}, {"camping", "camping"}, {"castle", "schloss burg castle chateau"},
    {"health", "praxis arzt"}, {"park", "park"}, {"fuel", "tankstelle"}, {"supermarket", "supermarkt"}, {"bakery", "baeckerei bakery"}, {"swimming", "schwimmbad badi"}, {"car_repair", "garage"}, {"parking", "parkhaus parking"}};
  for (auto const& [a, b] : k) if (a == c) return b;
  return {};
}
static uint8_t classId(SV c) { for (size_t i = 0; i < std::size(kClass); ++i) if (kClass[i] == c) return uint8_t(i); return 0; }

struct Category { SV words; SV cls; };
static constexpr Category kCategories[] = {
    {"bahnhof|station|gare|stazione|train station|railway station|estacion|zug|tube|tube station|underground|underground station", "station"}, {"tankstelle|tanken|benzin|fuel|gas station|petrol|petrol station|station service|essence|benzinaio|distributore|gasolinera|filling station|petrol pump", "fuel"},
    {"ladestation|laden|ladesaule|charging|charging station|ev charging|borne de recharge|recharge|ricarica|cargador|stromtankstelle", "charging"}, {"parkplatz|parkhaus|parking|parken|car park|parcheggio|aparcamiento", "parking"},
    {"rastplatz|raststatte|rest area|aire de repos|area di sosta", "rest_area"}, {"raststatte|autobahnraststatte|services|aire de service|autogrill", "services"}, {"restaurant|essen|ristorante|food|restaurante", "restaurant"},
    {"imbiss|fast food|takeaway|take away", "fast_food"}, {"cafe|kaffee|coffee|caffe", "cafe"}, {"bar|pub|kneipe", "bar"}, {"supermarkt|lebensmittel|supermarket|supermarche|supermercato|supermercado|grocery", "supermarket"},
    {"backerei|bakery|boulangerie|panetteria|panaderia", "bakery"}, {"spital|krankenhaus|hospital|hopital|ospedale|notfall|emergency|klinik|a e|accident and emergency", "hospital"}, {"apotheke|pharmacy|pharmacie|farmacia|chemist|chemists", "pharmacy"},
    {"arzt|doctor|gp|medecin|medico", "doctor"}, {"polizei|police|polizia|policia", "police"}, {"post|poststelle|post office|poste|posta|correos", "post"}, {"bank|banque|banca|banco", "bank"}, {"geldautomat|bancomat|atm|bankomat|distributeur|cajero|cash machine|cashpoint|cash point", "atm"},
    {"toilette|toiletten|wc|toilet|toilets|bagno|aseos", "toilets"}, {"hotel|unterkunft|accommodation|albergo", "hotel"}, {"camping|campingplatz|campsite|campeggio", "camping"}, {"flughafen|airport|aeroport|aeroporto|aeropuerto", "airport"},
    {"kino|cinema|movie theater|cine", "cinema"}, {"museum|musee|museo", "museum"}, {"schwimmbad|badi|swimming pool|piscine|piscina", "swimming"}, {"bushaltestelle|bus stop|bus|arret de bus|fermata", "bus"}, {"spielplatz|playground|parc de jeux", "playground"},
    {"autowaschanlage|car wash|lavage auto|autolavaggio", "car_wash"}, {"garage|werkstatt|car repair|autowerkstatt|officina|taller", "car_repair"}, {"aussichtspunkt|viewpoint|point de vue|mirador", "viewpoint"}, {"schule|school|ecole|scuola|escuela", "school"},
    {"kirche|church|eglise|chiesa|iglesia", "worship"}, {"einkaufszentrum|shopping|mall|centre commercial|centro commerciale", "shop"}};

std::string foldText(SV s) {
  // Latin-1 letters from U+00C0 and Latin Extended-A from U+0100, as plain letters.
  static constexpr char const* a[] = {"a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i","d","n","o","o","o","o","o"," ","o","u","u","u","u","y","th","ss","a","a","a","a","a","a","ae","c","e","e","e","e","i","i","i","i","d","n","o","o","o","o","o"," ","o","u","u","u","u","y","th","y"};
  static constexpr SV b = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
  std::string o; o.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    uint8_t c = uint8_t(s[i]);
    if (c < 0x80) { o += c >= 'A' && c <= 'Z' ? char(c + 32) : char(c); continue; }
    if ((c & 0xe0) == 0xc0 && i + 1 < s.size()) {
      uint32_t u = uint32_t(c & 0x1f) << 6 | (uint8_t(s[++i]) & 0x3f);
      if (u >= 0xc0 && u < 0x100) o += a[u - 0xc0]; else if (u == 0x152 || u == 0x153) o += "oe"; else if (u >= 0x100 && u < 0x180) o += b[u - 0x100];
      else if (u < 0xc0 || (u >= 0x300 && u < 0x370)) { if (u < 0xc0) o += ' '; }  // signs become gaps, loose accents vanish
      else if (u >= 0x391 && u <= 0x3a9) { u += 32; o += char(0xc0 | u >> 6); o += char(0x80 | (u & 63)); } else if (u >= 0x410 && u <= 0x42f) { u += 32; o += char(0xc0 | u >> 6); o += char(0x80 | (u & 63)); }
      else if (u >= 0x218 && u <= 0x21b) o += u < 0x21a ? 's' : 't';  // Romanian
      else { static constexpr std::pair<uint32_t, uint32_t> same[] = {{0x386, 0x3b1}, {0x3ac, 0x3b1}, {0x388, 0x3b5}, {0x3ad, 0x3b5}, {0x389, 0x3b7}, {0x3ae, 0x3b7}, {0x38a, 0x3b9}, {0x3af, 0x3b9}, {0x3aa, 0x3b9}, {0x3ca, 0x3b9}, {0x390, 0x3b9}, {0x38c, 0x3bf}, {0x3cc, 0x3bf}, {0x38e, 0x3c5}, {0x3cd, 0x3c5}, {0x3ab, 0x3c5}, {0x3cb, 0x3c5}, {0x3b0, 0x3c5}, {0x38f, 0x3c9}, {0x3ce, 0x3c9}, {0x3c2, 0x3c3}, {0x401, 0x435}, {0x451, 0x435}, {0x419, 0x439}};
        if (u >= 0x400 && u <= 0x40f && u != 0x401) u += 0x50; for (auto [x, y] : same) if (u == x) { u = y; break; } o += char(0xc0 | u >> 6); o += char(0x80 | (u & 63)); }
      continue;
    }
    if (c == 0xe2 && i + 2 < s.size()) { o += ' '; i += 2; continue; }  // typographic quotes and dashes
    o += char(c);
  }
  return o;
}
// "sw1a2aa" or "sw1a 2aa": a British postcode, exact to a few houses. Returns the length of its first half, 0 when it is none.
static size_t postcode(SV s) {
  std::string w; for (char c : s) if (c != ' ') w += char(c >= 'A' && c <= 'Z' ? c + 32 : c); auto al = [&](size_t i) { return w[i] >= 'a' && w[i] <= 'z'; }; auto dg = [&](size_t i) { return w[i] >= '0' && w[i] <= '9'; };
  size_t const n = w.size(); if (n < 5 || n > 7 || !al(0) || !dg(n - 3) || !al(n - 2) || !al(n - 1)) return 0;
  size_t i = 1; if (al(i)) ++i; if (i >= n - 3 || !dg(i)) return 0; ++i; if (i < n - 3) { if (!dg(i) && !al(i)) return 0; ++i; } return i == n - 3 ? i : 0;
}
std::vector<std::string> splitWords(SV s) {
  std::vector<std::string> v; std::string w;
  for (char c : s) { bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || uint8_t(c) >= 0x80; if (ok) w += c; else if (!w.empty()) { v.push_back(std::move(w)); w.clear(); } }
  if (!w.empty()) v.push_back(std::move(w)); return v;
}

// ---- import ----
struct SearchBuilder::Impl {
  struct Addr { uint32_t street, city, nr, code; Pt p; }; struct Way { uint32_t name, alt; Pt p; float metres; }; struct Code { uint32_t code; Pt p; }; struct Item { Doc d; std::string words; };
  struct Worker { std::vector<Addr> addr; std::vector<Way> ways; std::vector<Code> codes; std::string buf; };
  static constexpr size_t kAddr = 8192; std::vector<Worker> w;
  std::string path, addrPath; AppendFile file, addrFile;  // items and addresses wait on disk until they are needed
  Impl(std::string const& dir) : path(dir + "/search"), addrPath(dir + "/addr"), file(path), addrFile(addrPath) {}
  ~Impl() { ::unlink(path.c_str()); ::unlink(addrPath.c_str()); }
  void put(std::vector<Addr>& a) { addrFile.append({reinterpret_cast<char const*>(a.data()), a.size() * sizeof(Addr)}); a.clear(); }
  std::mutex m; std::string pool = std::string(1, '\0'); std::unordered_map<std::string, uint32_t> idx;
  uint32_t str(SV s) { if (s.empty()) return 0; std::lock_guard l(m); auto [i, fresh] = idx.try_emplace(std::string(s), uint32_t(pool.size())); if (fresh) { putVarint(pool, s.size()); pool += s; } return i->second; }
  SV get(uint32_t o) const { if (!o) return {}; Reader r(SV(pool).substr(o)); return r.lenBytes(); }
};
SearchBuilder::SearchBuilder(std::string const& dir, unsigned th) : m(std::make_unique<Impl>(dir)) { m->w.resize(th); }
SearchBuilder::~SearchBuilder() = default;

static std::string allNames(pbf::Tags const& t) {
  std::string o; for (auto const& i : t.items) if (i.key == "name" || i.key == "alt_name" || i.key == "short_name" || i.key == "official_name" || i.key == "loc_name" || i.key == "old_name" || i.key == "brand" || i.key == "uic_name" || i.key == "iata" ||
    (i.key.starts_with("name:") && i.key.size() == 7)) { o += i.value; o += ' '; }
  return o;
}
void SearchBuilder::point(pbf::Tags const& t, Pt p, bool isNode, unsigned wi) {
  auto& w = m->w[wi]; SV nr = t.get("addr:housenumber"), street = t.get("addr:street"), city = t.get("addr:city"), name = t.get("name"); if (street.empty()) street = t.get("addr:place");
  if (!nr.empty() && !street.empty() && nr.size() < 24) w.addr.push_back({m->str(street), m->str(city), m->str(nr), m->str(t.get("addr:postcode")), p}); if (w.addr.size() >= Impl::kAddr) m->put(w.addr);
  if (SV code = t.get("addr:postcode"); code.size() >= 6 && postcode(code)) w.codes.push_back({m->str(code), p}); else if (code = t.get("postal_code"); code.size() >= 6 && postcode(code)) w.codes.push_back({m->str(code), p});
  int rank = 50; Doc d{p.x, p.y, 0, 0, 0, 0, 0, 0, 0, 0};
  auto push = [&](DocType ty, SV cls, uint32_t info, int rk) { d.type = uint8_t(ty); d.cls = classId(cls); d.name = m->str(name); d.city = m->str(city); d.info = info; d.rank = uint8_t(std::min(rk, 255)); std::string const names = allNames(t); w.buf.append(reinterpret_cast<char const*>(&d), sizeof d); putVarint(w.buf, names.size()); w.buf += names; if (w.buf.size() > (256 << 10)) { m->file.append(w.buf); w.buf.clear(); } };
  if (SV place = t.get("place"); isNode && !place.empty() && !name.empty()) {
    SV c = place == "city" || place == "town" || place == "village" ? place : place == "suburb" || place == "quarter" || place == "neighbourhood" ? SV("suburb") : place == "hamlet" || place == "isolated_dwelling" || place == "locality" ? SV("hamlet") : SV();
    if (!c.empty()) { double pop = std::atof(std::string(t.get("population")).c_str()); if (pop < 1) pop = place == "city" ? 1e5 : place == "town" ? 1e4 : place == "village" ? 800 : place == "suburb" ? 500 : place == "locality" ? 5 : 50; push(DocType::Place, c, uint32_t(std::min(pop, 4e7)), 0); return; }
  }
  if (t.get("natural") == "peak" && !name.empty()) { push(DocType::Nature, "peak", uint32_t(parseMetres(t.get("ele"), 0)), 30); return; }
  if (!isNode && t.get("natural") == "water" && !name.empty()) { push(DocType::Nature, "lake", 0, 25); return; }
  SV cls = poiClass(t, &rank); if (cls.empty() || cls == "signals") return; if (cls == "airport") rank = t.get("access") == "private" || t.get("landuse") == "military" || !t.get("military").empty() || t.get("aerodrome:type") == "private" || t.get("aerodrome:type") == "military" ? 60 : t.get("aerodrome") == "international" || t.get("aerodrome:type") == "international" ? 0 : t.has("iata") ? 15 : 60;
  if (name.empty()) { name = t.get("brand"); if (name.empty()) name = t.get("operator"); }
  if (name.empty() && (cls == "shop" || cls == "swimming" || cls == "school" || cls == "worship" || cls == "attraction" || cls == "bus" || cls == "tram")) return;
  if (cls == "parking" && (t.get("access") == "private" || t.get("access") == "no" || t.get("access") == "customers" || (name.empty() && t.get("parking") == "street_side"))) return;
  std::string x; auto any = [&](std::initializer_list<SV> ks) { for (SV k : ks) if (SV v = t.get(k); !v.empty()) return v; return SV(); };
  x = any({"opening_hours"}); x += '\x1f'; x += any({"phone", "contact:phone"}); x += '\x1f'; x += any({"website", "contact:website", "url"}); x += '\x1f'; if (!street.empty()) { x += street; if (!nr.empty()) { x += ' '; x += nr; } }
  if (cls == "charging") { x += '\x1f'; for (SV k : {"socket:type2_combo:output", "socket:type2_combo", "socket:type2:output", "capacity"}) if (SV v = t.get(k); !v.empty()) { x += k.substr(k.find(':') + 1); x += ' '; x += v; x += ' '; } }
  if (x.size() > 3) d.extra = m->str(x);
  push(DocType::Poi, cls, 0, rank);
}
void SearchBuilder::line(pbf::Tags const& t, std::vector<Pt> const& l, unsigned wi) {
  SV h = t.get("highway"), n = t.get("name"); if (h.empty() || n.empty() || l.size() < 2 || h == "platform" || h == "bus_stop") return;
  double len = 0; for (size_t i = 1; i < l.size(); ++i) len += std::hypot(double(l[i].x) - l[i - 1].x, double(l[i].y) - l[i - 1].y);
  std::string alt; for (SV k : {"alt_name", "loc_name", "short_name", "official_name", "old_name"}) if (SV const x = t.get(k); !x.empty() && x != n && alt.size() + x.size() < 300) { if (!alt.empty()) alt += ' '; alt += x; }  // "Alameda" for Avenida Bernardo O'Higgins
  m->w[wi].ways.push_back({m->str(n), m->str(alt), l[l.size() / 2], float(len * metresPerUnit(l[0].y))});
}

void SearchBuilder::build(PackWriter& out) {
  std::vector<Impl::Addr> addr; std::vector<Impl::Way> ways; std::vector<Impl::Item> items;
  for (auto& w : m->w) { m->put(w.addr); drop(w.addr); ways.insert(ways.end(), w.ways.begin(), w.ways.end()); drop(w.ways); m->file.append(w.buf); drop(w.buf); }
  trimMemory(); { MappedFile f(m->addrPath, true); addr.resize(f.size() / sizeof(Impl::Addr)); if (f.size()) std::memcpy(addr.data(), f.data(), addr.size() * sizeof(Impl::Addr)); }
  { MappedFile f(m->path, true); Reader r(f.data(), f.size()); while (r.more()) { Impl::Item i; i.d = r.raw<Doc>(); i.words = r.lenBytes(); items.push_back(std::move(i)); } }
  auto dist = [](Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y); };
  // Which town a place belongs to: the nearest one, bigger towns reach further.
  struct Town { Pt p; uint32_t name; double reach; }; std::unordered_map<uint64_t, std::vector<Town>> grid; constexpr int S = 16; auto cell = [](int x, int y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); };
  for (auto const& i : items) if (i.d.type == uint8_t(DocType::Place) && i.d.cls != classId("hamlet") && i.d.cls != classId("suburb")) grid[cell(i.d.x >> S, i.d.y >> S)].push_back({{i.d.x, i.d.y}, i.d.name, std::pow(std::max(200u, i.d.info), .22)});
  auto townOf = [&](Pt p) { double best = 1e18; uint32_t n = 0; for (int dx = -2; dx <= 2; ++dx) for (int dy = -2; dy <= 2; ++dy) if (auto g = grid.find(cell((p.x >> S) + dx, (p.y >> S) + dy)); g != grid.end()) for (auto const& t : g->second) if (double d = dist(p, t.p) / t.reach; d < best) { best = d; n = t.name; } return n; };
  { // A British postcode is a place of its own: the middle of everything that carries it.
    std::vector<Impl::Code> codes; for (auto& w : m->w) { codes.insert(codes.end(), w.codes.begin(), w.codes.end()); drop(w.codes); }
    std::sort(codes.begin(), codes.end(), [](auto& a, auto& b) { return std::tie(a.code, a.p.x, a.p.y) < std::tie(b.code, b.p.x, b.p.y); });
    for (size_t i = 0, e; i < codes.size(); i = e) { for (e = i; e < codes.size() && codes[e].code == codes[i].code;) ++e; std::vector<int32_t> x, y; for (size_t k = i; k < e; ++k) { x.push_back(codes[k].p.x); y.push_back(codes[k].p.y); }
      std::nth_element(x.begin(), x.begin() + long(x.size() / 2), x.end()); std::nth_element(y.begin(), y.begin() + long(y.size() / 2), y.end()); Pt const mid{x[x.size() / 2], y[y.size() / 2]}; size_t best = i; for (size_t k = i; k < e; ++k) if (dist(codes[k].p, mid) < dist(codes[best].p, mid)) best = k;  // median: a wrong one does not pull
      items.push_back({{codes[best].p.x, codes[best].p.y, codes[i].code, 0, 0, 0, uint8_t(DocType::Place), classId("postcode"), 0, 0}, std::string(m->get(codes[i].code))}); }
  }
  { // And the districts: "SE1".
    std::unordered_map<std::string, std::array<std::vector<int32_t>, 2>> parts; uint8_t const c = classId("postcode"); for (auto const& i : items) if (i.d.cls == c) { SV const n = m->get(i.d.name); auto& p = parts[std::string(n.substr(0, n.find(' ')))]; p[0].push_back(i.d.x); p[1].push_back(i.d.y); }
    for (auto& [n, p] : parts) { if (n.size() > 4 || p[0].size() < 3) continue; for (auto& v : p) std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()); items.push_back({{p[0][p[0].size() / 2], p[1][p[1].size() / 2], m->str(n), 0, 0, 500, uint8_t(DocType::Place), c, 0, 0}, n}); }
  }
  // Streets from addresses, then street lines without any address.
  for (auto& a : addr) if (!a.city) a.city = townOf(a.p);
  std::sort(addr.begin(), addr.end(), [](auto& a, auto& b) { return std::tie(a.street, a.city, a.nr, a.p.x, a.p.y) < std::tie(b.street, b.city, b.nr, b.p.x, b.p.y); });
  { // Postcodes belong to the town they are used in.
    std::unordered_multimap<uint32_t, size_t> towns; for (size_t i = 0; i < items.size(); ++i) if (items[i].d.type == uint8_t(DocType::Place) && items[i].d.info >= 100) towns.emplace(items[i].d.name, i);
    std::unordered_map<uint64_t, bool> seen;
    for (auto const& a : addr) if (SV const code = m->get(a.code); a.code && a.city && !postcode(code) && !(code.size() < 6 && isalpha(uint8_t(code[0]))) && seen.try_emplace(uint64_t(a.city) << 32 | a.code, true).second) for (auto [x, y] = towns.equal_range(a.city); x != y; ++x) if (auto& i = items[x->second]; dist({i.d.x, i.d.y}, a.p) < 15000) { i.words += ' '; i.words += m->get(a.code); }
  }
  std::string lists; struct Street { uint32_t name, city, code, list; Pt p; double metres; uint32_t alt = 0; }; std::vector<Street> streets;
  // Moves the addresses that hang together with the first one (gaps up to about 700 m) to the front; returns where the others begin.
  auto apart = [&](size_t i, size_t e) {
    int32_t top = addr[i].p.y; for (size_t k = i; k < e; ++k) top = std::min(top, addr[k].p.y); double const cellSize = 700 / metresPerUnit(top); std::unordered_map<uint64_t, std::vector<uint32_t>> g; auto key = [&](Pt p, int dx, int dy) { return cell(int(p.x / cellSize) + dx, int(p.y / cellSize) + dy); };
    for (size_t k = i; k < e; ++k) g[key(addr[k].p, 0, 0)].push_back(uint32_t(k - i)); if (g.size() == 1) return e;
    std::vector<uint8_t> mine(e - i, 0); std::vector<Pt> todo{addr[i].p}; size_t got = 0;
    while (!todo.empty()) { Pt const p = todo.back(); todo.pop_back(); for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) if (auto c = g.find(key(p, dx, dy)); c != g.end()) { todo.push_back(addr[i + c->second[0]].p); for (uint32_t k : c->second) { mine[k] = 1; ++got; } g.erase(c); } }
    if (got == e - i) return e;
    std::vector<Impl::Addr> x, y; for (size_t k = i; k < e; ++k) (mine[k - i] ? x : y).push_back(addr[k]); std::copy(x.begin(), x.end(), addr.begin() + long(i)); std::copy(y.begin(), y.end(), addr.begin() + long(i + x.size())); return i + x.size();
  };
  for (size_t i = 0; i < addr.size();) {
    size_t e = i; int64_t sx = 0, sy = 0; while (e < addr.size() && addr[e].street == addr[i].street && addr[e].city == addr[i].city) { sx += addr[e].p.x; sy += addr[e].p.y; ++e; }
    if (e - i > 1) {  // several streets of that name in one big city: those far from each other are taken apart
      size_t const rest = apart(i, e); if (rest < e) { e = rest; sx = sy = 0; for (size_t k = i; k < e; ++k) { sx += addr[k].p.x; sy += addr[k].p.y; } }
    }
    Pt mid{int32_t(sx / int64_t(e - i)), int32_t(sy / int64_t(e - i))}; std::string l; uint32_t n = 0, last = 0;
    size_t near = i; for (size_t k = i; k < e; ++k) if (dist(addr[k].p, mid) < dist(addr[near].p, mid)) near = k;
    for (size_t k = i; k < e; ++k) { if (addr[k].nr == last) continue; last = addr[k].nr; SV s = m->get(last); putVarint(l, s.size()); l += s; putVarint(l, zigzag(int64_t(addr[k].p.x) - addr[near].p.x)); putVarint(l, zigzag(int64_t(addr[k].p.y) - addr[near].p.y)); ++n; }
    streets.push_back({addr[i].street, addr[i].city, addr[near].code, uint32_t(lists.size()) + 1, addr[near].p, 0}); putVarint(lists, n); lists += l; i = e;
  }
  drop(addr);
  std::unordered_multimap<uint32_t, size_t> byName; for (size_t i = 0; i < streets.size(); ++i) byName.emplace(streets[i].name, i);
  std::sort(ways.begin(), ways.end(), [](auto& a, auto& b) { return std::tie(a.name, a.p.x, a.p.y) < std::tie(b.name, b.p.x, b.p.y); });
  for (auto const& w : ways) {
    size_t best = SIZE_MAX; double bd = 2500; auto [a, b] = byName.equal_range(w.name);
    for (; a != b; ++a) if (double d = dist(streets[a->second].p, w.p); d < bd) { bd = d; best = a->second; }
    if (best == SIZE_MAX) { byName.emplace(w.name, streets.size()); streets.push_back({w.name, townOf(w.p), 0, 0, w.p, w.metres, w.alt}); } else { streets[best].metres += w.metres; if (!streets[best].alt) streets[best].alt = w.alt; }
  }
  drop(ways); drop(byName);
  { // The same street name more than once in a town: the quarter tells them apart, "Hampstead, London".
    std::unordered_map<uint64_t, uint32_t> count; for (auto const& s : streets) ++count[uint64_t(s.name) << 32 | s.city]; std::unordered_map<uint64_t, std::vector<std::pair<Pt, uint32_t>>> quarters;
    for (auto const& i : items) if (i.d.type == uint8_t(DocType::Place) && i.d.cls == classId("suburb")) quarters[cell(i.d.x >> S, i.d.y >> S)].push_back({{i.d.x, i.d.y}, i.d.name});
    for (auto& s : streets) if (s.city && count[uint64_t(s.name) << 32 | s.city] > 1) { double best = 4000; uint32_t q = 0; for (int dx = -2; dx <= 2; ++dx) for (int dy = -2; dy <= 2; ++dy) if (auto g = quarters.find(cell((s.p.x >> S) + dx, (s.p.y >> S) + dy)); g != quarters.end()) for (auto const& [p, name] : g->second) if (double d = dist(p, s.p); d < best) { best = d; q = name; }
      if (q && q != s.city) { std::string label(m->get(q)); label += ", "; label += m->get(s.city); s.city = m->str(label); } }
  }
  std::string scratch; for (auto const& s : streets) { Impl::Item i{{s.p.x, s.p.y, s.name, s.city, s.code, s.list, uint8_t(DocType::Street), classId("street"), 0, uint8_t(std::min(255.0, s.metres / 100))}, std::string(m->get(s.name)) + (s.alt ? " " + std::string(m->get(s.alt)) : std::string())}; items.push_back(std::move(i)); }
  drop(streets);
  for (auto& i : items) if (!i.d.city && i.d.type != uint8_t(DocType::Place) && i.d.type != uint8_t(DocType::Nature)) i.d.city = townOf({i.d.x, i.d.y}); else if (i.d.type == uint8_t(DocType::Place) && (i.d.cls == classId("suburb") || i.d.cls == classId("hamlet") || i.d.cls == classId("postcode"))) i.d.city = townOf({i.d.x, i.d.y});
  std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return std::tie(a.d.cls, a.d.x, a.d.y, a.d.name) < std::tie(b.d.cls, b.d.x, b.d.y, b.d.name); });
  // The same station or shop is often drawn twice, as a point and as an area.
  { std::vector<Impl::Item> u; u.reserve(items.size()); for (auto& i : items) { bool dup = false; if (i.d.type == uint8_t(DocType::Poi) || i.d.type == uint8_t(DocType::Nature)) for (size_t k = u.size(); k-- > 0 && u[k].d.cls == i.d.cls && i.d.x - u[k].d.x < 4000 && !dup;) if (u[k].d.name == i.d.name && dist({u[k].d.x, u[k].d.y}, {i.d.x, i.d.y}) < (i.d.cls == classId("station") ? 350 : i.d.name ? 90 : 25)) { dup = true; if (!u[k].d.extra) u[k].d.extra = i.d.extra; } if (!dup) u.push_back(std::move(i)); } items.swap(u); }
  std::vector<Doc> docs; docs.reserve(items.size()); std::vector<uint32_t> classStart(std::size(kClass) + 1, 0); std::unordered_map<std::string, std::vector<uint32_t>> inv;
  for (uint32_t i = 0; i < items.size(); ++i) {
    auto& it = items[i]; ++classStart[size_t(it.d.cls) + 1]; { SV const nm = m->get(it.d.name); size_t const cut = [&] { size_t const c = nm.find(" - "); if (c == SV::npos) return c; SV const half = nm.substr(0, c); size_t const one = it.words.find(half); return one != SV::npos && it.words.find(half, one + 1) != SV::npos ? c : SV::npos; }(), all = splitWords(foldText(nm)).size(), a = cut == SV::npos ? 0 : splitWords(foldText(nm.substr(0, cut))).size(); it.d.words = uint8_t(std::min<size_t>(255, a && a < all ? std::min(a, all - a) : all)); }  // "Grand-Place - Grote Markt": one half is the whole name
    // Posting: document * 2, +1 when the word is only the town or postcode.
    if (SV const n = it.words; n.find("'s") != SV::npos || n.find("\u2019s") != SV::npos) {  // "King's Cross" is also typed "kings cross"
      std::string more, w; for (size_t k = 0; k < n.size(); ++k) { size_t const skip = n[k] == '\'' ? 1 : n.substr(k).starts_with("\u2019") ? 3 : 0; if (skip && !w.empty() && k + skip < n.size() && n[k + skip] == 's' && (k + skip + 1 == n.size() || n[k + skip + 1] == ' ')) { more += ' '; more += w; more += 's'; } if (n[k] == ' ' || skip) w.clear(); else w += n[k]; }
      it.words += more;
    }
    auto add = [&](std::string const& s, uint32_t far) { for (auto& w : splitWords(foldText(s))) { auto& v = inv[w.substr(0, 40)]; if (v.empty() || (v.back() >> 1) != i) v.push_back(i * 2 + far); } };
    add(it.words, 0); add(std::string(m->get(it.d.city)), 1); if (it.d.name) if (SV k = kindWords(kClass[it.d.cls]); !k.empty()) add(std::string(k), 1); if (it.d.type == uint8_t(DocType::Street) && it.d.extra) add(std::string(m->get(it.d.extra)), 1); docs.push_back(it.d); drop(it.words);
  }
  drop(items); for (size_t i = 1; i < classStart.size(); ++i) classStart[i] += classStart[i - 1];
  std::vector<std::string> words; for (auto& [k, _] : inv) words.push_back(k); std::sort(words.begin(), words.end());
  std::vector<uint32_t> wordAt, postAt; std::string posts;
  for (auto& w : words) { wordAt.push_back(m->str(w)); postAt.push_back(uint32_t(posts.size())); auto& v = inv[w]; putVarint(posts, v.size()); uint32_t p = 0; for (uint32_t x : v) { putVarint(posts, x - p); p = x; } }
  auto bytes = [](auto const& v) { return SV(reinterpret_cast<char const*>(v.data()), v.size() * sizeof(v[0])); };
  out.addSection("sdocs", bytes(docs)); out.addSection("sclass", bytes(classStart)); out.addSection("swords", bytes(wordAt)); out.addSection("spostat", bytes(postAt)); out.addSection("sposts", posts); out.addSection("saddr", lists); out.addSection("sstr", m->pool);
}

// ---- queries ----
template <class T> static std::span<T const> spanOf(SV d) { if (d.size() % sizeof(T)) throw Error("damaged search data"); return {reinterpret_cast<T const*>(d.data()), d.size() / sizeof(T)}; }
Search::Search(Pack const& p) {
  m_docs = spanOf<Doc>(p.section("sdocs")); if (m_docs.empty()) return;
  m_class = spanOf<uint32_t>(p.section("sclass")); m_words = spanOf<uint32_t>(p.section("swords")); m_posts = spanOf<uint32_t>(p.section("spostat")); m_post = p.section("sposts"); m_addr = p.section("saddr"); m_str = p.section("sstr");
  if (m_class.size() < 56 || m_class.size() > std::size(kClass) + 1 || m_class.back() != m_docs.size() || m_words.size() != m_posts.size()) throw Error("damaged search data");
}
SV Search::str(uint32_t o) const { if (!o) return {}; if (o >= m_str.size()) throw Error("damaged search data"); Reader r(m_str.substr(o)); return r.lenBytes(); }
SV Search::word(size_t i) const { return str(m_words[i]); }
std::span<Doc const> Search::ofClass(SV c) const { size_t i = classId(c); if (!i || m_docs.empty() || i + 1 >= m_class.size()) return {}; return m_docs.subspan(m_class[i], m_class[i + 1] - m_class[i]); }
static double metresBetween(Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y / 2 + b.y / 2); }

Hit Search::hit(Doc const& d, Pt near) const {
  Hit h{DocType(d.type), std::string(str(d.name)), std::string(str(d.city)), std::string(kClass[d.cls]), d.type == uint8_t(DocType::Poi) ? std::string(str(d.extra)) : std::string(), {}, {d.x, d.y}, metresBetween({d.x, d.y}, near), 0};
  if (h.city == h.name) h.city.clear();
  if (h.cls == "street") h.cls = "street"; else if (d.type == uint8_t(DocType::Nature) && d.info) h.extra = std::to_string(d.info) + " m";
  return h;
}
// House numbers as people write them: "12 a", "14 bis", "420/54", "51-53", "25-1". One spelling: small letters, no gaps, / between the parts.
static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool letter(char c) { return c >= 'a' && c <= 'z'; }
static size_t houseNumber(SV s, size_t i, std::string& out) {  // from i; where it ends, 0: none
  auto part = [&](size_t& k, bool first) { size_t b = k; while (k < s.size() && digit(s[k])) ++k; size_t const d = k - b; if (d > 5 || (first && !d)) return false; size_t const l = k; while (k < s.size() && (letter(s[k]) || uint8_t(s[k]) >= 0x80)) ++k; if (k - l > (d ? 6 : 2) || (k < s.size() && digit(s[k]) && k - l > 1)) return false; if (k == b) return false; if (k < s.size() && digit(s[k])) { while (k < s.size() && digit(s[k])) ++k; } out += s.substr(b, k - b); return true; };
  out.clear(); size_t k = i; if (!part(k, true)) return 0; size_t end = k;
  for (;;) {
    size_t n = end; while (n < s.size() && s[n] == ' ') ++n; if (n >= s.size()) break;
    if (s[n] == '/' || s[n] == '-') { bool const dash = s[n] == '-'; ++n; while (n < s.size() && s[n] == ' ') ++n; size_t const had = out.size(), b = n; out += '/'; if (n >= s.size() || !part(n, false)) { out.resize(had); break; }
      size_t digits = 0; while (digits < n - b && digit(s[b + digits])) ++digits; if (dash && digits == 3 && n - b == 3 && had == end - i && (had == 2 || had == 4)) { out.resize(had); return 0; }  // 00-950 and 1000-001 are postcodes
      end = n; continue; }
    if (n > end && end > i && digit(out.back()) && (s[n] == 'k' || s.substr(n, 2) == "\xd0\xba")) {  // "8 k-6" in Riga, "12 к2" in Russian: part of a block
      size_t e = n + (s[n] == 'k' ? 1 : 2); if (e < s.size() && s[e] == '-') ++e; size_t const b = e; while (e < s.size() && digit(s[e])) ++e; if (e > b && e - b < 4 && (e == s.size() || !letter(s[e]))) { out += "/k"; out += s.substr(b, e - b); end = e; continue; } }
    if (n > end) { size_t e = n; while (e < s.size() && letter(s[e])) ++e; SV const w = s.substr(n, e - n);
      if (w.size() == 1) { size_t f = e; while (f < s.size() && s[f] == ' ') ++f; size_t g = f; while (g < s.size() && letter(s[g])) ++g; SV const next = s.substr(f, g - f); if (next == "street" || next == "st" || next == "avenue" || next == "ave" || next == "road" || next == "rd" || next == "place" || next == "pl" || next.starts_with("stre")) break; }  // "2902 S Street"
      if ((w.size() == 1 || w == "bis" || w == "ter" || w == "quater") && (e == s.size() || s[e] == ' ' || s[e] == ',' || s[e] == '/') && !letter(out.back())) { out += w; end = e; continue; } }
    break;
  }
  return end;
}
static std::vector<int> numbersIn(SV s) { std::vector<int> v; for (size_t i = 0; i < s.size();) if (digit(s[i])) { int n = 0; while (i < s.size() && digit(s[i])) { if (n < 100000) n = n * 10 + (s[i] - '0'); ++i; } v.push_back(n); } else ++i; return v; }
// 3: that number, 2: one of its parts ("54" for 420/54, "52" for 51-53), 1: the closest one, 0: nothing near it.
int Search::house(Doc const& d, SV nr, Pt& p, std::string& found) const {
  if (d.type != uint8_t(DocType::Street) || !d.info || d.info > m_addr.size()) return 0;
  Reader r(m_addr.substr(d.info - 1)); auto const want = numbersIn(nr); int best = 0, bestDiff = 14; if (want.empty()) return 0; bool const single = nr.find('/') == SV::npos;
  for (uint64_t n = r.varint(); n--;) {
    SV s = r.lenBytes(); int32_t x = int32_t(d.x + r.svarint()), y = int32_t(d.y + r.svarint()); std::string const f = foldText(s); std::string c; size_t b = 0; while (b < f.size() && !digit(f[b])) ++b; if (!houseNumber(f, b, c)) continue;
    if (hide && c == nr) continue; if (c == nr) { p = {x, y}; found = s; return 3; }
    bool part = false; size_t const cut = c.find('/'); SV const cv = c;
    if (single) { if (cut != SV::npos) { for (size_t q = 0; q <= cv.size();) { size_t const e = std::min(cv.find('/', q), cv.size()); part |= cv.substr(q, e - q) == nr; q = e + 1; } if (auto const h = numbersIn(c); !part && h.size() == 2 && s.find('-') != SV::npos && nr.size() < 4) part = h[0] < want[0] && want[0] < h[1] && h[1] - h[0] < 40 && (h[0] ^ want[0]) % 2 == 0; } }
    else part = cut == SV::npos ? nr.substr(0, nr.find('/')) == cv || nr.substr(nr.rfind('/') + 1) == cv : nr.substr(0, nr.find('/')) == cv.substr(0, cut);
    if (part) { if (best < 2) { best = 2; p = {x, y}; found = s; } continue; }
    if (best > 1) continue; for (int const h : numbersIn(c)) { int const diff = std::abs(h - want[0]) * 2 + ((h ^ want[0]) & 1); if (diff < bestDiff) { bestDiff = diff; best = 1; p = {x, y}; found = s; } }  // unknown number: the closest one, better on the same side
  }
  return best;
}
void Search::houses(Doc const& d, std::vector<std::pair<std::string, Pt>>& out) const {
  if (d.type != uint8_t(DocType::Street) || !d.info || d.info > m_addr.size()) return;
  Reader r(m_addr.substr(d.info - 1)); for (uint64_t n = r.varint(); n--;) { SV const s = r.lenBytes(); int32_t const x = int32_t(d.x + r.svarint()), y = int32_t(d.y + r.svarint()); out.push_back({std::string(s), {x, y}}); }
}
void Search::withWord(SV w, bool begins, std::vector<uint32_t>& docs, bool town) const {
  size_t lo = 0, hi = m_words.size(); while (lo < hi) { size_t k = (lo + hi) / 2; if (word(k) < w) lo = k + 1; else hi = k; }
  for (; lo < m_words.size() && (begins ? word(lo).starts_with(w) : word(lo) == w); ++lo) { Reader r(m_post.substr(m_posts[lo])); uint32_t p = 0; for (uint64_t c = r.varint(); c--;) { p += uint32_t(r.varint()); if (p >> 1 >= m_docs.size()) throw Error("damaged search data"); if (bool(p & 1) == town) docs.push_back(p >> 1); } }
}
std::vector<Hit> Search::nearest(SV cls, Pt near, size_t limit) const {
  auto ds = ofClass(cls); std::vector<std::pair<double, Doc const*>> v; for (auto const& d : ds) v.push_back({metresBetween({d.x, d.y}, near), &d});
  size_t n = std::min(limit, v.size()); std::partial_sort(v.begin(), v.begin() + long(n), v.end(), [](auto& a, auto& b) { return a.first < b.first; }); std::vector<Hit> o; for (size_t i = 0; i < n; ++i) o.push_back(hit(*v[i].second, near)); return o;
}

static int editDistance(SV a, SV b, int limit) {  // b may go on after a (prefix)
  std::vector<int> prev(b.size() + 1), cur(b.size() + 1), prev2; for (size_t j = 0; j <= b.size(); ++j) prev[j] = int(j);
  for (size_t i = 1; i <= a.size(); ++i) {
    cur[0] = int(i); int low = cur[0];
    for (size_t j = 1; j <= b.size(); ++j) { cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] != b[j - 1])}); if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1] && !prev2.empty()) cur[j] = std::min(cur[j], prev2[j - 2] + 1); low = std::min(low, cur[j]); }
    if (low > limit) return limit + 1;
    prev2 = prev; prev.swap(cur);
  }
  int r = prev[b.size()]; for (size_t j = a.size() > size_t(limit) ? a.size() - size_t(limit) : 0; j <= b.size(); ++j) r = std::min(r, prev[j]); return r;
}

void Search::alike(SV w, std::vector<uint32_t>& docs) const {
  int const lim = w.size() >= 8 ? 2 : 1; for (size_t k = 0; k < m_words.size(); ++k) { SV const f = word(k); if (f.size() + size_t(lim) < w.size() || f.size() > w.size() + size_t(lim) || (f[0] != w[0] && f.size() > 1 && f[1] != w[1])) continue; if (f != w && editDistance(w, f, lim) <= lim) withWord(f, false, docs); }
}
std::vector<Hit> Search::find(SV query, Pt near, size_t limit, bool joined, bool whole) const {
  Pt const from = near;
  std::vector<Hit> out; if (m_docs.empty()) return out;
  std::string const folded = foldText(query.substr(0, 200)); std::vector<std::string> q; bool parts = false;
  if (!joined) q = splitWords(folded); else for (size_t i = 0, b = 0; i <= folded.size(); ++i) {  // words; a house number stays in one piece
    bool const start = i < folded.size() && digit(folded[i]) && (!i || (!letter(folded[i - 1]) && !digit(folded[i - 1]) && uint8_t(folded[i - 1]) < 0x80)); std::string nr; size_t const e = start ? houseNumber(folded, i, nr) : 0;
    if (e) { for (auto& w : splitWords(SV(folded).substr(b, i - b))) q.push_back(w); if (e - i != nr.size() || nr.find('/') != nr.npos) parts = true; q.push_back(nr); b = e; i = e - 1; } else if (i == folded.size() && b < i) for (auto& w : splitWords(SV(folded).substr(b))) q.push_back(w); }
  if (q.empty()) return out; if (q.size() > 8) q.resize(8);
  // A British postcode, in one word or two. Next to other words it says where to look.
  std::vector<Hit> atCode; if (size_t const c = m_class.size() > classId("postcode") ? 1 : 0) for (size_t i = 0; i < q.size() && atCode.empty(); ++i) for (size_t two = 0; two < 2; ++two) {
    if (two && i + 1 >= q.size()) break; std::string const w = two ? q[i] + q[i + 1] : q[i]; size_t const cut = postcode(w); if (!cut || (two && cut != q[i].size())) continue;
    auto const ds = ofClass("postcode"); std::string const want = w.substr(0, cut) + " " + w.substr(cut); for (auto const& d : ds) if (foldText(str(d.name)) == want) { atCode.push_back(hit(d, near)); atCode.back().score = 90; break; }
    if (atCode.empty()) {  // not in the map: the middle of those that begin alike, "SW11 3"
      std::string const part = want.substr(0, cut + 2); std::vector<int32_t> x, y; for (auto const& d : ds) if (foldText(str(d.name)).starts_with(part)) { x.push_back(d.x); y.push_back(d.y); }
      if (x.size() < 3) break; for (auto* k : {&x, &y}) std::nth_element(k->begin(), k->begin() + long(k->size() / 2), k->end());
      Doc d{x[x.size() / 2], y[y.size() / 2], 0, 0, 0, 0, uint8_t(DocType::Place), classId("postcode"), 1, 0}; atCode.push_back(hit(d, near)); atCode[0].name = part; for (char& k : atCode[0].name) k = char(toupper(uint8_t(k))); atCode[0].score = 80;
    }
    q.erase(q.begin() + long(i), q.begin() + long(i + 1 + two)); near = atCode[0].p; break; }
  if (q.empty()) return atCode;
  bool const open = !query.empty() && query.back() != ' ' && query.back() != ',';  // the last word may be unfinished
  for (size_t i = 0; i + 1 < q.size(); ++i) if (digit(q[i + 1][0]) && q.size() > 2 && (q[i] == "no" || q[i] == "nr" || q[i] == "num" || q[i] == "numero" || q[i] == "nº" || q[i] == "дом" || q[i] == "д")) { q.erase(q.begin() + long(i)); break; }  // "No: 17"
  // Which of the numbers is the house number, every street decides itself: "Strasse des 17. Juni 135", "11 Listopada 16b". Four digits may also be a postcode: only if that house exists.
  uint8_t numbers = 0; for (size_t i = 0; i < q.size() && q.size() > 1; ++i) if (digit(q[i][0]) && (q[i].size() <= 5 || q[i].find('/') != std::string::npos || q[i].find_first_not_of("0123456789") != std::string::npos)) numbers |= uint8_t(1u << i);
  // 1. Category words list the closest places of that kind.
  std::string phrase; for (auto& w : q) { if (!phrase.empty()) phrase += ' '; phrase += w; } SV cat;
  if (phrase.size() >= 2) for (auto const& c : kCategories) { size_t b = 0; while (b <= c.words.size()) { size_t e = std::min(c.words.find('|', b), c.words.size()); SV w = c.words.substr(b, e - b); if (w == phrase || (open && phrase.size() >= 4 && w.starts_with(phrase) && cat.empty())) { cat = c.cls; if (w == phrase) goto found; } b = e + 1; } }
found:
  if (!cat.empty()) { auto v = nearest(cat, near, std::max<size_t>(8, limit * 2 / 3)); for (auto& h : v) h.score = 100; out = std::move(v); }
  // 2. Words of the index. Per document: which query words matched and how well.
  size_t const n = q.size(); struct Cell { uint8_t name = 0, any = 0; float s = 0; }; std::vector<Cell> cells(m_docs.size()); std::vector<uint32_t> touched;
  auto run = [&](bool fuzzy) {
    for (uint32_t d : touched) cells[d] = {}; touched.clear();
    for (size_t i = 0; i < n; ++i) {
      std::vector<std::pair<size_t, float>> ws; std::string const& w = q[i];
      auto range = [&](std::string const& x, float base) {
        size_t lo = 0, hi = m_words.size(); while (lo < hi) { size_t k = (lo + hi) / 2; if (word(k) < SV(x)) lo = k + 1; else hi = k; }
        for (; lo < m_words.size() && word(lo).starts_with(x); ++lo) { SV f = word(lo); if (f == x) ws.push_back({lo, base}); else if (x.size() >= (n > 1 && digit(x[0]) ? (i + 1 == n && open ? 4u : 9u) : 2u) || (i + 1 == n && n > 1 && !digit(x[0]))) ws.push_back({lo, base * ((i + 1 == n && open) ? .8f : .62f) * (.8f + .2f * float(x.size()) / float(f.size()))}); }
      };
      range(w, 1);
      if (std::string alt = w; w.size() > 3) {  // Zuerich, Muenchen
        bool ch = false; for (char const* d : {"ae", "oe", "ue"}) for (size_t k = 0; (k = alt.find(d, k)) != std::string::npos;) { alt.erase(k + 1, 1); ch = true; ++k; }
        if (ch) range(alt, .95f);
        if (w.ends_with("str")) range(w + "asse", .97f);
      }
      if (fuzzy && w.size() >= 4 && !(w[0] >= '0' && w[0] <= '9')) { int lim = w.size() >= 8 ? 2 : 1; for (size_t k = 0; k < m_words.size(); ++k) { SV f = word(k); if (f.size() + size_t(lim) < w.size() || f.size() > w.size() + ((i + 1 == n && open) || w.ends_with("str") ? 8u : unsigned(lim))) continue; if (f[0] != w[0] && f.size() > 1 && f[1] != w[1]) continue; int e = editDistance(w, f, lim); if (e > 0 && e <= lim) ws.push_back({k, e == 1 ? .6f : .4f}); } }
      std::sort(ws.begin(), ws.end(), [](auto& a, auto& b) { return a.second > b.second; }); uint8_t const bit = uint8_t(1u << i);
      for (auto [k, s] : ws) { Reader r(m_post.substr(m_posts[k])); uint32_t p = 0; for (uint64_t c = r.varint(); c--;) { p += uint32_t(r.varint()); uint32_t d = p >> 1; if (d >= cells.size()) throw Error("damaged search data"); auto& z = cells[d]; if (z.any & bit) continue; if (!z.any) touched.push_back(d); z.any |= bit; if (!(p & 1)) z.name |= bit; z.s += p & 1 ? s * .55f : s; } }
    }
  };
  std::vector<std::pair<double, uint32_t>> best; uint8_t const full = uint8_t((1u << n) - 1);
  auto numberOf = [&](uint32_t d, bool& sure) { auto const& x = m_docs[d]; if (x.type != uint8_t(DocType::Street) || !x.info || !numbers) return -1; uint8_t const miss = full & uint8_t(~cells[d].any); sure = miss; if (miss) return std::has_single_bit(miss) && (miss & numbers) ? std::countr_zero(miss) : -1; uint8_t const l = numbers & uint8_t(~cells[d].name); return l ? std::countr_zero(l) : -1; };
  std::array<uint8_t, std::size(kClass)> kinds{};  // which words name the type of place, like "Bahnhof" in "Bahnhof Bern"
  for (size_t c = 0; c < std::size(kClass); ++c) for (auto const& w : splitWords(std::string(kindWords(kClass[c])))) for (size_t i = 0; i < n; ++i) if (q[i] == w) kinds[c] |= uint8_t(1u << i);
  auto collect = [&] {
    best.clear();
    for (uint32_t d : touched) {
      auto const& z = cells[d]; auto const& x = m_docs[d]; uint8_t need = full; bool sure; if (int const nr = numberOf(d, sure); nr >= 0) need &= uint8_t(~(1u << nr));
      if ((z.any & need) != need || !z.name) continue;
      int const words = std::popcount(z.name); double s = z.s / double(n) + (words >= x.words ? .45 : .25 * words / std::max<int>(1, x.words));
      if (uint8_t k = x.type == uint8_t(DocType::Poi) && x.cls < kinds.size() ? uint8_t(kinds[x.cls] & ~z.name) : uint8_t(0)) s += .45 * std::popcount(k) / double(n) + .25;
      double const km = metresBetween({x.x, x.y}, near) / 1000;
      switch (DocType(x.type)) {
        case DocType::Place: s += .075 * std::log10(1.0 + x.info) + (x.cls == classId("hamlet") ? -.1 : x.info ? .12 : x.cls == classId("suburb") ? .03 : .06) - .16 * std::log10(1 + km / 3); break;
        case DocType::Street: s += .1 + std::min<int>(x.rank, 30) * .002 - .2 * std::log10(1 + km); break;
        case DocType::Nature: s += (x.cls == classId("lake") ? .15 : .05) - .15 * std::log10(1 + km / 5); break;
        case DocType::Poi: if (kClass[x.cls] == "airport") s += .25 - x.rank * .004 - .1 * std::log10(1 + km); else s += .16 - x.rank * .004 - .21 * std::log10(1 + km); break;
      }
      best.push_back({s, d});
    }
  };
  run(false); collect(); if (best.empty() && cat.empty() && whole) { run(true); collect(); for (auto& b : best) b.first -= .3; }
  size_t const take = std::min(best.size(), numbers ? limit * 10 : limit * 3); std::partial_sort(best.begin(), best.begin() + long(take), best.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
  size_t const fixed = out.size();
  for (size_t i = 0; i < take && out.size() < (numbers ? limit * 10 : limit + 4); ++i) {
    auto const& d = m_docs[best[i].second]; Hit h = hit(d, near); h.score = best[i].first; bool sure = false; int const nr = numberOf(best[i].second, sure);
    { // What is shown should be what was typed: a hotel that only knows the station by another name comes later.
      std::string shown = ' ' + foldText(h.name) + ' '; std::string flat; for (size_t k = 0; k < shown.size(); ++k) if (shown[k] != '\'') flat += shown[k]; bool all = n > 0; for (size_t k = 0; k < n; ++k) if (int(k) != nr && flat.find(q[k]) == std::string::npos && shown.find(q[k]) == std::string::npos && !(cells[best[i].second].name >> k & 1)) all = false;
      bool some = false; for (size_t k = 0; k < n; ++k) some |= int(k) != nr && q[k].size() > 1 && (flat.find(q[k]) != std::string::npos || shown.find(q[k]) != std::string::npos); bool const code = n == 1 && q[0].size() == 3 && kClass[d.cls] == "airport" && d.rank < 60 && cells[best[i].second].s >= 1; if (code) h.score += .5; else if (d.type == uint8_t(DocType::Poi) && !some) h.score -= .35;  /* "LAX" */
      auto whole = [&](SV x) { std::string y; for (auto const& w : splitWords(x)) { if (!y.empty()) y += ' '; y += w; } return y == phrase; }; size_t const half = d.words < splitWords(foldText(h.name)).size() ? flat.find(" - ") : std::string::npos; if (all && (whole(flat) || (half != std::string::npos && (whole(SV(flat).substr(0, half)) || whole(SV(flat).substr(half + 3)))))) h.score += n > 1 ? .25 : .15; else if (d.type == uint8_t(DocType::Street) && d.words > 1 && (' ' + phrase + ' ').find(flat) != std::string::npos) h.score += .3;  // "station road harrow"
    }
    if (nr >= 0) { Pt p; std::string f; std::string const& w = q[size_t(nr)]; int const g = house(d, w, p, f); bool const code = w.size() >= 4 && w.find_first_not_of("0123456789") == std::string::npos; if (g < 2 && code && sure) continue; if (g > 1 || (g && sure)) { h.score += g == 3 ? .5 : g == 1 ? .1 : w.find('/') == std::string::npos ? .4 : .2; h.p = p; h.number = f; h.exact = g == 3; h.metres = metresBetween(p, near); } else if (sure) h.score -= .3; }
    bool dup = false; for (auto const& o : out) dup |= o.name == h.name && o.number == h.number && (metresBetween(o.p, h.p) < 400 || (o.city == h.city && o.type == h.type && h.type == DocType::Street)); if (!dup) out.push_back(std::move(h));
  }
  std::stable_sort(out.begin() + long(fixed), out.end(), [](auto& a, auto& b) { return a.score > b.score; }); if (out.size() > limit) out.resize(limit); if (!out.empty() || !whole) return out;
  if (joined && parts) return find(query, from, limit, false);
  // Nothing at all: which flat it is does not matter for the way, and one word may be wrong ("Gare de Lyon Part-Dieu"). Such answers come after all others.
  auto without = [&](size_t a, size_t b) { std::string s; for (size_t i = 0; i < n; ++i) if (i < a || i >= b) { s += q[i]; s += ' '; } auto v = find(s, from, limit, true, false); std::erase_if(v, [](Hit const& h) { return h.score >= 80; }); return v; };
  for (size_t i = 1; i + 1 < n; ++i) for (SV w : {"int", "interno", "scala", "apt", "apartment", "suite", "ste", "unit", "flat", "floor", "etage", "piso", "app", "lok", "m"}) if (q[i] == w && (digit(q[i + 1][0]) || q[i + 1].size() == 1)) if (auto v = without(i, i + 2); !v.empty()) { for (auto& h : v) h.score -= .3; return v; }
  if (n < 3) return out;
  for (size_t i = 0; i < n; ++i) { size_t left = 0; for (size_t k = 0; k < n; ++k) left += k != i && !digit(q[k][0]) && q[k].size() >= 4; if (!left) continue;
    for (auto& h : without(i, i + 1)) { h.score -= 1 + .03 * double(q[i].size()); bool dup = false; for (auto& o : out) if (o.p.x == h.p.x && o.p.y == h.p.y && o.name == h.name) { dup = true; o.score = std::max(o.score, h.score); } if (!dup) out.push_back(std::move(h)); } }
  std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.score > b.score; }); if (out.size() > 5) out.resize(5); return out;
}
Hit Search::describe(Pt p, double maxM) const {
  Hit best{}; best.metres = 1e18; int32_t const r = int32_t(maxM / metresPerUnit(p.y));
  for (size_t c = 1; c < std::size(kClass); ++c) {
    if (kClass[c] == "street" || kClass[c] == "suburb" || kClass[c] == "hamlet") continue; auto ds = m_docs.subspan(m_class[c], m_class[c + 1] - m_class[c]);
    for (auto it = std::lower_bound(ds.begin(), ds.end(), p.x - r, [](Doc const& d, int32_t x) { return d.x < x; }); it != ds.end() && it->x <= p.x + r; ++it) if (double m = metresBetween({it->x, it->y}, p); m <= maxM && it->name && m < best.metres) best = hit(*it, p);
  }
  return best;
}
Hit Search::address(Pt p, double maxM) const {
  Hit best{}; best.metres = 1e18; double const mpu = metresPerUnit(p.y); int32_t const r = int32_t(4000 / mpu); auto ds = ofClass("street"); std::vector<std::pair<std::string, Pt>> v;
  for (auto it = std::lower_bound(ds.begin(), ds.end(), p.x - r, [](Doc const& d, int32_t x) { return d.x < x; }); it != ds.end() && it->x <= p.x + r; ++it) {
    if (std::abs(int64_t(it->y) - p.y) > r || !it->info) continue; v.clear(); houses(*it, v);
    for (auto& [nr, q] : v) if (double const m = metresBetween(q, p); m <= maxM && m < best.metres) { best = hit(*it, p); best.number = nr; best.p = q; best.metres = m; SV const c = str(it->extra); best.extra = it->extra && std::none_of(c.begin(), c.end(), [](char k) { return isalpha(uint8_t(k)); }) ? std::string(c) : std::string(); }
  }
  return best;
}
}  // namespace viaro
