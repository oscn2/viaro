#include "hours.h"
#include <algorithm>
#include <ctime>
#include <vector>
namespace viaro {
using SV = std::string_view;
namespace {
struct Span { uint8_t days; uint16_t from, to; };  // bit 0 Monday; to <= from: past midnight
SV trim(SV s) { while (!s.empty() && (s.front() == ' ' || s.front() == '(')) s.remove_prefix(1); while (!s.empty() && (s.back() == ' ' || s.back() == ')')) s.remove_suffix(1); return s; }
template <class F> void pieces(SV s, char const* at, F&& f) { int deep = 0; size_t b = 0; for (size_t i = 0; i <= s.size(); ++i) { if (i < s.size() && s[i] == '(') ++deep; else if (i < s.size() && s[i] == ')') --deep; if (i == s.size() || (deep <= 0 && SV(at).find(s[i]) != SV::npos)) { f(s.substr(b, i - b)); b = i + 1; } } }
int day(SV s) { static constexpr SV d[] = {"mo", "tu", "we", "th", "fr", "sa", "su"}; for (int i = 0; i < 7; ++i) if (s.starts_with(d[i]) && (s.size() == 2 || !isalpha(uint8_t(s[2])))) return i; return -1; }
bool clock(SV& s, int& m) {  // "8:15", "19:00"
  size_t i = 0; int h = 0; while (i < s.size() && i < 2 && isdigit(uint8_t(s[i]))) h = h * 10 + (s[i++] - '0'); if (!i || i + 2 >= s.size() + 0u || (s[i] != ':' && s[i] != '.')) return false;
  if (!isdigit(uint8_t(s[i + 1])) || !isdigit(uint8_t(s[i + 2]))) return false; m = h * 60 + (s[i + 1] - '0') * 10 + (s[i + 2] - '0'); s.remove_prefix(i + 3); return m <= 1440;
}
// False when something stands there that is no plain time of the week: then the whole condition is not ours.
bool times(SV c, std::vector<Span>& out) {
  std::string low(trim(c)); for (char& x : low) x = char(tolower(uint8_t(x))); if (low == "24/7") { out.push_back({127, 0, 1440}); return true; }
  uint8_t days = 127, fresh = 0; bool ok = true, dayOnly = false;
  pieces(low, ";,", [&](SV p) {
    p = trim(p); if (p.empty() || !ok) return;
    if (p.ends_with(" off") || p.starts_with("sh ") || p == "sh" || p == "ph") { if (!p.ends_with(" off") && p.starts_with("sh")) ok = false; return; }  // whether schools are closed is not known: rather around
    if (p.starts_with("ph ")) return;  // hours of public holidays only
    if (int a = day(p); a >= 0) {
      if (!fresh) days = 0; p.remove_prefix(2); int b = a; p = trim(p); if (!p.empty() && p[0] == '-') { p = trim(p.substr(1)); b = day(p); if (b < 0) { ok = false; return; } p.remove_prefix(2); }
      for (int i = a;; i = (i + 1) % 7) { days |= uint8_t(1 << i); if (i == b) break; } p = trim(p); if (p.empty()) { fresh = 1; dayOnly = true; return; } if (p[0] == '-') { ok = false; return; }
    }
    int f = 0, t = 0; if (!clock(p, f)) { ok = false; return; } p = trim(p); if (p.empty() || p[0] != '-') { ok = false; return; } p = trim(p.substr(1)); if (!clock(p, t) || !trim(p).empty()) { ok = false; return; }
    fresh = 0; dayOnly = false; out.push_back({days, uint16_t(f), uint16_t(t)});
  });
  if (ok && dayOnly) out.push_back({days, 0, 1440});  // "Su": the whole day
  return ok && !out.empty();
}
bool within(uint8_t days, int from, int to, int m) { int const d = m / 1440 % 7, t = m % 1440; if (from < to) return days >> d & 1 && t >= from && t < to; return (days >> d & 1 && t >= from) || (days >> ((d + 6) % 7) & 1 && t < to); }
// value @ (condition); value @ (condition) ... : for each one that is about time.
template <class F> void clauses(SV v, F&& f) {
  pieces(v, ";", [&](SV c) {
    size_t at = c.find('@'); if (at == SV::npos) return; SV val = trim(c.substr(0, at)); std::vector<Span> s; if (!times(c.substr(at + 1), s)) return; f(val, s);
  });
}
}  // namespace

std::string packHours(pbf::Tags const& t) {
  std::string o;
  auto add = [&](int dir, bool open, std::vector<Span> const& s) { for (auto const& x : s) { if (o.size() > 300) return; o += char(dir | (open ? 4 : 0)); o += char(x.days); for (uint16_t n : {x.from, x.to}) { o += char(n & 255); o += char(n >> 8); } } };
  auto is = [](SV v, std::initializer_list<SV> l) { return std::find(l.begin(), l.end(), v) != l.end(); };
  bool any = false; for (auto const& i : t.items) any |= i.key.ends_with(":conditional"); if (!any) return o;
  for (auto [suffix, dir] : {std::pair{SV(""), 3}, {SV(":forward"), 1}, {SV(":backward"), 2}}) for (SV k : {"motorcar", "motor_vehicle", "vehicle", "access"}) {
    SV v = t.get(std::string(k) + std::string(suffix) + ":conditional"); if (v.empty()) continue;
    clauses(v, [&](SV val, std::vector<Span> const& s) {
      if (is(val, {"yes", "permissive", "designated", "official"})) add(dir, true, s);
      else if (is(val, {"no", "private", "permit", "permit_holder", "permit_holders", "residents", "resident", "delivery", "customers", "destination", "agricultural", "forestry", "psv", "bus", "emergency", "disabled", "local"})) add(dir, false, s);
    });
    break;
  }
  if (SV v = t.get("oneway:conditional"); !v.empty()) clauses(v, [&](SV val, std::vector<Span> const& s) { if (val == "yes") add(2, false, s); else if (val == "-1") add(1, false, s); });
  if (std::none_of(o.begin(), o.end(), [&, i = 0](char c) mutable { return i++ % 6 == 0 && !(c & 4); })) o.clear();
  return o;
}
bool closedAt(SV h, int direction, int m) {
  bool shut = false;
  for (size_t i = 0; i + 6 <= h.size(); i += 6) { uint8_t const f = uint8_t(h[i]); auto u16 = [&](size_t k) { return int(uint8_t(h[k])) | int(uint8_t(h[k + 1])) << 8; }; if (f >> direction & 1 && within(uint8_t(h[i + 1]), u16(i + 2), u16(i + 4), m)) shut = !(f & 4); }
  return shut;
}
int weeklyMinutes(SV c) { std::vector<Span> s; if (!times(c, s)) return 0; int n = 0; for (int m = 0; m < 10080; m += 5) for (auto const& x : s) if (within(x.days, x.from, x.to, m)) { n += 5; break; } return n; }
int minuteOfWeek(int64_t t) { std::time_t const x = std::time_t(t); std::tm l{}; localtime_r(&x, &l); return (l.tm_wday + 6) % 7 * 1440 + l.tm_hour * 60 + l.tm_min; }
}  // namespace viaro
