# SPDX-License-Identifier: LGPL-2.1-or-later
# tadah_warn_bin_not_on_path(<prefix>)
#
# One warning when <prefix>/bin, where the install puts tadah, is not a
# directory of PATH, with the line that adds it. The configure step of the
# repository calls it with CMAKE_INSTALL_PREFIX (CMakeLists.txt), and so
# does its install step, with the prefix of the install (cmake --install
# --prefix may name another). A directory of PATH and <prefix>/bin are
# compared as real paths: a symbolic link or a trailing slash makes no
# difference. Tests: tadah_default_build_configure (the configure) and
# tadah_install_contents (the install).
function(tadah_warn_bin_not_on_path prefix)
  get_filename_component(bin "${prefix}/bin" REALPATH)
  if(CMAKE_HOST_WIN32)
    set(dirs "$ENV{PATH}")
  else()
    string(REPLACE ":" ";" dirs "$ENV{PATH}")
  endif()
  foreach(dir IN LISTS dirs)
    if(NOT dir STREQUAL "")
      get_filename_component(dir "${dir}" REALPATH)
      if(dir STREQUAL bin)
        return()
      endif()
    endif()
  endforeach()
  message(WARNING
    "${bin}, where the install puts tadah, is not on PATH: a shell finds "
    "tadah there only by its full path. This line, in ~/.bashrc (or the "
    "start-up file of another shell), adds the directory to PATH in every "
    "new shell:\n"
    "  export PATH=\"${bin}:$PATH\"")
endfunction()
