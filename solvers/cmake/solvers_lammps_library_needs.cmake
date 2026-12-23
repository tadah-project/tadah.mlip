# SPDX-License-Identifier: LGPL-2.1-or-later
# solvers_lammps_library_needs(<out> <library>): the library files that a
# program linked with the static LAMMPS library <library> (the one that
# TADAH_LAMMPS_LIB names) needs after it for LAMMPS' JPEG and PNG support,
# as the build of that library found them. Called by HPO's CMakeLists.txt.
#
# A static library holds no list of the libraries it calls. LAMMPS' build
# switches its JPEG and PNG support on (WITH_JPEG, WITH_PNG) when it finds
# libjpeg, and libpng with zlib, which a usual desktop or login node holds;
# the library then calls them, and the link of a program that names none
# of them ends in undefined references (jpeg_std_error, png_write_info).
# These two switches are no package of LAMMPS: a LAMMPS configured as its
# documentation describes, with no option for them, has them.
#
# The static library of a LAMMPS build stays in its build directory, and
# the CMakeCache.txt beside it holds the two switches and the library files
# that CMake's find modules found: <NAME>_LIBRARY when the configure line
# of LAMMPS gave it, else <NAME>_LIBRARY_RELEASE or <NAME>_LIBRARY_DEBUG.
# They are read from it, at every configure (nothing of it is kept in the
# cache of this build), so the same files are linked as in LAMMPS' own
# program:
#   WITH_JPEG  the JPEG library;
#   WITH_PNG   the PNG library, then zlib.
# A switch that is on with no library file named beside it gives a warning
# that says what TADAH_LAMMPS_LIBS then names. A library with no
# CMakeCache.txt beside it (copied or installed elsewhere) gives nothing,
# and the configure step says so, with the value of TADAH_LAMMPS_LIBS for
# a LAMMPS with both.
#
# What is not read: the libraries of LAMMPS packages (TADAH_LAMMPS_LIBS
# names them).
#
# Test: tadah_lammps_library_needs
# (tests/lammps_library/check_lammps_library.py).
function(solvers_lammps_library_needs out library)
  set(${out} "" PARENT_SCOPE)
  get_filename_component(library "${library}" ABSOLUTE)
  get_filename_component(directory "${library}" DIRECTORY)
  if(NOT EXISTS "${directory}/CMakeCache.txt")
    message(STATUS "LAMMPS library: no CMakeCache.txt beside it (it is not "
                   "in the build directory of LAMMPS), so the libraries it "
                   "calls are those of TADAH_LAMMPS_LIBS alone; a LAMMPS "
                   "with JPEG and PNG support (WITH_JPEG, WITH_PNG) needs "
                   "-DTADAH_LAMMPS_LIBS=\"-ljpeg;-lpng;-lz\"")
    return()
  endif()

  set(entries WITH_JPEG WITH_PNG)
  foreach(name JPEG PNG ZLIB)
    list(APPEND entries
         ${name}_LIBRARY ${name}_LIBRARY_RELEASE ${name}_LIBRARY_DEBUG)
  endforeach()
  # load_cache() leaves the variable of an entry that the cache lacks as
  # it was.
  foreach(entry IN LISTS entries)
    unset(_solvers_lammps_cache_${entry})
  endforeach()
  load_cache("${directory}" READ_WITH_PREFIX _solvers_lammps_cache_ ${entries})

  set(needs "")
  foreach(pair "WITH_JPEG JPEG -ljpeg" "WITH_PNG PNG -lpng"
               "WITH_PNG ZLIB -lz")
    separate_arguments(pair)
    list(GET pair 0 switch)
    list(GET pair 1 name)
    list(GET pair 2 option)
    if(NOT _solvers_lammps_cache_${switch})
      continue()
    endif()
    # A library that was not found is <entry>-NOTFOUND, which is false.
    set(file "")
    foreach(entry ${name}_LIBRARY ${name}_LIBRARY_RELEASE
                  ${name}_LIBRARY_DEBUG)
      if(NOT file AND _solvers_lammps_cache_${entry})
        set(file "${_solvers_lammps_cache_${entry}}")
      endif()
    endforeach()
    if(file)
      list(APPEND needs ${file})
    else()
      message(WARNING
        "The LAMMPS library ${library} was built with ${switch}=ON, and "
        "the CMakeCache.txt beside it names no ${name} library "
        "(${name}_LIBRARY, ${name}_LIBRARY_RELEASE): the link of tadah "
        "needs that library in TADAH_LAMMPS_LIBS (such as ${option}).")
    endif()
  endforeach()

  if(needs)
    string(REPLACE ";" " " listed "${needs}")
    message(STATUS "LAMMPS library: linked with ${listed}, the libraries "
                   "of its JPEG and PNG support (WITH_JPEG, WITH_PNG) in "
                   "${directory}/CMakeCache.txt")
  endif()
  set(${out} "${needs}" PARENT_SCOPE)
endfunction()
