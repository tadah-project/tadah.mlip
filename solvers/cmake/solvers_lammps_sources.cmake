# SPDX-License-Identifier: LGPL-2.1-or-later
# The LAMMPS release that a build with nested fitting compiles when neither
# TADAH_LAMMPS_DIR nor TADAH_LAMMPS_LIB is given, with the address of its
# archive and the SHA256 checksum of that archive: the line `lammps` of
# cmake/TadahSources.cmake, the one place of the build files that names
# them.
tadah_source_get(lammps SOLVERS_LAMMPS_RELEASE SOLVERS_LAMMPS_RELEASE_URL
                 SOLVERS_LAMMPS_RELEASE_SHA256)

include(FetchContent)      # FETCHCONTENT_BASE_DIR, FETCHCONTENT_FULLY_DISCONNECTED

# solvers_lammps_release_sources(<out>): <out> is the directory of the sources of
# the release, unpacked in the build tree: <FETCHCONTENT_BASE_DIR>/lammps-<release>
# (FETCHCONTENT_BASE_DIR is <build>/_deps unless the configure line names
# another). Called by HPO's CMakeLists.txt before any dependency is added.
# When TADAH_SOURCES_DIR names a directory, <out> is its source tree of the
# release, <dir>/lammps (tadah_source_tree(), cmake/TadahSources.cmake), and
# nothing below is done.
#
# The configure step downloads the archive to
# <FETCHCONTENT_BASE_DIR>/lammps-<release>.tar.gz when it is not there,
# checks it against the checksum and unpacks it. lammps-<release>.sha256
# beside the sources holds the checksum of the archive they were unpacked
# from: the next configure step finds them and does none of it again. With
# FETCHCONTENT_FULLY_DISCONNECTED (no downloads) an archive that is there
# already is checked and unpacked, and none is downloaded.
#
# Each way that fails stops the configure step with one message, which
# names TADAH_LAMMPS_DIR, the option that names LAMMPS sources to compile
# in place of the release:
#   - no archive, and no downloads (FETCHCONTENT_FULLY_DISCONNECTED);
#   - the download fails (no network, an address that moved);
#   - the archive has another checksum than the one named here: it is
#     removed, and the next configure step downloads it again, or, with no
#     downloads (FETCHCONTENT_FULLY_DISCONNECTED), downloads nothing and
#     stops as above.
# Tests: tadah_lammps_library_sources and tadah_lammps_library_release
# (tests/lammps_library/check_lammps_library.py).
function(solvers_lammps_release_sources out)
  set(release "${SOLVERS_LAMMPS_RELEASE}")
  set(url "${SOLVERS_LAMMPS_RELEASE_URL}")
  set(expected "${SOLVERS_LAMMPS_RELEASE_SHA256}")
  set(base "${FETCHCONTENT_BASE_DIR}")
  set(archive "${base}/lammps-${release}.tar.gz")
  set(sources "${base}/lammps-${release}")
  set(stamp "${base}/lammps-${release}.sha256")
  if(NOT "${TADAH_SOURCES_DIR}" STREQUAL "")
    tadah_source_tree(lammps tree)
    set(${out} "${tree}" PARENT_SCOPE)
    return()
  endif()
  set(${out} "${sources}" PARENT_SCOPE)

  if(EXISTS "${stamp}" AND EXISTS "${sources}/cmake/CMakeLists.txt")
    file(READ "${stamp}" unpacked)
    string(STRIP "${unpacked}" unpacked)
    if("${unpacked}" STREQUAL "${expected}")
      return()
    endif()
  endif()

  string(CONCAT in_place
    "-DTADAH_LAMMPS_DIR=/path/to/lammps names LAMMPS sources to compile in "
    "its place (the directory that holds cmake/ and src/)")
  if(NOT EXISTS "${archive}")
    if(FETCHCONTENT_FULLY_DISCONNECTED)
      message(FATAL_ERROR
        "A build with nested fitting compiles the LAMMPS release ${release} "
        "when TADAH_LAMMPS_DIR names no LAMMPS sources, and "
        "FETCHCONTENT_FULLY_DISCONNECTED=ON keeps the configure step from "
        "downloading it (${url}). ${in_place}, such as that archive "
        "unpacked; -DFETCHCONTENT_FULLY_DISCONNECTED=OFF lets the configure "
        "step download it.")
    endif()
    message(STATUS "Downloading the LAMMPS release ${release} (about 150 MB) "
                   "from ${url}")
    file(MAKE_DIRECTORY "${base}")
    file(DOWNLOAD "${url}" "${archive}.part" STATUS status
         INACTIVITY_TIMEOUT 120)
    list(GET status 0 code)
    if(NOT code EQUAL 0)
      list(GET status 1 reason)
      file(REMOVE "${archive}.part")
      message(FATAL_ERROR
        "The LAMMPS release ${release}, which a build with nested fitting "
        "compiles when TADAH_LAMMPS_DIR names no LAMMPS sources, was not "
        "downloaded from ${url}: ${reason} (${code}). ${in_place}, such as "
        "that archive downloaded on another machine and unpacked.")
    endif()
    file(RENAME "${archive}.part" "${archive}")
  endif()

  file(SHA256 "${archive}" sum)
  if(NOT "${sum}" STREQUAL "${expected}")
    file(REMOVE "${archive}")
    if(FETCHCONTENT_FULLY_DISCONNECTED)
      string(CONCAT next
        "The archive is removed; with FETCHCONTENT_FULLY_DISCONNECTED=ON the "
        "next configure step downloads nothing, and "
        "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF lets it download the archive "
        "again from ${url}.")
    else()
      string(CONCAT next
        "The archive is removed, and the next configure step downloads it "
        "again from ${url}.")
    endif()
    message(FATAL_ERROR
      "The archive ${archive} is not the LAMMPS release ${release} that the "
      "build files name: its SHA256 checksum is ${sum}, and the one named "
      "beside the release is ${expected}. ${next} ${in_place}.")
  endif()

  message(STATUS "Unpacking the LAMMPS release ${release} into ${sources}")
  set(unpack "${base}/lammps-${release}.unpack")
  file(REMOVE_RECURSE "${unpack}" "${sources}")
  file(REMOVE "${stamp}")
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${unpack}")
  # The archive holds one directory, lammps-<release>.
  file(GLOB top LIST_DIRECTORIES true "${unpack}/*")
  file(RENAME "${top}" "${sources}")
  file(REMOVE_RECURSE "${unpack}")
  file(WRITE "${stamp}" "${expected}\n")
endfunction()
