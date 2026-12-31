#include "address.h"
#include "geom.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <functional>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <unordered_set>
namespace viaro {
using SV = std::string_view; using Str = std::string; using Words = std::vector<Str>;
namespace {
double apart(Pt a, Pt b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y) * metresPerUnit(a.y / 2 + b.y / 2); }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return c >= 'a' && c <= 'z'; }

// Kinds of streets with everything people write for them. The bit is the place in the list.
constexpr SV kTypes[] = {"calle c cl cll cle clle", "carrera cra cr kr kra krr crr cda", "avenida av ave avda avd aven avenue проспект просп prospekt aleja aleje bulvaris", "transversal tv tr trans transv tranv travessa trav travesia", "diagonal dg diag diagonal", "jiron jr jron",
    "pasaje psje pje pasaj psj passagem", "boulevard bulevar blvd bvd bv blv bld boul bvar blvr", "calzada calz czda", "callejon cjon cllon cjn clljn провулок пров переулок пер", "privada priv pvda", "cerrada cerr", "circuito cto circunvalar circunvalacion circular circ cq", "autopista autop aut",
    "carretera carr ctra crta carret", "ruta rn rp", "camino cno cam", "rua r", "alameda al alam", "praca pca plaza pza plz plazoleta plazuela largo lgo", "estrada estr", "rodovia rod", "ladeira beco", "paseo pso", "prolongacion prol prolong", "street str strasse rue ulica ul вулиця вул улица ул улицa iela utca caddesi cad caddes sokak sokagi οδος", "road rd", "peatonal", "via"};
constexpr uint32_t kCalle = 1, kCarrera = 2, kAvenida = 4, kNumbered = 31;  // the kinds that carry numbers as names
// Words that mean the same inside a name.
constexpr SV kSame[] = {"general gral gnral gal gen", "doctor dr doutor", "doctora dra doutora", "ingeniero ing engenheiro eng", "presidente pte pdte pres", "coronel cnel crnel cel", "capitan cap capitao", "teniente tte ten tenente", "sargento sgto", "almirante alte alm almte",
    "gobernador gob gdor governador gov", "santo sto", "santa sta", "san s sn sao", "nuestra ntra nossa", "senora sra senhora", "senor sr senhor", "mariscal mcal marechal mal", "maestro mtro mto mestre", "maestra mtra", "profesor prof professor", "profesora profa professora", "licenciado lic", "arquitecto arq arquiteto",
    "presbitero pbro", "hermanos hnos irmaos", "francisco fco", "maria ma", "norte nte", "oriente ote", "poniente pte pon", "nueva nva nova", "nuevo nvo novo", "ministro min", "senador sen", "deputado dep diputado", "conselheiro cons", "visconde visc", "brigadeiro brig brigadier", "republica rep", "independencia indep independ", "padre pe pbro",
    "comandante cmdte comte cmte cdte", "comodoro cdro como", "desembargador des", "ciudad cdad", "central ctral", "monsenor mons monsenhor", "intendente int", "contraalmirante calte", "vicealmirante valte", "libertador lib libert", "gran grl", "jose j", "juan j joao", "junior jr", "embajador emb embaixador", "secretario srio", "universidad univ universidade", "internacional intl",
    "1 1ro 1er 1o primero primera primeiro primeira 1ra uno um", "2 2do 2da 2o dos segundo segunda dois", "3 3ro 3er 3ra tres tercero tercera terceiro terceira", "4 4to 4ta cuatro cuarto cuarta quatro quarta quarto", "5 5to 5ta cinco quinto quinta", "6 6to 6ta seis sexto sexta", "7 7mo 7ma siete sete septimo septima setimo setima", "8 8vo 8va ocho oito octavo octava oitavo oitava",
    "9 9no 9na nueve nove noveno novena nono nona", "10 10mo 10ma diez dez decimo decima", "11 once onze", "12 doce doze", "13 trece treze", "14 catorce quatorze", "15 quince quinze", "16 dieciseis dezesseis", "18 dieciocho dezoito", "19 diecinueve", "20 veinte vinte", "21 veintiuno", "24 veinticuatro", "25 veinticinco", "27 veintisiete", "28 veintiocho", "30 treinta"};
constexpr SV kSmall = " de del la las los el y e do da dos das a al o os as en of the lo ";
constexpr SV kEnglish = " street avenue ave road rd boulevard blvd drive lane place parkway ";
constexpr SV kUnits = " apto apt aptos apartamento apartado ap depto dpto dto departamento dep piso oficina ofic ofc ofi of local loc interior int torre tor bloque blq bl bloco casa suite edificio edif ed manzana mz mza mzna lote lt lte quadra qd sala conjunto conj cj andar unidad bodega bod planta timbre km cp cep zip fundos fondo ";
constexpr SV kLands[] = {"peru", "argentina", "chile", "brasil", "brazil", "colombia", "costa rica", "nicaragua", "honduras", "uruguay", "paraguay", "bolivia", "ecuador", "venezuela", "cuba", "republica dominicana", "dominican republic", "puerto rico", "espana", "estados unidos", "estados unidos mexicanos", "centroamerica"};
constexpr SV kMarks = " # no nro num numero nr n numeral number nos ";

bool in(SV list, SV w) { size_t const k = list.find(w); if (w.empty()) return false; for (size_t i = k; i != SV::npos; i = list.find(w, i + 1)) if ((!i || list[i - 1] == ' ') && (i + w.size() == list.size() || list[i + w.size()] == ' ')) return true; return false; }
uint32_t typeOf(SV w) { static auto const m = [] { std::unordered_map<Str, uint32_t> m; for (size_t i = 0; i < std::size(kTypes); ++i) for (auto& x : splitWords(kTypes[i])) m[x] |= 1u << i; m["ak"] = kCarrera | kAvenida; m["ac"] = kCalle | kAvenida; m["acl"] = kCalle | kAvenida; return m; }(); auto const i = m.find(Str(w)); return i == m.end() ? 0 : i->second; }
std::vector<uint8_t> const& groupsOf(SV w) { static std::vector<uint8_t> const none; static auto const m = [] { std::unordered_map<Str, std::vector<uint8_t>> m; for (size_t i = 0; i < std::size(kSame); ++i) for (auto& x : splitWords(kSame[i])) m[x].push_back(uint8_t(i)); return m; }(); auto const i = m.find(Str(w)); return i == m.end() ? none : i->second; }
bool same(SV a, SV b) { if (a == b) return true; for (uint8_t x : groupsOf(a)) for (uint8_t y : groupsOf(b)) if (x == y) return true; return false; }
// 1 north, 2 south, 4 east, 8 west; single letters only where a letter can mean nothing else.
uint8_t sideOf(SV w, bool letters) { if (w == "norte" || w == "nte" || w == "north") return 1; if (w == "sur" || w == "sul" || w == "south") return 2; if (w == "este" || w == "oriente" || w == "ote" || w == "east" || w == "leste") return 4; if (w == "oeste" || w == "poniente" || w == "pte" || w == "west" || w == "occidente" || w == "occ") return 8;
  if (w == "noreste" || w == "nordeste" || w == "ne" || w == "northeast" || w == "nororiente") return 5; if (w == "noroeste" || w == "no" || w == "nw" || w == "northwest" || w == "noroccidente") return 9; if (w == "sureste" || w == "sudeste" || w == "se" || w == "southeast" || w == "suroriente") return 6; if (w == "suroeste" || w == "sudoeste" || w == "so" || w == "sw" || w == "southwest" || w == "suroccidente") return 10;
  if (letters && w.size() == 1) switch (w[0]) { case 'n': return 1; case 's': return 2; case 'e': return 4; case 'o': case 'w': return 8; } return 0; }
int valueOf(SV s) { int n = 0; for (char c : s) { if (!digit(c)) break; if (n < 1000000) n = n * 10 + c - '0'; } return n; }
// "5a", "5ta", "quinta" are 5; "69a" stays (a street between 69 and 70). ordinal: next to "avenida" or "calle" also "5a" is a number.
Str numberOf(SV w, bool ordinal) {
  if (!w.empty() && digit(w[0])) { size_t d = 0; while (d < w.size() && digit(w[d])) ++d; SV const t = w.substr(d); if (d > 4) return {}; if (t.empty() || t.size() == 1) return Str(ordinal && t == "a" ? w.substr(0, d) : w); if (t == "ta" || t == "to" || t == "ra" || t == "ro" || t == "er" || t == "da" || t == "do" || t == "ma" || t == "mo" || t == "va" || t == "vo" || t == "na" || t == "no" || t == "th" || t == "st" || t == "nd" || t == "rd") return Str(w.substr(0, d)); if (t.size() < 6) return Str(w); return {}; }
  if (w.size() > 2) for (uint8_t g : groupsOf(w)) if (digit(kSame[g][0])) return Str(kSame[g].substr(0, kSame[g].find(' '))); return {}; }

struct Name { uint32_t types = 0; Str num; uint8_t side = 0; Words words; bool empty() const { return num.empty() && words.empty(); } };
Name nameOf(Words w) {
  for (size_t i = 1; i < w.size(); ++i) if (i + 1 == w.size() || (i + 2 == w.size() && sideOf(w[i + 1], true))) { if (w[i] == "st") w[i] = "street"; else if (w[i] == "ave") w[i] = "avenue"; else if (w[i] == "rd") w[i] = "road"; }  // at the end it is no saint
  uint8_t side = 0;  // "West 42nd Street", "14th St NW": there the side is not part of the name
  if (w.size() > 2 && in(kEnglish, w[w.size() - 2]) && sideOf(w.back(), true)) { side = sideOf(w.back(), true); w.pop_back(); }
  if (w.size() > 2 && in(kEnglish, w.back()) && sideOf(w[0], true)) { side |= sideOf(w[0], true); w.erase(w.begin()); }
  Name n; bool ordinalForm = false; for (size_t i = 0; i < w.size(); ++i) if (typeOf(w[i]) && i) ordinalForm = typeOf(w[i]) & kNumbered;  // "5a avenida", not "avenida 5a"
  for (size_t i = 0; i < w.size(); ++i) {
    SV const x = w[i]; uint32_t const t = typeOf(x); bool const before = i && typeOf(w[i - 1]), after = i + 1 < w.size() && typeOf(w[i + 1]) && (w[i + 1].size() > 1 || (w[i + 1] == "c" && digit(x[0])));
    if (n.num.empty() && n.words.empty() && (before || after || w.size() == 1 || (!i && digit(x[0]) && w.size() < 4))) if (Str k = numberOf(x, after && ordinalForm); !k.empty() && !(i + 1 < w.size() && (w[i + 1] == "de" || (i + 2 < w.size() && !typeOf(w[i + 1]) && !sideOf(w[i + 1], true) && w[i + 1] != "bis" && w[i + 1].size() > 1 && !digit(w[i + 1][0]) && !digit(x[0]))))) {
      n.num = k; size_t j = i + 1; auto last = [&](size_t e) { return e + 1 >= w.size() || w[e + 1] == "bis" || sideOf(w[e + 1], true); };
      if (after) { n.types |= typeOf(w[j]); ++j; if (j < w.size() && w[j].size() == 1 && letter(w[j][0]) && last(j) && w[j] != "s" && w[j] != "n" && w[j] != "o" && !letter(n.num.back())) { n.num += w[j]; ++j; } i = j - 1; continue; }
      while (j < w.size()) { if (w[j] == "bis") n.num += "bis"; else if (w[j].size() == 1 && letter(w[j][0]) && (!sideOf(w[j], true) || (w[j] == "e" && last(j))) && (!in(kSmall, w[j]) || ((w[j] == "a" || w[j] == "e") && last(j))) && !letter(n.num.back())) n.num += w[j]; else if (w[j].size() == 1 && n.num.ends_with("bis") && letter(w[j][0]) && !sideOf(w[j], true)) n.num += w[j]; else break; ++j; } i = j - 1; continue; }
    if (t && (x.size() > 1 || (i == 0 && w.size() > 1)) && !(x == "al" && i) && !(n.words.size() && x.size() < 4)) { n.types |= t; continue; }
    if (!n.num.empty()) if (uint8_t const s = sideOf(x, true)) { n.side |= s; continue; }
    if (in(kSmall, x)) continue; n.words.push_back(Str(x));
  }
  if (n.empty() && n.types && w.size() == 2 && w[0].size() == 1 && letter(w[0][0]) && in(kEnglish, w[1])) n.words.push_back(w[0]);  // "E Street"
  if (n.empty() && n.types && w.size() > 1 && w.back().size() == 1 && letter(w.back()[0])) n.words.push_back(w.back());  // "Calle A"
  if (n.empty() && !w.empty()) { n.types = 0; for (auto const& x : w) if (!in(kSmall, x)) n.words.push_back(x); }  // "Paseo", "La Rambla"
  n.side |= side;
  return n;
}
bool oneOff(SV a, SV b) { if (a.size() < 4 || b.size() < 4 || digit(a[0])) return false; if (a.size() > b.size()) std::swap(a, b); if (b.size() - a.size() > 1) return false; size_t i = 0; while (i < a.size() && a[i] == b[i]) ++i; if (a.size() < b.size()) return a.substr(i) == b.substr(i + 1); if (a.substr(i + (i < a.size())) == b.substr(i + (i < a.size()))) return true; return i + 1 < a.size() && a[i] == b[i + 1] && a[i + 1] == b[i] && a.substr(i + 2) == b.substr(i + 2); }
// How well a street of the map is what was asked: 1 the same, below 0 not at all.
double fits(Name const& q, Name const& d) {
  if (q.empty() || d.empty()) return -1; double s = 1;
  if (q.num != d.num) { if (!q.num.empty() || q.words.empty()) return -1; s -= .1; }
  if (q.side != d.side) { if (q.side && d.side) return -1; s -= q.side ? .35 : .15; }
  if (q.types && d.types && !(q.types & d.types)) { if (!q.num.empty() && (q.types & kNumbered) && (d.types & kNumbered) && !((q.types | d.types) & kAvenida)) return -1; s -= q.num.empty() ? .22 : .3; } else if (q.types != d.types) s -= d.types && q.types ? .03 : q.types ? .08 : .07;
  if (q.words.size() == 1 && q.words[0].size() == 1 && (d.words.size() != 1 || d.words[0] != q.words[0])) return -1;
  if (!q.words.empty()) { size_t got = 0; double sum = 0; uint32_t used = 0;
    for (auto const& w : q.words) { double best = 0; size_t at = 0; for (size_t k = 0; k < d.words.size() && k < 32; ++k) if (!(used >> k & 1)) { SV const o = d.words[k]; double const v = w == o ? 1 : same(w, o) ? .97 : (w.size() == 1 || o.size() == 1) && w[0] == o[0] ? .85 : w.size() > 3 && o.starts_with(w) ? .85 : oneOff(w, o) ? .75 : 0; if (v > best) { best = v; at = k; } } if (best > 0) { ++got; sum += best; used |= 1u << at; } }
    size_t const miss = q.words.size() - got; if (!got || miss > (q.words.size() > 2 ? 1u : 0u)) return -1; if (got == 1 && miss) return -1; s *= sum / double(got); s -= .35 * double(miss) + std::min(.5, .13 * double(d.words.size() - got)); }
  else s -= std::min(.2, .06 * double(d.words.size()));
  return s;
}

// ---- the question ----
struct Tok { Str s; char kind; };  // w word, n number, or the sign itself: # , - /
Str tidy(SV q) {  // signs that folding would lose
  Str o; for (size_t i = 0; i < q.size(); ++i) { uint8_t const c = uint8_t(q[i]);
    if (c == 0xe2 && i + 2 < q.size()) { uint8_t const a = uint8_t(q[i + 1]), b = uint8_t(q[i + 2]); o += (a == 0x80 && b >= 0x90 && b <= 0x95) || (a == 0x88 && b == 0x92) ? "-" : (a == 0x84 && b == 0x96) ? " n " : " "; i += 2; continue; }
    if (c == '\n' || c == '\t') { o += c == '\n' ? ", " : " "; continue; } if (c == '|' || c == ';') { o += ','; continue; }
    // "1.578" is one number, "Av.Brasil" are two words
    if (c == '.' && i && digit(q[i - 1]) && i + 3 < q.size() && digit(q[i + 1]) && digit(q[i + 2]) && digit(q[i + 3]) && (i + 4 == q.size() || !digit(q[i + 4]))) continue;
    o += char(c); } return foldText(o); }
std::vector<Tok> tokens(SV f) {
  std::vector<Tok> t;
  for (size_t i = 0; i < f.size();) { char const c = f[i]; if (c == '#' || c == '/' || c == ',' || c == '&' || c == '@') { t.push_back({Str(1, c), c}); ++i; continue; }
    if (c == '-') { bool const gap = i && f[i - 1] == ' ' && i + 1 < f.size() && f[i + 1] == ' '; size_t k = i + 1; while (k < f.size() && f[k] == ' ') ++k; bool const nr = k < f.size() && digit(f[k]) && !t.empty() && (t.back().kind == 'n' || (t.size() > 1 && t[t.size() - 2].kind == 'n' && sideOf(t.back().s, false))); t.push_back({nr || !gap ? "-" : ",", nr || !gap ? '-' : ','}); ++i; continue; }
    if (!letter(c) && !digit(c) && uint8_t(c) < 0x80) { ++i; continue; }
    size_t e = i; while (e < f.size() && (letter(f[e]) || digit(f[e]) || uint8_t(f[e]) >= 0x80)) ++e; Str w(f.substr(i, e - i)); size_t l = 0; while (l < w.size() && letter(w[l])) ++l; i = e;
    if (l && l < w.size() && digit(w[l])) { SV const head = SV(w).substr(0, l); if (typeOf(head) || in(kMarks, head)) { t.push_back({Str(head), 'w'}); w = w.substr(l); } else if (l < 3 && (sideOf(head, true) || head == "oe") && e + 1 < f.size() && f[e] == '-' && digit(f[e + 1])) w = w.substr(l); }  // "cra7", "n34-451"
    t.push_back({w, digit(w[0]) ? 'n' : 'w'}); }
  // "numero 23 guion 15"
  for (auto& x : t) if (x.s == "guion" || x.s == "hifen") x = {"-", '-'};
  for (size_t i = 0; i + 1 < t.size(); ++i) if (i && t[i].kind == 'w' && in(kMarks, t[i].s) && (t[i + 1].kind == 'n' || t[i + 1].kind == '#')) t[i] = {"#", '#'};
  std::vector<Tok> o; for (size_t i = 0; i < t.size(); ++i) {
    if (t[i].kind == '#' && !o.empty() && o.back().kind == '#') continue;
    if (t[i].s == "s" && i + 2 < t.size() && t[i + 1].kind == '/' && t[i + 2].s == "n") { i += 2; continue; }  // s/n: has no number
    if (t[i].kind == 'w' && i > 1 && in(kUnits, t[i].s) && i + 1 < t.size() && !(t[i].s == "int" && t[i + 1].kind == 'w' && t[i + 1].s.size() > 2) && (t[i + 1].kind == 'n' || t[i + 1].kind == '#' || (t[i + 1].kind == 'w' && t[i + 1].s.size() == 1))) { ++i; if (t[i].kind == '#' && i + 1 < t.size()) ++i; if (i + 2 < t.size() && t[i + 1].kind == '-') i += 2; o.push_back({",", ','}); continue; }
    o.push_back(t[i]); }
  if (o.size() > 24) o.resize(24); return o;
}

struct Finder {
  Search const& s; Roads const& roads; Roads const& paths; Pt near; std::vector<Hit> out;
  std::unordered_map<uint32_t, Name> names[3];  // of documents and of the two networks
  Name const& docName(uint32_t d) { auto [i, fresh] = names[0].try_emplace(d); if (fresh) i->second = nameOf(splitWords(foldText(s.text(s.doc(d).name)))); return i->second; }

  // ---- places ----
  struct Area { Pt p; double reach; Str name; };
  std::unordered_map<Str, std::vector<Area>> known;
  std::vector<Area> const& places(Str const& phrase) {
    auto [it, fresh] = known.try_emplace(phrase); if (!fresh) return it->second; auto& v = it->second;
    Str q = phrase; for (auto [a, b] : {std::pair{"caba", "buenos aires"}, {"capital federal", "buenos aires"}, {"bs as", "buenos aires"}, {"bsas", "buenos aires"}, {"cdmx", "ciudad de mexico"}, {"mexico df", "ciudad de mexico"}, {"df", "ciudad de mexico"}, {"bogota dc", "bogota"}, {"bogota d c", "bogota"}, {"lima metropolitana", "lima"}, {"sp", "sao paulo"}, {"rj", "rio de janeiro"}}) if (q == a) { q = b; break; }
    auto w = splitWords(q); if (w.empty()) return v; std::vector<uint32_t> d; size_t longest = 0; for (size_t i = 0; i < w.size(); ++i) if (w[i].size() > w[longest].size()) longest = i; s.withWord(w[longest], false, d);
    for (uint32_t i : d) { auto const& x = s.doc(i); if (x.type != uint8_t(DocType::Place)) continue; auto const n = splitWords(foldText(s.text(x.name))); bool all = n.size() <= w.size() + 2 || (x.info >= 50000 && !n.empty() && n[0] == w[0]); for (auto const& k : w) all = all && std::find(n.begin(), n.end(), k) != n.end(); if (!all) continue; if (n.size() > w.size() && x.info < 50000 && n.size() - w.size() > 1) continue;
      v.push_back({{x.x, x.y}, std::clamp(std::pow(double(std::max(300u, x.info)), .42) * 90, 2500., 45000.), Str(s.text(x.name))}); }
    if (v.empty()) {  // no place of its own on the map, but addresses name it: where those are
      d.clear(); s.withWord(w[longest], false, d, true); double x = 0, y = 0; size_t n = 0; for (uint32_t i : d) { auto const& c = s.doc(i); if (splitWords(foldText(s.text(c.city))) != w) continue; x += c.x; y += c.y; ++n; } if (n > 4) { double reach = 2500; Pt const m{int32_t(x / double(n)), int32_t(y / double(n))}; v.push_back({m, reach, q}); } }
    std::sort(v.begin(), v.end(), [&](auto const& a, auto const& b) { return apart(a.p, near) / a.reach < apart(b.p, near) / b.reach; }); if (v.size() > 12) v.resize(12); return v;
  }
  // The places named in the words that follow: a small one inside of a big one counts most.
  std::vector<Area> where(std::vector<Tok> const& t) {
    std::vector<Area> v; for (size_t i = 0; i < t.size();) { size_t took = 0; if (t[i].kind == 'w' || (t[i].kind == 'n' && i)) for (size_t n = std::min<size_t>(4, t.size() - i); n && !took; --n) { Str p; bool ok = true; for (size_t k = i; k < i + n; ++k) { if (t[k].kind != 'w' && t[k].kind != 'n') { ok = false; break; } if (!p.empty()) p += ' '; p += t[k].s; } if (!ok || (n == 1 && (t[i].kind == 'n' || (in(kSmall, p)) || (p.size() < 3 && p != "sp" && p != "rj" && p != "df")))) continue; if (std::find(std::begin(kLands), std::end(kLands), p) != std::end(kLands)) { took = n; break; } if (auto const& a = places(p); !a.empty()) { all.push_back(a); took = n; } } i += std::max<size_t>(1, took); }
    if (all.empty()) return v;
    for (auto const& a : all) { Area const* best = nullptr; for (auto const& x : a) { bool ok = true; for (auto const& b : all) if (&b != &a) { bool some = false; for (auto const& y : b) some |= apart(x.p, y.p) < x.reach + y.reach; ok = ok && some; } if (ok) { best = &x; break; } } if (best) v.push_back(*best); }
    if (v.empty()) v.push_back(all[0][0]); std::sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.reach < b.reach; }); all.clear(); return v;
  }
  std::vector<std::vector<Area>> all;

  // ---- streets ----
  struct Street { uint32_t doc; double fit, score; };
  std::unordered_map<Str, std::vector<uint32_t>> near1;  // words with a typing mistake: looking through all words is slow
  std::vector<Street> streets(Name const& q, std::vector<Area> const& at, size_t limit) {
    std::vector<Street> v; std::vector<uint32_t> d, other; if (q.empty()) return v;  // other: all words are there, perhaps in its second name
    auto add = [&](Str const& w, std::vector<uint32_t>& o) { s.withWord(w, w.size() > 3 && !digit(w[0]), o); for (uint8_t g : groupsOf(w)) for (auto const& x : splitWords(kSame[g])) if (x != w) s.withWord(x, false, o); };
    if (!q.num.empty()) { Str n = q.num; if (size_t const b = n.find("bis"); b != Str::npos) n = n.substr(0, b); size_t k = 0; while (k < n.size() && digit(n[k])) ++k; s.withWord(n, false, d); Str const b = n.substr(0, k); for (char const* e : {"a", "ta", "to", "ra", "ro", "da", "do", "ma", "va", "na", "er", "th", "st", "nd", "rd"}) s.withWord(b + e, false, d); add(b, d); }
    else { std::unordered_map<uint32_t, uint8_t> seen; size_t i = 0; for (auto const& w : q.words) { std::vector<uint32_t> o; add(w, o); if (o.empty() && w.size() > 4) { auto [a, fresh] = near1.try_emplace(w); if (fresh) s.alike(w, a->second); o = a->second; } if (w.size() == 1 && !(q.types && q.words.size() == 1)) { ++i; continue; } std::sort(o.begin(), o.end()); o.erase(std::unique(o.begin(), o.end()), o.end()); for (uint32_t x : o) ++seen[x]; ++i; }
      size_t longWords = 0; for (auto const& w : q.words) longWords += w.size() > 1 || (q.types && q.words.size() == 1); if (!longWords) return v; size_t const need = longWords > 2 ? longWords - 1 : longWords; for (auto const& [x, n] : seen) { if (n >= need) d.push_back(x); if (n == longWords) other.push_back(x); } std::sort(other.begin(), other.end()); }
    std::sort(d.begin(), d.end()); d.erase(std::unique(d.begin(), d.end()), d.end());
    for (uint32_t i : d) { auto const& x = s.doc(i); if (x.type != uint8_t(DocType::Street)) continue; double f = fits(q, docName(i)); if (f < .3) { if (!std::binary_search(other.begin(), other.end(), i)) continue; f = .8; } Pt const p{x.x, x.y}; double sc = .55 + .8 * f;
      if (at.empty()) sc -= .2 * std::log10(1 + apart(p, near) / 1000); else { double ctx = 0; for (auto const& a : at) { double const r = apart(p, a.p) / a.reach; ctx += r < 1 ? .35 - .3 * r : r < 2.5 ? -.1 * r : -1.; } Str const town = ' ' + foldText(s.text(x.city)) + ' '; for (auto const& a : at) if (town.find(' ' + foldText(a.name)) != Str::npos) { ctx += .15; break; } sc += ctx / double(at.size()) + .1 - .1 * std::log10(1 + apart(p, at[0].p) / 1000); if (ctx / double(at.size()) < -.5) continue; }
      v.push_back({i, f, sc}); }
    std::sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.score != b.score ? a.score > b.score : a.doc < b.doc; }); if (v.size() > limit) v.resize(limit); return v;
  }

  // ---- street lines ----
  struct Piece { uint32_t edge; std::vector<Pt> line; uint32_t name; };
  template <class F> void around(Roads const& r, Pt p, double metres, F&& f) const {
    if (r.empty()) return; int const n = int(metres / metresPerUnit(p.y)) >> kCellShift, cx = p.x >> kCellShift, cy = p.y >> kCellShift; int const w = std::max(1, n + 1);
    for (int x = cx - w; x <= cx + w; ++x) { if (x < 0) continue; uint32_t const lo = uint32_t(x) << 15 | uint32_t(std::max(0, cy - w)), hi = uint32_t(x) << 15 | uint32_t(cy + w); for (auto i = std::lower_bound(r.cells.begin(), r.cells.end(), CellEdge{lo, 0}); i != r.cells.end() && i->cell <= hi; ++i) f(i->edge); } }
  Name const& roadName(Roads const& r, uint32_t name) { auto [i, fresh] = names[&r == &roads ? 1 : 2].try_emplace(name); if (fresh) i->second = nameOf(splitWords(foldText(r.str(name)))); return i->second; }
  struct Corner { Pt p; Str other; double fit; };
  // Where streets that fit [q] meet the street [main] (exact name) near p. Without q all named streets.
  // How well the names of a network fit a question: asked again for every candidate street.
  std::unordered_map<Str, std::unordered_map<uint32_t, float>> fitting;
  std::unordered_map<uint32_t, float>& fitsOf(Name const& q, bool path) { Str k = std::to_string(q.types) + (path ? "p" : "r") + std::to_string(q.side) + ' ' + q.num; for (auto const& w : q.words) { k += ' '; k += w; } return fitting[k]; }
  std::vector<Corner> corners(SV main, Pt p, double metres, Name const* q) {
    std::vector<Corner> v;
    for (Roads const* r : {&roads, &paths}) { if (r->empty() || !v.empty()) continue;
      std::vector<uint32_t> mine; std::vector<std::pair<uint32_t, double>> others; std::unordered_map<uint32_t, uint8_t> is; auto* how = q ? &fitsOf(*q, r == &paths) : nullptr;
      around(*r, p, metres, [&](uint32_t e) { uint32_t const n = r->attrs[r->edges[e].attr].name; if (!n) return; auto [i, fresh] = is.try_emplace(n); if (fresh) i->second = r->str(n) == main ? 1 : 0; if (i->second) mine.push_back(e); else if (q) { auto [h, f2] = how->try_emplace(n); if (f2) h->second = float(fits(*q, roadName(*r, n))); if (h->second > .3) others.push_back({e, h->second}); } });
      std::sort(mine.begin(), mine.end()); mine.erase(std::unique(mine.begin(), mine.end()), mine.end()); std::unordered_set<uint32_t> nodes; for (uint32_t e : mine) { nodes.insert(r->edges[e].from); nodes.insert(r->edges[e].to); }
      for (uint32_t n : nodes) for (Half h : r->out(n)) { uint32_t const o = r->attr(h).name; if (!o) continue; auto const i = is.find(o); if (i != is.end() && i->second) continue; double f = 1; if (q) { f = fits(*q, roadName(*r, o)); if (f < .3) continue; } v.push_back({{r->nodes[n].x, r->nodes[n].y}, Str(r->str(o)), f}); }
      if (v.empty() && q && !mine.empty() && !others.empty()) {  // a bridge, two carriageways, a square between: where their lines come closest
        struct Seg { Pt a, b; }; std::unordered_map<uint64_t, std::vector<Seg>> grid; constexpr int S = 9; auto key = [](int x, int y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); }; std::vector<Pt> l;
        auto cells = [&](Seg const& g, int more, auto&& f) { for (int x = (std::min(g.a.x, g.b.x) >> S) - more; x <= (std::max(g.a.x, g.b.x) >> S) + more; ++x) for (int y = (std::min(g.a.y, g.b.y) >> S) - more; y <= (std::max(g.a.y, g.b.y) >> S) + more; ++y) f(key(x, y)); };
        auto segs = [&](uint32_t e, auto&& f) { l.clear(); r->shape(e * 2, l); for (size_t k = 1; k < l.size(); ++k) { int const n = 1 + int(std::hypot(double(l[k].x) - l[k - 1].x, double(l[k].y) - l[k - 1].y) / 400); for (int u = 0; u < n; ++u) { auto at = [&](int i) { return Pt{int32_t(l[k - 1].x + double(l[k].x - l[k - 1].x) * i / n), int32_t(l[k - 1].y + double(l[k].y - l[k - 1].y) * i / n)}; }; f(Seg{at(u), at(u + 1)}); } } };
        for (uint32_t e : mine) segs(e, [&](Seg g) { cells(g, 0, [&](uint64_t c) { grid[c].push_back(g); }); });
        auto toSeg = [](Pt p, Seg const& g) { double const dx = double(g.b.x) - g.a.x, dy = double(g.b.y) - g.a.y, q = dx * dx + dy * dy, u = q > 0 ? std::clamp(((double(p.x) - g.a.x) * dx + (double(p.y) - g.a.y) * dy) / q, 0., 1.) : 0; return std::hypot(p.x - g.a.x - u * dx, p.y - g.a.y - u * dy); };
        double const unit = metresPerUnit(p.y); std::vector<std::pair<double, Corner>> all;
        for (auto const& [e, f] : others) segs(e, [&](Seg g) { double best = 60 / unit; cells(g, 1, [&](uint64_t c) { if (auto const i = grid.find(c); i != grid.end()) for (Seg const& h : i->second) { double const c1 = (double(h.b.x) - h.a.x) * (double(g.a.y) - h.a.y) - (double(h.b.y) - h.a.y) * (double(g.a.x) - h.a.x), c2 = (double(h.b.x) - h.a.x) * (double(g.b.y) - h.a.y) - (double(h.b.y) - h.a.y) * (double(g.b.x) - h.a.x), c3 = (double(g.b.x) - g.a.x) * (double(h.a.y) - g.a.y) - (double(g.b.y) - g.a.y) * (double(h.a.x) - g.a.x), c4 = (double(g.b.x) - g.a.x) * (double(h.b.y) - g.a.y) - (double(g.b.y) - g.a.y) * (double(h.b.x) - g.a.x);
          double const d = c1 * c2 < 0 && c3 * c4 < 0 ? 0 : std::min({toSeg(g.a, h), toSeg(g.b, h), toSeg(h.a, g), toSeg(h.b, g)}); best = std::min(best, d); } }); if (best < 60 / unit) all.push_back({best * unit, {{g.a.x / 2 + g.b.x / 2, g.a.y / 2 + g.b.y / 2}, Str(r->str(r->attrs[r->edges[e].attr].name)), f - best * unit * .001}}); });
        std::sort(all.begin(), all.end(), [](auto const& a, auto const& b) { return a.first < b.first; }); for (auto& [d, c] : all) { bool near = false; for (auto const& o : v) near |= apart(o.p, c.p) < 300; if (!near) v.push_back(std::move(c)); if (v.size() > 5) break; } } }
    return v;
  }
  // The closest point on the street of that name, or p itself when it is not within reach.
  Pt onto(SV main, Pt p, double reach) const {
    Pt best = p; double bd = reach; for (Roads const* r : {&roads, &paths}) { if (r->empty()) continue; std::unordered_map<uint32_t, bool> is; std::vector<Pt> l;
      around(*r, p, reach, [&](uint32_t e) { uint32_t const n = r->attrs[r->edges[e].attr].name; if (!n) return; auto [i, fresh] = is.try_emplace(n); if (fresh) i->second = r->str(n) == main; if (!i->second) return; l.clear(); r->shape(e * 2, l); for (size_t k = 1; k < l.size(); ++k) { double const x = l[k - 1].x, y = l[k - 1].y, dx = l[k].x - x, dy = l[k].y - y, q = dx * dx + dy * dy, u = q > 0 ? std::clamp(((p.x - x) * dx + (p.y - y) * dy) / q, 0., 1.) : 0; Pt const c{int32_t(x + u * dx), int32_t(y + u * dy)}; if (double const d = apart(c, p); d < bd) { bd = d; best = c; } } });
      if (bd < reach) break; } return best; }

  // ---- positions ----
  struct Number { int a = 0, b = -1; Str key, shown, cross; uint8_t side = 0; };  // 23-15: a 23, b 15, cross "23"
  static constexpr double kNone = -9;
  static int rank(SV n) { int k = valueOf(n) * 100; size_t i = 0; while (i < n.size() && digit(n[i])) ++i; if (i < n.size() && letter(n[i]) && n.substr(i, 3) != "bis") { k += (n[i] - 'a' + 1) * 3; ++i; } if (n.find("bis") != SV::npos) k += 1; return k; }
  std::unordered_map<uint32_t, std::vector<Corner>> meets;  // all crossings of a street
  // Colombia, Guatemala: the number says after which cross street and how many metres.
  double plate(uint32_t d, Number const& n, Pt& p) {
    auto const& x = s.doc(d); Name const& me = docName(d); SV const main = s.text(x.name); uint32_t const own = me.types & kNumbered & ~kAvenida; bool const swap = !own && (me.types & kAvenida) && !me.num.empty();
    struct Cross { int key; Pt p; }; std::vector<Cross> v; SV cross = n.cross; uint8_t side = n.side; if (cross.size() > 1 && cross.back() == 's' && digit(cross[cross.size() - 2])) { cross.remove_suffix(1); side |= 2; }
    auto [met, fresh] = meets.try_emplace(d); if (fresh) met->second = corners(main, {x.x, x.y}, 3200, nullptr);
    for (auto const& c : met->second) { Name const o = nameOf(splitWords(foldText(c.other))); if (o.num.empty()) continue; uint32_t const t = o.types & kNumbered & ~kAvenida; if (own && t && (own & t) && !(own & 24)) continue; if (swap && !(o.types & kCalle)) continue; if (side && o.side && side != o.side) continue; if (!side && o.side && (me.side & o.side) != o.side && !(o.side & 6)) continue; v.push_back({rank(o.num), c.p}); }
    if (v.empty()) return kNone; int const want = rank(cross); Cross const *lo = nullptr, *hi = nullptr; Pt const mid{x.x, x.y};
    auto closer = [&](Cross const& a, Cross const* b, Pt to) { return !b || apart(a.p, to) < apart(b->p, to); };
    for (auto const& c : v) if (c.key <= want && (!lo || c.key > lo->key || (c.key == lo->key && closer(c, lo, mid)))) lo = &c;
    Pt const from = lo ? lo->p : mid; for (auto const& c : v) if (c.key > want && (!hi || c.key < hi->key || (c.key == hi->key && closer(c, hi, from)))) hi = &c;
    if (!lo && !hi) return kNone; if (!lo) { if (hi->key - want > 300) return kNone; p = hi->p; return .1; }
    int const gap = (want - lo->key) / 100; if (gap > 3 && (!hi || hi->key - lo->key > 900)) return kNone;
    double const len = hi ? apart(lo->p, hi->p) : 0; if (!hi || len < 5 || len > 1500) { p = lo->p; return lo->key == want ? .36 : .12; }
    double const t = lo->key == want ? std::min(.95, std::min(n.b, 99) / std::max(len, 60.)) : std::clamp(double(want - lo->key) / (hi->key - lo->key), 0., .95); p = onto(main, {int32_t(lo->p.x + (hi->p.x - lo->p.x) * t), int32_t(lo->p.y + (hi->p.y - lo->p.y) * t)}, 90); return lo->key == want ? .42 : .25;
  }
  // From the numbers of the same street that are on the map.
  double between(uint32_t d, std::vector<Street> const& all, Number const& n, Pt& p) {
    auto const& x = s.doc(d); SV const main = s.text(x.name); std::vector<std::pair<Str, Pt>> l; s.houses(x, l);
    for (auto const& o : all) if (o.doc != d) { auto const& y = s.doc(o.doc); if ((y.name == x.name || s.text(y.name) == main) && apart({x.x, x.y}, {y.x, y.y}) < 3000) s.houses(y, l); }
    struct At { int n; Pt p; }; std::vector<At> v; for (auto const& [h, q] : l) { Str const f = foldText(h); size_t i = 0; while (i < f.size() && !digit(f[i])) ++i; if (i == f.size()) continue; int const a = valueOf(SV(f).substr(i)); size_t e = i; while (e < f.size() && digit(f[e])) ++e; if (n.b < 0) { if (Search::hide && a == n.a) continue; if (a < 100000) v.push_back({a, q}); } else { while (e < f.size() && letter(f[e])) ++e; if (SV(f).substr(i, e - i) != n.cross) continue; while (e < f.size() && !digit(f[e])) ++e; if (e == f.size()) continue; int const b = valueOf(SV(f).substr(e)); if (Search::hide && b == n.b) continue; v.push_back({b, q}); } }
    int const want = n.b < 0 ? n.a : n.b; if (v.empty()) return kNone; std::sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return std::tie(a.n, a.p.x, a.p.y) < std::tie(b.n, b.p.x, b.p.y); });
    if (n.b >= 0) { At const* best = nullptr; for (auto const& a : v) if (!best || std::abs(a.n - want) < std::abs(best->n - want)) best = &a; if (std::abs(best->n - want) > 45) return kNone; p = best->p; return .44 - std::abs(best->n - want) * .001; }
    // The pair around the number that lies closest together for its numbers; wrong ones and other streets of that name fall out.
    At const *lo = nullptr, *hi = nullptr; double cost = 1e9; size_t const m = size_t(std::lower_bound(v.begin(), v.end(), want, [](At const& a, int k) { return a.n < k; }) - v.begin());
    for (size_t i = m, a = 0; i-- > 0 && a < 14; ++a) for (size_t j = m, b = 0; j < v.size() && b < 14; ++j, ++b) { int const g = v[j].n - v[i].n; double const w = apart(v[i].p, v[j].p); if (w > 3. * g + 150 || w > 3000) continue; double const k = g + w * .3 + ((v[i].n ^ want) & 1) * 6 + ((v[j].n ^ want) & 1) * 6; if (k < cost) { cost = k; lo = &v[i]; hi = &v[j]; } }
    if (m < v.size() && v[m].n == want) { p = v[m].p; return .45; }
    if (lo && hi) { double const t = double(want - lo->n) / (hi->n - lo->n); p = onto(main, {int32_t(lo->p.x + (hi->p.x - lo->p.x) * t), int32_t(lo->p.y + (hi->p.y - lo->p.y) * t)}, 120); int const g = std::min(want - lo->n, hi->n - want); return g < 60 ? .4 : g < 250 ? .32 : .2; }
    // Beyond the last known one: on along the street.
    At const& end = m ? v[m - 1] : v[0]; int const over = std::abs(want - end.n); if (over < 12) { p = end.p; return .36; } At const* far = nullptr; double rate = 1;
    for (auto const& a : v) if (double const w = apart(a.p, end.p); w > 60 && std::abs(a.n - end.n) > 10 && w < 1500) if (double const r = w / std::abs(a.n - end.n); r > .15 && r < 4 && (!far || std::abs(a.n - end.n) < std::abs(far->n - end.n))) { far = &a; rate = std::clamp(r, .3, 2.); }
    double const go = over * rate; if (go > 2500) { if (over > 3000) return kNone; p = end.p; return -.1; } p = end.p; if (far) { double const w = apart(far->p, end.p); p = onto(main, {int32_t(end.p.x + (end.p.x - far->p.x) / w * go), int32_t(end.p.y + (end.p.y - far->p.y) / w * go)}, 60 + go * .4); if (go > 300 && apart(p, end.p) < go * .4) p = end.p; } return over < 60 ? .3 : over < 300 ? .15 : 0; }

  void give(uint32_t d, Pt p, double score, bool about, Str number, Str name = {}) { Hit h = s.hit(s.doc(d), near); h.p = p; h.metres = apart(p, near); h.score = score; h.about = about; h.number = std::move(number); if (!name.empty()) h.name = std::move(name); out.push_back(std::move(h)); }

  void withNumber(Name const& q, Number const& n, std::vector<Area> const& at, std::vector<std::pair<Name, bool>> const& cross, double less = 0, bool sure = false) {
    auto const v = streets(q, at, 70); size_t tried = 0; std::vector<std::pair<uint32_t, Pt>> done;
    for (auto const& x : v) {
      Pt p; Str found; if (int const g = s.house(s.doc(x.doc), n.key, p, found); g == 3 || (g == 2 && n.b < 0 && !Search::hide)) { give(x.doc, p, x.score + (g == 3 ? .5 : .42) - less, false, g == 3 ? found : n.shown); continue; }
      auto const& c = s.doc(x.doc); bool again = false; for (auto const& [name, e] : done) again |= name == c.name && apart(e, {c.x, c.y}) < 1500; if (again && !c.info) continue; if (tried >= 16) continue; ++tried; done.push_back({c.name, {c.x, c.y}});
      double k = kNone; for (auto const& [o, _] : cross) { for (auto const& y : corners(s.text(c.name), {c.x, c.y}, 2600, &o)) { p = y.p; k = .4; break; } if (k > 0) break; } double const lost = !cross.empty() && k < 0 ? .25 : 0;
      if (k < 0) k = between(x.doc, v, n, p); if (n.b >= 0) { Pt q2; if (k < 0 || n.b < 0) if (double const o = plate(x.doc, n, q2); o > k) { k = o; p = q2; } }
      if (sure && k < .2) continue;
      if (k == kNone) { p = {c.x, c.y}; k = -.35; }
      give(x.doc, p, x.score + k - lost - less, true, n.shown); }
  }
  void crossing(Name const& a, Name const& b, std::vector<Area> const& at, double less = 0) {
    if (a.empty() || b.empty()) return; auto const x = streets(a, at, 40), y = streets(b, at, 40); if (x.empty() || y.empty()) return;
    // From the street with fewer candidates.
    bool const turn = y.size() < x.size(); size_t tried = 0; std::vector<std::pair<uint32_t, Pt>> done;
    for (auto const& m : turn ? y : x) { auto const& c = s.doc(m.doc); bool again = false; for (auto const& [name, e] : done) again |= name == c.name && apart(e, {c.x, c.y}) < 1200; if (again) continue; if (++tried > 14) break; done.push_back({c.name, {c.x, c.y}});
      std::vector<Corner> v = corners(s.text(c.name), {c.x, c.y}, 3000, turn ? &a : &b); if (v.empty()) continue; Pt const to = at.empty() ? near : at[0].p; double const best = std::max_element(v.begin(), v.end(), [](auto const& i, auto const& j) { return i.fit < j.fit; })->fit; Corner const* k = nullptr; for (auto const& e : v) if (e.fit > best - .02 && (!k || apart(e.p, to) < apart(k->p, to))) k = &e;
      Str const main(s.text(c.name)); double score = m.score + .5 * k->fit - (at.empty() ? .2 * (std::log10(1 + apart(k->p, near) / 1000) - std::log10(1 + apart({c.x, c.y}, near) / 1000)) : 0); give(m.doc, k->p, score - less, false, {}, turn ? k->other + " / " + main : main + " / " + k->other); }
  }

  // "Calle 60 #491 x 57 y 59", "13 entre 47 y 48": the middle of that block, or the house when it is there.
  void block(Name const& main, Number const* n, Name const& a, Name const& b, std::vector<Area> const& at) {
    size_t tried = 0; std::vector<std::pair<uint32_t, Pt>> done;
    for (auto const& m : streets(main, at, 40)) { auto const& c = s.doc(m.doc); bool again = false; for (auto const& [name, e] : done) again |= name == c.name && apart(e, {c.x, c.y}) < 1200; if (again) continue; if (++tried > 14) break; done.push_back({c.name, {c.x, c.y}});
      auto const x = corners(s.text(c.name), {c.x, c.y}, 3000, &a); if (x.empty()) continue; auto const y = corners(s.text(c.name), {c.x, c.y}, 3000, &b); double best = 700; Corner const *i = nullptr, *j = nullptr; for (auto const& e : x) for (auto const& f : y) if (double const d = apart(e.p, f.p); d > 15 && d < best) { best = d; i = &e; j = &f; } if (!i) continue;
      Pt p = onto(s.text(c.name), {i->p.x / 2 + j->p.x / 2, i->p.y / 2 + j->p.y / 2}, 80); Pt h; Str found; bool exact = false; if (n && s.house(c, n->key, h, found) == 3 && apart(h, p) < best / 2 + 120) { p = h; exact = true; }
      give(m.doc, p, m.score + (exact ? .6 : .5) * (i->fit + j->fit) / 2, !exact, n ? n->shown : Str(), n ? Str() : Str(s.text(c.name)) + " / " + i->other + " – " + j->other); }
  }

  // ---- reading ----
  static Words plainWords(std::vector<Tok> const& t, size_t a, size_t b) { Words w; for (size_t i = a; i < b; ++i) if (t[i].kind == 'w' || t[i].kind == 'n') w.push_back(t[i].s); return w; }
  bool numberAt(std::vector<Tok> const& t, size_t& i, bool named, bool marked, Number& n) const {
    if (i >= t.size() || t[i].kind != 'n') return false; Str a = t[i].s; if (valueOf(a) > 99999 || (a.size() > 5 && digit(a[5]))) return false; { size_t d = 0; while (d < a.size() && digit(a[d])) ++d; if (a.size() - d > 3) return false; } size_t k = i + 1; auto small = [&](size_t j) { return j < t.size() && t[j].kind == 'w' && t[j].s.size() == 1 && letter(t[j].s[0]) && !sideOf(t[j].s, true) && !(j + 1 < t.size() && t[j + 1].kind == 'w' && typeOf(t[j + 1].s)) && (!in(kSmall, t[j].s) || (t[j].s == "a" && (j + 1 >= t.size() || t[j + 1].kind != 'w'))); };
    if (digit(a.back()) && small(k)) { a += t[k].s; ++k; } if (k < t.size() && t[k].s == "bis") { a += "bis"; ++k; } if (k < t.size() && t[k].kind == 'w') if (uint8_t const z = sideOf(t[k].s, false)) { if (k + 1 < t.size() && (t[k + 1].kind == '-' || t[k + 1].kind == 'n')) { n.side = z; ++k; } }
    n.a = valueOf(a); n.cross = a; n.key = n.shown = a; bool const dash = k + 1 < t.size() && (t[k].kind == '-' || t[k].kind == '/') && t[k + 1].kind == 'n'; bool const gap = !dash && k < t.size() && t[k].kind == 'n' && (named || marked) && t[k].s.size() < 4 && !(k + 1 < t.size() && (t[k + 1].kind == '-' || t[k + 1].s == "de"));
    if (dash || gap) { Str b = t[k + (dash ? 1 : 0)].s; if (digit(b.back()) && valueOf(b) < 1000) { size_t e = k + (dash ? 2 : 1); if (valueOf(a) > 9999 && b.size() == 3) return false; if (valueOf(a) < 1000) { n.b = valueOf(b); } n.key += '/'; n.key += b; n.shown += '-'; n.shown += b; k = e; if (k < t.size() && t[k].kind == 'w') if (uint8_t const z = sideOf(t[k].s, false)) { n.side = z; ++k; } } }
    while (n.key.size() > 1 && n.key[0] == '0' && digit(n.key[1])) n.key.erase(0, 1); i = k; return true; }

  // Only numbers, in any order and with any signs: "C93/20 cra 15", "Bogota 93-20,15", "15 93 20". Every way to read them is tried;
  // only streets that really meet count. A kind that was not typed follows from the other one: a carrera meets calles.
  bool options = false;  // several ways to read the same numbers: all of them are shown
  bool loose(std::vector<Tok> const& in0) {
    std::vector<Tok> t; auto kind = [](SV w) { return w == "k" ? kCarrera : typeOf(w) & kNumbered; };
    for (auto const& x : in0) {  // "20k15", "15x93"
      if (x.kind == 'n') { SV const w = x.s; size_t a = 0; while (a < w.size() && digit(w[a])) ++a; size_t b = a; while (b < w.size() && !digit(w[b])) ++b; if (b > a && b < w.size() && w.find_first_not_of("0123456789", b) == SV::npos) { SV const mid = w.substr(a, b - a); if (kind(mid) || mid == "x" || mid == "n" || mid == "no") { t.push_back({Str(w.substr(0, a)), 'n'}); t.push_back({Str(mid), 'w'}); t.push_back({Str(w.substr(b)), 'n'}); continue; } } }
      else if (x.kind == 'w' && x.s.size() > 1 && x.s[0] == 'k' && x.s.find_first_not_of("0123456789", 1) == Str::npos) { t.push_back({"k", 'w'}); t.push_back({x.s.substr(1), 'n'}); continue; }
      t.push_back(x); }
    struct Part { Str num; uint32_t type = 0; uint8_t side = 0; char before = ' '; }; std::vector<Part> v; std::vector<Tok> rest; uint32_t type = 0; char sign = ' '; bool linked = false;
    for (size_t i = 0; i < t.size(); ++i) { auto const& x = t[i];
      if (x.kind == 'n') { if (v.size() == 3) return false; Part p; p.num = x.s; size_t d = 0; while (d < p.num.size() && digit(p.num[d])) ++d; if (d > 3 || p.num.size() - d > 4) return false;
        if (digit(p.num.back()) && i + 1 < t.size() && t[i + 1].kind == 'w' && t[i + 1].s.size() == 1 && letter(t[i + 1].s[0]) && !in(" y e x n o s ", t[i + 1].s) && !(v.empty() && !type && kind(t[i + 1].s)) && !(i + 2 < t.size() && t[i + 2].kind == 'n' && kind(t[i + 1].s))) p.num += t[++i].s;
        if (i + 1 < t.size() && t[i + 1].s == "bis") { p.num += "bis"; ++i; } if (i + 1 < t.size() && t[i + 1].kind == 'w' && t[i + 1].s.size() > 1 && t[i + 1].s != "no") if (uint8_t const z = sideOf(t[i + 1].s, false)) { p.side = z; ++i; }
        p.type = type; p.before = sign; type = 0; sign = ' '; v.push_back(std::move(p)); continue; }
      if (x.kind != 'w') { if (type) return false; if (sign != '#') sign = x.kind; if (x.kind == ',' && !rest.empty()) rest.push_back(x); continue; }
      if (v.size() == 1 && !v[0].type && t[i - 1].kind == 'n' && kind(x.s)) return false;  // "5a avenida 10-20", "14 C # 4-00"
      if (uint32_t const k = kind(x.s); k && (type || (i + 1 < t.size() && t[i + 1].kind == 'n') || (i + 2 < t.size() && t[i + 2].kind == 'n' && kind(t[i + 1].s)))) { type |= k; continue; }
      if (type) return false; if (in(" y e x n no con esq esquina ", x.s)) { linked |= x.s != "n" && x.s != "no"; sign = ' '; continue; } if (x.s.size() > 1 && typeOf(x.s)) return false; rest.push_back(x); }
    if (v.size() < 2 || type || (linked && std::count_if(v.begin(), v.end(), [](Part const& p) { return p.type != 0; }) > 1)) return false; auto const at = where(rest); if (at.empty()) for (auto const& x : rest) if (x.kind == 'w' && !in(kSmall, x.s)) return false;  // words that are no town: a street with a name
    if (v.size() == 3 && v[0].type && !v[1].type && !v[2].type && v[1].before != '/' && v[1].before != ',') return false;  // the usual way: read() knows it
    size_t const had = out.size(); auto name = [&](Part const& p, uint32_t k) { Name n; n.num = p.num; n.side = p.side; n.types = k; while (n.num.size() > 1 && n.num[0] == '0' && digit(n.num[1])) n.num.erase(0, 1); if (n.num.back() == 's') { n.num.pop_back(); n.side |= 2; } return n; }; auto other = [](uint32_t k) { return k & (kCalle | 16) && !(k & kCarrera) ? kCarrera : k & (kCarrera | 8) ? kCalle : 0u; };
    if (v.size() == 2) { if (linked) return false; auto const &a = v[0], &b = v[1]; double const less = a.type && b.type ? 0 : a.type && b.before != '/' ? .5 : b.before == '/' || b.before == ',' || b.type ? .1 : .3;
      if (a.type || b.type) crossing(name(a, a.type ? a.type : other(b.type)), name(b, b.type ? b.type : other(a.type)), at, less); else { crossing(name(a, kCalle), name(b, kCarrera), at, less); crossing(name(a, kCarrera), name(b, kCalle), at, less); }
      return false; }
    auto joined = [&](size_t i) { return !v[i].type && (v[i].before == '-' || v[i].before == '/'); }; bool const any = joined(1) || joined(2);
    for (size_t st = 0; st < 3; ++st) for (size_t cr = 0; cr < 3; ++cr) { if (st == cr) continue; size_t const nr = 3 - st - cr; auto const &S = v[st], &C = v[cr], &B = v[nr]; if (B.type || !digit(B.num.back()) || valueOf(B.num) > 199 || (S.type && C.type && S.type == C.type && !(S.type & kAvenida))) continue;
      bool const next = nr == cr + 1; double less = next ? (joined(nr) ? 0 : any ? .3 : B.before == ',' ? .15 : 0) : nr < cr ? .4 : .25;
      if (!S.type) less += C.type ? .05 : 0; if (st && joined(1) == joined(2)) less += .12; if (C.before == '#') less -= .1; else if (S.before == '#' || B.before == '#') less += .2; if ((v[0].type || v[1].type || v[2].type) && !S.type && !C.type) continue;
      Number n; n.a = valueOf(C.num); n.b = valueOf(B.num); n.cross = C.num; n.side = C.side ? C.side : B.side; n.key = C.num + "/" + B.num; n.shown = C.num + "-" + B.num;
      for (uint32_t k : {kCarrera, kCalle}) { if (S.type ? k == kCalle : C.type && k != other(C.type)) continue; withNumber(name(S, S.type ? S.type : k), n, at, {}, less, true); } }
    options = out.size() > had; return options;
  }

  void read(std::vector<Tok> const& t) {
    auto part = [&](size_t a, size_t b) { return std::vector<Tok>(t.begin() + long(std::min(a, t.size())), t.begin() + long(std::min(b, t.size()))); };
    // A town in front: "Bogota, Calle 45 # 23-15"
    size_t first = 0; std::vector<Tok> before; for (size_t i = 1; i < t.size() && i < 5; ++i) if (t[i].kind == ',') { bool ok = true; for (size_t k = 0; k < i; ++k) ok = ok && t[k].kind == 'w' && !typeOf(t[k].s); Str p; for (size_t k = 0; k < i; ++k) { if (k) p += ' '; p += t[k].s; } if (ok && i + 2 < t.size() && !places(p).empty()) { bool more = false; for (size_t k = i; k < t.size(); ++k) more |= t[k].kind == 'n' || typeOf(t[k].s); if (more) { before = part(0, i); first = i + 1; } } break; }
    auto context = [&](size_t from) { auto r = part(from, t.size()); r.insert(r.end(), before.begin(), before.end()); return where(r); };
    auto isLink = [&](size_t i) { auto const& x = t[i]; if (x.kind == '&' || x.kind == '@') return true; if (x.kind == '/') return i > first && i + 1 < t.size() && t[i + 1].kind == 'w' && (t[i - 1].kind == 'w' || typeOf(t[i + 1].s)); return x.kind == 'w' && in(" y e con com esq esquina casi entre x and und corner hoek at ecke angle angolo & ", x.s); };
    auto hasName = [&](size_t a, size_t b) { for (; a < b; ++a) if (t[a].kind == 'n' || (t[a].kind == 'w' && !typeOf(t[a].s))) return true; return false; };
    auto isType = [&](size_t i) { return i < t.size() && t[i].kind == 'w' && typeOf(t[i].s); };
    // Crossings, "A y B", also after a number: "Calle 60 #491 x 57 y 59"
    for (size_t i = first + 1; i + 1 < t.size(); ++i) if (isLink(i)) {
      bool mark = false; for (size_t k = first; k < i; ++k) mark |= t[k].kind == ',' && k + 1 < i && !isType(k + 1) && t[k + 1].kind != '#' && t[k + 1].kind != 'n'; if (mark) break;
      size_t b = i + 1; while (b < t.size() && (t[b].kind == '/' || t[b].kind == '#' || t[b].s == "calles" || t[b].s == "avenidas" || t[b].s == "carreras" || t[b].s == "ruas" || t[b].s == "as" || t[b].s == "con" || t[b].s == "com" || t[b].s == "de" || t[b].s == "a")) ++b; if (b >= t.size()) break;
      size_t e = b; while (e < t.size() && t[e].kind != ',' && !(e > b && isLink(e)) && (t[e].kind == 'w' || t[e].kind == 'n')) ++e; if (e == b) continue;
      size_t a = first, numAt = SIZE_MAX; Number n; for (size_t k = first + 1; k < i; ++k) if (t[k].kind == 'n' && hasName(first, k) && (t[k - 1].kind == '#' || (k == i - 1 && !(k == first + 1 && isType(k - 1))) || t[k - 1].kind == ',')) { size_t z = k; Name const q = nameOf(plainWords(t, first, k)); if (!q.empty() && numberAt(t, z, !q.num.empty(), t[k - 1].kind == '#', n)) { numAt = k; break; } }
      Name const main = nameOf(plainWords(t, a, numAt == SIZE_MAX ? i : numAt)); if (main.empty()) continue; size_t const had = out.size();
      if (e + 1 < t.size() && isLink(e) && (t[i].s == "entre" || t[i].s == "x" || (t[i].s == "e" && t[i + 1].kind == '/'))) {
        Name const o = nameOf(plainWords(t, b, e)); size_t z = e + 1, y = z; while (z < t.size() && t[z].kind != ',' && !isLink(z)) ++z; for (; z > y && out.size() == had; --z) if (Name const o2 = nameOf(plainWords(t, y, z)); !o2.empty() && !o.empty()) block(main, numAt == SIZE_MAX ? nullptr : &n, o, o2, context(z)); if (out.size() > had) break; }
      for (size_t k = e; k > b && out.size() == had; --k) { if (e - k > 5) break; Name o = nameOf(plainWords(t, b, k)); if (o.empty()) continue; if (!o.num.empty() && !o.types && main.num.empty() == false && main.types) o.types = 0; auto const at = context(k);
        if (numAt != SIZE_MAX) { std::vector<std::pair<Name, bool>> c{{o, true}}; withNumber(main, n, at, c); } else crossing(main, o, at); }
      if (out.size() > had) break;
    }
    if (out.empty()) for (size_t i = first + 2; i + 1 < t.size() && out.empty(); ++i) { bool const lead = isType(i) && t[i].s.size() > 1 && t[i + 1].kind != ','; if (!lead && !(t[i].kind == 'n' && isType(i + 1) && t[i + 1].s.size() > 1)) continue; bool plain = true, typed = false; for (size_t k = first; k < i; ++k) { plain = plain && (t[k].kind == 'w' || t[k].kind == 'n'); typed |= isType(k); }
      if (!plain) break; Name const a = nameOf(plainWords(t, first, i)); if (!typed || a.num.empty() || !a.words.empty()) continue; size_t e = i; while (e < t.size() && (t[e].kind == 'w' || t[e].kind == 'n')) ++e; for (size_t k = e; k > i + 1 && out.empty(); --k) if (Name const b = nameOf(plainWords(t, i, k)); !b.empty() && e - k < 5) crossing(a, b, context(k)); }
    if (std::any_of(out.begin(), out.end(), [](Hit const& h) { return h.score > 1.3 && !h.number.empty(); })) return;
    // Street and number; which of the numbers it is shows which street exists.
    int good = 0; for (size_t i = first + 1; i < t.size() && i < first + 12 && good < 2; ++i) if (t[i].kind == 'n') {
      size_t k = i; Number n; size_t z = i; while (z > first && t[z - 1].kind == 'w' && (typeOf(t[z - 1].s) || t[z - 1].s == "la")) --z; bool const second = z > first + 1 && (isLink(z - 1) || (z < i && t[z - 1].kind == 'n'));
      if (!hasName(first, i) || second || (letter(t[i].s.back()) && isType(i + 1) && t[i + 1].s.size() > 1) || (i + 1 < t.size() && isType(i + 1) && t[i + 1].s.size() > 1 && t[i - 1].kind == 'w' && in(kSmall, t[i - 1].s))) continue; Name const q = nameOf(plainWords(t, first, i)); if (q.empty() || (q.num.empty() && std::none_of(q.words.begin(), q.words.end(), [](Str const& w) { return w.size() > 2; }))) continue; if (i + 1 < t.size() && t[i + 1].s == "de" && t[i - 1].kind != '#') continue;
      if (!numberAt(t, k, !q.num.empty(), t[i - 1].kind == '#', n)) continue; size_t const had = out.size(); withNumber(q, n, context(k), {}); good += out.size() > had; }
    // "123 Rua Augusta"
    bool english = false; for (size_t i = first + 2; i < t.size() && t[i].kind != ','; ++i) english |= t[i].kind == 'w' && (t[i].s == "st" || in(kEnglish, t[i].s));
    if ((out.empty() || english) && t.size() > first + 1 && t[first].kind == 'n' && t[first + 1].kind == 'w') { size_t k = first; Number n; bool ok; if (english && t[first + 1].s.size() == 1) { std::vector<Tok> const one{t[first]}; size_t z = 0; ok = numberAt(one, z, false, false, n); k = first + 1; } else ok = numberAt(t, k, false, false, n);  // "800 E St" is no 800e
      if (ok) { if (k < t.size() && t[k].kind == ',') ++k; size_t e = k, had = out.size(); while (e < t.size() && t[e].kind != ',') ++e; for (size_t z = e; z > k && out.size() == had && e - z < 4; --z) if (Name const q = nameOf(plainWords(t, k, z)); !q.empty()) withNumber(q, n, context(z), {}); } }
    // A street with its town, in short: "cra 7 bogota"
    if (out.empty() && isType(first)) { size_t e = first; while (e < t.size() && t[e].kind != ',') ++e; for (size_t k = e; k > first + 1 && out.empty(); --k) { bool digits = false; for (size_t z = k; z < e; ++z) digits |= t[z].kind != 'w'; if (digits || (k == e && e == t.size())) continue; auto const at = context(k); if (at.empty()) continue; Name const q = nameOf(plainWords(t, first, k)); if (!q.empty()) for (auto const& x : streets(q, at, 5)) give(x.doc, {s.doc(x.doc).x, s.doc(x.doc).y}, x.score, false, {}); } }
  }

  // "200 metros al norte y 50 al este de la iglesia", "de la rotonda 2c al sur", "frente al parque"
  bool offsets(std::vector<Tok> const& t) {
    double dx = 0, dy = 0; bool any = false; std::vector<Tok> rest; for (auto const& x : t) if (x.kind == '#') return false; auto word = [&](size_t i) { return i < t.size() ? SV(t[i].s) : SV(); };
    size_t after = 0; for (size_t i = 0; i < t.size();) {
      double v = -1; size_t k = i; bool bare = false; SV const w = word(i); if (t[i].kind == 'n') { size_t d = 0; while (d < w.size() && digit(w[d])) ++d; v = valueOf(w); SV const u = w.substr(d); ++k; if (u == "m" || u == "mts" || u == "mt") v = v; else if (u == "c" && v < 13 && !(i && typeOf(t[i - 1].s))) v *= 100; else if (!u.empty()) v = -1; else goto unit; } else if (w == "media" && word(i + 1) == "cuadra") { v = 50; k = i + 2; } else if ((w == "una" || w == "dos" || w == "tres" || w == "cuatro") && word(i + 1).starts_with("cuadra")) { v = w == "una" ? 100 : w == "dos" ? 200 : w == "tres" ? 300 : 400; k = i + 2; }
      if (false) { unit: SV const u = word(k); if (u == "m" || u == "mts" || u == "mt" || u == "metros" || u == "metro") ++k; else if (u == "varas" || u == "vrs" || u == "vs") { v *= .84; ++k; } else if (u == "c" || u.starts_with("cuadra") || u == "cdra" || u == "cdras" || u == "cda" || u == "cdas") { v *= 100; ++k; if (word(k) == "y" && word(k + 1) == "media") { v += 50; k += 2; } } else if (u == "km" || u.starts_with("kilometro")) { v *= 1000; ++k; } else if (v < 25 || std::fmod(v, 25) != 0 || (i && typeOf(t[i - 1].s) && t[i - 1].s.size() > 1)) v = -1; else bare = true; }
      if (v > 0 && v <= 20000) { while (word(k) == "al" || word(k) == "hacia" || word(k) == "el" || word(k) == "la" || word(k) == "a") ++k; SV const x = word(k); uint8_t z = sideOf(x, true); if (x == "arriba") z = 4; else if (x == "abajo") z = 8; else if (x == "lago") z = 1; else if (x == "montana") z = 2;
        if (bare && x.size() == 1) z = 0;  // "1200 E 79th St"
        if (z) { double const f = std::popcount(z) > 1 ? .707 : 1; if (z & 1) dy -= v * f; if (z & 2) dy += v * f; if (z & 4) dx += v * f; if (z & 8) dx -= v * f; any = true; after = rest.size(); i = k + 1; while (i < t.size() && (t[i].s == "y" || t[i].kind == ',')) ++i; continue; } }
      rest.push_back(t[i++]); }
    if (after && after < rest.size() && (rest[after].s == "de" || rest[after].s == "del")) rest.erase(rest.begin(), rest.begin() + long(after));  // "Av. 63, 50 m este de la bomba"
    size_t b = 0, e = rest.size(); auto rw = [&](size_t i) { return i < e ? SV(rest[i].s) : SV(); };
    auto skip = [&] { for (;;) { SV const x = rw(b); if (x == "de" || x == "del" || x == "desde" || x == "la" || x == "el" || x == "los" || x == "las" || x == "a" || x == "al" || x == "," || x == "y" || x == "costado" || x == "esquina") ++b; else break; } };
    skip(); bool beside = false; if ((rw(b) == "frente" || rw(b) == "contiguo" || rw(b) == "diagonal" || rw(b) == "junto" || rw(b) == "cerca" || rw(b) == "detras" || rw(b) == "atras" || rw(b) == "enfrente") && (rw(b + 1) == "a" || rw(b + 1) == "al" || rw(b + 1) == "de" || rw(b + 1) == "del")) { b += 2; beside = true; skip(); } else if (rw(b) == "lado" && (rw(b + 1) == "de" || rw(b + 1) == "del")) { b += 2; beside = true; skip(); }
    if ((!any && !beside) || b >= e) return false; while (e > b && (rest[e - 1].kind == ',' || in(kSmall, rest[e - 1].s))) --e;
    // The landmark, then its town behind a comma.
    std::vector<Tok> const mark(rest.begin() + long(b), rest.begin() + long(e)); size_t cut = 0; while (cut < mark.size() && mark[cut].kind != ',') ++cut; auto at = where(std::vector<Tok>(mark.begin() + long(std::min(cut, mark.size())), mark.end())); Pt const from = at.empty() ? near : at[0].p;
    auto text = [&](size_t n) { Str q; for (size_t i = 0; i < n; ++i) { q += mark[i].s; q += ' '; } return q; }; std::vector<Hit> v; Finder f{s, roads, paths, near, {}, {}, {}, {}, {}, {}}; f.read(mark); std::stable_sort(f.out.begin(), f.out.end(), [](auto const& a, auto const& c) { return a.score > c.score; }); if (!f.out.empty() && f.out[0].score > 1.3) v.push_back(f.out[0]); else {
      for (size_t n = cut; n-- > 1 && v.empty();) { if (mark[n].kind != 'w' || in(kSmall, mark[n].s)) continue; Str q; for (size_t k = n; k < cut; ++k) { if (k > n) q += ' '; q += mark[k].s; } for (auto const& a : places(q)) { if (apart(a.p, from) > 40000) continue; v = s.find(text(n), a.p, 4); std::erase_if(v, [&](Hit const& h) { return apart(h.p, a.p) > 2500 || h.about; }); break; } }
      auto w = s.find(text(cut), from, 4); bool const here = !w.empty() && apart(w[0].p, from) < 25000; v.insert(here ? v.begin() : v.end(), w.begin(), w.end()); if (v.size() > 4) v.resize(4); }
    if (v.empty()) for (size_t n = cut; n-- > 1 && v.empty();) { std::vector<Tok> const r(mark.begin() + long(n), mark.end()); if (auto a = where(r); !a.empty()) v = s.find(text(n), a[0].p, 4); }
    for (auto& h : v) { double const u = metresPerUnit(h.p.y); h.p = {int32_t(h.p.x + dx / u), int32_t(h.p.y + dy / u)}; h.metres = apart(h.p, near); h.about = true; h.score = 2 - .2 * std::log10(1 + h.metres / 1000) - .05 * double(&h - v.data()); h.extra.clear(); out.push_back(h); } return !v.empty();
  }
};

// ---- positions as numbers ----
bool codeDigits(SV s, std::vector<int>& v) { static constexpr SV k = "23456789cfghjmpqrvwx"; for (char c : s) { size_t const i = k.find(c); if (i == SV::npos) return false; v.push_back(int(i)); } return true; }
std::optional<std::pair<double, double>> plusCode(SV f, double la, double lo, size_t& from, size_t& to) {
  size_t const p = f.find('+'); if (p == SV::npos || p < 4) return {}; size_t b = p, e = p + 1; auto ok = [&](char c) { return SV("023456789cfghjmpqrvwx").find(c) != SV::npos; }; while (b && ok(f[b - 1])) --b; while (e < f.size() && ok(f[e])) ++e;
  size_t const head = p - b, tail = e - p - 1; if ((head != 8 && head != 6 && head != 4) || tail < 2 || tail > 3) return {}; std::vector<int> v, w; if (!codeDigits(f.substr(b, head), v) || !codeDigits(f.substr(p + 1, tail), w)) return {}; from = b; to = e;
  double const step = head == 8 ? 0 : head == 6 ? 1 : .05 * 1; double const cell = head == 6 ? 20 : 1; double south = 0, west = 0; static constexpr double size[] = {20, 1, .05, .0025, .000125}; size_t const skip = (8 - head) / 2;
  if (skip) { double const c = size[skip - 1]; south = std::floor((la + 90) / c) * c; west = std::floor((lo + 180) / c) * c; }
  for (size_t i = 0; i < head / 2; ++i) { south += v[i * 2] * size[skip + i]; west += v[i * 2 + 1] * size[skip + i]; }
  south += w[0] * size[4]; west += w[1] * size[4]; double hl = size[4] / 2, hw = size[4] / 2; if (tail == 3) { south += w[2] / 4 * size[4] / 5; west += w[2] % 4 * size[4] / 4; hl = size[4] / 10; hw = size[4] / 8; }
  double y = south + hl - 90, x = west + hw - 180; if (skip) { double const c = size[skip - 1]; if (y - la > c / 2) y -= c; else if (la - y > c / 2) y += c; if (x - lo > c / 2) x -= c; else if (lo - x > c / 2) x += c; } (void)step; (void)cell; if (std::abs(y) > 85 || std::abs(x) > 180) return {}; return std::pair{y, x}; }
std::optional<std::pair<double, double>> coordinates(SV raw) {
  Str q; for (size_t i = 0; i < raw.size(); ++i) { uint8_t const c = uint8_t(raw[i]); if (c == 0xc2 && i + 1 < raw.size()) { q += uint8_t(raw[++i]) == 0xb0 || uint8_t(raw[i]) == 0xba ? 'd' : ' '; continue; } if (c == 0xe2 && i + 2 < raw.size()) { uint8_t const e = uint8_t(raw[i + 2]); q += uint8_t(raw[i + 1]) == 0x88 && e == 0x92 ? '-' : uint8_t(raw[i + 1]) == 0x80 && (e == 0xb2 || e == 0x99 || e == 0x98) ? '\'' : '"'; i += 2; continue; } q += char(c >= 'A' && c <= 'Z' ? c + 32 : c); }
  if (q.find("://") != Str::npos) {  // a link from another map
    size_t at = q.find("!3d"); double a, b; if (at != Str::npos && std::sscanf(q.c_str() + at, "!3d%lf!4d%lf", &a, &b) == 2 && std::abs(a) <= 85) return std::pair{a, b};
    for (char const* k : {"q=", "query=", "ll=", "destination=", "@", "mlat="}) if (at = q.find(k); at != Str::npos) { Str r = q.substr(at + std::strlen(k), 60); if (size_t const z = r.find("%2c"); z != Str::npos) r.replace(z, 3, ","); if (std::sscanf(r.c_str(), "%lf,%lf", &a, &b) == 2 && std::abs(a) <= 85 && std::abs(b) <= 180) return std::pair{a, b}; if (std::sscanf(r.c_str(), "%lf&mlon=%lf", &a, &b) == 2 && std::abs(a) <= 85) return std::pair{a, b}; } return {}; }
  bool const geo = q.starts_with("geo:"); if (geo) q = q.substr(4, q.find_first_of("?;") - 4); for (char const* k : {"latitud", "longitud", "latitude", "longitude", "lat", "lon", "lng", "long"}) for (size_t i; (i = q.find(k)) != Str::npos;) q.replace(i, std::strlen(k), " ");
  double v[6]; char hemi[2]{}; bool minus[2]{}; int n = 0, side = 0, cnt[2]{}; double val[2]{}; bool deg = false, point = geo, twice = false; size_t digits = 0;
  auto close = [&] { if (n) { val[side] = v[0] + (n > 1 ? v[1] / 60 : 0) + (n > 2 ? v[2] / 3600 : 0); cnt[side] = n; } n = 0; };
  for (size_t i = 0; i < q.size();) { char const c = q[i];
    if (digit(c)) { size_t e = i; bool dot = false; while (e < q.size() && (digit(q[e]) || ((q[e] == '.' || (q[e] == ',' && e + 1 < q.size() && digit(q[e + 1]) && e - i <= 3 && q.find('.') == Str::npos && std::count(q.begin(), q.end(), ',') > 1)) && !dot && e + 1 < q.size() && digit(q[e + 1])))) { dot |= !digit(q[e]); digits += digit(q[e]); ++e; } Str x = q.substr(i, e - i); std::replace(x.begin(), x.end(), ',', '.'); size_t const dotAt = x.find('.'); if (dotAt != Str::npos && x.size() - dotAt > 2) { point |= x.size() - dotAt > 3 || (twice && q.find(", ") != Str::npos); twice = true; }
      if (n && !deg) { close(); if (++side > 1) return {}; } if (n == 3) return {}; v[n++] = std::atof(x.c_str()); i = e; continue; }
    if (c == '-') { if (n) { close(); if (++side > 1) return {}; deg = false; } minus[side] = true; } else if (c == 'd') deg = true; else if (c == '\'' || c == '"') { if (!deg) return {}; } else if (c == ',' || c == ';' || c == '/') { if (n) { close(); if (++side > 1) { while (i < q.size()) { if (q[i] != ' ' && q[i] != ',') return {}; ++i; } side = 1; break; } deg = false; } }
    else if (c == 'n' || c == 's' || c == 'e' || c == 'w' || c == 'o') { if (n) { close(); if (hemi[side] && !side) { side = 1; deg = false; hemi[1] = c; } else { hemi[side] = c; if (side == 0) { side = 1; deg = false; } } }  // "N 47.1 E 9.5" and "47.1 N 9.5 E"
      else if (cnt[side] || (side && cnt[side - 1] && !hemi[side - 1] && false)) return {}; else hemi[side] = c; } else if (c != ' ' && c != '(' && c != ')' && c != ':' && c != '+' && c != '=' && c != '.') return {};
    ++i; }
  close(); if (!cnt[0] || !cnt[1] || (!point && !deg) || digits < 6) return {}; for (int k : {0, 1}) if (minus[k] || hemi[k] == 's' || hemi[k] == 'w' || hemi[k] == 'o') val[k] = -std::abs(val[k]);
  if (hemi[0] == 'e' || hemi[0] == 'w' || hemi[0] == 'o') std::swap(val[0], val[1]); if (std::abs(val[0]) > 85 || std::abs(val[1]) > 180) return {}; return std::pair{val[0], val[1]}; }
}  // namespace

std::vector<Hit> findAddress(Search const& s, Roads const& roads, Roads const& paths, SV query, Pt near) {
  query = query.substr(0, 400); Finder f{s, roads, paths, near, {}, {}, {}, {}, {}, {}}; double la, lo; unproject(near, la, lo);
  auto spot = [&](double a, double b, Str name) { Hit h{DocType::Poi, std::move(name), {}, {}, {}, {}, project(a, b), 0, 99}; h.metres = apart(h.p, near); return std::vector<Hit>{h}; };
  if (auto const c = coordinates(query)) { char b[64]; std::snprintf(b, sizeof b, "%.5f, %.5f", c->first, c->second); return spot(c->first, c->second, b); }
  if (query.size() > 200) query = query.substr(0, 200); if (s.empty()) return {}; Str const folded = tidy(query);
  if (size_t a, b; query.find('+') != SV::npos && plusCode(folded, la, lo, a, b)) { auto const at = f.where(tokens(folded.substr(b))); if (!at.empty()) unproject(at[0].p, la, lo); auto const c = *plusCode(folded, la, lo, a, b); Str n = folded.substr(a, b - a); for (char& x : n) x = char(toupper(uint8_t(x))); return spot(c.first, c.second, n); }
  { Str c; for (char k : folded) if (digit(k)) c += k; else if (k != ' ' && k != '-') { if (c.size() != 8) c.clear(); else break; }  // CEP 22021-001: one street
    size_t const at = c.size() == 8 ? std::min(folded.find(c.substr(0, 5) + "-" + c.substr(5)), folded.find(c)) : Str::npos; if (at != Str::npos && std::count_if(folded.begin(), folded.end(), digit) == 8) { std::vector<Hit> v; Str const dash = c.substr(0, 5) + "-" + c.substr(5); for (auto const& d : s.ofClass("street")) if (d.extra) if (SV const x = s.text(d.extra); x == dash || x == c) { v.push_back(s.hit(d, near)); v.back().score = 2; if (v.size() > 5) break; } if (!v.empty()) return v; } }
  auto const t = tokens(folded); if (t.size() < 2) return {}; if (!f.offsets(t)) { f.out.clear(); if (!f.loose(t)) { auto more = std::move(f.out); f.out.clear(); f.read(t); std::move(more.begin(), more.end(), std::back_inserter(f.out)); } }
  auto& v = f.out; std::stable_sort(v.begin(), v.end(), [](auto const& a, auto const& b) { return a.score > b.score; }); std::vector<Hit> o; for (auto& h : v) { if (h.score < .6 || o.size() > 7) break; bool dup = false; for (auto const& x : o) dup |= (x.name == h.name && !(f.options && x.number != h.number) && (apart(x.p, h.p) < 400 || (x.city == h.city && h.about))) || (h.about && !x.about && apart(x.p, h.p) < 250); if (!dup) o.push_back(std::move(h)); }
  return o;
}
}  // namespace viaro
