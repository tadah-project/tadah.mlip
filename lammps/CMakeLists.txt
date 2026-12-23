# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.20)

project(Tadah.LAMMPS LANGUAGES CXX)

option(TADAH_ENABLE_ASAN "Enable AddressSanitizer (-fsanitize=address -fno-omit-frame-pointer)" OFF)
option(TADAH_LAMMPS_QUIET "Reduce configure output when used as a dependency" OFF)

function(tadah_lammps_status)
  if(NOT TADAH_LAMMPS_QUIET)
    message(STATUS "${ARGV}")
  endif()
endfunction()

# True when this project is the top-level build (standalone)
set(TADAH_LAMMPS_STANDALONE OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(TADAH_LAMMPS_STANDALONE ON)
endif()

# 0. Guard against in-source builds
if(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
  message(FATAL_ERROR
    "In-source builds are not allowed.\n"
    "The build directory must differ from the source directory (for example: cmake -S . -B build).")
endif()

# 1. Global settings
if(TADAH_LAMMPS_STANDALONE AND NOT DEFINED CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(BUILD_SHARED_LIBS)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# 2. Bring in the shared compile/link options
# >>> build support (the same block in every build file of the repository
#     but for the path and the name)
# The build support is the directory cmake at the root of this repository;
# the file read here adds it to the build (tadah::compile_options, the
# tadah_* functions).
get_filename_component(_tadah_here "${CMAKE_CURRENT_LIST_DIR}" REALPATH)
if(NOT EXISTS "${_tadah_here}/../cmake/TadahRepository.cmake")
  message(FATAL_ERROR
    "The module Tadah.LAMMPS is built from inside the Tadah! repository, which holds "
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

# 3. The module this one builds on: the directory of its name in this
# repository.
tadah_add_module(Tadah.MD md)

# Single-source-of-truth version (from CORE's blueprint TOML). Read after
# the Tadah modules this one builds on are added, so that CORE's blueprint
# is found; then re-state project().
tadah_read_version_from_blueprint(TADAH_VERSION)
project(Tadah.LAMMPS VERSION ${TADAH_VERSION} LANGUAGES CXX)
tadah_lammps_status("Tadah.LAMMPS version: ${TADAH_VERSION_FULL}")

add_library(tadah.lammps STATIC src/lammps_tadah.cpp src/molecular_pair.cpp
  src/dimer_model.cpp src/dimer_fused_model.cpp src/radial_table.cpp
  src/d2_tabulated.cpp src/dm_tabulated.cpp)
target_include_directories(tadah.lammps
  PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(tadah.lammps PUBLIC tadah::compile_options tadah.core tadah.models tadah.md)

if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah.lammps PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah.lammps PUBLIC -fsanitize=address)
endif()

if (NOT TADAH_BUILD_DOCS_ONLY)
  find_package(LAPACK)
  target_link_libraries (tadah.lammps PUBLIC ${LAPACK_LIBRARIES})
endif()

# TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH: the compile options of
# every Tadah! target (tadah::compile_options,
# cmake/TadahCompileOptions.cmake).

tadah_add_tests()

# The commands of this build, when it is a build of its own: inside the
# configure of Tadah! or of LAMMPS they are not the commands of that build.
if(TADAH_LAMMPS_STANDALONE)
  tadah_lammps_status("===================================================================")
  tadah_lammps_status("                                                                   ")
  tadah_lammps_status("${PROJECT_NAME} is now configured and ready for compilation.       ")
  tadah_lammps_status("                                                                   ")
  tadah_lammps_status("--------------+----------------------------------------------------")
  tadah_lammps_status("Command       |   Description                                      ")
  tadah_lammps_status("--------------+----------------------------------------------------")
  tadah_lammps_status("              |                                                    ")
  tadah_lammps_status("make          |   Compile                                          ")
  tadah_lammps_status("              |                                                    ")
  tadah_lammps_status("make test     |   Run testing framework                            ")
  tadah_lammps_status("              |                                                    ")
  tadah_lammps_status("===================================================================")
endif()
