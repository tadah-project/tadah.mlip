# SPDX-License-Identifier: LGPL-2.1-or-later
# Catch2 and its test discovery come from cmake/ (tadah_setup_tests()).
tadah_setup_tests()

file(GLOB tests_src CONFIGURE_DEPENDS "*.cpp")
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/tests_data DESTINATION .)

add_executable(test_tadah.lammps ${tests_src})
target_link_libraries(test_tadah.lammps PRIVATE Catch2 tadah.lammps)

include(Catch)
catch_discover_tests(test_tadah.lammps)

# pair_style tadah domain-decomposed on several MPI ranks, as users run it
# (`mpirun lmp`): mpi/check_pair_tadah_mpi.py runs LAMMPS executables built
# with ML-TADAH outside this project and compares, by atom id, the forces,
# per-atom energies and virials, the energy and the pressure tensor at step 0
# and the positions, velocities and energy after 100 NVE steps of the MPI lmp
# on 1, 2 and 4 ranks (and on 4 ranks in a 4 1 1 grid whose sub-domains are
# narrower than the ghost cutoff) with a reference run, to round-off (the
# tolerances and why: the script's docstring). One entry per case:
#   quickstart   the Quick Start potential (D2_Blip + DM_mBlipEnv): the
#                generic many-body kernel, newton on and off
#   two_species  two LAMMPS types and elements in the generic kernel
#   dm_ream      D2_Knot5 + DM_REAM: the EAM fast path and, EAMFAST false,
#                the generic kernel, newton on and off
#   nonlinear    M_BLR BF_Polynomial2: the full-list kernel
#   pair_2b      a D2_LJ pair potential: compute_2b_fast and compute_2b
#   dimer        the published Tadah!N2 DIMER potential (atom_style bond)
#                on 512 molecules, also moved so that the sub-domain
#                boundaries cut molecules, and on a slab of 1024 molecules
#                beside empty sub-domains, newton off and on: step 0 only,
#                and sum(pe/atom) == PotEng in every run
# Pins: every comparison holds, every run reports its rank count and grid,
# atoms move between ranks (a neighbour-list build; not in the dimer case,
# which does not move them) and each case runs the kernel it names (the
# fast-path line of pair_coeff, or none).
# Before the fix: passes as well (a pin: pair_style tadah has no
# ghost-communication defect on these kernels; a pair_tadah that skips the
# reverse comm of compute_2b_mb_half, the forward comm of the EAM fast path,
# or packs the wrong dF/drho component fails the cases of that kernel, and
# one whose DIMER kernel sets each atom's per-atom energy to its energy in
# one molecule pair, as before the DIMER pe/atom fix, fails the dimer case,
# and one that reserves no buffer for its own reverse communication with
# newton off (comm_reverse_off 0) aborts in the slab on 2 ranks with a
# corrupted heap).
# The executables (empty: the entries are Skipped, exit code 77, naming what
# is missing; a value that names no executable is a failure):
set(TADAH_LMP_MPI "" CACHE FILEPATH
  "An lmp built with -DBUILD_MPI=ON and ML-TADAH, for the tadah.lammps_mpi_* tests")
set(TADAH_LMP_MPIEXEC "" CACHE FILEPATH
  "The mpiexec of the MPI that TADAH_LMP_MPI is built with")
set(TADAH_LMP_MPIEXEC_PREFLAGS "" CACHE STRING
  "Flags of TADAH_LMP_MPIEXEC before -n (e.g. --oversubscribe)")
set(TADAH_LMP_SERIAL "" CACHE FILEPATH
  "Optional serial lmp with ML-TADAH: the reference run of the tadah.lammps_mpi_* tests (default: TADAH_LMP_MPI on 1 rank)")
find_package(Python3 COMPONENTS Interpreter REQUIRED)
# One --key=value token per argument: MLIP's add_test() drops an empty
# argument and splits one that contains ';'.
string(REPLACE ";" " " _lmp_preflags "${TADAH_LMP_MPIEXEC_PREFLAGS}")
foreach(_case quickstart two_species dm_ream nonlinear pair_2b dimer)
  add_test(NAME tadah.lammps_mpi_${_case}
    COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/mpi/check_pair_tadah_mpi.py
      --case=${_case}
      "--lmp-serial=${TADAH_LMP_SERIAL}"
      "--lmp-mpi=${TADAH_LMP_MPI}"
      "--mpiexec=${TADAH_LMP_MPIEXEC}"
      "--preflags=${_lmp_preflags}"
      --pots=${CMAKE_CURRENT_SOURCE_DIR}/tests_data/pots
      --workdir=${CMAKE_CURRENT_BINARY_DIR}/pair_tadah_mpi/${_case})
  set_tests_properties(tadah.lammps_mpi_${_case} PROPERTIES
    LABELS "mpi;lammps"
    PROCESSORS 4
    TIMEOUT 1200
    SKIP_RETURN_CODE 77
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)
endforeach()

# tadah.lammps_headers (ctest -L headers): every header of include/
# compiles on its own and twice in a row (the build support's
# tadah_add_header_check). Before the fix: passes as well (a pin: no
# Tadah.LAMMPS header failed when the check was added).
tadah_add_header_check(tadah.lammps)

# tadah.lammps_text (ctest -L text): no line of the repository's text files
# carries a person's initials, a reference to co-workers, a decision
# attributed to the code's owner, the name of an AI tool, a note kept
# outside the repository or filler wording (the build support's
# tadah_add_text_check). Before the fix: fails, 10 lines: 9 with a person's
# initials and .gitignore's entry for an AI tool's state directory.
tadah_add_text_check(tadah.lammps)

# The checks for a value that is not finite in the sources compiled into
# the pair style hold when LAMMPS compiles them with fast math, which lets
# the compiler fold std::isnan, std::isinf and std::isfinite.
# tadah.lammps_finite_checks (label lammps; reads the sources, needs no
# build): finite_checks/check_finite_checks.py names the sources compiled
# into the pair style (and how they were found) and fails on isnan, isinf
# or isfinite in them or in a header of the repository they include; each
# source of the libraries is placed as compiled into the pair style or
# not. tadah.lammps_finite_checks_tool: the script on a throw-away tree,
# which must report exactly the planted uses. Before the fix: fails, 23
# uses of std::isfinite in 8 files.
get_filename_component(_tadah_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_test(NAME tadah.lammps_finite_checks
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/finite_checks/check_finite_checks.py
    ${_tadah_root})
add_test(NAME tadah.lammps_finite_checks_tool
  COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/finite_checks/check_finite_checks.py
    --self-test ${CMAKE_CURRENT_BINARY_DIR}/finite_checks)
set_tests_properties(tadah.lammps_finite_checks tadah.lammps_finite_checks_tool
  PROPERTIES
  LABELS lammps
  TIMEOUT 60
  ENVIRONMENT PYTHONDONTWRITEBYTECODE=1)

# tadah.lammps_fast_math (GCC and Clang): finite_checks/test_fast_math.cpp
# and a copy of the embedding of DM_Embed (models/src/embed_kernel.cpp),
# compiled with -ffast-math: tadah::core::is_finite refuses NaN and the
# infinities, the embedding refuses a total density that is not finite, and
# a function that is NaN somewhere has no radial table and no certified table
# of a collapsed model there. Before the fix: fails (the check of the
# embedding lets a NaN through).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_executable(test_tadah.lammps_fast_math
    finite_checks/test_fast_math.cpp
    test_main.cpp
    ${_tadah_root}/models/src/embed_kernel.cpp)
  target_compile_options(test_tadah.lammps_fast_math PRIVATE -ffast-math)
  # Its own fast math, finite math only: TADAH_ENABLE_FAST_MATH, whose
  # -fno-finite-math-only would undo that, leaves it
  # (cmake/TadahCompileOptions.cmake; tadah_default_build_configure).
  set_property(TARGET test_tadah.lammps_fast_math
    PROPERTY TADAH_OWN_FAST_MATH TRUE)
  target_link_libraries(test_tadah.lammps_fast_math PRIVATE Catch2 tadah.lammps)
  add_test(NAME tadah.lammps_fast_math COMMAND test_tadah.lammps_fast_math)
  set_tests_properties(tadah.lammps_fast_math PROPERTIES
    LABELS lammps
    TIMEOUT 60)
endif()
