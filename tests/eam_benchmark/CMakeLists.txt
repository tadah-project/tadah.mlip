# SPDX-License-Identifier: LGPL-2.1-or-later
# The EAM benchmark (eam_benchmark.py, whose docstring says what it
# measures and how it is run): the program eam_curves, which prints the
# three functions of an EAM-form Tadah! potential as pair_style tadah
# evaluates them, and the tests of the benchmark. Added by tests/ in a build
# with TADAH_ENABLE_SOLVERS, which has the library of the pair style.
#
# NB: MLIP's add_test() override forwards its arguments unquoted, so no
# argument may be empty or hold ';'.

add_executable(eam_curves eam_curves.cpp)
target_link_libraries(eam_curves PRIVATE tadah::compile_options tadah.lammps)

# tadah_eam_benchmark_units: test_eam_benchmark.py, the parts that need no
# program: the eam/alloy interpolation (LAMMPS's PairEAM::interpolate,
# exact for cubics), the setfl reader and writer, the lattices and the
# region (r_min, rho_max), the random structures, the metrics, the report,
# the record of a failed expansion, the synthetic table, the targets of the
# curves and the data of the tables (benchmark_tables.json). Before the
# benchmark: the script does not exist (fails).
add_test(NAME tadah_eam_benchmark_units
  COMMAND ${Python3_EXECUTABLE} -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR} -p test_eam_benchmark.py -v)
set_tests_properties(tadah_eam_benchmark_units PROPERTIES
  LABELS eam_benchmark
  TIMEOUT 300
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1
  FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

# tadah_eam_benchmark_synthetic: check_synthetic.py runs the benchmark on
# its synthetic table (quintic knots) with eam_curves, on the potential
# that holds the table's functions exactly and on three with one
# coefficient of phi, rho or F changed by a known amount: the curve errors
# of the first are those of the table's interpolation alone, those of the
# others the change.
# tadah_eam_benchmark_synthetic_lammps: the same with the LAMMPS check, run
# by TADAH_LMP_EAM, an lmp with the pair styles eam/alloy (MANYBODY) and
# tadah (ML-TADAH); the energies, forces and stresses of the exact potential
# match eam/alloy to the interpolation error, and the scan energies of the
# one with phi changed differ by the change. Without TADAH_LMP_EAM the entry is Skipped (exit code 77), naming
# what is missing.
set(TADAH_LMP_EAM "" CACHE FILEPATH
  "An lmp with the pair styles eam/alloy and tadah, for the LAMMPS check of the EAM benchmark tests")
add_test(NAME tadah_eam_benchmark_synthetic
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_synthetic.py
    --curves $<TARGET_FILE:eam_curves>
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/synthetic)
add_test(NAME tadah_eam_benchmark_synthetic_lammps
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_synthetic.py
    --curves $<TARGET_FILE:eam_curves>
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/synthetic_lammps
    "--lmp=${TADAH_LMP_EAM}")
set_tests_properties(tadah_eam_benchmark_synthetic
  tadah_eam_benchmark_synthetic_lammps PROPERTIES
  LABELS eam_benchmark
  TIMEOUT 600
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
set_tests_properties(tadah_eam_benchmark_synthetic_lammps PROPERTIES
  SKIP_RETURN_CODE 77)

# The acceptance check of tadah expand (acceptance.py, whose docstring
# lists its criteria) and its program eam_ladder, which prints the size each
# function of the expansion takes at each MAXBASIS with the measure that
# picks it.
add_executable(eam_ladder eam_ladder.cpp)
target_link_libraries(eam_ladder PRIVATE tadah::compile_options tadah.models)

# tadah_eam_acceptance_units: test_acceptance.py, the parts of the check
# that need no LAMMPS: the analytic table, the reading of the potential,
# the comparison with the reference, the checks outside the fitted range,
# the rule of MAXBASIS, the criteria of the check with the targets and
# limits of the tables, the report, and a run without LAMMPS with stand-in
# programs. Before the check: the script does not exist (fails).
add_test(NAME tadah_eam_acceptance_units
  COMMAND ${Python3_EXECUTABLE} -m unittest discover
    -s ${CMAKE_CURRENT_SOURCE_DIR} -p test_acceptance.py -v)
set_tests_properties(tadah_eam_acceptance_units PROPERTIES
  LABELS "eam_benchmark;eam_acceptance"
  TIMEOUT 300
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1
  FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

# tadah_eam_acceptance_<table>: acceptance.py on one table, with the LAMMPS
# check run by TADAH_LMP_EAM, the targets, scan and limits of the table
# from benchmark_tables.json, and the coefficients compared with
# expand_reference.json. Without TADAH_LMP_EAM the other criteria are
# held, and the entry is Skipped (exit code 77) when they pass. The two
# synthetic tables (synthetic: the benchmark's, fcc, quintic knots;
# analytic: a smooth bcc table) run with the other tests; the eight
# single-element setfl tables shipped with LAMMPS, read from the LAMMPS
# sources of this build (TADAH_LAMMPS_SOURCES), run with the slow ones.
function(tadah_eam_acceptance name table labels)
  add_test(NAME tadah_eam_acceptance_${name}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/acceptance.py
      --tadah $<TARGET_FILE:tadah>
      --curves $<TARGET_FILE:eam_curves>
      --ladder $<TARGET_FILE:eam_ladder>
      "--lmp=${TADAH_LMP_EAM}"
      --reference ${CMAKE_CURRENT_SOURCE_DIR}/expand_reference.json
      --workdir ${CMAKE_CURRENT_BINARY_DIR}/acceptance
      ${table})
  set_tests_properties(tadah_eam_acceptance_${name} PROPERTIES
    LABELS "${labels}"
    TIMEOUT 900
    SKIP_RETURN_CODE 77
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endfunction()
tadah_eam_acceptance(synthetic synthetic "eam_benchmark;eam_acceptance")
tadah_eam_acceptance(analytic analytic "eam_benchmark;eam_acceptance")
get_property(_eam_lammps_sources GLOBAL PROPERTY TADAH_LAMMPS_SOURCES)
if(NOT _eam_lammps_sources)
  set(_eam_lammps_sources "${TADAH_LAMMPS_DIR}")
endif()
foreach(_table Al_mm.eam.fs Al_zhou.eam.alloy Cu_mishin1.eam.alloy
               Cu_zhou.eam.alloy Fe_mm.eam.fs Mg_mm.eam.fs W_zhou.eam.alloy
               Zr_mm.eam.fs)
  string(REGEX REPLACE "\\..*$" "" _name "${_table}")
  tadah_eam_acceptance(${_name} ${_eam_lammps_sources}/potentials/${_table}
    "eam_benchmark;eam_acceptance;slow")
endforeach()
