# SPDX-License-Identifier: LGPL-2.1-or-later
# tadah.models_ream_goldens_native_link (CMakeLists.txt here): compile and
# link TARGET, whose flags hold -march=native, on the machine that runs the
# test, then run its DM_REAM goldens. The program and its objects are removed
# first: the build tool compares times only, and would keep those compiled
# for another processor (a build tree copied from another machine). A program
# that this run did not compile is thus never run, also when the build fails.
#
#   cmake -DBUILD_DIR=<build> -DCONFIG=<configuration> -DTARGET=<target>
#         -DOBJECTS=<its object files> -DEXE=<its program>
#         -P run_ream_native_link.cmake
cmake_minimum_required(VERSION 3.20)

foreach(v BUILD_DIR TARGET OBJECTS EXE)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR "run_ream_native_link.cmake: -D${v}=... is required")
  endif()
endforeach()

file(REMOVE ${OBJECTS} "${EXE}")
foreach(f IN LISTS OBJECTS ITEMS "${EXE}")
  if(EXISTS "${f}")
    message(FATAL_ERROR "run_ream_native_link.cmake: ${f} was not removed")
  endif()
endforeach()

# ccache may also stand in for the compiler itself, which the target's
# empty CXX_COMPILER_LAUNCHER does not prevent.
set(ENV{CCACHE_DISABLE} 1)
set(config_args "")
if(NOT "${CONFIG}" STREQUAL "")
  set(config_args --config "${CONFIG}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target "${TARGET}"
          ${config_args} --parallel 2
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "${TARGET} does not build with -march=native "
                      "(cmake --build, exit ${rc})")
endif()

execute_process(COMMAND "${EXE}" "[ream][rhoform][goldens]" --warn NoTests
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "${EXE} [ream][rhoform][goldens]: exit ${rc}, "
                      "expected 0")
endif()
