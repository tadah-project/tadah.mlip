# SPDX-License-Identifier: LGPL-2.1-or-later
# ====================================================================
#  The sources of other projects that a build of Tadah! compiles
#
#  The one place that names them: the LAMMPS release that a build with
#  nested fitting compiles when TADAH_LAMMPS_DIR names no LAMMPS sources
#  (solvers/cmake/solvers_lammps_sources.cmake), and the four libraries that the
#  configure step fetches (Gemmi and nlohmann/json for mlip; dlib and
#  NLopt for solvers). Each is the .tar.gz archive of one
#  release, named by its address, with the SHA256 checksum of the archive
#  beside it; a later release replaces its line. The configure step reads
#  them (tadah_declare_source(), solvers_lammps_release_sources()), and so does
#  the command that fills a directory with the five source trees for a
#  build machine without network (cmake/fetch_sources.cmake).
#
#  TADAH_SOURCES_DIR names such a directory: <dir>/<name> is the source
#  tree of <name>, unpacked from its archive, and <dir>/<name>.sha256 holds
#  the checksum of that archive. The configure step then takes each source
#  tree from there and downloads nothing; a source given on its own
#  (FETCHCONTENT_SOURCE_DIR_<NAME>, TADAH_LAMMPS_DIR) is taken in its
#  place. A tree that is not there, or that was unpacked from another
#  archive than the one named here, stops the configure step with a
#  message that names the command.
#
#  The patches of LAMMPS that every LAMMPS build with the pair style
#  compiles are listed here too, beside the release they are made for. Each
#  is a unified diff of one file of the LAMMPS sources, src/<file>, in
#  lammps/integration/patches; the integration of the pair style
#  (lammps/integration/TadahLAMMPSProjectInclude.cmake) applies each at
#  every configure step to a copy of that file in the build tree
#  (tadah_lammps_patch_sources()), and the LAMMPS library compiles the copy
#  in place of the file: the LAMMPS sources are not changed. A patch is
#  applied as it is written, by CMake: each hunk, its context and removed
#  lines, must be in the file, after the hunks before it; the line numbers
#  of the hunks are not read.
#
#  Tests: tadah_lammps_library_sources and tadah_sources_dir_configure
#  (tests/lammps_library/check_lammps_library.py), tadah_sources_dir_fill
#  (tests/sources_dir/check_fill_source.cmake); for the patches,
#  tadah_lammps_patches (tests/lammps_patches/check_lammps_patches.cmake)
#  and the case [lammps_box_face] of test_solvers
#  (solvers/tests/test_lammps_box_face.cpp).
# ====================================================================
include_guard(GLOBAL)

# The files that FetchContent unpacks get the time of the unpacking (policy
# CMP0135, CMake 3.24 and later), so a change of an archive rebuilds what
# uses it. FetchContent_Declare() reads the policy of its caller,
# tadah_declare_source(), which keeps the policies of this file.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

# tadah_source(<name> <version> <address> <SHA256>): one line of the table
# below.
function(tadah_source name version url sha256)
  set_property(GLOBAL APPEND PROPERTY TADAH_SOURCES "${name}")
  set_property(GLOBAL PROPERTY "TADAH_SOURCE_${name}"
               "${version}" "${url}" "${sha256}")
endfunction()

#            name    version
#            address of the archive
#            SHA256 checksum of the archive
tadah_source(lammps  stable_22Jul2025_update3
  https://github.com/lammps/lammps/archive/refs/tags/stable_22Jul2025_update3.tar.gz
  07f487cc33fc8f2ec4a449b7bce570e52b5a46608075e0276d26e0e232511bef)
tadah_source(gemmi   0.7.0
  https://github.com/project-gemmi/gemmi/archive/refs/tags/v0.7.0.tar.gz
  7673b005846c661196dd49ac23bac3b1acc07b3afbdaff0e5d7f0f19b491e8c4)
tadah_source(json    3.11.3
  https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
  0d8ef5af7f9794e3263480193c491549b2ba6cc74bb018906202ada498a79406)
tadah_source(dlib    19.24.6
  https://github.com/davisking/dlib/archive/refs/tags/v19.24.6.tar.gz
  22513c353ec9c153300c394050c96ca9d088e02966ac0f639e989e50318c82d6)
tadah_source(nlopt   2.10.0
  https://github.com/stevengj/nlopt/archive/refs/tags/v2.10.0.tar.gz
  506f83a9e778ad4f204446e99509cb2bdf5539de8beccc260a014bd560237be1)

# The patches of the LAMMPS release above, in the order they are applied:
#   periodic-images.patch  src/atom_vec.cpp: the periodic image of an atom
#                          on a lower face of an orthogonal box lies beyond
#                          the upper face, where the half neighbor lists
#                          with newton on expect it (its text says why).
set_property(GLOBAL PROPERTY TADAH_LAMMPS_PATCHES periodic-images.patch)

if(NOT CMAKE_SCRIPT_MODE_FILE)
  set(TADAH_SOURCES_DIR "" CACHE PATH
    "A directory with the source trees of LAMMPS and of the four libraries that the configure step downloads (Gemmi, nlohmann/json, dlib, NLopt), for a build machine without network: the configure step takes each from there and downloads nothing. The command 'cmake -D TADAH_SOURCES_DIR=<directory> -P cmake/fetch_sources.cmake', run in the Tadah! sources on a machine with network, fills the directory, which is then copied to the build machine. FETCHCONTENT_SOURCE_DIR_<NAME> or TADAH_LAMMPS_DIR, when given, names that one source in its place.")
endif()

# tadah_source_get(<name> <version-var> <address-var> <SHA256-var>): the
# line of <name> (any case) in the table above.
function(tadah_source_get name version_var url_var sha256_var)
  string(TOLOWER "${name}" lower)
  get_property(entry GLOBAL PROPERTY "TADAH_SOURCE_${lower}")
  list(LENGTH entry n)
  if(NOT n EQUAL 3)
    message(FATAL_ERROR
      "cmake/TadahSources.cmake names no source '${name}'.")
  endif()
  list(GET entry 0 version)
  list(GET entry 1 url)
  list(GET entry 2 sha256)
  set(${version_var} "${version}" PARENT_SCOPE)
  set(${url_var} "${url}" PARENT_SCOPE)
  set(${sha256_var} "${sha256}" PARENT_SCOPE)
endfunction()

# tadah_source_tree(<name> <out>): <out> is the source tree of <name> in
# the directory that TADAH_SOURCES_DIR names, <dir>/<name>, after the
# check that <dir>/<name>.sha256 names the archive of the table above.
# Each other case stops the configure step with one message.
function(tadah_source_tree name out)
  string(TOLOWER "${name}" lower)
  tadah_source_get(${lower} version url sha256)
  set(dir "${TADAH_SOURCES_DIR}")
  set(tree "${dir}/${lower}")
  set(stamp "${dir}/${lower}.sha256")
  get_property(root GLOBAL PROPERTY TADAH_REPOSITORY_ROOT)
  string(CONCAT fill
    "On a machine with network, 'cmake -D TADAH_SOURCES_DIR=<directory> "
    "-P ${root}/cmake/fetch_sources.cmake' fills a directory with the "
    "source trees that these Tadah! sources name, to be copied here; "
    "without TADAH_SOURCES_DIR the configure step downloads them.")
  if(NOT IS_DIRECTORY "${tree}" OR NOT EXISTS "${stamp}")
    message(FATAL_ERROR
      "TADAH_SOURCES_DIR (${dir}) holds no source tree of ${lower} "
      "${version}: ${tree} or ${stamp} is not there. ${fill}")
  endif()
  file(READ "${stamp}" unpacked)
  string(STRIP "${unpacked}" unpacked)
  if(NOT "${unpacked}" STREQUAL "${sha256}")
    message(FATAL_ERROR
      "TADAH_SOURCES_DIR (${dir}) holds another source tree of ${lower} "
      "than the release ${version} that these Tadah! sources name: "
      "${stamp} gives the SHA256 checksum ${unpacked} of the archive it "
      "was unpacked from, and the checksum of ${url} is ${sha256}. "
      "${fill}")
  endif()
  set(${out} "${tree}" PARENT_SCOPE)
endfunction()

# tadah_declare_source(<name>): FetchContent_Declare(<name>) with the
# archive and the checksum of the table above, for
# tadah_make_available(<name>) in the same directory, which has
# included FetchContent. When TADAH_SOURCES_DIR names a directory and no
# FETCHCONTENT_SOURCE_DIR_<NAME> is given, the source tree is the one of
# that directory (tadah_source_tree()), named by the cache entry
# FETCHCONTENT_SOURCE_DIR_<NAME>, which FetchContent reads (and keeps in
# the cache in any case). The INTERNAL cache entry TADAH_SOURCE_TREE_<NAME>
# records the tree named so: at the next configure step of the build tree,
# an entry that still names that tree is not one the user gave, and the
# tree is checked again, in the directory TADAH_SOURCES_DIR names then;
# when it names none, the archive is downloaded as without the option.
function(tadah_declare_source name)
  tadah_source_get(${name} version url sha256)
  FetchContent_Declare(${name} URL "${url}" URL_HASH SHA256=${sha256})
  string(TOUPPER "${name}" upper)
  string(TOLOWER "${name}" lower)
  set(given FETCHCONTENT_SOURCE_DIR_${upper})
  set(named TADAH_SOURCE_TREE_${upper})
  if(NOT "$CACHE{${named}}" STREQUAL "")
    if("$CACHE{${given}}" STREQUAL "$CACHE{${named}}")
      unset(${given} CACHE)
    endif()
    unset(${named} CACHE)
  endif()
  if("${${given}}" STREQUAL "" AND NOT "${TADAH_SOURCES_DIR}" STREQUAL "")
    tadah_source_tree(${name} tree)
    message(STATUS "${lower} ${version}: the source tree ${tree} "
                   "(TADAH_SOURCES_DIR)")
    set(${given} "${tree}" CACHE PATH
        "When not empty, overrides where to find pre-populated content for ${name} (here the source tree of TADAH_SOURCES_DIR)"
        FORCE)
    set(${named} "${tree}" CACHE INTERNAL
        "The source tree of TADAH_SOURCES_DIR that ${given} names")
  endif()
endfunction()

# tadah_fill_source(<dir> <name> <version> <address> <SHA256>): the work of
# cmake/fetch_sources.cmake for one source. Nothing is done when <dir>/<name>
# and <dir>/<name>.sha256 with the checksum <SHA256> are there. Otherwise
# the archive <dir>/<name>-<version>.tar.gz is downloaded from <address>
# when it is not there, checked against <SHA256> and unpacked into
# <dir>/<name> (the one directory it holds, or all it holds), in place of
# what was there; <name>.sha256 then holds the checksum, and the archive is
# removed. A failed download, and an archive with another checksum (which
# is removed), stop the command with one message.
function(tadah_fill_source dir name version url sha256)
  set(tree "${dir}/${name}")
  set(stamp "${dir}/${name}.sha256")
  set(archive "${dir}/${name}-${version}.tar.gz")
  if(IS_DIRECTORY "${tree}" AND EXISTS "${stamp}")
    file(READ "${stamp}" unpacked)
    string(STRIP "${unpacked}" unpacked)
    if("${unpacked}" STREQUAL "${sha256}")
      message(STATUS "${name} ${version}: ${tree} is there")
      return()
    endif()
  endif()

  if(NOT EXISTS "${archive}")
    message(STATUS "${name} ${version}: downloading ${url}")
    file(MAKE_DIRECTORY "${dir}")
    file(DOWNLOAD "${url}" "${archive}.part" STATUS status
         INACTIVITY_TIMEOUT 120)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
      list(GET status 1 reason)
      file(REMOVE "${archive}.part")
      message(FATAL_ERROR
        "The archive of ${name} ${version} was not downloaded from ${url}: "
        "${reason} (${code}). The same command, run again, downloads it; "
        "the archive itself, saved as ${archive}, is checked and unpacked "
        "without a download.")
    endif()
    file(RENAME "${archive}.part" "${archive}")
  endif()

  file(SHA256 "${archive}" sum)
  if(NOT "${sum}" STREQUAL "${sha256}")
    file(REMOVE "${archive}")
    message(FATAL_ERROR
      "The archive ${archive} is not the release ${version} of ${name} that "
      "cmake/TadahSources.cmake names: its SHA256 checksum is ${sum}, and "
      "the one named beside the release is ${sha256}. The archive is "
      "removed, and the same command, run again, downloads it from ${url}.")
  endif()

  message(STATUS "${name} ${version}: unpacking into ${tree}")
  set(unpack "${dir}/${name}.unpack")
  file(REMOVE_RECURSE "${unpack}" "${tree}")
  file(REMOVE "${stamp}")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${unpack}")
  file(GLOB top LIST_DIRECTORIES true "${unpack}/*")
  list(LENGTH top n)
  if(n EQUAL 1 AND IS_DIRECTORY "${top}")
    file(RENAME "${top}" "${tree}")
    file(REMOVE_RECURSE "${unpack}")
  else()
    file(RENAME "${unpack}" "${tree}")
  endif()
  file(WRITE "${stamp}" "${sha256}\n")
  file(REMOVE "${archive}")
endfunction()

# tadah_lammps_patch_text(<patch> <text> <out> <error>): <out> is <text>, the
# contents of the file that the unified diff <patch> (a path) changes, with
# the diff applied; <error> is "" or says which hunk is not in <text>, in
# words that follow "the patch does not apply: ". A hunk holds the number
# of lines its header gives (an empty line is an empty line of context);
# the lines outside the hunks are not read.
function(tadah_lammps_patch_text patch text out error)
  file(READ "${patch}" diff)
  set(result "")
  set(rest "${text}")
  set(hunk 0)
  set(old_left 0)
  set(new_left 0)
  while(NOT diff STREQUAL "")
    string(FIND "${diff}" "\n" end)
    if(end EQUAL -1)
      set(line "${diff}")
      set(diff "")
    else()
      string(SUBSTRING "${diff}" 0 ${end} line)
      math(EXPR end "${end} + 1")
      string(SUBSTRING "${diff}" ${end} -1 diff)
    endif()
    if(old_left EQUAL 0 AND new_left EQUAL 0)
      # Outside a hunk: a hunk header, or a line that is not read.
      if(line MATCHES "^@@ -[0-9]+(,([0-9]+))? \\+[0-9]+(,([0-9]+))? @@")
        set(old_left 1)
        set(new_left 1)
        if(NOT "${CMAKE_MATCH_2}" STREQUAL "")
          set(old_left ${CMAKE_MATCH_2})
        endif()
        if(NOT "${CMAKE_MATCH_4}" STREQUAL "")
          set(new_left ${CMAKE_MATCH_4})
        endif()
        math(EXPR hunk "${hunk} + 1")
        set(old "")
        set(new "")
      endif()
      continue()
    endif()
    set(mark " ")
    set(body "")
    if(NOT line STREQUAL "")
      string(SUBSTRING "${line}" 0 1 mark)
      string(SUBSTRING "${line}" 1 -1 body)
    endif()
    if(mark STREQUAL " ")
      string(APPEND old "${body}\n")
      string(APPEND new "${body}\n")
      math(EXPR old_left "${old_left} - 1")
      math(EXPR new_left "${new_left} - 1")
    elseif(mark STREQUAL "-")
      string(APPEND old "${body}\n")
      math(EXPR old_left "${old_left} - 1")
    elseif(mark STREQUAL "+")
      string(APPEND new "${body}\n")
      math(EXPR new_left "${new_left} - 1")
    elseif(NOT mark STREQUAL "\\")
      set(${error} "its hunk ${hunk} holds a line that is no line of a diff, '${line}'" PARENT_SCOPE)
      return()
    endif()
    if(old_left LESS 0 OR new_left LESS 0)
      set(${error} "its hunk ${hunk} holds more lines than its header gives" PARENT_SCOPE)
      return()
    endif()
    if(old_left EQUAL 0 AND new_left EQUAL 0)
      string(FIND "${rest}" "${old}" at)
      if(at EQUAL -1)
        set(${error} "the lines of its hunk ${hunk} are not in the file (after those of the hunks before it)" PARENT_SCOPE)
        return()
      endif()
      string(SUBSTRING "${rest}" 0 ${at} before)
      string(LENGTH "${old}" length)
      math(EXPR at "${at} + ${length}")
      string(SUBSTRING "${rest}" ${at} -1 rest)
      string(APPEND result "${before}${new}")
    endif()
  endwhile()
  if(NOT old_left EQUAL 0 OR NOT new_left EQUAL 0)
    set(${error} "its hunk ${hunk} ends before the number of lines its header gives" PARENT_SCOPE)
    return()
  endif()
  if(hunk EQUAL 0)
    set(${error} "it holds no hunk" PARENT_SCOPE)
    return()
  endif()
  set(${out} "${result}${rest}" PARENT_SCOPE)
  set(${error} "" PARENT_SCOPE)
endfunction()

# tadah_lammps_patch_sources(<patches> <LAMMPS src> <dir> <out>): applies
# each patch of the global property TADAH_LAMMPS_PATCHES, a file of the
# directory <patches>, to the file of <LAMMPS src> (the directory src of the
# LAMMPS sources) that it names, and writes the result to <dir>/src/<file>,
# rewritten only when it changes, so that a configure step compiles nothing
# again. <out> lists, for each patch, the file of <LAMMPS src>, its patched
# copy and the patch. A patch that does not apply stops the configure step
# with one message, which names the patch, the LAMMPS sources and the
# release of the table above.
function(tadah_lammps_patch_sources patches lammps_src dir out)
  tadah_source_get(lammps release url sha256)
  set(made " It is made for the LAMMPS release ${release}, which Tadah! builds, and the sources of that release take it.")
  set(version "")
  if(EXISTS "${lammps_src}/version.h")
    file(STRINGS "${lammps_src}/version.h" version
         REGEX "#define LAMMPS_(VERSION|UPDATE) ")
    string(REGEX REPLACE "#define LAMMPS_[A-Z]+ \"([^\"]*)\"" "\\1" version
           "${version}")
    string(REPLACE ";" ", " version "${version}")
    set(version " (LAMMPS ${version})")
  endif()
  get_property(names GLOBAL PROPERTY TADAH_LAMMPS_PATCHES)
  set(result "")
  foreach(name IN LISTS names)
    set(patch "${patches}/${name}")
    set(what "ML-TADAH: the patch ${patch} does not apply to the LAMMPS sources in ${lammps_src}${version}:")
    set(why " Every LAMMPS build with pair_style tadah compiles the patch.${made}")
    if(NOT EXISTS "${patch}")
      message(FATAL_ERROR "${what} the patch is not there.${why}")
    endif()
    file(STRINGS "${patch}" target REGEX "^\\+\\+\\+ ")
    if(NOT target MATCHES "^\\+\\+\\+ b/src/([^ \t;]+)$")
      message(FATAL_ERROR
        "${what} it names no file of the sources on a line "
        "'+++ b/src/<file>', or more than one.${why}")
    endif()
    set(file "${CMAKE_MATCH_1}")
    if(NOT EXISTS "${lammps_src}/${file}")
      message(FATAL_ERROR "${what} they hold no file src/${file}.${why}")
    endif()
    file(READ "${lammps_src}/${file}" text)
    tadah_lammps_patch_text("${patch}" "${text}" patched error)
    if(error)
      string(REPLACE "the file" "src/${file}" error "${error}")
      message(FATAL_ERROR "${what} ${error}.${why}")
    endif()
    set(copy "${dir}/src/${file}")
    set(written "")
    if(EXISTS "${copy}")
      file(READ "${copy}" written)
    endif()
    if(NOT written STREQUAL patched)
      file(WRITE "${copy}" "${patched}")
    endif()
    list(APPEND result "${lammps_src}/${file}" "${copy}" "${patch}")
  endforeach()
  set(${out} "${result}" PARENT_SCOPE)
endfunction()
