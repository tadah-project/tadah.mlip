# SPDX-License-Identifier: LGPL-2.1-or-later
# solvers_write_scratch_preset(<file>): writes the initial cache (-C) with
# which a test configures HPO once more, in a scratch directory and without
# tests (solvers_dlib_options, dlib_options/check_dlib_options.cmake), called in
# the configure step of the build that runs it. A configure from it sees
# what this one has seen so far:
#   - every cache entry that is not INTERNAL or STATIC, with its value and
#     type (an entry given without a type, such as -DCMAKE_PREFIX_PATH=...,
#     as STRING): the user's hints and options (CMAKE_PREFIX_PATH,
#     CMAKE_TOOLCHAIN_FILE, BLA_VENDOR, ...), the compilers and build tool,
#     and what this configure found (LAPACK, curl, ... libraries), but not an
#     entry that names a path in this build tree (FETCHCONTENT_BASE_DIR,
#     the package files a fetched dependency writes into its build
#     directory), which belongs to this configuration: the scratch
#     configure makes its own;
#   - the source directory of every dependency, given as
#     FETCHCONTENT_SOURCE_DIR_<NAME> (a cache entry, as above, kept even in
#     this build tree; a source tree of TADAH_SOURCES_DIR is one, set by
#     tadah_declare_source(), cmake/TadahSources.cmake) or populated under
#     FETCHCONTENT_BASE_DIR (<name>-src), so with
#     FETCHCONTENT_FULLY_DISCONNECTED nothing is downloaded; TADAH_SOURCES_DIR
#     itself is not written, so the LAMMPS sources are named as below alone;
#   - the LAMMPS sources: TADAH_LAMMPS_DIR, or, when it names none, the
#     LAMMPS release this configure downloaded (the global property
#     TADAH_LAMMPS_SOURCES, set by solvers/CMakeLists.txt), as TADAH_LAMMPS_DIR;
#   - FETCHCONTENT_FULLY_DISCONNECTED ON and BUILD_TESTING OFF, whatever
#     this build has.
# The environment is that of the process that runs the scratch configure.
# Checked by check_scratch_preset.cmake (solvers_scratch_preset).
include(FetchContent)

# <out>: <text> as a bracket argument that no "]=*]" inside it closes.
function(_solvers_bracket out text)
  set(eq "=")
  while(text MATCHES "\\]${eq}\\]")
    string(APPEND eq "=")
  endwhile()
  set(${out} "[${eq}[${text}]${eq}]" PARENT_SCOPE)
endfunction()

function(solvers_write_scratch_preset file)
  set(overrides FETCHCONTENT_FULLY_DISCONNECTED BUILD_TESTING TADAH_SOURCES_DIR)
  string(CONCAT text
    "# Written by solvers_write_scratch_preset() (HPO/tests/scratch_preset/scratch_preset.cmake)\n"
    "# for a scratch configure of HPO, from the cache of the build that runs it.\n")
  set(given_sources "")
  get_cmake_property(entries CACHE_VARIABLES)
  list(SORT entries)
  foreach(name IN LISTS entries)
    get_property(type CACHE "${name}" PROPERTY TYPE)
    if(type STREQUAL "INTERNAL" OR type STREQUAL "STATIC" OR name IN_LIST overrides)
      continue()
    endif()
    get_property(value CACHE "${name}" PROPERTY VALUE)
    if(name MATCHES "^FETCHCONTENT_SOURCE_DIR_")
      if(value STREQUAL "")
        continue()
      endif()
      list(APPEND given_sources "${name}")
    else()
      string(FIND "${value}" "${CMAKE_BINARY_DIR}/" in_tree)
      if(in_tree GREATER_EQUAL 0 OR value STREQUAL CMAKE_BINARY_DIR)
        continue()
      endif()
    endif()
    if(type STREQUAL "UNINITIALIZED")
      set(type STRING)
    endif()
    _solvers_bracket(qname "${name}")
    _solvers_bracket(qvalue "${value}")
    string(APPEND text "set(${qname} ${qvalue} CACHE ${type} \"\")\n")
  endforeach()

  if(NOT "${FETCHCONTENT_BASE_DIR}" STREQUAL "")
    file(GLOB populated LIST_DIRECTORIES true "${FETCHCONTENT_BASE_DIR}/*-src")
    list(SORT populated)
    foreach(dir IN LISTS populated)
      if(NOT IS_DIRECTORY "${dir}")
        continue()
      endif()
      get_filename_component(dep "${dir}" NAME)
      string(REGEX REPLACE "-src$" "" dep "${dep}")
      string(TOUPPER "${dep}" dep)
      if("FETCHCONTENT_SOURCE_DIR_${dep}" IN_LIST given_sources)
        continue()
      endif()
      # The Tadah modules and their build support are the repository's
      # directories; a copy fetched into an older build tree is not one of
      # them.
      if(dep MATCHES "^TADAH[._]")
        continue()
      endif()
      _solvers_bracket(qdir "${dir}")
      string(APPEND text
        "set(FETCHCONTENT_SOURCE_DIR_${dep} ${qdir} CACHE PATH \"\")\n")
    endforeach()
  endif()

  # The LAMMPS sources that this configure downloaded, when TADAH_LAMMPS_DIR
  # names none (solvers/cmake/solvers_lammps_sources.cmake): named as
  # TADAH_LAMMPS_DIR, kept even in this build tree, as the dependencies are.
  get_property(lammps_sources GLOBAL PROPERTY TADAH_LAMMPS_SOURCES)
  if("${TADAH_LAMMPS_DIR}" STREQUAL "" AND NOT "${lammps_sources}" STREQUAL "")
    _solvers_bracket(qdir "${lammps_sources}")
    string(APPEND text "set(TADAH_LAMMPS_DIR ${qdir} CACHE PATH \"\" FORCE)\n")
  endif()

  string(APPEND text
    "set(FETCHCONTENT_FULLY_DISCONNECTED ON CACHE BOOL \"\" FORCE)\n"
    "set(BUILD_TESTING OFF CACHE BOOL \"\" FORCE)\n")
  file(WRITE "${file}" "${text}")
endfunction()
