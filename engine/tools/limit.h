// A mistake in a tool or test must never use up the memory of the computer: beyond the limit it ends with an error.
#pragma once
#include <sys/resource.h>
#if defined(__SANITIZE_ADDRESS__)
extern "C" inline char const* __asan_default_options() { return "hard_rss_limit_mb=6000"; }
inline void memoryLimit() {}
#elif defined(__SANITIZE_THREAD__)
extern "C" inline char const* __tsan_default_options() { return "memory_limit_mb=6000:hard_rss_limit_mb=6000"; }
inline void memoryLimit() {}
#else
inline void memoryLimit() { rlimit l{6ul << 30, 6ul << 30}; setrlimit(RLIMIT_DATA, &l); }
#endif
