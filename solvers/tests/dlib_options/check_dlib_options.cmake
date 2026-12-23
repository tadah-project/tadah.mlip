# SPDX-License-Identifier: LGPL-2.1-or-later
# Check that HPO builds dlib with what its optimisers use and nothing that
# depends on the machine: dlib's own defaults switch on a feature for each
# optional library the configure step finds (the graphical interface with
# X11, image formats, its own BLAS and LAPACK search, CUDA, FFMPEG, SQLite),
# link that library, and print advice to install the ones not found.
#
# The build that runs this check configures HPO once more, in WORK_DIR,
# without tests: PRESET is the initial cache solvers_write_scratch_preset()
# writes (scratch_preset/scratch_preset.cmake: the cache of that
# build, the source directory of each dependency,
# FETCHCONTENT_FULLY_DISCONNECTED, so nothing is downloaded), without the
# options of dlib that the check reads, as a fresh build has none. PROBE
# (dlib_probe.cmake) is given as CMAKE_PROJECT_INCLUDE and writes what the
# target dlib links. The check reads the cache, that file and the output
# of the configure step, and checks that
#   - the configure step succeeds and has the target dlib::dlib;
#   - the cache has DLIB_NO_GUI_SUPPORT ON and every other option below
#     OFF;
#   - dlib links nothing (LINK_LIBRARIES, INTERFACE_LINK_LIBRARIES) but
#     the thread library, which Tadah! uses as well;
#   - no line of the output tells the user to install a package.
#
#   cmake -DSOLVERS_DIR=<HPO source> -DPRESET=<initial cache> -DGENERATOR=<CMake generator>
#         -DPROBE=<dlib_probe.cmake> -DWORK_DIR=<scratch>
#         -P check_dlib_options.cmake
cmake_minimum_required(VERSION 3.20)

foreach(v SOLVERS_DIR PRESET GENERATOR PROBE WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR "check_dlib_options.cmake: -D${v}=... is required")
  endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
set(build "${WORK_DIR}/build")

# The options of dlib v19.24.6 (dlib/CMakeLists.txt) that look for a
# library and switch a feature on where it is found.
set(want_on DLIB_NO_GUI_SUPPORT)
set(want_off
  DLIB_PNG_SUPPORT DLIB_JPEG_SUPPORT DLIB_GIF_SUPPORT DLIB_WEBP_SUPPORT
  DLIB_JXL_SUPPORT DLIB_USE_BLAS DLIB_USE_LAPACK DLIB_USE_MKL_FFT
  DLIB_USE_CUDA DLIB_USE_FFMPEG DLIB_LINK_WITH_SQLITE3)

# The initial cache: PRESET without these options, which it holds as the
# configure of that build left them, so dlib's configure starts afresh.
set(eq "=")
while(PRESET MATCHES "\\]${eq}\\]")
  string(APPEND eq "=")
endwhile()
set(text "include([${eq}[${PRESET}]${eq}])\n")
foreach(name IN LISTS want_on want_off)
  string(APPEND text "unset(${name} CACHE)\n")
endforeach()
file(WRITE "${WORK_DIR}/initial_cache.cmake" "${text}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" -S "${SOLVERS_DIR}" -B "${build}" -G "${GENERATOR}"
          -C "${WORK_DIR}/initial_cache.cmake"
          "-DCMAKE_PROJECT_INCLUDE=${PROBE}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "HPO did not configure (exit ${rc}):\n${out}")
endif()
if(NOT EXISTS "${build}/dlib_probe.cmake")
  message(FATAL_ERROR "the configure step did not write "
                      "${build}/dlib_probe.cmake (${PROBE})")
endif()
include("${build}/dlib_probe.cmake")
if(DLIB_TARGET STREQUAL "")
  message(FATAL_ERROR "the configuration has no target dlib::dlib")
endif()

set(nfail 0)
macro(fail)
  string(CONCAT what ${ARGV})
  message(NOTICE "FAIL: ${what}")
  math(EXPR nfail "${nfail} + 1")
endmacro()

file(STRINGS "${build}/CMakeCache.txt" entries REGEX "^DLIB_[A-Z0-9_]+:[A-Z]+=")
foreach(name IN LISTS want_on want_off)
  set(found FALSE)
  foreach(entry IN LISTS entries)
    if(entry MATCHES "^${name}:[A-Z]+=(.*)$")
      set(found TRUE)
      set(value "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  if(NOT found)
    fail("the cache has no ${name}")
  elseif(name IN_LIST want_on AND NOT value)
    fail("the cache has ${name}=${value}, not ON")
  elseif(name IN_LIST want_off AND value)
    fail("the cache has ${name}=${value}, not OFF")
  endif()
endforeach()

set(extra "")
foreach(item IN LISTS DLIB_LINK_LIBRARIES DLIB_INTERFACE_LINK_LIBRARIES)
  if(item MATCHES "^\\$<LINK_ONLY:(.*)>$")
    set(item "${CMAKE_MATCH_1}")
  endif()
  if(item STREQUAL "" OR item STREQUAL "Threads::Threads"
     OR item IN_LIST DLIB_THREAD_LIBS)
    continue()
  endif()
  list(APPEND extra "${item}")
endforeach()
if(extra)
  list(REMOVE_DUPLICATES extra)
  string(REPLACE ";" "\n  " shown "${extra}")
  fail("${DLIB_TARGET} links what only dlib asks for:\n  ${shown}")
endif()

string(REGEX MATCHALL
  "[^\n]*(apt-get|apt|dnf|yum|zypper|pacman|brew|port) +install[^\n]*"
  advice "${out}")
if(advice)
  string(REPLACE ";" "\n" shown "${advice}")
  fail("the configure step tells the user to install a package:\n${shown}")
endif()

if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) failed")
endif()
message(STATUS "dlib (${DLIB_TARGET}) links: '${DLIB_LINK_LIBRARIES}'; "
               "its interface: '${DLIB_INTERFACE_LINK_LIBRARIES}'")
