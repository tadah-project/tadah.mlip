# SPDX-License-Identifier: LGPL-2.1-or-later
# The commit of the sources that `tadah info` prints, written at every build
# into a header (the target tadah_build_commit of the top-level
# CMakeLists.txt), and rewritten only when it changes: a new commit
# recompiles the one source that includes it.
#
#   cmake -DGIT=<git> -DSOURCE_DIR=<dir> -DOUT=<header> -P build_commit.cmake
#
# The commit is that of HEAD when SOURCE_DIR is the top of a git work tree
# and git runs; it is empty otherwise (no git, or sources outside a git
# checkout, such as a release archive unpacked inside another repository).
set(_commit "")
if(GIT AND EXISTS "${SOURCE_DIR}")
  execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" rev-parse --show-toplevel
                  OUTPUT_VARIABLE _top OUTPUT_STRIP_TRAILING_WHITESPACE
                  RESULT_VARIABLE _rc ERROR_QUIET)
  if(_rc EQUAL 0)
    get_filename_component(_top "${_top}" REALPATH)
    get_filename_component(_src "${SOURCE_DIR}" REALPATH)
    if(_top STREQUAL _src)
      execute_process(COMMAND "${GIT}" -C "${SOURCE_DIR}" rev-parse --short=12 HEAD
                      OUTPUT_VARIABLE _head OUTPUT_STRIP_TRAILING_WHITESPACE
                      RESULT_VARIABLE _rc ERROR_QUIET)
      if(_rc EQUAL 0 AND _head MATCHES "^[0-9a-f]+$")
        set(_commit "${_head}")
      endif()
    endif()
  endif()
endif()
set(_text "// The commit of the sources of this build (cmake/build_commit.cmake).\n")
string(APPEND _text "#define TADAH_BUILD_COMMIT \"${_commit}\"\n")
set(_old "")
if(EXISTS "${OUT}")
  file(READ "${OUT}" _old)
endif()
if(NOT _old STREQUAL _text)
  file(WRITE "${OUT}" "${_text}")
endif()
