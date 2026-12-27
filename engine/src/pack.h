// The region file: one read-only file per region, opened by memory mapping.
//   header | sections | section table. Tile section: sorted directory + zlib-compressed vector tiles.
#pragma once
#include "common.h"
#include <map>
namespace viaro {

constexpr uint32_t kPackVersion = 1;
constexpr char kPackMagic[8] = {'V', 'I', 'A', 'R', 'O', 'P', 'K', '1'};
struct PackHeader { char magic[8]; uint32_t version, sections; uint64_t tableOffset, fileSize; uint32_t tableCrc, headerCrc; };
struct PackSection { char name[8]; uint64_t offset, size; uint32_t crc, reserved; };
struct TileEntry { uint64_t key, offset; uint32_t size, crc; };

// Sorts by zoom, then column, then row.
constexpr uint64_t tileKey(int z, uint32_t x, uint32_t y) { return uint64_t(z) << 56 | uint64_t(x) << 28 | y; }

std::string deflate(std::string_view raw);
std::string inflate(std::string_view packed);  // limited to 64 MB

class PackWriter {
public:
  explicit PackWriter(std::string const& path);
  void addTile(uint64_t key, std::string_view compressed);  // thread-safe
  void addSection(std::string const& name, std::string_view data);
  std::string_view saved(MappedFile const& f, std::string const& name) const;  // a section already written; f: this file, opened afterwards
  std::string const& path() const { return m_path; }
  void finish();                                            // writes tables and syncs
private:
  std::string m_path; AppendFile m_f; std::mutex m_m; std::vector<TileEntry> m_tiles; std::vector<PackSection> m_sections;
};

class Pack {
public:
  explicit Pack(std::string const& path);  // throws Error when damaged
  bool tile(int z, uint32_t x, uint32_t y, std::string& out) const;  // uncompressed MVT
  bool has(int z, uint32_t x, uint32_t y) const;
  void verify() const;  // reads every section once and compares its checksum; throws Error. Call it once per new file
  std::string_view section(std::string const& name) const;           // empty if missing
  size_t tileCount() const { return m_count; }
  TileEntry entry(size_t i) const;
  std::vector<std::pair<uint32_t, uint32_t>> tilesAt(int z) const;  // column and row of all tiles of a zoom level
private:
  MappedFile m_f; std::string_view m_dir; size_t m_count = 0; std::map<std::string, PackSection> m_s;
};
}  // namespace viaro
