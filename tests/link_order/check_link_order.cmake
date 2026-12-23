# SPDX-License-Identifier: LGPL-2.1-or-later
# On the link line of every program of a build that links the static LAMMPS
# library LIBRARY, libcurl follows that library.
#
#   cmake -DBUILD_DIR=<build directory> -DLIBRARY=<liblammps.a>
#         -P check_link_order.cmake
#
# A static LAMMPS library calls libcurl when its package EXTRA-COMMAND or KIM
# is on and its configure step found libcurl. A linker that keeps a shared
# library only for what precedes it (--as-needed, the default of GCC on
# Ubuntu) drops a libcurl that comes before the LAMMPS library, and the link
# stops at "undefined reference to `curl_easy_init'". A program gets that order
# when it names tadah.mlip, which links libcurl, before tadah.solvers.
#
# The programs are those of CMakeFiles/TargetDirectories.txt, where CMake lists
# the directory of every target of the build; a Makefile generator writes the
# link line of a target to link.txt there.
cmake_minimum_required(VERSION 3.20)

get_filename_component(_library "${LIBRARY}" NAME)
file(STRINGS "${BUILD_DIR}/CMakeFiles/TargetDirectories.txt" _directories)
set(_checked "")
set(_wrong "")
foreach(_directory IN LISTS _directories)
  if(NOT EXISTS "${_directory}/link.txt")
    continue()
  endif()
  file(READ "${_directory}/link.txt" _line)
  string(FIND "${_line}" "/${_library}" _position REVERSE)
  if(_position EQUAL -1)
    continue()
  endif()
  get_filename_component(_program "${_directory}" NAME)
  string(REGEX REPLACE "\\.dir$" "" _program "${_program}")
  list(APPEND _checked "${_program}")
  string(SUBSTRING "${_line}" ${_position} -1 _rest)
  if(NOT _rest MATCHES "curl[^/ \n]*([ \n]|$)")
    list(APPEND _wrong "${_program}")
  endif()
endforeach()

list(JOIN _checked ", " _checked_text)
if(NOT _checked)
  message(FATAL_ERROR "No link line in ${BUILD_DIR} holds ${_library}.")
endif()
if(_wrong)
  list(JOIN _wrong ", " _wrong_text)
  message(FATAL_ERROR
    "libcurl does not follow ${_library} on the link line of: ${_wrong_text}. "
    "In a build with nested fitting a program names tadah.solvers, and not "
    "tadah.mlip beside it.")
endif()
message(STATUS "libcurl follows ${_library} on the link line of: ${_checked_text}")
