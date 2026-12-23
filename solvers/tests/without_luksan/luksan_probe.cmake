# SPDX-License-Identifier: LGPL-2.1-or-later
# Given as CMAKE_PROJECT_INCLUDE to the configure that
# check_configure_without_luksan.cmake runs, so CMake includes it at the end of
# every project() call. At the first, the top-level project of HPO, it
# defers a call to the end of the top-level directory, when every
# dependency is added. The call writes <build>/luksan_probe.cmake, which
# sets
#   PROBE_NLOPT_TARGET       the target behind nlopt ("" if none);
#   PROBE_NLOPT_SOURCES      its SOURCES;
#   PROBE_NLOPT_DEFINITIONS  its COMPILE_DEFINITIONS;
#   PROBE_SOLVERS_DEFINITIONS    the COMPILE_DEFINITIONS of tadah.solvers;
#   PROBE_LINKED             what the Tadah! targets of the configuration
#                            link (LINK_LIBRARIES and
#                            INTERFACE_LINK_LIBRARIES), LAPACK and BLAS
#                            among them.
include_guard(GLOBAL)

function(_tadah_luksan_probe_write)
  set(target "")
  set(sources "")
  set(nlopt_defs "")
  if(TARGET nlopt)
    get_target_property(target nlopt ALIASED_TARGET)
    if(NOT target)
      set(target nlopt)
    endif()
    get_target_property(sources ${target} SOURCES)
    get_target_property(nlopt_defs ${target} COMPILE_DEFINITIONS)
    if(NOT nlopt_defs)
      set(nlopt_defs "")
    endif()
  endif()
  set(solvers_defs "")
  if(TARGET tadah.solvers)
    get_target_property(solvers_defs tadah.solvers COMPILE_DEFINITIONS)
    if(NOT solvers_defs)
      set(solvers_defs "")
    endif()
  endif()
  set(linked "")
  foreach(t tadah.core tadah.models tadah.mlip tadah.md tadah.lammps
            tadah.solvers)
    if(NOT TARGET ${t})
      continue()
    endif()
    foreach(property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
      get_target_property(items ${t} ${property})
      if(items)
        list(APPEND linked ${items})
      endif()
    endforeach()
  endforeach()
  set(text "")
  foreach(pair "PROBE_NLOPT_TARGET;target" "PROBE_NLOPT_SOURCES;sources"
               "PROBE_NLOPT_DEFINITIONS;nlopt_defs"
               "PROBE_SOLVERS_DEFINITIONS;solvers_defs" "PROBE_LINKED;linked")
    list(GET pair 0 name)
    list(GET pair 1 var)
    set(value "${${var}}")
    set(eq "=")
    while(value MATCHES "\\]${eq}\\]")
      string(APPEND eq "=")
    endwhile()
    string(APPEND text "set(${name} [${eq}[${value}]${eq}])\n")
  endforeach()
  file(WRITE "${CMAKE_BINARY_DIR}/luksan_probe.cmake" "${text}")
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}"
               CALL _tadah_luksan_probe_write)
