#include "common.h"
#include <new>
#include <malloc.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace viaro {

static Error ioError(std::string const& what) { return Error(what + ": " + std::strerror(errno)); }

MappedFile::MappedFile(std::string const& path, bool sequential) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw ioError("cannot open " + path);
  struct stat st{};
  if (::fstat(fd, &st) != 0) { auto e = ioError("cannot stat " + path); ::close(fd); throw e; }
  m_size = size_t(st.st_size);
  if (m_size) {
    void* p = ::mmap(nullptr, m_size, PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { auto e = ioError("cannot map " + path); ::close(fd); m_size = 0; throw e; }
    m_data = static_cast<uint8_t const*>(p);
    if (sequential) ::madvise(p, m_size, MADV_SEQUENTIAL);  // else as usual, with reading ahead: MADV_RANDOM made the first use up to six times slower
  }
  ::close(fd);
}
void MappedFile::soon(std::string_view d) const {
  if (d.empty()) return;
  auto const page = uintptr_t(::sysconf(_SC_PAGESIZE)), from = reinterpret_cast<uintptr_t>(d.data()) & ~(page - 1), to = reinterpret_cast<uintptr_t>(d.data()) + d.size(); ::madvise(reinterpret_cast<void*>(from), to - from, MADV_WILLNEED);
}
MappedFile::~MappedFile() { if (m_data) ::munmap(const_cast<uint8_t*>(m_data), m_size); }

AppendFile::AppendFile(std::string const& path) {
  m_fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (m_fd < 0) throw ioError("cannot create " + path);
}
AppendFile::~AppendFile() { if (m_fd >= 0) ::close(m_fd); }

uint64_t AppendFile::append(std::string_view d) {
  uint64_t const start = m_size.fetch_add(d.size());
  writeAt(start, d);
  return start;
}
void AppendFile::writeAt(uint64_t off, std::string_view d) {
  while (!d.empty()) {
    ssize_t n = ::pwrite(m_fd, d.data(), d.size(), off_t(off));
    if (n < 0) { if (errno == EINTR) continue; throw ioError("write failed"); }
    d.remove_prefix(size_t(n)); off += uint64_t(n);
  }
}
void trimMemory() {
#if defined(__BIONIC__)
  ::mallopt(M_PURGE, 0);
#elif defined(__GLIBC__)
  ::malloc_trim(0);
#endif
}
ZeroMemory::ZeroMemory(size_t n) : m_n(n) {
  if (!n) return;
  m_p = ::mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (m_p == MAP_FAILED) { m_p = nullptr; m_n = 0; throw std::bad_alloc(); }
}
ZeroMemory::~ZeroMemory() { if (m_p) ::munmap(m_p, m_n); }
void ZeroMemory::release() { if (m_p && ::madvise(m_p, m_n, MADV_DONTNEED) != 0) std::memset(m_p, 0, m_n); }
void AppendFile::sync() { if (::fsync(m_fd) != 0) throw ioError("sync failed"); }

}  // namespace viaro
