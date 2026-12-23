# SPDX-License-Identifier: LGPL-2.1-or-later
# ====================================================================
#  The notices of the code of other software that Tadah! distributes
#
#  The table below has one entry for each part of other software that a
#  build may compile: each directory under a directory named external
#  of this repository, and each source that a build fetches (the names
#  of cmake/TadahSources.cmake). An entry gives the part's name, its
#  licence (an SPDX expression), where it is (FROM), when a build compiles
#  it into what the install writes (WHEN), whether the LAMMPS package
#  holds it (PACKAGE), a note, and the licence files of its sources
#  (FILES), whose texts the notices reproduce.
#
#  tadah_write_notices(<file>), called by the build file at the root of
#  the repository once every module is added, writes the notices of the
#  parts that the build compiles; the install puts them, as
#  THIRD-PARTY-NOTICES.txt, into share/doc/tadah beside LICENSE, the
#  licence of Tadah!. The command
#
#    cmake -P cmake/third_party_notices.cmake
#
#  writes the notices of the parts that the LAMMPS package holds into
#  export/package/THIRD-PARTY-NOTICES.txt, which export/manifest takes in;
#  -DOUT=<file> writes them into another file.
#
#  external/CLI11/LICENSE and solvers/external/moodycamel/LICENSE hold the
#  licence text at the top of the header of each.
#
#  Tests: tadah_third_party_notices (tests/notices/check_notices.py) and
#  tadah_install_contents (tests/default_build/check_default_build.py).
# ====================================================================
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/TadahSources.cmake")

# tadah_notice(<name> <licence> FROM <from> WHEN <condition>...
#              [PACKAGE] [NOTE <line>...] [FILES <file>...]): one entry.
#   FROM    a directory of this repository, or a name of the table of
#           cmake/TadahSources.cmake (the source tree the build fetched,
#           or the one the configure line names in its place);
#   WHEN    ALWAYS, NEVER (no build file compiles it), or variables that
#           are all true when the build compiles it, each one with NOT
#           before it false;
#   NOTE    lines printed under the entry (with no semicolon, which
#           would split the line in two);
#   FILES   paths in the directory or source tree of FROM: the whole
#           file, or, as <path>|<first>|<last>, its lines from the first
#           that holds the text <first> to the next that holds <last>
#           (the notice of a part of other software in a file).
# For a source of the table that is the release the table names, the
# notices add its version to <name> and give its address.
function(tadah_notice name licence)
  cmake_parse_arguments(PARSE_ARGV 2 arg "PACKAGE" "FROM" "WHEN;NOTE;FILES")
  if(arg_UNPARSED_ARGUMENTS OR "${arg_FROM}" STREQUAL "" OR NOT arg_WHEN)
    message(FATAL_ERROR
      "tadah_notice(${name}): an entry is <name> <licence> FROM <from> "
      "WHEN <condition>... [PACKAGE] [NOTE <line>...] [FILES <file>...].")
  endif()
  get_property(n GLOBAL PROPERTY TADAH_NOTICE_COUNT)
  if("${n}" STREQUAL "")
    set(n 0)
  endif()
  math(EXPR n "${n} + 1")
  set_property(GLOBAL PROPERTY TADAH_NOTICE_COUNT ${n})
  set_property(GLOBAL PROPERTY TADAH_NOTICE_${n}_NAME "${name}")
  set_property(GLOBAL PROPERTY TADAH_NOTICE_${n}_LICENCE "${licence}")
  foreach(field FROM WHEN PACKAGE NOTE FILES)
    set_property(GLOBAL PROPERTY TADAH_NOTICE_${n}_${field} "${arg_${field}}")
  endforeach()
endfunction()

# --------------------------------------------------------------------
# The parts compiled into tadah and the libraries of core, models and
# mlip, in every build.
tadah_notice("toml11 3.8.1" MIT
  FROM core/external/toml11  WHEN ALWAYS  PACKAGE
  FILES LICENSE)
tadah_notice("CLI11 2.5.0" BSD-3-Clause
  FROM external/CLI11  WHEN ALWAYS
  FILES LICENSE)
tadah_notice("Boost 1.86, a subset" BSL-1.0
  FROM mlip/external/boost  WHEN ALWAYS
  FILES libs/iostreams/LICENSE)
tadah_notice("RapidXml 1.13" "BSL-1.0 OR MIT"
  FROM mlip/external/RapidXml  WHEN ALWAYS
  FILES license.txt)
tadah_notice("Gemmi" MPL-2.0
  FROM gemmi  WHEN ALWAYS
  NOTE "Its headers hold PEGTL (MIT, the second text below) and fast_float"
       "(Apache-2.0, MIT or BSL-1.0, as the header fast_float.h states, whose"
       "notice of the MIT licence is the third text)."
  FILES LICENSE.txt include/gemmi/third_party/tao/LICENSE
        "include/gemmi/third_party/fast_float.h|fast_float by Daniel Lemire|DEALINGS IN THE SOFTWARE.")
tadah_notice("nlohmann/json" MIT
  FROM json  WHEN ALWAYS
  NOTE "Its headers hold code of others, whose notices follow its licence."
       "The code of Abseil (Apache-2.0) is compiled only by a compiler without"
       "C++14, which Tadah! does not take."
  FILES LICENSE.MIT
        "include/nlohmann/detail/conversions/to_chars.hpp|SPDX-FileCopyrightText: 2009 Florian Loitsch|SPDX-License-Identifier: MIT"
        "include/nlohmann/detail/conversions/to_chars.hpp|The code is distributed under the MIT license|The code is distributed under the MIT license"
        "include/nlohmann/detail/output/serializer.hpp|SPDX-FileCopyrightText: 2008-2009 Bj|SPDX-License-Identifier: MIT"
        "include/nlohmann/detail/output/serializer.hpp|2008-2009 Bjoern Hoehrmann <bjoern|2008-2009 Bjoern Hoehrmann <bjoern"
        "include/nlohmann/thirdparty/hedley/hedley.hpp|SPDX-FileCopyrightText: 2013-2023 Niels Lohmann|Created by Evan Nemerson"
        "include/nlohmann/detail/meta/cpp_future.hpp|SPDX-FileCopyrightText: 2018 The Abseil Authors|SPDX-License-Identifier: MIT"
        "include/nlohmann/detail/meta/cpp_future.hpp|The following code is taken from|licensed under the Apache License 2.0.")

# The parts compiled into tadah in a build with nested fitting (and into
# the shared libraries of solvers and NLopt in a shared build). A shared build
# links a shared LAMMPS library that it does not compile or install.
tadah_notice("moodycamel::ConcurrentQueue" "BSD-2-Clause OR BSL-1.0"
  FROM solvers/external/moodycamel  WHEN TADAH_ENABLE_SOLVERS
  NOTE "The header concurrentqueue.h states the two licences. The semaphore"
       "of lightweightsemaphore.h is Jeff Preshing's, under the zlib licence."
  FILES LICENSE)
tadah_notice("ASA 30.53, Adaptive Simulated Annealing" BSD-3-Clause
  FROM solvers/external/asa  WHEN TADAH_ENABLE_SOLVERS
  NOTE "It is compiled with the changes that TADAH-PATCHES.md, beside it,"
       "lists."
  FILES ASA-LICENSE)
tadah_notice("dlib" "BSL-1.0 AND BSD-3-Clause"
  FROM dlib  WHEN TADAH_ENABLE_SOLVERS
  NOTE "Its header dlib/fft/kiss_fft.h holds KISS FFT, whose notice is the"
       "second text below. It names its licence, BSD-3-Clause, by its SPDX"
       "identifier, and the sources of dlib hold no text of that licence."
  FILES LICENSE.txt
        "dlib/fft/kiss_fft.h|Mark Borgerding. All rights reserved.|See COPYING file for more information.")
tadah_notice("NLopt" "MIT AND BSD-3-Clause"
  FROM nlopt  WHEN TADAH_ENABLE_SOLVERS
  NOTE "The texts below are those of NLopt and of the algorithms it holds,"
       "each under the licence its text states: SLSQP (src/algs/slsqp) and"
       "the random number generator (src/util/mt19937ar.c) BSD-3-Clause,"
       "PRAXIS (src/algs/praxis) public domain in its Fortran original and"
       "MIT in its C version, the others MIT. Its Luksan solvers have an"
       "entry of their own."
  FILES COPYING
        src/algs/ags/COPYRIGHT src/algs/bobyqa/COPYRIGHT
        src/algs/cobyla/COPYRIGHT src/algs/direct/COPYING
        src/algs/esch/COPYRIGHT src/algs/newuoa/COPYRIGHT
        src/algs/slsqp/COPYRIGHT src/algs/stogo/COPYRIGHT
        "src/algs/praxis/README|The original Fortran code was written by|and is clearer legally)."
        "src/util/mt19937ar.c|A C-program for MT19937|OF THE POSSIBILITY OF SUCH DAMAGE.")
tadah_notice("The Luksan solvers of NLopt" LGPL-2.1-or-later
  FROM nlopt  WHEN TADAH_ENABLE_SOLVERS NLOPT_LUKSAN
  NOTE "Used by permission. The text of the GNU Lesser General Public"
       "License, version 2.1, is LICENSE, beside this file."
  FILES src/algs/luksan/COPYRIGHT)
tadah_notice("LAMMPS" GPL-2.0-only
  FROM lammps  WHEN TADAH_ENABLE_SOLVERS NOT BUILD_SHARED_LIBS
  NOTE "The LAMMPS library in tadah holds the pair style tadah"
       "(lammps/ML-TADAH in the sources of Tadah!), which holds LAMMPS code"
       "and is under the licence of LAMMPS. Files of the LAMMPS sources that"
       "hold code of other software state its terms, as do the files of each"
       "LAMMPS package that the library holds. Below: the README of LAMMPS,"
       "which states its copyright, its licence, and the notices of the code"
       "of others in the files of LAMMPS that every LAMMPS library holds: fmt"
       "(src/fmt) and libcerf (src/math_special.cpp), MIT. Its copy of"
       "nlohmann/json (src/nlohmann) has the notices of the entry of"
       "nlohmann/json."
  FILES README LICENSE src/fmt/LICENSE
        "src/math_special.cpp|/* Library libcerf:|https://jugit.fz-juelich.de/mlz/libcerf")

# Directories that no build file compiles.
tadah_notice("Boost 1.86, a copy that no build file reads" BSL-1.0
  FROM external/boost  WHEN NEVER)
tadah_notice("Boost 1.86, a copy that no build file reads" BSL-1.0
  FROM core/external/boost  WHEN NEVER)
tadah_notice("cmrc" MIT
  FROM core/external/cmrc-master  WHEN NEVER)

# --------------------------------------------------------------------
# tadah__notice_tree(<from> <tree-var> <release-var>): the source tree of
# the source <from> of cmake/TadahSources.cmake that the configure step
# took, and whether it is the release the table names (fetched, or taken
# from TADAH_SOURCES_DIR, and checked) rather than a tree the configure
# line names.
function(tadah__notice_tree from tree_var release_var)
  string(TOUPPER "${from}" upper)
  if(from STREQUAL "lammps")
    get_property(tree GLOBAL PROPERTY TADAH_LAMMPS_SOURCES)
    if("${TADAH_LAMMPS_DIR}" STREQUAL "")
      set(release TRUE)
    else()
      set(release FALSE)
    endif()
  else()
    include(FetchContent)
    FetchContent_GetProperties(${from})
    set(tree "${${from}_SOURCE_DIR}")
    set(given "$CACHE{FETCHCONTENT_SOURCE_DIR_${upper}}")
    if("${given}" STREQUAL ""
       OR "${given}" STREQUAL "$CACHE{TADAH_SOURCE_TREE_${upper}}")
      set(release TRUE)
    else()
      set(release FALSE)
    endif()
  endif()
  set(${tree_var} "${tree}" PARENT_SCOPE)
  set(${release_var} ${release} PARENT_SCOPE)
endfunction()

# tadah__notice_lines(<text> <first> <last> <out>): the lines of <text>
# from the first that holds <first> to the next (that one or a later one)
# that holds <last>, or "" when there are none.
function(tadah__notice_lines text first last out)
  set(${out} "" PARENT_SCOPE)
  string(FIND "${text}" "${first}" at)
  if(at EQUAL -1)
    return()
  endif()
  string(SUBSTRING "${text}" 0 ${at} before)
  string(FIND "${before}" "\n" start REVERSE)
  math(EXPR start "${start} + 1")
  string(SUBSTRING "${text}" ${at} -1 rest)
  string(FIND "${rest}" "${last}" end)
  if(end EQUAL -1)
    return()
  endif()
  string(LENGTH "${last}" n)
  math(EXPR end "${at} + ${end} + ${n}")
  string(SUBSTRING "${text}" ${end} -1 tail)
  string(FIND "${tail}" "\n" stop)
  if(stop EQUAL -1)
    string(LENGTH "${tail}" stop)
  endif()
  math(EXPR length "${end} + ${stop} - ${start}")
  string(SUBSTRING "${text}" ${start} ${length} lines)
  set(${out} "${lines}" PARENT_SCOPE)
endfunction()

# tadah_write_notices(<file> [PACKAGE]): writes <file>, the notices of
# the parts that this build compiles into what the install writes (each
# entry whose WHEN holds), or, with PACKAGE, of the parts that the LAMMPS
# package holds. Each licence text is given without the blank lines and
# spaces at its ends, and with LF line ends. A part whose sources or
# licence text are not there stops the configure step.
function(tadah_write_notices file)
  set(package FALSE)
  if(ARGC GREATER 1 AND "${ARGV1}" STREQUAL "PACKAGE")
    set(package TRUE)
  endif()
  get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.."
                         REALPATH)
  get_property(sources GLOBAL PROPERTY TADAH_SOURCES)
  get_property(count GLOBAL PROPERTY TADAH_NOTICE_COUNT)
  set(rule "======================================================================")

  if(package)
    string(CONCAT out
      "Third-party notices of the LAMMPS package of Tadah!\n\n"
      "The package holds the pair style tadah and the parts of Tadah! it is\n"
      "built from (LICENSE, LICENSE.GPL-2.0), and the parts of other software\n"
      "listed below, which a LAMMPS library built with the package holds as\n"
      "well. Each part is given with its licence, its sources and the texts\n"
      "of the licence files of its sources.\n")
    set(here "in this package")
  else()
    string(CONCAT out
      "Third-party notices of Tadah!\n\n"
      "tadah and the libraries installed with it are built from the sources\n"
      "of Tadah! (https://github.com/tadah-project/tadah.mlip), under the GNU\n"
      "Lesser General Public License, version 2.1 or later (LICENSE, beside\n"
      "this file), and from the parts of other software listed below, which\n"
      "this build compiled into them. Each part is given with its licence,\n"
      "its sources and the texts of the licence files of its sources.\n"
      "Libraries that the build links and does not compile, such as LAPACK,\n"
      "libcurl, the OpenMP runtime and a shared LAMMPS library, come with\n"
      "their own terms and are not listed.\n")
    set(here "in the sources of Tadah!")
  endif()
  string(APPEND out "\nThe parts:\n\n")
  set(body "")

  foreach(i RANGE 1 ${count})
    foreach(field NAME LICENCE FROM WHEN PACKAGE NOTE FILES)
      get_property(${field} GLOBAL PROPERTY TADAH_NOTICE_${i}_${field})
    endforeach()
    if(package)
      if(NOT PACKAGE)
        continue()
      endif()
    else()
      set(compiled TRUE)
      set(negate FALSE)
      foreach(condition IN LISTS WHEN)
        if(condition STREQUAL "NOT")
          set(negate TRUE)
          continue()
        endif()
        if(condition STREQUAL "NEVER")
          set(holds FALSE)
        elseif(condition STREQUAL "ALWAYS" OR ${condition})
          set(holds TRUE)
        else()
          set(holds FALSE)
        endif()
        if(negate)
          if(holds)
            set(holds FALSE)
          else()
            set(holds TRUE)
          endif()
          set(negate FALSE)
        endif()
        if(NOT holds)
          set(compiled FALSE)
        endif()
      endforeach()
      if(NOT compiled)
        continue()
      endif()
    endif()

    list(FIND sources "${FROM}" fetched)
    if(fetched EQUAL -1)
      set(tree "${root}/${FROM}")
      set(where "${FROM}, ${here}")
    elseif(package)
      message(FATAL_ERROR
        "The LAMMPS package holds files of this repository alone, and the "
        "entry ${NAME} of ${CMAKE_CURRENT_FUNCTION_LIST_FILE} is PACKAGE "
        "and the source ${FROM} of cmake/TadahSources.cmake.")
    else()
      tadah__notice_tree(${FROM} tree release)
      tadah_source_get(${FROM} version url sha256)
      if(release)
        string(APPEND NAME " ${version}")
        set(where "the release ${version}, ${url}")
      else()
        set(where "${tree}, which the configure line names")
      endif()
    endif()
    if("${tree}" STREQUAL "" OR NOT IS_DIRECTORY "${tree}")
      message(FATAL_ERROR
        "The notices of the install name ${NAME}, which this build compiles "
        "(${CMAKE_CURRENT_FUNCTION_LIST_FILE}), and its sources ('${tree}') "
        "are not there.")
    endif()

    string(APPEND out "  - ${NAME}: ${LICENCE}\n")
    string(APPEND body "\n${rule}\n${NAME}\nLicence: ${LICENCE}\n"
                       "Sources: ${where}\n")
    if(NOTE)
      string(APPEND body "\n")
      foreach(line IN LISTS NOTE)
        string(APPEND body "${line}\n")
      endforeach()
    endif()
    foreach(item IN LISTS FILES)
      string(REPLACE "|" ";" parts "${item}")
      list(GET parts 0 name)
      if(NOT EXISTS "${tree}/${name}")
        message(FATAL_ERROR
          "The notices of the install reproduce the licence file ${name} of "
          "${NAME} (${CMAKE_CURRENT_FUNCTION_LIST_FILE}), and its sources "
          "${tree} do not hold it.")
      endif()
      file(READ "${tree}/${name}" text)
      string(REPLACE "\r\n" "\n" text "${text}")
      set(label "${name}")
      list(LENGTH parts n)
      if(n EQUAL 3)
        list(GET parts 1 first)
        list(GET parts 2 last)
        tadah__notice_lines("${text}" "${first}" "${last}" text)
        if("${text}" STREQUAL "")
          message(FATAL_ERROR
            "The notices of the install reproduce the lines of ${name} of "
            "${NAME} from the one that holds '${first}' to the next that "
            "holds '${last}' (${CMAKE_CURRENT_FUNCTION_LIST_FILE}), and "
            "${tree}/${name} holds no such lines.")
        endif()
        set(label "${name}, the lines of its notice")
      endif()
      string(STRIP "${text}" text)
      string(APPEND body "\n--- ${label}\n\n${text}\n")
    endforeach()
  endforeach()

  file(WRITE "${file}" "${out}${body}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE)
  get_filename_component(_tadah_script "${CMAKE_SCRIPT_MODE_FILE}" REALPATH)
  get_filename_component(_tadah_here "${CMAKE_CURRENT_LIST_FILE}" REALPATH)
  if(_tadah_script STREQUAL _tadah_here)
    if("${OUT}" STREQUAL "")
      set(OUT "${CMAKE_CURRENT_LIST_DIR}/../export/package/THIRD-PARTY-NOTICES.txt")
    endif()
    get_filename_component(OUT "${OUT}" ABSOLUTE)
    tadah_write_notices("${OUT}" PACKAGE)
    message(STATUS "Wrote the notices of the LAMMPS package: ${OUT}")
  endif()
endif()
