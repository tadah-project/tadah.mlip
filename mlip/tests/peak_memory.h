// SPDX-License-Identifier: LGPL-2.1-or-later
// The peak resident memory of the test process (Linux): the memory tests
// of the DFT readers reset it, read a large file and compare its growth
// with the size of the file.
#ifndef TADAH_MLIP_TESTS_PEAK_MEMORY_H
#define TADAH_MLIP_TESTS_PEAK_MEMORY_H

#include <fstream>
#include <string>

namespace tadah_tests {

/* The peak resident memory of this process (VmHWM of /proc/self/status),
 * in kB, or -1 when it cannot be read. */
inline long vm_hwm_kb() {
  std::ifstream in("/proc/self/status");
  std::string line;
  while (std::getline(in, line))
    if (line.rfind("VmHWM:", 0) == 0) return std::stol(line.substr(6));
  return -1;
}

/* Sets VmHWM to the resident memory of the moment; false when
 * /proc/self/clear_refs cannot be written. */
inline bool reset_vm_hwm() {
  std::ofstream out("/proc/self/clear_refs");
  out << "5";
  out.flush();
  return static_cast<bool>(out);
}

}  // namespace tadah_tests

#endif  // TADAH_MLIP_TESTS_PEAK_MEMORY_H
