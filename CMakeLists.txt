# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.20)

include(${CMAKE_SOURCE_DIR}/cmake/functions.cmake)

set(TADAH "Tadah!")
# Initial project() call; VERSION is set below once CORE is added.
project(${TADAH} LANGUAGES CXX)

# 0. Guard against in-source builds
if(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
  message(FATAL_ERROR
    "In-source builds are not allowed.\n"
    "The build directory must differ from the source directory (for example: cmake -S . -B build).")
endif()

# The install prefix is ~/.local unless the configure line names one
# (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT: the first configure of a
# build directory without -DCMAKE_INSTALL_PREFIX). The configure and the
# install each warn when its bin is not on PATH (cmake/install_path.cmake).
# Test: tadah_default_build_configure.
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  if("$ENV{HOME}" STREQUAL "")
    message(FATAL_ERROR
      "The install prefix is ~/.local unless the configure line names "
      "another, and HOME is not set: -DCMAKE_INSTALL_PREFIX=<directory> "
      "names the prefix.")
  endif()
  set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/.local" CACHE PATH
      "Install prefix (~/.local unless the configure line names another)" FORCE)
endif()

# 1. Global settings
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Shared vs static libraries
option(BUILD_SHARED_LIBS "Build using shared libraries" OFF)
option(TADAH_ENABLE_SOLVERS
  "Nested fitting (STRATEGY NFP of a FITMODE block of tadah train): the build compiles a LAMMPS library and the solver libraries for it; OFF builds tadah without nested fitting"
  ON)
option(TADAH_ENABLE_OPENMP
  "OpenMP threads in tadah and its libraries; OFF for a compiler without OpenMP"
  ON)
option(TADAH_ENABLE_ASAN "Enable AddressSanitizer (-fsanitize=address -fno-omit-frame-pointer)" OFF)
option(TADAH_BUILD_DOCS_ONLY
  "Configure for the documentation alone (the docs target): no nested fitting, no OpenMP and no checks for required libraries"
  OFF)
# TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH: declared with the compile
# options of every Tadah! target (cmake/TadahCompileOptions.cmake).

# The documentation host configures with TADAH_BUILD_DOCS_ONLY and builds the
# docs target alone: nothing is compiled, so nothing of nested fitting (no
# LAMMPS, no solver library) is downloaded or added, and no OpenMP is
# looked for, whatever the cache holds. Test: tadah_default_build_docs_only.
if(TADAH_BUILD_DOCS_ONLY)
  message(STATUS "TADAH_BUILD_DOCS_ONLY: a configure for the documentation "
                 "alone, without nested fitting and OpenMP")
  set(TADAH_ENABLE_SOLVERS OFF)
  set(TADAH_ENABLE_OPENMP OFF)
endif()

# OpenMP is on by default: a compiler without it stops the configure here,
# before any dependency is added, with the option that builds without it.
# Test: tadah_default_build_no_openmp.
if(TADAH_ENABLE_OPENMP)
  find_package(OpenMP COMPONENTS CXX)
  if(NOT OpenMP_CXX_FOUND)
    message(FATAL_ERROR
      "The C++ compiler ${CMAKE_CXX_COMPILER} (${CMAKE_CXX_COMPILER_ID} "
      "${CMAKE_CXX_COMPILER_VERSION}) has no OpenMP, with which Tadah! "
      "runs its threads (TADAH_ENABLE_OPENMP is ON by default). "
      "-DTADAH_ENABLE_OPENMP=OFF builds Tadah! without OpenMP threads.")
  endif()
endif()

# TADAH_LAMMPS_DIR and TADAH_LAMMPS_LIB: declared by HPO (solvers/CMakeLists.txt).
set(TADAH_LAMMPS_LIBS "" CACHE STRING
  "NFP: Extra link libraries for static LAMMPS linking (CMake list, e.g. -lz;-lzstd)")

# 2. Bring in the shared compile/link options
# >>> build support (the same block in every build file of the repository
#     but for the path and the name)
# The build support is the directory cmake at the root of this repository;
# the file read here adds it to the build (tadah::compile_options, the
# tadah_* functions).
get_filename_component(_tadah_here "${CMAKE_CURRENT_LIST_DIR}" REALPATH)
if(NOT EXISTS "${_tadah_here}/cmake/TadahRepository.cmake")
  message(FATAL_ERROR
    "Tadah! is built from inside the Tadah! repository, which holds "
    "its build support in '${_tadah_here}/cmake': TadahRepository.cmake is "
    "not there. A copy of this directory alone cannot be built.")
endif()
include("${_tadah_here}/cmake/TadahRepository.cmake")
unset(_tadah_here)
# <<< build support

# Declare the BUILD_TESTING switch (default OFF) before any sub-module
# is added, so this top-level value propagates to every consumed
# Tadah module. See cmake/TadahTesting.cmake.
tadah_declare_testing()

# 3. The modules, each the directory of its name in this repository:
# Tadah.SOLVERS adds Tadah.MLIP, Tadah.MD and Tadah!LAMMPS.
if(TADAH_ENABLE_SOLVERS)
  add_compile_definitions(TADAH_ENABLE_SOLVERS)
  tadah_add_module(Tadah.SOLVERS solvers)
else()
  tadah_message("Adding the ${PROJECT_NAME} modules...")
  tadah_add_module(Tadah.MLIP mlip)
endif()

# Set the project version from the blueprint TOML (single source of truth).
# CORE has been added above, so its blueprint is available at
# ${Tadah.CORE_SOURCE_DIR}/blueprint/blueprint_tadah.toml.
tadah_read_version_from_blueprint(TADAH_VERSION)
project(${TADAH} VERSION ${TADAH_VERSION} LANGUAGES CXX)
tadah_message(STATUS "VERSION: ${TADAH_VERSION_FULL}")


file(GLOB TADAH_SRC_FILES src/*.cpp)
# mallinfo_shim.cpp is built separately, without link-time optimisation
# (further below); keep it out of the main source list.
list(REMOVE_ITEM TADAH_SRC_FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/mallinfo_shim.cpp")
# info.cpp is the library tadah_info (tadah info, below).
list(REMOVE_ITEM TADAH_SRC_FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/info.cpp")
add_executable (tadah ${TADAH_SRC_FILES})
target_include_directories(tadah
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    PRIVATE ${PROJECT_SOURCE_DIR}/external/CLI11/include
  )

if(TADAH_ENABLE_SOLVERS)
  target_link_libraries(tadah PUBLIC tadah::compile_options tadah.solvers)
  tadah_install_run_path(tadah ${TADAH_LAMMPS_LIB} ${TADAH_LAMMPS_LIBS})
else()
  target_link_libraries(tadah PUBLIC tadah::compile_options tadah.mlip)
endif()

if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah PUBLIC -fsanitize=address)
endif()

#########################################################################
# Neutralise LAMMPS' per-run mallinfo2() memory-report heap-walk.
#
# LAMMPS Output::memory_usage() calls mallinfo2() at every run/minimize setup
# to build a memory report that pc_lammps discards (LAMMPS is created with
# -screen none -log none). mallinfo2() is an O(heap) walk under the global
# malloc lock; under the shared worker-pool fan-out (many LAMMPS instances in
# one large process heap) it dominates wall-clock and serialises the pool.
#
# src/mallinfo_shim.cpp defines mallinfo2(), and the older mallinfo(), in tadah
# itself; they return a zeroed struct, and LAMMPS finds them before those of
# the C library. This keeps the stock LAMMPS source unpatched (no fork to
# maintain), needs nothing installed on deployment machines, and travels inside
# the binary. It covers static and shared builds (BUILD_SHARED_LIBS), with and
# without link-time optimisation, with any glibc: before 2.33 LAMMPS calls
# mallinfo(). With another C library LAMMPS calls neither, and the file defines
# nothing. Test: tadah_mallinfo_shared, tadah_mallinfo_static.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # An object library: its object is always linked into tadah, before any
  # library. IPO/LTO is off, so that the object holds the two functions as
  # ordinary symbols, which no whole-program analysis can drop or rename.
  add_library(tadah_mallinfo_shim OBJECT src/mallinfo_shim.cpp)
  set_target_properties(tadah_mallinfo_shim PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
  target_link_libraries(tadah_mallinfo_shim PRIVATE tadah::compile_options)
  target_link_libraries(tadah PRIVATE tadah_mallinfo_shim)
endif()
#########################################################################

#########################################################################
tadah_message(STATUS "Build with Nested Fitting Procedure support is ${TADAH_ENABLE_SOLVERS}")
#########################################################################

#########################################################################
if(TADAH_ENABLE_OPENMP)
  find_package(OpenMP REQUIRED)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(tadah PUBLIC OpenMP::OpenMP_CXX)
    add_compile_definitions(TADAH_ENABLE_OPENMP)
  endif()
endif()
tadah_message(STATUS "Build with OpenMP is ${TADAH_ENABLE_OPENMP}")
#########################################################################

#########################################################################

if (NOT TADAH_BUILD_DOCS_ONLY)
  find_package(LAPACK REQUIRED)
  target_link_libraries (tadah PUBLIC ${LAPACK_LIBRARIES})
endif()

#########################################################################
# tadah info: the build of the program, in headers of the build directory
# that src/info.cpp alone includes (no cost at run time, and no other source
# recompiles when they change). generated/tadah_build_info.h, written here:
# the compiler and the linear-algebra library (MKL or OpenBLAS by the files
# of LAPACK_LIBRARIES, else the names of those files: no directory).
# generated/tadah_build_commit.h, written at every build by
# cmake/build_commit.cmake: the commit of the sources, when they are a git
# checkout. The build type is the configuration ($<CONFIG>); OpenMP, MPI and
# nested fitting are the definitions the source is compiled with
# (TADAH_ENABLE_OPENMP, TADAH_SOLVERS_MPI, TADAH_ENABLE_SOLVERS), as every
# source of the program is. The library tadah_info holds src/info.cpp, for
# tadah and test_tadah; the programs without nested fitting
# (tests/without_nfp) compile it themselves. Test: tadah_info_build.
set(_tbi_compiler "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
set(_tbi_linear_algebra "")
set(_tbi_names "")
foreach(_lib IN LISTS LAPACK_LIBRARIES)
  if(_lib MATCHES "^-")
    continue()
  endif()
  get_filename_component(_name "${_lib}" NAME)
  string(TOLOWER "${_name}" _lower)
  if(_lower MATCHES "mkl")
    set(_tbi_linear_algebra "MKL")
    break()
  elseif(_lower MATCHES "openblas")
    set(_tbi_linear_algebra "OpenBLAS")
  endif()
  list(APPEND _tbi_names "${_name}")
endforeach()
if(_tbi_linear_algebra STREQUAL "")
  list(REMOVE_DUPLICATES _tbi_names)
  list(JOIN _tbi_names ", " _tbi_linear_algebra)
endif()
if(_tbi_linear_algebra STREQUAL "")
  set(_tbi_linear_algebra "none")
endif()
configure_file(src/tadah_build_info.h.in
               ${CMAKE_BINARY_DIR}/generated/tadah_build_info.h @ONLY)
find_package(Git QUIET)
add_custom_target(tadah_build_commit
  COMMAND ${CMAKE_COMMAND} "-DGIT=${GIT_EXECUTABLE}"
          -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
          -DOUT=${CMAKE_BINARY_DIR}/generated/tadah_build_commit.h
          -P ${CMAKE_SOURCE_DIR}/cmake/build_commit.cmake
  BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/tadah_build_commit.h
  VERBATIM)
add_library(tadah_info STATIC src/info.cpp)
target_include_directories(tadah_info
  PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  PRIVATE ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(tadah_info PRIVATE TADAH_BUILD_TYPE="$<CONFIG>")
if(TADAH_ENABLE_SOLVERS)
  target_link_libraries(tadah_info PUBLIC tadah::compile_options tadah.solvers)
else()
  target_link_libraries(tadah_info PUBLIC tadah::compile_options tadah.mlip)
endif()
add_dependencies(tadah_info tadah_build_commit)
target_link_libraries(tadah PRIVATE tadah_info)

# What the install writes: tadah, the libraries of core, models and mlip
# with their headers, and the headers of toml11, which those of core
# include (the modules' own install rules); nothing else of other software
# and nothing of nested fitting. In share/doc/tadah: LICENSE and the
# notices of the parts of other software that this build compiles into
# them (cmake/third_party_notices.cmake), written by this configure step
# once every module is added. Tests: tadah_install_contents and
# tadah_third_party_notices.
install(TARGETS tadah
        RUNTIME DESTINATION bin
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib)
include(${CMAKE_SOURCE_DIR}/cmake/third_party_notices.cmake)
tadah_write_notices("${CMAKE_BINARY_DIR}/THIRD-PARTY-NOTICES.txt")
install(FILES LICENSE "${CMAKE_BINARY_DIR}/THIRD-PARTY-NOTICES.txt"
        DESTINATION share/doc/tadah)

tadah_add_tests()


find_package(Doxygen)
# INPUT: the include/ directories of the configured modules (HPO with NFP).
include(${CMAKE_SOURCE_DIR}/cmake/doxygen_input.cmake)
tadah_doxygen_input(TADAH_DOXYGEN_INPUT)
configure_file(${CMAKE_SOURCE_DIR}/docs/Doxyfile.in ${CMAKE_BINARY_DIR}/docs/Doxyfile @ONLY)
# Without Doxygen the target says so and fails. Test:
# tadah_default_build_no_doxygen.
if(DOXYGEN_FOUND)
  add_custom_target(docs
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/docs
      COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_BINARY_DIR}/docs/Doxyfile
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
      COMMENT "Generating API documentation with Doxygen"
  )
else()
  add_custom_target(docs
      COMMAND ${CMAKE_COMMAND} -E echo
        "The target docs needs Doxygen, which was not found when this build was configured."
      COMMAND ${CMAKE_COMMAND} -E echo
        "Once Doxygen is installed, the configure step must run again."
      COMMAND ${CMAKE_COMMAND} -E false
      VERBATIM
  )
endif()

# The closing table: the commands of the Installation page, with this
# build directory as seen from the source directory, where the page runs
# them. Test: tadah_default_build_configure.
file(RELATIVE_PATH _tadah_build "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
message(STATUS "===================================================================")
message(STATUS "")
message(STATUS "${PROJECT_NAME} is configured. The commands below run in")
message(STATUS "${CMAKE_SOURCE_DIR}:")
message(STATUS "")
message(STATUS "  cmake --build ${_tadah_build} --parallel")
message(STATUS "      compiles tadah")
message(STATUS "  cmake --install ${_tadah_build}")
message(STATUS "      installs tadah into ${CMAKE_INSTALL_PREFIX}/bin, and the")
message(STATUS "      libraries and headers of core, models and mlip into")
message(STATUS "      ${CMAKE_INSTALL_PREFIX}/lib and ${CMAKE_INSTALL_PREFIX}/include")
message(STATUS "  cmake --install ${_tadah_build} --prefix <directory>")
message(STATUS "      installs into another directory")
message(STATUS "  ctest --test-dir ${_tadah_build}")
message(STATUS "      runs the tests (a build configured with -DBUILD_TESTING=ON)")
if(DOXYGEN_FOUND)
  message(STATUS "  cmake --build ${_tadah_build} --target docs")
  message(STATUS "      generates the API documentation with Doxygen")
else()
  message(STATUS "  The target docs needs Doxygen, which was not found. Once Doxygen is")
  message(STATUS "      installed, the configure step must run again.")
endif()
message(STATUS "")
message(STATUS "--------------------- OPTIONAL FEATURES ---------------------------")
message(STATUS "")

message(STATUS "  * Nested fitting (STRATEGY NFP of a FITMODE block of tadah train):")
message(STATUS "    TADAH_ENABLE_SOLVERS = ${TADAH_ENABLE_SOLVERS}")
if(TADAH_ENABLE_SOLVERS)
  message(STATUS "    LAMMPS sources:")
  if(TADAH_LAMMPS_DIR)
    message(STATUS "      -DTADAH_LAMMPS_DIR=${TADAH_LAMMPS_DIR}")
  else()
    get_property(_lammps_sources GLOBAL PROPERTY TADAH_LAMMPS_SOURCES)
    if(TADAH_SOURCES_DIR)
      message(STATUS "      the LAMMPS release that the build files name, in")
    else()
      message(STATUS "      the LAMMPS release that the build files name, downloaded to")
    endif()
    message(STATUS "      ${_lammps_sources}")
    message(STATUS "    Other LAMMPS sources are compiled in its place with:")
    message(STATUS "      -DTADAH_LAMMPS_DIR=/path/to/lammps")
  endif()
  if(TADAH_LAMMPS_LIB)
    message(STATUS "    LAMMPS library, built with the pair style tadah:")
    message(STATUS "      -DTADAH_LAMMPS_LIB=${TADAH_LAMMPS_LIB}")
    if(NOT TADAH_LAMMPS_LIBS)
      message(STATUS "      OPTIONAL: TADAH_LAMMPS_LIBS")
      message(STATUS "        Libraries to be linked with TADAH_LAMMPS_LIB.")
      message(STATUS "        This may be required for static LAMMPS builds (e.g. -lz).")
      message(STATUS "        Example: -DTADAH_LAMMPS_LIBS=\"-lz\"")
    else()
      message(STATUS "      -DTADAH_LAMMPS_LIBS=${TADAH_LAMMPS_LIBS}")
    endif()
  else()
    message(STATUS "    LAMMPS library: compiled by this build from these sources,")
    message(STATUS "      with the pair style tadah.")
    message(STATUS "    A LAMMPS library built with the pair style is linked instead with:")
    message(STATUS "      -DTADAH_LAMMPS_LIB=/path/to/liblammps.a")
  endif()

  message(STATUS "    A build without nested fitting:")
  message(STATUS "      cmake -S . -B ${_tadah_build} -DTADAH_ENABLE_SOLVERS=OFF")
else()
  message(STATUS "    A build with nested fitting:")
  message(STATUS "      cmake -S . -B ${_tadah_build} -DTADAH_ENABLE_SOLVERS=ON")
endif()

message(STATUS "")
message(STATUS "  * OpenMP Support:")
message(STATUS "    TADAH_ENABLE_OPENMP = ${TADAH_ENABLE_OPENMP}")
message(STATUS "")
message(STATUS "  * MPI (the replicas of TADAH:ANNEAL_PT and TADAH:ANNEAL_PA over ranks):")
if(TADAH_ENABLE_SOLVERS)
  message(STATUS "    TADAH_SOLVERS_MPI = ${TADAH_SOLVERS_MPI}")
else()
  message(STATUS "    TADAH_SOLVERS_MPI: needs TADAH_ENABLE_SOLVERS=ON")
endif()
message(STATUS "")
message(STATUS "  * -march=native (Tadah!, and the LAMMPS library built here):")
message(STATUS "    TADAH_MARCH_NATIVE = ${TADAH_MARCH_NATIVE}")
message(STATUS "")
message(STATUS "  * -ffast-math -fno-finite-math-only (what -march=native reaches):")
message(STATUS "    TADAH_ENABLE_FAST_MATH = ${TADAH_ENABLE_FAST_MATH}")
message(STATUS "")
message(STATUS "  * AddressSanitizer:")
message(STATUS "    TADAH_ENABLE_ASAN = ${TADAH_ENABLE_ASAN}")
message(STATUS "")
message(STATUS "  * Build with Tests:")
message(STATUS "    BUILD_TESTING = ${BUILD_TESTING}")
message(STATUS "")

message(STATUS "===================================================================")

# The install prefix's bin on PATH: one warning at the end of the
# configure, and one at the end of the install (whose --prefix may name
# another directory). Tests: tadah_default_build_configure and
# tadah_install_contents.
include(${CMAKE_SOURCE_DIR}/cmake/install_path.cmake)
tadah_warn_bin_not_on_path("${CMAKE_INSTALL_PREFIX}")
install(CODE "include(\"${CMAKE_SOURCE_DIR}/cmake/install_path.cmake\")
tadah_warn_bin_not_on_path(\"\${CMAKE_INSTALL_PREFIX}\")")
