# SPDX-License-Identifier: LGPL-2.1-or-later
# Checks that a build configured without CMAKE_BUILD_TYPE gets the build
# type that its configure step prints.
#
#   cmake -DREPOSITORY=<root of the repository> -DPRESET=<initial cache>
#         -DGENERATOR=<single-config CMake generator> -DWORK_DIR=<scratch>
#         -P check_default_build_type.cmake
#
# The repository is configured, not built, in a new build directory, with
# PRESET as its initial cache less CMAKE_BUILD_TYPE (the compilers, hints
# and dependency sources of the build that runs the check; nothing is
# downloaded), without Nested Fitting and with the compile commands
# written. Then:
#   - the configure step succeeds and prints the build type once, as
#     "CMAKE_BUILD_TYPE not set; using <type>", and <type> is Release;
#   - the cache holds CMAKE_BUILD_TYPE:STRING=<type>;
#   - every compile command of a source of the repository (outside
#     external/) holds the flags of that type, CMAKE_CXX_FLAGS_<TYPE> of
#     the cache.
cmake_minimum_required(VERSION 3.20)

foreach(v REPOSITORY PRESET GENERATOR WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR
      "check_default_build_type.cmake: -D${v}=... is required")
  endif()
endforeach()

get_filename_component(REPOSITORY "${REPOSITORY}" REALPATH)
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(nfail 0)
macro(fail)
  string(CONCAT what ${ARGV})
  message(NOTICE "FAIL: ${what}")
  math(EXPR nfail "${nfail} + 1")
endmacro()

# The initial cache of the build that runs the check, without its build type.
file(WRITE "${WORK_DIR}/preset.cmake"
  "include(\"${PRESET}\")\nunset(CMAKE_BUILD_TYPE CACHE)\n")

set(build "${WORK_DIR}/build")
execute_process(
  COMMAND "${CMAKE_COMMAND}" -S "${REPOSITORY}" -B "${build}"
          -G "${GENERATOR}" -C "${WORK_DIR}/preset.cmake"
          -DTADAH_ENABLE_SOLVERS=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the repository did not configure without "
                      "CMAKE_BUILD_TYPE (exit ${rc}):\n${out}")
endif()

# ---- the build type printed ----------------------------------------------
# (';' read as ',': a ';' in a match would split the list of matches)
string(REPLACE ";" "," flat "${out}")
string(REGEX MATCHALL "CMAKE_BUILD_TYPE not set[^\r\n]*" printed "${flat}")
list(LENGTH printed nprinted)
if(NOT nprinted EQUAL 1)
  message(FATAL_ERROR "the configure step printed the build type "
                      "${nprinted} times, expected once:\n${out}")
endif()
if(NOT printed MATCHES "^CMAKE_BUILD_TYPE not set, using ([A-Za-z]+)$")
  message(FATAL_ERROR "unexpected message '${printed}', expected "
                      "'CMAKE_BUILD_TYPE not set; using <type>'")
endif()
set(type "${CMAKE_MATCH_1}")
if(NOT type STREQUAL "Release")
  fail("the configure step printed the build type '${type}', expected "
       "Release, the default the installation page names")
endif()

# ---- the cache -------------------------------------------------------------
string(TOUPPER "${type}" utype)
file(STRINGS "${build}/CMakeCache.txt" cached
     REGEX "^CMAKE_BUILD_TYPE:")
if(NOT cached STREQUAL "CMAKE_BUILD_TYPE:STRING=${type}")
  fail("the cache holds '${cached}', expected "
       "'CMAKE_BUILD_TYPE:STRING=${type}', the build type printed")
endif()
file(STRINGS "${build}/CMakeCache.txt" flags
     REGEX "^CMAKE_CXX_FLAGS_${utype}:")
string(REGEX REPLACE "^[^=]*=" "" flags "${flags}")
string(STRIP "${flags}" flags)
if(flags STREQUAL "")
  message(FATAL_ERROR "the cache holds no CMAKE_CXX_FLAGS_${utype} to "
                      "compare the compile commands with")
endif()

# ---- the compile commands --------------------------------------------------
file(READ "${build}/compile_commands.json" commands)
string(JSON ncommands LENGTH "${commands}")
set(nchecked 0)
set(nwrong 0)
if(ncommands GREATER 0)
  math(EXPR last "${ncommands} - 1")
  foreach(i RANGE ${last})
    string(JSON source GET "${commands}" ${i} file)
    string(FIND "${source}" "${REPOSITORY}/" in_repository)
    if(NOT in_repository EQUAL 0 OR source MATCHES "/external/")
      continue()
    endif()
    string(JSON command GET "${commands}" ${i} command)
    math(EXPR nchecked "${nchecked} + 1")
    string(FIND " ${command} " " ${flags} " at)
    if(at LESS 0)
      math(EXPR nwrong "${nwrong} + 1")
      if(nwrong LESS_EQUAL 3)
        fail("the compile command of ${source} does not hold the flags of "
             "${type} ('${flags}'):\n  ${command}")
      endif()
    endif()
  endforeach()
endif()
if(nchecked EQUAL 0)
  fail("compile_commands.json names no source of the repository")
elseif(nwrong GREATER 3)
  math(EXPR nmore "${nwrong} - 3")
  fail("... and ${nmore} more compile command(s) without them")
endif()

if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) failed")
endif()
message(STATUS "configured without CMAKE_BUILD_TYPE: printed ${type}, "
               "the cache holds it and ${nchecked} compile commands hold "
               "'${flags}'")
