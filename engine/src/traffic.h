// Traffic messages (DATEX II 2.x with Alert-C locations, as published for Switzerland) and where they lie on a route.
#pragma once
#include "guide.h"
#include <memory>
#include <mutex>
#include <unordered_map>
namespace viaro {
enum class Trouble : uint8_t { Jam, Slow, Accident, Closure, LaneClosed, Roadworks, Obstacle, People, Animals, WrongWay, Slippery, Fog, Danger };
extern char const* const kTroubleNames[];

struct TmcPoint { double lat = 0, lon = 0; int back = 0, ahead = 0; uint32_t road = 0, name = 0; };  // neighbours against and along the positive direction
class TmcTable {
public:
  explicit TmcTable(std::string const& dir);  // POINTS.DAT, POFFSETS.DAT, SEGMENTS.DAT, ROADS.DAT, NAMES.DAT of the exchange format
  TmcPoint const* find(int code) const { auto i = m_points.find(code); return i == m_points.end() ? nullptr : &i->second; }
  std::string const& text(uint32_t i) const { return m_text[i]; }
  size_t size() const { return m_points.size(); }
private:
  std::unordered_map<int, TmcPoint> m_points; std::vector<std::string> m_text{""};
};

struct Incident {
  std::string id; Trouble kind = Trouble::Danger; int from = 0, to = 0;  // codes in driving direction; equal for a single place
  bool both = false, positive = true; int delay = 0;                      // seconds, 0 unknown
  double start = 0, end = 0; std::vector<std::pair<double, double>> periods;  // times in seconds since 1970; 0 open
  std::string de, fr, it;
  bool active(double now) const;
};
struct TrafficNow {  // never changed after it was handed out
  std::shared_ptr<TmcTable const> table; std::vector<Incident> list; double time = 0;
};
class Traffic {
public:
  void load(std::string const& dir) { auto t = std::make_shared<TmcTable const>(dir); std::lock_guard l(m_m); m_table = std::move(t); }
  bool loaded() const { std::lock_guard l(m_m); return m_table != nullptr; }
  // Adds, replaces and revokes messages; full: forget what the answer does not mention. Returns how many are known. Throws on damaged data and then changes nothing.
  size_t feed(std::string_view xml, bool full);
  std::shared_ptr<TrafficNow const> now(double time) const;  // null without a table
private:
  mutable std::mutex m_m; std::shared_ptr<TmcTable const> m_table; std::unordered_map<std::string, Incident> m_all;
};
struct ParsedSituation { Incident incident; bool revoked = false; };
std::vector<ParsedSituation> parseSituations(std::string_view xml);
double parseIsoTime(std::string_view s);  // 0 when unreadable

struct OnRoute { uint32_t incident; double from, to; };  // metres from the start
std::vector<OnRoute> onRoute(TrafficNow const& t, Guide const& g, Roads const& r);
int lostSeconds(Incident const& i, double metres);        // stated or estimated
}  // namespace viaro
