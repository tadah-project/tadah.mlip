# SPDX-License-Identifier: LGPL-2.1-or-later
# tadah_without_nfp: the tadah executable as a build with
# -DTADAH_ENABLE_SOLVERS=OFF makes it, in a build with it: tadah's sources (TADAH_SRC_FILES)
# and include directories, compiled without TADAH_ENABLE_SOLVERS and linked as the
# umbrella links tadah without NFP (tadah::compile_options, tadah.mlip, OpenMP
# with TADAH_ENABLE_OPENMP, LAPACK, AddressSanitizer with TADAH_ENABLE_ASAN),
# with no HPO and no LAMMPS. Not part of `all`: the CTest entry
# tadah_without_nfp_links (../CMakeLists.txt) builds and runs it. The
# mallinfo2() and mallinfo() of tadah (src/mallinfo_shim.cpp) are left out:
# they change nothing a source can refer to.

# This directory compiles without the umbrella's TADAH_ENABLE_SOLVERS
# (add_compile_definitions in Tadah.MLIP/CMakeLists.txt).
get_directory_property(_tadah_defs COMPILE_DEFINITIONS)
list(REMOVE_ITEM _tadah_defs TADAH_ENABLE_SOLVERS)
set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "${_tadah_defs}")

add_executable(tadah_without_nfp EXCLUDE_FROM_ALL ${TADAH_SRC_FILES}
  "${PROJECT_SOURCE_DIR}/src/info.cpp")
target_include_directories(tadah_without_nfp PRIVATE
  ${PROJECT_SOURCE_DIR}/include
  ${PROJECT_SOURCE_DIR}/external/CLI11/include
  ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(tadah_without_nfp PRIVATE
  tadah::compile_options tadah.mlip)
if(TADAH_ENABLE_OPENMP)
  target_link_libraries(tadah_without_nfp PRIVATE OpenMP::OpenMP_CXX)
endif()
if(NOT TADAH_BUILD_DOCS_ONLY)
  target_link_libraries(tadah_without_nfp PRIVATE ${LAPACK_LIBRARIES})
endif()
if(TADAH_ENABLE_ASAN)
  target_compile_options(tadah_without_nfp PRIVATE
    -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_libraries(tadah_without_nfp PRIVATE -fsanitize=address)
endif()

# test_tadah_without_nfp: test_tadah as a build without TADAH_ENABLE_SOLVERS
# makes it, in a build with it: the same sources (TEST_SOURCES and the CLI
# sources test_tadah compiles, ../CMakeLists.txt), include directories and
# definitions, compiled without TADAH_ENABLE_SOLVERS and linked as test_tadah
# is without NFP (no HPO, no LAMMPS). Not part of `all`: the CTest entry
# tadah_without_nfp_tests (../CMakeLists.txt) builds it and runs its
# [not-built] cases (without_nfp/check_tests_without_nfp.cmake).
add_executable(test_tadah_without_nfp EXCLUDE_FROM_ALL
  ${TEST_SOURCES}
  "${PROJECT_SOURCE_DIR}/src/cli_task.cpp"
  "${PROJECT_SOURCE_DIR}/src/tadah_cli.cpp"
  "${PROJECT_SOURCE_DIR}/src/info.cpp")
target_include_directories(test_tadah_without_nfp PRIVATE
  ${PROJECT_SOURCE_DIR}/tests
  ${PROJECT_SOURCE_DIR}/external/CLI11/include
  ${PROJECT_SOURCE_DIR}/include
  ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(test_tadah_without_nfp PRIVATE
  tadah::compile_options Catch2 tadah.core tadah.models tadah.mlip)
target_compile_definitions(test_tadah_without_nfp PRIVATE
  TADAH_DOCS_SOURCE_DIR="${PROJECT_SOURCE_DIR}/docs/source"
  TADAH_MLIP_TESTS_DATA_DIR="${PROJECT_SOURCE_DIR}/mlip/tests/tests_data"
  TADAH_PUBLISHED_MLIPS_DIR="${PROJECT_SOURCE_DIR}/docs/source/mlips"
  TADAH_PUBLISHED_TABLES_DIR="${PROJECT_SOURCE_DIR}/tests/published_tables"
  TADAH_QUICKSTART_DIR="${PROJECT_SOURCE_DIR}/docs/source/quickstart"
  TADAH_CLI_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/CLI"
  TADAH_WITHOUT_BLOCK_DIR="${PROJECT_SOURCE_DIR}/tests/fitmode_writer/without_block"
  TADAH_TUTORIAL_DIR="${PROJECT_SOURCE_DIR}/docs/source/nfp/files"
  TADAH_THREE_FILES_DIR="${PROJECT_SOURCE_DIR}/tests/fitmode_writer/three_files"
  TADAH_LAMMPS_POTS_DIR="${PROJECT_SOURCE_DIR}/lammps/tests/tests_data/pots"
  TADAH_EARLIER_PUBLISHED_DIR="${PROJECT_SOURCE_DIR}/tests/earlier_published"
  TADAH_MLIP_TESTS_DATA_DIR="${PROJECT_SOURCE_DIR}/mlip/tests/tests_data")

# tadah info (src/info.cpp, which tadah and test_tadah take from the
# library tadah_info): its build type, and the header of the commit, which
# the target tadah_build_commit writes (../../CMakeLists.txt).
foreach(_tadah_info_user tadah_without_nfp test_tadah_without_nfp)
  target_compile_definitions(${_tadah_info_user} PRIVATE
    TADAH_BUILD_TYPE="$<CONFIG>")
  add_dependencies(${_tadah_info_user} tadah_build_commit)
endforeach()
