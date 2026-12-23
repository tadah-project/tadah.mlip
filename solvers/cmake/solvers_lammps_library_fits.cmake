# SPDX-License-Identifier: LGPL-2.1-or-later
# solvers_lammps_library_fits(<checked> <library>): stops the configure step
# when the LAMMPS library <library> (the one that TADAH_LAMMPS_LIB names)
# does not fit this build, before any dependency is fetched. <checked> is
# ON when the CMakeCache.txt of the LAMMPS build was read, OFF when there is
# none beside the library. Called by HPO's CMakeLists.txt.
#
# A LAMMPS build switches MPI and OpenMP on when it finds them, and has the
# pair style tadah only with ML-TADAH (lammps/integration). A library that
# does not fit this build passed the configure step, and the link of tadah
# failed at the end of the build, with thousands of undefined references
# (MPI_Allreduce, GOMP_parallel). The static or shared library of a LAMMPS
# build stays in its build directory, and the CMakeCache.txt beside it holds
# what decides:
#   BUILD_MPI     agrees with TADAH_SOLVERS_MPI: an MPI library calls MPI, which
#                 a tadah without TADAH_SOLVERS_MPI does not link (and whose
#                 communicator it would not pass), and a library without
#                 MPI holds LAMMPS' MPI stubs, whose symbols collide with
#                 the MPI library of a tadah with it;
#   BUILD_OMP     is OFF, or TADAH_ENABLE_OPENMP is ON, for a static
#                 library: it calls the OpenMP runtime, which a tadah
#                 without OpenMP does not link (a shared library loads the
#                 runtime itself);
#   PKG_ML-TADAH  is a BOOL entry, ON: the option that the integration
#                 declares (an entry the configure line gave and nothing
#                 declared is UNINITIALIZED); a nested fit runs the pair style.
# Every mismatch is named in one message, each with the option of this
# build and that of the LAMMPS build that resolve it. A library with no
# CMakeCache.txt beside it (copied or installed elsewhere), or one whose
# cache holds no BUILD_MPI or BUILD_OMP (not that of a LAMMPS build), is
# not checked, and the configure step says so; the name check of
# TADAH_SOLVERS_MPI in HPO's CMakeLists.txt then applies.
#
# What is not checked: the libraries of LAMMPS packages, which
# TADAH_LAMMPS_LIBS names, and those of LAMMPS' JPEG and PNG support
# (solvers_lammps_library_needs.cmake).
#
# Test: tadah_lammps_library_fits
# (tests/lammps_library/check_lammps_library.py).
function(solvers_lammps_library_fits checked library)
  set(${checked} OFF PARENT_SCOPE)
  get_filename_component(library "${library}" ABSOLUTE)
  get_filename_component(directory "${library}" DIRECTORY)
  set(cache "${directory}/CMakeCache.txt")
  if(NOT EXISTS "${cache}")
    message(STATUS "LAMMPS library: no CMakeCache.txt beside it (it is not "
                   "in the build directory of LAMMPS), so the configure step "
                   "cannot check that its MPI, OpenMP and pair style fit "
                   "this build; a library that does not fit fails at the "
                   "link of tadah")
    return()
  endif()

  # An entry of the cache is a line NAME:TYPE=VALUE.
  foreach(pair "BUILD_MPI mpi" "BUILD_OMP omp" "PKG_ML-TADAH pkg")
    separate_arguments(pair)
    list(GET pair 0 name)
    list(GET pair 1 key)
    set(${key}_type "")
    set(${key}_value "")
    file(STRINGS "${cache}" lines REGEX "^${name}:[A-Z]+=")
    if(lines)
      list(GET lines 0 line)
      string(REGEX MATCH "^[^:]+:([A-Z]+)=(.*)$" line "${line}")
      set(${key}_type "${CMAKE_MATCH_1}")
      set(${key}_value "${CMAKE_MATCH_2}")
    endif()
  endforeach()
  if(NOT mpi_type OR NOT omp_type)
    message(STATUS "LAMMPS library: the CMakeCache.txt beside it holds no "
                   "BUILD_MPI or BUILD_OMP (it is not that of a LAMMPS "
                   "build), so the configure step cannot check that its "
                   "MPI, OpenMP and pair style fit this build")
    return()
  endif()

  set(problems "")
  if(mpi_value AND NOT TADAH_SOLVERS_MPI)
    string(APPEND problems
      " It was built with MPI (BUILD_MPI=ON), and a tadah without MPI "
      "cannot use it: -DTADAH_SOLVERS_MPI=ON builds tadah with MPI, or the "
      "LAMMPS library is built with -DBUILD_MPI=OFF.")
  elseif(NOT mpi_value AND TADAH_SOLVERS_MPI)
    string(APPEND problems
      " It was built without MPI (BUILD_MPI=OFF), and the MPI stubs it "
      "holds collide with the MPI library of a tadah with TADAH_SOLVERS_MPI=ON: "
      "-DTADAH_SOLVERS_MPI=OFF builds tadah without MPI, or the LAMMPS library "
      "is built with -DBUILD_MPI=ON.")
  endif()
  if(omp_value AND NOT TADAH_ENABLE_OPENMP AND NOT BUILD_SHARED_LIBS)
    string(APPEND problems
      " It was built with OpenMP (BUILD_OMP=ON), which a tadah without "
      "OpenMP does not link: -DTADAH_ENABLE_OPENMP=ON builds tadah with "
      "OpenMP, or the LAMMPS library is built with -DBUILD_OMP=OFF.")
  endif()
  if(NOT pkg_type STREQUAL "BOOL" OR NOT pkg_value)
    string(APPEND problems
      " It was built without the pair style tadah, which a nested fit runs "
      "(PKG_ML-TADAH is not ON): the LAMMPS library is built with "
      "-DPKG_ML-TADAH=ON, -DCMAKE_PROJECT_INCLUDE and "
      "-DTADAH_LAMMPS_SOURCE_DIR, as the Installation page builds LAMMPS "
      "with ML-TADAH.")
  endif()
  if(problems)
    message(FATAL_ERROR
      "The LAMMPS library ${library} does not fit this build, by the "
      "CMakeCache.txt of its LAMMPS build beside it.${problems}")
  endif()

  message(STATUS "LAMMPS library: BUILD_MPI=${mpi_value}, "
                 "BUILD_OMP=${omp_value} and PKG_ML-TADAH=${pkg_value} in the "
                 "CMakeCache.txt beside it fit this build")
  set(${checked} ON PARENT_SCOPE)
endfunction()
