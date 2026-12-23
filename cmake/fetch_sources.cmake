# SPDX-License-Identifier: LGPL-2.1-or-later
# The command that fills a directory with the source trees that a build of
# Tadah! downloads, for a build machine without network:
#
#   cmake -D TADAH_SOURCES_DIR=<directory> -P cmake/fetch_sources.cmake
#
# run on a machine with network. <directory> (a relative path is taken from
# the working directory) then holds the LAMMPS release that a build
# with nested fitting compiles and the four libraries that the configure
# step fetches, each as the release that cmake/TadahSources.cmake names:
# <directory>/<name> its source tree and <directory>/<name>.sha256 the
# SHA256 checksum of the archive it was unpacked from. Copied to the build
# machine, it is named there by -DTADAH_SOURCES_DIR=<directory>, and the
# configure step downloads nothing.
#
# Each archive is downloaded, checked against its checksum and unpacked,
# then removed (tadah_fill_source()). A source whose tree is there with the
# right checksum is left as it is, so a second run downloads only what is
# missing or of another release; an archive saved in <directory> under the
# name the command gives it is checked and unpacked without a download.
cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_SCRIPT_MODE_FILE)
  message(FATAL_ERROR
    "fetch_sources.cmake is a command, not a part of the build: "
    "cmake -D TADAH_SOURCES_DIR=<directory> -P cmake/fetch_sources.cmake")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/TadahSources.cmake")

# The directory is named, never taken by default: the sources (about
# 0.6 GB) are not written into the working directory, which may be the
# Tadah! sources, unasked.
if("${TADAH_SOURCES_DIR}" STREQUAL "")
  message(FATAL_ERROR
    "TADAH_SOURCES_DIR names no directory to fill with the source trees: "
    "cmake -D TADAH_SOURCES_DIR=<directory> -P "
    "${CMAKE_CURRENT_LIST_DIR}/fetch_sources.cmake")
endif()
get_filename_component(dir "${TADAH_SOURCES_DIR}" ABSOLUTE)

get_property(names GLOBAL PROPERTY TADAH_SOURCES)
foreach(name IN LISTS names)
  tadah_source_get(${name} version url sha256)
  tadah_fill_source("${dir}" ${name} ${version} "${url}" ${sha256})
endforeach()

list(LENGTH names count)
message(STATUS
  "${dir} holds the ${count} source trees; a configure step with "
  "-DTADAH_SOURCES_DIR=<the copy of this directory> takes them from there "
  "and downloads nothing.")
