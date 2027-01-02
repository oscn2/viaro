// Offline search: places, streets with house numbers, points of interest.
#pragma once
#include "nodestore.h"
#include "pack.h"
#include "pbf.h"
#include <memory>
#include <span>
namespace viaro {
enum class DocType : uint8_t { Place, Street, Poi, Nature };
struct Doc { int32_t x, y; uint32_t name, city, extra, info; uint8_t type, cls, words, rank; };  // info: population, metres, or address list + 1

std::string foldText(std::string_view utf8);                       // lower case, no accents
std::vector<std::string> splitWords(std::string_view folded);

class SearchBuilder {
public:
  SearchBuilder(std::string const& tempDir, unsigned threads); ~SearchBuilder();
  void point(pbf::Tags const& t, Pt p, bool isNode, unsigned worker);  // nodes and the middle of areas
  void line(pbf::Tags const& t, std::vector<Pt> const& l, unsigned worker);
  void build(PackWriter& out);
private:
  struct Impl; std::unique_ptr<Impl> m;
};

struct Hit { DocType type; std::string name, city, cls, extra, number; Pt p; double metres; double score; bool about = false, exact = false; };  // about: the position is an estimate
class Search {
public:
  explicit Search(Pack const& p);
  bool empty() const { return m_docs.empty(); }
  std::vector<Hit> find(std::string_view query, Pt near, size_t limit, bool joined = true, bool whole = true) const;
  std::vector<Hit> nearest(std::string_view cls, Pt near, size_t limit) const;  // points of one class, closest first
  std::span<Doc const> ofClass(std::string_view cls) const;
  Hit describe(Pt p, double maxMetres) const;                                 // what is at this place
  Hit address(Pt p, double maxMetres) const;                                  // the nearest house number; extra: the postcode of its street, when it holds for more than a few houses
  std::string nameOf(Doc const& d) const { return std::string(str(d.name)); }
  Hit hit(Doc const& d, Pt near) const;
  // For addresses, see address.cpp.
  static inline bool hide = false;                                            // tests: behave as if the asked house number were not on the map
  void withWord(std::string_view w, bool begins, std::vector<uint32_t>& docs, bool town = false) const;   // documents with that word in their name; begins: or one that begins so
  void alike(std::string_view w, std::vector<uint32_t>& docs) const;          // with a word that has one or two other letters
  Doc const& doc(uint32_t i) const { return m_docs[i]; }
  std::string_view text(uint32_t o) const { return str(o); }
  void houses(Doc const& d, std::vector<std::pair<std::string, Pt>>& out) const;
  int house(Doc const& d, std::string_view nr, Pt& p, std::string& found) const;
private:
  std::string_view str(uint32_t o) const;
  std::string_view word(size_t i) const;
  std::span<Doc const> m_docs; std::span<uint32_t const> m_words, m_posts, m_class; std::string_view m_str, m_post, m_addr;
};
}  // namespace viaro
