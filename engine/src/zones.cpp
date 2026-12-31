// Zones where driving in costs a charge. The line comes from OpenStreetMap (ODbL), relation 3045928.
#include "zones.h"
#include "roads.h"
#include "hours.h"
#include <algorithm>
#include <cmath>
namespace viaro {
static constexpr float kLondon[] = {
    51.52357f, -0.13731f, 51.52450f, -0.13505f, 51.52455f, -0.13480f, 51.52541f, -0.13573f, 51.52549f, -0.13572f, 51.52803f, -0.12856f, 51.52967f, -0.12433f, 51.53048f, -0.12254f,
    51.53051f, -0.12225f, 51.53043f, -0.12166f, 51.53036f, -0.12130f, 51.53017f, -0.12090f, 51.52851f, -0.11956f, 51.52863f, -0.11911f, 51.52833f, -0.11887f, 51.52842f, -0.11847f,
    51.52873f, -0.11863f, 51.52933f, -0.11565f, 51.52973f, -0.11567f, 51.52988f, -0.11562f, 51.53003f, -0.11546f, 51.53060f, -0.11479f, 51.53045f, -0.11447f, 51.53064f, -0.11411f,
    51.53093f, -0.11333f, 51.53133f, -0.11343f, 51.53137f, -0.11301f, 51.53129f, -0.11300f, 51.53139f, -0.11198f, 51.53132f, -0.11172f, 51.53149f, -0.11108f, 51.53156f, -0.11096f,
    51.53167f, -0.10995f, 51.53174f, -0.10977f, 51.53185f, -0.10640f, 51.53171f, -0.10572f, 51.53087f, -0.10428f, 51.52980f, -0.10262f, 51.52983f, -0.10240f, 51.53076f, -0.10179f,
    51.53077f, -0.10169f, 51.52852f, -0.09304f, 51.52817f, -0.09175f, 51.52804f, -0.09162f, 51.52801f, -0.09144f, 51.52806f, -0.09135f, 51.52736f, -0.08883f, 51.52689f, -0.08832f,
    51.52658f, -0.08811f, 51.52599f, -0.08791f, 51.52560f, -0.08691f, 51.52574f, -0.08666f, 51.52611f, -0.08528f, 51.52615f, -0.08491f, 51.52614f, -0.08428f, 51.52593f, -0.08348f,
    51.52512f, -0.08196f, 51.52466f, -0.08205f, 51.52465f, -0.08100f, 51.52431f, -0.08040f, 51.52358f, -0.08044f, 51.52354f, -0.08028f, 51.52362f, -0.08011f, 51.52366f, -0.07943f,
    51.52363f, -0.07932f, 51.52289f, -0.07810f, 51.52277f, -0.07784f, 51.52269f, -0.07750f, 51.52153f, -0.07592f, 51.52094f, -0.07522f, 51.52029f, -0.07467f, 51.52010f, -0.07460f,
    51.51919f, -0.07466f, 51.51847f, -0.07461f, 51.51702f, -0.07343f, 51.51698f, -0.07348f, 51.51536f, -0.07206f, 51.51526f, -0.07208f, 51.51460f, -0.07399f, 51.51445f, -0.07421f,
    51.51390f, -0.07365f, 51.51344f, -0.07346f, 51.51141f, -0.07310f, 51.51129f, -0.07325f, 51.51126f, -0.07490f, 51.51113f, -0.07519f, 51.51021f, -0.07500f, 51.50982f, -0.07465f,
    51.50972f, -0.07474f, 51.50920f, -0.07402f, 51.50711f, -0.07446f, 51.50605f, -0.07527f, 51.50606f, -0.07550f, 51.50599f, -0.07563f, 51.50588f, -0.07563f, 51.50578f, -0.07545f,
    51.50536f, -0.07574f, 51.50536f, -0.07598f, 51.50531f, -0.07607f, 51.50517f, -0.07603f, 51.50511f, -0.07589f, 51.50415f, -0.07643f, 51.50296f, -0.07721f, 51.50289f, -0.07738f,
    51.50306f, -0.07838f, 51.50297f, -0.07857f, 51.50236f, -0.07764f, 51.49771f, -0.07994f, 51.49749f, -0.08021f, 51.49643f, -0.08252f, 51.49578f, -0.08327f, 51.49531f, -0.08396f,
    51.49513f, -0.08436f, 51.49510f, -0.08434f, 51.49487f, -0.08475f, 51.49511f, -0.08605f, 51.49498f, -0.08617f, 51.49510f, -0.08638f, 51.49503f, -0.08648f, 51.49497f, -0.08639f,
    51.49438f, -0.08670f, 51.49434f, -0.08868f, 51.49451f, -0.08888f, 51.49437f, -0.08918f, 51.49447f, -0.08931f, 51.49431f, -0.08953f, 51.49429f, -0.09026f, 51.49455f, -0.09035f,
    51.49467f, -0.09052f, 51.49461f, -0.09077f, 51.49468f, -0.09080f, 51.49467f, -0.09093f, 51.49448f, -0.09090f, 51.49447f, -0.09114f, 51.49429f, -0.09116f, 51.49422f, -0.09260f,
    51.49422f, -0.09421f, 51.49440f, -0.09530f, 51.49474f, -0.09694f, 51.49480f, -0.09693f, 51.49483f, -0.09711f, 51.49479f, -0.09721f, 51.49519f, -0.09913f, 51.49523f, -0.09913f,
    51.49523f, -0.09941f, 51.49529f, -0.09941f, 51.49528f, -0.09971f, 51.49564f, -0.09973f, 51.49562f, -0.10008f, 51.49571f, -0.10049f, 51.49573f, -0.10098f, 51.49567f, -0.10114f,
    51.49531f, -0.10142f, 51.49527f, -0.10158f, 51.49514f, -0.10138f, 51.49487f, -0.10132f, 51.49469f, -0.10099f, 51.49382f, -0.10089f, 51.49324f, -0.10099f, 51.49279f, -0.10126f,
    51.49143f, -0.10330f, 51.49131f, -0.10366f, 51.49084f, -0.10608f, 51.49059f, -0.10670f, 51.48988f, -0.10815f, 51.48921f, -0.11045f, 51.48887f, -0.11104f, 51.48746f, -0.11225f,
    51.48710f, -0.11301f, 51.48701f, -0.11375f, 51.48699f, -0.11517f, 51.48713f, -0.11533f, 51.48711f, -0.11609f, 51.48697f, -0.11609f, 51.48629f, -0.12070f, 51.48625f, -0.12117f,
    51.48632f, -0.12285f, 51.48659f, -0.12403f, 51.48706f, -0.12557f, 51.48829f, -0.12829f, 51.48839f, -0.12835f, 51.48887f, -0.12932f, 51.48888f, -0.12949f, 51.48883f, -0.12957f,
    51.48942f, -0.13086f, 51.49392f, -0.14025f, 51.49415f, -0.14060f, 51.49521f, -0.14165f, 51.49640f, -0.14243f, 51.49648f, -0.14218f, 51.49652f, -0.14160f, 51.49700f, -0.14165f,
    51.49734f, -0.14179f, 51.49757f, -0.14196f, 51.49769f, -0.14213f, 51.49792f, -0.14269f, 51.49803f, -0.14344f, 51.49822f, -0.14418f, 51.49833f, -0.14517f, 51.49829f, -0.14676f,
    51.49841f, -0.14702f, 51.49994f, -0.14842f, 51.50114f, -0.15033f, 51.50166f, -0.15104f, 51.50182f, -0.15114f, 51.50192f, -0.15092f, 51.50235f, -0.14964f, 51.50309f, -0.14956f,
    51.50331f, -0.14987f, 51.50337f, -0.15005f, 51.50341f, -0.15078f, 51.50402f, -0.15098f, 51.50507f, -0.15067f, 51.50552f, -0.15082f, 51.50622f, -0.15156f, 51.50774f, -0.15338f,
    51.50886f, -0.15449f, 51.51005f, -0.15613f, 51.51046f, -0.15650f, 51.51054f, -0.15666f, 51.51337f, -0.15815f, 51.51344f, -0.15832f, 51.51347f, -0.15864f, 51.51335f, -0.15999f,
    51.51456f, -0.16201f, 51.51641f, -0.16480f, 51.51797f, -0.16708f, 51.51817f, -0.16716f, 51.51926f, -0.16563f, 51.51942f, -0.16583f, 51.51991f, -0.16571f, 51.52052f, -0.16533f,
    51.52062f, -0.16520f, 51.52070f, -0.16493f, 51.52115f, -0.16206f, 51.52159f, -0.15963f, 51.52056f, -0.15917f, 51.52049f, -0.15925f, 51.52040f, -0.15913f, 51.52043f, -0.15894f,
    51.52048f, -0.15896f, 51.52086f, -0.15684f, 51.52198f, -0.15737f, 51.52216f, -0.15652f, 51.52274f, -0.15356f, 51.52297f, -0.15207f, 51.52305f, -0.15058f, 51.52320f, -0.14911f,
    51.52339f, -0.14793f, 51.52323f, -0.14782f, 51.52293f, -0.14732f, 51.52283f, -0.14696f, 51.52281f, -0.14613f, 51.52287f, -0.14583f, 51.52316f, -0.14529f, 51.52339f, -0.14509f,
    51.52387f, -0.14502f, 51.52391f, -0.14446f, 51.52378f, -0.14449f, 51.52376f, -0.14434f, 51.52343f, -0.14426f, 51.52338f, -0.14397f, 51.52369f, -0.14346f, 51.52378f, -0.14320f,
    51.52390f, -0.14226f, 51.52452f, -0.13930f, 51.52469f, -0.13820f, 51.52468f, -0.13812f, 51.52457f, -0.13805f, 51.52451f, -0.13809f, 51.52439f, -0.13800f, 51.52439f, -0.13793f,
    51.52357f, -0.13731f};
// Free from 25 December to 1 January.
static constexpr Zone kZones[] = {{"Congestion Charge", kLondon, {{31, 7 * 60, 18 * 60}, {96, 12 * 60, 18 * 60}}, 1225, 101}};
std::span<Zone const> zones() { return kZones; }
bool Zone::charged(int minute, int day) const {
  if (day >= freeFrom || day <= freeTo) return false;
  for (auto const& h : hours) if (h.days >> (minute / 1440 % 7) & 1 && minute % 1440 >= h.from && minute % 1440 < h.to) return true;
  return false;
}
bool Zone::inside(double la, double lo) const {
  bool in = false; size_t const n = line.size() / 2;
  for (size_t i = 0, j = n - 1; i < n; j = i++) { double const ay = line[i * 2], ax = line[i * 2 + 1], by = line[j * 2], bx = line[j * 2 + 1]; if ((ay > la) != (by > la) && lo < (bx - ax) * (la - ay) / (by - ay) + ax) in = !in; }
  return in;
}

// ---- zones of the map ----
using SV = std::string_view;
static MapZone::Kind kindOf(pbf::Tags const& t) { SV const b = t.get("boundary"); return b == "low_emission_zone" ? MapZone::Clean : b == "limited_traffic_zone" ? MapZone::Permit : MapZone::Kind(0); }
bool ZoneBuilder::wanted(pbf::Tags const& t) {
  if (!kindOf(t) || t.get("name").empty()) return false; SV car; for (char const* k : {"motorcar", "motor_vehicle", "vehicle", "access"}) if (car.empty()) car = t.get(k);
  bool sometimes = false, others = false; for (auto const& i : t.items) { SV const k = i.key; for (SV x : {"motorcar:", "motor_vehicle:", "vehicle:", "access:cond"}) sometimes |= k.starts_with(x); for (SV x : {"hgv", "goods", "maxweight", "moped", "mofa", "bus:"}) others |= k.starts_with(x); }
  if (car == "yes" || car == "permissive" || car == "designated") return sometimes; return !car.empty() || sometimes || !others;  // for lorries or mopeds only: not ours
}
void ZoneBuilder::add(pbf::Tags const& t, std::vector<Polygon> const& ps) {
  std::string o; SV name = t.get("name"); if (name.size() > 120) name = name.substr(0, name.find(' ', 100)); o += char(kindOf(t)); auto text = [&](SV s) { putVarint(o, s.size()); o += s; }; text(name);
  // "vehicle=permit" + "vehicle:conditional=yes @ (20:00-07:00)": closed, but for those hours.
  std::string hours; for (char const* k : {"motorcar", "motor_vehicle", "vehicle", "access"}) if (SV c = t.get(std::string(k) + ":conditional"); !c.empty()) { std::string v(c); SV const all = t.get(k); if (!all.empty() && all != "yes") v = "no @ (00:00-24:00); " + v; pbf::Tags x; x.items = {{"motor_vehicle:conditional", v}}; hours = packHours(x); break; }
  text(hours); size_t n = 0; for (auto const& p : ps) n += 1 + p.inner.size(); putVarint(o, n);
  auto ring = [&](Line const& l) { Line s; for (Pt q : l) if (s.empty() || std::hypot(double(q.x) - s.back().x, double(q.y) - s.back().y) * metresPerUnit(q.y) > 4) s.push_back(q); if (s.front().x != l.back().x || s.front().y != l.back().y) s.push_back(l.back()); if (s.back().x != s.front().x || s.back().y != s.front().y) s.push_back(s.front()); putVarint(o, s.size()); Pt b{0, 0}; for (Pt q : s) { putVarint(o, zigzag(int64_t(q.x) - b.x)); putVarint(o, zigzag(int64_t(q.y) - b.y)); b = q; } };
  for (auto const& p : ps) { ring(p.outer); for (auto const& l : p.inner) ring(l); }
  std::lock_guard l(m_m); m_all.push_back(std::move(o));
}
std::string ZoneBuilder::build() { std::sort(m_all.begin(), m_all.end()); m_all.erase(std::unique(m_all.begin(), m_all.end()), m_all.end()); std::string o; putVarint(o, m_all.size()); for (auto const& s : m_all) o += s; return o; }
std::vector<MapZone> readZones(SV d) {
  std::vector<MapZone> v; if (d.empty()) return v; Reader r(d);
  for (uint64_t n = r.varint(); n--;) {
    MapZone z{}; z.kind = MapZone::Kind(uint8_t(r.raw<char>())); z.name = r.lenBytes(); z.hours = r.lenBytes(); z.box = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (uint64_t k = r.varint(); k--;) { uint64_t const c = r.varint(); if (c > d.size()) throw Error("damaged zones"); Line l; l.reserve(c); Pt q{0, 0}; for (uint64_t i = 0; i < c; ++i) { q.x = int32_t(q.x + r.svarint()); q.y = int32_t(q.y + r.svarint()); l.push_back(q); z.box = {std::min(z.box.x0, q.x), std::min(z.box.y0, q.y), std::max(z.box.x1, q.x), std::max(z.box.y1, q.y)}; } z.rings.push_back(std::move(l)); }
    v.push_back(std::move(z));
  }
  return v;
}
bool MapZone::holds(int m) const { return hours.empty() || closedAt(hours, 0, m); }
bool MapZone::inside(Pt p) const {
  if (p.x < box.x0 || p.x > box.x1 || p.y < box.y0 || p.y > box.y1) return false; bool in = false;
  for (auto const& l : rings) for (size_t i = 1; i < l.size(); ++i) { Pt const a = l[i - 1], b = l[i]; if ((a.y > p.y) != (b.y > p.y) && double(p.x) < (double(b.x) - a.x) * (double(p.y) - a.y) / (double(b.y) - a.y) + a.x) in = !in; }
  if (!in) return false; double const near = 12 / metresPerUnit(p.y);
  for (auto const& l : rings) for (size_t i = 1; i < l.size(); ++i) { double const ax = double(l[i - 1].x) - p.x, ay = double(l[i - 1].y) - p.y, dx = double(l[i].x) - l[i - 1].x, dy = double(l[i].y) - l[i - 1].y, q = dx * dx + dy * dy, t = q > 0 ? std::clamp(-(ax * dx + ay * dy) / q, 0., 1.) : 0; if (std::hypot(ax + dx * t, ay + dy * t) < near) return false; }
  return true;
}
}  // namespace viaro
