# SPDX-License-Identifier: LGPL-2.1-or-later
# tadah_info_build: `tadah info` prints the build of the tadah it runs, by
# the values of the CMake configure of that build (tests/CMakeLists.txt
# passes them):
#   TADAH        the program
#   VERSION      TADAH_VERSION_FULL, the version of the blueprint
#   BUILD_TYPE   the configuration ($<CONFIG>; "none" when empty)
#   COMPILER     CMAKE_CXX_COMPILER_ID and CMAKE_CXX_COMPILER_VERSION
#   LAPACK       LAPACK_LIBRARIES, its items joined by '|'
#   OPENMP, SOLVERS, SOLVERS_MPI   TADAH_ENABLE_OPENMP, TADAH_ENABLE_SOLVERS
#                and TADAH_SOLVERS_MPI
#   GIT, SOURCE_DIR   git and the sources: the commit is that of HEAD when
#                the sources are the top of a git work tree, and the line
#                is absent otherwise
#   BINARY_DIR   the build directory, which the output never names
# Each field of the section Build has its line, with the expected value;
# the output names neither directory nor the home directory.
# Before the change: fails (tadah has no command info).
foreach(_v TADAH VERSION COMPILER SOURCE_DIR BINARY_DIR)
  if("${${_v}}" STREQUAL "")
    message(FATAL_ERROR "check_tadah_info.cmake: ${_v} is not set")
  endif()
endforeach()

execute_process(COMMAND "${TADAH}" info
                OUTPUT_VARIABLE _out ERROR_VARIABLE _err RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "tadah info exited with ${_rc}:\n${_out}${_err}")
endif()
message(STATUS "tadah info:\n${_out}")

set(_failures "")
# The value of the line "  <name>: <value>" of the output; "<absent>" when
# the output has no such line.
function(_field name out_var)
  string(REGEX MATCH "\n  ${name}: +([^\n]*)\n" _m "\n${_out}")
  if(_m)
    set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
  else()
    set(${out_var} "<absent>" PARENT_SCOPE)
  endif()
endfunction()
function(_expect name expected)
  _field("${name}" _got)
  if(NOT _got STREQUAL expected)
    set(_failures "${_failures}\n  ${name}: '${_got}', expected '${expected}'"
        PARENT_SCOPE)
  endif()
endfunction()
function(_on_off value out_var)
  if(value)
    set(${out_var} "on" PARENT_SCOPE)
  else()
    set(${out_var} "off" PARENT_SCOPE)
  endif()
endfunction()

_expect("Version" "${VERSION}")

if("${BUILD_TYPE}" STREQUAL "")
  _expect("Build type" "none")
else()
  _expect("Build type" "${BUILD_TYPE}")
endif()

_expect("Compiler" "${COMPILER}")

# MKL when a library file of LAPACK_LIBRARIES is one of MKL, else OpenBLAS
# when one is of OpenBLAS, else the names of the files, without directory.
string(REPLACE "|" ";" _libs "${LAPACK}")
set(_names "")
set(_mkl OFF)
set(_openblas OFF)
foreach(_lib IN LISTS _libs)
  if(_lib MATCHES "^-" OR _lib STREQUAL "")
    continue()
  endif()
  get_filename_component(_name "${_lib}" NAME)
  string(TOLOWER "${_name}" _lower)
  if(_lower MATCHES "mkl")
    set(_mkl ON)
  elseif(_lower MATCHES "openblas")
    set(_openblas ON)
  endif()
  list(APPEND _names "${_name}")
endforeach()
if(_mkl)
  set(_la "MKL")
elseif(_openblas)
  set(_la "OpenBLAS")
elseif(_names)
  list(REMOVE_DUPLICATES _names)
  list(JOIN _names ", " _la)
else()
  set(_la "none")
endif()
_expect("Linear algebra" "${_la}")

_on_off("${OPENMP}" _openmp)
_expect("OpenMP" "${_openmp}")
if(SOLVERS AND SOLVERS_MPI)
  _expect("MPI" "on")
else()
  _expect("MPI" "off")
endif()
_on_off("${SOLVERS}" _nested)
_expect("Nested fitting" "${_nested}")

set(_commit "<absent>")
if(GIT)
  execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" rev-parse --show-toplevel
                  OUTPUT_VARIABLE _top OUTPUT_STRIP_TRAILING_WHITESPACE
                  RESULT_VARIABLE _grc ERROR_QUIET)
  if(_grc EQUAL 0)
    get_filename_component(_top "${_top}" REALPATH)
    get_filename_component(_src "${SOURCE_DIR}" REALPATH)
    if(_top STREQUAL _src)
      execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" rev-parse --short=12 HEAD
                      OUTPUT_VARIABLE _commit OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
  endif()
endif()
_expect("Commit" "${_commit}")

foreach(_dir "${SOURCE_DIR}" "${BINARY_DIR}" "$ENV{HOME}")
  string(LENGTH "${_dir}" _len)
  if(_len GREATER 3)
    string(FIND "${_out}" "${_dir}" _at)
    if(NOT _at EQUAL -1)
      set(_failures "${_failures}\n  the output names the directory ${_dir}")
    endif()
  endif()
endforeach()

foreach(_section "Program\n" "\nBuild\n" "\nKnown bugs\n")
  string(FIND "${_out}" "${_section}" _at)
  if(_at EQUAL -1)
    string(STRIP "${_section}" _name)
    set(_failures "${_failures}\n  no section ${_name}")
  endif()
endforeach()

if(_failures)
  message(FATAL_ERROR "tadah info does not print the build:${_failures}")
endif()
