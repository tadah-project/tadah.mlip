# SPDX-License-Identifier: LGPL-2.1-or-later
# ====================================================================
#  The build support of the repository
#
#  Every build file of the repository includes this file by its path in
#  the repository: cmake/TadahRepository.cmake at the root,
#  ../cmake/TadahRepository.cmake in a module directory. It adds the
#  build support to the build, once, whichever build file asks first:
#  the target tadah::compile_options and the tadah_* functions of the
#  files beside it.
#
#  The functions are defined with the policies of the minimum CMake of
#  the repository, whatever the build file that asks first declares.
#
#  The build type: a build file of the repository that is the top-level
#  project, configured with a single-config generator (Unix Makefiles,
#  Ninja) and without CMAKE_BUILD_TYPE, builds Release and says so. It
#  is set here, before any dependency is added, so a dependency that sets
#  its own default (Gemmi sets Release) does not decide it; a project
#  that adds a module of the repository keeps its own.
#
#  The install: in a shared build, the run path of what is installed, for
#  the build file that includes this one and the directories below it.
# ====================================================================
cmake_minimum_required(VERSION 3.20)

# The build options that another name replaced stop the configure step,
# whichever build file of the repository is configured, before a module is
# added: the message names the option that replaces each one, with the
# value given, and the -U that removes the old one from the cache of a
# build directory configured with it. Test: tadah_default_build_retired.
set(_tadah_retired "")
foreach(_tadah_pair IN ITEMS
    "TADAH_ENABLE_NFP:TADAH_ENABLE_SOLVERS"
    "TADAH_HPO_MPI:TADAH_SOLVERS_MPI"
    "TADAH_HPO_MPI_SKIP_LIB_CHECK:TADAH_SOLVERS_MPI_SKIP_LIB_CHECK")
  string(REPLACE ":" ";" _tadah_pair "${_tadah_pair}")
  list(GET _tadah_pair 0 _tadah_old)
  list(GET _tadah_pair 1 _tadah_new)
  if(DEFINED ${_tadah_old})
    string(APPEND _tadah_retired
      "${_tadah_old} is retired, and ${_tadah_new} replaces it: "
      "-D${_tadah_new}=${${_tadah_old}} in place of "
      "-D${_tadah_old}=${${_tadah_old}}. A build directory configured with "
      "it holds it in its cache: -U${_tadah_old} removes it there.\n")
  endif()
endforeach()
if(_tadah_retired)
  message(FATAL_ERROR "${_tadah_retired}")
endif()
unset(_tadah_retired)
unset(_tadah_pair)
unset(_tadah_old)
unset(_tadah_new)

get_property(_tadah_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR
   AND NOT _tadah_multi_config AND "${CMAKE_BUILD_TYPE}" STREQUAL "")
  message(STATUS "CMAKE_BUILD_TYPE not set; using Release")
  set(CMAKE_BUILD_TYPE Release CACHE STRING
      "Choose the type of build (Debug, Release, RelWithDebInfo, MinSizeRel)."
      FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
      "Debug" "Release" "RelWithDebInfo" "MinSizeRel")
endif()
unset(_tadah_multi_config)

# A shared build: tadah and the libraries find the libraries installed with
# them by a run path relative to the file that loads them, from bin to lib and,
# between the libraries, the directory itself, so an install into another
# prefix (cmake --install --prefix) or moved afterwards works. The install
# rules of the repository, NLopt's library among them, write to lib, whatever
# CMAKE_INSTALL_LIBDIR (GNUInstallDirs of a dependency or of LAMMPS, lib64 on
# some systems) the cache holds. The directories of other libraries that they
# link (LAMMPS, LAPACK) follow in the run path: CMake adds those outside the
# source and the build tree (CMAKE_INSTALL_RPATH_USE_LINK_PATH), and
# tadah_install_run_path() below those inside. A CMAKE_INSTALL_RPATH
# that is set is kept, but for the one that NLopt's build file writes into the
# cache (TADAH_NLOPT_INSTALL_RPATH, solvers/CMakeLists.txt). Tests:
# tadah_shared_install_paths, tadah_shared_install_plain,
# tadah_shared_install_solvers.
if(BUILD_SHARED_LIBS)
  set(CMAKE_SKIP_BUILD_RPATH FALSE)
  set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
  set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
  if(NOT DEFINED CMAKE_INSTALL_RPATH
     OR (DEFINED TADAH_NLOPT_INSTALL_RPATH
         AND CMAKE_INSTALL_RPATH STREQUAL TADAH_NLOPT_INSTALL_RPATH))
    if(APPLE)
      set(_tadah_origin "@loader_path")
    else()
      set(_tadah_origin "$ORIGIN")
    endif()
    set(CMAKE_INSTALL_RPATH "${_tadah_origin}/../lib" "${_tadah_origin}")
    unset(_tadah_origin)
  endif()
endif()

# tadah_install_run_path(<target> <library>...)
#
# In a shared build, adds to the run path of the installed <target> the
# directory of each <library> it links that is the file of a shared library
# inside the source or the build tree, such as a LAMMPS library compiled in
# <repository>/build: CMAKE_INSTALL_RPATH_USE_LINK_PATH leaves these out, and
# the installed program would not find the library. The directories follow
# CMAKE_INSTALL_RPATH, each once. A <library> of another form (-lz), a static
# one and one elsewhere add nothing. It is called for the libraries that
# TADAH_LAMMPS_LIB and TADAH_LAMMPS_LIBS name; a LAPACK library inside the
# source tree, which every Tadah! library links, needs a CMAKE_INSTALL_RPATH
# that names its directory. Test: tadah_shared_install_paths.
function(tadah_install_run_path target)
  if(NOT BUILD_SHARED_LIBS)
    return()
  endif()
  get_target_property(_run_path ${target} INSTALL_RPATH)
  if(NOT _run_path)
    set(_run_path "")
  endif()
  foreach(_library IN LISTS ARGN)
    if(NOT IS_ABSOLUTE "${_library}"
       OR NOT _library MATCHES "\\.(so|dylib)(\\.[0-9]+)*$")
      continue()
    endif()
    get_filename_component(_directory "${_library}" DIRECTORY)
    foreach(_tree IN ITEMS "${CMAKE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}")
      cmake_path(IS_PREFIX _tree "${_directory}" NORMALIZE _inside)
      if(_inside AND NOT _directory IN_LIST _run_path)
        list(APPEND _run_path "${_directory}")
      endif()
    endforeach()
  endforeach()
  set_target_properties(${target} PROPERTIES INSTALL_RPATH "${_run_path}")
endfunction()

if(NOT TARGET tadah::compile_options)
  include("${CMAKE_CURRENT_LIST_DIR}/TadahCompileOptions.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/TadahDevelop.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/TadahSources.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/TadahTesting.cmake")
  include("${CMAKE_CURRENT_LIST_DIR}/TadahVersion.cmake")
endif()
