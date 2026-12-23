# SPDX-License-Identifier: LGPL-2.1-or-later
# Check the configure line of a build that leaves out NLopt's Luksan
# solvers (LGPL-2.1-or-later) and links LAPACK and BLAS other than Intel's
# MKL: -DNLOPT_LUKSAN=OFF with -DBLA_VENDOR=OpenBLAS or
# -DBLA_VENDOR=Generic (the reference LAPACK and BLAS).
#
# The build that runs this check configures HPO once more for each of the
# two vendors, in WORK_DIR/<vendor>, without tests: PRESET is the initial
# cache solvers_write_scratch_preset() writes (scratch_preset/
# scratch_preset.cmake: the cache of that build, the source directory of
# each dependency, FETCHCONTENT_FULLY_DISCONNECTED, so nothing is
# downloaded), with NLOPT_LUKSAN OFF and BLA_VENDOR the vendor. PROBE
# (luksan_probe.cmake) is given as CMAKE_PROJECT_INCLUDE and writes what
# NLopt and the Tadah! targets hold. For each vendor whose libraries the
# machine has, the check reads the cache, that file and the output of the
# configure step, and checks that
#   - the configure step succeeds, with NLOPT_LUKSAN OFF in the cache;
#   - the target nlopt compiles no source of src/algs/luksan and has no
#     definition NLOPT_LUKSAN, and tadah.solvers is compiled with
#     TADAH_NLOPT_LUKSAN=0 (with which tadah hpo refuses the
#     optimisers that run a Luksan solver: test_without_luksan.cpp);
#   - the output says that the build is without the Luksan solvers;
#   - no library the Tadah! targets link is MKL, by the file a link
#     resolves to (on Debian and Ubuntu libblas.so and liblapack.so are
#     links that another package can point at MKL), and one is the vendor's:
#     a file of OpenBLAS, or libblas or liblapack for Generic.
# A vendor whose libraries the machine lacks stops the configure step with
# the message of CMake's FindBLAS or FindLAPACK ("Could NOT find ..."): the
# check says so and passes for it. It fails when neither vendor
# configures.
#
#   cmake -DSOLVERS_DIR=<HPO source> -DPRESET=<initial cache>
#         -DGENERATOR=<CMake generator> -DPROBE=<luksan_probe.cmake>
#         -DWORK_DIR=<scratch> -P check_configure_without_luksan.cmake
cmake_minimum_required(VERSION 3.20)

foreach(v SOLVERS_DIR PRESET GENERATOR PROBE WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR
      "check_configure_without_luksan.cmake: -D${v}=... is required")
  endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")

set(nfail 0)
macro(fail)
  string(CONCAT what ${ARGV})
  message(NOTICE "FAIL: ${what}")
  math(EXPR nfail "${nfail} + 1")
endmacro()

set(eq "=")
while(PRESET MATCHES "\\]${eq}\\]")
  string(APPEND eq "=")
endwhile()

set(configured "")
foreach(vendor OpenBLAS Generic)
  set(build "${WORK_DIR}/${vendor}/build")
  file(WRITE "${WORK_DIR}/${vendor}/initial_cache.cmake"
    "include([${eq}[${PRESET}]${eq}])\n"
    "set(NLOPT_LUKSAN OFF CACHE BOOL \"\" FORCE)\n"
    "set(BLA_VENDOR ${vendor} CACHE STRING \"\" FORCE)\n")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${SOLVERS_DIR}" -B "${build}" -G "${GENERATOR}"
            -C "${WORK_DIR}/${vendor}/initial_cache.cmake"
            "-DCMAKE_PROJECT_INCLUDE=${PROBE}"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    if(out MATCHES "Could NOT find (BLAS|LAPACK)")
      message(STATUS "BLA_VENDOR=${vendor}: this machine has no such LAPACK "
                     "and BLAS, and the configure step stops on it: "
                     "\"Could NOT find ${CMAKE_MATCH_1}\"")
      continue()
    endif()
    fail("BLA_VENDOR=${vendor}: HPO did not configure (exit ${rc}):\n${out}")
    continue()
  endif()
  list(APPEND configured ${vendor})
  if(NOT EXISTS "${build}/luksan_probe.cmake")
    fail("BLA_VENDOR=${vendor}: the configure step did not write "
         "${build}/luksan_probe.cmake (${PROBE})")
    continue()
  endif()
  include("${build}/luksan_probe.cmake")

  file(STRINGS "${build}/CMakeCache.txt" entry REGEX "^NLOPT_LUKSAN:BOOL=")
  if(NOT entry STREQUAL "NLOPT_LUKSAN:BOOL=OFF")
    fail("BLA_VENDOR=${vendor}: the cache has '${entry}', not "
         "NLOPT_LUKSAN:BOOL=OFF")
  endif()
  if(PROBE_NLOPT_TARGET STREQUAL "")
    fail("BLA_VENDOR=${vendor}: the configuration has no target nlopt")
  endif()
  foreach(source IN LISTS PROBE_NLOPT_SOURCES)
    if(source MATCHES "(^|/)luksan/")
      fail("BLA_VENDOR=${vendor}: nlopt compiles ${source}")
    endif()
  endforeach()
  if("NLOPT_LUKSAN" IN_LIST PROBE_NLOPT_DEFINITIONS)
    fail("BLA_VENDOR=${vendor}: nlopt is compiled with NLOPT_LUKSAN")
  endif()
  if(NOT "TADAH_NLOPT_LUKSAN=0" IN_LIST PROBE_SOLVERS_DEFINITIONS)
    fail("BLA_VENDOR=${vendor}: tadah.solvers is compiled with "
         "'${PROBE_SOLVERS_DEFINITIONS}', without TADAH_NLOPT_LUKSAN=0")
  endif()
  if(NOT out MATCHES "NLopt: without its Luksan solvers \\(NLOPT_LUKSAN=OFF\\)")
    fail("BLA_VENDOR=${vendor}: the output does not say that NLopt is "
         "without its Luksan solvers")
  endif()

  set(files "")
  foreach(item IN LISTS PROBE_LINKED)
    if(item MATCHES "^\\$<LINK_ONLY:(.*)>$")
      set(item "${CMAKE_MATCH_1}")
    endif()
    if(IS_ABSOLUTE "${item}" AND EXISTS "${item}")
      list(APPEND files "${item}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES files)
  set(of_vendor FALSE)
  foreach(file IN LISTS files)
    file(REAL_PATH "${file}" real)
    get_filename_component(name "${file}" NAME)
    string(TOLOWER "${real}" lower)
    if(lower MATCHES "mkl")
      fail("BLA_VENDOR=${vendor}: the Tadah! targets link MKL: ${file}"
           " (${real})")
    endif()
    if(vendor STREQUAL "OpenBLAS" AND lower MATCHES "openblas")
      set(of_vendor TRUE)
    elseif(vendor STREQUAL "Generic" AND name MATCHES "^lib(blas|lapack)\\.")
      set(of_vendor TRUE)
    endif()
  endforeach()
  if(NOT of_vendor)
    string(REPLACE ";" "\n  " shown "${files}")
    fail("BLA_VENDOR=${vendor}: no library the Tadah! targets link is of "
         "that vendor:\n  ${shown}")
  endif()
  message(STATUS "BLA_VENDOR=${vendor}, NLOPT_LUKSAN=OFF: links "
                 "'${files}'")
endforeach()

if(configured STREQUAL "")
  fail("neither BLA_VENDOR=OpenBLAS nor BLA_VENDOR=Generic configures")
endif()
if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) failed")
endif()
