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
      else { o += char(c); o += s[i]; }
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
  struct Addr { uint32_t street, city, nr, code; Pt p; }; struct Way { uint32_t name; Pt p; float metres; }; struct Code { uint32_t code; Pt p; }; struct Item { Doc d; std::string words; };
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
  std::string o; for (auto const& i : t.items) if (i.key == "name" || i.key == "alt_name" || i.key == "short_name" || i.key == "official_name" || i.key == "loc_name" || i.key == "old_name" || i.key == "brand" || i.key == "uic_name" ||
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
  SV cls = poiClass(t, &rank); if (cls.empty() || cls == "signals") return;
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
  m->w[wi].ways.push_back({m->str(n), l[l.size() / 2], float(len * metresPerUnit(l[0].y))});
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
  std::string lists; struct Street { uint32_t name, city, code, list; Pt p; double metres; }; std::vector<Street> streets;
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
    if (best == SIZE_MAX) { byName.emplace(w.name, streets.size()); streets.push_back({w.name, townOf(w.p), 0, 0, w.p, w.metres}); } else streets[best].metres += w.metres;
  }
  drop(ways); drop(byName);
  { // The same street name more than once in a town: the quarter tells them apart, "Hampstead, London".
    std::unordered_map<uint64_t, uint32_t> count; for (auto const& s : streets) ++count[uint64_t(s.name) << 32 | s.city]; std::unordered_map<uint64_t, std::vector<std::pair<Pt, uint32_t>>> quarters;
    for (auto const& i : items) if (i.d.type == uint8_t(DocType::Place) && i.d.cls == classId("suburb")) quarters[cell(i.d.x >> S, i.d.y >> S)].push_back({{i.d.x, i.d.y}, i.d.name});
    for (auto& s : streets) if (s.city && count[uint64_t(s.name) << 32 | s.city] > 1) { double best = 4000; uint32_t q = 0; for (int dx = -2; dx <= 2; ++dx) for (int dy = -2; dy <= 2; ++dy) if (auto g = quarters.find(cell((s.p.x >> S) + dx, (s.p.y >> S) + dy)); g != quarters.end()) for (auto const& [p, name] : g->second) if (double d = dist(p, s.p); d < best) { best = d; q = name; }
      if (q && q != s.city) { std::string label(m->get(q)); label += ", "; label += m->get(s.city); s.city = m->str(label); } }
  }
  std::string scratch; for (auto const& s : streets) { Impl::Item i{{s.p.x, s.p.y, s.name, s.city, s.code, s.list, uint8_t(DocType::Street), classId("street"), 0, uint8_t(std::min(255.0, s.metres / 100))}, std::string(m->get(s.name))}; items.push_back(std::move(i)); }
  drop(streets);
  for (auto& i : items) if (!i.d.city && i.d.type != uint8_t(DocType::Place) && i.d.type != uint8_t(DocType::Nature)) i.d.city = townOf({i.d.x, i.d.y}); else if (i.d.type == uint8_t(DocType::Place) && (i.d.cls == classId("suburb") || i.d.cls == classId("hamlet") || i.d.cls == classId("postcode"))) i.d.city = townOf({i.d.x, i.d.y});
  std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return std::tie(a.d.cls, a.d.x, a.d.y, a.d.name) < std::tie(b.d.cls, b.d.x, b.d.y, b.d.name); });
  // The same station or shop is often drawn twice, as a point and as an area.
  { std::vector<Impl::Item> u; u.reserve(items.size()); for (auto& i : items) { bool dup = false; if (i.d.type == uint8_t(DocType::Poi) || i.d.type == uint8_t(DocType::Nature)) for (size_t k = u.size(); k-- > 0 && u[k].d.cls == i.d.cls && i.d.x - u[k].d.x < 4000 && !dup;) if (u[k].d.name == i.d.name && dist({u[k].d.x, u[k].d.y}, {i.d.x, i.d.y}) < (i.d.cls == classId("station") ? 350 : i.d.name ? 90 : 25)) { dup = true; if (!u[k].d.extra) u[k].d.extra = i.d.extra; } if (!dup) u.push_back(std::move(i)); } items.swap(u); }
  std::vector<Doc> docs; docs.reserve(items.size()); std::vector<uint32_t> classStart(std::size(kClass) + 1, 0); std::unordered_map<std::string, std::vector<uint32_t>> inv;
  for (uint32_t i = 0; i < items.size(); ++i) {
    auto& it = items[i]; ++classStart[size_t(it.d.cls) + 1]; it.d.words = uint8_t(std::min<size_t>(255, splitWords(foldText(m->get(it.d.name))).size()));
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
bool Search::house(Doc const& d, SV nr, Pt& p, std::string& found) const {
  if (d.type != uint8_t(DocType::Street) || !d.info || d.info > m_addr.size()) return false;
  Reader r(m_addr.substr(d.info - 1)); int bestDiff = 7; auto number = [](SV s) { int v = 0; size_t i = 0; while (i < s.size() && s[i] >= '0' && s[i] <= '9') v = v * 10 + (s[i++] - '0'); return v; }; int const want = number(nr);
  for (uint64_t n = r.varint(); n--;) {
    SV s = r.lenBytes(); int32_t x = int32_t(d.x + r.svarint()), y = int32_t(d.y + r.svarint()); std::string f = foldText(s); std::erase(f, ' ');
    if (f == nr) { p = {x, y}; found = s; return true; }
    int diff = std::abs(number(f) - want); if (diff < bestDiff) { bestDiff = diff; p = {x, y}; found = s; }  // unknown number: the closest one
  }
  return bestDiff < 7;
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

std::vector<Hit> Search::find(SV query, Pt near, size_t limit) const {
  std::vector<Hit> out; if (m_docs.empty()) return out;
  std::string const folded = foldText(query.substr(0, 200)); auto q = splitWords(folded); if (q.empty()) return out; if (q.size() > 8) q.resize(8);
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
  // House number: a word starting with a digit next to other words ("8", "12a"). "12 a" is joined.
  int nr = -1; std::string number; for (size_t i = 0; i < q.size() && q.size() > 1; ++i) if (q[i][0] >= '0' && q[i][0] <= '9' && q[i].size() <= 5 && !(q[i].size() == 4 && q[i].find_first_not_of("0123456789") == std::string::npos) && nr < 0) { nr = int(i); number = q[i]; }
  if (nr >= 0 && size_t(nr) + 1 < q.size() && q[size_t(nr) + 1].size() == 1 && isalpha(uint8_t(q[size_t(nr) + 1][0]))) { number += q[size_t(nr) + 1]; q.erase(q.begin() + nr + 1); }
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
        for (; lo < m_words.size() && word(lo).starts_with(x); ++lo) { SV f = word(lo); if (f == x) ws.push_back({lo, base}); else if (x.size() >= 2 || (i + 1 == n && n > 1)) ws.push_back({lo, base * ((i + 1 == n && open) ? .8f : .62f) * (.8f + .2f * float(x.size()) / float(f.size()))}); }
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
  std::vector<std::pair<double, uint32_t>> best; uint8_t const full = uint8_t((1u << n) - 1); auto exactNumber = [&](uint32_t d) { return cells[d].any & (1u << nr); };
  std::array<uint8_t, std::size(kClass)> kinds{};  // which words name the type of place, like "Bahnhof" in "Bahnhof Bern"
  for (size_t c = 0; c < std::size(kClass); ++c) for (auto const& w : splitWords(std::string(kindWords(kClass[c])))) for (size_t i = 0; i < n; ++i) if (q[i] == w) kinds[c] |= uint8_t(1u << i);
  auto collect = [&] {
    best.clear();
    for (uint32_t d : touched) {
      auto const& z = cells[d]; auto const& x = m_docs[d]; uint8_t need = full; if (nr >= 0 && x.type == uint8_t(DocType::Street) && x.info) need &= uint8_t(~(1u << nr));
      if ((z.any & need) != need || !z.name) continue;
      int const words = std::popcount(z.name); double s = z.s / double(n) + (words >= x.words ? .45 : .25 * words / std::max<int>(1, x.words));
      if (uint8_t k = x.type == uint8_t(DocType::Poi) && x.cls < kinds.size() ? uint8_t(kinds[x.cls] & ~z.name) : uint8_t(0)) s += .45 * std::popcount(k) / double(n) + .25;
      double const km = metresBetween({x.x, x.y}, near) / 1000;
      switch (DocType(x.type)) {
        case DocType::Place: s += .075 * std::log10(1.0 + x.info) + (x.cls == classId("hamlet") ? -.1 : .12) - .16 * std::log10(1 + km / 3); break;
        case DocType::Street: s += .1 + std::min<int>(x.rank, 30) * .002 - .2 * std::log10(1 + km); break;
        case DocType::Nature: s += (x.cls == classId("lake") ? .15 : .05) - .15 * std::log10(1 + km / 5); break;
        case DocType::Poi: if (kClass[x.cls] == "airport") s += .25 - .1 * std::log10(1 + km); else s += .16 - x.rank * .004 - .21 * std::log10(1 + km); break;
      }
      best.push_back({s, d});
    }
  };
  run(false); collect(); if (best.empty() && cat.empty()) { run(true); collect(); for (auto& b : best) b.first -= .3; }
  size_t const take = std::min(best.size(), limit * 3); std::partial_sort(best.begin(), best.begin() + long(take), best.end(), [](auto& a, auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
  size_t const fixed = out.size();
  for (size_t i = 0; i < take && out.size() < limit + 4; ++i) {
    auto const& d = m_docs[best[i].second]; Hit h = hit(d, near); h.score = best[i].first;
    { // What is shown should be what was typed: a hotel that only knows the station by another name comes later.
      std::string shown = ' ' + foldText(h.name) + ' '; std::string flat; for (size_t k = 0; k < shown.size(); ++k) if (shown[k] != '\'') flat += shown[k]; bool all = n > 0; for (size_t k = 0; k < n; ++k) if (int(k) != nr && flat.find(q[k]) == std::string::npos && shown.find(q[k]) == std::string::npos && !(cells[best[i].second].name >> k & 1)) all = false;
      bool some = false; for (size_t k = 0; k < n; ++k) some |= int(k) != nr && q[k].size() > 1 && (flat.find(q[k]) != std::string::npos || shown.find(q[k]) != std::string::npos); if (d.type == uint8_t(DocType::Poi) && !some) h.score -= .35; if (all && flat == ' ' + phrase + ' ') h.score += .15; else if (d.type == uint8_t(DocType::Street) && d.words > 1 && (' ' + phrase + ' ').find(flat) != std::string::npos) h.score += .3;  // "station road harrow"
    }
    if (nr >= 0 && d.type == uint8_t(DocType::Street) && !exactNumber(best[i].second)) { Pt p; std::string f; if (house(d, number, p, f)) { std::string g = foldText(f); std::erase(g, ' '); h.score += g == number ? .5 : .1; h.p = p; h.number = f; h.metres = metresBetween(p, near); } else h.score -= .3; }
    bool dup = false; for (auto const& o : out) dup |= o.name == h.name && o.number == h.number && (metresBetween(o.p, h.p) < 400 || (o.city == h.city && o.type == h.type && h.type == DocType::Street)); if (!dup) out.push_back(std::move(h));
  }
  std::stable_sort(out.begin() + long(fixed), out.end(), [](auto& a, auto& b) { return a.score > b.score; }); if (out.size() > limit) out.resize(limit); return out;
}
Hit Search::describe(Pt p, double maxM) const {
  Hit best{}; best.metres = 1e18; int32_t const r = int32_t(maxM / metresPerUnit(p.y));
  for (size_t c = 1; c < std::size(kClass); ++c) {
    if (kClass[c] == "street" || kClass[c] == "suburb" || kClass[c] == "hamlet") continue; auto ds = m_docs.subspan(m_class[c], m_class[c + 1] - m_class[c]);
    for (auto it = std::lower_bound(ds.begin(), ds.end(), p.x - r, [](Doc const& d, int32_t x) { return d.x < x; }); it != ds.end() && it->x <= p.x + r; ++it) if (double m = metresBetween({it->x, it->y}, p); m <= maxM && it->name && m < best.metres) best = hit(*it, p);
  }
  return best;
}
}  // namespace viaro
