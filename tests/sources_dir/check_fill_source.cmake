# SPDX-License-Identifier: LGPL-2.1-or-later
# Checks the work of the command that fills a directory with the source
# trees of a build (cmake/fetch_sources.cmake) on archives made here, served
# from file:// addresses (nothing goes to the network):
#
#   cmake -DREPOSITORY=<root of the repository> -DWORK_DIR=<scratch>
#         -P check_fill_source.cmake
#
# tadah_fill_source() (cmake/TadahSources.cmake), the work of the command
# for one source, is called in a cmake -P process of its own per step, on
# the source `probe` of the directory WORK_DIR/sources:
#   - fresh: the archive of the release 1.0 (one directory, a.txt) is
#     downloaded, checked and unpacked: sources/probe holds a.txt,
#     sources/probe.sha256 its checksum, and no archive, partial download
#     or unpack directory is left;
#   - there: a file is added to sources/probe, and the address names no
#     file: the call passes and leaves the tree as it is (nothing is
#     downloaded);
#   - stale: the release 2.0 (b.txt): the tree is replaced, and the
#     checksum file holds the checksum of 2.0;
#   - saved: the archive of 1.0 saved as sources/probe-1.0.tar.gz, the
#     address names no file: it is checked and unpacked, and removed;
#   - flat: an archive of two files and no directory: the tree holds both;
#   - wrong checksum: the archive of 2.0 at the address of 1.0: the call
#     stops with one message that names both checksums, and leaves no
#     archive, no tree and no checksum file;
#   - no download: an address that names no file: the call stops with one
#     message that names the address, and leaves no archive and no
#     partial download.
# The command itself, which calls the function for each line of
# cmake/TadahSources.cmake, is run by tadah_sources_dir_configure
# (tests/lammps_library/check_lammps_library.py).
cmake_minimum_required(VERSION 3.20)

foreach(v REPOSITORY WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR "check_fill_source.cmake: -D${v}=... is required")
  endif()
endforeach()
get_filename_component(REPOSITORY "${REPOSITORY}" REALPATH)
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(module "${REPOSITORY}/cmake/TadahSources.cmake")
set(dir "${WORK_DIR}/sources")

set(nfail 0)
macro(fail)
  string(CONCAT what ${ARGV})
  message(NOTICE "FAIL: ${what}")
  math(EXPR nfail "${nfail} + 1")
endmacro()

# archive(<name> <directory of its content>): WORK_DIR/<name>.tar.gz of the
# content, its path in archive_<name> and its checksum in sha_<name>.
function(archive name content)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar czf "${WORK_DIR}/${name}.tar.gz" .
    WORKING_DIRECTORY "${content}" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the archive ${name} was not made")
  endif()
  file(SHA256 "${WORK_DIR}/${name}.tar.gz" sum)
  set(archive_${name} "${WORK_DIR}/${name}.tar.gz" PARENT_SCOPE)
  set(sha_${name} "${sum}" PARENT_SCOPE)
endfunction()
file(WRITE "${WORK_DIR}/content1/probe-1.0/a.txt" "one\n")
file(WRITE "${WORK_DIR}/content2/probe-2.0/b.txt" "two\n")
file(WRITE "${WORK_DIR}/content3/x.txt" "x\n")
file(WRITE "${WORK_DIR}/content3/y.txt" "y\n")
archive(one "${WORK_DIR}/content1")
archive(two "${WORK_DIR}/content2")
archive(flat "${WORK_DIR}/content3")
set(nowhere "file://${WORK_DIR}/no-such-archive.tar.gz")

# fill(<step> <version> <address> <checksum>): tadah_fill_source() of probe
# in a process of its own; its exit status in rc, its output in out.
macro(fill step version url sha256)
  file(WRITE "${WORK_DIR}/${step}.cmake"
    "include([==[${module}]==])\n"
    "tadah_fill_source([==[${dir}]==] probe ${version} [==[${url}]==] ${sha256})\n")
  execute_process(COMMAND "${CMAKE_COMMAND}" -P "${WORK_DIR}/${step}.cmake"
                  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
endmacro()

# left(<step> <path>...): each path is not there.
macro(left step)
  foreach(path ${ARGN})
    if(EXISTS "${path}")
      fail("${step}: ${path} is left")
    endif()
  endforeach()
endmacro()

# holds(<step> <file> <text>): <file> holds <text> (white space stripped).
macro(holds step path want)
  if(NOT EXISTS "${path}")
    fail("${step}: ${path} is not there")
  else()
    file(READ "${path}" got)
    string(STRIP "${got}" got)
    if(NOT got STREQUAL "${want}")
      fail("${step}: ${path} holds '${got}', expected '${want}'")
    endif()
  endif()
endmacro()

set(scraps "${dir}/probe-1.0.tar.gz" "${dir}/probe-1.0.tar.gz.part"
           "${dir}/probe-2.0.tar.gz" "${dir}/probe-2.0.tar.gz.part"
           "${dir}/probe.unpack")

fill(fresh 1.0 "file://${archive_one}" ${sha_one})
if(NOT rc EQUAL 0)
  fail("fresh: the call failed (exit ${rc}):\n${out}")
endif()
holds(fresh "${dir}/probe/a.txt" "one")
holds(fresh "${dir}/probe.sha256" "${sha_one}")
left(fresh ${scraps})

file(WRITE "${dir}/probe/marker" "kept\n")
fill(there 1.0 "${nowhere}" ${sha_one})
if(NOT rc EQUAL 0)
  fail("there: the call failed (exit ${rc}):\n${out}")
endif()
holds(there "${dir}/probe/marker" "kept")
holds(there "${dir}/probe/a.txt" "one")

fill(stale 2.0 "file://${archive_two}" ${sha_two})
if(NOT rc EQUAL 0)
  fail("stale: the call failed (exit ${rc}):\n${out}")
endif()
holds(stale "${dir}/probe/b.txt" "two")
holds(stale "${dir}/probe.sha256" "${sha_two}")
left(stale "${dir}/probe/a.txt" "${dir}/probe/marker" ${scraps})

file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")
configure_file("${archive_one}" "${dir}/probe-1.0.tar.gz" COPYONLY)
fill(saved 1.0 "${nowhere}" ${sha_one})
if(NOT rc EQUAL 0)
  fail("saved: the call failed (exit ${rc}):\n${out}")
endif()
holds(saved "${dir}/probe/a.txt" "one")
holds(saved "${dir}/probe.sha256" "${sha_one}")
left(saved ${scraps})

file(REMOVE_RECURSE "${dir}")
fill(flat 1.0 "file://${archive_flat}" ${sha_flat})
if(NOT rc EQUAL 0)
  fail("flat: the call failed (exit ${rc}):\n${out}")
endif()
holds(flat "${dir}/probe/x.txt" "x")
holds(flat "${dir}/probe/y.txt" "y")
left(flat ${scraps})

# stops(<step> <text>...): the call failed with one message holding each
# text, and left no tree and no checksum file of probe.
macro(stops step)
  string(REGEX MATCHALL "CMake Error" errors "${out}")
  list(LENGTH errors nerrors)
  string(REGEX REPLACE "[ \t\r\n]+" " " flat_out "${out}")
  if(rc EQUAL 0)
    fail("${step}: the call passed:\n${out}")
  elseif(NOT nerrors EQUAL 1)
    fail("${step}: ${nerrors} messages, expected one:\n${out}")
  endif()
  foreach(text ${ARGN})
    string(FIND "${flat_out}" "${text}" at)
    if(at LESS 0)
      fail("${step}: the message does not name '${text}':\n${out}")
    endif()
  endforeach()
  left(${step} "${dir}/probe" "${dir}/probe.sha256" ${scraps})
endmacro()

file(REMOVE_RECURSE "${dir}")
fill(wrong 1.0 "file://${archive_two}" ${sha_one})
stops(wrong "${sha_one}" "${sha_two}" "is removed")

file(REMOVE_RECURSE "${dir}")
fill(nodownload 1.0 "${nowhere}" ${sha_one})
stops(nodownload "${nowhere}" "was not downloaded")

if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) failed")
endif()
message(STATUS "tadah_fill_source: every step passed")
