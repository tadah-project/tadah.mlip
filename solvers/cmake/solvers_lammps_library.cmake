# SPDX-License-Identifier: LGPL-2.1-or-later
# solvers_add_lammps_library(<LAMMPS sources>): adds the build file of LAMMPS,
# <LAMMPS sources>/cmake, to this build, which then compiles the static LAMMPS
# library (the target `lammps`) with the pair style tadah and the package
# MOLECULE, for tadah.solvers to link. Called by HPO's CMakeLists.txt when no
# TADAH_LAMMPS_LIB is given.
#
# The pair style is added as a LAMMPS configure adds it (lammps/integration):
# PKG_ML-TADAH, TADAH_LAMMPS_SOURCE_DIR and the file of the integration, read
# right after LAMMPS' project(); this build has the library of the pair
# style, tadah.lammps, already.
#
# The library is compiled as LAMMPS' own build compiles it; it follows this
# build in four things only: MPI (BUILD_MPI) follows TADAH_SOLVERS_MPI, OpenMP
# (BUILD_OMP) follows TADAH_ENABLE_OPENMP, the build type is this one's, and
# with TADAH_MARCH_NATIVE the target `lammps` is compiled with the option
# of the Tadah! targets, -march=native (the global property
# TADAH_MARCH_NATIVE_FLAGS, cmake/TadahCompileOptions.cmake), and with
# TADAH_ENABLE_FAST_MATH with -ffast-math -fno-finite-math-only (the global
# property TADAH_FAST_MATH_FLAGS; compile options only).
# A package option of LAMMPS on the configure line (-DPKG_<NAME>=ON) reaches
# it; PKG_MOLECULE is ON unless the configure line says otherwise.
#
# What LAMMPS' build file would change for the whole build, it changes for
# LAMMPS alone: the variables below are set in the scope of this function,
# which the directory of LAMMPS inherits, and the compile settings of the
# calling directory are cleared while LAMMPS is added (a directory takes
# them from its parent when it is added) and restored after:
#   - the install prefix: LAMMPS sets ~/.local in the cache when the prefix
#     is CMake's default (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT);
#   - CMAKE_POSITION_INDEPENDENT_CODE: LAMMPS makes it a cache entry, ON,
#     which the targets of Tadah! would read at the next configure; here it
#     is ON for LAMMPS' targets alone, unless the configure line gives it;
#   - Tadah!'s compile definitions and options of the directory (such as
#     TADAH_ENABLE_SOLVERS) do not reach the sources of LAMMPS.
# The compile options of Tadah! (tadah::compile_options) do not reach them
# either: the integration marks the target `lammps` (TADAH_NO_COMPILE_OPTIONS).
#
# The directory is added with tadah_add_external_directory(): of LAMMPS'
# targets, the build compiles what tadah.solvers links, and no `lmp`; the install
# writes nothing of LAMMPS. No potential file is downloaded
# (DOWNLOAD_POTENTIALS).
#
# Test: tadah_lammps_library_configure and tadah_lammps_library_build
# (tests/lammps_library/check_lammps_library.py).
function(solvers_add_lammps_library lammps_dir)
  get_property(repository GLOBAL PROPERTY TADAH_REPOSITORY_ROOT)

  # The pair style. TADAH_LAMMPS_SOURCE_DIR is a cache entry: the file of
  # the integration declares it as one, which would hide a normal variable.
  set(PKG_ML-TADAH ON)
  set(TADAH_LAMMPS_SOURCE_DIR "${repository}/lammps" CACHE INTERNAL
      "The pair style of the LAMMPS library that this build compiles")
  set(CMAKE_PROJECT_lammps_INCLUDE
      "${repository}/lammps/integration/TadahLAMMPSProjectInclude.cmake")

  # MPI and OpenMP follow Tadah!'s options; one static library. An option
  # that this configure does not declare is OFF, as in the modules of
  # Tadah! (HPO configured alone has no TADAH_ENABLE_OPENMP): LAMMPS alone
  # would switch MPI and OpenMP on when it finds them.
  set(BUILD_MPI OFF)
  if(TADAH_SOLVERS_MPI)
    set(BUILD_MPI ON)
  endif()
  set(BUILD_OMP OFF)
  if(TADAH_ENABLE_OPENMP)
    set(BUILD_OMP ON)
  endif()
  set(BUILD_SHARED_LIBS OFF)
  set(PKG_MOLECULE ON CACHE BOOL "Build MOLECULE Package")
  set(DOWNLOAD_POTENTIALS OFF)

  # What LAMMPS would change for the whole build.
  set(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT OFF)
  if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  endif()
  set(properties COMPILE_DEFINITIONS COMPILE_OPTIONS INCLUDE_DIRECTORIES
                 LINK_OPTIONS)
  foreach(property IN LISTS properties)
    get_directory_property(saved_${property} ${property})
    set_property(DIRECTORY PROPERTY ${property} "")
  endforeach()

  tadah_begin_external_deps()
  tadah_add_external_directory("${lammps_dir}/cmake"
                               "${CMAKE_BINARY_DIR}/lammps" LAMMPS)
  tadah_end_external_deps()

  foreach(property IN LISTS properties)
    set_property(DIRECTORY PROPERTY ${property} "${saved_${property}}")
  endforeach()

  if(NOT TARGET lammps)
    message(FATAL_ERROR
      "The build file of the LAMMPS sources in '${lammps_dir}' defined no "
      "target 'lammps', the LAMMPS library.")
  endif()

  # TADAH_MARCH_NATIVE: the target `lammps` (LAMMPS' sources and those of
  # the pair style); a LAMMPS library named with TADAH_LAMMPS_LIB, or a
  # LAMMPS built on its own with ML-TADAH, keeps the options of its own
  # build. Test: tadah_default_build_configure.
  get_property(march_native GLOBAL PROPERTY TADAH_MARCH_NATIVE_FLAGS)
  if(march_native)
    target_compile_options(lammps PRIVATE ${march_native})
  endif()
  # TADAH_ENABLE_FAST_MATH: the same target, compile options only.
  get_property(fast_math GLOBAL PROPERTY TADAH_FAST_MATH_FLAGS)
  if(fast_math)
    target_compile_options(lammps PRIVATE ${fast_math})
  endif()
endfunction()
