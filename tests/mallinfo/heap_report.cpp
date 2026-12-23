// SPDX-License-Identifier: LGPL-2.1-or-later
#include "heap_report.h"

#if defined(__linux__)
#include <features.h>
#if defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#include <malloc.h>
#define HAS_MALLINFO
#if __GLIBC_PREREQ(2, 33)
#define HAS_MALLINFO2
#endif
#endif
#endif

bool bytes_of_mallinfo2(std::size_t &bytes) {
#ifdef HAS_MALLINFO2
  const struct mallinfo2 mi = mallinfo2();
  bytes = mi.uordblks + mi.hblkhd;
  return true;
#else
  (void)bytes;
  return false;
#endif
}

bool bytes_of_mallinfo(std::size_t &bytes) {
#ifdef HAS_MALLINFO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
  const struct mallinfo mi = mallinfo();
#pragma GCC diagnostic pop
  bytes = static_cast<std::size_t>(mi.uordblks)
        + static_cast<std::size_t>(mi.hblkhd);
  return true;
#else
  (void)bytes;
  return false;
#endif
}
