// Daily changes laid over raw data: the same as editing a list by hand, and damaged files only ever give an error.
#pragma once
#include "../src/pbf.h"
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <zlib.h>

namespace changestest {
using namespace viaro;
struct All : pbf::Visitor {  // every element as one text, in the order it came
  std::vector<std::pair<int64_t, std::string>> l[3];
  static void tags(std::ostringstream& o, pbf::Tags const& t) { for (auto const& x : t.items) o << x.key << '=' << x.value << '\n'; }
  void node(pbf::Node const& x) override { std::ostringstream o; o.precision(17); o << x.lat << ' ' << x.lon << '\n'; tags(o, x.tags); l[0].push_back({x.id, o.str()}); }
  void way(pbf::Way const& x) override { std::ostringstream o; for (auto r : x.refs) o << r << ' '; o << '\n'; tags(o, x.tags); l[1].push_back({x.id, o.str()}); }
  void relation(pbf::Relation const& x) override { std::ostringstream o; for (auto const& m : x.members) o << m.id << ' ' << m.type << ' ' << m.role << ','; o << '\n'; tags(o, x.tags); l[2].push_back({x.id, o.str()}); }
};
inline std::string packed(std::string const& d) {
  z_stream z{}; deflateInit2(&z, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY); std::string o(d.size() + 1000, '\0');
  z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(d.data())); z.avail_in = uInt(d.size()); z.next_out = reinterpret_cast<Bytef*>(o.data()); z.avail_out = uInt(o.size()); deflate(&z, Z_FINISH); o.resize(z.total_out); deflateEnd(&z); return o;
}
inline void put(std::string const& p, std::string const& d) { std::ofstream(p, std::ios::binary) << d; }
inline All read(std::string const& file, std::vector<std::string> const& days) {
  pbf::File f(file); pbf::Changes c; for (auto const& d : days) c.read(d); c.finish(); if (!days.empty()) f.lay(c, 3); All a; for (size_t i = 0; i < f.blobCount(); ++i) f.decode(i, a); return a;
}
template <class Check> void run(std::string const& file, std::string const& dir, Check&& check) {
  All const was = read(file, {}); std::map<int64_t, std::string> want[3]; for (int k = 0; k < 3; ++k) for (auto const& x : was.l[k]) want[k].insert(x);
  std::mt19937 rnd(5); char const* const kinds[3] = {"node", "way", "relation"}; std::vector<std::string> days;
  for (int day = 0; day < 3; ++day) {
    std::ostringstream x; x << "<?xml version='1.0' encoding='UTF-8'?>\n<osmChange version=\"0.6\" generator=\"test\">\n";
    for (int i = 0; i < 1500; ++i) {
      int const k = int(rnd() % 3); auto const& l = was.l[k]; int64_t id = l[rnd() % l.size()].first; int const what = int(rnd() % 4);
      if (what == 2) id += 1 + rnd() % 3; if (what == 3) id = rnd() % 2 ? l.back().first + 1 + rnd() % 900 : int64_t(1 + rnd() % uint64_t(l.front().first));  // between, after the end, before the start
      if (what == 0) { want[k].erase(id); x << "<delete><" << kinds[k] << " id=\"" << id << "\" version=\"2\"" << (rnd() % 2 ? "/>" : k ? "></" : " lat=\"1\" lon=\"2\"></"); if (x.str().back() == '/') x << kinds[k] << ">"; x << "</delete>\n"; continue; }
      std::ostringstream o; o.precision(17); x << (what == 1 ? "<modify>\n" : "<create>\n") << "  <" << kinds[k] << " id='" << id << "'";
      if (k == 0) { int32_t const la = int32_t(rnd() % 1'700'000'000) - 850'000'000, lo = int32_t(rnd() % 3'600'000'000u - 1'800'000'000u); auto deg = [](int32_t v) { char b[32]; std::snprintf(b, sizeof b, "%s%d.%07d", v < 0 ? "-" : "", std::abs(v) / 10'000'000, std::abs(v) % 10'000'000); std::string s = b; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); return s; };
        x << " lat=\"" << deg(la) << "\" lon=\"" << deg(lo) << "\""; o << 1e-9 * double(100 * int64_t(la)) << ' ' << 1e-9 * double(100 * int64_t(lo)) << '\n'; }
      int const parts = k ? int(rnd() % 5) : 0, tags = int(rnd() % 3); if (!parts && !tags) { x << "/>"; } else { x << ">";
        for (int p = 0; p < parts; ++p) { int64_t const r = int64_t(rnd()); if (k == 1) { x << "<nd ref=\"" << r << "\"/>"; o << r << ' '; } else { x << "<member type=\"way\" ref=\"" << r << "\" role=\"a &lt;b\"/>"; o << r << " 1 a <b,"; } } if (k) o << '\n';
        for (int p = 0; p < tags; ++p) { x << "\n<tag k=\"n" << p << "\" v=\"Caf&#xe9; &amp; &quot;Z\xc3\xbcri&quot; &#128690; 1 > 0\"/>"; o << "n" << p << "=Caf\xc3\xa9 & \"Z\xc3\xbcri\" \xf0\x9f\x9a\xb2 1 > 0\n"; } x << "</" << kinds[k] << ">"; }
      if (k && !parts && !tags) o << '\n';
      x << (what == 1 ? "</modify>\n" : "</create>\n"); want[k][id] = o.str();
    }
    x << "</osmChange>\n"; days.push_back(dir + "/day" + std::to_string(day) + ".osc.gz"); put(days.back(), packed(x.str()));
  }
  All const now = read(file, days); for (int k = 0; k < 3; ++k) check(now.l[k] == std::vector<std::pair<int64_t, std::string>>(want[k].begin(), want[k].end()));
  put(dir + "/none.osc.gz", packed("<?xml version='1.0'?><osmChange version=\"0.6\"/>")); check(read(file, {dir + "/none.osc.gz"}).l[1] == was.l[1]);
  // Cut short or damaged: an error or a readable file, never a crash.
  std::string good, text; { std::ifstream f(days[0], std::ios::binary); good.assign(std::istreambuf_iterator<char>(f), {}); } { std::vector<char> b(4 << 20); gzFile g = gzopen(days[0].c_str(), "rb"); int const n = gzread(g, b.data(), unsigned(b.size())); gzclose(g); text.assign(b.data(), size_t(n)); }
  std::string const p = dir + "/bad.osc.gz"; auto fails = [&](std::string const& d) { put(p, d); try { pbf::Changes c; c.read(p); c.finish(); return false; } catch (Error const&) { return true; } };
  check(fails("")); check(fails("<html>404</html>")); check(fails(packed("<html></html>"))); for (size_t n : {good.size() - 1, good.size() / 2, size_t(20)}) check(fails(good.substr(0, n))); check(fails(packed(text.substr(0, text.size() - 20))));
  for (int i = 0; i < 400; ++i) { auto d = text.substr(0, 20000) + "</osmChange>"; for (int j = 0; j < 4; ++j) d[rnd() % d.size()] = "<>\"'&;/= 0-.\0\xff"[rnd() % 15]; fails(packed(d)); auto e = good; e[rnd() % e.size()] ^= char(1 << rnd() % 8); fails(e); }
}
}  // namespace changestest
