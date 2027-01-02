// The only bridge between app and engine. No C++ exception crosses it; regions are shared_ptr behind
// a number, so a late call for a closed region returns null and never touches freed memory.
#include "api.h"
#include "contours.h"
#include "importer.h"
#include "tiles.h"
#include <list>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <jni.h>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
using namespace viaro;
namespace {
std::shared_mutex gLock; std::unordered_map<jlong, std::shared_ptr<Region const>> gPacks; std::unordered_map<jlong, std::shared_ptr<Trip>> gTrips; std::unordered_map<jlong, std::shared_ptr<Tour>> gTours; jlong gNext = 1;
Traffic gTraffic;
std::shared_ptr<Region const> get(jlong h) { std::shared_lock l(gLock); auto i = gPacks.find(h); return i == gPacks.end() ? nullptr : i->second; }
std::string str(JNIEnv* e, jstring s) { char const* c = e->GetStringUTFChars(s, nullptr); std::string r(c ? c : ""); if (c) e->ReleaseStringUTFChars(s, c); return r; }
void raise(JNIEnv* e, char const* m) { if (!e->ExceptionCheck()) e->ThrowNew(e->FindClass("java/io/IOException"), m); }
std::shared_ptr<Trip> trip(jlong h) { std::shared_lock l(gLock); auto i = gTrips.find(h); return i == gTrips.end() ? nullptr : i->second; }
// Text goes over as bytes: OSM names contain characters JNI's own string format cannot hold.
std::string bytes(JNIEnv* e, jbyteArray a) { jsize n = a ? e->GetArrayLength(a) : 0; std::string s(size_t(n), '\0'); if (n) e->GetByteArrayRegion(a, 0, n, reinterpret_cast<jbyte*>(s.data())); return s; }
jbyteArray bytes(JNIEnv* e, std::string const& s) { if (s.empty()) return nullptr; jbyteArray a = e->NewByteArray(jsize(s.size())); if (a) e->SetByteArrayRegion(a, 0, jsize(s.size()), reinterpret_cast<jbyte const*>(s.data())); return a; }
template <class R, class F> R guarded(JNIEnv* e, R fail, F&& f) {
  try { return f(); } catch (std::exception const& x) { raise(e, x.what()); } catch (...) { raise(e, "unknown engine error"); }
  return fail;
}
// All these regions as one road network; kept until another set is asked for or one of them is closed.
std::mutex gBuild, gJoin; std::vector<jlong> gJoinedAll[2]; std::shared_ptr<Atlas const> gAtlasAll[2];  // roads, and paths for bicycle and foot
std::shared_ptr<Atlas const> atlas(JNIEnv* e, jlongArray hs, bool paths = false) {
  auto& gJoined = gJoinedAll[paths]; auto& gAtlas = gAtlasAll[paths];
  std::vector<jlong> ids(size_t(hs ? e->GetArrayLength(hs) : 0)); if (!ids.empty()) e->GetLongArrayRegion(hs, 0, jsize(ids.size()), ids.data());
  std::lock_guard one(gBuild); { std::lock_guard l(gJoin); if (gAtlas && ids == gJoined) return gAtlas; gAtlas.reset(); gJoined.clear(); }
  std::vector<std::shared_ptr<Region const>> rs; for (jlong h : ids) if (auto p = get(h)) rs.push_back(std::move(p));
  auto made = std::make_shared<Atlas const>(std::move(rs), paths);  // takes seconds with many regions: closing one must not wait for it
  std::lock_guard l(gJoin); if (std::all_of(ids.begin(), ids.end(), [](jlong h) { return get(h) != nullptr; })) { gAtlas = made; gJoined = ids; } return made;
}
// Finished tiles of the last places and zoom levels: the map view asks for the same one again at each zoom level above 14 and when coming back.
class TileMemory {
public:
  bool get(std::vector<jlong> const& of, uint64_t key, std::string& out) { std::lock_guard l(m_m); if (of != m_of) return false; auto i = m_at.find(key); if (i == m_at.end()) return false; m_l.splice(m_l.begin(), m_l, i->second); out = i->second->second; return true; }
  void put(std::vector<jlong> const& of, uint64_t key, std::string const& t) {
    std::lock_guard l(m_m); if (of != m_of) { m_l.clear(); m_at.clear(); m_size = 0; m_of = of; }
    if (m_at.count(key)) return;
    m_l.emplace_front(key, t); m_at[key] = m_l.begin(); m_size += t.size() + kEach;
    while (m_size > kMost) { m_size -= m_l.back().second.size() + kEach; m_at.erase(m_l.back().first); m_l.pop_back(); }
  }
private:
  static constexpr size_t kMost = 24u << 20, kEach = 150;  // empty tiles take room too
  std::mutex m_m; std::vector<jlong> m_of; std::list<std::pair<uint64_t, std::string>> m_l; std::unordered_map<uint64_t, std::list<std::pair<uint64_t, std::string>>::iterator> m_at; size_t m_size = 0;
} gTiles;
}  // namespace
extern "C" {
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_open(JNIEnv* e, jobject, jstring path) {
  return guarded<jlong>(e, 0, [&] { auto p = std::make_shared<Region const>(str(e, path)); std::unique_lock l(gLock); gPacks[gNext] = std::move(p); return gNext++; });
}
JNIEXPORT void JNICALL Java_app_viaro_Engine_close(JNIEnv*, jobject, jlong h) { { std::unique_lock l(gLock); gPacks.erase(h); } std::lock_guard l(gJoin); for (int i = 0; i < 2; ++i) if (std::find(gJoinedAll[i].begin(), gJoinedAll[i].end(), h) != gJoinedAll[i].end()) { gAtlasAll[i].reset(); gJoinedAll[i].clear(); } }
// The tile of all these regions together. With a world map: its tile, without what the regions show better themselves.
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tile(JNIEnv* e, jobject, jlong world, jlongArray hs, jint z, jint x, jint y) {
  return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray {
    if (z < 0 || x < 0 || y < 0 || z > 20 || x >> z || y >> z) return nullptr;
    std::vector<jlong> ids(size_t(hs ? e->GetArrayLength(hs) : 0)); if (!ids.empty()) e->GetLongArrayRegion(hs, 0, jsize(ids.size()), ids.data());
    std::vector<std::shared_ptr<Region const>> rs; for (jlong h : ids) if (auto p = get(h)) rs.push_back(std::move(p)); std::string t;
    if (world) { auto w = get(world); if (!w || !w->pack.tile(z, uint32_t(x), uint32_t(y), t)) return nullptr; return bytes(e, z < 5 || rs.empty() ? t : withoutCovered(t, z, uint32_t(x), uint32_t(y), [&](Pt p) { return std::any_of(rs.begin(), rs.end(), [&](auto const& r) { return r->covers(p); }); })); }
    auto const key = tileKey(z, uint32_t(x), uint32_t(y)); if (gTiles.get(ids, key, t)) return bytes(e, t);
    std::vector<std::string> all; for (auto const& r : rs) if (r->pack.tile(z, uint32_t(x), uint32_t(y), t)) all.push_back(std::move(t));
    t = joinLines(mergeTiles(all), z >= 14 ? 0 : 4); gTiles.put(ids, key, t); return bytes(e, t);
  });
}
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_contours(JNIEnv* e, jobject, jfloatArray h, jint n, jint step) {
  return guarded<jbyteArray>(e, nullptr, [&] { std::vector<float> v(size_t(e->GetArrayLength(h))); e->GetFloatArrayRegion(h, 0, jsize(v.size()), v.data()); return bytes(e, contourTile(v, n, step)); });
}
JNIEXPORT jintArray JNICALL Java_app_viaro_Engine_tilesAt(JNIEnv* e, jobject, jlong h, jint z) {
  return guarded<jintArray>(e, nullptr, [&]() -> jintArray { auto p = get(h); if (!p) return nullptr; auto v = p->pack.tilesAt(z); std::vector<jint> o; for (auto q : v) { o.push_back(jint(q.first)); o.push_back(jint(q.second)); } auto a = e->NewIntArray(jsize(o.size())); if (a) e->SetIntArrayRegion(a, 0, jsize(o.size()), o.data()); return a; });
}
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_covers(JNIEnv*, jobject, jlong h, jdouble la, jdouble lo) { auto p = get(h); return p && p->covers(la, lo); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_verify(JNIEnv* e, jobject, jlong h) { guarded<int>(e, 0, [&] { if (auto p = get(h)) p->pack.verify(); return 0; }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_warm(JNIEnv* e, jobject, jlongArray hs) { guarded<int>(e, 0, [&] { atlas(e, hs); return 0; }); }
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_detailed(JNIEnv*, jobject, jlong h, jdouble la, jdouble lo) { auto p = get(h); return p && std::abs(la) <= 85 && std::abs(lo) <= 180 && p->detailed(la, lo); }
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_hasPaths(JNIEnv*, jobject, jlong h) { auto p = get(h); return p && !p->paths.empty(); }
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_hasHeights(JNIEnv*, jobject, jint x, jint y) { return heights().has(uint32_t(x), uint32_t(y)); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_heights(JNIEnv* e, jobject, jint x, jint y, jshortArray v) { guarded<int>(e, 0, [&] { if (!v) { heights().clear(); return 0; } std::vector<int16_t> h(size_t(e->GetArrayLength(v))); e->GetShortArrayRegion(v, 0, jsize(h.size()), h.data()); heights().put(uint32_t(x), uint32_t(y), std::move(h)); return 0; }); }
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_hasPlatforms(JNIEnv*, jobject, jlong h) { auto p = get(h); return p && p->hasPlatforms(); }
JNIEXPORT jdoubleArray JNICALL Java_app_viaro_Engine_platform(JNIEnv* e, jobject, jlong h, jdouble la, jdouble lo, jbyteArray number, jint uic, jboolean rail) {
  return guarded<jdoubleArray>(e, nullptr, [&]() -> jdoubleArray { auto p = get(h); double v[2]; if (!p || !p->platform(la, lo, bytes(e, number), uint32_t(uic), rail, v[0], v[1])) return nullptr; auto a = e->NewDoubleArray(2); if (a) e->SetDoubleArrayRegion(a, 0, 2, v); return a; });
}
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_hasCameras(JNIEnv*, jobject, jlong h) { auto p = get(h); return p && p->hasCameras(); }
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_hasRoads(JNIEnv*, jobject, jlong h) { auto p = get(h); return p && !p->roads.empty() && !p->search.empty(); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_find(JNIEnv* e, jobject, jlong h, jbyteArray q, jdouble la, jdouble lo, jint n) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = get(h); return p ? bytes(e, p->find(bytes(e, q), la, lo, size_t(n))) : nullptr; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_nearest(JNIEnv* e, jobject, jlong h, jbyteArray c, jdouble la, jdouble lo, jint n) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = get(h); return p ? bytes(e, p->nearest(bytes(e, c), la, lo, size_t(n))) : nullptr; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_address(JNIEnv* e, jobject, jlong h, jdouble la, jdouble lo, jdouble m) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = get(h); return p ? bytes(e, p->address(la, lo, m)) : nullptr; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_describe(JNIEnv* e, jobject, jlong h, jdouble la, jdouble lo, jdouble m) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = get(h); return p ? bytes(e, p->describe(la, lo, m)) : nullptr; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_roadAt(JNIEnv* e, jobject, jlong h, jdouble la, jdouble lo, jdouble b) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = get(h); return p ? bytes(e, p->roadAt(la, lo, b)) : nullptr; }); }
static RouteOptions wishes(jint avoid) { return RouteOptions{(avoid & 1) != 0, (avoid & 2) != 0, (avoid & 4) != 0, (avoid & 8) != 0, Mode(std::clamp(avoid >> 4, 0, 2))}; }
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_route(JNIEnv* e, jobject, jlongArray hs, jdoubleArray pts, jdoubleArray wide, jdouble heading, jint avoid, jlong before) {
  return guarded<jlong>(e, 0, [&]() -> jlong {
    auto const mode = Mode(std::clamp(avoid >> 4, 0, 2)); auto p = atlas(e, hs, mode != Mode::Car); if (!pts) throw Error("no map data"); std::vector<double> v(size_t(e->GetArrayLength(pts))); e->GetDoubleArrayRegion(pts, 0, jsize(v.size()), v.data()); std::vector<double> w(wide ? size_t(e->GetArrayLength(wide)) : 0); if (!w.empty()) e->GetDoubleArrayRegion(wide, 0, jsize(w.size()), w.data());
    auto const old = before ? trip(before) : nullptr; auto t = std::make_shared<Trip>(p, v, heading, RouteOptions{(avoid & 1) != 0, (avoid & 2) != 0, (avoid & 4) != 0, (avoid & 8) != 0, mode}, gTraffic.now(double(std::time(nullptr))), w, old.get()); std::unique_lock l(gLock); gTrips[gNext] = std::move(t); return gNext++;
  });
}
JNIEXPORT jlongArray JNICALL Java_app_viaro_Engine_otherWays(JNIEnv* e, jobject, jlong best, jdoubleArray pts, jdouble heading, jint avoid) {
  return guarded<jlongArray>(e, nullptr, [&]() -> jlongArray {
    auto const b = trip(best); if (!b || !pts) return nullptr; std::vector<double> v(size_t(e->GetArrayLength(pts))); e->GetDoubleArrayRegion(pts, 0, jsize(v.size()), v.data());
    auto l = otherWays(*b, v, heading, RouteOptions{(avoid & 1) != 0, (avoid & 2) != 0, (avoid & 4) != 0, (avoid & 8) != 0, Mode(std::clamp(avoid >> 4, 0, 2))}, gTraffic.now(double(std::time(nullptr))));
    jlongArray a = e->NewLongArray(jsize(l.size())); if (!a) return nullptr; std::vector<jlong> n; std::unique_lock lock(gLock); for (auto& t : l) { gTrips[gNext] = std::move(t); n.push_back(gNext++); } lock.unlock(); e->SetLongArrayRegion(a, 0, jsize(n.size()), n.data()); return a;
  });
}
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_tour(JNIEnv* e, jobject, jlongArray hs, jdoubleArray line, jint avoid) {
  return guarded<jlong>(e, 0, [&]() -> jlong { auto const o = wishes(avoid); auto p = atlas(e, hs, o.mode != Mode::Car); if (!line) throw Error("no line"); std::vector<double> v(size_t(e->GetArrayLength(line))); e->GetDoubleArrayRegion(line, 0, jsize(v.size()), v.data());
    auto t = std::make_shared<Tour>(p, v, o); std::unique_lock l(gLock); gTours[gNext] = std::move(t); return gNext++; });
}
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_tourOf(JNIEnv* e, jobject, jlong t) { return guarded<jlong>(e, 0, [&]() -> jlong { auto p = trip(t); if (!p) throw Error("no trip"); auto x = std::make_shared<Tour>(*p); std::unique_lock l(gLock); gTours[gNext] = std::move(x); return gNext++; }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_closeTour(JNIEnv*, jobject, jlong t) { std::shared_ptr<Tour> last; std::unique_lock l(gLock); if (auto i = gTours.find(t); i != gTours.end()) { last = i->second; gTours.erase(i); } l.unlock(); }
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_follow(JNIEnv* e, jobject, jlong tour, jdoubleArray pts, jdouble heading, jdouble done, jlong before) {
  return guarded<jlong>(e, 0, [&]() -> jlong { std::shared_ptr<Tour> u; { std::unique_lock l(gLock); if (auto i = gTours.find(tour); i != gTours.end()) u = i->second; } if (!u || !pts) throw Error("no tour"); std::vector<double> v(size_t(e->GetArrayLength(pts))); e->GetDoubleArrayRegion(pts, 0, jsize(v.size()), v.data());
    auto const old = before ? trip(before) : nullptr; auto t = std::make_shared<Trip>(*u, v, heading, done, old.get()); std::unique_lock l(gLock); gTrips[gNext] = std::move(t); return gNext++; });
}
JNIEXPORT jlongArray JNICALL Java_app_viaro_Engine_roundTrips(JNIEnv* e, jobject, jlongArray hs, jdouble la, jdouble lo, jdouble metres, jint avoid, jboolean flat, jint seed) {
  return guarded<jlongArray>(e, nullptr, [&]() -> jlongArray { auto const o = wishes(avoid); auto l = roundTrips(atlas(e, hs, o.mode != Mode::Car), la, lo, metres, o, flat, uint32_t(seed));
    jlongArray a = e->NewLongArray(jsize(l.size())); if (!a) return nullptr; std::vector<jlong> n; std::unique_lock lock(gLock); for (auto& t : l) { gTrips[gNext] = std::move(t); n.push_back(gNext++); } lock.unlock(); e->SetLongArrayRegion(a, 0, jsize(n.size()), n.data()); return a; });
}
JNIEXPORT void JNICALL Java_app_viaro_Engine_closeTrip(JNIEnv*, jobject, jlong t) { std::shared_ptr<Trip> last; std::unique_lock l(gLock); if (auto i = gTrips.find(t); i != gTrips.end()) { last = i->second; gTrips.erase(i); } l.unlock(); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tripJson(JNIEnv* e, jobject, jlong t) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = trip(t); return p ? bytes(e, p->json()) : nullptr; }); }
JNIEXPORT jdoubleArray JNICALL Java_app_viaro_Engine_tripLine(JNIEnv* e, jobject, jlong t) { return guarded<jdoubleArray>(e, nullptr, [&]() -> jdoubleArray { auto p = trip(t); if (!p) return nullptr; auto v = p->line(); jdoubleArray a = e->NewDoubleArray(jsize(v.size())); if (a) e->SetDoubleArrayRegion(a, 0, jsize(v.size()), v.data()); return a; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tripUpdate(JNIEnv* e, jobject, jlong t, jdouble la, jdouble lo, jdouble v, jdouble b, jdouble acc, jdouble time) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = trip(t); return p ? bytes(e, p->update({la, lo, v, b, acc, time})) : nullptr; }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_miles(JNIEnv*, jobject, jboolean yes) { Navigator::miles = yes; }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tripTick(JNIEnv* e, jobject, jlong t, jdouble time) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = trip(t); return p ? bytes(e, p->tick(time)) : nullptr; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tripAlong(JNIEnv* e, jobject, jlong t, jbyteArray c, jdouble from, jint n) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = trip(t); return p ? bytes(e, p->along(bytes(e, c), from, size_t(n))) : nullptr; }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_trafficTables(JNIEnv* e, jobject, jstring d) { guarded<int>(e, 0, [&] { gTraffic.load(str(e, d)); return 0; }); }
JNIEXPORT jint JNICALL Java_app_viaro_Engine_trafficFeed(JNIEnv* e, jobject, jbyteArray x, jboolean full) { return guarded<jint>(e, 0, [&] { return jint(gTraffic.feed(bytes(e, x), full)); }); }
JNIEXPORT jint JNICALL Java_app_viaro_Engine_trafficPlaced(JNIEnv* e, jobject, jstring source, jbyteArray x, jint form) { return guarded<jint>(e, 0, [&] { auto const b = bytes(e, x); return jint(form ? gTraffic.feedDatex(str(e, source), b, form == 2) : gTraffic.feedLines(str(e, source), b)); }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_trafficDrop(JNIEnv* e, jobject, jstring source) { guarded<int>(e, 0, [&] { gTraffic.drop(str(e, source)); return 0; }); }
JNIEXPORT void JNICALL Java_app_viaro_Engine_trafficClear(JNIEnv* e, jobject) { guarded<int>(e, 0, [&] { gTraffic.feed("", true); return 0; }); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tripTroubles(JNIEnv* e, jobject, jlong t, jdouble at) { return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray { auto p = trip(t); auto n = gTraffic.now(double(std::time(nullptr))); return p && n ? bytes(e, p->troubles(*n, at)) : nullptr; }); }
// Progress is polled by the caller from its own thread, so workers never enter Java.
static std::atomic<int> gPercent{0}; static std::atomic<bool> gCancel{false};
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_importRegion(JNIEnv* e, jobject, jstring in, jstring out, jstring tmp, jint threads, jboolean paths, jstring changes) {
  gPercent = 0; gCancel = false;
  return guarded<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
    ImportOptions o{str(e, in), str(e, out), str(e, tmp), unsigned(threads), [](int p, char const*) { gPercent = p; return !gCancel; }, paths != JNI_FALSE};
    std::string const l = str(e, changes); for (size_t a = 0; a < l.size();) { size_t const b = std::min(l.find('\n', a), l.size()); if (b > a) o.changes.push_back(l.substr(a, b - a)); a = b + 1; }
    try { importRegion(o); } catch (Cancelled const&) { return JNI_FALSE; }
    return JNI_TRUE;
  });
}
// "number of the last change in it\naddress of the next ones"
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_rawInfo(JNIEnv* e, jobject, jstring path) { return guarded<jbyteArray>(e, nullptr, [&] { pbf::File f(str(e, path)); return bytes(e, std::to_string(f.sequence()) + "\n" + f.source()); }); }
JNIEXPORT jint JNICALL Java_app_viaro_Engine_importPercent(JNIEnv*, jobject) { return gPercent; }
JNIEXPORT void JNICALL Java_app_viaro_Engine_cancelImport(JNIEnv*, jobject) { gCancel = true; }
}
