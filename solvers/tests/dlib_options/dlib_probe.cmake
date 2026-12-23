# SPDX-License-Identifier: LGPL-2.1-or-later
# Given as CMAKE_PROJECT_INCLUDE to the configure that
# check_dlib_options.cmake runs, so CMake includes it at the end of every
# project() call. At the first, the top-level project of HPO, it defers a
# call to the end of the top-level directory, when every dependency is
# added. The call writes <build>/dlib_probe.cmake, which sets
#   DLIB_TARGET                   the target behind dlib::dlib ("" if none);
#   DLIB_LINK_LIBRARIES           what that target links (LINK_LIBRARIES);
#   DLIB_INTERFACE_LINK_LIBRARIES what a target that links it links too
#                                 (INTERFACE_LINK_LIBRARIES);
#   DLIB_THREAD_LIBS              the thread library as FindThreads gives it
#                                 (CMAKE_THREAD_LIBS_INIT; empty where the C
#                                 library holds the threads).
include_guard(GLOBAL)

function(_tadah_dlib_probe_write)
  set(target "")
  set(link "")
  set(iface "")
  if(TARGET dlib::dlib)
    get_target_property(target dlib::dlib ALIASED_TARGET)
    if(NOT target)
      set(target dlib::dlib)
    endif()
    get_target_property(link ${target} LINK_LIBRARIES)
    if(NOT link)
      set(link "")
    endif()
    get_target_property(iface ${target} INTERFACE_LINK_LIBRARIES)
    if(NOT iface)
      set(iface "")
    endif()
  endif()
  set(CMAKE_THREAD_PREFER_PTHREAD ON)
  find_package(Threads QUIET)
  set(text "")
  foreach(pair "DLIB_TARGET;target" "DLIB_LINK_LIBRARIES;link"
               "DLIB_INTERFACE_LINK_LIBRARIES;iface"
               "DLIB_THREAD_LIBS;CMAKE_THREAD_LIBS_INIT")
    list(GET pair 0 name)
    list(GET pair 1 var)
    set(value "${${var}}")
    set(eq "=")
    while(value MATCHES "\\]${eq}\\]")
      string(APPEND eq "=")
    endwhile()
    string(APPEND text "set(${name} [${eq}[${value}]${eq}])\n")
  endforeach()
  file(WRITE "${CMAKE_BINARY_DIR}/dlib_probe.cmake" "${text}")
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}"
               CALL _tadah_dlib_probe_write)
