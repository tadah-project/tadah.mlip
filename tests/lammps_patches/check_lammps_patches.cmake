# SPDX-License-Identifier: LGPL-2.1-or-later
# Checks the patches of LAMMPS that every LAMMPS build with the pair style
# compiles (cmake/TadahSources.cmake lists them, lammps/integration/patches
# holds them), on LAMMPS sources:
#
#   cmake -DREPOSITORY=<root of the repository> -DLAMMPS=<LAMMPS sources>
#         -DWORK_DIR=<scratch> -P check_lammps_patches.cmake
#
#   - listed: the integration applies the patch periodic-images.patch
#     (the global property TADAH_LAMMPS_PATCHES), and its file is there;
#   - applies: tadah_lammps_patch_sources(), in a cmake -P process of its
#     own, on the directory src of LAMMPS (the sources that the build
#     compiles: those of TADAH_LAMMPS_DIR, or the release that its configure
#     step downloaded) passes, and the patched copy of each file holds every
#     line that its patch adds;
#   - refused: on a copy of the file of the patch in which the first line
#     that the patch removes is changed, the call stops with one message
#     that says that the patch does not apply and names the patch, the
#     sources and the LAMMPS release that cmake/TadahSources.cmake names.
# Each failure names the patch and that release.
cmake_minimum_required(VERSION 3.20)

foreach(v REPOSITORY LAMMPS WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR "check_lammps_patches.cmake: -D${v}=... is required")
  endif()
endforeach()
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(module "${REPOSITORY}/cmake/TadahSources.cmake")
include("${module}")
tadah_source_get(lammps release url sha256)
get_property(listed GLOBAL PROPERTY TADAH_LAMMPS_PATCHES)
set(patches "${REPOSITORY}/lammps/integration/patches")
set(name periodic-images.patch)
set(patch "${patches}/${name}")
string(CONCAT pin
  "the patch lammps/integration/patches/${name}, made for the LAMMPS "
  "release ${release} (cmake/TadahSources.cmake)")

# fail(<text>...): prints the texts joined, as they are (a ';' of a line of
# the sources too), and counts the failure.
set(nfail 0)
function(fail)
  set(what "")
  math(EXPR last "${ARGC} - 1")
  foreach(i RANGE ${last})
    string(APPEND what "${ARGV${i}}")
  endforeach()
  message(NOTICE "FAIL: ${what}")
  math(EXPR n "${nfail} + 1")
  set(nfail ${n} PARENT_SCOPE)
endfunction()

# apply(<step> <LAMMPS src>): tadah_lammps_patch_sources() in a process of
# its own, writing to WORK_DIR/<step>; its exit status in rc, its output in
# out.
macro(apply step src)
  file(WRITE "${WORK_DIR}/${step}.cmake"
    "include([==[${module}]==])\n"
    "tadah_lammps_patch_sources([==[${patches}]==] [==[${src}]==] "
    "[==[${WORK_DIR}/${step}]==] out)\n")
  execute_process(COMMAND "${CMAKE_COMMAND}" -P "${WORK_DIR}/${step}.cmake"
                  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
endmacro()

# lines(<text> <mark> <out>): the lines of <text> that start with <mark>
# ('+' or '-'), without it, as one text with a line break after each; not
# the header lines '+++' and '---'.
function(lines text mark out)
  set(found "")
  while(NOT text STREQUAL "")
    string(FIND "${text}" "\n" end)
    if(end EQUAL -1)
      set(line "${text}")
      set(text "")
    else()
      string(SUBSTRING "${text}" 0 ${end} line)
      math(EXPR end "${end} + 1")
      string(SUBSTRING "${text}" ${end} -1 text)
    endif()
    string(LENGTH "${line}" length)
    if(length GREATER 0)
      string(SUBSTRING "${line}" 0 1 first)
      string(SUBSTRING "${line}" 0 3 head)
      if(first STREQUAL "${mark}" AND NOT head STREQUAL "${mark}${mark}${mark}")
        string(SUBSTRING "${line}" 1 -1 line)
        string(APPEND found "${line}\n")
      endif()
    endif()
  endwhile()
  set(${out} "${found}" PARENT_SCOPE)
endfunction()

# listed
if(NOT name IN_LIST listed)
  fail("listed: ${pin}, is not among the patches that the integration "
       "applies (TADAH_LAMMPS_PATCHES: ${listed})")
endif()
if(NOT EXISTS "${patch}")
  fail("listed: ${pin}, is not there")
endif()

# applies
apply(applies "${LAMMPS}/src")
if(NOT rc EQUAL 0)
  fail("applies: ${pin}, does not apply to the LAMMPS sources in ${LAMMPS} "
       "(exit ${rc}):\n${out}")
elseif(EXISTS "${patch}")
  file(READ "${patch}" diff)
  file(STRINGS "${patch}" target REGEX "^\\+\\+\\+ b/src/")
  string(REGEX REPLACE "^\\+\\+\\+ b/src/" "" file "${target}")
  set(copy "${WORK_DIR}/applies/src/${file}")
  if(NOT EXISTS "${copy}")
    fail("applies: ${pin}: no patched copy ${copy}")
  else()
    file(READ "${copy}" text)
    lines("${diff}" "+" added)
    while(NOT added STREQUAL "")
      string(FIND "${added}" "\n" end)
      string(SUBSTRING "${added}" 0 ${end} line)
      math(EXPR end "${end} + 1")
      string(SUBSTRING "${added}" ${end} -1 added)
      string(FIND "${text}" "${line}" at)
      if(at EQUAL -1)
        fail("applies: ${pin}: the patched copy of src/${file} lacks the "
             "line '${line}' that it adds")
      endif()
    endwhile()
  endif()
endif()

# refused
if(EXISTS "${patch}" AND DEFINED file AND EXISTS "${LAMMPS}/src/${file}")
  lines("${diff}" "-" removed)
  string(FIND "${removed}" "\n" end)
  string(SUBSTRING "${removed}" 0 ${end} first)
  file(READ "${LAMMPS}/src/${file}" text)
  string(REPLACE "${first}" "${first} // changed" text "${text}")
  file(WRITE "${WORK_DIR}/tampered/src/${file}" "${text}")
  apply(refused "${WORK_DIR}/tampered/src")
  if(rc EQUAL 0)
    fail("refused: ${pin}, applies to src/${file} with the line "
         "'${first}' changed")
  else()
    string(REGEX REPLACE "[ \n]+" " " said "${out}")
    foreach(part "does not apply" "${name}" "${WORK_DIR}/tampered/src"
                 "LAMMPS release ${release}")
      string(FIND "${said}" "${part}" at)
      if(at EQUAL -1)
        fail("refused: ${pin}: the message does not name '${part}':\n${out}")
      endif()
    endforeach()
  endif()
endif()

if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) of ${pin} failed")
endif()
message(STATUS "${pin}: listed, applies to the LAMMPS sources in ${LAMMPS}, "
               "refused where it does not apply")
