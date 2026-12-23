# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.20)
project(Tadah.SOLVERS LANGUAGES CXX C)     # C: vendored ASA library (external/asa)

# The LAMMPS that tadah.solvers links ("The LAMMPS library that tadah.solvers links"
# below says how the two combine).
set(TADAH_LAMMPS_DIR "" CACHE PATH
  "Nested fitting: a LAMMPS source tree (the directory that holds cmake/ and src/), compiled in place of the LAMMPS release that the configure step downloads; with TADAH_LAMMPS_LIB, the sources that library was built from")
set(TADAH_LAMMPS_LIB "" CACHE FILEPATH
  "Nested fitting: a LAMMPS library built with the pair style tadah from the sources of TADAH_LAMMPS_DIR, linked in place of the one this build compiles")

# 0. Guard against in-source builds
if(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
  message(FATAL_ERROR
    "In-source builds are not allowed.\n"
    "The build directory must differ from the source directory (for example: cmake -S . -B build).")
endif()

# 1. Global settings
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 2. Bring in the shared compile/link options
include(FetchContent)
# >>> build support (the same block in every build file of the repository
#     but for the path and the name)
# The build support is the directory cmake at the root of this repository;
# the file read here adds it to the build (tadah::compile_options, the
# tadah_* functions).
get_filename_component(_tadah_here "${CMAKE_CURRENT_LIST_DIR}" REALPATH)
if(NOT EXISTS "${_tadah_here}/../cmake/TadahRepository.cmake")
  message(FATAL_ERROR
    "The module Tadah.SOLVERS is built from inside the Tadah! repository, which holds "
    "its build support in '${_tadah_here}/../cmake': TadahRepository.cmake is "
    "not there. A copy of this directory alone cannot be built.")
endif()
include("${_tadah_here}/../cmake/TadahRepository.cmake")
unset(_tadah_here)
# <<< build support

# Declare the BUILD_TESTING switch (default OFF) before any sub-module
# is added, so a parent project's value propagates down. See
# cmake/TadahTesting.cmake.
tadah_declare_testing()

option(TADAH_ENABLE_ASAN  "Enable AddressSanitizer (-fsanitize=address -fno-omit-frame-pointer)" OFF)

# Opt-in MPI for the HPO parallel-annealing drivers (TADAH:ANNEAL_PT /
# TADAH:ANNEAL_PA): replicas/walkers distribute over ranks, every rank
# trains locally (plain Trainer) and runs its LAMMPS instances on
# MPI_COMM_SELF. This is the only MPI build of Tadah: the legacy
# ScaLAPACK training build (TADAH_BUILD_MPI) was removed in 2.0.0.
# Declared before the LAMMPS library, which follows it.
option(TADAH_SOLVERS_MPI
  "Distribute TADAH:ANNEAL_PT / ANNEAL_PA replicas over MPI ranks (requires an MPI LAMMPS library)"
  OFF)

# The LAMMPS library that tadah.solvers links, one of two:
#   - TADAH_LAMMPS_LIB names a LAMMPS library built with the pair style
#     (lammps/integration), and TADAH_LAMMPS_DIR the LAMMPS sources it was
#     built from;
#   - without TADAH_LAMMPS_LIB this build compiles a static LAMMPS library
#     itself (cmake/solvers_lammps_library.cmake), from the LAMMPS sources of
#     TADAH_LAMMPS_DIR or, when it names none, from the LAMMPS release that
#     the configure step downloads here, or takes from TADAH_SOURCES_DIR
#     (cmake/solvers_lammps_sources.cmake).
# The global property TADAH_LAMMPS_SOURCES names the LAMMPS sources of
# either, for the tests that need them (tests/CMakeLists.txt, and the
# scratch configures of solvers_write_scratch_preset()).
# What does not fit is refused here, before any dependency is fetched:
#   - a shared LAMMPS library in a static Tadah! build: the shared library
#     loads the shared Tadah! libraries of its own build, and the program
#     holds their code a second time, from the static libraries; every run
#     ended with "double free or corruption" at exit;
#   - a static LAMMPS library in a shared Tadah! build: it is compiled
#     without position-independent code;
#   - a shared Tadah! build that compiles the LAMMPS library itself: it
#     compiles a static one, for a static Tadah! build;
#   - a LAMMPS library whose MPI, OpenMP or pair style does not fit this
#     build, by the CMakeCache.txt of its LAMMPS build beside it
#     (cmake/solvers_lammps_library_fits.cmake).
# Tests: tadah_lammps_library_refusals, tadah_lammps_library_fits.
if(TADAH_LAMMPS_LIB)
  set(_solvers_lammps_built_here OFF)
  if(NOT TADAH_LAMMPS_DIR)
    message(FATAL_ERROR
      "TADAH_LAMMPS_LIB names a LAMMPS library, and TADAH_LAMMPS_DIR names "
      "no directory: with a LAMMPS library it names the LAMMPS sources that "
      "the library was built from (-DTADAH_LAMMPS_DIR=/path/to/lammps).")
  endif()
  if(NOT EXISTS ${TADAH_LAMMPS_DIR})
    message(FATAL_ERROR "The LAMMPS directory does not exist: ${TADAH_LAMMPS_DIR}")
  endif()
  if(NOT EXISTS ${TADAH_LAMMPS_LIB})
    message(FATAL_ERROR "The LAMMPS library given by TADAH_LAMMPS_LIB does not exist: ${TADAH_LAMMPS_LIB}")
  endif()
  get_filename_component(_lammps_libname "${TADAH_LAMMPS_LIB}" NAME)
  if(_lammps_libname MATCHES "\\.(so|dylib)(\\.[0-9]+)*$")
    if(NOT BUILD_SHARED_LIBS)
      message(FATAL_ERROR
        "TADAH_LAMMPS_LIB names a shared LAMMPS library (${_lammps_libname}), "
        "which a static Tadah! build does not link: the shared library loads "
        "the Tadah! libraries of its own build, and the program would hold "
        "their code twice. A static Tadah! build links a static LAMMPS "
        "library (liblammps.a, the default of a LAMMPS build), or compiles "
        "one itself when no TADAH_LAMMPS_LIB is given; a build with "
        "-DBUILD_SHARED_LIBS=ON links a shared one.")
    endif()
  elseif(BUILD_SHARED_LIBS)
    message(FATAL_ERROR
      "The static LAMMPS library is not compatible with a shared Tadah! build: "
      "a shared Tadah! build needs a shared LAMMPS library, and a build with "
      "-DBUILD_SHARED_LIBS=OFF takes the static one.")
  endif()
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/solvers_lammps_library_fits.cmake)
  solvers_lammps_library_fits(_solvers_lammps_fit_checked "${TADAH_LAMMPS_LIB}")
  message(STATUS "LAMMPS library: ${TADAH_LAMMPS_LIB}")
  set(_solvers_lammps_sources "${TADAH_LAMMPS_DIR}")
else()
  set(_solvers_lammps_built_here ON)
  if(BUILD_SHARED_LIBS)
    message(FATAL_ERROR
      "A shared Tadah! build (-DBUILD_SHARED_LIBS=ON) with nested fitting "
      "links a shared LAMMPS library built with the pair style, which "
      "TADAH_LAMMPS_LIB names: this build compiles a static LAMMPS library "
      "only, for a static Tadah! build (-DBUILD_SHARED_LIBS=OFF).")
  endif()
  if(TADAH_LAMMPS_DIR)
    if(NOT EXISTS "${TADAH_LAMMPS_DIR}/cmake/CMakeLists.txt")
      message(FATAL_ERROR
        "TADAH_LAMMPS_DIR (${TADAH_LAMMPS_DIR}) holds no LAMMPS sources: "
        "cmake/CMakeLists.txt is not there.")
    endif()
    set(_solvers_lammps_sources "${TADAH_LAMMPS_DIR}")
    message(STATUS "LAMMPS library: compiled by this build, from the LAMMPS "
                   "sources of ${TADAH_LAMMPS_DIR}")
  else()
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/solvers_lammps_sources.cmake)
    solvers_lammps_release_sources(_solvers_lammps_sources)
    message(STATUS "LAMMPS library: compiled by this build, from the LAMMPS "
                   "release ${SOLVERS_LAMMPS_RELEASE} in ${_solvers_lammps_sources} "
                   "(-DTADAH_LAMMPS_DIR=/path/to/lammps names other LAMMPS "
                   "sources)")
  endif()
endif()
set_property(GLOBAL PROPERTY TADAH_LAMMPS_SOURCES "${_solvers_lammps_sources}")

# NLopt's Luksan solvers, the code of its directory src/algs/luksan, are
# the part of NLopt under the LGPL-2.1-or-later; the rest of NLopt is under
# the MIT licence and similar permissive ones (SLSQP: BSD-style).
# NLOPT_LUKSAN is NLopt's own option, declared here with
# NLopt's default (ON) so that tadah.solvers is compiled with its value below:
# a build with -DNLOPT_LUKSAN=OFF leaves the solvers out, and a SOLVER block
# refuses the algorithms that run them (optimizer_caps.h,
# nlopt_has_luksan()). Tests: solvers_configure_without_luksan,
# solvers_test_without_luksan.
option(NLOPT_LUKSAN
  "Build NLopt's Luksan solvers (LGPL-2.1-or-later), which run the algorithms NLOPT:LD_LBFGS, LD_VAR1, LD_VAR2 and the LD_TNEWTON forms; OFF leaves them out, and a nested fit of tadah train refuses those algorithms"
  ON)

# 3. The modules this one builds on: the directories of their names in
# this repository (Tadah!LAMMPS is added below, after tadah.solvers).
tadah_add_module(Tadah.MLIP mlip)
tadah_add_module(Tadah.MD md)

# Single-source-of-truth version (from CORE's blueprint TOML). Read after
# the Tadah modules this one builds on are added, so that CORE's blueprint
# is found; then re-state project().
tadah_read_version_from_blueprint(TADAH_VERSION)
project(Tadah.SOLVERS VERSION ${TADAH_VERSION} LANGUAGES CXX C)
message(STATUS "Tadah.SOLVERS version: ${TADAH_VERSION_FULL}")

# 5. External dependencies
#
# Each is the archive of the release that cmake/TadahSources.cmake names,
# checked against its SHA256 checksum before it is unpacked, or the source
# tree of TADAH_SOURCES_DIR; FETCHCONTENT_SOURCE_DIR_<NAME> names a source
# tree to use in its place (tadah_declare_source()).

# Shield every external library from BUILD_TESTING for the whole fetch
# region so none of them build their own test suites. The cache value is
# force-set OFF here and restored by tadah_end_external_deps() below.
tadah_begin_external_deps()

# ---------------------------------------------------------------------------
# dlib -- the DLIB algorithms of a SOLVER block, which use its
# optimisation headers and its global search. dlib's own defaults look for
# optional libraries and switch a feature on for each one found: the
# graphical interface (X11), the PNG, JPEG, GIF, WebP and JPEG XL formats,
# its own BLAS and LAPACK and MKL's FFT, CUDA, FFMPEG and SQLite. Its link
# interface then names what the machine holds, and its configure step advises
# installing the packages it did not find. The algorithms use none of them:
# dlib's own C++ code does their linear algebra. Every such feature is
# switched off here, before dlib is added, so dlib is the same on every
# machine and links the thread library alone. Test: solvers_dlib_options.
# ---------------------------------------------------------------------------
set(DLIB_NO_GUI_SUPPORT ON CACHE BOOL
    "dlib: no graphical interface (Tadah! uses dlib's algorithms alone)" FORCE)
foreach(_dlib_option
        DLIB_PNG_SUPPORT DLIB_JPEG_SUPPORT DLIB_GIF_SUPPORT DLIB_WEBP_SUPPORT
        DLIB_JXL_SUPPORT DLIB_USE_BLAS DLIB_USE_LAPACK DLIB_USE_MKL_FFT
        DLIB_USE_CUDA DLIB_USE_FFMPEG DLIB_LINK_WITH_SQLITE3)
  set(${_dlib_option} OFF CACHE BOOL
      "dlib: off (Tadah! uses dlib's algorithms alone)" FORCE)
endforeach()
unset(_dlib_option)
message(STATUS "Fetching dlib...")
tadah_declare_source(dlib)
tadah_make_available(dlib)
add_compile_definitions(TADAH_USE_DLIB)

set(NLOPT_TESTS OFF CACHE BOOL "Build nlopt's own unit tests" FORCE)
# NLopt sorts with its own sort (qsort_r_fallback of its src/util/qsort_r.c)
# and not with the C library's qsort_r, which it calls where its build
# finds that function (HAVE_QSORT_R). Sbplx, ISRES, ESCH and the DIRECT
# variants of cdirect.c take their next step from the order a sort leaves,
# and neither C nor POSIX fixes the order of elements that compare equal:
# glibc's qsort_r keeps their input order, musl's does not, and one search
# ended on another result with each. NLopt's check_function_exists(qsort_r
# HAVE_QSORT_R) keeps a value that is defined, so the variable is set, for
# the directory of NLopt alone, before NLopt is added. Tests: "NLopt sorts
# with its own sort, not the C library's" and the entries
# solvers_nlopt_sort_*_order.
set(HAVE_QSORT_R OFF)
# NLopt's build file puts a CMAKE_INSTALL_RPATH, of type PATH, in the cache
# where none is. TADAH_NLOPT_INSTALL_RPATH keeps that value, by which the next
# configure knows it from one of the configure line
# (cmake/TadahRepository.cmake). One of the configure line gets the type
# STRING first: CMake makes a relative value without a type, such as
# $ORIGIN/../lib, absolute when a build file gives it the type PATH. In a
# shared build NLopt's library has the run path of the others. Test:
# tadah_shared_install_paths.
tadah_declare_source(nlopt)
if(DEFINED CACHE{CMAKE_INSTALL_RPATH})
  set_property(CACHE CMAKE_INSTALL_RPATH PROPERTY TYPE STRING)
  tadah_make_available(nlopt)
else()
  tadah_make_available(nlopt)
  set(TADAH_NLOPT_INSTALL_RPATH "$CACHE{CMAKE_INSTALL_RPATH}" CACHE INTERNAL
      "The CMAKE_INSTALL_RPATH that NLopt's build file put in the cache")
endif()
if(BUILD_SHARED_LIBS)
  set_target_properties(nlopt PROPERTIES INSTALL_RPATH "${CMAKE_INSTALL_RPATH}")
endif()
unset(HAVE_QSORT_R)

# End of the external-dependency fetch region: restore BUILD_TESTING.
tadah_end_external_deps()

# add_compile_definitions(TADAH_LAMMPS_LIB=\"${TADAH_LAMMPS_LIB}\")

# Vendored third-party ASA-30.53 (BSD-3, Lester Ingber) -- LIB ASA optimizer
add_subdirectory(external/asa)

file(GLOB SOLVERS_SRC CONFIGURE_DEPENDS "src/*.cpp")
# The library of the optional module, libtadah.solvers, the name that the
# install writes. Test: tadah_lammps_library_shared.
add_library(tadah.solvers ${SOLVERS_SRC})

target_include_directories(tadah.solvers
  PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/external>
)
target_link_libraries(tadah.solvers PUBLIC tadah::compile_options )
# PUBLIC: the public headers nlopt_adapter.h and run_policy_base.h include
# <nlopt.hpp>, so every target that includes them (test_solvers, the CLI) needs
# NLopt's include directories, not only its library.
target_link_libraries(tadah.solvers PUBLIC nlopt)
target_link_libraries(tadah.solvers PRIVATE tadah_asa)
# Whether NLopt holds its Luksan solvers (NLOPT_LUKSAN above), for
# optimizer_caps.cpp.
if(NLOPT_LUKSAN)
  target_compile_definitions(tadah.solvers PRIVATE TADAH_NLOPT_LUKSAN=1)
else()
  target_compile_definitions(tadah.solvers PRIVATE TADAH_NLOPT_LUKSAN=0)
  message(STATUS "NLopt: without its Luksan solvers (NLOPT_LUKSAN=OFF); "
                 "a nested fit of tadah train refuses the algorithms that run them, "
                 "NLOPT:LD_LBFGS, LD_VAR1, LD_VAR2 and the LD_TNEWTON forms")
endif()

if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah.solvers PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah.solvers PUBLIC -fsanitize=address)
endif()

tadah_add_module(Tadah.LAMMPS lammps)


# target_link_libraries(tadah.lammps
#     INTERFACE tadah.core tadah.models tadah.md)

if (NOT TADAH_BUILD_DOCS_ONLY)
  find_package(LAPACK REQUIRED)
  target_link_libraries(tadah.solvers PUBLIC ${LAPACK_LIBRARIES})
endif()

if(TADAH_ENABLE_OPENMP)
  find_package(OpenMP REQUIRED)
  target_link_libraries(tadah.solvers PUBLIC OpenMP::OpenMP_CXX)
  target_compile_definitions(tadah.solvers PUBLIC TADAH_ENABLE_OPENMP)
endif()

if(_solvers_lammps_built_here)
  # The LAMMPS library compiled by this build: LAMMPS' own target `lammps`,
  # which carries what it needs (its headers, MPI or its MPI stubs, OpenMP
  # and the libraries it found). The headers of the pair style
  # (pair_tadah.h) are PRIVATE to it.
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/solvers_lammps_library.cmake)
  solvers_add_lammps_library("${_solvers_lammps_sources}")
  get_target_property(_lammps_output_name lammps OUTPUT_NAME)
  if(NOT _lammps_output_name)
    set(_lammps_output_name lammps)
  endif()
  set(_lammps_libname
      "lib${_lammps_output_name}${CMAKE_STATIC_LIBRARY_SUFFIX}")
  target_include_directories(tadah.solvers PUBLIC ${Tadah.LAMMPS_SOURCE_DIR}/ML-TADAH)
  target_link_libraries(tadah.solvers PUBLIC tadah.lammps)
else()
  # Find and link ALL lammps external libraries, this step is necessary for static builds
  file(GLOB_RECURSE LAMMPS_ALL_LIBS "${TADAH_LAMMPS_DIR}/lib/*.a" "${TADAH_LAMMPS_DIR}/lib/*.so")

  # Create a list to store filtered libraries
  set(FILTERED_LAMMPS_LIBS)

  # Iterate over found libraries and filter out ones containing "tadah"
  foreach(lib ${LAMMPS_ALL_LIBS})
    if(NOT lib MATCHES "tadah")
      list(APPEND FILTERED_LAMMPS_LIBS ${lib})
    endif()
  endforeach()

  # Replace original list with filtered list
  set(LAMMPS_ALL_LIBS ${FILTERED_LAMMPS_LIBS})
  # The library is shared in a shared build and static in a static one (the
  # other two are refused above). A shared one is imported as such, so the
  # programs that link it have its directory in their run path and find it
  # without LD_LIBRARY_PATH. Test: tadah_lammps_library_shared.
  if(BUILD_SHARED_LIBS)
    add_library(lammps SHARED IMPORTED GLOBAL)
  else()
    add_library(lammps STATIC IMPORTED GLOBAL)
  endif()
  set_target_properties(lammps PROPERTIES
      IMPORTED_LOCATION ${TADAH_LAMMPS_LIB}
      INTERFACE_INCLUDE_DIRECTORIES ${TADAH_LAMMPS_DIR}/src
    )
  target_include_directories(lammps INTERFACE ${Tadah.LAMMPS_SOURCE_DIR}/ML-TADAH)

  # What a static LAMMPS library calls beyond itself: the libraries of
  # LAMMPS packages, which TADAH_LAMMPS_LIBS names, and those of LAMMPS'
  # JPEG and PNG support, which the build of the library found
  # (cmake/solvers_lammps_library_needs.cmake). A shared LAMMPS library holds
  # the names of the libraries it loads.
  set(_solvers_lammps_needs "")
  if(NOT BUILD_SHARED_LIBS)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/solvers_lammps_library_needs.cmake)
    solvers_lammps_library_needs(_solvers_lammps_needs "${TADAH_LAMMPS_LIB}")
  endif()

  # LAMMPS itself needs the plugin
  target_link_libraries(lammps INTERFACE tadah.lammps dl ${TADAH_LAMMPS_LIBS}
                        ${_solvers_lammps_needs} tadah.lammps)
endif()
target_link_libraries(tadah.solvers
  PUBLIC
    dlib::dlib
    lammps
    tadah.mlip
    tadah.md            # <- new, provides <tadah/md/...> headers
)
tadah_install_run_path(tadah.solvers ${TADAH_LAMMPS_LIB} ${TADAH_LAMMPS_LIBS})

# A shared LAMMPS library loads the libraries of Tadah! that the pair style
# uses, and finds them by its own run path, in the build of LAMMPS that made
# it. The loader takes the first file of a name, and libtadah.solvers comes
# before liblammps in what tadah loads: it names these libraries too, so they
# are those of this build or install, found by its run path. A linker with
# --as-needed (the default of GCC on Ubuntu) would name only those with a
# symbol that libtadah.solvers uses, and it uses none of libtadah.md. Tests:
# tadah_lammps_library_shared, tadah_shared_install_solvers.
if(BUILD_SHARED_LIBS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(tadah.solvers PRIVATE
    "LINKER:--push-state,--no-as-needed"
    $<TARGET_FILE:tadah.md> $<TARGET_FILE:tadah.models>
    $<TARGET_FILE:tadah.core>
    "LINKER:--pop-state")
endif()

# must be last as we redefine TADAH_LAMMPS_LIB
add_compile_definitions(TADAH_LAMMPS_LIB=\"${_lammps_libname}\")

# MPI (TADAH_SOLVERS_MPI, declared above).
if (TADAH_SOLVERS_MPI)
  find_package(MPI REQUIRED COMPONENTS CXX)
  # PUBLIC on tadah.solvers: the `tadah` executable inherits the link and the
  # compile definition transitively -- no Tadah.MLIP CMake change, no
  # binary rename (an MPI-linked tadah still runs standalone).
  target_link_libraries(tadah.solvers PUBLIC MPI::MPI_CXX)
  target_compile_definitions(tadah.solvers PUBLIC TADAH_SOLVERS_MPI)
  # The serial LAMMPS archive contains the MPI STUB symbol DEFINITIONS
  # (src/STUBS/mpi.cpp) -- linking it together with a real libmpi is an
  # ODR/symbol-collision hazard. Require an MPI-flavoured LAMMPS lib. (The
  # library compiled by this build is an MPI one: BUILD_MPI follows
  # TADAH_SOLVERS_MPI. For a library with the CMakeCache.txt of its LAMMPS
  # build beside it, BUILD_MPI there was checked above, and its name does
  # not matter.)
  if (NOT _solvers_lammps_built_here AND NOT _solvers_lammps_fit_checked
      AND NOT _lammps_libname MATCHES "mpi"
      AND NOT TADAH_SOLVERS_MPI_SKIP_LIB_CHECK)
    message(FATAL_ERROR
      "TADAH_SOLVERS_MPI=ON requires an MPI LAMMPS library (got "
      "'${_lammps_libname}'): the serial archive carries MPI stub symbol "
      "definitions that collide with the real MPI library at link time. "
      "TADAH_LAMMPS_LIB names the library of an MPI build of LAMMPS (such as "
      "build_lammps_mpi/liblammps_develop_mpi.a); "
      "-DTADAH_SOLVERS_MPI_SKIP_LIB_CHECK=ON skips the check for a library "
      "whose name lacks the 'mpi' marker.")
  endif()
  message(STATUS "TADAH_SOLVERS_MPI: ANNEAL_PT/ANNEAL_PA replicas distribute over MPI ranks (LAMMPS on MPI_COMM_SELF)")
elseif(NOT _solvers_lammps_built_here)
  # (The library compiled by this build carries its MPI stubs.)
  target_include_directories(tadah.solvers PUBLIC ${TADAH_LAMMPS_DIR}/src/STUBS)
  # target_link_libraries(tadah.solvers PUBLIC ${TADAH_LAMMPS_DIR}/src/STUBS/libmpi_stubs.a)
endif()

tadah_add_tests()

# What the install writes of nested fitting: nothing in a static build
# (the default), whose tadah holds the code of HPO, MD, the LAMMPS library
# and the libraries above. A shared build installs the shared libraries
# that tadah loads at run time (those of HPO and NLopt here, that of MD in
# md/CMakeLists.txt; dlib is static in either), and no header. Test:
# tadah_install_contents.
if(BUILD_SHARED_LIBS)
  install(TARGETS tadah.solvers nlopt LIBRARY DESTINATION lib)
endif()
