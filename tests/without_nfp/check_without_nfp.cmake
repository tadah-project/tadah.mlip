# SPDX-License-Identifier: LGPL-2.1-or-later
# Check that the tadah executable builds and runs without TADAH_ENABLE_SOLVERS,
# in a build with it (tadah_without_nfp, see CMakeLists.txt here):
#   - `cmake --build <BUILD_DIR> --target tadah_without_nfp` succeeds (its
#     sources compile without TADAH_ENABLE_SOLVERS and link with tadah.mlip,
#     without HPO);
#   - `tadah_without_nfp --version` prints the blueprint version, VERSION;
#   - `tadah_without_nfp --tadah-pc-worker` (the PC_ISOLATION worker entry,
#     which only a build with NFP has) is an unknown argument: a non-zero
#     status and "The following argument was not expected:
#     --tadah-pc-worker";
#   - `tadah_without_nfp hpo -c config.train --hpotarget config.hpo` (in
#     WORK_DIR) is refused with a non-zero status and "tadah hpo needs the
#     Nested Fitting Procedure, which this build of tadah does not have; a
#     build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) has it" (it was
#     "... which this tadah was built without; reconfigure with
#     -DTADAH_ENABLE_SOLVERS=ON (see Installation)");
#   - `tadah_without_nfp train -c nested.train --dry-run`, a FITMODE block
#     with STRATEGY NFP and a stage 2 of an iterative solver, is refused at
#     the STRATEGY line, before any other line of the block, with a
#     non-zero status and "Key STRATEGY on line 4 of nested.train is not
#     accepted here: STRATEGY NFP needs the Nested Fitting Procedure, ...";
#   - `tadah_without_nfp analysis check_bounds -c nested.train`, the nested
#     fit of tutorial unit 1 as one configuration (an architecture file and
#     a FITMODE block whose STAGE2 holds the FIT line of the target file of
#     unit 1, its OBJECTIVE and its SOLVER), exits 0 and prints what the
#     three files of unit 1 give, the times of the log left out (it refused
#     "Invalid key FITMODE on line 2 of nested.train"): `analysis
#     check_bounds -c config.train --hpotarget config.hpo`, whose option is
#     retired, is refused ("--hpotarget of tadah analysis check_bounds is
#     retired: ...") and prints the configuration of the two files with a
#     FITMODE block, which every build writes; saved as nested.train beside
#     them and given with -c, it prints the same; `analysis suggest_bounds -c nested.train`
#     writes as FIT lines the OPTIM lines that it writes for config.train,
#     and `analysis dataset_stats -c nested.train` writes the report of each
#     DATA block under its ID, that of config.train and that of config.train
#     with -d of the validation data.
#
#   cmake -DBUILD_DIR=<build> -DCONFIG=<configuration> -DJOBS=<processes>
#         -DEXE=<tadah_without_nfp> -DVERSION=<version> -DWORK_DIR=<scratch>
#         -P check_without_nfp.cmake
cmake_minimum_required(VERSION 3.20)

foreach(v BUILD_DIR JOBS EXE VERSION WORK_DIR)
  if(NOT DEFINED ${v} OR "${${v}}" STREQUAL "")
    message(FATAL_ERROR "check_without_nfp.cmake: -D${v}=... is required")
  endif()
endforeach()

set(config_args "")
if(DEFINED CONFIG AND NOT CONFIG STREQUAL "")
  set(config_args --config "${CONFIG}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${BUILD_DIR}" --target tadah_without_nfp
          ${config_args} --parallel ${JOBS}
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "tadah does not build without TADAH_ENABLE_SOLVERS "
                      "(cmake --build, exit ${rc}):\n${out}")
endif()

set(nfail 0)
macro(fail)
  string(CONCAT what ${ARGV})
  message(NOTICE "FAIL: ${what}")
  math(EXPR nfail "${nfail} + 1")
endmacro()

execute_process(COMMAND "${EXE}" --version
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err
  OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT rc EQUAL 0 OR NOT out STREQUAL VERSION)
  fail("tadah --version without NFP: exit ${rc}, '${out}' (stderr '${err}'), "
       "expected exit 0 and '${VERSION}'")
endif()

execute_process(COMMAND "${EXE}" --tadah-pc-worker
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(FIND "${out}"
  "The following argument was not expected: --tadah-pc-worker" at)
if(rc EQUAL 0 OR at LESS 0)
  fail("tadah --tadah-pc-worker without NFP: exit ${rc}, output '${out}', "
       "expected a non-zero status and 'The following argument was not "
       "expected: --tadah-pc-worker'")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
file(WRITE "${WORK_DIR}/config.train" "DBFILE db.tadah\n")
file(WRITE "${WORK_DIR}/config.hpo" "OPTIM RCUT2B 3 5\n")
string(CONCAT retired_refusal
  "tadah hpo needs the Nested Fitting Procedure, which this build of tadah "
  "does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) has "
  "it")
execute_process(
  COMMAND "${EXE}" hpo -c config.train --hpotarget config.hpo
  WORKING_DIRECTORY "${WORK_DIR}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(FIND "${out}" "${retired_refusal}" at)
if(rc EQUAL 0 OR at LESS 0)
  # (printed on its own: fail() would read its ';' as a list separator)
  message(NOTICE "tadah hpo without NFP: expected a non-zero status and\n"
                 "  ${retired_refusal}")
  fail("tadah hpo without NFP: exit ${rc}, output '${out}'")
endif()

file(WRITE "${WORK_DIR}/nested.train"
  "INIT2B true\n"
  "MODEL M_BLR BF_Linear\n"
  "FITMODE\n"
  "    STRATEGY  NFP\n"
  "    DATA\n"
  "        ID      train\n"
  "        DBFILE  db.tadah\n"
  "    ENDDATA\n"
  "    DATA\n"
  "        ID      val\n"
  "        DBFILE  val.tadah\n"
  "    ENDDATA\n"
  "    STAGE1\n"
  "        TRAINING  train\n"
  "    ENDSTAGE1\n"
  "    STAGE2\n"
  "        VALIDATION  val\n"
  "        FIT  RCUT2B (1) 4.0 6.5\n"
  "        SOLVER\n"
  "            LIB    TADAH\n"
  "            ALGO   GRID\n"
  "        ENDSOLVER\n"
  "    ENDSTAGE2\n"
  "ENDFITMODE\n")
string(CONCAT nfp_refusal
  "Key STRATEGY on line 4 of nested.train is not accepted here: STRATEGY "
  "NFP needs the Nested Fitting Procedure, which this build of tadah does "
  "not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) has it")
execute_process(
  COMMAND "${EXE}" train -c nested.train --dry-run
  WORKING_DIRECTORY "${WORK_DIR}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
string(FIND "${out}" "${nfp_refusal}" at)
if(rc EQUAL 0 OR at LESS 0)
  message(NOTICE "tadah train with STRATEGY NFP without NFP: expected a "
                 "non-zero status and\n  ${nfp_refusal}")
  fail("tadah train with STRATEGY NFP without NFP: exit ${rc}, output "
       "'${out}'")
endif()

# The datasets of the tutorial, and today's files of its unit 1, which the
# writer's tests keep (fitmode_writer/three_files).
set(tutorial "${CMAKE_CURRENT_LIST_DIR}/../../docs/source/nfp/files")
set(three_files "${CMAKE_CURRENT_LIST_DIR}/../fitmode_writer/three_files")
set(bounds "${WORK_DIR}/bounds")
file(MAKE_DIRECTORY "${bounds}/data" "${bounds}/tutorial/unit1"
                    "${bounds}/tutorial/nested")
file(COPY "${tutorial}/data/ta_eos_train.tadahdb"
          "${tutorial}/data/ta_eos_val.tadahdb"
     DESTINATION "${bounds}/data")
file(COPY "${three_files}/tutorial/unit1/config.train"
          "${three_files}/tutorial/unit1/config.hpo"
     DESTINATION "${bounds}/tutorial/unit1")
file(WRITE "${bounds}/tutorial/nested/ta.arch"
  "INIT2B     true\n"
  "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
  "RCTYPE2B   Cut_PT\n"
  "RCUT2B     5.3\n"
  "CGRID2B    LIN 9 2.0 4.0\n"
  "SGRID2B    LIN 9 2.25 2.25\n"
  "MODEL      M_BLR BF_Linear\n")
file(WRITE "${bounds}/tutorial/nested/nested.train"
  "CONFIG  ta.arch\n"
  "FITMODE\n"
  "    STRATEGY  NFP\n"
  "    DATA\n"
  "        ID      train\n"
  "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
  "    ENDDATA\n"
  "    DATA\n"
  "        ID      val\n"
  "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
  "    ENDDATA\n"
  "    STAGE1\n"
  "        TRAINING  train\n"
  "    ENDSTAGE1\n"
  "    STAGE2\n"
  "        VALIDATION  val\n"
  "        FIT  RCUT2B (1) 4.0 6.5\n"
  "        OBJECTIVE\n"
  "            PC_ERMSE  0 1\n"
  "        ENDOBJECTIVE\n"
  "        SOLVER\n"
  "            LIB    TADAH\n"
  "            ALGO   GRID\n"
  "            PARAM  GRID_POINTS 11\n"
  "        ENDSOLVER\n"
  "    ENDSTAGE2\n"
  "ENDFITMODE\n")
execute_process(
  COMMAND "${EXE}" analysis check_bounds -c config.train --hpotarget config.hpo
          -v 2
  WORKING_DIRECTORY "${bounds}/tutorial/unit1"
  RESULT_VARIABLE rc_retired OUTPUT_VARIABLE out_retired
  ERROR_VARIABLE err_retired)
set(rc_target "")
set(out_target "")
set(err_target "")
string(FIND "${err_retired}" "--hpotarget of tadah analysis check_bounds is retired: "
       at_retired)
if(rc_retired EQUAL 1 AND NOT at_retired EQUAL -1 AND
   out_retired MATCHES "\nFITMODE\n")
  file(WRITE "${bounds}/tutorial/unit1/nested.train" "${out_retired}")
  execute_process(
    COMMAND "${EXE}" analysis check_bounds -c nested.train -v 2
    WORKING_DIRECTORY "${bounds}/tutorial/unit1"
    RESULT_VARIABLE rc_target OUTPUT_VARIABLE out_target
    ERROR_VARIABLE err_target)
else()
  message(NOTICE "analysis check_bounds --hpotarget: exit ${rc_retired}\n"
                 "${out_retired}${err_retired}")
  fail("analysis check_bounds without NFP: --hpotarget is not refused as "
       "retired with the configuration of the two files on standard output")
endif()
execute_process(
  COMMAND "${EXE}" analysis check_bounds -c nested.train -v 2
  WORKING_DIRECTORY "${bounds}/tutorial/nested"
  RESULT_VARIABLE rc_train OUTPUT_VARIABLE out_train ERROR_VARIABLE err_train)
# The lines of the log begin with the time.
foreach(v out_target err_target out_train err_train)
  string(REGEX REPLACE "\\[[A-Za-z0-9: ]*\\] " "" ${v} "${${v}}")
endforeach()
if(NOT rc_target EQUAL 0 OR NOT rc_train EQUAL rc_target OR
   NOT out_train STREQUAL out_target OR NOT err_train STREQUAL err_target)
  message(NOTICE "analysis check_bounds of the configuration printed for the "
                 "three files of unit 1: exit "
                 "${rc_target}\n${out_target}${err_target}\nof nested.train: exit "
                 "${rc_train}\n${out_train}${err_train}")
  fail("analysis check_bounds without NFP: nested.train, the nested fit of "
       "unit 1 as one configuration, does not report what the three files of "
       "unit 1 report (exit 0)")
endif()

execute_process(
  COMMAND "${EXE}" analysis suggest_bounds -c config.train -o suggested.hpo
          -v 0
  WORKING_DIRECTORY "${bounds}/tutorial/unit1"
  RESULT_VARIABLE rc_target OUTPUT_QUIET ERROR_VARIABLE err_target)
execute_process(
  COMMAND "${EXE}" analysis suggest_bounds -c nested.train -o suggested.fit
          -v 0
  WORKING_DIRECTORY "${bounds}/tutorial/nested"
  RESULT_VARIABLE rc_train OUTPUT_QUIET ERROR_VARIABLE err_train)
set(optim "")
set(fit "")
if(rc_target EQUAL 0 AND rc_train EQUAL 0)
  file(STRINGS "${bounds}/tutorial/unit1/suggested.hpo" optim REGEX "^OPTIM ")
  list(TRANSFORM optim REPLACE "^OPTIM " "FIT ")
  file(STRINGS "${bounds}/tutorial/nested/suggested.fit" fit REGEX "^FIT ")
endif()
if(NOT rc_target EQUAL 0 OR NOT rc_train EQUAL 0 OR NOT optim OR
   NOT fit STREQUAL optim)
  message(NOTICE "analysis suggest_bounds of config.train: exit ${rc_target} "
                 "${err_target}\nof nested.train: exit ${rc_train} ${err_train}")
  fail("analysis suggest_bounds without NFP: the FIT lines of nested.train "
       "are not the OPTIM lines of the training configuration of unit 1")
endif()

execute_process(
  COMMAND "${EXE}" analysis dataset_stats -c config.train -o train.stats -v 0
  WORKING_DIRECTORY "${bounds}/tutorial/unit1"
  RESULT_VARIABLE rc_a OUTPUT_QUIET ERROR_VARIABLE err_a)
execute_process(
  COMMAND "${EXE}" analysis dataset_stats -c config.train
          -d ../../data/ta_eos_val.tadahdb -o val.stats -v 0
  WORKING_DIRECTORY "${bounds}/tutorial/unit1"
  RESULT_VARIABLE rc_b OUTPUT_QUIET ERROR_VARIABLE err_b)
execute_process(
  COMMAND "${EXE}" analysis dataset_stats -c nested.train -o nested.stats
          -v 0
  WORKING_DIRECTORY "${bounds}/tutorial/nested"
  RESULT_VARIABLE rc_train OUTPUT_QUIET ERROR_VARIABLE err_train)
set(expected "")
set(got "")
if(rc_a EQUAL 0 AND rc_b EQUAL 0 AND rc_train EQUAL 0)
  file(READ "${bounds}/tutorial/unit1/train.stats" train_stats)
  file(READ "${bounds}/tutorial/unit1/val.stats" val_stats)
  set(expected "ID train\n${train_stats}ID val\n${val_stats}")
  file(READ "${bounds}/tutorial/nested/nested.stats" got)
endif()
if(NOT rc_a EQUAL 0 OR NOT rc_b EQUAL 0 OR NOT rc_train EQUAL 0 OR
   NOT got STREQUAL expected)
  message(NOTICE "analysis dataset_stats of config.train: exit ${rc_a} "
                 "${err_a}, with -d: exit ${rc_b} ${err_b}\nof nested.train: "
                 "exit ${rc_train} ${err_train}")
  fail("analysis dataset_stats without NFP: the report of nested.train is "
       "not that of its two DATA blocks, each under its ID")
endif()

if(nfail GREATER 0)
  message(FATAL_ERROR "${nfail} check(s) failed")
endif()
message(STATUS "tadah without TADAH_ENABLE_SOLVERS: builds, --version ${VERSION}, "
               "no --tadah-pc-worker, tadah hpo and STRATEGY NFP refused "
               "naming TADAH_ENABLE_SOLVERS, analysis check_bounds, "
               "suggest_bounds and dataset_stats read a FITMODE block")
