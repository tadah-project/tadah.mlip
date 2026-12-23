// SPDX-License-Identifier: LGPL-2.1-or-later
/**
 * @file info.h
 * @brief `tadah info`: the version of the program, its build and the major
 *        bugs known at its release.
 *
 * The build facts come from headers that the build writes (CMake, at
 * configure time; the commit, at build time) and from the definitions the
 * program is compiled with (TADAH_ENABLE_OPENMP, TADAH_SOLVERS_MPI,
 * TADAH_ENABLE_SOLVERS): `tadah info` reads nothing at run time but the
 * blueprint, and no other command reads them.
 */

#ifndef TADAH_MLIP_CLI_INFO_H
#define TADAH_MLIP_CLI_INFO_H

#include <tadah/core/blueprint_parser.h>
#include <tadah/mlip/engines/iengine.h>

#include <string>

namespace tadah {
namespace mlip {
namespace cli {

/**
 * @brief How this program was built.
 */
struct BuildInfo {
  std::string build_type;      ///< CMAKE_BUILD_TYPE (the configuration).
  std::string compiler;        ///< The C++ compiler and its version.
  /// MKL or OpenBLAS by the files of LAPACK_LIBRARIES, else the names of
  /// those files.
  std::string linear_algebra;
  bool openmp = false;         ///< Compiled with TADAH_ENABLE_OPENMP.
  bool mpi = false;            ///< Compiled with TADAH_SOLVERS_MPI.
  bool nested_fitting = false; ///< Compiled with TADAH_ENABLE_SOLVERS.
  /// The commit of the sources, for a build from their git checkout;
  /// empty otherwise.
  std::string commit;
};

/** @brief The build of this program. */
BuildInfo build_info();

/**
 * @brief The section "Known bugs" of `tadah info`: one line per bug of
 *        @p known with the address of its issue, or "none known", then
 *        the line of the tracker.
 */
std::string known_bugs_section(const core::KnownBugs &known);

/**
 * @brief What `tadah info` prints: the sections Program, Build and Known
 *        bugs, from @p build and the embedded blueprint.
 */
std::string info_text(const BuildInfo &build);

/**
 * @brief What `tadah info deprecated` prints: the section Deprecated, the
 *        items of core::deprecations() by kind, and the section Retired,
 *        the retired keys, options and commands of the embedded blueprint;
 *        one line per item with what replaces it and, for a deprecated
 *        item whose entry sets it, the release that drops it.
 */
std::string deprecated_text();

/**
 * @brief The engine of `tadah info deprecated`, which takes no option and
 *        prints deprecated_text() on standard output (rank 0 alone in an
 *        MPI run).
 */
class InfoDeprecatedEngine : public engines::IEngine {
public:
  void validate(const mlip::Task &task) override;
  int run(mlip::Task &task) override;
};

/**
 * @brief The engine of `tadah info`, which takes no option and prints
 *        info_text(build_info()) on standard output (rank 0 alone in an MPI
 *        run).
 */
class InfoEngine : public engines::IEngine {
public:
  void validate(const mlip::Task &task) override;
  int run(mlip::Task &task) override;
};

}  // namespace cli
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_CLI_INFO_H
