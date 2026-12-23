# SPDX-License-Identifier: LGPL-2.1-or-later
# ------------------------------------------------------------------
# 1. Sources
# ------------------------------------------------------------------
# Catch2 and its test discovery come from cmake/ (tadah_setup_tests()).
tadah_setup_tests()

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "*.cpp")

add_executable(test_tadah
  ${TEST_SOURCES}
  "${PROJECT_SOURCE_DIR}/src/cli_task.cpp"
  "${PROJECT_SOURCE_DIR}/src/tadah_cli.cpp")

target_include_directories(test_tadah
  PRIVATE
    ${PROJECT_SOURCE_DIR}/tests
  PRIVATE ${PROJECT_SOURCE_DIR}/external/CLI11/include   # only if tests <CLI/CLI.hpp>
)
# The library of Tadah! that the test programs here name: tadah.solvers in a
# build with nested fitting, and tadah.mlip in one without. Its link interface
# brings the others. tadah.mlip, which links libcurl, is not named beside
# tadah.solvers: libcurl would come before the LAMMPS library on the link line,
# and a static LAMMPS library that calls libcurl does not link then
# (tadah_link_order below).
if(TADAH_ENABLE_SOLVERS)
  set(_tadah_tests_library tadah.solvers)
else()
  set(_tadah_tests_library tadah.mlip)
endif()
target_link_libraries(test_tadah
  PRIVATE
    tadah::compile_options            # warnings / sanitiser / -pg
    Catch2                            # from tadah_setup_tests()
    ${_tadah_tests_library}
    tadah_info)
target_include_directories(test_tadah PRIVATE ../include)
# test_published_potentials.cpp loads the potentials published with the docs
# and compares the Kr ones with their LAMMPS tables (published_tables);
# test_quickstart_md.cpp runs the LAMMPS example of the Quick Start page;
# test_fitmode_writer.cpp writes the shipped configurations of a plain fit,
# those of the Quick Start page and of examples/CLI, and the forms without the
# FITMODE block of those shipped with it (fitmode_writer/without_block);
# test_train_fitmode.cpp fits the datasets of the tutorial of Nested Fitting;
# the tests that start from the files of its unit 1 in today's form, a
# training configuration, a validation configuration and a target file, read
# them where the writer's tests keep them (fitmode_writer/three_files);
# test_potential_upgrade.cpp upgrades potentials of the tests of the LAMMPS
# package (lammps/tests/tests_data/pots); test_tadah_cli_exit_status.cpp
# compares the published potentials with the files published before them,
# without the format line (earlier_published), and converts DFT output files
# of the tests of mlip (mlip/tests/tests_data); test_dataset_page_format.cpp
# reads the format of the page Datasets and converts a CASTEP file of the
# tests of mlip (mlip/tests/tests_data).
target_compile_definitions(test_tadah PRIVATE
  TADAH_DOCS_SOURCE_DIR="${PROJECT_SOURCE_DIR}/docs/source"
  TADAH_MLIP_TESTS_DATA_DIR="${PROJECT_SOURCE_DIR}/mlip/tests/tests_data"
  TADAH_PUBLISHED_MLIPS_DIR="${PROJECT_SOURCE_DIR}/docs/source/mlips"
  TADAH_PUBLISHED_TABLES_DIR="${PROJECT_SOURCE_DIR}/tests/published_tables"
  TADAH_QUICKSTART_DIR="${PROJECT_SOURCE_DIR}/docs/source/quickstart"
  TADAH_CLI_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/CLI"
  TADAH_WITHOUT_BLOCK_DIR="${PROJECT_SOURCE_DIR}/tests/fitmode_writer/without_block"
  TADAH_TUTORIAL_DIR="${PROJECT_SOURCE_DIR}/docs/source/nfp/files"
  TADAH_THREE_FILES_DIR="${PROJECT_SOURCE_DIR}/tests/fitmode_writer/three_files"
  TADAH_DIMER_REFERENCE_DIR="${PROJECT_SOURCE_DIR}/tests/dimer_reference"
  TADAH_LAMMPS_POTS_DIR="${PROJECT_SOURCE_DIR}/lammps/tests/tests_data/pots"
  TADAH_EARLIER_PUBLISHED_DIR="${PROJECT_SOURCE_DIR}/tests/earlier_published"
  TADAH_MLIP_TESTS_DATA_DIR="${PROJECT_SOURCE_DIR}/mlip/tests/tests_data")

include(Catch)
catch_discover_tests(test_tadah)


# ------------------------------------------------------------------
# 2. Version single source of truth (CORE blueprint TOML)
# ------------------------------------------------------------------
# The binary reports the blueprint version it was built from.
string(REPLACE "." "\\." _tadah_version_re "${TADAH_VERSION_FULL}")
add_test(NAME tadah_version_matches_blueprint COMMAND tadah --version)
set_tests_properties(tadah_version_matches_blueprint PROPERTIES
  PASS_REGULAR_EXPRESSION "^${_tadah_version_re}[\r\n]*$")

# tadah info prints the build of the tadah it runs: each field of its
# section Build by the values of this configure (info_build/
# check_tadah_info.cmake), and no directory. LAPACK_LIBRARIES is passed
# with '|' between its items (an argument holds no ';').
string(REPLACE ";" "|" _tadah_info_lapack "${LAPACK_LIBRARIES}")
if(TADAH_ENABLE_SOLVERS AND TADAH_SOLVERS_MPI)
  set(_tadah_info_mpi ON)
else()
  set(_tadah_info_mpi OFF)
endif()
find_package(Git QUIET)
add_test(NAME tadah_info_build
  COMMAND ${CMAKE_COMMAND}
    -DTADAH=$<TARGET_FILE:tadah>
    -DVERSION=${TADAH_VERSION_FULL}
    -DBUILD_TYPE=$<CONFIG>
    "-DCOMPILER=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
    "-DLAPACK=${_tadah_info_lapack}"
    -DOPENMP=${TADAH_ENABLE_OPENMP}
    -DSOLVERS=${TADAH_ENABLE_SOLVERS}
    -DSOLVERS_MPI=${_tadah_info_mpi}
    "-DGIT=${GIT_EXECUTABLE}"
    -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DBINARY_DIR=${PROJECT_BINARY_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/info_build/check_tadah_info.cmake)

# The version reader (cmake/TadahVersion.cmake): found through the CORE
# the build file added,
# [TADAH]-scoped, registered as a configure dependency; a missing
# blueprint or version line is a configure error (no 0.0.0 default).
# Each case configures version_reader/project in a new build directory
# (version_reader/check_version_reader.cmake removes the last run's).
set(_vr ${CMAKE_CURRENT_SOURCE_DIR}/version_reader)
function(tadah_version_reader_test name case core regex)
  add_test(NAME ${name}
    COMMAND ${CMAKE_COMMAND}
      -DCASE=${case}
      -DTADAH_CMAKE_DIR=${PROJECT_SOURCE_DIR}/cmake
      "-DCORE=${core}"
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/version_reader/${name}
      -P ${_vr}/check_version_reader.cmake)
  set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
endfunction()
tadah_version_reader_test(tadah_version_reader_core_added core_added
  ${_vr}/core_ok "RESULT=9\\.8\\.7\\|9\\.8\\.7-rc\\.1\n.*DEPENDS=[^\n]*core_ok/blueprint/blueprint_tadah\\.toml")
# Pins: a blueprint whose text has unbalanced square brackets and a
# semicolon (a key description "a number in (0, 1]", before, in and after
# [TADAH]) gives the version of its [TADAH] table. Before the fix: the
# reader split the file into a CMake list of lines, in which a bracket
# joins the lines up to the matching one into one element, so [TADAH] was
# not found ("'version = \"...\"' not found in [TADAH]").
tadah_version_reader_test(tadah_version_reader_brackets core_added
  ${_vr}/core_brackets "RESULT=9\\.8\\.7\\|9\\.8\\.7-rc\\.1\n.*DEPENDS=[^\n]*core_brackets/blueprint/blueprint_tadah\\.toml")
tadah_version_reader_test(tadah_version_reader_no_version core_added
  ${_vr}/core_noversion "not found in \\[TADAH\\][ \n]+of[ \n]+[^\n]*core_noversion")
tadah_version_reader_test(tadah_version_reader_no_core no_core
  "" "could not find blueprint_tadah\\.toml\\.[ \n]+Tadah\\.CORE has not been made available")


# Git and Python 3, for the tests below: the git cases of the text check's
# own test, the documentation tools and their unit tests.
find_package(Git REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

# The written copies of the version (version_reader/check_version_copies.py
# lists them: CITATION.cff, the badge of README.md, the first heading of
# CHANGELOG.md, the release tag of the clone commands in the installation
# page and in lammps/integration/README.md) say what the blueprint says.
# No file holds the date of a release: that heading is "## [<version>]"
# alone, and CITATION.cff has no date-released. Without the copies changed
# with the blueprint: fails, a line per copy ("CITATION.cff:16: version is
# 2.0.0, the blueprint has 2.0.0-beta.1"); with a date after the heading or
# a date-released line: fails, naming the line.
add_test(NAME tadah_version_copies_match_blueprint
  COMMAND ${Python3_EXECUTABLE}
    ${_vr}/check_version_copies.py --source ${PROJECT_SOURCE_DIR})
set_tests_properties(tadah_version_copies_match_blueprint PROPERTIES
  LABELS docs
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# The registry of the FITMODE block: mlip/blueprint/gen_fitmode.py writes
# mlip/include/tadah/mlip/fit/fitmode_registry_gen.h, checked in, from
# mlip/blueprint/fitmode.toml alone, and mlip/src/fitmode_texts_gen.cpp, the
# texts of `tadah explain`, from it and the registry of the module
# (solvers/blueprint). `gen_fitmode.py --check` fails when either differs from
# what the registries give, and names the command that writes it. Before the
# fix: fails, neither the generator nor the header exists.
add_test(NAME tadah_fitmode_registry_sync
  COMMAND ${Python3_EXECUTABLE}
    ${PROJECT_SOURCE_DIR}/mlip/blueprint/gen_fitmode.py --check)
set_tests_properties(tadah_fitmode_registry_sync PROPERTIES
  LABELS mlip
  TIMEOUT 30
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# The writer of a configuration with its FITMODE block (mlip/fit/writer.h):
# tadah_write_fitmode, a program of the test tree that is not installed,
# writes its text to a file, to convert the inputs of the repository.
# fitmode_writer/check_write_fitmode.cmake runs it on the configuration of
# examples/CLI/blip_embedding without its FITMODE block
# (fitmode_writer/without_block) and `tadah train --dry-run` on what it wrote,
# in the directory of the example. Before the fix: fails, the program does
# not exist.
add_executable(tadah_write_fitmode fitmode_writer/write_fitmode.cpp)
target_link_libraries(tadah_write_fitmode PRIVATE
  tadah::compile_options
  ${_tadah_tests_library})
add_test(NAME tadah_write_fitmode_example
  COMMAND ${CMAKE_COMMAND}
    -DWRITER=$<TARGET_FILE:tadah_write_fitmode>
    -DTADAH=$<TARGET_FILE:tadah>
    -DDIR=${PROJECT_SOURCE_DIR}/examples/CLI/blip_embedding
    -DCONFIG=${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/without_block/blip_embedding/config.train
    -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/fitmode_writer/config.train
    -P ${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/check_write_fitmode.cmake)
set_tests_properties(tadah_write_fitmode_example PROPERTIES
  LABELS mlip
  TIMEOUT 120)

# tadah_link_order: on the link line of every program of this build that links
# the static LAMMPS library of TADAH_LAMMPS_LIB, libcurl follows that library
# (link_order/check_link_order.cmake reads the link lines and says why; a new
# program is checked without being named here). The entry exists for a Makefile
# generator, which writes the link lines to files, and for a static library.
# Before the fix: fails, naming tadah_write_fitmode and test_tadah, and in a
# build with MPI test_solvers_anneal_mpi and test_solvers_signal_mpi.
if(TADAH_ENABLE_SOLVERS AND TADAH_LAMMPS_LIB AND NOT BUILD_SHARED_LIBS
   AND CMAKE_GENERATOR MATCHES "Makefiles")
  add_test(NAME tadah_link_order
    COMMAND ${CMAKE_COMMAND}
      -DBUILD_DIR=${CMAKE_BINARY_DIR}
      -DLIBRARY=${TADAH_LAMMPS_LIB}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/link_order/check_link_order.cmake)
  set_tests_properties(tadah_link_order PROPERTIES
    LABELS cmake
    TIMEOUT 60)
endif()

# The C library of the toolchain names the reference set of the value
# checks below (tadah_quickstart_values, tadah_legacy_potential_values_*):
# glibc, musl, or the toolchain's target (-dumpmachine) for any other, for
# which no set exists and each check fails, naming the missing set. Each C
# library has a set of its own: the cos, sin and exp of the potentials are not
# correctly rounded by every C library, and glibc and musl round some
# arguments differently, so their default builds differ in the last bits.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles([=[
#include <cstdlib>
#if !defined(__GLIBC__) || defined(__UCLIBC__)
#error "not glibc"
#endif
int main() { return 0; }
]=] TADAH_TESTS_LIBC_GLIBC)
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -dumpmachine
  OUTPUT_VARIABLE _qs_machine OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE _qs_machine_status ERROR_QUIET)
if(TADAH_TESTS_LIBC_GLIBC)
  set(_qs_libc glibc)
elseif(_qs_machine_status EQUAL 0 AND _qs_machine MATCHES "-musl")
  set(_qs_libc musl)
elseif(_qs_machine_status EQUAL 0 AND NOT _qs_machine STREQUAL "")
  set(_qs_libc "${_qs_machine}")
else()
  set(_qs_libc "unknown-c-library")
endif()
# A build whose arithmetic may differ in the last bits from that of the
# default build: the compiler may fuse multiply-adds or compiles fast math,
# as TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH make it do, or flags in
# CMAKE_CXX_FLAGS such as -march=x86-64-v3 (the global properties of
# cmake/TadahCompileOptions.cmake). The checks that take --inexact-build
# compare within a tolerance there. Test: tadah_default_build_value_checks.
set(_tadah_inexact_build OFF)
foreach(_property TADAH_MARCH_NATIVE_FLAGS TADAH_FAST_MATH_FLAGS
                  TADAH_BUILD_FMA TADAH_BUILD_FAST_MATH)
  get_property(_value GLOBAL PROPERTY ${_property})
  if(_value)
    set(_tadah_inexact_build ON)
  endif()
endforeach()
message(STATUS "Tadah! tests: the value checks compare with the reference "
               "set of the C library '${_qs_libc}'")
# An earlier potential of the Quick Start page (quickstart_values/pot.tadah)
# predicts the energies and forces of its db.predict bit for bit as before,
# as the reference set of the build's C library holds them (within 1e-12 in
# a build whose flags fuse multiply-adds or use fast math,
# _tadah_inexact_build), and warns of each of its parts below C^3 once
# (quickstart_values/check_quickstart_values.py). Before the fix: fails in
# a build with -march=x86-64-v3 in CMAKE_CXX_FLAGS, compared bit for bit.
add_test(NAME tadah_quickstart_values
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values/check_quickstart_values.py
    --tadah $<TARGET_FILE:tadah>
    --quickstart ${PROJECT_SOURCE_DIR}/docs/source/quickstart
    --reference ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values
    --libc ${_qs_libc}
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/quickstart_values
    --inexact-build ${_tadah_inexact_build})
set_tests_properties(tadah_quickstart_values PROPERTIES
  LABELS mlip
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
# The published potentials below C^3 -- Tadah!N2 (a DIMER potential:
# energies alone), Tadah!Kr1 and Tadah!Kr2 -- and potentials of D2_EAM, of
# DM_EAM and of both on the Ta setfl file of the tests of models, which is
# C^1 at the points of its tables, predict the energies (and the forces) of
# the structures of legacy_potential_values bit for bit as before, as the
# reference set of the build's C library holds them (within 1e-12 in a
# build whose flags fuse multiply-adds or use fast math,
# _tadah_inexact_build), and warn of each of their parts below C^3 once
# (legacy_potential_values/check_legacy_potential_values.py). Before the
# fix: fail in a build with -march=x86-64-v3 in CMAKE_CXX_FLAGS.
foreach(_lpv n2 kr1 kr2 d2_eam dm_eam eam)
  set(_lpv_inputs "")
  if(_lpv STREQUAL "n2")
    set(_lpv_pot ${PROJECT_SOURCE_DIR}/docs/source/mlips/tadah.n2)
    set(_lpv_db n2.tadahdb)
    set(_lpv_forces "")
  elseif(_lpv MATCHES "^kr")
    string(REPLACE "kr" "Tadah.Kr" _lpv_pot ${_lpv})
    set(_lpv_pot ${PROJECT_SOURCE_DIR}/docs/source/mlips/${_lpv_pot})
    set(_lpv_db kr.tadahdb)
    set(_lpv_forces --forces)
  else()
    set(_lpv_pot ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/${_lpv}.tadah)
    set(_lpv_db ta.tadahdb)
    set(_lpv_forces --forces)
    set(_lpv_inputs --input
      ${PROJECT_SOURCE_DIR}/models/tests/tests_data/eam.alloy)
  endif()
  add_test(NAME tadah_legacy_potential_values_${_lpv}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_legacy_potential_values.py
      --tadah $<TARGET_FILE:tadah>
      --potential ${_lpv_pot}
      --dataset ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/${_lpv_db}
      --reference ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/${_lpv}
      --libc ${_qs_libc}
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/legacy_potential_values/${_lpv}
      --inexact-build ${_tadah_inexact_build} ${_lpv_forces} ${_lpv_inputs})
  set_tests_properties(tadah_legacy_potential_values_${_lpv} PROPERTIES
    LABELS mlip
    TIMEOUT 120
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()
# A value check whose tadah predict leaves a file unwritten fails, names
# the file, and prints the files that were written
# (legacy_potential_values/check_missing_file.py, with a stand-in for tadah
# that writes energy.pred alone). Before the fix: fails, each check ends in
# a traceback of the missing file and prints no file.
add_test(NAME tadah_value_checks_missing_file
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_missing_file.py
    --legacy ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_legacy_potential_values.py
    --legacy-reference ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/kr1
    --quickstart-check ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values/check_quickstart_values.py
    --quickstart ${PROJECT_SOURCE_DIR}/docs/source/quickstart
    --quickstart-reference ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values
    --libc ${_qs_libc}
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/value_checks_missing_file)
set_tests_properties(tadah_value_checks_missing_file PROPERTIES
  LABELS mlip
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
# The value checks are exact: each fails when one value of the reference set
# of the build's C library is changed in its 16th significant digit, and
# when the C library has no set, which it names
# (legacy_potential_values/check_sets_fail.py). Added in a build whose checks
# are exact (whose flags neither fuse multiply-adds nor use fast math).
# Before the fix: both fail, the checks take no option --libc.
if(NOT _tadah_inexact_build)
  add_test(NAME tadah_quickstart_values_sets
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_sets_fail.py
      --reference ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values
      --libc ${_qs_libc}
      --file forces_structure0.pred
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/quickstart_values_sets
      -- ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/quickstart_values/check_quickstart_values.py
      --tadah $<TARGET_FILE:tadah>
      --quickstart ${PROJECT_SOURCE_DIR}/docs/source/quickstart)
  add_test(NAME tadah_legacy_potential_values_kr1_sets
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_sets_fail.py
      --reference ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/kr1
      --libc ${_qs_libc}
      --file stress.pred
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/legacy_potential_values/kr1_sets
      -- ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/check_legacy_potential_values.py
      --tadah $<TARGET_FILE:tadah>
      --potential ${PROJECT_SOURCE_DIR}/docs/source/mlips/Tadah.Kr1
      --dataset ${CMAKE_CURRENT_SOURCE_DIR}/legacy_potential_values/kr.tadahdb
      --forces)
  set_tests_properties(tadah_quickstart_values_sets
                       tadah_legacy_potential_values_kr1_sets PROPERTIES
    LABELS mlip
    TIMEOUT 120
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()
# The frozen corpus of nested fits (solvers/tests/data/nested_fit_corpus):
# solvers/tests/nested_fit_corpus.py writes each input of the corpus of the
# writer (solvers/tests/data/nfptarget_corpus) with tadah_write_fitmode and its
# map of the written lines (--map), and rewrites what the corpus of the
# writer holds for it by that map and the names of the current grammar;
# tadah_nested_fit_corpus converts it again and requires the frozen corpus
# to be what the script writes, file for file (the cases [nested_fit_corpus]
# of test_solvers read each configuration with the parser of STAGE2 of tadah
# train and compare). A build with the module of nested fitting alone.
# Before the fix: fails, the program takes no option --map and the frozen
# corpus does not exist. In a build without NLopt's Luksan solvers
# (-DNLOPT_LUKSAN=OFF) an input whose target file names one must be refused
# as that build refuses it (--no-luksan, the docstring of the script).
# Before the fix: fails there, the writer refuses two inputs.
# In the MPI build (TADAH_SOLVERS_MPI) the writer initialises MPI as one
# rank, as tadah does: a target file with a PC_LAMMPS line creates a
# LAMMPS instance on MPI_COMM_SELF when it is read. Before the fix: fails
# in that build, the writer aborts on such an input ("MPI_Comm_rank()
# function was called before MPI_INIT").
if(TADAH_ENABLE_SOLVERS)
  set(_nested_fit_no_luksan "")
  if(NOT NLOPT_LUKSAN)
    set(_nested_fit_no_luksan --no-luksan)
  endif()
  add_test(NAME tadah_nested_fit_corpus
    COMMAND ${Python3_EXECUTABLE}
      ${PROJECT_SOURCE_DIR}/solvers/tests/nested_fit_corpus.py check
      --writer $<TARGET_FILE:tadah_write_fitmode> ${_nested_fit_no_luksan})
  set_tests_properties(tadah_nested_fit_corpus PROPERTIES
    LABELS docs
    TIMEOUT 600
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()

# ------------------------------------------------------------------
# 3. Doxygen input of the `docs` target (cmake/doxygen_input.cmake)
# ------------------------------------------------------------------
# The include/ trees of the configured modules only: HPO with
# TADAH_ENABLE_SOLVERS, never a bare "/include" from an empty source
# directory. The function cases use scratch directories; 'configured'
# checks this build's docs/Doxyfile.
set(_dx ${CMAKE_CURRENT_SOURCE_DIR}/doxygen_input/probe.cmake)
function(tadah_doxygen_input_test case regex)
  add_test(NAME tadah_doxygen_input_${case}
    COMMAND ${CMAKE_COMMAND}
      -DCASE=${case}
      -DFUNCTIONS=${PROJECT_SOURCE_DIR}/cmake/doxygen_input.cmake
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/doxygen_input/${case}
      -DDOXYFILE=${CMAKE_BINARY_DIR}/docs/Doxyfile
      -P ${_dx})
  set_tests_properties(tadah_doxygen_input_${case} PROPERTIES
    LABELS "cmake;docs"
    TIMEOUT 60)
  if(NOT "${regex}" STREQUAL "NONE")
    set_tests_properties(tadah_doxygen_input_${case} PROPERTIES
      PASS_REGULAR_EXPRESSION "${regex}")
  endif()
endfunction()
# nfp_off: also the status line that says why the Tadah.SOLVERS API is left out.
tadah_doxygen_input_test(nfp_off
  "so Tadah.SOLVERS is not part of the build\\)\n.*INPUT=\\[\"<W>/core/include\" \"<W>/models/include\" \"<W>/mlip/include\"\\]")
tadah_doxygen_input_test(nfp_on
  "INPUT=\\[\"<W>/core/include\" \"<W>/models/include\" \"<W>/mlip/include\" \"<W>/solvers/include\"\\]")
# CMake wraps a long error message: allow a line break between words.
tadah_doxygen_input_test(nfp_on_without_solvers
  "Tadah\\.SOLVERS[ \n]+is[ \n]+not[ \n]+configured")
tadah_doxygen_input_test(no_include
  "/models/include[ \n]+is[ \n]+not[ \n]+a[ \n]+directory")
tadah_doxygen_input_test(configured NONE)


# ------------------------------------------------------------------
# 4. Catch test discovery (cmake/testing), used by every Tadah module
# ------------------------------------------------------------------
add_subdirectory(catch_discovery)


# ------------------------------------------------------------------
# 5. Documentation build tools (docs/tools/tests)
# ------------------------------------------------------------------
# Unit tests of the docs input lookup (docs/source/config/source_locator.py),
# of the compatibility pages of earlier releases (docs/tools/legacy_routes.py
# and its table), of the labels of the published site, each of which must
# be on its page or in that table (docs/tools/published_labels.py and its
# list), of the table of where each documented fact lives
# (docs/tools/homes.py and homes.toml: each label on its page), of the
# configuration-keys and CLI page generators (docs/source/config/read_toml.py,
# docs/source/cli/generate_cli.py), of the ANNEAL key tables' generator
# (docs/source/config/read_anneal_keys.py, which needs Python 3.11 or later
# for tomllib), of the generators of the reference of the FITMODE block
# (docs/source/config/read_fitmode.py and read_solvers_registry.py; their cases
# on the pages read MLIP's and HPO's registries from the checkouts the docs
# build finds, and are skipped without one) and the :fit: roles
# (docs/tools/fit_domain.py),
# of the layout and structure rules of the build
# (docs/tools/nfp_checks.py), of the browser check of built pages
# (docs/tools/check_layout.py) and of the runs of the Nested Fitting pages
# (nfp_docs/check_nfp_run.py, doc_commands/doc_commands.py). They never use
# the network.
#
# Some cases need node, sphinx-build, a Chromium-family browser or the
# Python modules sphinx, sphinx_rtd_theme or yaml, and skip themselves when
# one is missing.
# unittest still exits 0 then, ending with "OK (skipped=N)";
# that run is reported as Skipped, not Passed, so a pass means every case
# ran. A failing run ends with "FAILED (...)" and stays a failure. "Ran 0
# tests" is a failure too (before Python 3.12 unittest exits 0 on it).
# No bytecode is written: the tests import modules from the source tree.
# NB: add_test() arguments must not contain ';' or be empty (MLIP's
# add_test() override; see catch_discovery/CMakeLists.txt).
add_test(NAME tadah_docs_tools
  COMMAND ${Python3_EXECUTABLE} -m unittest discover
    -s ${PROJECT_SOURCE_DIR}/docs/tools/tests -v)
# A browser page that never becomes ready fails in 30 s (check_layout.py).
set_tests_properties(tadah_docs_tools PROPERTIES
  LABELS docs
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1
  SKIP_REGULAR_EXPRESSION "\nOK \\(skipped=[0-9]+"
  FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

# The site's stylesheet in a headless browser: docs_layout/
# check_docs_layout.py builds a small project with the theme, theme options
# and stylesheets of docs/source/conf.py and checks it with
# docs/tools/check_layout.py at 1280, 1024, 900, 768 and 390 px. Code lines
# of 80 characters fit on desktop windows (1024 px and wider), also in a
# list inside a list and in a note; code wraps on narrower windows; tables,
# field lists, inline literals, display maths and images stay in the text
# column. A 120-character line must scroll at 1280 and 1024 px, which shows
# that the check sees an overflow. Skipped (77) without sphinx,
# sphinx_rtd_theme or a Chromium-family browser.
add_test(NAME tadah_docs_layout
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/docs_layout/check_docs_layout.py
    --docs-source ${PROJECT_SOURCE_DIR}/docs/source
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/docs_layout)
set_tests_properties(tadah_docs_layout PROPERTIES
  LABELS docs
  TIMEOUT 300
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# The Nested Fitting pages of the real site in a headless browser:
# docs_layout/check_site_layout.py builds the documentation as
# CONTRIBUTING.md describes -- Doxygen with this build's docs/Doxyfile, then
# sphinx-build -W --keep-going with its XML and the CORE and HPO sources of
# this build -- in the build tree, checks the compatibility pages of the
# built site with docs/tools/legacy_routes.py (each is the page its table,
# docs/tools/legacy_routes.toml, generates, and each of its destinations is
# a page of the site with the id it names), and checks every page under nfp/
# with docs/tools/check_layout.py at 1280, 1024, 900, 768 and 390 px; every
# page source under docs/source/nfp must be a built page.
# Before the fix: the compatibility check failed -- the build copied an
# hpo.html of its own (docs/source/_extra), which differs from the generated
# page, built hpo_examples.html as a page of the site, and nfp/overview, the
# destination of hpo.html, had no id nested-fitting. Skipped (77) without
# Doxygen, a Python module of docs/requirements.txt or a Chromium-family
# browser, and while docs/source/nfp holds no page. Without NFP the build
# does not configure HPO, and the docs build looks its sources up itself.
# The project looks for Doxygen after it adds this directory.
find_package(Doxygen QUIET)
set(_site_layout_args
  --docs-source ${PROJECT_SOURCE_DIR}/docs/source
  --doxyfile ${CMAKE_BINARY_DIR}/docs/Doxyfile
  --workdir ${CMAKE_CURRENT_BINARY_DIR}/docs_site
  --core-source ${Tadah.CORE_SOURCE_DIR})
if(DOXYGEN_EXECUTABLE)
  list(APPEND _site_layout_args --doxygen ${DOXYGEN_EXECUTABLE})
endif()
if(TADAH_ENABLE_SOLVERS)
  list(APPEND _site_layout_args --solvers-source ${Tadah.SOLVERS_SOURCE_DIR})
endif()
add_test(NAME tadah_docs_site_layout
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/docs_layout/check_site_layout.py
    ${_site_layout_args})
set_tests_properties(tadah_docs_site_layout PROPERTIES
  LABELS docs
  TIMEOUT 1800
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# The example of the Configuration File page (section "Common Usage", whose
# source is the header of docs/source/config/read_toml.py) against tadah:
# config_page/check_config_page_example.py runs the section's tadah command
# on a training configuration without its FITMODE block, which names the
# datasets, and checks that it exits with the status the section states
# and that each line the section quotes starts a line of its output.
# Before the fix: fails -- the section quoted "terminate called after
# throwing an instance of 'std::runtime_error'", "what():  Key not found:
# DBFILE" and "Aborted (core dumped)" and stated no exit status; tadah
# train prints "ERROR: The training configuration has no DBFILE: ..." and
# exits 1. Before tadah train refused a configuration without a FITMODE
# block: the section quoted that error, which the command no longer gives.
add_test(NAME tadah_docs_config_page_example
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/config_page/check_config_page_example.py
    --tadah $<TARGET_FILE:tadah>
    --page ${PROJECT_SOURCE_DIR}/docs/source/config/read_toml.py)
set_tests_properties(tadah_docs_config_page_example PROPERTIES
  LABELS docs
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 7b. The balance table of a fit
# ------------------------------------------------------------------
# cli_balance/check_fit_balance.py runs `tadah train` and `tadah hpo` on a
# tiny problem (no LAMMPS, no network): tadah train prints the table of its
# fit once, with the legend of its columns, and its potential's training
# record ends with the same lines (-v 0: printed nothing, recorded all the
# same);
# tadah hpo prints the table of best_pot.tadah once, at the end of the run,
# the table of its training record and of a retrain of it, and its BDUMP
# archives have none; a run killed by SIGKILL after its first best has the
# table in best_pot.tadah. Before the fix: no table, printed or recorded.
# With FIXINDEX pinning every coefficient, tadah train, the best_pot.tadah
# of tadah hpo and a retrain of it have the same none line (OALGO 1 and 3);
# the none line of M_KRR implementation 2, wrapped to 78 characters, is
# printed without the legend by tadah train and tadah hpo. Before the fix:
# tadah train wrote a table of 0 coefficients, tadah hpo none; tadah hpo
# printed the legend after a none line of more than one line.
# Each configuration of a plain fit that a case runs holds a FITMODE block
# and no key of it outside, and passes tadah train --dry-run. Before the
# conversion: config.train, pinned1.train, pinned3.train and krr2.train have
# their DBFILE line at the top level.
add_test(NAME tadah_fit_balance_train
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/cli_balance/check_fit_balance.py
    --tadah $<TARGET_FILE:tadah> --case train)
set_tests_properties(tadah_fit_balance_train PROPERTIES
  LABELS "train"
  TIMEOUT 300
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
foreach(_case pinned none)
  add_test(NAME tadah_fit_balance_${_case}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/cli_balance/check_fit_balance.py
      --tadah $<TARGET_FILE:tadah> --case ${_case}
      --nfp $<IF:$<BOOL:${TADAH_ENABLE_SOLVERS}>,ON,OFF>)
  set_tests_properties(tadah_fit_balance_${_case} PROPERTIES
    LABELS "train;solvers"
    TIMEOUT 300
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()
if(TADAH_ENABLE_SOLVERS)
  foreach(_case nfp nfp_killed)
    add_test(NAME tadah_fit_balance_${_case}
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_balance/check_fit_balance.py
        --tadah $<TARGET_FILE:tadah> --case ${_case})
    set_tests_properties(tadah_fit_balance_${_case} PROPERTIES
      LABELS "solvers"
      TIMEOUT 300
      ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  endforeach()
endif()


# ------------------------------------------------------------------
# 6. A nested fit stopped by a signal exits with 128 + the signal number
# ------------------------------------------------------------------
# cli_signal/check_nfp_signal.py runs a nested fit of `tadah train` on a
# tiny problem (no LAMMPS, no network), signals it once evaluations are on
# disk, and checks the exit status (130 SIGINT, 143 SIGTERM, 140 SIGUSR2),
# the journal trailer, best_pot.tadah and stage2_loss.tadah.
#
# cli_signal/check_nfp_second_signal.py signals the nested fit twice while a
# PC_LAMMPS script's long `run` is in progress: the first signal is
# announced and the evaluation goes on, the second ends tadah at once,
# killed by it, and under PC_ISOLATION PROCESS its workers with it. Before
# the fix: nothing announced, and the second signal did not end it (the
# check kills it after 20 s). The MPI build has no PROCESS workers.
if(TADAH_ENABLE_SOLVERS)
  foreach(_sig SIGINT SIGTERM SIGUSR2)
    add_test(NAME tadah_nested_exit_status_${_sig}
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_signal/check_nfp_signal.py
        --tadah $<TARGET_FILE:tadah> --signal ${_sig})
    set_tests_properties(tadah_nested_exit_status_${_sig} PROPERTIES
      LABELS "solvers;shutdown"
      TIMEOUT 300
      ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  endforeach()
  set(_second_signal_modes THREAD)
  if(NOT TADAH_SOLVERS_MPI)
    list(APPEND _second_signal_modes PROCESS)
  endif()
  foreach(_sig SIGINT SIGTERM)
    foreach(_mode IN LISTS _second_signal_modes)
      add_test(NAME tadah_nested_second_signal_${_sig}_${_mode}
        COMMAND ${Python3_EXECUTABLE}
          ${CMAKE_CURRENT_SOURCE_DIR}/cli_signal/check_nfp_second_signal.py
          --tadah $<TARGET_FILE:tadah> --signal ${_sig} --isolation ${_mode})
      set_tests_properties(tadah_nested_second_signal_${_sig}_${_mode} PROPERTIES
        LABELS "solvers;shutdown"
        TIMEOUT 300
        ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
    endforeach()
  endforeach()
endif()


# ------------------------------------------------------------------
# 8b. A nested fit when evaluations fail
# ------------------------------------------------------------------
# cli_failed_evaluations/check_nfp_failed_evaluations.py runs a nested fit
# of `tadah train` on a tiny problem (no LAMMPS, no network) whose
# evaluations fail. When none produced a usable loss (random_skip,
# gfs_throws) the run exits with status 1, says so on stderr and in the
# journal trailer, and writes no best_pot.tadah; DLIB:GFS reaches MAXEVAL
# (it used to crash, SIGSEGV).
# gfs_mixed starts with failures and ends as a successful run.
# fd_straddle: a failed evaluation in DLIB:BFGS's finite-difference stencil
# is not differenced, and the gradient takes the usable side (status 0);
# fd_inside: a start inside the failure region ends the search at its first
# gradient, after one evaluation; failscore_zero: FAILSCORE 0 is a startup
# error at its line.
if(TADAH_ENABLE_SOLVERS)
  set(_failed_evaluation_cases random_skip gfs_throws gfs_mixed fd_straddle
                               fd_inside failscore_zero)
  foreach(_case IN LISTS _failed_evaluation_cases)
    add_test(NAME tadah_nested_failed_evaluations_${_case}
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/cli_failed_evaluations/check_nfp_failed_evaluations.py
        --tadah $<TARGET_FILE:tadah> --case ${_case})
    set_tests_properties(tadah_nested_failed_evaluations_${_case} PROPERTIES
      LABELS "solvers"
      TIMEOUT 300
      ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  endforeach()
endif()


# ------------------------------------------------------------------
# 7. The CLI examples of the documentation
# ------------------------------------------------------------------
# One entry per page examples/<name> of the toctree of
# docs/source/examples.rst: cli_examples/check_cli_example.py runs the
# `tadah` commands of docs/source/examples/<name>.rst, in a scratch copy of
# examples/CLI/<name>, and checks their results, and that the README.rst
# of the directory gives the same commands and links the page. An example
# that runs `tadah hpo` is Skipped in a build without NFP.
set(_examples_rst ${PROJECT_SOURCE_DIR}/docs/source/examples.rst)
set(_examples_url https://tadah.readthedocs.io/latest/examples)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_examples_rst})
file(STRINGS ${_examples_rst} _cli_example_pages
  REGEX "^   examples/[a-z0-9_]+$")
if(NOT _cli_example_pages)
  message(FATAL_ERROR "${_examples_rst} lists no page examples/<name>")
endif()
if(TADAH_ENABLE_SOLVERS)
  set(_cli_example_nfp ON)
else()
  set(_cli_example_nfp OFF)
endif()
foreach(_page IN LISTS _cli_example_pages)
  string(REGEX REPLACE "^   examples/" "" _ex "${_page}")
  add_test(NAME tadah_cli_example_${_ex}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/cli_examples/check_cli_example.py
      --tadah $<TARGET_FILE:tadah>
      --page ${PROJECT_SOURCE_DIR}/docs/source/examples/${_ex}.rst
      --example ${PROJECT_SOURCE_DIR}/examples/CLI/${_ex}
      --url ${_examples_url}/${_ex}.html
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/cli_examples/${_ex}
      --nfp ${_cli_example_nfp})
  set_tests_properties(tadah_cli_example_${_ex} PROPERTIES
    LABELS examples
    TIMEOUT 900
    SKIP_RETURN_CODE 77
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()
# The commands of the CLI page (its section on the help): each must exit 0.
add_test(NAME tadah_cli_page_commands
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/cli_examples/check_cli_example.py
    --tadah $<TARGET_FILE:tadah>
    --page ${PROJECT_SOURCE_DIR}/docs/source/cli/cli.rst
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/cli_examples/cli_page
    --nfp ${_cli_example_nfp})
set_tests_properties(tadah_cli_page_commands PROPERTIES
  LABELS examples
  TIMEOUT 300
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 9b. The runs of the Nested Fitting pages (docs/source/nfp/files)
# ------------------------------------------------------------------
# One entry, tadah_nfp_<id> (label examples, and the labels its line adds,
# such as slow), per line of docs/source/nfp/files/manifest.txt:
# nfp_docs/check_nfp_run.py runs the `tadah` commands of the page's bash
# code blocks in a scratch copy of the files, checks that each exits 0 and
# writes its results, and compares the run with the expected.csv the page
# quotes, within the line's tolerances. A page that runs a nested fit
# (`tadah hpo`, or `tadah train` on a configuration with STRATEGY NFP) is
# Skipped in a build without NFP. `check_nfp_run.py --list` reads the
# manifest (a malformed line stops the configure step, naming it).
# `check_nfp_run.py --workers` reads the workers of each line (the largest
# WORKERS of a nested fit or THREADS of a target file its commands run, in
# the files at configure time; a file it cannot read stops the configure
# step): the entry is registered with that many PROCESSORS, so `ctest -j N`
# does not run more workers than N at once (tadah_nfp_processors, below).
# fitmode_writer/keep_nfp_run.py runs check_nfp_run.py for
# tadah_nfp_<id>, and keeps the files of each search that
# tadah_write_nested_<id> (9c) compares: the setup of its fixture.
set(_nfp_manifest ${PROJECT_SOURCE_DIR}/docs/source/nfp/files/manifest.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_nfp_manifest})
execute_process(
  COMMAND ${Python3_EXECUTABLE} -B
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_run.py --list ${_nfp_manifest}
  OUTPUT_VARIABLE _nfp_runs
  ERROR_VARIABLE _nfp_runs_error
  RESULT_VARIABLE _nfp_runs_result)
if(NOT _nfp_runs_result EQUAL 0)
  message(FATAL_ERROR "nfp_docs/check_nfp_run.py --list failed: ${_nfp_runs_error}")
endif()
string(REPLACE "\n" ";" _nfp_runs "${_nfp_runs}")
file(GLOB_RECURSE _nfp_files_configs CONFIGURE_DEPENDS
  ${PROJECT_SOURCE_DIR}/docs/source/nfp/files/*.train
  ${PROJECT_SOURCE_DIR}/docs/source/nfp/files/*.hpo
  ${PROJECT_SOURCE_DIR}/docs/source/nfp/files/*.arch
  ${PROJECT_SOURCE_DIR}/docs/source/nfp/*.rst
  ${PROJECT_SOURCE_DIR}/docs/source/nfp/*/*.rst)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${_nfp_files_configs})
execute_process(
  COMMAND ${Python3_EXECUTABLE} -B
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_run.py --workers ${_nfp_manifest}
  OUTPUT_VARIABLE _nfp_workers
  ERROR_VARIABLE _nfp_workers_error
  RESULT_VARIABLE _nfp_workers_result)
if(NOT _nfp_workers_result EQUAL 0)
  message(FATAL_ERROR
    "nfp_docs/check_nfp_run.py --workers failed: ${_nfp_workers} ${_nfp_workers_error}")
endif()
string(REPLACE "\n" ";" _nfp_workers "${_nfp_workers}")
# Whether tadah links MKL (the LAPACK libraries of the build).
set(_tadah_nfp_mkl OFF)
if("${LAPACK_LIBRARIES}" MATCHES "mkl")
  set(_tadah_nfp_mkl ON)
endif()
# The searches of a build whose flags fuse multiply-adds or use fast math
# (_tadah_inexact_build) can end elsewhere, so a result that differs from
# the page is listed and does not fail the run (check_nfp_run.py,
# --inexact-build).
foreach(_run IN LISTS _nfp_runs)
  if(_run STREQUAL "")
    continue()
  endif()
  string(REPLACE "|" ";" _run "${_run}")
  list(GET _run 0 _id)
  list(GET _run 1 _labels)
  list(GET _run 2 _timeout)
  string(REPLACE "," ";" _labels "${_labels}")
  math(EXPR _ctest_timeout "${_timeout} + 120")
  # The CPUs of the run: the workers of the largest search of the line.
  set(_processors "")
  foreach(_w IN LISTS _nfp_workers)
    if(_w MATCHES "^${_id}\\|([1-9][0-9]*)$")
      set(_processors ${CMAKE_MATCH_1})
    endif()
  endforeach()
  if(_processors STREQUAL "")
    message(FATAL_ERROR "nfp_docs/check_nfp_run.py --workers: no workers for ${_id}")
  endif()
  add_test(NAME tadah_nfp_${_id}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/keep_nfp_run.py
      --manifest ${_nfp_manifest} --id ${_id}
      --tadah $<TARGET_FILE:tadah>
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/nfp_docs/${_id}
      --nfp ${_cli_example_nfp}
      --inexact-build ${_tadah_inexact_build})
  set_tests_properties(tadah_nfp_${_id} PROPERTIES
    LABELS "${_labels}"
    TIMEOUT ${_ctest_timeout}
    SKIP_RETURN_CODE 77
    PROCESSORS ${_processors}
    FIXTURES_SETUP tadah_nfp_${_id}
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  # The tolerances of a line hold for a build whose BLAS rounds otherwise.
  # In a build with MKL, a line without slow (a short variant, or a page
  # whose run is short) runs a second time with MKL on its compatible code
  # path (MKL_CBWR=COMPATIBLE, the kernels of a processor without AVX),
  # which rounds otherwise than the default path of this processor:
  # tadah_nfp_<id>_mkl_compatible, labels examples and slow.
  if(_tadah_nfp_mkl AND NOT "slow" IN_LIST _labels)
    add_test(NAME tadah_nfp_${_id}_mkl_compatible
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_run.py
        --manifest ${_nfp_manifest} --id ${_id}
        --tadah $<TARGET_FILE:tadah>
        --workdir ${CMAKE_CURRENT_BINARY_DIR}/nfp_docs/${_id}_mkl_compatible
        --nfp ${_cli_example_nfp}
        --inexact-build ${_tadah_inexact_build})
    set_tests_properties(tadah_nfp_${_id}_mkl_compatible PROPERTIES
      LABELS "examples;slow"
      TIMEOUT ${_ctest_timeout}
      SKIP_RETURN_CODE 77
      PROCESSORS ${_processors}
      ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;MKL_CBWR=COMPATIBLE")
  endif()
endforeach()

# tadah_nfp_unit4_short_range: the potential of the nested fit of tutorial
# unit 4, which tadah_nfp_unit4 (its fixture) keeps, has a dimer energy
# that rises at every step of 0.02 Å from its minimum down to r = 1.0 Å,
# and a bcc energy per atom that rises so from its minimum down to
# a = 2.0 Å, with tadah predict (nfp_docs/check_short_range.py), and the
# points of the curves that the page of the unit shows (short_range.csv)
# within their tolerances, which a build that rounds otherwise
# (_tadah_inexact_build) lists as differing without failing. Skipped in a
# build without NFP. Without the core and the compressed bcc cells of the
# unit it fails: the dimer energy of the potential falls from 1.48 Å
# inwards, and its bcc energy from a = 2.28 Å.
add_test(NAME tadah_nfp_unit4_short_range
  COMMAND ${Python3_EXECUTABLE} -B
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_short_range.py
    --tadah $<TARGET_FILE:tadah>
    --potential ${CMAKE_CURRENT_BINARY_DIR}/nfp_docs/unit4/snap/1/pot_nfp.tadah
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/nfp_docs/unit4_short_range
    --table ${PROJECT_SOURCE_DIR}/docs/source/nfp/files/tutorial/unit4/short_range.csv
    --nfp ${_cli_example_nfp}
    --inexact-build ${_tadah_inexact_build})
set_tests_properties(tadah_nfp_unit4_short_range PROPERTIES
  LABELS examples
  TIMEOUT 300
  SKIP_RETURN_CODE 77
  FIXTURES_REQUIRED tadah_nfp_unit4
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_nfp_processors: each tadah_nfp_<id> entry (and its _mkl_compatible
# twin) has PROCESSORS equal to the largest WORKERS of a nested fit or
# THREADS of a target file that the commands of its line run, 1 when none
# sets more (nfp_docs/check_nfp_processors.py reads `ctest
# --show-only=json-v1` of this build and the files of the manifest).
# Before the fix: fails for anneal_pt_full, asa and unit6, whose runs use 4,
# 4 and 2 workers and had one CPU.
add_test(NAME tadah_nfp_processors
  COMMAND ${Python3_EXECUTABLE} -B
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_processors.py
    --ctest ${CMAKE_CTEST_COMMAND} --build ${CMAKE_BINARY_DIR}
    --manifest ${_nfp_manifest})
set_tests_properties(tadah_nfp_processors PROPERTIES
  LABELS docs
  TIMEOUT 300
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# ------------------------------------------------------------------
# 9c. The searches of the Nested Fitting pages, written as one configuration
# ------------------------------------------------------------------
# The writer of a configuration reads the target file and the validation
# configuration of a nested fit with the module of nested fitting, which
# tadah_write_fitmode links in a build with it. One entry,
# tadah_write_nested_<id> (the labels of tadah_nfp_<id>), per line of the
# manifest: fitmode_writer/check_write_nested.py runs the commands of the
# line in a copy of the files. The pages run each nested fit as tadah train
# on one configuration; fitmode_writer/three_files keeps the three files of
# today that each was written from (searches.txt names them). Each such
# command runs as the nested fit of its three files (the fit of tadah hpo,
# tadah_nested_three_files below), after tadah_write_fitmode
# has written from them the lines of the page's configuration; a tadah hpo
# command of a page runs as tadah train on the configuration that
# tadah_write_fitmode writes from its three files. After each search the
# test requires the tables and best potential that the search of the page
# wrote: in the run of tadah_nfp_<id> (9b) before it, which kept them, or,
# without one (a run of the tests that leaves it out), in a second copy
# where the script runs the line's commands as the page gives them. A kept
# run is read once, and one of a line that failed fails the test. The
# fixture tadah_nfp_<id> runs tadah_nfp_<id> first, also when
# tadah_write_nested_<id> is selected alone: in a run that holds both, each
# search of the line runs once as the page gives it. The timeout is that of
# the second case. Skipped in a build without NFP. Before the fix: fails,
# the program takes no target file; then, the pages ran tadah hpo on three
# files, and the test held no configuration of a page to the writer's text.
# The three files of a search run by tadah_nested_three_files, a program of
# the test tree that is not installed: their nested fit as tadah hpo runs
# it, without the command (nested_without_command.h).
#
# A build that compiles the code of the nested fit with link-time
# optimisation (INTERPROCEDURAL_OPTIMIZATION, or its value for the build
# type, of tadah, of tadah_nested_three_files or of a library of Tadah!
# that they link) and with the flags of TADAH_ENABLE_FAST_MATH that the
# build applies (TADAH_FAST_MATH_FLAGS) gives each of the two programs its
# own copy of that code, inlined in its own way, whose sums -ffast-math may
# reorder otherwise: the two sides of a search part in the last bits of a
# sum, and a search can turn that into another table. In such a build the
# side of the page runs in tadah_nested_three_files too, by its form
# `train` (check_write_nested.py, --one-program ON): both sides run the
# same machine code, and the tables are compared as text as in any other
# build. Before the fix: a build with both (GCC 15, -march=native on a
# processor with AVX-512) failed tadah_write_nested_gradient_observable at
# line 3 of stage2_loss.tadah (1.176607e+02 from tadah, 1.176606e+02 from
# the three files).
set(_nested_three_files)
if(TADAH_ENABLE_SOLVERS)
  add_executable(tadah_nested_three_files fitmode_writer/nested_three_files.cpp)
  target_link_libraries(tadah_nested_three_files PRIVATE
    tadah::compile_options
    tadah.solvers)
  set(_nested_three_files --nested $<TARGET_FILE:tadah_nested_three_files>)
  set(_nested_lto OFF)
  string(TOUPPER "${CMAKE_BUILD_TYPE}" _nested_build_type)
  foreach(_target tadah tadah_nested_three_files tadah.solvers tadah.lammps
                  tadah.mlip tadah.md tadah.models tadah.core)
    if(NOT TARGET ${_target})
      continue()
    endif()
    get_target_property(_ipo ${_target} INTERPROCEDURAL_OPTIMIZATION)
    if(_nested_build_type)
      get_target_property(_ipo_type ${_target}
                          INTERPROCEDURAL_OPTIMIZATION_${_nested_build_type})
      if(NOT _ipo_type STREQUAL "_ipo_type-NOTFOUND")
        set(_ipo "${_ipo_type}")
      endif()
    endif()
    if(_ipo)
      set(_nested_lto ON)
    endif()
  endforeach()
  get_property(_nested_fast GLOBAL PROPERTY TADAH_FAST_MATH_FLAGS)
  if(_nested_lto AND _nested_fast)
    list(APPEND _nested_three_files --one-program ON)
  endif()
endif()
foreach(_run IN LISTS _nfp_runs)
  if(_run STREQUAL "")
    continue()
  endif()
  string(REPLACE "|" ";" _run "${_run}")
  list(GET _run 0 _id)
  list(GET _run 1 _labels)
  list(GET _run 2 _timeout)
  string(REPLACE "," ";" _labels "${_labels}")
  math(EXPR _ctest_timeout "2 * ${_timeout} + 120")
  add_test(NAME tadah_write_nested_${_id}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/check_write_nested.py
      --manifest ${_nfp_manifest} --id ${_id}
      --tadah $<TARGET_FILE:tadah>
      --writer $<TARGET_FILE:tadah_write_fitmode>
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/write_nested/${_id}
      --nfp-run ${CMAKE_CURRENT_BINARY_DIR}/nfp_docs/${_id}
      --three-files ${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/three_files
      ${_nested_three_files}
      --nfp ${_cli_example_nfp})
  set_tests_properties(tadah_write_nested_${_id} PROPERTIES
    LABELS "${_labels}"
    TIMEOUT ${_ctest_timeout}
    SKIP_RETURN_CODE 77
    FIXTURES_REQUIRED tadah_nfp_${_id}
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()
# The two scripts of these tests, with a fake tadah and a fake writer
# (fitmode_writer/test_check_write_nested.py): one run of tadah_nfp_<id>
# and tadah_write_nested_<id> runs each search of the line once, with tadah
# hpo or the nested fit of its three files, also a short variant's and the seed of METHOD WARM of another line,
# with a kept run of tadah_nfp_<id> (read once) and without one (the
# searches run in check_write_nested.py); a written configuration that
# gives another table fails, and so does tadah_write_nested_<id> after a
# kept run of tadah_nfp_<id> that failed. With --one-program ON the side of
# the page of a configuration runs in the program of the three files, a
# kept run aside, where a tadah that rounds otherwise would fail the
# comparison. Before the fix: fails, keep_nfp_run.py does not exist.
add_test(NAME tadah_write_nested_scripts
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/fitmode_writer/test_check_write_nested.py -v)
set_tests_properties(tadah_write_nested_scripts PROPERTIES
  LABELS examples
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# The shipped files themselves (nfp_docs/check_nfp_files.py):
# tadah_nfp_files_static reads them and runs nothing -- every file is at
# most 1 MiB, and every DFT value of a target file or a configuration (a
# --varloss target, a PC_OBSERVABLE --target) equals dft_reference.csv,
# every target file that runs a search sets THREADS and every
# configuration of a nested fit WORKERS, and the page of the Ta data gives
# the counts of the datasets and the reference values the files hold;
# tadah_nfp_files_check
# runs `tadah hpo --check` with the arguments of every `tadah hpo` command,
# and `tadah train --dry-run` with those of every `tadah train` command, of
# the manifest's pages, and fails on a target file or a configuration that
# no page runs and on an architecture file (*.arch) that none of them
# includes. The second is Skipped (77) in a build without NFP.
add_test(NAME tadah_nfp_files_static
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_files.py static
    --files ${PROJECT_SOURCE_DIR}/docs/source/nfp/files
    --data-page ${PROJECT_SOURCE_DIR}/docs/source/nfp/tutorial/ta_data.rst)
set_tests_properties(tadah_nfp_files_static PROPERTIES
  LABELS docs
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
add_test(NAME tadah_nfp_files_check
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/nfp_docs/check_nfp_files.py check
    --manifest ${_nfp_manifest}
    --tadah $<TARGET_FILE:tadah>
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/nfp_files_check
    --nfp ${_cli_example_nfp})
set_tests_properties(tadah_nfp_files_check PROPERTIES
  LABELS "docs;examples"
  TIMEOUT 900
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 8. The Quick Start potential (docs/source/quickstart)
# ------------------------------------------------------------------
# A guard against a stale shipped potential: quickstart/check_quickstart_pot.py
# retrains docs/source/quickstart/pot.tadah, in scratch copies of the
# directory, with `tadah train -c config.train`, and checks that the
# potential has the keys of the shipped one and predicts the same energies,
# forces and stresses on db.predict. In a build whose flags fuse
# multiply-adds or use fast math (--inexact-build ON) the values of a grid
# generator (SGRID2B GEOM ...) are compared within the bound of their
# roundings. (The LAMMPS run of the page, in.ml, is the test_tadah case
# "quickstart: ...".)
add_test(NAME tadah_quickstart_reproduces_pot
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/quickstart/check_quickstart_pot.py
    --tadah $<TARGET_FILE:tadah>
    --quickstart ${PROJECT_SOURCE_DIR}/docs/source/quickstart
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/quickstart_pot
    --inexact-build ${_tadah_inexact_build})
set_tests_properties(tadah_quickstart_reproduces_pot PROPERTIES
  LABELS examples
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# Numbers of the Quick Start potential and of fits of its data
# (quickstart/check_quickstart_numbers.py), each within half a unit of its
# last digit: the seven the page quotes (the RMSEs of tadah predict -A and
# four bcc lattice constants), and ten it does not quote, which pin the
# potential's physics (bcc and fcc Ta, a dimer, the lambda of LAMBDA -1).
# (The numbers of its LAMMPS runs are the test_tadah cases "quickstart:
# ...".)
add_test(NAME tadah_quickstart_numbers
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/quickstart/check_quickstart_numbers.py
    --tadah $<TARGET_FILE:tadah>
    --quickstart ${PROJECT_SOURCE_DIR}/docs/source/quickstart
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/quickstart_numbers)
set_tests_properties(tadah_quickstart_numbers PROPERTIES
  LABELS examples
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 9. Header self-containment (tadah_add_header_check)
# ------------------------------------------------------------------
# tadah_headers (label headers): every header of include/ compiles on its
# own and twice in a row, with the include directories, definitions and
# options of the tadah executable. Each module checks its own library the
# same way (<library>_headers). Before the fix: passes as well (a pin: no
# header of include/ failed when the check was added).
tadah_add_header_check(tadah)

# The function itself: each case configures header_check/project, which
# brings in this build's build support, and runs
# its header checks (see header_check/check_header_check.cmake). Before
# the fix (a build support without the function): every case fails at its
# configure step ('Unknown CMake command "tadah_add_header_check"').
# private_entry: a header of include/ that includes a header of the second
# HEADER_DIRS entry, a directory PRIVATE to the library (as CORE's
# generated/ is), fails. Before that fix: it passed, because every
# HEADER_DIRS entry was on the include path of every header's check.
# refusals: each refusal of the function stops the configure step with its
# message (an unexpected argument, no such target, an ALIAS or IMPORTED
# target, HEADER_DIRS without a value, an entry that is not a directory or
# has no header, the same relative path in two entries). Before the fix:
# passes as well (a pin of refusals the function had from the start).
# TADAH_HEADER_CHECK_JOBS: bad builds on one process, so its good headers
# compile only if the build keeps going past the failed ones; good builds
# on the physical cores (the default); refusals include a value that is
# not a number of processes. Before that fix: the variable was not read,
# so bad's entry ran on every physical core ('probe_headers --parallel:
# '20', expected '1'') and compiled its good headers whether the build
# kept going or not, and no value was refused.
foreach(_case good bad private_dir private_entry new_header refusals)
  add_test(NAME tadah_header_check_${_case}
    COMMAND ${CMAKE_COMMAND}
      -DCASE=${_case}
      -DTADAH_CMAKE_DIR=${PROJECT_SOURCE_DIR}/cmake
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/header_check/${_case}
      "-DGENERATOR=${CMAKE_GENERATOR}"
      -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
      -DCXX=${CMAKE_CXX_COMPILER}
      -DCTEST=${CMAKE_CTEST_COMMAND}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/header_check/check_header_check.cmake)
  set_tests_properties(tadah_header_check_${_case} PROPERTIES
    LABELS cmake
    TIMEOUT 300)
endforeach()

# tadah_cmake_minimum_features: the repository states one minimum CMake,
# the cmake_minimum_required() of the root CMakeLists.txt, and no CMake file
# of it needs a newer one (cmake_minimum/check_cmake_features.py, which has
# the table of what CMake added later). Every CMakeLists.txt, *.cmake and
# *.cmake.in outside vendored code is read: the build files of the modules,
# the build support, the LAMMPS integration, the scripts of the tests and
# the throw-away projects they write. Each cmake_minimum_required() states
# that minimum, and no file uses a command, option, keyword, test property
# or generator expression that CMake added after it, and no *.cmake file
# defines a function or macro with the name of a CMake command (CMake 3.20
# refuses that in a script run with cmake -P). Before the fix: the two
# catch_discovery scripts defined add_test and set_tests_properties (6
# places), and before the fix of the minimum: 24
# places -- 21 that state another minimum than the root's 3.15 (3.12 in md
# and lammps, 3.16 and 3.19 in the tests, 3.20 in the LAMMPS integration
# and one script of solvers, 3.24 in solvers and its other scripts) and three uses
# of a newer CMake in solvers (OVERRIDE_FIND_PACKAGE and cmake --fresh, 3.24;
# the test property ENVIRONMENT_MODIFICATION, 3.22).
add_test(NAME tadah_cmake_minimum_features
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake_minimum/check_cmake_features.py
    ${PROJECT_SOURCE_DIR})
set_tests_properties(tadah_cmake_minimum_features PROPERTIES
  LABELS cmake
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_from_chars: no source needs the floating-point std::from_chars,
# which libc++ has since version 20 only. from_chars/check_from_chars.py
# compiles the syntax of each source of the build that names from_chars,
# with the options of compile_commands.json and with that function deleted
# (from_chars/integer_from_chars.h); a call where __cpp_lib_to_chars says
# that the library has it passes. tadah_from_chars_tool: the script on a
# throw-away tree, which must report exactly the planted calls. Before the
# fix: fails on solvers/src/strict_parse.cpp ("use of deleted function").
# The generators other than Makefiles and Ninja write no
# compile_commands.json.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
    AND CMAKE_GENERATOR MATCHES "Makefiles|Ninja")
  add_test(NAME tadah_from_chars
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/from_chars/check_from_chars.py
      ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
  add_test(NAME tadah_from_chars_tool
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/from_chars/check_from_chars.py
      --self-test ${CMAKE_CURRENT_BINARY_DIR}/from_chars
      ${CMAKE_CXX_COMPILER})
  set_tests_properties(tadah_from_chars tadah_from_chars_tool PROPERTIES
    LABELS cmake
    PROCESSORS 4
    TIMEOUT 600
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()


# ------------------------------------------------------------------
# 10. The tadah executable without TADAH_ENABLE_SOLVERS
# ------------------------------------------------------------------
# A build with NFP (the default) links tadah with HPO; a build with
# -DTADAH_ENABLE_SOLVERS=OFF links it with tadah.mlip alone. tadah_without_nfp_links builds the second from
# the first's sources (without_nfp/CMakeLists.txt: tadah_without_nfp, not
# part of `all`) and runs it (without_nfp/check_without_nfp.cmake):
# `--version` prints the version, `--tadah-pc-worker`, the PC_ISOLATION
# worker entry, is an unknown argument, and `tadah hpo` is refused naming
# TADAH_ENABLE_SOLVERS. In a build without NFP the tadah target is that
# executable (tadah_version_matches_blueprint runs it).
# Before the fix: main() called tadah::solvers::pc_worker_main in every build,
# so the link failed ("undefined reference to
# `tadah::solvers::pc_worker_main(int, char**)'") and a build without NFP had
# no tadah. Before the refusal was added: `tadah hpo` said
# "EngineFactory::create: No engine found for HPO".
if(TADAH_ENABLE_SOLVERS)
  add_subdirectory(without_nfp)
  cmake_host_system_information(RESULT _wn_jobs QUERY NUMBER_OF_PHYSICAL_CORES)
  if(NOT _wn_jobs GREATER 0)
    set(_wn_jobs 1)
  endif()
  add_test(NAME tadah_without_nfp_links
    COMMAND ${CMAKE_COMMAND}
      -DBUILD_DIR=${CMAKE_BINARY_DIR}
      -DCONFIG=$<CONFIG>
      -DJOBS=${_wn_jobs}
      -DEXE=$<TARGET_FILE:tadah_without_nfp>
      -DVERSION=${TADAH_VERSION_FULL}
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/without_nfp/work
      -P ${CMAKE_CURRENT_SOURCE_DIR}/without_nfp/check_without_nfp.cmake)
  # It builds in this build tree, as the header checks do: one at a time.
  set_tests_properties(tadah_without_nfp_links PROPERTIES
    LABELS cmake
    TIMEOUT 900
    PROCESSORS ${_wn_jobs}
    RESOURCE_LOCK tadah_header_check)
  # tadah_without_nfp_tests: test_tadah as a build without NFP compiles it
  # (without_nfp/CMakeLists.txt: test_tadah_without_nfp, not part of `all`)
  # builds, and its [not-built] cases, which only such a build compiles,
  # pass (without_nfp/check_tests_without_nfp.cmake). Pins that every test
  # source compiles without TADAH_ENABLE_SOLVERS: a helper defined inside an
  # #ifdef TADAH_ENABLE_SOLVERS block and used outside it stops the build.
  # Before the fix: the build failed ("'pot_key' was not declared in this
  # scope", tests/test_tadah_cli_exit_status.cpp), so a build with
  # -DBUILD_TESTING=ON and NFP OFF had no test_tadah.
  add_test(NAME tadah_without_nfp_tests
    COMMAND ${CMAKE_COMMAND}
      -DBUILD_DIR=${CMAKE_BINARY_DIR}
      -DCONFIG=$<CONFIG>
      -DJOBS=${_wn_jobs}
      -DEXE=$<TARGET_FILE:test_tadah_without_nfp>
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/without_nfp/tests_work
      -P ${CMAKE_CURRENT_SOURCE_DIR}/without_nfp/check_tests_without_nfp.cmake)
  set_tests_properties(tadah_without_nfp_tests PROPERTIES
    LABELS cmake
    TIMEOUT 1800
    PROCESSORS ${_wn_jobs}
    RESOURCE_LOCK tadah_header_check)
endif()


# ------------------------------------------------------------------
# 11. Text check (tadah_add_text_check)
# ------------------------------------------------------------------
# tadah_text and tadah_cmake_text (label text): no line of the text files
# of this repository, or of the build support this build uses (cmake/),
# carries a person's initials, a reference to co-workers, a decision
# attributed to the code's owner, the name of an AI tool, a note kept
# outside the repository or filler wording
# (cmake/testing/tadah_text_check.cmake lists the rules and the files
# read). Each module checks its own directory the same way
# (<library>_text). Before the fix: tadah_text fails, 108 lines (97 with
# a person's initials, 6 decision notes, 4 workspace notes and .gitignore's
# entry for an AI tool's state directory); the entry of the build support
# fails, 2 lines (that entry and its comment in a .gitignore it had).
tadah_add_text_check(tadah)
tadah_add_text_check(tadah_cmake ROOT ${_TADAH_CMAKE_DIR})

# The function and its script, on throw-away trees and a throw-away project
# (text_check/check_text_check.cmake lists the cases: a clean tree, a line
# breaking each rule, the one address of the development host that
# published text may name, the skipped directories and files, a line split by a
# ';', a git work tree's ignored and untracked files, the refusals of the
# script and of the function). Before the fix: passes as well (the check's
# own test). The git cases need git (GIT); without it the script says
# "git cases not run".
find_package(Git QUIET)
add_test(NAME tadah_text_check_tool
  COMMAND ${CMAKE_COMMAND}
    -DTADAH_CMAKE_DIR=${PROJECT_SOURCE_DIR}/cmake
    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/text_check
    "-DGENERATOR=${CMAKE_GENERATOR}"
    -DCTEST=${CMAKE_CTEST_COMMAND}
    "-DGIT=${GIT_EXECUTABLE}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/text_check/check_text_check.cmake)
set_tests_properties(tadah_text_check_tool PROPERTIES
  LABELS cmake
  TIMEOUT 300)

# tadah_dropped_library_names (label text): no file of the repository, its
# vendored code and test data included, names the nonlinear least-squares
# library that the build once fetched or the linear-algebra library that
# came with it, in any case, in its text or its path
# (library_names/check_library_names.py says which files and words it
# reads, and holds the names in pieces; it checks its rule on lines of its
# own first: "eigenvalue" and "eigen-energy" name no library). Before the
# change: fails, 509 lines (the build files, the sources, the tests, the
# documentation, the changelog and the vendored adapters).
add_test(NAME tadah_dropped_library_names
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/library_names/check_library_names.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_dropped_library_names PROPERTIES
  LABELS text
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_retired_build_names (label text): no file of the repository but
# the refusal of the retired build options, its test and the CHANGELOG uses
# a retired name of an option, a compile definition, the library or a
# diagnostic variable of the optional module, which nothing defines
# (retired_names/check_build_names.py says which). Before the change: fails,
# 546 lines of the build files, the sources, the tests and the pages.
add_test(NAME tadah_retired_build_names
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/retired_names/check_build_names.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_retired_build_names PROPERTIES
  LABELS text
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_internal_names (label text): the optional module is the directory
# solvers and the namespace tadah::solvers, and the nested fit it runs NFP:
# no file lies in a directory of its earlier name, no file or directory has
# it in its name, no line of a text file names a path through such a
# directory (the include path among them) or the namespace of that name,
# no build file gives a target a name that holds it, and no word of a line
# holds it (a class, a function, a variable, a file, a test, a header
# guard), nor names it alone in the code of a source, a Catch2 tag or a
# CTest label, but the words the script keeps with the reason
# (retired_names/check_internal_names.py; it checks its rules on cases of
# its own first). Before the change: fails, 126 files and directories and
# 9025 lines of 440 files; before the directory was renamed, the directory
# of the module, 80 lines that name a path into it and 8 build targets;
# before the namespace and the include path were renamed, the include
# directory and 3839 lines of 349 files.
add_test(NAME tadah_internal_names
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/retired_names/check_internal_names.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_internal_names PROPERTIES
  LABELS text
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_retired_message_terms (label text): no message of the C++ sources
# of the nested-fit module (solvers/src and solvers/include, without the headers
# generated from its registry), and no text that tadah explain prints for
# the keys of FITMODE (mlip/src/fitmode_texts_gen.cpp), uses a retired
# term of nested fitting:
# `tadah hpo`, the target file, the validation configuration, HPO, search
# parameter, search space, search for a run of the solver, box, optimiser
# or top-level key, in place of the solver, its algorithm, the fitted
# values and their bounds, or a key that a FITMODE block names otherwise
# (OPTIM, OPTIM_SCALE, OALGO, GRAD_STRATEGY, THREADS, LOG_HP), in place of
# the FIT line, SCALE, the algorithm of stage 1, GRADIENT, WORKERS and
# LOG_ABOVE (retired_names/check_message_terms.py says which
# strings are messages, and which code only a stage without a FITMODE
# block runs, whose messages name its files and are not read; it checks
# its rule on cases of its own first). The messages of the other modules
# and of the program (mlip, core, models, src), and those of the headers
# that the registry of the module generates, name none of tadah hpo,
# --hpotarget, the target file, a search parameter or an optimiser, but
# the texts the script names with the reason. No message names a class, a function or a
# file by the name the module had before it was renamed, and the configure
# status lines of the module's CMake files and of the Doxygen input name
# none of them either (fails before that change, 7 terms in 4 files).
# Before the change: fails, 353
# terms in the messages of 38 files; before the texts of tadah explain
# were reworded, 196 terms in them; before the other modules were read, 6
# terms in the messages of 3 files of them.
add_test(NAME tadah_retired_message_terms
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/retired_names/check_message_terms.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_retired_message_terms PROPERTIES
  LABELS text
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_licence_lines (label text): every source file of Tadah! (C, C++,
# Python, CMake, shell, JavaScript, style sheets and make files, and their
# .in templates) starts with the line that names its licence,
# LGPL-2.1-or-later, after its #! line if it has one, and has no copyright
# line of its own; the two files of the pair style, which hold LAMMPS code,
# name GPL-2.0-only and keep the lines of the header of LAMMPS; no
# third-party file (the directories named external, the Catch2 files of
# cmake/testing, two snippets under docs/) starts with the line of Tadah!
# or has lost the notice it came with, and their licence files are there;
# LICENSE and LICENSE.GPL-2.0 are the two texts, no directory holds another
# text, and CITATION.cff, README.md, the licence page of the documentation
# and the LAMMPS package state the licences, with one copyright line in
# README.md and the same holders in docs/source/conf.py
# (licence_lines/check_licence_lines.py lists the rules and the files).
# It reads the files git tracks, and nothing else that lies in the tree (a
# build directory, a directory of downloaded sources); a source tree that
# is no git work tree, such as a release archive, is Skipped (77).
# Before the change: fails, 1307 lines (1290 source files without the line,
# a corrupted word in the header of LAMMPS of the two files of the pair
# style, and the texts and statements of GPL-3.0).
# tadah_licence_lines_tool: the script on a throw-away git repository that
# passes and on the same with one rule broken at a time; each must give
# exactly its lines, and files that git does not track none.
add_test(NAME tadah_licence_lines
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/licence_lines/check_licence_lines.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
add_test(NAME tadah_licence_lines_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/licence_lines/check_licence_lines.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/licence_lines
    --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_licence_lines tadah_licence_lines_tool PROPERTIES
  LABELS text
  TIMEOUT 120
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_third_party_notices (label text): each directory under a directory
# named external and each source that a build fetches
# (cmake/TadahSources.cmake) has its entry in the table of notices,
# cmake/third_party_notices.cmake, with its licence files; the entries of
# the LAMMPS package are the third-party directories export/manifest takes
# in, and export/package/THIRD-PARTY-NOTICES.txt is what the table writes
# for them; the same check names a third-party directory, a source, a
# licence file and a package directory added without its entry
# (notices/check_notices.py). Reads the files git tracks; another tree is
# Skipped (77). Before the change: fails, no table (the install wrote no
# notices).
add_test(NAME tadah_third_party_notices
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/notices/check_notices.py
    --source ${PROJECT_SOURCE_DIR} --cmake ${CMAKE_COMMAND}
    --work ${CMAKE_CURRENT_BINARY_DIR}/notices --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_third_party_notices PROPERTIES
  LABELS text
  TIMEOUT 120
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 12. Layering of the prediction side (core, models, md, lammps)
# ------------------------------------------------------------------
# tadah_layering_includes (label layering; reads the sources, needs no
# build): no header or source of core, models, md or lammps includes a
# header of a directory above its own -- the order is core, models, md,
# lammps, and mlip, solvers and the application (src/, include/ and external/
# at the root) lie above all four -- so the four build without the rest.
# The tests of a module and the code under its external/ are not checked
# (layering/check_layering.py says how an include is looked up). Before
# the test: passes as well (a pin: no such include when it was added).
# tadah_layering_check_tool: the script on a throw-away tree with includes
# of each kind, allowed and not; it must report exactly the planted ones.
add_test(NAME tadah_layering_includes
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/layering/check_layering.py
    ${PROJECT_SOURCE_DIR})
add_test(NAME tadah_layering_check_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/layering/check_layering.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/layering)
set_tests_properties(tadah_layering_includes tadah_layering_check_tool PROPERTIES
  LABELS layering
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_registry_scope (label text; reads the sources, needs no build): each
# definition of tadah::core::Registry<...>::registry stands in a namespace
# that encloses the class template. GCC accepts another namespace, Clang
# stops the build at it (registry_scope/check_registry_scope.py). Before the
# fix: fails, 16 definitions in seven files of models, mlip and md.
# tadah_registry_scope_tool: the script on a throw-away tree; it must report
# exactly the planted places.
add_test(NAME tadah_registry_scope
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/registry_scope/check_registry_scope.py
    --source ${PROJECT_SOURCE_DIR} --git ${GIT_EXECUTABLE})
add_test(NAME tadah_registry_scope_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/registry_scope/check_registry_scope.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/registry_scope
    --git ${GIT_EXECUTABLE})
set_tests_properties(tadah_registry_scope tadah_registry_scope_tool PROPERTIES
  LABELS text
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_clang_reads (where a clang++ is installed, whatever compiler builds):
# Clang reads the sources that hold a form GCC alone accepts, a registry
# defined in a namespace that does not enclose it or a lambda that captures
# a structured binding (clang_reads/check_clang_reads.py, with the options of
# compile_commands.json); the tests are not read. Before the fix: fails on
# nine sources, the seven of the registries, models/src/d_mjoin.cpp and
# solvers/src/asa_options.cpp. tadah_clang_reads_tool: the script on a
# throw-away tree, which must report exactly the planted sources.
find_program(TADAH_CLANGXX NAMES clang++ DOC "Clang for tadah_clang_reads")
mark_as_advanced(TADAH_CLANGXX)
if(TADAH_CLANGXX AND CMAKE_GENERATOR MATCHES "Makefiles|Ninja")
  add_test(NAME tadah_clang_reads
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/clang_reads/check_clang_reads.py
      --source ${PROJECT_SOURCE_DIR} --build ${CMAKE_BINARY_DIR}
      --clang ${TADAH_CLANGXX} --git ${GIT_EXECUTABLE})
  add_test(NAME tadah_clang_reads_tool
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/clang_reads/check_clang_reads.py
      --self-test ${CMAKE_CURRENT_BINARY_DIR}/clang_reads
      --clang ${TADAH_CLANGXX})
  set_tests_properties(tadah_clang_reads tadah_clang_reads_tool PROPERTIES
    LABELS cmake
    PROCESSORS 4
    TIMEOUT 900
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()


# tadah_potential_format: every potential file of the tree (a data file
# with a WEIGHTS line) begins with the format line POTENTIAL_FORMAT 1, but
# the files that potential_format/check_potential_format.py lists with
# their reasons: potentials of an earlier release, the inputs of the tests
# of their refusal and of tadah upgrade; the Ta-dah! files of the published
# potentials; the seed of HPO's target files, read as a training
# configuration. tadah_potential_format_tool: the script on a throw-away
# tree. Before the change: fails, 26 files (the three published potentials
# of Tadah!, the Quick Start and API example potentials and 21 potentials of
# the tests).
add_test(NAME tadah_potential_format
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/potential_format/check_potential_format.py
    ${PROJECT_SOURCE_DIR})
add_test(NAME tadah_potential_format_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/potential_format/check_potential_format.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/potential_format)
set_tests_properties(tadah_potential_format tadah_potential_format_tool
  PROPERTIES
  TIMEOUT 120
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_tracked_cache (label layering): no file under a .cache directory
# is tracked by git (editor caches hold paths of the machine that made
# them); skipped when the source is not a git work tree.
# tadah_tracked_cache_tool: the script on a throw-away repository.
add_test(NAME tadah_tracked_cache
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tracked_cache/check_tracked_cache.py
    ${PROJECT_SOURCE_DIR})
add_test(NAME tadah_tracked_cache_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tracked_cache/check_tracked_cache.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/tracked_cache)
set_tests_properties(tadah_tracked_cache tadah_tracked_cache_tool PROPERTIES
  LABELS layering
  SKIP_RETURN_CODE 77
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 13. A module directory configured on its own
# ------------------------------------------------------------------
# tadah_module_alone_<module> (label cmake), one entry per module directory:
# `cmake -S <module> -B <build>` from the repository is a supported build.
# module_alone/check_module_alone.cmake configures the directory, without
# building it, in a scratch build directory: the configure step succeeds,
# and its cache names cmake/ of this repository as the build support and
# the directories of this repository as the sources of the module and of
# every module it builds on. The module's build file copied out of the
# repository is refused, with the message that names the cmake/ it did not
# find. The configure steps read the initial cache that
# solvers_write_scratch_preset() writes here from this build's cache
# (solvers/tests/scratch_preset/scratch_preset.cmake: the compilers
# and hints, the source directory of every dependency, nothing downloaded,
# no tests). solvers is configured in a build with TADAH_ENABLE_SOLVERS only: such
# a build has the LAMMPS and the dependencies its configure step needs.
# Before the fix (a build file that names a directory without
# TadahRepository.cmake): the entry of that module, and of every module
# that builds on it, fails at its configure step ("... is built from inside
# the Tadah! repository ... TadahRepository.cmake is not there").
include(${PROJECT_SOURCE_DIR}/solvers/tests/scratch_preset/scratch_preset.cmake)
set(_module_alone_dir ${CMAKE_CURRENT_BINARY_DIR}/module_alone)
solvers_write_scratch_preset(${_module_alone_dir}/preset.cmake)
set(_module_alone_modules core models mlip md lammps)
if(TADAH_ENABLE_SOLVERS)
  list(APPEND _module_alone_modules solvers)
endif()
foreach(_module IN LISTS _module_alone_modules)
  add_test(NAME tadah_module_alone_${_module}
    COMMAND ${CMAKE_COMMAND}
      -DMODULE=${_module}
      -DREPOSITORY=${PROJECT_SOURCE_DIR}
      -DPRESET=${_module_alone_dir}/preset.cmake
      "-DGENERATOR=${CMAKE_GENERATOR}"
      -DWORK_DIR=${_module_alone_dir}/${_module}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/module_alone/check_module_alone.cmake)
  set_tests_properties(tadah_module_alone_${_module} PROPERTIES
    LABELS cmake
    TIMEOUT 300)
endforeach()


# ------------------------------------------------------------------
# 14. The LAMMPS package (export/)
# ------------------------------------------------------------------
# export/write_package.py writes the package for LAMMPS users, the pair
# style with the parts of core, models and md it is built from, out of this
# repository as export/manifest lists it (tests/export/check_export.py says
# what each test checks).
# tadah_export_writer: the script on a throw-away repository; a manifest
# with an entry of each kind gives the expected tree, and a pattern that
# matches no file, with the other wrong inputs, stops it.
# tadah_export_builds_lammps (also slow): writes the package into the build
# tree, configures the LAMMPS sources (below) with it as a user
# does, in a build directory of its own, and builds the LAMMPS library with
# the pair style; fails when a step fails or reads a file of this repository
# outside the written tree. It is one build of the library without other
# packages, Debug: about a minute (46 to 66 s measured, on 12 to 20
# processes).
# tadah_export_configures_lammps: the same without the build step (4 s), in
# every run of the tests: a build file of the package that reads a file the
# package does not hold stops it. Before the manifest: no package to build.
# The two need the LAMMPS sources, and are not added without them: those of
# TADAH_LAMMPS_DIR, or, in a build with nested fitting that names none, the
# LAMMPS release that its configure step downloaded (the global property
# TADAH_LAMMPS_SOURCES, set by solvers/CMakeLists.txt).
get_property(_lammps_sources GLOBAL PROPERTY TADAH_LAMMPS_SOURCES)
if(NOT _lammps_sources)
  set(_lammps_sources "${TADAH_LAMMPS_DIR}")
endif()
add_test(NAME tadah_export_writer
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/export/check_export.py tool
    --work ${CMAKE_CURRENT_BINARY_DIR}/export/writer)
set_tests_properties(tadah_export_writer PROPERTIES
  LABELS export
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
if(NOT EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  message(STATUS "The tests tadah_export_*_lammps are not added: "
                 "TADAH_LAMMPS_DIR='${TADAH_LAMMPS_DIR}' holds no LAMMPS sources")
else()
  cmake_host_system_information(RESULT _export_jobs QUERY NUMBER_OF_PHYSICAL_CORES)
  if(NOT _export_jobs GREATER 0)
    set(_export_jobs 1)
  endif()
  foreach(_case configure build)
    add_test(NAME tadah_export_${_case}s_lammps
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/export/check_export.py ${_case}
        --lammps ${_lammps_sources}
        --work ${CMAKE_CURRENT_BINARY_DIR}/export/${_case}
        --cmake ${CMAKE_COMMAND}
        --generator ${CMAKE_GENERATOR}
        --cxx ${CMAKE_CXX_COMPILER}
        --jobs ${_export_jobs})
  endforeach()
  set_tests_properties(tadah_export_configures_lammps PROPERTIES
    LABELS export
    TIMEOUT 300
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  set_tests_properties(tadah_export_builds_lammps PROPERTIES
    LABELS "export;slow"
    TIMEOUT 1800
    PROCESSORS ${_export_jobs}
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()


# ------------------------------------------------------------------
# 15. The installed headers of the libraries
# ------------------------------------------------------------------
# tadah_installed_headers (label cmake): a program that uses the libraries
# is compiled against the install prefix, which holds the headers and not
# the source tree. installed_headers/check_installed_headers.py installs
# this build to a scratch prefix and compiles one source file that includes
# every installed header of core, models and mlip, the modules whose
# headers the install writes (tadah_install_contents, section 16b), with
# <prefix>/include as the one include directory. Before the fix: fails with
# "tadah/mlip/dataset_readers/vasp_vasprun_reader.h:6:10: fatal error:
# RapidXml/rapidxml.hpp: No such file or directory" -- the header included
# the XML parser of mlip/external, which is not installed.
set(_installed_headers_modules core models mlip)
add_test(NAME tadah_installed_headers
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/installed_headers/check_installed_headers.py
    --cmake ${CMAKE_COMMAND}
    --build-dir ${CMAKE_BINARY_DIR}
    --config=$<CONFIG>
    --cxx ${CMAKE_CXX_COMPILER}
    --work-dir ${CMAKE_CURRENT_BINARY_DIR}/installed_headers
    ${_installed_headers_modules})
set_tests_properties(tadah_installed_headers PROPERTIES
  LABELS cmake
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_installed_headers_template_id (label headers; reads the sources,
# needs no build): no header of those modules writes a constructor or a
# destructor of a class template with a template-id (`Matrix<T>()` for
# `Matrix()`), which is not valid C++20 and for which GCC 14 and later warn
# in every source that includes the header, a user's program too.
# installed_headers/check_template_id.py compiles one source file that
# includes every header of include/ of the three modules with
# -Werror=template-id-cdtor; the include path is those directories and
# toml11, whose headers the install writes beside them. A compiler without
# the warning (GCC before 14, Clang) checks nothing: the test is Skipped
# (77) and says so. Before the fix: fails with GCC 14 or later, with
# "tadah/core/maths.h:53:24: error: template-id not allowed for constructor
# in C++20 [-Werror=template-id-cdtor]" and the same for line 54 (the two
# constructors of Matrix_Base).
add_test(NAME tadah_installed_headers_template_id
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/installed_headers/check_template_id.py
    --cxx ${CMAKE_CXX_COMPILER}
    --source ${PROJECT_SOURCE_DIR}
    --work-dir ${CMAKE_CURRENT_BINARY_DIR}/installed_headers_template_id
    --include ${PROJECT_SOURCE_DIR}/core/external/toml11
    ${_installed_headers_modules})
set_tests_properties(tadah_installed_headers_template_id PROPERTIES
  LABELS headers
  TIMEOUT 120
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_openmp_off_pragmas (label headers; reads the sources, needs no
# build): a build with -DTADAH_ENABLE_OPENMP=OFF prints no warning for a
# `#pragma omp` ("ignoring #pragma omp", -Wunknown-pragmas with GCC), in a
# source of those modules or in a header of them, which a user's program
# includes too. openmp_off/check_omp_pragmas.py compiles, without the OpenMP
# flag and with that warning made an error, one source file that includes
# every header of include/ of the three modules and each source of their
# src/ that holds a `#pragma omp`; the include path is as for the test
# above. A compiler without such a warning is Skipped (77) and says so.
# Before the fix: fails with "dm_mEAD.hpp:391: error: ignoring '#pragma omp
# simd' [-Werror=unknown-pragmas]", the same for dm_poly.hpp, dm_blip.cpp
# and dm_ead.cpp (pragmas outside `#ifdef _OPENMP`).
add_test(NAME tadah_openmp_off_pragmas
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/openmp_off/check_omp_pragmas.py
    --cxx ${CMAKE_CXX_COMPILER}
    --source ${PROJECT_SOURCE_DIR}
    --work-dir ${CMAKE_CURRENT_BINARY_DIR}/openmp_off_pragmas
    --include ${PROJECT_SOURCE_DIR}/core/external/toml11
    ${_installed_headers_modules})
set_tests_properties(tadah_openmp_off_pragmas PROPERTIES
  LABELS headers
  TIMEOUT 120
  SKIP_RETURN_CODE 77
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)


# ------------------------------------------------------------------
# 16. The default build type
# ------------------------------------------------------------------
# tadah_default_build_type (label cmake): a build configured without
# CMAKE_BUILD_TYPE gets the build type its configure step prints, Release.
# default_build_type/check_default_build_type.cmake configures the
# repository, without building it, in a scratch build directory, from the
# initial cache of section 13 less CMAKE_BUILD_TYPE (nothing downloaded)
# and without Nested Fitting: the configure step prints the build type
# once, the cache holds it, and every compile command of a source of the
# repository holds its flags. Only a single-config generator that writes compile commands
# (Unix Makefiles, Ninja) has a default build type to check.
# Before the fix: fails -- the configure step printed "CMAKE_BUILD_TYPE not
# set; defaulting to RelWithDebInfo" four times, and the cache held Release,
# which the build file of Gemmi had set (the compile commands held
# "-O3 -DNDEBUG", not "-O2 -g -DNDEBUG").
get_property(_build_type_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _build_type_multi AND CMAKE_GENERATOR MATCHES "Makefiles|Ninja")
  add_test(NAME tadah_default_build_type
    COMMAND ${CMAKE_COMMAND}
      -DREPOSITORY=${PROJECT_SOURCE_DIR}
      -DPRESET=${_module_alone_dir}/preset.cmake
      "-DGENERATOR=${CMAKE_GENERATOR}"
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/default_build_type
      -P ${CMAKE_CURRENT_SOURCE_DIR}/default_build_type/check_default_build_type.cmake)
  set_tests_properties(tadah_default_build_type PROPERTIES
    LABELS cmake
    TIMEOUT 300)
endif()


# ------------------------------------------------------------------
# 16b. The default build and its install
# ------------------------------------------------------------------
# default_build/check_default_build.py (its text says what each case
# checks). The configures start from the initial cache of section 13 less
# the options under test, in scratch directories, with HOME a scratch
# directory; nothing is downloaded.
# tadah_default_build_configure (label cmake; a build with nested fitting
# whose initial cache names LAMMPS sources): without options the cache holds
# TADAH_ENABLE_SOLVERS, TADAH_ENABLE_OPENMP ON, TADAH_SOLVERS_MPI,
# TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH OFF and the prefix
# ~/.local, the LAMMPS library has OpenMP and no MPI, the configure warns
# once that ~/.local/bin is not on PATH and its closing table names the
# commands of the Installation page, neither the output nor the help of
# TADAH_ENABLE_SOLVERS names `tadah hpo`, and no other CMake warning is at a
# file of the repository (with CMake 4.0 and later: none for the CMake 3.5
# that toml11 asks for); a prefix given is kept, no CMake warning is at a
# file of the repository, and with
# TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH every source of Tadah! and
# of the LAMMPS library built here is compiled with -march=native,
# -ffast-math and -fno-finite-math-only (without them, none), no other
# source (but a test program compiled with -ffast-math on purpose, which
# keeps -ffast-math alone in both), and no link line holds -ffast-math.
# tadah_default_build_no_openmp (label cmake): a compiler without OpenMP
# stops the configure with one error that names -DTADAH_ENABLE_OPENMP=OFF,
# and configures with it.
# tadah_default_build_docs_only (label cmake): the configure of the
# documentation host (-DTADAH_BUILD_DOCS_ONLY=ON) passes with downloads on
# and the network closed, and adds nothing of LAMMPS, dlib or NLopt.
# tadah_default_build_no_doxygen (label cmake): without Doxygen the
# configure passes, for the programs and for the documentation alone, and its
# closing table and the target docs, which fails, say that the target needs
# Doxygen. Before the fix: fails, the table names the command and the target
# runs its settings file ("Permission denied").
# tadah_default_build_retired (label cmake): each build option that another
# name replaced (RETIRED_OPTIONS of default_build/check_default_build.py)
# stops the configure, before a module is added, with one error that names
# the option that replaces it with that value and the -U that removes the
# old one from the cache; with that -U the configure passes. Before the
# change: fails, each configure passes.
# tadah_default_build_value_checks (label cmake): a configure without
# options gives every test that takes --inexact-build, the value checks
# among them, OFF, and one with -march=x86-64-v3 (where the compiler takes
# it) or -ffast-math in CMAKE_CXX_FLAGS gives each ON. Before the fix:
# fails, both gave OFF.
# tadah_install_contents (label cmake): this build installed to an empty
# prefix holds tadah, the libraries of core, models and mlip with their
# headers, the headers of toml11, and in share/doc/tadah LICENSE and the
# notices of the parts of other software this build compiles (each named,
# with its licence and its licence texts, and none other; each third-party
# file that the objects of the build were compiled from and whose text
# asks a binary copy for its notice has its holders named there), and
# nothing else; the install warns
# once when the bin of the prefix is not on PATH, and not when it is.
# Before the fix: NFP and OpenMP were OFF and the prefix CMake's
# /usr/local, nothing warned, the table named `make install` and
# `cmake ..`, -march=native reached the sources of tadah alone (with FMA,
# which changed results) and -ffast-math none, a configure for the
# documentation took the defaults of the build, and the install wrote
# Gemmi's program, library and headers,
# Boost's headers, the CMake package files of the modules and, with nested
# fitting, the libraries and headers of HPO, MD and the libraries HPO
# fetched; and it wrote no licence and no notices of the parts of other
# software compiled into tadah and the libraries. Before the notice of
# the random number generator of NLopt: fails, "mt19937ar.c, compiled into
# what the install writes, asks for its notice in a binary copy, and the
# notices do not name its holder Makoto Matsumoto".
# Before CMAKE_POLICY_VERSION_MINIMUM was set for toml11 (core/
# CMakeLists.txt): with CMake 4.2, both configures printed "CMake
# Deprecation Warning at core/external/toml11/CMakeLists.txt:1
# (cmake_minimum_required)".
# Before the build named nested fitting by tadah train: the case configure
# fails, the closing table and the help of TADAH_ENABLE_SOLVERS name
# `tadah hpo`.
# Before TADAH_ENABLE_FAST_MATH compiled what TADAH_MARCH_NATIVE reaches:
# the option was removed, with a warning, and no source had -ffast-math.
set(_default_build_dir ${CMAKE_CURRENT_BINARY_DIR}/default_build)
set(_default_build_cases no_openmp docs_only no_doxygen retired value_checks)
if(TADAH_ENABLE_SOLVERS AND EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  list(APPEND _default_build_cases configure)
endif()
foreach(_case IN LISTS _default_build_cases)
  add_test(NAME tadah_default_build_${_case}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/default_build/check_default_build.py
      ${_case}
      --preset ${_module_alone_dir}/preset.cmake
      --work ${_default_build_dir}/${_case}
      --cmake ${CMAKE_COMMAND}
      --ctest ${CMAKE_CTEST_COMMAND}
      "--generator=${CMAKE_GENERATOR}"
      --cxx ${CMAKE_CXX_COMPILER}
      "--cxx-flags=${CMAKE_CXX_FLAGS}")
  set_tests_properties(tadah_default_build_${_case} PROPERTIES
    LABELS cmake
    TIMEOUT 600
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()
add_test(NAME tadah_install_contents
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/default_build/check_default_build.py
    install
    --build-dir ${CMAKE_BINARY_DIR}
    --config=$<CONFIG>
    --work ${_default_build_dir}/install
    --cmake ${CMAKE_COMMAND})
set_tests_properties(tadah_install_contents PROPERTIES
  LABELS cmake
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah_install_scripts (label cmake): the build directories of the software
# that this build compiles from the sources of others (the global property
# TADAH_INSTALL_NOTHING_DIRS: Gemmi, nlohmann/json, toml11 and, with nested
# fitting, dlib, NLopt and LAMMPS) each hold an install script
# without a command (default_build/check_install_scripts.cmake), so that the
# install writes nothing of them with a CMake that runs the install script
# of an excluded directory (3.20) as with one that does not (the newer CMake
# of the other jobs). Before the fix: fails -- the scripts held the install
# rules of each (_deps/gemmi-build/cmake_install.cmake installed Gemmi's
# program, which the build does not compile, and with CMake 3.20
# `cmake --install` stopped at "file INSTALL cannot find
# .../_deps/gemmi-build/gemmi").
get_property(_install_nothing_dirs GLOBAL PROPERTY TADAH_INSTALL_NOTHING_DIRS)
add_test(NAME tadah_install_scripts
  COMMAND ${CMAKE_COMMAND} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/default_build/check_install_scripts.cmake
    ${_install_nothing_dirs})
set_tests_properties(tadah_install_scripts PROPERTIES
  LABELS cmake
  TIMEOUT 60)


# ------------------------------------------------------------------
# 17. The LAMMPS library that a build with nested fitting compiles
# ------------------------------------------------------------------
# lammps_library/check_lammps_library.py (its text says what each case
# checks). Every configure starts from the initial cache of section 13 (the
# compilers, hints and dependency sources of this build; nothing is
# downloaded but by the case release), in a scratch directory, with the
# LAMMPS sources of section 14 (TADAH_LAMMPS_DIR, or the release that this
# build downloaded) or, in the cases sources and release, with none.
# tadah_lammps_library_configure (label cmake): a configure without
# TADAH_LAMMPS_LIB, twice, against a configure that compiles no LAMMPS and
# one of LAMMPS alone: the build type, the install prefix and the compile
# options of Tadah!'s sources stay those of Tadah!, the sources of LAMMPS
# keep the options of LAMMPS' own build (MPI and OpenMP as Tadah!'s
# options, a package option of the configure line), and the configure prints
# no table of the pair style's module (its `make test`); HPO configured
# alone and a configure with TADAH_SOLVERS_MPI=ON (where this machine has MPI) give the
# LAMMPS sources the options of LAMMPS' own build with OpenMP off and MPI
# off or on.
# tadah_lammps_library_build (also slow): the same with OpenMP, then the
# build: no `lmp`, `tadah train` runs a nested fit whose loss LAMMPS
# computes with the pair style, and the install holds nothing of LAMMPS.
# tadah_lammps_library_refusals (label cmake): the combinations of shared
# and static libraries that do not work stop the configure step, each with
# its message, before a dependency is fetched.
# tadah_lammps_library_sources (label cmake): the release and the six other
# libraries are named in one place of the build files
# (cmake/TadahSources.cmake), each an archive with its checksum, which no
# other build file names; TADAH_LAMMPS_DIR, TADAH_LAMMPS_LIB and
# TADAH_SOURCES_DIR are declared once and the help text of TADAH_LAMMPS_DIR
# names a source tree; a configure
# that names no LAMMPS, with the network forbidden (downloads off; no
# connection; an archive of other content, with downloads on and off),
# stops with one message that names -DTADAH_LAMMPS_DIR, and what the next
# configure step does as it does it, and leaves no archive and no LAMMPS
# sources.
# tadah_lammps_library_release (labels slow and network: it downloads the
# release, about 150 MB, unless its build tree holds it from an earlier
# run): a configure that names no LAMMPS compiles the LAMMPS library from
# the downloaded sources, and their version is the release that the build
# files name.
# tadah_lammps_library_release_sources (label cmake): the check of the case
# release sorts the compiled files without a configure: a patched copy,
# <build>/ml-tadah-patched/src/<file>, counts as src/<file> of the release;
# a file outside the release, and a patched copy beside the file it
# replaces, fail. Before the fix: fails, the copy was a file outside the
# release.
# Before the one place: the case sources fails, the release is named in
# solvers/cmake/solvers_lammps_sources.cmake and each library in its module.
# Before the download: both fail, the release named in no build file and
# every configure that names no LAMMPS stopped with "TADAH_LAMMPS_DIR names
# no directory", whatever the network. Before the message of a wrong archive
# took FETCHCONTENT_FULLY_DISCONNECTED into account: the case sources fails,
# its message with downloads off said that the next configure step
# downloads the archive again.
# Before the fix: every case fails, the first two at their first configure
# ("TADAH_LAMMPS_LIB is not specified"); the third because a static build
# given a shared LAMMPS library passes the configure step, and the two
# shared builds stop only after the dependencies are fetched (without a
# library, with "TADAH_LAMMPS_LIB is not specified"). Before HPO alone
# was covered: its LAMMPS library had OpenMP, LAMMPS' own choice.
# tadah_lammps_library_shared (label cmake): a shared Tadah! build with a
# shared LAMMPS library gives `tadah` a run path to that library's
# directory, and its install writes the library of nested fitting as
# libtadah.solvers.so; the static libraries that its shared ones link are
# compiled as position-independent code. Before the fix: fails, the run path
# held no such directory (the library was imported as a static one). Before
# the name libtadah.solvers: fails, the install wrote the library under the
# name of its directory. Before boost_iostream had -fPIC: fails. And the link
# line of libtadah.solvers names the libraries of Tadah! that liblammps loads,
# whether it uses them or not. Before it did: fails, and
# tadah_shared_install_solvers with GCC 15 (libtadah.md came from the build
# directory of LAMMPS).
# tadah_lammps_library_needs (label cmake): a static LAMMPS library named
# with TADAH_LAMMPS_LIB is linked with the JPEG, PNG and zlib libraries
# that the CMakeCache.txt beside it names for LAMMPS' JPEG and PNG support,
# and with none of a support that is off; the configure step says what it
# found, and what TADAH_LAMMPS_LIBS names where it found nothing; with a
# cache of LAMMPS' own configure, `tadah` links what LAMMPS' own program
# links of the three. Before the fix: fails, the link line of `tadah`
# holds none of them.
# tadah_lammps_library_fragments (label cmake): the check's reading of the
# link line gives the same absolute file paths for a code model written
# with them absolute and one written relative to the build directory, the
# form of CMake 3.20 (a reply of the file API written by the check, so that
# every CMake is covered). Before the fix: fails for the relative form (the
# case needs failed with CMake 3.20).
# tadah_lammps_library_fits (label cmake): a static LAMMPS library named
# with TADAH_LAMMPS_LIB whose CMakeCache.txt beside it says that it does not
# fit the build (MPI and TADAH_SOLVERS_MPI, OpenMP and TADAH_ENABLE_OPENMP, the
# pair style: BUILD_MPI, BUILD_OMP, PKG_ML-TADAH) stops the configure step
# before a dependency is fetched, with one message that names the options
# that resolve it; a library that fits, and one with no such cache, pass,
# and the configure step says whether it checked. Before the check: fails,
# every such configure passes (but the one with TADAH_SOLVERS_MPI=ON, which
# stops on the name of the library), and the link of `tadah` failed at the
# end of the build.
if(TADAH_ENABLE_SOLVERS AND EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  cmake_host_system_information(RESULT _ll_jobs QUERY NUMBER_OF_PHYSICAL_CORES)
  if(NOT _ll_jobs GREATER 0)
    set(_ll_jobs 1)
  endif()
  # The configure case also configures with TADAH_SOLVERS_MPI=ON where this
  # machine has MPI.
  find_package(MPI QUIET COMPONENTS CXX)
  set(_ll_mpi "")
  if(MPI_CXX_FOUND)
    set(_ll_mpi --mpi)
  endif()
  set(_ll_cases configure build refusals shared needs fragments fits
      sources release release_sources)
  foreach(_case IN LISTS _ll_cases)
    add_test(NAME tadah_lammps_library_${_case}
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/lammps_library/check_lammps_library.py
        ${_case}
        --preset ${_module_alone_dir}/preset.cmake
        --lammps ${_lammps_sources}
        --work ${CMAKE_CURRENT_BINARY_DIR}/lammps_library/${_case}
        --cmake ${CMAKE_COMMAND}
        "--generator=${CMAKE_GENERATOR}"
        --jobs ${_ll_jobs}
        ${_ll_mpi})
  endforeach()
  set_tests_properties(tadah_lammps_library_configure
                       tadah_lammps_library_refusals
                       tadah_lammps_library_shared
                       tadah_lammps_library_needs
                       tadah_lammps_library_fragments
                       tadah_lammps_library_fits
                       tadah_lammps_library_release_sources
                       tadah_lammps_library_sources PROPERTIES
    LABELS cmake
    TIMEOUT 600
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  set_tests_properties(tadah_lammps_library_release PROPERTIES
    LABELS "cmake;slow;network"
    TIMEOUT 1800
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  set_tests_properties(tadah_lammps_library_build PROPERTIES
    LABELS "cmake;slow"
    TIMEOUT 3600
    PROCESSORS ${_ll_jobs}
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()


# ------------------------------------------------------------------
# 18. A build machine without network (TADAH_SOURCES_DIR)
# ------------------------------------------------------------------
# tadah_sources_dir_fill (label cmake): the work of the command that fills
# the directory, cmake/fetch_sources.cmake, for one source
# (tadah_fill_source(), cmake/TadahSources.cmake), on archives made by the
# check and served from file:// addresses: an archive is downloaded,
# checked and unpacked, and removed; a tree that is there with its checksum
# is left as it is; a tree of another release is replaced; an archive saved
# in the directory is unpacked without a download; an archive of another
# checksum and a failed download stop the command with one message each
# (sources_dir/check_fill_source.cmake). Before the command: fails, it
# does not exist.
# tadah_sources_dir_configure (label cmake; a build with nested fitting,
# which has the sources of the five): the case sources_dir of
# lammps_library/check_lammps_library.py. A directory made as the command
# leaves it, of the source trees of this build (FetchContent_GetProperties()
# of the four libraries, and the LAMMPS sources of section 14); the command
# on it changes nothing; a configure with nested fitting from it,
# with the initial cache of section 13 less every source it names and with
# downloads on, passes with every proxy of the environment naming a proxy
# that records each request: it takes every source from the directory and
# nothing tries to download; a tree of another release and a tree that is
# not there stop the configure step with their messages, in a new build
# tree and in the one of that passing configure; another directory named at
# its next configure gives every source. Before the trees named at an
# earlier configure were checked again: fails, the configures of that build
# tree pass and keep the trees of the first.
add_test(NAME tadah_sources_dir_fill
  COMMAND ${CMAKE_COMMAND}
    -DREPOSITORY=${PROJECT_SOURCE_DIR}
    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/sources_dir/fill
    -P ${CMAKE_CURRENT_SOURCE_DIR}/sources_dir/check_fill_source.cmake)
set_tests_properties(tadah_sources_dir_fill PROPERTIES
  LABELS cmake
  TIMEOUT 120)
if(TADAH_ENABLE_SOLVERS AND EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  include(FetchContent)
  set(_sd_trees "")
  foreach(_sd_name gemmi json dlib nlopt)
    FetchContent_GetProperties(${_sd_name})
    list(APPEND _sd_trees --tree "${_sd_name}=${${_sd_name}_SOURCE_DIR}")
  endforeach()
  add_test(NAME tadah_sources_dir_configure
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/lammps_library/check_lammps_library.py
      sources_dir
      --preset ${_module_alone_dir}/preset.cmake
      --lammps ${_lammps_sources}
      --work ${CMAKE_CURRENT_BINARY_DIR}/sources_dir/configure
      --cmake ${CMAKE_COMMAND}
      "--generator=${CMAKE_GENERATOR}"
      ${_sd_trees})
  set_tests_properties(tadah_sources_dir_configure PROPERTIES
    LABELS cmake
    TIMEOUT 900
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()


# ------------------------------------------------------------------
# 19. pair_style tadah in a LAMMPS compiled with fast math
# ------------------------------------------------------------------
# tadah_pair_style_fast_math (labels slow and fast_math: two LAMMPS builds
# at -O3; the nightly run, not the pipeline of a merge request):
# fast_math/check_fast_math.py (its text says what it checks) builds `lmp`
# with the pair style from the LAMMPS sources of section 14 as a user does,
# once with -O3 and once with -O3 -ffast-math, runs one potential of each
# kind that the pair style reads (each kernel, and the published Tadah!Kr2
# and Tadah!N2) on a fixed configuration in both, prints the largest
# relative differences of the energy, the forces and the virial, and fails
# when one is beyond the tolerance it states (measured first). Only with a
# compiler that takes -ffast-math (GCC, Clang); Intel's compilers are not
# tested. Before the test: nothing compared the pair style under fast math.
# tadah_pair_style_fast_math_self_check (label fast_math, every run of the
# tests; no LAMMPS): the script's judgement on made-up results stops on a
# NaN or an infinity in a case after the first, in a force or virial
# component after the first, and fails on a case beyond the tolerance
# followed by one within it. Before the fix: a NaN there passed. It also
# checks, without LAMMPS, that the potential of every case begins with the
# format line, which pair_coeff requires, and that a failed LAMMPS run stops
# the script with the case, the build and the end of the run's log.lammps.
# Before that fix: a case read a potential of an earlier release, which
# pair_coeff refuses, and the failed run printed neither its case nor its
# log, as the runs write no screen output.
add_test(NAME tadah_pair_style_fast_math_self_check
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/fast_math/check_fast_math.py --self-check)
set_tests_properties(tadah_pair_style_fast_math_self_check PROPERTIES
  LABELS fast_math
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
if(EXISTS "${_lammps_sources}/cmake/CMakeLists.txt"
   AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
  cmake_host_system_information(RESULT _fm_jobs QUERY NUMBER_OF_PHYSICAL_CORES)
  if(NOT _fm_jobs GREATER 0)
    set(_fm_jobs 1)
  endif()
  add_test(NAME tadah_pair_style_fast_math
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/fast_math/check_fast_math.py
      --lammps ${_lammps_sources}
      --work ${CMAKE_CURRENT_BINARY_DIR}/fast_math
      --cmake ${CMAKE_COMMAND}
      "--generator=${CMAKE_GENERATOR}"
      --cxx ${CMAKE_CXX_COMPILER}
      --jobs ${_fm_jobs})
  set_tests_properties(tadah_pair_style_fast_math PROPERTIES
    LABELS "slow;fast_math"
    TIMEOUT 3600
    PROCESSORS ${_fm_jobs}
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
else()
  message(STATUS "The test tadah_pair_style_fast_math is not added: it needs "
                 "LAMMPS sources (TADAH_LAMMPS_DIR='${TADAH_LAMMPS_DIR}') and "
                 "GCC or Clang (${CMAKE_CXX_COMPILER_ID})")
endif()


# ------------------------------------------------------------------
# 20. The command blocks of the Installation page
# ------------------------------------------------------------------
# installation_page/check_installation_page.py (its text says what each
# case checks). tadah_installation_page_blocks (label docs): every bash
# block of docs/source/installation.rst is in one run of the check, and the
# clones name the release tag of the blueprint's version and the LAMMPS
# release of cmake/TadahSources.cmake, and a configure line with
# TADAH_LAMMPS_LIB is followed by a build of its directory (before: fails,
# the variant with a LAMMPS library built separately was configured only). tadah_installation_page_run (labels
# cmake and slow; a build with nested fitting, which has the
# sources of the five): every block runs as the page writes it, in a
# scratch home directory, with this build's sources in place of the
# network (a stand-in for git clone and the directory of
# TADAH_SOURCES_DIR); the default block builds and installs tadah, the
# LAMMPS block builds lmp with the pair style, the variant with a LAMMPS
# library built separately builds that library without MPI and links tadah
# with it, the C++ example compiles against the install, and nothing
# downloads. The MPI block runs where this
# build found MPI. Before the page was rewritten: both fail, blocks of the
# page belong to no run (`cmake ..`, `make install`, the build types, the
# MPI build with a LAMMPS library built by hand).
set(_ip ${CMAKE_CURRENT_SOURCE_DIR}/installation_page/check_installation_page.py)
add_test(NAME tadah_installation_page_blocks
  COMMAND ${Python3_EXECUTABLE} ${_ip} blocks)
set_tests_properties(tadah_installation_page_blocks PROPERTIES
  LABELS docs
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
# The options for the compilers of a build and their launchers (a compiler
# cache); an empty value gives no option.
function(tadah_installation_page_compiler_options out cc c_launcher cxx cxx_launcher)
  set(_options "")
  if(cc)
    list(APPEND _options --cc=${cc})
  endif()
  if(c_launcher)
    list(APPEND _options --c-launcher=${c_launcher})
  endif()
  if(cxx)
    list(APPEND _options --cxx=${cxx})
  endif()
  if(cxx_launcher)
    list(APPEND _options --cxx-launcher=${cxx_launcher})
  endif()
  set(${out} "${_options}" PARENT_SCOPE)
endfunction()
# tadah_installation_page_arguments (label docs): the script accepts the
# options that the build passes, with both launchers set (the run test
# passes them only in a build that has a launcher, and runs only at night).
tadah_installation_page_compiler_options(_ip_all_options
  /usr/bin/cc launcher-c /usr/bin/c++ launcher-cxx)
add_test(NAME tadah_installation_page_arguments
  COMMAND ${Python3_EXECUTABLE} ${_ip} arguments ${_ip_all_options})
set_tests_properties(tadah_installation_page_arguments PROPERTIES
  LABELS docs
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
if(TADAH_ENABLE_SOLVERS AND EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  find_package(MPI QUIET COMPONENTS CXX)
  set(_ip_options "")
  if(MPI_CXX_FOUND)
    list(APPEND _ip_options --mpi)
  endif()
  tadah_installation_page_compiler_options(_ip_compiler_options
    "${CMAKE_C_COMPILER}" "${CMAKE_C_COMPILER_LAUNCHER}"
    "${CMAKE_CXX_COMPILER}" "${CMAKE_CXX_COMPILER_LAUNCHER}")
  list(APPEND _ip_options ${_ip_compiler_options})
  add_test(NAME tadah_installation_page_run
    COMMAND ${Python3_EXECUTABLE} ${_ip} run
      --lammps ${_lammps_sources}
      --work ${CMAKE_CURRENT_BINARY_DIR}/installation_page
      --cmake ${CMAKE_COMMAND}
      ${_sd_trees}
      ${_ip_options})
  # The page builds with --parallel 4.
  set_tests_properties(tadah_installation_page_run PROPERTIES
    LABELS "cmake;slow"
    TIMEOUT 5400
    PROCESSORS 4
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endif()

# ------------------------------------------------------------------
# 21. The EAM benchmark (eam_benchmark/)
# ------------------------------------------------------------------
# The benchmark of Tadah! potentials made from tabulated EAM potentials
# and its tests (eam_benchmark/CMakeLists.txt). Its program eam_curves
# links the library of the pair style, which a build with nested fitting
# has.
if(TADAH_ENABLE_SOLVERS)
  add_subdirectory(eam_benchmark)
  # tadah export in LAMMPS (eam_export/CMakeLists.txt), with the lmp of
  # the benchmark (TADAH_LMP_EAM).
  add_subdirectory(eam_export)
endif()

# ------------------------------------------------------------------
# 22. The patches of LAMMPS (lammps/integration/patches)
# ------------------------------------------------------------------
# tadah_lammps_patches (label lammps; reads the LAMMPS sources of section
# 14, builds nothing): lammps_patches/check_lammps_patches.cmake (its text
# says what it checks). The patch periodic-images.patch, which every LAMMPS
# build with the pair style compiles, is one that the integration applies;
# it applies to those LAMMPS sources; on a copy with one of its lines
# changed it stops the configure step with a message that names it. Each
# failure names the patch and the LAMMPS release that
# cmake/TadahSources.cmake names: the test fails when the patch is removed,
# and when the release changes to one it does not apply to. What the patch
# fixes is checked by the case [lammps_box_face] of test_solvers.
# Before the fix: fails, there is no patch.
if(EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
  add_test(NAME tadah_lammps_patches
    COMMAND ${CMAKE_COMMAND}
      -DREPOSITORY=${PROJECT_SOURCE_DIR}
      -DLAMMPS=${_lammps_sources}
      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lammps_patches
      -P ${CMAKE_CURRENT_SOURCE_DIR}/lammps_patches/check_lammps_patches.cmake)
  set_tests_properties(tadah_lammps_patches PROPERTIES
    LABELS lammps
    TIMEOUT 120)
endif()

# ------------------------------------------------------------------
# 23. The install of a shared build (BUILD_SHARED_LIBS)
# ------------------------------------------------------------------
# shared_install/check_shared_install.py (its text says what each case
# checks), from the initial cache of section 13 and, with nested fitting, the
# LAMMPS sources of section 14; every install goes to its scratch directory.
# tadah_shared_install_paths (label cmake; a build with nested fitting): the
# run paths that the install scripts of a shared build give tadah and its
# libraries are relative to them, give way to a CMAKE_INSTALL_RPATH of the
# configure line, and name the directory of the shared LAMMPS library, inside
# the source tree too; the libraries go to lib, whatever
# CMAKE_INSTALL_LIBDIR the cache holds, in a shared build, a static one and a
# LAMMPS build.
# tadah_shared_install_plain, tadah_shared_install_solvers (also slow: they
# compile Tadah!, the second a shared LAMMPS library too): the installed
# tadah prints its version with the build directory moved and no directory of
# its libraries in LD_LIBRARY_PATH, and again once the installed directory is
# moved.
# Before the fix: all three fail, plain with "error while loading shared
# libraries: libtadah.mlip.so" (the installed tadah had no run path), the
# other two because the run paths named the prefix of the configure. Before
# the run paths named a LAMMPS library inside the source tree: paths fails,
# and, with the build directory inside the source tree, solvers too (the
# installed tadah does not find liblammps.so.0). Before a shared LAMMPS build
# installed the library of md: paths and solvers fail (the installed lmp stops
# at its start, "libtadah.md.so: cannot open shared object file").
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_si_cases plain)
  set(_si_lammps "")
  if(TADAH_ENABLE_SOLVERS AND EXISTS "${_lammps_sources}/cmake/CMakeLists.txt")
    list(APPEND _si_cases paths solvers)
    set(_si_lammps --lammps ${_lammps_sources})
  endif()
  cmake_host_system_information(RESULT _si_jobs QUERY NUMBER_OF_PHYSICAL_CORES)
  if(NOT _si_jobs GREATER 0)
    set(_si_jobs 1)
  endif()
  foreach(_case IN LISTS _si_cases)
    add_test(NAME tadah_shared_install_${_case}
      COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/shared_install/check_shared_install.py
        ${_case}
        --preset ${_module_alone_dir}/preset.cmake
        --work ${CMAKE_CURRENT_BINARY_DIR}/shared_install/${_case}
        --cmake ${CMAKE_COMMAND}
        "--generator=${CMAKE_GENERATOR}"
        --jobs ${_si_jobs}
        ${_si_lammps})
    set_tests_properties(tadah_shared_install_${_case} PROPERTIES
      LABELS "cmake;slow"
      TIMEOUT 3600
      PROCESSORS ${_si_jobs}
      ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
  endforeach()
  if(TEST tadah_shared_install_paths)
    set_tests_properties(tadah_shared_install_paths PROPERTIES
      LABELS cmake
      TIMEOUT 600
      PROCESSORS 1)
  endif()
endif()

# ------------------------------------------------------------------
# 24. The memory report of LAMMPS (src/mallinfo_shim.cpp)
# ------------------------------------------------------------------
# tadah_mallinfo_shared, tadah_mallinfo_static: a program that links
# tadah_mallinfo_shim as tadah does, and a library that calls mallinfo2() and
# mallinfo() as LAMMPS does (mallinfo/heap_report.cpp), a shared one and a
# static one: the library gets the zeroed report. Before the fix (the linker
# option --wrap=mallinfo2 of tadah alone) the shared library got the report of
# the C library from both functions, and the static one from mallinfo().
if(TARGET tadah_mallinfo_shim)
  foreach(_kind shared static)
    string(TOUPPER ${_kind} _library_type)
    add_library(tadah_heap_report_${_kind} ${_library_type}
      mallinfo/heap_report.cpp)
    target_link_libraries(tadah_heap_report_${_kind}
      PRIVATE tadah::compile_options)
    add_executable(tadah_check_mallinfo_${_kind} mallinfo/check_mallinfo.cpp)
    target_link_libraries(tadah_check_mallinfo_${_kind} PRIVATE
      tadah::compile_options
      tadah_mallinfo_shim
      tadah_heap_report_${_kind})
    add_test(NAME tadah_mallinfo_${_kind}
      COMMAND tadah_check_mallinfo_${_kind})
    set_tests_properties(tadah_mallinfo_${_kind} PROPERTIES TIMEOUT 60)
  endforeach()
endif()
