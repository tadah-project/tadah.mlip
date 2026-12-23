# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.20)
project(Tadah.MD)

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
    "The module MD is built from inside the Tadah! repository, which holds "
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

option(TADAH_ENABLE_ASAN "Enable AddressSanitizer (-fsanitize=address -fno-omit-frame-pointer)" OFF)

# 3. The module this one builds on: the directory of its name in this
# repository.
tadah_add_module(Tadah.MODELS models)

# Single-source-of-truth version (from CORE's blueprint TOML). Read after
# the Tadah modules this one builds on are added, so that CORE's blueprint
# is found; then re-state project().
tadah_read_version_from_blueprint(TADAH_VERSION)
project(Tadah.MD VERSION ${TADAH_VERSION} LANGUAGES CXX)
message(STATUS "Tadah.MD version: ${TADAH_VERSION_FULL}")

file(GLOB MD_SRC CONFIGURE_DEPENDS "src/*.cpp")
add_library(tadah.md ${MD_SRC})
target_link_libraries(tadah.md PUBLIC tadah::compile_options tadah.models)
target_include_directories(tadah.md
  PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah.md PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah.md PUBLIC -fsanitize=address)
endif()

if(TADAH_ENABLE_OPENMP)
  find_package(OpenMP REQUIRED)
  target_link_libraries(tadah.md PUBLIC OpenMP::OpenMP_CXX)
endif()

tadah_add_tests()

# The install writes nothing of MD in a static build, whose tadah or LAMMPS
# library holds its code. A shared build, of Tadah! or of LAMMPS with the pair
# style, installs the shared library, which tadah and liblammps load at run
# time. No build installs its headers. Tests: tadah_install_contents,
# tadah_shared_install_paths, tadah_shared_install_solvers.
if(BUILD_SHARED_LIBS)
  install(TARGETS tadah.md LIBRARY DESTINATION lib)
endif()
