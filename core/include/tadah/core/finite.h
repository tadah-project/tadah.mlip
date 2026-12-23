// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_FINITE_H
#define TADAH_CORE_FINITE_H

#include <cstdint>
#include <cstring>

namespace tadah {
namespace core {

/**
 * @brief True unless @p x is an infinity or a NaN.
 *
 * The test is on the exponent bits. A compiler told to assume finite
 * values (-ffast-math, -Ofast, or a fast floating-point model that is the
 * default of some compilers) may replace std::isnan, std::isinf and
 * std::isfinite by a constant, and a check written with them then lets a
 * NaN through; an integer test is kept. Clang (21, not 18) replaces an
 * integer test of the bits of such a value too, so there the bits pass
 * through an empty assembler statement, which costs no instruction and
 * hides from the compiler where they come from. The LAMMPS build that the pair
 * style tadah is part of decides its compiler options: every check for a
 * value that is not finite in the sources compiled into the pair style
 * uses this function.
 */
inline bool is_finite(double x) {
  static_assert(sizeof(double) == sizeof(std::uint64_t),
                "double must be 64-bit");
  std::uint64_t bits = 0;
  std::memcpy(&bits, &x, sizeof bits);
#if defined(__clang__)
  __asm__("" : "+r"(bits));
#endif
  return (bits & UINT64_C(0x7ff0000000000000)) !=
         UINT64_C(0x7ff0000000000000);
}

}  // namespace core
}  // namespace tadah

#endif  // TADAH_CORE_FINITE_H
