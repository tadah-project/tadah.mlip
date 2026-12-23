// SPDX-License-Identifier: LGPL-2.1-or-later
// Holds memory on the heap, asks the library of heap_report.cpp for the bytes
// in use, and fails when a report is not the zeroed one of
// src/mallinfo_shim.cpp. A C library without the functions passes: LAMMPS
// calls neither there.
#include "heap_report.h"

#include <iostream>
#include <vector>

namespace {
bool zeroed(const char *name, bool (*report)(std::size_t &)) {
  std::size_t bytes = 0;
  if (!report(bytes)) {
    std::cout << name << ": not in this C library\n";
    return true;
  }
  std::cout << name << ": " << bytes << " bytes in use\n";
  return bytes == 0;
}
}

int main() {
  const std::vector<char> held(100000, 'x');
  const bool new_one = zeroed("mallinfo2", bytes_of_mallinfo2);
  const bool old_one = zeroed("mallinfo", bytes_of_mallinfo);
  if (new_one && old_one && held.back() == 'x')
    return 0;
  std::cerr << "A library got the heap report of the C library, not the "
               "zeroed one of the program.\n";
  return 1;
}
