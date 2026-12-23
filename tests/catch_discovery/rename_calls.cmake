# SPDX-License-Identifier: LGPL-2.1-or-later
# Shared by check_discovery.cmake and check_module.cmake (included by them).
#
# The CTest file written by the discovery script (CatchAddTests.cmake) calls
# add_test() and set_tests_properties(), which are not scriptable: a script
# run with `cmake -P` cannot call them, and CMake 3.20 does not let it
# define a function of the same name to stand in for them. The checks record
# the calls instead with functions of their own names: tadah_catch_rename_calls()
# copies the CTest file with each call renamed, and the copy is include()d.
#
# The script writes each call at the start of a line, "add_test( [" and
# "set_tests_properties( [", and every argument after it as one bracket
# argument. A call is renamed only there; a line break inside an argument
# would be needed to fake one, and no case of the checks has one.
#
#   tadah_catch_rename_calls(<ctest file> <copy> <prefix>)
#
# <copy> calls <prefix>add_test() and <prefix>set_tests_properties() where
# the file calls add_test() and set_tests_properties(). The number of calls
# renamed is checked against the number of calls in the file.
function(tadah_catch_rename_calls ctest_file copy prefix)
  file(READ "${ctest_file}" content)
  # A leading line break lets the first call match like any other.
  set(content "\n${content}")
  string(REPLACE "\nadd_test( [" "\n${prefix}add_test( ["
         renamed "${content}")
  string(REPLACE "\nset_tests_properties( ["
         "\n${prefix}set_tests_properties( [" renamed "${renamed}")
  string(REGEX MATCHALL "\n(add_test|set_tests_properties)\\(" calls
         "${content}")
  string(REGEX MATCHALL "\n${prefix}(add_test|set_tests_properties)\\("
         renamed_calls "${renamed}")
  list(LENGTH calls n_calls)
  list(LENGTH renamed_calls n_renamed)
  if(NOT n_calls EQUAL n_renamed)
    message(FATAL_ERROR "tadah_catch_rename_calls: ${n_calls} calls in "
      "${ctest_file}, ${n_renamed} of them in the layout the script writes")
  endif()
  string(SUBSTRING "${renamed}" 1 -1 renamed)
  file(WRITE "${copy}" "${renamed}")
endfunction()
