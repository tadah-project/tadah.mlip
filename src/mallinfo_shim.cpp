// SPDX-License-Identifier: LGPL-2.1-or-later
// mallinfo_shim.cpp -- tadah's own mallinfo2() and mallinfo(), in place of
// those of the C library: they return a zeroed report at once.
//
// WHY THIS EXISTS
// LAMMPS' Output::memory_usage() runs at every `run`/`minimize` setup and calls
// Info::get_memory_info() -> mallinfo2() to build a per-MPI-rank memory report.
// mallinfo2() walks the WHOLE process heap while holding the global malloc lock --
// an O(heap-size) operation. pc_lammps drives many single-rank LAMMPS instances on
// a shared worker pool, all sharing one large (multi-GB) process heap, each issuing
// many `run` commands; the heap-walk then dominates wall-clock and serialises the
// pool. The report is pure waste here: LAMMPS is created with `-screen none
// -log none`, and memory_usage() prints only the class-summed figure -- never the
// mallinfo-derived value. Returning a zeroed struct makes it ~free.
//
// Kept in TADAH, deliberately NOT as a LAMMPS source patch: it needs no LAMMPS
// fork, needs no per-machine setup (allocator preload, env vars), and travels
// inside the tadah binary to every deployment host.
//
// HOW IT BINDS
// A definition in the program comes before that of the C library, for the
// linker and for the dynamic linker:
//   - LAMMPS as a static library: its call is bound when tadah is linked;
//   - LAMMPS as a shared library: its call is bound when tadah is loaded. The
//     linker exports the two functions from tadah because the shared C library
//     defines them too; hence the default visibility below.
// The C library's own definitions are weak in its static library, so a fully
// static link has no second definition. Every caller in the process gets the
// zeroed report; LAMMPS' info.cpp is the only one.
//
// WHICH BUILDS IT COVERS
// Static and shared builds, with and without link-time optimisation, on Linux
// with glibc. LAMMPS calls mallinfo2() with glibc 2.33 or later and mallinfo()
// with an older one; mallinfo() is defined with every glibc, mallinfo2() where
// glibc has it. With another C library (musl) LAMMPS calls neither, and this
// file defines nothing. Test: tadah_mallinfo_shared, tadah_mallinfo_static.
#if defined(__linux__)
#include <features.h>   // defines __GLIBC__ / __GLIBC_PREREQ; MUST precede their tests
#if defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#include <malloc.h>
extern "C" {
__attribute__((visibility("default"))) struct mallinfo mallinfo(void) noexcept
{
  struct mallinfo mi = {};
  return mi;
}
#if __GLIBC_PREREQ(2, 33)
__attribute__((visibility("default"))) struct mallinfo2 mallinfo2(void) noexcept
{
  struct mallinfo2 mi = {};
  return mi;
}
#endif
}
#endif
#endif
