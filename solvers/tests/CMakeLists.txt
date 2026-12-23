# SPDX-License-Identifier: LGPL-2.1-or-later
# Catch2 and its test discovery come from cmake/ (tadah_setup_tests()).
tadah_setup_tests()

file(GLOB tests_src CONFIGURE_DEPENDS "*.cpp")
#file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/tests_data DESTINATION .)

add_executable(test_solvers ${tests_src})
# tadah.solvers alone: its link interface brings tadah.mlip and tadah.core, and
# libcurl, which tadah.mlip links, then follows the LAMMPS library on the
# link line, as it does for the tadah program. With tadah.mlip named here
# beside tadah.solvers, libcurl came before the LAMMPS library, and a static
# LAMMPS library that calls libcurl itself (the geturl command of the
# package EXTRA-COMMAND, built when the LAMMPS configure finds libcurl) did
# not link where the linker keeps a shared library only for what precedes
# it: "undefined reference to `curl_global_init'" from geturl.cpp.
target_link_libraries(test_solvers PRIVATE
    Catch2 tadah.solvers)
# Pristine all-gates-off ASA reference build for the golden-neutrality
# gate (test_asa_golden.cpp); the featured tadah_asa arrives through
# tadah.solvers's link interface.
target_link_libraries(test_solvers PRIVATE tadah_asa_pristine)
# dlsym: other_c_library.h asks whether tests/other_c_library.c is loaded.
target_link_libraries(test_solvers PRIVATE ${CMAKE_DL_LIBS})

# The LAMMPS-driven cases (bench_pot.h) run on the Ta potential shipped
# with the tests, data/bench_ta.tadah (its header gives its provenance);
# TADAH_BENCH_POT names another at run time, and TADAH_BENCH_CELL_DATA (a
# LAMMPS read_data file) the cell of the pair_tadah microbench. Catch2's
# BENCHMARK macros are enabled for the microbenches.
target_compile_definitions(test_solvers PRIVATE CATCH_CONFIG_ENABLE_BENCHMARKING)
target_compile_definitions(test_solvers PRIVATE
    "TADAH_BENCH_DEFAULT_POT=\"${CMAKE_CURRENT_SOURCE_DIR}/data/bench_ta.tadah\"")

# The Ta test set, data/ta: in common/ the shared training and validation
# configurations, the two VASP-derived datasets (common/data/README.md gives
# their provenance) and the LAMMPS scripts; a DM_REAM seed potential of an
# earlier release, ta2_refit_seed.tadah, the training configuration of a
# target file, and the same potential in the current format as tadah
# upgrade writes it, ta2_refit_seed.upgraded.tadah, which a configuration
# of a nested fit includes; and in target_files/ the target files that
# test_ta_target_files.cpp parses, one test case each. The data tests
# (test_ta_data_cells.cpp, test_shipped_data_stress_sign.cpp), the
# PC_OBSERVABLE gradient tests (test_nfp_host_e2e.cpp), the multi-rank
# cases (mpi/solvers_mpi_e2e.py) and scripts/run_mpi_smoke.sh use it too.
target_compile_definitions(test_solvers PRIVATE
    "TADAH_SOLVERS_TA_DATA_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/data/ta\"")
# The files of the nested-fit tutorial, docs/source/nfp/files: the gradient
# example's model and the Ta data it fits (test_analytical_gradient_audit.cpp).
target_compile_definitions(test_solvers PRIVATE
    "TADAH_SOLVERS_TUTORIAL_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../docs/source/nfp/files\"")

include(Catch)
catch_discover_tests(test_solvers)

# solvers_test_solvers_link_order: on the link line of test_solvers, libcurl follows a
# static LAMMPS library (target_link_libraries(test_solvers ...) above gives the
# reason). The entry prints the link command, which a Makefile generator
# writes to link.txt, and passes when an item named after libcurl comes
# after the LAMMPS library. Another generator keeps the command elsewhere,
# and the order does not matter for a shared LAMMPS library: the entry
# exists for neither. Before the fix: fails, the line has libcurl before the
# LAMMPS library only.
get_filename_component(_solvers_lammps_name "${TADAH_LAMMPS_LIB}" NAME)
if(CMAKE_GENERATOR MATCHES "Makefiles" AND NOT _solvers_lammps_name MATCHES "\\.so")
    string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1"
        _solvers_lammps_name_regex "${_solvers_lammps_name}")
    add_test(NAME solvers_test_solvers_link_order
        COMMAND ${CMAKE_COMMAND} -E cat
            ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/test_solvers.dir/link.txt)
    set_tests_properties(solvers_test_solvers_link_order PROPERTIES
        LABELS cmake
        TIMEOUT 60
        PASS_REGULAR_EXPRESSION
            "[/ ]${_solvers_lammps_name_regex} .*curl[^/ ]*( |\n|$)")
endif()

# Statistical validation suite (equilibrium sampling, swap acceptance,
# transport): hidden Catch2 tag [.statistical], excluded from the default
# run; exposed as one labelled ctest entry for `ctest -L statistical`.
# --warn NoTests: a tag that matches no test case fails instead of passing.
add_test(NAME solvers_anneal_statistical
    COMMAND test_solvers "[.statistical]" --warn NoTests)
set_tests_properties(solvers_anneal_statistical PROPERTIES
    LABELS "anneal;statistical"
    TIMEOUT 900)

# Corana et al. (1987) protocol-replication oracle: hidden tag
# [.corana1987] (one test case), armed by the transcribed reference table
# tests/data/corana1987_protocol.tsv. While the table is empty the case
# calls TADAH_SKIP and the entry is reported as Skipped (the build support's
# TADAH-SKIP marker; include(Catch) sets the regular expression).
add_test(NAME solvers_corana1987_protocol
    COMMAND test_solvers "[.corana1987]" --warn NoTests)
set_tests_properties(solvers_corana1987_protocol PROPERTIES
    LABELS "anneal;statistical"
    TIMEOUT 900
    SKIP_REGULAR_EXPRESSION "${TADAH_TEST_SKIP_REGULAR_EXPRESSION}")

# Real-signal termination tests (test_nfp_termination.cpp; bfgs_not_run in
# test_repeat_points.cpp): each case raises SIGINT/SIGTERM/SIGUSR2 against a
# live run_nfp() or optimiser search. CORE's stop flag can only
# be raised by a real signal and is never lowered, and the NFPLog / NFP_Host
# statics persist, so every case is a hidden tag with an entry -- a process --
# of its own. `ctest -L shutdown` runs them. NB: no ';' in add_test()
# arguments (MLIP's add_test() override splits them).
set(_solvers_shutdown_cases
    dlib sigterm sigusr2 nlopt nlopt_late multistart prestage gfs anneal_pt
    anneal_pt_batch anneal_pt_unused anneal_pa anneal_pa_threads
    anneal_pa_batch anneal_pa_summary asa asa_block asa_block_first
    asa_block_unused
    asa_periodic asa_sampling noise noise_max no_usable_loss bfgs_not_run)
foreach(_case IN LISTS _solvers_shutdown_cases)
    add_test(NAME solvers_shutdown_${_case}
        COMMAND test_solvers "[.shutdown_${_case}]" --warn NoTests)
    set_tests_properties(solvers_shutdown_${_case} PROPERTIES
        LABELS "solvers;shutdown"
        TIMEOUT 300)
endforeach()

# Host end-to-end groups: hidden tags, like the other NFP_Host end-to-end
# cases, because they drive real run_nfp()/NFP_Host evaluations whose
# process-wide state (NFPLog, the NFP_Host statics, the thread-local
# trainer cache) the cases of a group share; each group is one entry -- a
# process -- of its own. `ctest -L e2e` runs them.
#   fixweight_e2e  test_nfp_fixweight_e2e.cpp: pinned/OPTIM'd weights, exact
#                  potential files, seed anchors, LAMMPS read-backs, the
#                  weights' health monitor (HEALTH_LOG)
#   durable_e2e    test_nfp_fixweight_e2e.cpp: best-potential persistence and
#                  run endings; spawns test_solvers children
#                  ([.durable_e2e_child], [.durable_latch_child])
#   embf0_e2e      test_nfp_embf0_e2e.cpp: DM_REAM EMBF0 per candidate
#   rcut_e2e       test_rcut_autoderive.cpp: knot RCUT re-derivation, and
#                  the support cutoffs of a potential (D2_Blip5 under
#                  Cut_Dummy, a DM_Embed density under TYPE NONE)
#   rhoform_e2e    test_nfp_rhoform.cpp: RHOFORM through run_nfp (an invalid
#                  density form stops the run; a NONNEG/MONOTONE amplitude
#                  below 0, outside its box, is not evaluated,
#                  [rhoform_projection_e2e], one of its cases, and gets
#                  no DUMP archive, [dump_e2e])
#   rhogate_e2e    test_rho_gates.cpp: RHOGATE rejects before training
#   rhobargate_e2e test_rho_gates.cpp: RHOBARGATE rejects before training
#   bumpgate_e2e   test_bump_support_gate.cpp: BUMPGATE rejects before
#                  training (also tagged [!benchmark])
#   nn_e2e         test_nn_exact_e2e.cpp: exact neighbour lists -- thin,
#                  triclinic, sheared and unwrapped validation cells give
#                  the loss of their supercells; the one-time lists cover
#                  every cutoff of the OPTIM box, and a candidate cutoff
#                  beyond the box is not evaluated
#   valmetric_e2e  test_validation_follows_metric_e2e.cpp: validation
#                  predicts forces/stresses when PC_FRMSE/PC_SRMSE_GPA ask,
#                  whatever FORCE/STRESS training used, and leaves out the
#                  structures stored with force/stress priority 0; and
#                  test_metric_unit_labels.cpp: the --skip-above message
#                  gives ErRMSE and SRMSE (GPa) in their units
#   pc_readback_e2e test_nfp_pc_readback_e2e.cpp: a LAMMPS error while a
#                  PC_LAMMPS variable is read back fails the evaluation
#                  (--varloss, --hotvar) or is NaN (a diagnostic --outvar)
#                  under PC_ISOLATION THREAD, and every row has its
#                  header's columns
#   trainer_e2e    test_nfp_fresh_trainer_e2e.cpp: every evaluation trains
#                  a model built from its own candidate (row weights,
#                  MPARAMS, SIGMA, a second host on a thread, an M_KRR -c
#                  potential, gradients of another host's model)
#   hotvar_e2e     test_nfp_pc_readback_e2e.cpp: a second run in one process
#                  starts each PC_LAMMPS --hotvar from its declared initial
#                  value
#   kernel_line_e2e test_nfp_pc_readback_e2e.cpp: each of two run_nfp()
#                  calls in one process prints the settings line of its own
#                  kernel once (PC_ISOLATION THREAD and PROCESS)
#   pc_lines_e2e   test_nfp_pc_lines_e2e.cpp: a --failvar above 0 or a
#                  PC_FAILPROBE S above --gate fails its evaluation under
#                  FAILSCORE_GRADING OFF, and a probe value that is no
#                  probe value fails it in both modes; a --failvar above 0
#                  is journalled under ON too; a script that reads $a is
#                  injected the hot value a; a PC_OBSERVABLE relaxation
#                  starts from the a0 of its own chain; a point evaluated
#                  again with another loss is journalled and counted;
#                  PC_ERSQ is refused for a validation dataset of equal
#                  energies; an evaluation that runs for more than 60 s keeps
#                  its place in the result files within the time limits of
#                  its scripts, and is passed over without one
#   collapse_e2e   test_nfp_collapse_journal.cpp: the journal gives the
#                  certified ranges of the tables of pair_style tadah, those
#                  of its LAMMPS log line (septic, or cubic when the
#                  PC_LAMMPS script says `table cubic`), for the -c
#                  potential and the best, warns of a best whose rho table
#                  begins further out, and gives none under EAMFAST false
set(_solvers_e2e_groups fixweight_e2e durable_e2e embf0_e2e rcut_e2e
                    rhoform_e2e rhogate_e2e rhobargate_e2e bumpgate_e2e
                    nn_e2e valmetric_e2e pc_readback_e2e trainer_e2e
                    hotvar_e2e kernel_line_e2e pc_lines_e2e collapse_e2e)
foreach(_group IN LISTS _solvers_e2e_groups)
    add_test(NAME solvers_${_group}
        COMMAND test_solvers "[${_group}]" --warn NoTests)
    set_tests_properties(solvers_${_group} PROPERTIES
        LABELS "solvers;e2e"
        TIMEOUT 600)
endforeach()

# LAMMPS-driven cases: hidden tags (`[.][!benchmark]`), each group one
# entry -- a process -- of its own; the first three on the shipped
# potential (data/bench_ta.tadah, bench_pot.h). `ctest -L bench` runs them;
# they take a few seconds each and run in the full suite.
#   solvers_lammps_hessian    test_lammps_hessian.cpp: the 4-atom bcc Ta
#                         Hessian (symmetry, acoustic modes, an H.v probe,
#                         the iso and Voigt-6 box blocks, Tikhonov, the
#                         adjoint snapshot) and the vflag=1 microbench; the
#                         two LAMMPS-free cases of the file are discovered
#   solvers_adjoint_pilot     test_nfp_adjoint_pilot.cpp: the PC_LAMMPS adjoint
#                         chain on real relaxations (closed-form cohesive
#                         energy, dvirial_dW against finite differences,
#                         dlx/dW against re-relaxed finite differences, the
#                         SimsGradProvider body with and without a hot
#                         variable)
#   solvers_bench_pair_tadah  bench_pair_tadah.cpp: pair_tadah::compute on 256
#                         atoms (Catch2 BENCHMARK)
#   solvers_host_e2e          test_nfp_host_e2e.cpp: NFP_Host's analytical
#                         gradient with no PC_LAMMPS line, with a
#                         PC_OBSERVABLE and with a PC_LAMMPS script run in
#                         process (its own 4-atom training structure; no
#                         potential file)
# With the bump-gate case of bumpgate_e2e above, every hidden [!benchmark]
# case has an entry.
add_test(NAME solvers_lammps_hessian
    COMMAND test_solvers "[lammps_hessian][.]" --warn NoTests)
add_test(NAME solvers_adjoint_pilot
    COMMAND test_solvers "[adjoint_pilot],[adjoint_orchestrator]" --warn NoTests)
add_test(NAME solvers_bench_pair_tadah
    COMMAND test_solvers "[bench][pair_tadah]" --warn NoTests)
add_test(NAME solvers_host_e2e
    COMMAND test_solvers "[solvers_host_e2e]" --warn NoTests)
set_tests_properties(solvers_lammps_hessian solvers_adjoint_pilot solvers_bench_pair_tadah
                     solvers_host_e2e
    PROPERTIES
        LABELS "solvers;bench"
        TIMEOUT 300)

# End-to-end cases that run the built `tadah` executable, named by the
# TADAH_BINARY environment variable (test_nfp_fixweight_e2e.cpp and
# test_nfp_pc_readback_e2e.cpp, tag [tadah_cli]). Each is a hidden tag
# with an entry of its own, so that the
# TADAH-SKIP marker applies to exactly one case: without TADAH_BINARY a
# case calls TADAH_SKIP and CTest reports it as Skipped, not Passed. In a
# build that has the `tadah` executable target (Tadah.MLIP, which adds this
# directory) the entry sets TADAH_BINARY to it, so the case runs; in one
# without it (a standalone HPO build) TADAH_BINARY comes from the
# environment of ctest, if at all. In an MPI build (TADAH_SOLVERS_MPI)
# TADAH_MPIEXEC is the launcher of one rank ("<MPIEXEC_EXECUTABLE> -n 1"),
# through which a case that changes the environment Open MPI starts in
# (TMPDIR) runs `tadah` (test_nfp_pc_readback_e2e.cpp). A case of today's
# target file, which tadah hpo read, runs its nested fit without the
# command, which is retired: TADAH_NESTED_BINARY names the program of the
# test tree that runs it, tadah_nested_three_files, in a build that has it.
set(_solvers_tadah_cli_env
    "$<$<TARGET_EXISTS:tadah>:TADAH_BINARY=$<TARGET_FILE:tadah>>"
    "$<$<TARGET_EXISTS:tadah_nested_three_files>:TADAH_NESTED_BINARY=$<TARGET_FILE:tadah_nested_three_files>>")
if(TADAH_SOLVERS_MPI)
    list(APPEND _solvers_tadah_cli_env
        "TADAH_MPIEXEC=${MPIEXEC_EXECUTABLE} ${MPIEXEC_NUMPROC_FLAG} 1")
endif()
set(_solvers_tadah_cli_cases seed_anchor_warm seed_anchor_nlopt durable_exit
                         pc_readback pc_lammps_local_search pc_lammps_verbose
                         kernel_line_once pc_deadline_line)
foreach(_case IN LISTS _solvers_tadah_cli_cases)
    add_test(NAME solvers_tadah_cli_${_case}
        COMMAND test_solvers "[.tadah_cli_${_case}]" --warn NoTests)
    set_tests_properties(solvers_tadah_cli_${_case} PROPERTIES
        LABELS "solvers;e2e"
        TIMEOUT 600
        SKIP_REGULAR_EXPRESSION "${TADAH_TEST_SKIP_REGULAR_EXPRESSION}"
        ENVIRONMENT "${_solvers_tadah_cli_env}")
endforeach()

# Registry drift gate: the checked-in anneal_keys_gen.h must match what the
# generator produces from blueprint/anneal_keys.toml. Regenerate with
#   python3 HPO/blueprint/gen_anneal_keys.py --header
# The interpreter of these scripts: cmake/solvers_test_python.cmake.
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/solvers_test_python.cmake)
# solvers_test_python_minimum_{old,current}: an interpreter that reports Python
# 3.10 is refused at the configure step, the build's own is found
# (python_minimum/check_python_minimum.cmake). Before the fix: the 'old'
# case fails, a 3.10 interpreter was accepted (and the registry gate failed
# at test time, 'No module named tomllib'); 'current' passes as well (a pin).
foreach(_case old current)
    add_test(NAME solvers_test_python_minimum_${_case}
        COMMAND ${CMAKE_COMMAND}
            -DCASE=${_case}
            -DPYTHON=${Python3_EXECUTABLE}
            -DMODULE=${CMAKE_CURRENT_SOURCE_DIR}/../cmake/solvers_test_python.cmake
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/python_minimum/${_case}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/python_minimum/check_python_minimum.cmake)
    set_tests_properties(solvers_test_python_minimum_${_case} PROPERTIES
        LABELS cmake
        TIMEOUT 120)
endforeach()
# The initial cache of the scratch configures of HPO below (solvers_dlib_options):
# solvers_write_scratch_preset() (scratch_preset/scratch_preset.cmake) writes it
# here, from this build's cache and the source directories of its
# dependencies, without tests and with FETCHCONTENT_FULLY_DISCONNECTED, so
# nothing is downloaded.
include(${CMAKE_CURRENT_SOURCE_DIR}/scratch_preset/scratch_preset.cmake)
set(_solvers_scratch_dir ${CMAKE_CURRENT_BINARY_DIR}/scratch_preset)
solvers_write_scratch_preset(${_solvers_scratch_dir}/preset.cmake)
cmake_path(SET _solvers_source_dir NORMALIZE "${CMAKE_CURRENT_SOURCE_DIR}/..")
# solvers_scratch_preset: a configure from the preset that
# solvers_write_scratch_preset() writes sees what the configure that wrote it
# saw (scratch_preset/check_scratch_preset.cmake, on a throw-away
# pair of projects): a package found only through -DCMAKE_PREFIX_PATH, an
# option of the build, a dependency given as FETCHCONTENT_SOURCE_DIR_<NAME>
# and one populated under FETCHCONTENT_BASE_DIR that none names; the LAMMPS
# sources that the build downloaded, as TADAH_LAMMPS_DIR; a dependency
# taken from the directory of TADAH_SOURCES_DIR, as
# FETCHCONTENT_SOURCE_DIR_<NAME>, and no TADAH_SOURCES_DIR; a
# FETCHCONTENT_BASE_DIR of its own; BUILD_TESTING OFF and
# FETCHCONTENT_FULLY_DISCONNECTED ON whatever the build has. Before
# TADAH_SOURCES_DIR was left out: fails, TADAH_SOURCES_DIR is given.
# Before the LAMMPS sources were named: fails, TADAH_LAMMPS_DIR is empty (a
# configure of HPO from the preset of a build that downloaded LAMMPS stops,
# with no LAMMPS sources and no downloads). Before
# the fix: the preset held a fixed list (11 dependency names, compilers,
# build tool and type, LAMMPS paths, one Tadah! option), so the configure
# from it did not find the package ("Could not find a package configuration
# file provided by \"TadahProbeDep\""), and a scratch configure of HPO
# failed in a valid build that finds a dependency through such a hint.
add_test(NAME solvers_scratch_preset
    COMMAND ${CMAKE_COMMAND}
        -DMODULE=${CMAKE_CURRENT_SOURCE_DIR}/scratch_preset/scratch_preset.cmake
        "-DGENERATOR=${CMAKE_GENERATOR}"
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DWORK_DIR=${_solvers_scratch_dir}/preset_check
        -P ${CMAKE_CURRENT_SOURCE_DIR}/scratch_preset/check_scratch_preset.cmake)
set_tests_properties(solvers_scratch_preset PROPERTIES
    LABELS cmake
    TIMEOUT 120)
# solvers_dlib_options: dlib is built with what the optimisers use, the same on
# every machine (dlib_options/check_dlib_options.cmake). HPO is configured
# once more, without tests, from the initial cache of
# solvers_write_scratch_preset() without dlib's options, as in a fresh build
# (nothing is downloaded), with dlib_options/dlib_probe.cmake, which writes
# what the target dlib links.
# The check reads the cache (DLIB_NO_GUI_SUPPORT ON; the image formats, BLAS,
# LAPACK, MKL's FFT, CUDA, FFMPEG and SQLite OFF), what dlib links (the
# thread library alone) and the output (no advice to install a package).
# Before the fix: fails where the machine has such a library or lacks one
# ("the cache has DLIB_USE_BLAS=ON, not OFF", "... links what only dlib asks
# for: ... libX11.so ... libopenblas.so", "sudo apt install libjxl-dev").
add_test(NAME solvers_dlib_options
    COMMAND ${CMAKE_COMMAND}
        -DSOLVERS_DIR=${_solvers_source_dir}
        -DPRESET=${_solvers_scratch_dir}/preset.cmake
        "-DGENERATOR=${CMAKE_GENERATOR}"
        -DPROBE=${CMAKE_CURRENT_SOURCE_DIR}/dlib_options/dlib_probe.cmake
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dlib_options
        -P ${CMAKE_CURRENT_SOURCE_DIR}/dlib_options/check_dlib_options.cmake)
set_tests_properties(solvers_dlib_options PROPERTIES
    LABELS cmake
    TIMEOUT 300)
# A build without NLopt's Luksan solvers (LGPL-2.1-or-later) and with LAPACK
# and BLAS other than Intel's MKL: the configure line -DNLOPT_LUKSAN=OFF
# -DBLA_VENDOR=OpenBLAS (or Generic, the reference LAPACK).
# solvers_configure_without_luksan: HPO is configured once more for each vendor,
# from the initial cache of solvers_write_scratch_preset() (nothing is
# downloaded), with without_luksan/luksan_probe.cmake, which writes
# what NLopt and the Tadah! targets hold. The check
# (without_luksan/check_configure_without_luksan.cmake) reads that file,
# the cache and the output: NLopt compiles no Luksan solver, tadah.solvers is
# compiled with TADAH_NLOPT_LUKSAN=0, the output says so, and no library the
# targets link is MKL; a vendor the machine lacks stops the configure step
# with CMake's message, and the check says so. Before the fix: fails, tadah.solvers
# is compiled without TADAH_NLOPT_LUKSAN=0 and the output says nothing.
add_test(NAME solvers_configure_without_luksan
    COMMAND ${CMAKE_COMMAND}
        -DSOLVERS_DIR=${_solvers_source_dir}
        -DPRESET=${_solvers_scratch_dir}/preset.cmake
        "-DGENERATOR=${CMAKE_GENERATOR}"
        -DPROBE=${CMAKE_CURRENT_SOURCE_DIR}/without_luksan/luksan_probe.cmake
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/build_without_luksan
        -P ${CMAKE_CURRENT_SOURCE_DIR}/without_luksan/check_configure_without_luksan.cmake)
set_tests_properties(solvers_configure_without_luksan PROPERTIES
    LABELS cmake
    TIMEOUT 600)
# solvers_test_without_luksan: what tadah hpo refuses in such a build.
# test_solvers_without_luksan compiles the registry of the optimisers
# (optimizer_caps.cpp) once more with TADAH_NLOPT_LUKSAN=0, the value of
# that configure, so every build runs the cases
# (without_luksan/test_without_luksan.cpp).
add_executable(test_solvers_without_luksan
    without_luksan/test_without_luksan.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/optimizer_caps.cpp)
target_compile_definitions(test_solvers_without_luksan PRIVATE
    TADAH_NLOPT_LUKSAN=0)
target_include_directories(test_solvers_without_luksan PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(test_solvers_without_luksan PRIVATE
    Catch2 nlopt tadah::compile_options)
add_test(NAME solvers_test_without_luksan COMMAND test_solvers_without_luksan)
set_tests_properties(solvers_test_without_luksan PROPERTIES
    LABELS solvers
    TIMEOUT 60)
add_test(NAME solvers_anneal_registry_sync
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/../blueprint/gen_anneal_keys.py
        --check)
set_tests_properties(solvers_anneal_registry_sync PROPERTIES
    LABELS "anneal"
    TIMEOUT 30)

# The optimiser registry, written for the documentation, which is built
# without C++: blueprint/optimizers_gen.toml, checked in, holds every
# LIB:ALGO of the caps registry (registered or refused) with its
# capabilities, its row of `tadah explain ALGO` and its `tadah explain
# LIB:ALGO` text, written by tools/solvers_registry_export.cpp.
# solvers_optimizer_registry_sync fails when the file differs from what the code
# produces, naming the command that regenerates it (blueprint/README.md).
# Before the fix: fails, the file does not exist.
cmake_path(SET _solvers_optimizers_gen NORMALIZE
    "${CMAKE_CURRENT_SOURCE_DIR}/../blueprint/optimizers_gen.toml")
add_executable(solvers_registry_export tools/solvers_registry_export.cpp)
target_link_libraries(solvers_registry_export PRIVATE tadah.core tadah.solvers)
add_custom_target(solvers_regenerate_optimizer_registry
    COMMAND solvers_registry_export --write ${_solvers_optimizers_gen}
    COMMENT "Writing ${_solvers_optimizers_gen}"
    VERBATIM)
add_test(NAME solvers_optimizer_registry_sync
    COMMAND solvers_registry_export --check ${_solvers_optimizers_gen})
set_tests_properties(solvers_optimizer_registry_sync PROPERTIES
    LABELS "docs"
    TIMEOUT 60)

# The target-file registry: blueprint/nfptarget.toml and the part files its
# meta.parts lists describe every block, key, option and PARAM key of the
# target file, for the documentation (blueprint/README.md, "The
# target-file registry"). These checks keep it equal to the parser:
#  - solvers_nfptarget_registry_python: the loader, nfptarget_registry.py, on
#    synthetic registries (tests/test_nfptarget_registry.py);
#  - solvers_nfptarget_registry_check: the registry files pass the loader's
#    checks (unknown fields, duplicate ids, references, placeholders,
#    wrappers and their blocks, the cases each entry needs, the block of
#    each example of a key, the message of each invalid case and a case
#    or a reason for each message, the length of a doc);
#  - solvers_nfptarget_registry_check_part_*: the same check of each part file
#    alone (--part);
#  - solvers_nfptarget_registry_coverage: every name the parser's sources
#    recognise has a registry entry and every registry name is one they
#    recognise (tests/check_nfptarget_coverage.py, its docstring lists what
#    the extraction cannot see); solvers_nfptarget_coverage_tool tests the
#    extraction itself (tests/test_check_nfptarget_coverage.py);
#  - the Catch2 cases "nfptarget registry ..."
#    (test_nfptarget_registry_conformance.cpp): every example of the
#    registry is accepted by the parser and every invalid line refused with
#    exactly its message; one case per file (tags [nfptarget_main],
#    [nfptarget_optimizer], [nfptarget_lines], [nfptarget_params]).
#    solvers_nfptarget_registry_conformance runs them all under the label docs
#    (tag [nfptarget_registry]); --warn NoTests: a tag that matches no test
#    case fails instead of passing;
#  - solvers_nfptarget_registry_generated: the cases derived from the
#    structured fields (below).
# Before the registry: the check, the coverage and the conformance cases
# fail, the files do not exist.
cmake_path(SET _solvers_blueprint_dir NORMALIZE
    "${CMAKE_CURRENT_SOURCE_DIR}/../blueprint")
target_compile_definitions(test_solvers PRIVATE
    "TADAH_SOLVERS_BLUEPRINT_DIR=\"${_solvers_blueprint_dir}\"")
add_test(NAME solvers_nfptarget_registry_python
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_nfptarget_registry.py)
set_tests_properties(solvers_nfptarget_registry_python PROPERTIES
    LABELS "docs"
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
add_test(NAME solvers_nfptarget_registry_check
    COMMAND ${Python3_EXECUTABLE}
        ${_solvers_blueprint_dir}/nfptarget_registry.py --check)
set_tests_properties(solvers_nfptarget_registry_check PROPERTIES
    LABELS "docs"
    TIMEOUT 60)
# One part file is checked with --part, as blueprint/README.md says: a
# reference into a part file not read is a note, not an error.
foreach(_part lines optimizer params)
    add_test(NAME solvers_nfptarget_registry_check_part_${_part}
        COMMAND ${Python3_EXECUTABLE}
            ${_solvers_blueprint_dir}/nfptarget_registry.py --check
            --part nfptarget_${_part}.toml)
    set_tests_properties(solvers_nfptarget_registry_check_part_${_part}
        PROPERTIES LABELS "docs" TIMEOUT 60)
endforeach()
# The configure messages of HPO's CMake files that refuse or warn state
# what the configure found without addressing the reader
# (tests/test_cmake_messages.py; its docstring says what it reads).
add_test(NAME solvers_cmake_messages
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_cmake_messages.py)
set_tests_properties(solvers_cmake_messages PROPERTIES
    LABELS "text"
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
cmake_path(SET _solvers_source_root NORMALIZE "${CMAKE_CURRENT_SOURCE_DIR}/..")
# The OPTIM lines are read by MLIP's OPTIM reader (src/nfptarget_syntax.cpp,
# src/nfptarget_optim.cpp): the coverage check reads MLIP's sources too.
add_test(NAME solvers_nfptarget_registry_coverage
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_nfptarget_coverage.py
        ${_solvers_source_root}
        --mlip $<TARGET_PROPERTY:tadah.mlip,SOURCE_DIR>)
set_tests_properties(solvers_nfptarget_registry_coverage PROPERTIES
    LABELS "docs"
    TIMEOUT 60)
add_test(NAME solvers_nfptarget_coverage_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_check_nfptarget_coverage.py)
set_tests_properties(solvers_nfptarget_coverage_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 60
    ENVIRONMENT "TADAH_MLIP_SOURCE_DIR=$<TARGET_PROPERTY:tadah.mlip,SOURCE_DIR>"
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
add_test(NAME solvers_nfptarget_registry_conformance
    COMMAND test_solvers "[nfptarget_registry]" --warn NoTests)
set_tests_properties(solvers_nfptarget_registry_conformance PROPERTIES
    LABELS "docs"
    TIMEOUT 120)
# The generated checks: cases derived from the structured fields of the
# registry (the blocks of each key, its repeat rule, the ranges and words
# of its arguments, the PARAM keys of each optimiser, the options of each
# line, the defaults), run through the parser by nfptarget_case_runner
# (tests/tools/nfptarget_case_runner.cpp) and compared by
# tests/check_nfptarget_generated.py, whose docstring lists the checks
# and what they cannot see. solvers_nfptarget_generated_tool tests the case
# generator, check_nfptarget_generated.py, on a synthetic registry.
# In the MPI build (TADAH_SOLVERS_MPI) the runner initialises MPI as one
# rank, as tadah does: a target file with a PC_LAMMPS line creates a LAMMPS
# instance on MPI_COMM_SELF when it is read. Before the fix:
# solvers_nfptarget_registry_generated (below) and solvers_nfptarget_corpus abort in
# that build ("MPI_Comm_rank() function was called before MPI_INIT").
add_executable(nfptarget_case_runner tools/nfptarget_case_runner.cpp)
target_link_libraries(nfptarget_case_runner PRIVATE tadah.core tadah.solvers)
# In a build without NLopt's Luksan solvers (-DNLOPT_LUKSAN=OFF) the registry,
# written for the default build, is compared with that build's own list:
# --no-luksan (the docstring of the script).
set(_solvers_no_luksan "")
if(NOT NLOPT_LUKSAN)
  set(_solvers_no_luksan --no-luksan)
endif()
add_test(NAME solvers_nfptarget_registry_generated
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_nfptarget_generated.py
        --runner $<TARGET_FILE:nfptarget_case_runner>
        --registry ${_solvers_blueprint_dir} ${_solvers_no_luksan})
set_tests_properties(solvers_nfptarget_registry_generated PROPERTIES
    LABELS "docs"
    TIMEOUT 900)
add_test(NAME solvers_nfptarget_generated_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_check_nfptarget_generated.py)
set_tests_properties(solvers_nfptarget_generated_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
# The generated tables of the target-file registry:
# blueprint/gen_nfptarget.py writes
# include/tadah/solvers/nfptarget_registry_gen.h and nfp_param_registry_gen.h
# from the registry and its loader (blueprint/README.md, "The generated
# tables"); both are checked in.
#  - solvers_nfptarget_registry_sync: gen_nfptarget.py --check fails when a
#    checked-in header is missing or differs from what the registry and
#    its loader give, naming the command that regenerates it;
#  - solvers_nfptarget_generator_tool: the header generator, gen_nfptarget.py,
#    on the synthetic registry of test_nfptarget_registry.py
#    (tests/test_gen_nfptarget.py), the headers compiled with this build's
#    C++ compiler;
#  - the Catch2 cases "nfptarget generated tables: ..." (tag
#    [nfptarget_gen], tests/test_nfptarget_registry_bindings.cpp):
#    generated tables equal the ones the parser and the startup checks
#    hold by hand (the header comment of the file lists them).
# Before the fix: the three fail, the generator and the headers do not
# exist. The target solvers_regenerate_nfptarget_registry writes the headers
# (gen_nfptarget.py --header) after a change to the registry, its loader
# or the generator. test_nfptarget_registry_bindings.cpp tests for the two
# headers with __has_include: the build compiles it again when they
# appear, change or go (solvers_depend_on_has_include(),
# has_include_rebuild/has_include_depends.cmake), so a build tree that
# compiled it without them runs the binding cases once they exist.
include(${CMAKE_CURRENT_SOURCE_DIR}/has_include_rebuild/has_include_depends.cmake)
cmake_path(SET _solvers_generated_dir NORMALIZE
    "${CMAKE_CURRENT_SOURCE_DIR}/../include/tadah/solvers")
solvers_depend_on_has_include(
    ${CMAKE_CURRENT_SOURCE_DIR}/test_nfptarget_registry_bindings.cpp
    ${_solvers_generated_dir}/nfptarget_registry_gen.h
    ${_solvers_generated_dir}/nfp_param_registry_gen.h)
# The cases on MLIP's OPTIM reader test for its headers the same way.
get_target_property(_solvers_mlip_source_dir tadah.mlip SOURCE_DIR)
foreach(_src test_nfptarget_registry_bindings.cpp
             test_nfptarget_registry_conformance.cpp test_strict_parse.cpp)
  solvers_depend_on_has_include(${CMAKE_CURRENT_SOURCE_DIR}/${_src}
      ${_solvers_mlip_source_dir}/include/tadah/mlip/nfptarget_optim.h
      ${_solvers_mlip_source_dir}/include/tadah/mlip/nfptarget_syntax.h)
endforeach()
add_custom_target(solvers_regenerate_nfptarget_registry
    COMMAND ${Python3_EXECUTABLE}
        ${_solvers_blueprint_dir}/gen_nfptarget.py --header
    COMMENT "Writing the generated tables of the target-file registry"
    VERBATIM)
add_test(NAME solvers_nfptarget_registry_sync
    COMMAND ${Python3_EXECUTABLE}
        ${_solvers_blueprint_dir}/gen_nfptarget.py --check)
set_tests_properties(solvers_nfptarget_registry_sync PROPERTIES
    LABELS "docs"
    TIMEOUT 60)
add_test(NAME solvers_nfptarget_generator_tool
    COMMAND ${CMAKE_COMMAND} -E env CXX=${CMAKE_CXX_COMPILER}
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_gen_nfptarget.py)
set_tests_properties(solvers_nfptarget_generator_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 120
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
# The frozen corpus of target files: describe_parse()
# (include/tadah/solvers/nfp_targets_testing.h) writes what the parse of a
# target file set as a canonical text, nfptarget_case_runner reads cases
# with the parser of `tadah hpo` and reports that text (mode describe), and
# tests/nfptarget_corpus.py collects the target files of the repositories
# and writes the frozen corpus, tests/data/nfptarget_corpus (its docstring
# lists the sources, what it cannot see and the files of the corpus).
#  - the Catch2 cases "describe_parse: ..." (tag [nfptarget_describe],
#    tests/test_nfptarget_describe_parse.cpp): each setting of a target
#    file is in the text, one file gives one text, a PC_OBSERVABLE kind
#    without a description is refused, the LAMMPS library of the build is
#    not in the text;
#  - solvers_nfptarget_case_runner_tool: the runner takes no option, the mode
#    describe and the cases read in place
#    (tests/test_nfptarget_case_runner.py);
#  - solvers_nfptarget_corpus_tool: the collection of the corpus, on synthetic
#    trees and on the real ones, and how `write` freezes it
#    (tests/test_nfptarget_corpus.py; the Tadah.MLIP tree when this build
#    has the `tadah` target);
#  - solvers_nfptarget_corpus: every input collected from the sources is read
#    twice and gives one text or one refusal both times, and the frozen
#    corpus holds the inputs of the sources read, each with the files it
#    reads; an input is named by its file, its example of the registry or,
#    a target file of a test of Tadah.MLIP, by its test source and the key
#    of its text (nfptarget_corpus.py, text_key()), never by a line: an
#    edit that only moves lines passes, a target file changed, added or
#    removed fails until the corpus is written again (the docstring, "A
#    stale corpus", says how);
#  - the Catch2 cases "nfptarget corpus: ..." (tag [nfptarget_corpus],
#    tests/test_nfptarget_corpus.cpp): each input of the frozen corpus read
#    by the parser of `tadah hpo` gives what the corpus holds, byte for
#    byte, and prints what it holds, with no environment override that
#    the input does not set;
#    TADAH_NFPTARGET_CORPUS_DIR names the directory.
# Before the fix: the header, the mode, the scripts and the corpus do not
# exist, and these fail.
target_compile_definitions(test_solvers PRIVATE
    "TADAH_NFPTARGET_CORPUS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/data/nfptarget_corpus\"")
# The frozen corpus of nested fits, tests/data/nested_fit_corpus: the inputs
# of the corpus above (the corpus of the writer) but those of the pages and
# the refused ones, each written by the writer as one configuration with a
# FITMODE block, and what the corpus above holds for it, rewritten by
# tests/nested_fit_corpus.py (its docstring gives the rules; CTest
# tadah_nested_fit_corpus of the umbrella's tests checks that the frozen
# corpus is what it writes). The Catch2 cases "nested fit corpus: ..." (tag
# [nested_fit_corpus], tests/test_nested_fit_corpus.cpp): each
# configuration read as `tadah train -c` reads its STAGE2
# (tools/stage_cases.h) gives what the corpus holds, byte for byte, with no
# environment override that the input does not set; the same check on the
# inputs and on the outputs of the corpus of the writer fails for each.
# TADAH_NESTED_FIT_CORPUS_DIR names the directory. Before the fix: fails,
# the corpus does not exist.
target_compile_definitions(test_solvers PRIVATE
    "TADAH_NESTED_FIT_CORPUS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/data/nested_fit_corpus\"")
# solvers_nested_fit_corpus_tool (tests/test_nested_fit_corpus.py): the rules of
# tests/nested_fit_corpus.py stop the script on what none of them rewrites,
# a line that the writer's map does not hold, a PC line given another word
# than a loss function, a FIX WEIGHTS line of other indices or values.
add_test(NAME solvers_nested_fit_corpus_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_nested_fit_corpus.py)
set_tests_properties(solvers_nested_fit_corpus_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 60
    ENVIRONMENT PYTHONDONTWRITEBYTECODE=1
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
solvers_depend_on_has_include(
    ${CMAKE_CURRENT_SOURCE_DIR}/test_nfptarget_describe_parse.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/tadah/solvers/nfp_targets_testing.h)
set(_solvers_umbrella_source_dir
    "$<$<TARGET_EXISTS:tadah>:$<TARGET_PROPERTY:tadah,SOURCE_DIR>>")
add_test(NAME solvers_nfptarget_case_runner_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_nfptarget_case_runner.py)
set_tests_properties(solvers_nfptarget_case_runner_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 120
    ENVIRONMENT "NFPTARGET_CASE_RUNNER=$<TARGET_FILE:nfptarget_case_runner>"
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
add_test(NAME solvers_nfptarget_corpus_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_nfptarget_corpus.py)
set_tests_properties(solvers_nfptarget_corpus_tool PROPERTIES
    LABELS "docs"
    TIMEOUT 120
    ENVIRONMENT "TADAH_UMBRELLA_SOURCE_DIR=${_solvers_umbrella_source_dir}"
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
add_test(NAME solvers_nfptarget_corpus
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/nfptarget_corpus.py check
        --runner $<TARGET_FILE:nfptarget_case_runner>
        --tadah-mlip=${_solvers_umbrella_source_dir})
set_tests_properties(solvers_nfptarget_corpus PROPERTIES
    LABELS "docs"
    TIMEOUT 900)
# solvers_has_include_rebuild: a source that tests for headers with
# __has_include, as test_nfptarget_registry_bindings.cpp tests for the
# generated tables, is compiled again by the build when they appear, change
# or go (has_include_rebuild/check_has_include_rebuild.cmake, on a
# throw-away project, with solvers_depend_on_has_include() of
# has_include_rebuild/has_include_depends.cmake). Before the fix: fails,
# has_include_depends.cmake does not exist; a compiler's dependency file
# records no header that __has_include did not find, so a build tree that
# had compiled test_nfptarget_registry_bindings.cpp without the headers
# kept that object after they appeared, and CTest kept its one case
# "nfptarget generated tables: the generated headers exist", which fails.
add_test(NAME solvers_has_include_rebuild
    COMMAND ${CMAKE_COMMAND}
        -DMODULE=${CMAKE_CURRENT_SOURCE_DIR}/has_include_rebuild/has_include_depends.cmake
        "-DGENERATOR=${CMAKE_GENERATOR}"
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DCXX=${CMAKE_CXX_COMPILER}
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/has_include_rebuild
        -P ${CMAKE_CURRENT_SOURCE_DIR}/has_include_rebuild/check_has_include_rebuild.cmake)
set_tests_properties(solvers_has_include_rebuild PROPERTIES
    LABELS cmake
    TIMEOUT 120)

# solvers_nfptarget_handlers_removal: the handlers of the registry-driven
# parser follow the keys of the registry
# (handlers_removal/check_handlers_removal.cmake): with a key removed from
# a copy of the registry, regenerated into the include directory the two
# probe targets below put first, src/nfptarget_handlers.cpp does not
# compile; with a key added, it compiles and the probe, which takes the
# address of every handler (nfptarget_handlers_gen.h), does not link. The
# probes are not built by default, and compile with the headers of the
# repository when the directory is empty. The test builds in this build
# tree (the probes, and tadah.solvers, which they link, brought up to date), so
# it holds the lock of the entries that do (RESOURCE_LOCK
# tadah_header_check; solvers_build_tree_locks below). Before the fix: fails,
# src/nfptarget_handlers.cpp does not exist.
set(_solvers_handlers_probe_include ${CMAKE_CURRENT_BINARY_DIR}/handlers_probe/include)
add_library(solvers_nfptarget_handlers_probe_objects OBJECT EXCLUDE_FROM_ALL
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/nfptarget_handlers.cpp)
add_executable(solvers_nfptarget_handlers_probe EXCLUDE_FROM_ALL
    ${CMAKE_CURRENT_SOURCE_DIR}/handlers_removal/probe_main.cpp
    $<TARGET_OBJECTS:solvers_nfptarget_handlers_probe_objects>)
foreach(_t solvers_nfptarget_handlers_probe_objects solvers_nfptarget_handlers_probe)
  target_include_directories(${_t} BEFORE PRIVATE
      ${_solvers_handlers_probe_include})
  target_link_libraries(${_t} PRIVATE tadah.solvers)
  set_target_properties(${_t} PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
add_test(NAME solvers_nfptarget_handlers_removal
    COMMAND ${CMAKE_COMMAND}
        -DPYTHON=${Python3_EXECUTABLE}
        -DSOLVERS_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/..
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DPROBE_INCLUDE_DIR=${_solvers_handlers_probe_include}
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/handlers_removal
        -DOBJECTS_TARGET=solvers_nfptarget_handlers_probe_objects
        -DPROBE_TARGET=solvers_nfptarget_handlers_probe
        "-DPROBE_OBJECT_DIRS=${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/solvers_nfptarget_handlers_probe_objects.dir|${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/solvers_nfptarget_handlers_probe.dir"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/handlers_removal/check_handlers_removal.cmake)
set_tests_properties(solvers_nfptarget_handlers_removal PROPERTIES
    LABELS cmake
    TIMEOUT 1800
    RESOURCE_LOCK tadah_header_check)

# solvers_build_tree_locks: every CTest entry of HPO that builds in this build
# tree (its command runs `--build <tree>` or passes -DBUILD_DIR=<tree>)
# holds RESOURCE_LOCK tadah_header_check, as the header checks and the
# other entries that build in the tree do, or RUN_SERIAL
# (check_build_tree_locks.py, which reads `ctest --show-only=json-v1`):
# two such entries at once under `ctest -j` would build one tree together.
# Before the fix: fails, solvers_nfptarget_handlers_removal holds no lock.
add_test(NAME solvers_build_tree_locks
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_build_tree_locks.py
        --ctest ${CMAKE_CTEST_COMMAND}
        --build-dir ${CMAKE_BINARY_DIR}
        --source ${CMAKE_CURRENT_SOURCE_DIR}/..)
set_tests_properties(solvers_build_tree_locks PROPERTIES
    LABELS cmake
    TIMEOUT 120)
# The check itself, on synthetic ctest output
# (tests/test_check_build_tree_locks.py).
add_test(NAME solvers_build_tree_locks_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_check_build_tree_locks.py)
set_tests_properties(solvers_build_tree_locks_tool PROPERTIES
    LABELS cmake
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

# Boost drift gate: every Boost header HPO includes must be in the Boost
# Tadah vendors (MLIP's external/boost, on HPO's include path through
# tadah.mlip), so the build never depends on a system Boost. The include
# directories are joined with ':' (no ';' in add_test() arguments).
add_test(NAME solvers_vendored_boost_includes
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored_boost.py
        ${CMAKE_CURRENT_SOURCE_DIR}/..
        "$<JOIN:$<TARGET_PROPERTY:boost_iostream,INTERFACE_INCLUDE_DIRECTORIES>,:>"
        --cxx ${CMAKE_CXX_COMPILER})
set_tests_properties(solvers_vendored_boost_includes PROPERTIES
    TIMEOUT 60)
# The gate itself, on fake trees (tests/test_check_vendored_boost.py).
add_test(NAME solvers_vendored_boost_gate_tool
    COMMAND ${CMAKE_COMMAND} -E env CXX=${CMAKE_CXX_COMPILER}
        ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_check_vendored_boost.py)
set_tests_properties(solvers_vendored_boost_gate_tool PROPERTIES
    TIMEOUT 60)

# The vendored ASA's upstream files keep their bytes, CRLF line endings
# included: the TADAH-PATCH hunks of asa.c are written in them
# (external/asa/TADAH-PATCHES.md; check_vendored_asa.py).
# solvers_vendored_asa_line_endings: every line of asa.c, asa.h, asa_usr_asa.h,
# ASA-LICENSE, ASA-NOTES and ASA-README.txt ends in CRLF. Before the fix:
# passes as well (a pin of the bytes; solvers_vendored_asa_gate_tool shows it
# fails on an LF or mixed file).
add_test(NAME solvers_vendored_asa_line_endings
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored_asa.py
        ${CMAKE_CURRENT_SOURCE_DIR}/..)
set_tests_properties(solvers_vendored_asa_line_endings PROPERTIES
    TIMEOUT 60)
# solvers_vendored_asa_gitattributes: with HPO's .gitattributes, git stores those
# files' bytes unchanged under core.autocrlf=input, core.autocrlf=true and a
# global attributes file '* text eol=lf' (git add --renormalize, and git add
# of an edit, in a scratch repository). Skipped when CMake finds no git; one
# --git=<path> token: MLIP's add_test() drops an empty argument.
# Before the fix: fails, every file under each setting ("attributes read:
# none"): nothing kept git from converting the CRLF endings to LF, which would
# have rewritten every line of asa.c.
find_package(Git QUIET)
add_test(NAME solvers_vendored_asa_gitattributes
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_vendored_asa.py
        ${CMAKE_CURRENT_SOURCE_DIR}/..
        --git=${GIT_EXECUTABLE})
set_tests_properties(solvers_vendored_asa_gitattributes PROPERTIES
    TIMEOUT 120
    SKIP_RETURN_CODE 77)
# The gate itself, on fake trees (tests/test_check_vendored_asa.py); its git
# cases are skipped without git (GIT), and the entry is then Skipped.
# Before the fix: passes as well (the gate's own unit test).
add_test(NAME solvers_vendored_asa_gate_tool
    COMMAND ${CMAKE_COMMAND} -E env GIT=${GIT_EXECUTABLE}
        ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_check_vendored_asa.py)
set_tests_properties(solvers_vendored_asa_gate_tool PROPERTIES
    TIMEOUT 120
    SKIP_REGULAR_EXPRESSION "\nOK \\(skipped=[0-9]+"
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")
# solvers_asa_headers_pedantic: the configuration headers of the vendored ASA and
# asa_usr_asa.h compile together in a C++ translation unit under
# -pedantic-errors, as test_asa.cpp and test_asa_golden_pristine_tu.cpp
# include them (asa_headers/check_asa_headers.cmake). The flags are those of
# GCC and Clang.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_test(NAME solvers_asa_headers_pedantic
      COMMAND ${CMAKE_COMMAND}
          -DCXX=${CMAKE_CXX_COMPILER}
          -DEXTERNAL=${CMAKE_CURRENT_SOURCE_DIR}/../external
          -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/asa_headers
          -P ${CMAKE_CURRENT_SOURCE_DIR}/asa_headers/check_asa_headers.cmake)
  set_tests_properties(solvers_asa_headers_pedantic PROPERTIES
      LABELS cmake
      TIMEOUT 60)
endif()

# The MPI build's suite (TADAH_SOLVERS_MPI) is not the serial build's, and the
# serial checks never run it: solvers_mpi_build_tests_lint reads every test
# source here (*.cpp, *.h, *.hpp, subdirectories included) as the MPI build
# compiles it and fails a TEST_CASE that builds a PcWorkerPool or requests
# PC_ISOLATION PROCESS there (which that build does not have, and refuses)
# without SKIP_WITHOUT_PC_PROCESS_WORKERS() as its first statement
# (pc_process_workers.h), such a pool or request outside every TEST_CASE
# body, and, in every build's view, any use of the LAMMPS class other than
# as a pointer, a reference or a smart-pointer holder: an instance comes
# from LammpsRunner::create_instance, which runs it on the build's
# communicator (check_mpi_build_tests.py; its docstring lists what it does
# not see). In every build. The serial build's test_solvers backs the pool part
# at run time (pc_process_workers.h).
# Before the fix: fails, 15 cases -- the 12 pc pool cases that build a pool
# (7 skipped through a macro of their file, 5 not at all; one of them the
# width check, whose pools are temporaries), the 2 'Two runs in one process'
# cases under PC_ISOLATION PROCESS, and the startup-strategy case whose
# section asks for PC_ISOLATION PROCESS without a PC_LAMMPS line and said
# nothing of the MPI build's refusal of it (it passed there: the strategy
# is refused first, which it now checks in that build).
add_test(NAME solvers_mpi_build_tests_lint
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_mpi_build_tests.py
        ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(solvers_mpi_build_tests_lint PROPERTIES
    TIMEOUT 60)
# The check itself, on synthetic sources (tests/test_check_mpi_build_tests.py).
# Before the fix: passes as well (the check's own unit test).
add_test(NAME solvers_mpi_build_tests_lint_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_check_mpi_build_tests.py)
set_tests_properties(solvers_mpi_build_tests_lint_tool PROPERTIES
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

# CTest runs every test case in a process of its own, many at a time, and
# all of them share the temporary directory. A file or directory that a test
# names by a clock reading alone has the same name in two processes that
# read the same tick: one reads the other's journal, or removes the other's
# directory. solvers_temp_names_lint reads every source of this directory and
# MLIP's test_embed_tools.cpp, and fails a statement that makes text from a
# clock reading (time_since_epoch) without the process id (getpid), mkdtemp
# or mkstemp (check_temp_names.py; its docstring lists what it does not
# see). The tests of HPO take such a name from solvers_test::unique_temp_path
# (scratch_tmpdir.h): the stem, the process id and a count of the names the
# process has taken.
# Before the fix: fails, 71 statements in 53 sources.
set(_solvers_temp_name_sources
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../mlip/tests/test_embed_tools.cpp)
add_test(NAME solvers_temp_names_lint
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/check_temp_names.py
        ${_solvers_temp_name_sources}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(solvers_temp_names_lint PROPERTIES
    TIMEOUT 60)
# The check itself, on synthetic sources (tests/test_check_temp_names.py).
# Before the fix: passes as well (the check's own unit test).
add_test(NAME solvers_temp_names_lint_tool
    COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test_check_temp_names.py)
set_tests_properties(solvers_temp_names_lint_tool PROPERTIES
    TIMEOUT 60
    FAIL_REGULAR_EXPRESSION "\nRan 0 tests ")

if(TADAH_SOLVERS_MPI)
    # tadah.solvers without tadah.mlip beside it, as for test_solvers above.
    add_executable(test_solvers_anneal_mpi mpi/test_anneal_mpi.cpp)
    target_link_libraries(test_solvers_anneal_mpi PRIVATE
        tadah.solvers MPI::MPI_CXX)
    configure_file(
        mpi/run_anneal_mpi_matrix.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/run_anneal_mpi_matrix.cmake
        @ONLY)
    add_test(NAME solvers_anneal_mpi_matrix
        COMMAND ${CMAKE_COMMAND}
            -DTEST_EXE=$<TARGET_FILE:test_solvers_anneal_mpi>
            -P ${CMAKE_CURRENT_BINARY_DIR}/run_anneal_mpi_matrix.cmake)
    set_tests_properties(solvers_anneal_mpi_matrix PROPERTIES
        LABELS "anneal;mpi"
        TIMEOUT 180)

    # A signal that one rank receives ends every rank as a signal stop, and
    # an error of the noise calibration on one rank ends every rank
    # (mpi/test_signal_mpi.cpp): one entry per scenario, each run at 1, 2
    # and 4 ranks (mpi/run_signal_mpi.cmake.in); CORE's stop flag is never
    # lowered, so a scenario is a process of its own.
    add_executable(test_solvers_signal_mpi mpi/test_signal_mpi.cpp)
    target_link_libraries(test_solvers_signal_mpi PRIVATE
        tadah.solvers MPI::MPI_CXX)
    configure_file(
        mpi/run_signal_mpi.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/run_signal_mpi.cmake
        @ONLY)
    foreach(_scenario pt_noise_first pt_noise_last pa_noise_first
                      pa_noise_last pt_noise_error_first pt_noise_error_last
                      pt_seed pt_t0 pt_pass2 pt_jitter pt_init pt_rung
                      pa_seed pa_t0 pa_init pa_sweep)
        add_test(NAME solvers_mpi_signal_${_scenario}
            COMMAND ${CMAKE_COMMAND}
                -DTEST_EXE=$<TARGET_FILE:test_solvers_signal_mpi>
                -DSCENARIO=${_scenario}
                -P ${CMAKE_CURRENT_BINARY_DIR}/run_signal_mpi.cmake)
        set_tests_properties(solvers_mpi_signal_${_scenario} PROPERTIES
            LABELS "mpi;shutdown"
            TIMEOUT 400)
    endforeach()

    # Multi-rank nested fits end to end (mpi/solvers_mpi_e2e.py): the RESTART
    # and gradient-search refusals, the LAMMPS fast kernels, the density
    # gates and the density report on 1 and 2 ranks, and a startup check
    # that one rank fails alone (output_refusal). The cases run the
    # built `tadah` (Skipped, 77, in a build without it), and the nested
    # fit of today's files, which tadah hpo ran, by the program of the
    # test tree tadah_nested_three_files. Every argument is
    # one --key=value token: MLIP's add_test() drops an empty argument.
    # The launcher's flags as one shell-quoted string each (no ';').
    string(REPLACE ";" " " _mpi_preflags "${MPIEXEC_PREFLAGS}")
    string(REPLACE ";" " " _mpi_postflags "${MPIEXEC_POSTFLAGS}")
    foreach(_case restart_refusal gradient_refusal eamfast rhogates
                  output_refusal)
        add_test(NAME solvers_mpi_e2e_${_case}
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/mpi/solvers_mpi_e2e.py
                --case=${_case}
                --mpiexec=${MPIEXEC_EXECUTABLE}
                --numproc-flag=${MPIEXEC_NUMPROC_FLAG}
                "--preflags=${_mpi_preflags}"
                "--postflags=${_mpi_postflags}"
                "--tadah=$<$<TARGET_EXISTS:tadah>:$<TARGET_FILE:tadah>>"
                "--nested=$<$<TARGET_EXISTS:tadah_nested_three_files>:$<TARGET_FILE:tadah_nested_three_files>>"
                --data=${CMAKE_CURRENT_SOURCE_DIR}/data/ta
                --workdir=${CMAKE_CURRENT_BINARY_DIR}/solvers_mpi_e2e)
        set_tests_properties(solvers_mpi_e2e_${_case} PROPERTIES
            LABELS "mpi;e2e"
            TIMEOUT 600
            SKIP_RETURN_CODE 77)
    endforeach()
endif()

# Tests whose expectations held with one C library only, run with another.
# other_c_library.c stands in for a C library that makes other choices than
# the one of this build where the C standard and POSIX leave the choice to
# the library: the texts of strerror, the last bit of sin, cos and exp, the
# order in which qsort_r leaves elements that compare equal. Each entry
# loads it before the C library (LD_PRELOAD, which the dynamic linker of
# Linux reads) and names the choice in TADAH_TEST_C_LIBRARY; the test case
# checks, in every build, that the file is loaded and that the choice
# changes what the program gets from the C library (other_c_library.h).
#   solvers_check_other_error_texts       the four cases of test_nfp_check.cpp
#       that expect the text of an error number (tag [error_text]: ELOOP,
#       EACCES, ENXIO) with other texts. Run by the superuser, the two
#       EACCES cases skip themselves (no permission stops its writes), and
#       the entry checks ELOOP and ENXIO only. Before the fix: fails, 8
#       assertions; the texts were expected in glibc's words ("... cannot
#       be opened: error 40 in the words of another C library (tadah hpo
#       rewrites it)" == "... Too many levels of symbolic links ...").
#   solvers_fd_bounds_goldens_other_libm  "fd bounds: the in-house rule's
#       interior gradients are those of d5457d0, bit for bit" with sin, cos
#       and exp one ulp above the C library's. Before the fix: fails, 20 of
#       the 45 gradient components ('same_bits(g(i), gd.g[i])'); the
#       objective called the C library.
#   solvers_nlopt_sort_other_order    "NLopt sorts with its own sort, not the
#       C library's" (test_nlopt_sort.cpp, tags [nlopt][sort]) with equal
#       elements reversed by qsort_r. Before the fix: fails ("1613 == 0":
#       NLopt sorted with the C library's qsort_r).
#   solvers_nlopt_sort_keep_order     the same case with equal elements kept in
#       their input order by qsort_r. Before the fix: fails ("778 == 0").
# NLopt is built to sort with its own sort (CMakeLists.txt of HPO), so the
# two sort entries check, in every build, that the stand-in is the qsort_r
# of the process and that NLopt's sort is not that one.
# With AddressSanitizer the entries run with ASAN_OPTIONS set to
# verify_asan_link_order=0: its runtime then accepts a library loaded
# before it. That value replaces an ASAN_OPTIONS of the environment for
# these entries.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(solvers_test_other_c_library MODULE other_c_library.c)
    target_link_libraries(solvers_test_other_c_library PRIVATE ${CMAKE_DL_LIBS} m)
    add_dependencies(test_solvers solvers_test_other_c_library)
    set(_solvers_other_c_library_env
        "LD_PRELOAD=$<TARGET_FILE:solvers_test_other_c_library>")
    if(TADAH_ENABLE_ASAN)
        list(APPEND _solvers_other_c_library_env
             "ASAN_OPTIONS=verify_asan_link_order=0")
    endif()
    add_test(NAME solvers_check_other_error_texts
        COMMAND test_solvers "[error_text]" --warn NoTests)
    set_tests_properties(solvers_check_other_error_texts PROPERTIES
        ENVIRONMENT "${_solvers_other_c_library_env};TADAH_TEST_C_LIBRARY=strerror")
    add_test(NAME solvers_fd_bounds_goldens_other_libm
        COMMAND test_solvers "[fd_goldens]" --warn NoTests)
    set_tests_properties(solvers_fd_bounds_goldens_other_libm PROPERTIES
        ENVIRONMENT "${_solvers_other_c_library_env};TADAH_TEST_C_LIBRARY=libm")
    foreach(_order other keep)
        add_test(NAME solvers_nlopt_sort_${_order}_order
            COMMAND test_solvers "[nlopt][sort]" --warn NoTests)
        set_tests_properties(solvers_nlopt_sort_${_order}_order PROPERTIES
            ENVIRONMENT "${_solvers_other_c_library_env};TADAH_TEST_C_LIBRARY=sort_${_order}")
    endforeach()
endif()

# tadah.solvers_headers (ctest -L headers): every header of include/
# compiles on its own and twice in a row (the build support's
# tadah_add_header_check). Before the fix: fails on nfp_host_impl.hpp,
# which does not include nfp_host.h ('expected initializer before <').
tadah_add_header_check(tadah.solvers)

# tadah.solvers_text (ctest -L text): no line of the repository's text files
# carries a person's initials, a reference to co-workers, a decision
# attributed to the code's owner, the name of an AI tool, a note kept
# outside the repository or filler wording (the build support's
# tadah_add_text_check). Before the fix: fails, 231 lines: 134 with a person's
# initials, 55 decision notes, 41 workspace notes and .gitignore's entry for
# an AI tool's state directory.
tadah_add_text_check(tadah.solvers)

# `tadah train` on two MPI ranks
# (mpi/train_ranks_mpi.py): a plain fit and a nested fit whose stage 2 runs
# NLOPT:LN_BOBYQA are refused, rank 0 alone printing the refusal, and one
# whose stage 2 runs TADAH:ANNEAL_PT with stage 1 on TADAH:SVD runs; at the
# end of a nested fit rank 0 names the values at a bound of the potential
# that the run writes, or the journal of the rank that found it (end_bound).
# The cases run the built `tadah` (Skipped, 77, in a build without it) on the
# datasets of the tutorial of Nested Fitting. Every argument is one
# --key=value token, and the launcher's flags one shell-quoted string each,
# as for solvers_mpi_e2e.
# Before the fix: plain fails (each rank fits and writes pot_single.tadah),
# and so does bobyqa (each rank refuses the run with the text of tadah hpo);
# anneal_pt passes as well (a pin). Before the fix of the end lines:
# end_bound fails, its run with SEED 11 naming no value of the potential of
# rank 1 (those of the best of rank 0 alone, which has none).
# without_block: a configuration without a FITMODE block at VERBOSE 2 (-v 2,
# a VERBOSE line) is refused, the standard output of the launch the
# configuration with the block alone, which passes --dry-run. Before the
# fix: fails, rank 1 logging "INFO: Running tadah train" there.
# empty: a plain fit on 1 rank whose EFILTER drops every structure is
# refused, naming the dataset and the EFILTER line. Before the fix: fails,
# the run writing a potential of zero linear parameters.
if(TADAH_SOLVERS_MPI)
    string(REPLACE ";" " " _train_ranks_preflags "${MPIEXEC_PREFLAGS}")
    string(REPLACE ";" " " _train_ranks_postflags "${MPIEXEC_POSTFLAGS}")
    foreach(_case plain bobyqa anneal_pt end_bound without_block empty)
        add_test(NAME solvers_mpi_train_ranks_${_case}
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/mpi/train_ranks_mpi.py
                --case=${_case}
                --mpiexec=${MPIEXEC_EXECUTABLE}
                --numproc-flag=${MPIEXEC_NUMPROC_FLAG}
                "--preflags=${_train_ranks_preflags}"
                "--postflags=${_train_ranks_postflags}"
                "--tadah=$<$<TARGET_EXISTS:tadah>:$<TARGET_FILE:tadah>>"
                --data=${CMAKE_CURRENT_SOURCE_DIR}/../../docs/source/nfp/files/data
                --workdir=${CMAKE_CURRENT_BINARY_DIR}/train_ranks_mpi)
        set_tests_properties(solvers_mpi_train_ranks_${_case} PROPERTIES
            LABELS "mpi;e2e"
            TIMEOUT 300
            SKIP_RETURN_CODE 77)
    endforeach()
endif()
