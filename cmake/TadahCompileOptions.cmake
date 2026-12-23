# SPDX-License-Identifier: LGPL-2.1-or-later
# --------------------------------------------------------------------
#  Shared compile / link options for the whole Tadah ecosystem
#
#  Creates interface target: tadah::compile_options
#
#  Warning levels are tiered by build type:
#    Release/MinSizeRel  : -Wall
#    RelWithDebInfo      : -Wall -Wextra
#    Debug               : -Wall -Wextra -Wpedantic -pedantic-errors
#                          -Wshadow -Wconversion -Wsign-conversion
#                          -Wold-style-cast
#
#  TADAH_DEVELOP=ON adds -Wextra regardless of CMAKE_BUILD_TYPE, so e.g.:
#    cmake .. -DTADAH_DEVELOP=ON -DCMAKE_BUILD_TYPE=Release
#  produces an optimised -O3 build with -Wall -Wextra.
#
#  A target of other software that links a Tadah! library (the LAMMPS
#  library, which links the pair style's library tadah.lammps) gets none
#  of these compile options when its property TADAH_NO_COMPILE_OPTIONS is
#  true: its sources are compiled with the options of their own build.
# --------------------------------------------------------------------
if(NOT DEFINED _TADAH_COMPILE_OPTS_INCLUDED)
  set(_TADAH_COMPILE_OPTS_INCLUDED 1)

  set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL
      "Generate compile_commands.json for the whole build" FORCE)

  # ---- Options ---------------------------------------------------
  option(TADAH_ENABLE_ASAN    "Enable AddressSanitizer"          OFF)
  option(TADAH_ENABLE_PROFILING "Add -pg to compiler & linker"   OFF)
  # TADAH_MARCH_NATIVE: every source of Tadah! (the libraries, tadah and
  # the tests) is compiled with -march=native, through this target, and so
  # is the LAMMPS library that a build with nested fitting compiles itself
  # (solvers/cmake/solvers_lammps_library.cmake reads the global property
  # TADAH_MARCH_NATIVE_FLAGS); no other target of LAMMPS gets these
  # options (TADAH_NO_COMPILE_OPTIONS, below). The compiler may then fuse
  # a multiply and an add into one instruction (FMA), which rounds once
  # where the two round twice, and use wider vector instructions (AVX):
  # results may differ in the last bits from a build without the option,
  # and a search of HPO that follows the rounding may take another path.
  # A test of exact results then compares within the tolerance it states
  # where the compiler may fuse (TADAH_BUILD_FMA, below). The definition
  # TADAH_MARCH_NATIVE names the option. A compiler without the flag
  # builds without it, and the configure says so. Test:
  # tadah_default_build_configure, and the tests of the build in both
  # settings.
  option(TADAH_MARCH_NATIVE
    "Compile the libraries and the programs of Tadah!, and the LAMMPS library that a build with nested fitting compiles itself, for this processor (-march=native); they may not run on another, and their results may differ in the last bits from a build without it; a nested fit can then end elsewhere"
    OFF)
  set(_tadah_march_native OFF)
  set_property(GLOBAL PROPERTY TADAH_MARCH_NATIVE_FLAGS "")
  if(TADAH_MARCH_NATIVE)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(-march=native TADAH_COMPILER_HAS_MARCH_NATIVE)
    if(TADAH_COMPILER_HAS_MARCH_NATIVE)
      set(_tadah_march_native ON)
      set_property(GLOBAL PROPERTY TADAH_MARCH_NATIVE_FLAGS "-march=native")
      message(STATUS "TADAH_MARCH_NATIVE: the sources of Tadah! are "
                     "compiled with -march=native")
    else()
      message(STATUS "TADAH_MARCH_NATIVE: the C++ compiler has no "
                     "-march=native; the build continues without it")
    endif()
  endif()

  # TADAH_ENABLE_FAST_MATH: the targets that TADAH_MARCH_NATIVE reaches
  # (every source of Tadah! through this target, and the target `lammps`
  # of a build with nested fitting, through the global property
  # TADAH_FAST_MATH_FLAGS) are compiled with -ffast-math
  # -fno-finite-math-only: sums may be reordered and results differ in the
  # last bits, while NaN and infinity keep their meaning, so the checks
  # with std::isnan, std::isinf and std::isfinite stay (those of Tadah!
  # and LAMMPS' "simulation unstable" checks). Compile options only: no
  # link line holds -ffast-math, which with GCC adds a start file that
  # flushes subnormal numbers to zero for the whole process. A test of
  # exact results then compares within the tolerance it states
  # (TADAH_BUILD_FAST_MATH, below); the definition TADAH_FAST_MATH names
  # the option. A target with the property
  # TADAH_OWN_FAST_MATH (a test compiled with -ffast-math on purpose) keeps
  # its own flags and gets neither. A compiler without the
  # flags builds without them, and the configure says so. Test:
  # tadah_default_build_configure, the tests [fast_math] of core and solvers,
  # and the tests of the build in both settings.
  option(TADAH_ENABLE_FAST_MATH
    "Compile what TADAH_MARCH_NATIVE reaches (the sources of Tadah!, and the LAMMPS library that a build with nested fitting compiles itself) with -ffast-math -fno-finite-math-only; NaN and infinity keep their meaning, and results may differ in the last bits from a build without it; a nested fit can then end elsewhere"
    OFF)
  set(_tadah_fast_math OFF)
  set_property(GLOBAL PROPERTY TADAH_FAST_MATH_FLAGS "")
  if(TADAH_ENABLE_FAST_MATH)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(-ffast-math TADAH_COMPILER_HAS_FAST_MATH)
    check_cxx_compiler_flag(-fno-finite-math-only
                            TADAH_COMPILER_HAS_NO_FINITE_MATH_ONLY)
    if(TADAH_COMPILER_HAS_FAST_MATH AND TADAH_COMPILER_HAS_NO_FINITE_MATH_ONLY)
      set(_tadah_fast_math ON)
      set_property(GLOBAL PROPERTY TADAH_FAST_MATH_FLAGS
                   "-ffast-math;-fno-finite-math-only")
      message(STATUS "TADAH_ENABLE_FAST_MATH: the sources of Tadah! are "
                     "compiled with -ffast-math -fno-finite-math-only")
    else()
      message(STATUS "TADAH_ENABLE_FAST_MATH: the C++ compiler has no "
                     "-ffast-math or no -fno-finite-math-only; the build "
                     "continues without them")
    endif()
  endif()

  # What the compiler is told for the sources of Tadah!, for the tests that
  # compare exact results (cmake/testing/tadah_native_tolerance.hpp): with
  # their flags (CMAKE_CXX_FLAGS, those of the build type, and the flags
  # of the two options above), whether it may fuse a multiply and an add
  # into one instruction (it defines __FMA__: -march=native on a processor
  # with FMA, or a baseline such as -march=x86-64-v3 in CMAKE_CXX_FLAGS),
  # and whether it compiles fast math (TADAH_ENABLE_FAST_MATH, or flags
  # in CMAKE_CXX_FLAGS that make it define __FAST_MATH__, or with GCC one
  # of __ASSOCIATIVE_MATH__, __RECIPROCAL_MATH__ and __NO_SIGNED_ZEROS__,
  # which it defines without __FAST_MATH__ under -ffast-math
  # -fno-finite-math-only). The definitions TADAH_BUILD_FMA and
  # TADAH_BUILD_FAST_MATH say so; the names of the options alone do not,
  # since a baseline in CMAKE_CXX_FLAGS fuses as -march=native does. The
  # global properties of the same names (ON or OFF) say so to the build
  # files, for the checks of the values that tadah writes
  # (tests/CMakeLists.txt, --inexact-build). Checked at every configure, as
  # the flags may change between two. Test: the tests of exact results in a
  # build with -march=x86-64-v3 in CMAKE_CXX_FLAGS, with and without
  # TADAH_ENABLE_FAST_MATH, and tadah_default_build_value_checks.
  include(CheckCXXSourceCompiles)
  include(CMakePushCheckState)
  cmake_push_check_state(RESET)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _tadah_config)
  if(_tadah_config)
    string(APPEND CMAKE_REQUIRED_FLAGS " ${CMAKE_CXX_FLAGS_${_tadah_config}}")
  endif()
  if(_tadah_march_native)
    string(APPEND CMAKE_REQUIRED_FLAGS " -march=native")
  endif()
  set(CMAKE_REQUIRED_QUIET ON)
  unset(TADAH_BUILD_HAS_FMA CACHE)
  check_cxx_source_compiles("
#ifndef __FMA__
#error no __FMA__
#endif
int main() { return 0; }" TADAH_BUILD_HAS_FMA)
  # (No line of the source is continued with a backslash: the macro
  # check_cxx_source_compiles drops it, and the source never compiles.)
  unset(TADAH_BUILD_HAS_FAST_MATH CACHE)
  check_cxx_source_compiles("
#if defined(__FAST_MATH__) || defined(__ASSOCIATIVE_MATH__)
#define TADAH_FAST
#endif
#if defined(__RECIPROCAL_MATH__) || defined(__NO_SIGNED_ZEROS__)
#define TADAH_FAST
#endif
#ifndef TADAH_FAST
#error no fast math
#endif
int main() { return 0; }" TADAH_BUILD_HAS_FAST_MATH)
  cmake_pop_check_state()
  set(_tadah_build_fma OFF)
  if(TADAH_BUILD_HAS_FMA)
    set(_tadah_build_fma ON)
  endif()
  set(_tadah_build_fast_math OFF)
  if(_tadah_fast_math OR TADAH_BUILD_HAS_FAST_MATH)
    set(_tadah_build_fast_math ON)
  endif()
  set_property(GLOBAL PROPERTY TADAH_BUILD_FMA ${_tadah_build_fma})
  set_property(GLOBAL PROPERTY TADAH_BUILD_FAST_MATH ${_tadah_build_fast_math})
  unset(_tadah_config)

  # Bridge: honour legacy variable name
  if(TADAH_USE_ASAN AND NOT TADAH_ENABLE_ASAN)
    message(DEPRECATION "TADAH_USE_ASAN is deprecated; use TADAH_ENABLE_ASAN instead.")
    set(TADAH_ENABLE_ASAN ON CACHE BOOL "" FORCE)
  endif()

  # ---- Interface target ------------------------------------------
  add_library(tadah_compile_options INTERFACE)
  add_library(tadah::compile_options ALIAS tadah_compile_options)

  # ---- Compile options -------------------------------------------
  # Each option is guarded by _own: true unless the target that is
  # compiled has the property TADAH_NO_COMPILE_OPTIONS (see above).
  set(_own "$<NOT:$<BOOL:$<TARGET_PROPERTY:TADAH_NO_COMPILE_OPTIONS>>>")
  target_compile_options(tadah_compile_options INTERFACE
    # Base warnings (all build types)
    "$<${_own}:-Wall>"

    # Standard warnings (Debug + RelWithDebInfo + DEVELOP)
    "$<$<AND:${_own},$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>,$<BOOL:${TADAH_DEVELOP}>>>:-Wextra>"

    # Full warnings (Debug + DEVELOP only)
    # $<$<OR:$<CONFIG:Debug>,$<BOOL:${TADAH_DEVELOP}>>:
    #   -Wpedantic;-pedantic-errors;-Wshadow;-Wconversion;-Wsign-conversion;-Wold-style-cast>

    # Optimisation / debug info
    "$<$<AND:${_own},$<CONFIG:Debug>>:-g;-Og>"
    "$<$<AND:${_own},$<CONFIG:RelWithDebInfo>>:-g;-O3>"
    "$<$<AND:${_own},$<CONFIG:Release>>:-O3>"
    "$<$<AND:${_own},$<CONFIG:MinSizeRel>>:-Os>"

    # The processor of this machine (TADAH_MARCH_NATIVE)
    "$<$<AND:${_own},$<BOOL:${_tadah_march_native}>>:-march=native>"

    # Fast floating-point math that keeps NaN and infinity
    # (TADAH_ENABLE_FAST_MATH); compile options only, not at the link
    # A target with the property TADAH_OWN_FAST_MATH sets its own fast-math
    # flags (a test compiled with -ffast-math, finite math only, on
    # purpose) and gets none of these.
    "$<$<AND:${_own},$<BOOL:${_tadah_fast_math}>,$<NOT:$<BOOL:$<TARGET_PROPERTY:TADAH_OWN_FAST_MATH>>>>:-ffast-math;-fno-finite-math-only>"

    # AddressSanitizer
    "$<$<AND:${_own},$<BOOL:${TADAH_ENABLE_ASAN}>>:-fsanitize=address;-fno-omit-frame-pointer>"

    # Profiling
    "$<$<AND:${_own},$<BOOL:${TADAH_ENABLE_PROFILING}>>:-pg>"
  )

  # A build with TADAH_MARCH_NATIVE or TADAH_ENABLE_FAST_MATH; and what
  # the flags of the sources of Tadah! make the compiler do (above), for
  # the tests that compare exact results (they compare within a tolerance
  # where it fuses or compiles fast math;
  # cmake/testing/tadah_native_tolerance.hpp). A target with its own
  # -march or -ffast-math (a test program) gets the definitions of the
  # build: they say how the libraries it tests were compiled.
  target_compile_definitions(tadah_compile_options INTERFACE
    "$<$<AND:${_own},$<BOOL:${_tadah_march_native}>>:TADAH_MARCH_NATIVE>"
    "$<$<AND:${_own},$<BOOL:${_tadah_fast_math}>,$<NOT:$<BOOL:$<TARGET_PROPERTY:TADAH_OWN_FAST_MATH>>>>:TADAH_FAST_MATH>"
    "$<$<AND:${_own},$<BOOL:${_tadah_build_fma}>>:TADAH_BUILD_FMA>"
    "$<$<AND:${_own},$<BOOL:${_tadah_build_fast_math}>>:TADAH_BUILD_FAST_MATH>")

  # ---- Link options ----------------------------------------------
  # The flags of TADAH_MARCH_NATIVE at the link too: with link-time
  # optimisation the code of the Tadah! objects is generated there. Not
  # those of TADAH_ENABLE_FAST_MATH (see above): with link-time
  # optimisation each function keeps the options it was compiled with.
  target_link_options(tadah_compile_options INTERFACE
    "$<$<AND:${_own},$<BOOL:${_tadah_march_native}>>:-march=native>"
    $<$<BOOL:${TADAH_ENABLE_ASAN}>:-fsanitize=address>
    $<$<BOOL:${TADAH_ENABLE_PROFILING}>:-pg>
  )
  unset(_own)
  unset(_tadah_march_native)
  unset(_tadah_fast_math)
  unset(_tadah_build_fma)
  unset(_tadah_build_fast_math)

endif()
