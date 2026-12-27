// Shared helpers: varints, memory-mapped files, a simple parallel loop.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace viaro {

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct Cancelled : std::exception { char const* what() const noexcept override { return "cancelled"; } };

inline void putVarint(std::string& out, uint64_t v) {
  while (v >= 0x80) { out.push_back(char(v | 0x80)); v >>= 7; }
  out.push_back(char(v));
}
inline uint64_t zigzag(int64_t v) { return (uint64_t(v) << 1) ^ uint64_t(v >> 63); }
inline int64_t unzigzag(uint64_t v) { return int64_t(v >> 1) ^ -int64_t(v & 1); }

// Bounds-checked reader. Damaged input throws Error, it never reads outside the buffer.
struct Reader {
  uint8_t const* p; uint8_t const* end;
  Reader(void const* d, size_t n) : p(static_cast<uint8_t const*>(d)), end(p + n) {}
  explicit Reader(std::string_view s) : Reader(s.data(), s.size()) {}
  bool more() const { return p < end; }
  uint64_t varint() {
    uint64_t r = 0;
    for (int shift = 0; shift < 64; shift += 7) {
      if (p >= end) throw Error("truncated varint");
      uint8_t b = *p++;
      r |= uint64_t(b & 0x7f) << shift;
      if (!(b & 0x80)) return r;
    }
    throw Error("bad varint");
  }
  int64_t svarint() { return unzigzag(varint()); }
  std::string_view bytes(uint64_t n) {
    if (n > uint64_t(end - p)) throw Error("truncated data");
    std::string_view s(reinterpret_cast<char const*>(p), size_t(n));
    p += n;
    return s;
  }
  std::string_view lenBytes() { return bytes(varint()); }
  template <class T> T raw() { T v; auto s = bytes(sizeof(T)); std::memcpy(&v, s.data(), sizeof(T)); return v; }
  // Protobuf helpers.
  bool field(uint32_t& num, uint32_t& wire) {
    if (!more()) return false;
    uint64_t t = varint(); num = uint32_t(t >> 3); wire = uint32_t(t & 7);
    return true;
  }
  void skip(uint32_t wire) {
    switch (wire) {
      case 0: varint(); break;
      case 1: bytes(8); break;
      case 2: lenBytes(); break;
      case 5: bytes(4); break;
      default: throw Error("bad wire type");
    }
  }
};

class MappedFile {
public:
  MappedFile() = default;
  explicit MappedFile(std::string const& path, bool sequential = false);
  ~MappedFile();
  MappedFile(MappedFile&& o) noexcept { *this = std::move(o); }
  MappedFile& operator=(MappedFile&& o) noexcept {
    std::swap(m_data, o.m_data); std::swap(m_size, o.m_size); return *this;
  }
  uint8_t const* data() const { return m_data; }
  size_t size() const { return m_size; }
  std::string_view view(uint64_t off, uint64_t len) const {
    if (off > m_size || len > m_size - off) throw Error("read outside file");
    return {reinterpret_cast<char const*>(m_data + off), size_t(len)};
  }
  void soon(std::string_view part) const;  // this part of the file is needed now: read it in one go
private:
  uint8_t const* m_data = nullptr;
  size_t m_size = 0;
};

// Really frees a container; `v = {}` keeps the memory of vectors and strings.
template <class... T> void drop(T&... v) { (T().swap(v), ...); }
void trimMemory();  // gives freed memory back to the system

// Memory full of zeros that takes room only where it is used; release() gives it back and makes it zero again.
class ZeroMemory {
public:
  ZeroMemory() = default;
  explicit ZeroMemory(size_t bytes);
  ~ZeroMemory();
  ZeroMemory(ZeroMemory&& o) noexcept { *this = std::move(o); }
  ZeroMemory& operator=(ZeroMemory&& o) noexcept { std::swap(m_p, o.m_p); std::swap(m_n, o.m_n); return *this; }
  void* data() const { return m_p; }
  void release();
private:
  void* m_p = nullptr; size_t m_n = 0;
};
template <class T> class ZeroArray {
public:
  ZeroArray() = default;
  explicit ZeroArray(size_t n) : m_m(n * sizeof(T)), m_n(n) {}
  size_t size() const { return m_n; }
  T& operator[](size_t i) { return static_cast<T*>(m_m.data())[i]; }
  T const& operator[](size_t i) const { return static_cast<T const*>(m_m.data())[i]; }
  void release() { m_m.release(); }
private:
  ZeroMemory m_m; size_t m_n = 0;
};

// Append-only file; several threads may append at once.
class AppendFile {
public:
  explicit AppendFile(std::string const& path);
  ~AppendFile();
  AppendFile(AppendFile const&) = delete;
  AppendFile& operator=(AppendFile const&) = delete;
  uint64_t append(std::string_view data);  // returns the offset
  void writeAt(uint64_t offset, std::string_view data);
  uint64_t size() const { return m_size.load(); }
  void sync();
private:
  int m_fd = -1;
  std::atomic<uint64_t> m_size{0};
};

// Runs fn(index, worker) for 0..count-1. The first exception stops all workers and is rethrown.
template <class Fn>
void parallelFor(size_t count, unsigned threads, Fn&& fn) {
  std::atomic<size_t> next{0};
  std::atomic<bool> stop{false};
  std::exception_ptr err;
  std::mutex m;
  auto work = [&](unsigned w) {
    try {
      for (size_t i; !stop && (i = next++) < count;) fn(i, w);
    } catch (...) {
      std::lock_guard l(m);
      if (!err) err = std::current_exception();
      stop = true;
    }
  };
  std::vector<std::thread> ts;
  for (unsigned w = 1; w < threads; ++w) ts.emplace_back(work, w);
  work(0);
  for (auto& t : ts) t.join();
  if (err) std::rethrow_exception(err);
}

}  // namespace viaro
