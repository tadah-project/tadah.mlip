// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstddef>

// What the C library's function reports as the bytes in use, asked from a
// library as LAMMPS' Info::get_memory_info() asks it: the sum of `uordblks`
// and `hblkhd`. False where the C library has no such function.
bool bytes_of_mallinfo2(std::size_t &bytes);
bool bytes_of_mallinfo(std::size_t &bytes);
