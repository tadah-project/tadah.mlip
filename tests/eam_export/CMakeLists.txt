# SPDX-License-Identifier: LGPL-2.1-or-later
# tadah_eam_export_lammps: check_export.py (whose docstring says what it
# checks) writes the potentials beside it with tadah export as eam/alloy and
# eam/fs files and compares, in an lmp, the energy and the forces of a
# displaced cell of Ta and W with those of pair_style tadah on the
# potential. The lmp is TADAH_LMP_EAM of eam_benchmark/ (an lmp with the
# pair styles of MANYBODY and ML-TADAH); without it the entry is Skipped
# (exit code 77), naming what is missing. Before the command: tadah export
# does not exist (fails).
#
# NB: MLIP's add_test() override forwards its arguments unquoted, so no
# argument may be empty or hold ';'.
add_test(NAME tadah_eam_export_lammps
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_export.py
    --tadah $<TARGET_FILE:tadah>
    --data ${CMAKE_CURRENT_SOURCE_DIR}
    --workdir ${CMAKE_CURRENT_BINARY_DIR}/work
    "--lmp=${TADAH_LMP_EAM}")
set_tests_properties(tadah_eam_export_lammps PROPERTIES
  LABELS eam_export
  TIMEOUT 600
  SKIP_RETURN_CODE 77
  ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;OMP_NUM_THREADS=1")
