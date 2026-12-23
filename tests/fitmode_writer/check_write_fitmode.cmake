# SPDX-License-Identifier: LGPL-2.1-or-later
# The program of the test tree that writes a configuration with its FITMODE
# block (write_fitmode.cpp), run in the directory DIR on CONFIG, config.train
# of DIR when it is not given:
#   cmake -DWRITER=<tadah_write_fitmode> -DTADAH=<tadah> -DDIR=<directory>
#         [-DCONFIG=<file>] -DOUTPUT=<file> -P check_write_fitmode.cmake
# It writes OUTPUT, which holds a FITMODE block and the DATA block of the
# datasets, and no DBFILE line outside the block; `tadah train --dry-run -c
# OUTPUT`, in DIR, where the datasets are, passes the checks of a run.
foreach(_v WRITER TADAH DIR OUTPUT)
  if(NOT DEFINED ${_v})
    message(FATAL_ERROR "check_write_fitmode.cmake needs -D${_v}=...")
  endif()
endforeach()
if(NOT DEFINED CONFIG)
  set(CONFIG config.train)
endif()

get_filename_component(_out_dir "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_out_dir}")
file(REMOVE "${OUTPUT}")

execute_process(
  COMMAND "${WRITER}" "${CONFIG}" "${OUTPUT}"
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "tadah_write_fitmode exited with ${_rc}:\n${_out}${_err}")
endif()
if(NOT EXISTS "${OUTPUT}")
  message(FATAL_ERROR "tadah_write_fitmode wrote no ${OUTPUT}")
endif()

file(STRINGS "${OUTPUT}" _lines)
set(_in_block FALSE)
set(_blocks "")
foreach(_line IN LISTS _lines)
  string(STRIP "${_line}" _word)
  if(_line STREQUAL "FITMODE")
    set(_in_block TRUE)
  elseif(_line STREQUAL "ENDFITMODE")
    set(_in_block FALSE)
    string(APPEND _blocks "FITMODE;")
  elseif(_in_block AND _word STREQUAL "DATA")
    string(APPEND _blocks "DATA;")
  elseif(NOT _in_block AND _line MATCHES "^[ \t]*DBFILE")
    message(FATAL_ERROR "${OUTPUT} has a DBFILE line outside FITMODE: ${_line}")
  endif()
endforeach()
if(NOT _blocks STREQUAL "DATA;FITMODE;")
  file(READ "${OUTPUT}" _text)
  message(FATAL_ERROR "${OUTPUT} has no FITMODE block with a DATA block:\n${_text}")
endif()

execute_process(
  COMMAND "${TADAH}" train -c "${OUTPUT}" --dry-run
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE _rc
  OUTPUT_VARIABLE _out
  ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0 OR NOT _out MATCHES "passed the checks before a run")
  message(FATAL_ERROR
    "tadah train --dry-run -c ${OUTPUT} exited with ${_rc}:\n${_out}${_err}")
endif()
