# SPDX-License-Identifier: LGPL-2.1-or-later
# cmake -P check_install_scripts.cmake <directory>...
#
# The install scripts of the build directories that tadah_install_nothing_in()
# names (cmake/TadahTesting.cmake: the dependencies of FetchContent, toml11
# and the LAMMPS library of a build with nested fitting): each directory
# holds cmake_install.cmake, and it holds no command, only comments. A CMake
# that runs the install script of an excluded directory (3.20) then
# installs nothing of them, as a newer CMake, which runs none, does. Fails
# when no directory is given.
cmake_minimum_required(VERSION 3.20)

set(directories "")
math(EXPR last "${CMAKE_ARGC} - 1")
set(i 0)
set(after_script FALSE)
while(i LESS_EQUAL last)
  if(after_script)
    list(APPEND directories "${CMAKE_ARGV${i}}")
  elseif(CMAKE_ARGV${i} STREQUAL "-P")
    math(EXPR i "${i} + 1")
    set(after_script TRUE)
  endif()
  math(EXPR i "${i} + 1")
endwhile()

list(LENGTH directories count)
if(count EQUAL 0)
  message(FATAL_ERROR "No build directory given.")
endif()

set(failed 0)
foreach(directory IN LISTS directories)
  set(script "${directory}/cmake_install.cmake")
  if(NOT EXISTS "${script}")
    message(SEND_ERROR "${script} does not exist: an install that runs it stops.")
    math(EXPR failed "${failed} + 1")
    continue()
  endif()
  file(STRINGS "${script}" lines)
  foreach(line IN LISTS lines)
    if(NOT line MATCHES "^[ \t]*(#.*)?$")
      message(SEND_ERROR "${script} holds a command, which an install that "
                         "runs it runs: ${line}")
      math(EXPR failed "${failed} + 1")
      break()
    endif()
  endforeach()
endforeach()

if(failed EQUAL 0)
  message(STATUS "Install scripts checked: ${count}, none with a command")
endif()
