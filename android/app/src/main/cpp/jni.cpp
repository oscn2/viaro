// The only bridge between app and engine. No C++ exception crosses it; regions are shared_ptr behind
// a number, so a late call for a closed region returns null and never touches freed memory.
#include "importer.h"
#include "pack.h"
#include <jni.h>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
using namespace viaro;
namespace {
std::shared_mutex gLock; std::unordered_map<jlong, std::shared_ptr<Pack const>> gPacks; jlong gNext = 1;
std::shared_ptr<Pack const> get(jlong h) { std::shared_lock l(gLock); auto i = gPacks.find(h); return i == gPacks.end() ? nullptr : i->second; }
std::string str(JNIEnv* e, jstring s) { char const* c = e->GetStringUTFChars(s, nullptr); std::string r(c ? c : ""); if (c) e->ReleaseStringUTFChars(s, c); return r; }
void raise(JNIEnv* e, char const* m) { if (!e->ExceptionCheck()) e->ThrowNew(e->FindClass("java/io/IOException"), m); }
template <class R, class F> R guarded(JNIEnv* e, R fail, F&& f) {
  try { return f(); } catch (std::exception const& x) { raise(e, x.what()); } catch (...) { raise(e, "unknown engine error"); }
  return fail;
}
}  // namespace
extern "C" {
JNIEXPORT jlong JNICALL Java_app_viaro_Engine_open(JNIEnv* e, jobject, jstring path) {
  return guarded<jlong>(e, 0, [&] { auto p = std::make_shared<Pack const>(str(e, path)); std::unique_lock l(gLock); gPacks[gNext] = std::move(p); return gNext++; });
}
JNIEXPORT void JNICALL Java_app_viaro_Engine_close(JNIEnv*, jobject, jlong h) { std::unique_lock l(gLock); gPacks.erase(h); }
JNIEXPORT jbyteArray JNICALL Java_app_viaro_Engine_tile(JNIEnv* e, jobject, jlong h, jint z, jint x, jint y) {
  return guarded<jbyteArray>(e, nullptr, [&]() -> jbyteArray {
    auto p = get(h); std::string t;
    if (!p || z < 0 || x < 0 || y < 0 || !p->tile(z, uint32_t(x), uint32_t(y), t)) return nullptr;
    jbyteArray a = e->NewByteArray(jsize(t.size())); if (a) e->SetByteArrayRegion(a, 0, jsize(t.size()), reinterpret_cast<jbyte const*>(t.data()));
    return a;
  });
}
// Progress is polled by the caller from its own thread, so workers never enter Java.
static std::atomic<int> gPercent{0}; static std::atomic<bool> gCancel{false};
JNIEXPORT jboolean JNICALL Java_app_viaro_Engine_importRegion(JNIEnv* e, jobject, jstring in, jstring out, jstring tmp, jint threads) {
  gPercent = 0; gCancel = false;
  return guarded<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
    ImportOptions o{str(e, in), str(e, out), str(e, tmp), unsigned(threads), [](int p, char const*) { gPercent = p; return !gCancel; }};
    try { importRegion(o); } catch (Cancelled const&) { return JNI_FALSE; }
    return JNI_TRUE;
  });
}
JNIEXPORT jint JNICALL Java_app_viaro_Engine_importPercent(JNIEnv*, jobject) { return gPercent; }
JNIEXPORT void JNICALL Java_app_viaro_Engine_cancelImport(JNIEnv*, jobject) { gCancel = true; }
}
