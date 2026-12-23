# SPDX-License-Identifier: LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.20)
# Initial project() call; VERSION is set below after the version reader
# of the build support is available (single-source-of-truth: blueprint TOML).
project(Tadah.CORE LANGUAGES CXX)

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
    "The module CORE is built from inside the Tadah! repository, which holds "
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

# Read version from CORE's local blueprint and re-state project() with VERSION.
tadah_read_version_from_blueprint(TADAH_VERSION
  BLUEPRINT_FILE ${PROJECT_SOURCE_DIR}/blueprint/blueprint_tadah.toml)
project(Tadah.CORE VERSION ${TADAH_VERSION} LANGUAGES CXX)
message(STATUS "Tadah.CORE version: ${TADAH_VERSION_FULL}")

option(TADAH_ENABLE_ASAN "Enable AddressSanitizer (-fsanitize=address -fno-omit-frame-pointer)" OFF)

#4. Generate blueprint files
# The blueprint is embedded verbatim (it also carries the version printed by
# `tadah --version`), so editing it must re-run the configure step.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${PROJECT_SOURCE_DIR}/blueprint/blueprint_tadah.toml)
file(READ ${PROJECT_SOURCE_DIR}/blueprint/blueprint_tadah.toml
     BLUEPRINT_CONTENT)

configure_file(
  ${PROJECT_SOURCE_DIR}/blueprint/embed/blueprint_tadah.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/blueprint_tadah.hpp
  @ONLY)

configure_file(
  ${PROJECT_SOURCE_DIR}/blueprint/embed/blueprint_tadah.cpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/blueprint_tadah.cpp
  @ONLY)

# 5. External dependencies
# toml11, whose headers those of CORE include (blueprint_parser.h): the
# install runs none of its rules (tadah_add_external_directory); the
# install rules below write its headers alone.
# Its CMakeLists.txt asks for CMake 3.5 (cmake_minimum_required), for which
# CMake 3.31 and later print a deprecation warning at every configure. CMake
# 4.0 and later take for it the policies of CMake 3.10
# (CMAKE_POLICY_VERSION_MINIMUM, set here for this directory alone, unless
# the configure was given one), and print none (CMake 3.31 has no such
# variable, and still prints it); none of the policies of CMake 3.6 to 3.10
# changes what it does (a header-only target, built nowhere). Test:
# tadah_default_build_configure.
if(NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
  tadah_add_external_directory(${CMAKE_CURRENT_SOURCE_DIR}/external/toml11
                               ${CMAKE_CURRENT_BINARY_DIR}/external/toml11 toml11)
  unset(CMAKE_POLICY_VERSION_MINIMUM)
else()
  tadah_add_external_directory(${CMAKE_CURRENT_SOURCE_DIR}/external/toml11
                               ${CMAKE_CURRENT_BINARY_DIR}/external/toml11 toml11)
endif()

# 6. Library target
file(GLOB CORE_SRC CONFIGURE_DEPENDS "src/*.cpp")
add_library(tadah.core 
    ${CORE_SRC}
    )
target_sources(tadah.core PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated/blueprint_tadah.cpp)

find_package(LAPACK)
target_link_libraries(tadah.core
  PUBLIC 
    tadah::compile_options
    ${LAPACK_LIBRARIES}
    toml11::toml11
)
target_include_directories(tadah.core
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated)

if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah.core PUBLIC -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah.core PUBLIC -fsanitize=address)
endif()

if(TADAH_ENABLE_OPENMP)
  find_package(OpenMP REQUIRED)
  target_link_libraries(tadah.core PRIVATE OpenMP::OpenMP_CXX)
endif()

# 7. Tests
tadah_add_tests()

# 8. Installation rules: the library, its headers and those of toml11,
# which they include. Test: tadah_install_contents.
install(TARGETS tadah.core
  RUNTIME DESTINATION bin
  LIBRARY DESTINATION lib
  ARCHIVE DESTINATION lib)

install(DIRECTORY include/ DESTINATION include)

install(FILES external/toml11/toml.hpp DESTINATION include)
install(DIRECTORY external/toml11/toml/ DESTINATION include/toml
        FILES_MATCHING PATTERN "*.hpp")
