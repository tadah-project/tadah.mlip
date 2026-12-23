// SPDX-License-Identifier: LGPL-2.1-or-later
// test_tadah_cli_exit_status.cpp
//
// A task that fails inside its engine must make `tadah` exit non-zero.
// IEngine::run returns a status; the scheduler runs the engines and the CLI
// returns the outcome to main(). An `hpo` task whose training configuration
// has neither a training DBFILE nor an ATOM key is rejected by the HPO
// engine during run() (after its validate() step passed), so the run
// produces nothing; the process must not report success. Likewise a run
// whose best potential cannot be saved: NLopt used to swallow that
// fatal error as a graceful "nlopt failure" and the run exited 0.
//
// The [validation-metric] cases run `tadah hpo` with PC_FRMSE: FORCE and
// STRESS (from -c, the default, or -F/-S) decide only what training fits;
// validation predicts forces because PC_FRMSE asks for them, the journal says
// where FORCE/STRESS came from, and FORCE in the --validation file is refused
// at its line. The [startup] cases run `tadah hpo` with a PRESTAGE refinement
// on NLOPT:GN_DIRECT_L, which does not start at its candidate, and with an
// INNER block that names a global optimiser (no nested global search), and
// with a PLAIN NLOPT:GN_DIRECT_L under an INIT block with a METHOD line,
// whose points it would never evaluate; each is refused at startup, at its
// line; a RESTART block on that search, which has no effect on it, is
// warned about at startup, naming its line.
//
// The [data] cases run the `tadah data` tools on small structure files:
// `data convert` on a file that is not DFT output, or that does not exist,
// exits non-zero with a message naming the file (and the recognised
// formats) instead of crashing; `data print -s` and `data write -s` read a
// structure file; `data dedup` needs --threshold, keeps the first
// of each set of equal structures, and matches atoms independently of their
// order and periodically. They need no HPO and run in every build.
//
// The [coincident] cases: `tadah predict`, `tadah train` and `tadah hpo`
// refuse a dataset holding a structure with two atoms at the same position
// before they predict, train or evaluate, naming the structure and the atoms
// (NNFinder's refusal). The predict and train cases run in every build, the
// hpo case needs NFP.
//
// The [index] cases run `tadah data print`, `tadah analysis descriptor` and
// `tadah analysis bfunc` with -i: the indices are 1-based, parsed strictly
// and checked against the number of structures (or basis functions) before
// anything is read; they run in every build.
//
// The [descriptor] case runs `tadah train` with a TYPE2B descriptor whose
// grid keys are not set; it runs in every build.
//
// The [oalgo] cases run `tadah train` with OALGO 4 and OALGO 2 on fewer
// data rows than weights, and on fewer non-zero data rows than weights (a
// structure of priority 0; a dimer's y and z force rows and an isolated
// atom's energy, of priority 1); they run in every build.
//
// The [kernel_line] case runs `tadah train` twice and `tadah predict` in one
// process: each prints the settings line of its kernel; it runs in every
// build.
//
// The [one_command] cases run `tadah` with --task (no option of tadah or of
// a command), with two commands on one command line (refused before either
// runs) and with a command that groups others alone (refused, naming its
// commands); they run in every build.
//
// The [not-built] cases run `tadah hpo`,
// `tadah -h`, `tadah hpo -h` and `tadah explain hpo`: a tadah built without
// TADAH_ENABLE_SOLVERS refuses hpo before any task runs, naming the build
// option, and its help says so; a tadah with NFP does not.
//
// The [eam_table] cases run `tadah expand` and `tadah train` on a setfl
// table whose header crystal or r grid is refused.
//
// The [potential record] and [dataset keys] cases run `tadah train`, `tadah
// predict` and, with NFP, `tadah hpo`: the training record of
// the potentials they write, the keys that prepared the training data (in the
// record, ignored by predict and by a retrain from a potential), and
// predict's LSCALE.
//
// The [nonlinear] cases run `tadah train`, `tadah predict` and `tadah hpo`
// with every non-linear model (M_KRR Kern_RBF, Kern_Polynomial,
// Kern_Quadratic, Kern_LQ, Kern_Sigmoid; M_BLR BF_Polynomial2), which the design matrix's column-layout check refused,
// and `tadah predict` with a KRR potential whose basis does not fit. The hpo
// case needs NFP.
//
// The cases of the nested fit of today's three files, which tadah hpo ran,
// run it without the command, which is retired (run_nested(),
// nested_without_command.h); those of its command line check its refusal.
// The [nfp-check] cases run that fit with --check and of a
// configuration file with CHECK true: a valid setup prints its summary and
// exits 0
// without an evaluation or a file; a target file with an unknown key, a
// missing dataset and a DUMP or BDUMP directory in a directory that does
// not exist exit non-zero with the message of `tadah hpo`; a run with CHECK
// false, given or by default, writes no CHECK line into its potentials;
// CHECK is a setting of the run: `tadah train` writes no CHECK key line,
// and `tadah hpo -c` of a potential with a CHECK true line runs. They need
// NFP.
//
// A plain fit of `tadah train` that starts from no potential reads a
// configuration with a FITMODE block (write_plain_fit): the text that the
// writer of the test tree, tadah_write_fitmode, writes of the configuration
// the case wrote in the form without the block. A retrain of `tadah train`
// from a potential reads a configuration that includes the potential with
// CONFIG and holds a FITMODE block (write_retrain): the text that the
// writer writes of the copy of the potential with a DBFILE line that the
// case retrained from, its CONFIG line naming the potential. The cases that
// keep the form without the block say why; tadah train refuses that form,
// and they run the configuration that its refusal prints (train_printed),
// with the line of each option that sets a key, or check the refusal.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/config_lines.h>
#include <tadah/core/config_tree.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/registry.h>
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/core/potential_format.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/row_weights.h>  // kGPaInEvPerA3
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/structure_readers/vasp_poscar_reader.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <set>
#include <initializer_list>
#include <iomanip>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include <tuple>
#include <vector>

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/solvers/io_retry.h>
#include <tadah/mlip/retired_command.h>

#include "nested_without_command.h"
#endif  // TADAH_ENABLE_SOLVERS

namespace {

struct TempFile {
  std::string path;
  TempFile(const std::string& stem, const std::string& body) {
    path = (std::filesystem::temp_directory_path() /
            ("tadah_cli_exit_" + stem + "_" + std::to_string(::getpid()))).string();
    std::ofstream os(path);
    os << body;
  }
  ~TempFile() { std::remove(path.c_str()); }
};

/* A scratch working directory for the run's outputs, restored on exit.
 * Each test case names its own directory (`stem`), and a directory left
 * behind by a crashed process with the same pid is removed first, so no
 * stale best_pot.tadah or journal can be read as this run's output. */
struct ScratchCwd {
  std::filesystem::path dir, old;
  explicit ScratchCwd(const std::string& stem = "run")
      : dir(std::filesystem::temp_directory_path() /
            ("tadah_cli_exit_" + stem + "_" + std::to_string(::getpid()))),
        old(std::filesystem::current_path()) {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::filesystem::current_path(dir);
  }
  ~ScratchCwd() {
    std::error_code ec;
    std::filesystem::current_path(old, ec);
    std::filesystem::remove_all(dir, ec);
  }
};

std::string slurp(const std::filesystem::path& p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

/* ---- helpers of the [validation-metric] cases ------------------------ */

/* Redirects file descriptors 1 and 2 to the files <stem>.stdout and
 * <stem>.stderr in the working directory while it lives. NfpStrategy reports
 * an error on std::cerr and the Logger writes to std::cout; redirecting the
 * descriptors (not the streams' rdbuf) also catches C stdio and stays safe
 * when worker threads write. */
struct CaptureFds {
  std::string out_path, err_path;
  int saved_out = -1, saved_err = -1;
  explicit CaptureFds(const std::string& stem)
      : out_path(stem + ".stdout"), err_path(stem + ".stderr") {
    flush_all();
    saved_out = ::dup(STDOUT_FILENO);
    saved_err = ::dup(STDERR_FILENO);
    const int fo = ::open(out_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    const int fe = ::open(err_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (saved_out < 0 || saved_err < 0 || fo < 0 || fe < 0) {
      for (int fd : {saved_out, saved_err, fo, fe})
        if (fd >= 0) ::close(fd);
      throw std::runtime_error("CaptureFds: cannot redirect stdout/stderr");
    }
    ::dup2(fo, STDOUT_FILENO);
    ::dup2(fe, STDERR_FILENO);
    ::close(fo);
    ::close(fe);
  }
  ~CaptureFds() { restore(); }
  void restore() {
    if (saved_out < 0) return;
    flush_all();
    ::dup2(saved_out, STDOUT_FILENO);
    ::dup2(saved_err, STDERR_FILENO);
    ::close(saved_out);
    ::close(saved_err);
    saved_out = saved_err = -1;
  }
  static void flush_all() {
    std::cout.flush();
    std::cerr.flush();
    std::fflush(stdout);
    std::fflush(stderr);
  }
  CaptureFds(const CaptureFds&) = delete;
  CaptureFds& operator=(const CaptureFds&) = delete;
};

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;   // captured standard output
  std::string err;   // captured standard error
};

/* Runs `tadah <args...>` in process, in the working directory, capturing
 * its standard output and error. main() maps an escaping exception to
 * status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  const std::string stem = "cli_" + (args.size() > 1 ? args[1] : "run");
  {
    CaptureFds cap(stem);
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception& e) {
      r.status = 1;
      r.what = e.what();
    }
  }
  r.out = slurp(stem + ".stdout");
  r.err = slurp(stem + ".stderr");
  return r;
}

#ifdef TADAH_ENABLE_SOLVERS
/* The nested fit of the files of the command line of tadah hpo @p args
 * ("tadah", "hpo", -c, --hpotarget, ...), as tadah hpo ran it and without
 * the command, which is retired (nested_without_command.h): its files and
 * the keys of its options read by the options of tadah hpo, in process,
 * capturing its standard output and error. As tadah hpo gave them, a
 * refusal of the parse escapes (CliRun::what, status 1), and one of the run
 * is "ERROR: " and its message on standard error, status 1. */
CliRun run_nested(std::vector<std::string> args) {
  CliRun r;
  const std::string stem = "cli_nested";
  {
    CaptureFds cap(stem);
    try {
      tadah_tests::NestedKeys keys = tadah::mlip::command_line_keys(
          *tadah::core::blueprint_command("HPO"),
          std::vector<std::string>(args.begin() + 2, args.end()));
      const auto file = [&keys](const char* key) {
        const auto k = keys.find(key);
        const std::string f =
            k == keys.end() || k->second.empty() ? "" : k->second.front();
        keys.erase(key);
        return f;
      };
      const std::string config = file("CONFIG"), target = file("HPOTARGET"),
                        validation = file("VALIDATION");
      const tadah::mlip::Task task =
          tadah_tests::nested_task(config, target, validation, keys);
      try {
        r.status = tadah_tests::run_nested_task(task);
      } catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << std::endl;
        r.status = 1;
      }
    } catch (const std::exception& e) {
      r.status = 1;
      r.what = e.what();
    }
  }
  r.out = slurp(stem + ".stdout");
  r.err = slurp(stem + ".stderr");
  return r;
}
#endif  // TADAH_ENABLE_SOLVERS

bool contains(const std::string& s, const std::string& what) {
  return s.find(what) != std::string::npos;
}

/* The values after `key` on the first non-comment line of a potential
 * file whose first token is `key`; empty when there is none.
 * (Outside the TADAH_ENABLE_SOLVERS block: cases of every build use it.) */
std::vector<std::string> pot_key(const std::filesystem::path& p,
                                 const std::string& key) {
  std::ifstream in(p);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::string k;
    if (!(ss >> k) || k[0] == '#' || k != key) continue;
    std::vector<std::string> v;
    for (std::string t; ss >> t;) v.push_back(t);
    return v;
  }
  return {};
}

/* The values after `key` on the first comment line of a potential file
 * whose first token after its '#' is `key`: a line of its training
 * record, which holds the settings of the fit (FORCE, STRESS, LAMBDA,
 * ...) that no key line holds; empty when there is none. */
std::vector<std::string> record_key(const std::filesystem::path& p,
                                    const std::string& key) {
  std::ifstream in(p);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::string hash, k;
    if (!(ss >> hash) || hash != "#" || !(ss >> k) || k != key) continue;
    std::vector<std::string> v;
    for (std::string t; ss >> t;) v.push_back(t);
    return v;
  }
  return {};
}

/* ---- the configuration of a plain fit ----------------------------------- */

/* What fitmode_lines() reads of a configuration text. */
struct FitmodeLines {
  std::size_t blocks = 0;            // the FITMODE blocks
  bool closed = true;                // every block closed
  std::vector<std::string> outside;  // the lines of the block outside it
  std::vector<std::string> configs;  // the files of its CONFIG lines
};

/* The FITMODE blocks of the configuration text @p text (the file @p path),
 * and at the top level of the file, outside them, the lines of a key of
 * the block (a key of the registry of FITMODE: DBFILE, VERBOSE, NUMERIC,
 * FORCE, LAMBDA, ...) or of a key that the block replaces (OALGO,
 * FIXINDEX, FIXWEIGHT, a third value of MODEL), the lines that `tadah
 * train` refuses beside the block, and the files that its CONFIG lines
 * name. The lines of a DESCRIPTOR block of the architecture are no lines
 * of the top level. */
FitmodeLines fitmode_lines(const std::string& path, const std::string& text) {
  namespace fit = tadah::mlip::fit;
  const fit::Registry& registry = fit::program_registry();
  const tadah::core::BlockNames names = fit::train_block_names(registry);
  auto upper = [](std::string s) {
    for (char& c : s)
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
  };
  std::vector<std::string> physical;
  {
    std::istringstream in(text);
    for (std::string l; std::getline(in, l);) physical.push_back(l);
  }
  std::vector<std::string> open;  // the blocks around a line
  FitmodeLines read;
  for (const tadah::core::LogicalLine& line : tadah::core::logical_lines(
           physical, path, {}, tadah::core::Continuation::On)) {
    const std::string key = upper(line.words.front());
    const std::string within = open.empty() ? "" : open.back();
    if (open.empty() && key == "DESCRIPTOR") {
      open.push_back(key);
    } else if (within == "DESCRIPTOR") {
      if (key == "ENDDESCRIPTOR") open.pop_back();
    } else if (line.words.size() == 1 && names.opens(key, within)) {
      if (open.empty() && key == "FITMODE") ++read.blocks;
      open.push_back(key);
    } else if (line.words.size() == 1 && !open.empty() &&
               key == "END" + open.back()) {
      open.pop_back();
    } else if (open.empty()) {
      const bool of_block =
          std::any_of(registry.keys.begin(), registry.keys.end(),
                      [&](const fit::KeyEntry& k) {
                        return upper(k.name) == key;
                      });
      if (of_block || key == "OALGO" || key == "FIXINDEX" ||
          key == "FIXWEIGHT" || (key == "MODEL" && line.words.size() > 3))
        read.outside.push_back(line.text);
      if (key == "CONFIG")
        read.configs.insert(read.configs.end(), line.words.begin() + 1,
                            line.words.end());
    }
  }
  read.closed = open.empty();
  return read;
}

/* Writes @p text to the file @p path, the configuration of a plain fit of
 * `tadah train`, one that starts from no potential: the text that the writer
 * of a configuration with its FITMODE block (tadah_write_fitmode of the test
 * tree, tadah::mlip::fit::write_configuration) writes of the configuration
 * of the case in the form without the block, with the case's own values. It
 * requires that @p text holds one FITMODE block, closed, and outside it no
 * line that `tadah train` refuses beside the block (fitmode_lines()).
 * Before the cases wrote their configurations so: those lines stood at the
 * top level and no file held the block; the REQUIREs fail. */
void write_plain_fit(const std::string& path, const std::string& text) {
  const FitmodeLines read = fitmode_lines(path, text);
  std::string listed;
  for (const std::string& line : read.outside) listed += "\n  " + line;
  INFO("the configuration " << path << ":\n" << text);
  INFO("its lines of the block outside it:" << listed);
  REQUIRE(read.blocks == 1u);
  REQUIRE(read.closed);
  REQUIRE(read.outside.empty());
  std::ofstream(path) << text;
}

/* Writes @p text to the file @p path, the configuration of a retrain of
 * `tadah train` from a potential: the text that the writer writes of the
 * copy of the potential with a DBFILE line that the case retrained from in
 * the form without the block (a CONFIG line of the copy, then the FITMODE
 * block of the lines of the copy that the fit reads: DBFILE, the settings
 * of the fit that are not at their default), its CONFIG line naming the
 * potential itself, and the case's own lines of the architecture beside
 * it. It requires what write_plain_fit() requires, and one CONFIG line at
 * the top level, of a potential: a file of the working directory with a
 * WEIGHTS line.
 * Before the retrains read such a configuration: the case gave `tadah train
 * -c` the copy itself, which holds no block and no CONFIG line; the
 * REQUIREs fail. */
void write_retrain(const std::string& path, const std::string& text) {
  const FitmodeLines read = fitmode_lines(path, text);
  std::string listed;
  for (const std::string& line : read.outside) listed += "\n  " + line;
  INFO("the configuration " << path << ":\n" << text);
  INFO("its lines of the block outside it:" << listed);
  REQUIRE(read.blocks == 1u);
  REQUIRE(read.closed);
  REQUIRE(read.outside.empty());
  REQUIRE(read.configs.size() == 1u);
  INFO("its CONFIG line names " << read.configs.front());
  REQUIRE(!pot_key(read.configs.front(), "WEIGHTS").empty());
  std::ofstream(path) << text;
}

/* The FITMODE block, after a blank line, that the writer writes of a copy
 * of a potential with the line "DBFILE @p db": its DATA block, then STAGE1
 * of the lines @p stage (indented), the settings of the fit that the
 * potential holds which are not at their default; none: no STAGE1. */
std::string data_block(const std::string& db, const std::string& stage = "") {
  return "\n"
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE " + db + "\n"
         "    ENDDATA\n" +
         (stage.empty() ? "" : "    STAGE1\n" + stage + "    ENDSTAGE1\n") +
         "ENDFITMODE\n";
}

/* The OBJECTIVE block of STAGE1 of the lines @p lines (indented), for
 * data_block(). */
std::string objective_lines(const std::string& lines) {
  return "        OBJECTIVE\n" + lines + "        ENDOBJECTIVE\n";
}

#ifdef TADAH_ENABLE_SOLVERS

/* Two rattled 4-atom bcc Ta cells (a = 3.301 A) with nonzero reference
 * forces. The rattle breaks the lattice symmetry, so the pinned model below
 * predicts forces of the same size as the references (RMS about 0.19 eV/A
 * against 0.17 eV/A); in a perfect lattice they would vanish by symmetry
 * and a prediction without forces could not be told apart. */
const char* const kRattledTaDb =
    "rattled_bcc_ta_1\n1.0 1.0 1.0\n-0.30 0.0\n"
    "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
    "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
    "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
    "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n"
    "\n"
    "rattled_bcc_ta_2\n1.0 1.0 1.0\n-0.24 0.0\n"
    "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.10 0.00 -0.05  -0.27 0.08 0.14\n"
    "Ta 1.66 1.58 1.62  0.19 -0.23 0.06\n"
    "Ta 0.02 -0.08 3.27  0.11 0.16 -0.21\n"
    "Ta 1.69 1.71 5.00  -0.03 -0.01 0.01\n"
    "\n";
constexpr std::size_t kValForceComponents = 2 * 4 * 3;

/* Writes, in the working directory: val.db, config.val (DBFILE val.db),
 * config.hpo and the training configuration `cfg_name`. Every weight is
 * pinned (FIXINDEX 1-5) and there is no training DBFILE, so nothing is
 * fitted: FORCE/STRESS cannot change the weights. (Before the fix they
 * also decided what validation predicted.) `switches` holds the
 * FORCE/STRESS lines, if any.
 * The target file has PC_ERMSE + PC_FRMSE and MAXEVAL 1, so the run makes
 * exactly one evaluation, at the seed FIXWEIGHT[1] = -15, and
 * pot_nfp.tadah is that evaluation's potential. */
void write_frmse_fixture(const std::string& cfg_name,
                         const std::string& switches) {
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  { std::ofstream os("config.val"); os << "DBFILE val.db\n"; }
  {
    std::ofstream os(cfg_name);
    os << "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\nSGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\nRCUT2B 5.0\n"
          "BIAS false\nNORM false\nVERBOSE 0\n"
          "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nOALGO 4\n"
          "FIXINDEX 1-5\nFIXWEIGHT -15.0 22.5 -32.5 17.5 -10.0\n"
       << switches;
  }
  {
    std::ofstream os("config.hpo");
    os << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
          "LOSS L2\nPC_ERMSE 0 1\nPC_FRMSE 0 1\n"
          "OPTIM FIXWEIGHT (1) -30.0 0.0\n";
  }
}

/* The cells of column `col` in an HPO table (stage2_stats.tadah, stage2_loss.tadah):
 * the header is the line starting with "#ITERATION", every other
 * non-comment line is a row. nullopt when the column does not exist. */
std::optional<std::vector<std::string>> table_column(
    const std::filesystem::path& p, const std::string& col) {
  std::ifstream in(p);
  std::string line;
  std::optional<std::size_t> idx;
  std::vector<std::string> cells;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::vector<std::string> tok;
    for (std::string t; ss >> t;) tok.push_back(t);
    if (tok.empty()) continue;
    if (tok[0] == "#ITERATION") {
      for (std::size_t i = 0; i < tok.size(); ++i)
        if (tok[i] == col) idx = i;
      continue;
    }
    if (tok[0][0] == '#' || !idx) continue;
    cells.push_back(*idx < tok.size() ? tok[*idx] : std::string());
  }
  if (!idx) return std::nullopt;
  return cells;
}

/* True for a finite number written as text. Decided on the text, not with
 * std::isfinite: the tests are built with -ffast-math, under which the
 * compiler may assume every double is finite. */
bool is_finite_number(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s)
    if (!std::isdigit(static_cast<unsigned char>(c)) && c != '+' &&
        c != '-' && c != '.' && c != 'e' && c != 'E')
      return false;
  char* end = nullptr;
  std::strtod(s.c_str(), &end);
  return end == s.c_str() + s.size();
}

/* The validation forces predicted by `tadah predict -F` (PredictEngine, a
 * route independent of HPO's validation) for the potential @p pot, and the
 * FRMSE against the references, computed here from forces.pred:
 * sqrt(sum over components (f_ref - f_pred)^2 / n), the definition of
 * Analytics::calc_f_rmse for one dataset. */
struct PredictedForces {
  CliRun run;
  std::size_t n = 0;
  double frmse = 0, rms_ref = 0, rms_pred = 0;
};
PredictedForces predict_forces_of_best_pot(const std::string& pot) {
  PredictedForces p;
  p.run = run_tadah({"tadah", "predict", "-F", "-p", pot,
                     "-d", "val.db", "-o", "energy.pred", "forces.pred"});
  std::ifstream in("forces.pred");
  std::string line;
  double se = 0, sr = 0, sp = 0;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::string idx;
    double ref = 0, pred = 0;
    if (!(ss >> idx) || idx == "Index") continue;  // header
    if (!(ss >> ref >> pred)) continue;
    se += (ref - pred) * (ref - pred);
    sr += ref * ref;
    sp += pred * pred;
    ++p.n;
  }
  if (p.n) {
    p.frmse = std::sqrt(se / p.n);
    p.rms_ref = std::sqrt(sr / p.n);
    p.rms_pred = std::sqrt(sp / p.n);
  }
  return p;
}

/* The text of the journal section `title` ("-- <title> ----..."), up to
 * the next section header; empty when there is no such section. */
std::string journal_section(const std::string& journal,
                            const std::string& title) {
  const std::string head = "\n-- " + title + " ";
  const auto b = journal.find(head);
  if (b == std::string::npos) return {};
  const auto e = journal.find("\n-- ", b + head.size());
  return journal.substr(b + 1, e == std::string::npos ? std::string::npos
                                                       : e - b - 1);
}

/* The value of the "  <key> : <value>" line carrying the key text `key`:
 * the text after the first ':' that follows the key, leading blanks
 * removed. nullopt when no line carries the key. */
std::optional<std::string> kv_value(const std::string& section,
                                    const std::string& key) {
  std::istringstream in(section);
  std::string line;
  while (std::getline(in, line)) {
    const auto k = line.find(key);
    if (k == std::string::npos) continue;
    const auto colon = line.find(':', k + key.size());
    if (colon == std::string::npos) continue;
    std::string v = line.substr(colon + 1);
    const auto first = v.find_first_not_of(' ');
    return first == std::string::npos ? std::string() : v.substr(first);
  }
  return std::nullopt;
}

/* The leading run of letters of `v` ("no" in "no (default)"). */
std::string leading_word(const std::string& v) {
  std::size_t n = 0;
  while (n < v.size() && std::isalpha(static_cast<unsigned char>(v[n]))) ++n;
  return v.substr(0, n);
}

/* True when `s` names "line <n>" (and not, for n = 2, "line 20"). */
bool names_line(const std::string& s, int n) {
  const std::string what = "line " + std::to_string(n);
  for (auto p = s.find(what); p != std::string::npos;
       p = s.find(what, p + 1)) {
    const auto after = p + what.size();
    if (after == s.size() ||
        !std::isdigit(static_cast<unsigned char>(s[after])))
      return true;
  }
  return false;
}

/* Shared checks of a successful PC_FRMSE run in the working directory,
 * whose potential is @p pot:
 * one evaluation, its FRMSE in stage2_stats.tadah finite and equal to the FRMSE of
 * `tadah predict -F` on @p pot, and the journal's "Validation
 * predicts" naming energies and forces only. stage2_stats.tadah prints with
 * "Output digits 6" (%.6e, 7 significant digits), a relative rounding of at
 * most 5e-7; the two predictions use the same weights (the potential keeps
 * them to 18 digits) and differ only by floating-point rounding, so the
 * tolerance is rel 1e-6 (the -F run of this fixture, measured when the
 * case was written: 1.7e-7). */
void check_frmse_measured(const std::string& journal, const std::string& pot) {
  const auto frmse1 = table_column("stage2_stats.tadah", "FRMSE[1]");
  const auto frmse_avg = table_column("stage2_stats.tadah", "FRMSE[avg]");
  INFO("stage2_stats.tadah:\n" << slurp("stage2_stats.tadah"));
  REQUIRE(frmse1);
  REQUIRE(frmse_avg);
  REQUIRE(frmse1->size() == 1);  // MAXEVAL 1
  REQUIRE(frmse_avg->size() == 1);
  REQUIRE(is_finite_number(frmse1->front()));
  REQUIRE(is_finite_number(frmse_avg->front()));

  const PredictedForces ref = predict_forces_of_best_pot(pot);
  INFO("tadah predict status " << ref.run.status << ", stderr:\n"
                               << ref.run.err << ref.run.what);
  REQUIRE(ref.run.status == 0);
  REQUIRE(ref.n == kValForceComponents);
  /* Fixture check: the model's forces are far from zero, so the FRMSE of
   * a prediction without forces (the reference RMS) differs from the true
   * FRMSE by far more than the tolerance. */
  REQUIRE(ref.rms_pred > 0.1);
  REQUIRE(std::fabs(ref.frmse - ref.rms_ref) > 0.1 * ref.rms_ref);

  CHECK(std::strtod(frmse1->front().c_str(), nullptr) ==
        Approx(ref.frmse).epsilon(1e-6));
  CHECK(std::strtod(frmse_avg->front().c_str(), nullptr) ==
        Approx(ref.frmse).epsilon(1e-6));

  const std::string setup = journal_section(journal, "POTENTIAL SETUP");
  const auto predicts = kv_value(setup, "Validation predicts");
  REQUIRE(predicts);
  CHECK(contains(*predicts, "energies"));
  CHECK(contains(*predicts, "forces (PC_FRMSE)"));
  CHECK_FALSE(contains(*predicts, "stresses"));
  CHECK_FALSE(contains(*predicts, "no validation set"));
}

#endif  // TADAH_ENABLE_SOLVERS

/* ---- helpers of the [data] cases ------------------------------------- */

/* Everything a run reported: the escaping exception, stderr and stdout. */
std::string reported(const CliRun& r) {
  return r.what + "\n" + r.err + "\n" + r.out;
}

/* The run of the configuration @p path in the form without a FITMODE block,
 * which tadah train refuses: the configuration that the refusal of `tadah
 * train -c @p path @p keys` prints on standard output (the writer's text of
 * it, with the line of each option of @p keys that sets a key, such as -F),
 * written to @p path with ".fit" appended (write_plain_fit()), run with
 * `tadah train -c` and @p options; the refusal itself when it prints none
 * (a refusal of the writer, today's refusal of the parse). */
CliRun train_printed(const std::string& path,
                     const std::vector<std::string>& options = {},
                     const std::vector<std::string>& keys = {}) {
  std::vector<std::string> command{"tadah", "train", "-c", path};
  command.insert(command.end(), keys.begin(), keys.end());
  const CliRun refused = run_tadah(command);
  INFO(path << ": status " << refused.status << "\n" << reported(refused));
  REQUIRE(refused.status == 1);
  if (refused.out.find("\nFITMODE\n") == std::string::npos) return refused;
  REQUIRE(contains(reported(refused),
                   "tadah train: " + path + " has no FITMODE block"));
  write_plain_fit(path + ".fit", refused.out);
  std::vector<std::string> args{"tadah", "train", "-c", path + ".fit"};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(args);
}

/* The run of the copy @p path of a potential of an earlier release (no
 * format line) with the lines of a fit, in the form without a FITMODE
 * block, which tadah train refuses: the refusal of `tadah train -c @p path
 * @p keys` (the options that set a key, such as --wdbfile, whose lines the
 * text printed holds) names the file that tadah upgrade writes of it, which
 * the configuration it prints includes in its place ("The printed
 * configuration includes U in place of @p path, a potential without the
 * POTENTIAL_FORMAT line, which tadah upgrade -p @p path -o U writes
 * first"); `tadah upgrade -p @p path -o U` writes it; the printed
 * configuration, written to @p path with ".fit" appended
 * (write_plain_fit()), is run with `tadah train -c` and @p options. */
CliRun train_printed_upgraded(const std::string& path,
                              const std::vector<std::string>& options = {},
                              const std::vector<std::string>& keys = {}) {
  const std::string upgraded = tadah::core::upgraded_path(path);
  std::vector<std::string> command{"tadah", "train", "-c", path};
  command.insert(command.end(), keys.begin(), keys.end());
  const CliRun refused = run_tadah(command);
  INFO(path << ": status " << refused.status << "\n" << reported(refused));
  REQUIRE(refused.status == 1);
  CHECK(contains(reported(refused),
                 "tadah train: " + path + " has no FITMODE block"));
  CHECK(contains(reported(refused),
                 "The printed configuration includes " + upgraded +
                     " in place of " + path + ", a potential without the "
                     "POTENTIAL_FORMAT line, which tadah upgrade -p " +
                     path + " -o " + upgraded + " writes first"));
  REQUIRE(contains(refused.out, "CONFIG " + upgraded + "\n"));
  const CliRun u = run_tadah({"tadah", "upgrade", "-p", path, "-o",
                              upgraded});
  INFO("upgrade: status " << u.status << "\n" << reported(u));
  REQUIRE(u.status == 0);
  write_plain_fit(path + ".fit", refused.out);
  std::vector<std::string> args{"tadah", "train", "-c", path + ".fit"};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(args);
}

/* The run of `tadah analysis check_bounds -c @p path --hpotarget @p target`,
 * whose option is retired: its refusal names the option and prints the
 * configuration of the two files with a FITMODE block, whose STAGE2 holds
 * the OPTIM and FIT lines of @p target as FIT lines, which is written to
 * @p path with ".fit" appended and run with `tadah analysis check_bounds -c`
 * and @p options; the refusal itself when it prints none (a line that
 * check_bounds refused in the target file, a refusal of the parse). */
CliRun check_bounds_printed(const std::string& path, const std::string& target,
                            const std::vector<std::string>& options = {}) {
  const CliRun refused = run_tadah({"tadah", "analysis", "check_bounds", "-c",
                                    path, "--hpotarget", target});
  INFO(path << ": status " << refused.status << "\n" << reported(refused));
  REQUIRE(refused.status == 1);
  if (refused.out.empty()) return refused;
  REQUIRE(contains(refused.what,
                   "--hpotarget of tadah analysis check_bounds is retired"));
  REQUIRE(contains(refused.out, "\nFITMODE\n"));
  std::ofstream(path + ".fit") << refused.out;
  std::vector<std::string> args{"tadah", "analysis", "check_bounds", "-c",
                                path + ".fit"};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(args);
}

/* A dataset entry in a 5 A cubic cell with zero energy, stress and forces;
 * `atoms` holds "<symbol> <x> <y> <z>" lines. */
std::string dataset_entry(const std::string& label,
                          const std::vector<std::string>& atoms) {
  std::string s = label + "\n1 1 1\n-1.0 0.0\n5 0 0\n0 5 0\n0 0 5\n"
                          "0 0 0\n0 0 0\n0 0 0\n";
  for (const auto& a : atoms) s += a + " 0 0 0\n";
  return s + "\n";
}

/* The labels of the structures in a dataset file, in order. */
std::vector<std::string> dataset_labels(const std::string& path) {
  tadah::core::PeriodicTable::initialize();
  tadah::mlip::StructureDB db;
  db.add(path);
  std::vector<std::string> labels;
  for (size_t i = 0; i < db.size(); ++i) labels.push_back(db(i).label);
  return labels;
}

/* NaCl in an orthorhombic 4 x 5 x 6 A cell, P 1 with its one symmetry
 * operator written out, so the reading does not depend on how the
 * space-group symbol is looked up: Na at (0, 0, 0) and Cl at
 * (0.5, 0.5, 0.5) -> (2, 2.5, 3) A; volume 120 A^3. */
const char* const kNaClP1Cif =
    "data_NaCl_P1\n"
    "_cell_length_a 4.0\n_cell_length_b 5.0\n_cell_length_c 6.0\n"
    "_cell_angle_alpha 90\n_cell_angle_beta 90\n_cell_angle_gamma 90\n"
    "_symmetry_space_group_name_H-M 'P 1'\n"
    "loop_\n_symmetry_equiv_pos_as_xyz\n'x,y,z'\n"
    "loop_\n_atom_site_label\n_atom_site_type_symbol\n"
    "_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n"
    "Na1 Na 0.0 0.0 0.0\nCl1 Cl 0.5 0.5 0.5\n";

/* The whitespace-separated tokens of the first line of `text` whose first
 * token is `key`; empty when there is none. */
std::vector<std::string> line_tokens(const std::string& text,
                                     const std::string& key) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::vector<std::string> tok;
    for (std::string t; ss >> t;) tok.push_back(t);
    if (!tok.empty() && tok[0] == key) return tok;
  }
  return {};
}

}  // namespace

#ifdef TADAH_ENABLE_SOLVERS

TEST_CASE("Subcommand: hpo: a fatal error inside the engine yields a non-zero status",
          "[TadahCLI][exit-status]") {
  /* The nested fit of the files of tadah hpo, which is retired, run
   * without the command (run_nested()): it passes the parse (INIT2B set)
   * and fails in the run: no DBFILE and no ATOM key -> "the training
   * configuration declares the element set with the ATOM key". */
  ScratchCwd cwd("nfp_fatal_error");
  TempFile cfg("config", "INIT2B true\nINITMB false\n");
  TempFile tgt("target", "OPTIM WATOM (1) 0.1 5.0\n");
  /* A refusal that escapes is status 1 too, as main() gave it; only a
   * returned 0 is wrong. */
  const CliRun r = run_nested({"tadah", "hpo", "--hpotarget", tgt.path, "-c",
                               cfg.path});
  INFO(reported(r));
  CHECK(r.status != 0);
}

TEST_CASE("Subcommand: hpo: a best-potential persistence failure yields a non-zero status",
          "[TadahCLI][exit-status][failure_handling]") {
  /* A complete, fast run of `tadah train` on a nested fit: all weights
   * pinned (FIX WEIGHTS), no training data (TRAINING NONE), loss from the
   * validation EMAE. Every lock open fails with EROFS -- permanent, so
   * the first publication fails at once (a
   * transient errno would be retried for 30 s first). The DBFILE of the
   * validation data names the dataset by its path in the scratch
   * directory, which the run gives. */
  ScratchCwd cwd;
  const auto dir = cwd.dir;
  {
    std::ofstream db(dir / "val.db");
    db << "test_bcc_ta\n1.0 1.0 1.0\n-0.001 0.0\n"
          "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
          "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
          "Ta 0.07 0.0 0.0  0.0 0.0 0.0\n"
          "Ta 1.7205 1.6505 1.6505  0.0 0.0 0.0\n"
          "Ta 0.07 0.0 3.301  0.0 0.0 0.0\n"
          "Ta 1.7205 1.6505 4.9515  0.0 0.0 0.0\n\n";
  }
  {
    std::ofstream os(dir / "config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE " << (dir / "val.db").string() << "\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) 0.01 0.02 0.03 0.04 0.05\n"
          "        OBJECTIVE\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -1.0 1.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_EMAE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 3\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const std::string cfg = (dir / "config.train").string();

  tadah::solvers::io::testing::ScopedFaults faults(
      "durable.lock_open,EROFS,count=always");
  tadah::mlip::cli::TadahCLI cli;
  const char* argv[] = { "tadah", "train", "-c", cfg.c_str() };
  int argc = sizeof(argv) / sizeof(argv[0]);

  int status = 0;
  try {
    status = cli.run(argc, const_cast<char**>(argv));
  } catch (const std::exception&) {
    status = 1;
  }
  CHECK(status != 0);
  CHECK(faults.injected("durable.lock_open") >= 1);
  const std::string journal = slurp(dir / "train.log");
  INFO(journal);
  CHECK(journal.find("FAILED -- best-potential persistence") != std::string::npos);
}

/* ---- the [validation-metric] cases -------------------------------------
 *
 * Each of these cases runs a search in this process (`tadah train` of a
 * nested fit, or `tadah hpo`), as CTest gives it:
 * catch_discover_tests registers every TEST_CASE as its own CTest entry,
 * one test_tadah process each. Two `tadah hpo` runs in one process used to
 * share the per-thread trainer cache (NFP_Host's tls_trainer_cache_): the
 * second run reused the first run's trainer and rewrote only the searched
 * parameters, so run together in one process (for example `test_tadah
 * "[validation-metric]"`) a case that followed another `tadah hpo` run with
 * a different training FORCE failed its best_pot.tadah FORCE check. Every
 * evaluation now trains a model of its own configuration ("Subcommand: a
 * second hpo run in the process evaluates its own configuration" pins
 * it).
 */

/* Pins: PC_FRMSE works with FORCE false written in the OBJECTIVE block of
 * STAGE1 of `tadah train -c config_ffalse.train`, the nested fit of
 * write_frmse_fixture() written as one configuration (its DATA block val
 * the validation datasets, STAGE2 the target file). Validation
 * predicts forces because PC_FRMSE asks for them, whatever FORCE the
 * potential was fitted with: exit 0, a finite FRMSE equal to `tadah predict
 * -F` on pot_nfp.tadah. The training record of pot_nfp.tadah keeps the
 * training FORCE false and STRESS false, and no key line has them
 * (reversed on purpose: they were key lines). The journal's POTENTIAL
 * SETUP says "Fit forces (FORCE) : no
 * (line 26 of config_ffalse.train)", the same for STRESS (line 27), and
 * "Validation predicts : energies, forces (PC_FRMSE)".
 * Before the fix validation predicted with the model's FORCE false, so no
 * forces were predicted and Analytics::calc_f_rmse read past the empty
 * predicted atoms: SIGSEGV at the first evaluation (the test process
 * died). */
TEST_CASE("Subcommand: hpo: PC_FRMSE with FORCE false in the -c file measures "
          "validation forces",
          "[TadahCLI][solvers][validation-metric]") {
  ScratchCwd cwd("frmse_ffalse");
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  {
    std::ofstream os("config_ffalse.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config_ffalse.train"});
  INFO("train stderr:\n" << r.err << r.what);
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
  CHECK(pot_key("pot_nfp.tadah", "FORCE").empty());
  CHECK(pot_key("pot_nfp.tadah", "STRESS").empty());
  CHECK(record_key("pot_nfp.tadah", "FORCE") ==
        std::vector<std::string>{"false"});
  CHECK(record_key("pot_nfp.tadah", "STRESS") ==
        std::vector<std::string>{"false"});

  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  const std::string setup = journal_section(journal, "POTENTIAL SETUP");
  const auto force = kv_value(setup, "Fit forces (FORCE)");
  REQUIRE(force);
  CHECK(leading_word(*force) == "no");
  CHECK(contains(*force, "(line 26 of "));
  CHECK(contains(*force, "config_ffalse.train)"));
  const auto stress = kv_value(setup, "Fit stresses (STRESS)");
  REQUIRE(stress);
  CHECK(leading_word(*stress) == "no");
  CHECK(contains(*stress, "(line 27 of "));
  CHECK(contains(*stress, "config_ffalse.train)"));

  check_frmse_measured(journal, "pot_nfp.tadah");
}

/* Pins: PC_FRMSE works when the configuration of `tadah train -c
 * config_nokey.train` (the nested fit of write_frmse_fixture() without FORCE
 * and STRESS lines, written as one configuration) has no FORCE (or STRESS)
 * line, so FORCE is the blueprint default false: exit 0, the FRMSE equals
 * `tadah predict -F`, the training record of pot_nfp.tadah says FORCE
 * false and STRESS false, and no key line does (reversed on purpose: they
 * were key lines), and
 * the journal says "Fit forces (FORCE) : no (default)", naming no line, and
 * the same for STRESS.
 * Before the fix: the same SIGSEGV as with FORCE false written in the
 * file. */
TEST_CASE("Subcommand: hpo: PC_FRMSE with no FORCE key in the -c file measures "
          "validation forces",
          "[TadahCLI][solvers][validation-metric]") {
  ScratchCwd cwd("frmse_nokey");
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  {
    std::ofstream os("config_nokey.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config_nokey.train"});
  INFO("train stderr:\n" << r.err << r.what);
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
  CHECK(pot_key("pot_nfp.tadah", "FORCE").empty());
  CHECK(pot_key("pot_nfp.tadah", "STRESS").empty());
  CHECK(record_key("pot_nfp.tadah", "FORCE") ==
        std::vector<std::string>{"false"});
  CHECK(record_key("pot_nfp.tadah", "STRESS") ==
        std::vector<std::string>{"false"});

  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  const std::string setup = journal_section(journal, "POTENTIAL SETUP");
  const auto force = kv_value(setup, "Fit forces (FORCE)");
  REQUIRE(force);
  CHECK(leading_word(*force) == "no");
  CHECK(contains(*force, "(default)"));
  CHECK_FALSE(contains(*force, "line "));
  const auto stress = kv_value(setup, "Fit stresses (STRESS)");
  REQUIRE(stress);
  CHECK(leading_word(*stress) == "no");
  CHECK(contains(*stress, "(default)"));
  CHECK_FALSE(contains(*stress, "line "));

  check_frmse_measured(journal, "pot_nfp.tadah");
}

/* Pins: -F overrides FORCE false in the -c file (training FORCE true, as in
 * `tadah train`), best_pot.tadah has no FORCE or STRESS line, settings of
 * the fit (reversed on purpose: it said FORCE true and kept STRESS false;
 * the nested fit of the files, run without a FITMODE block, records the
 * keys of its run alone), and
 * the journal records the override: "Fit forces (FORCE) : yes (command line
 * -F/--force; overrides FORCE false in config_ffalse.tadah)", while STRESS
 * still comes from the file. The FRMSE equals `tadah predict -F` (all
 * weights pinned, so the same as with FORCE false).
 * Before the fix the run succeeded and the FRMSE was right, but POTENTIAL
 * SETUP had no "Fit forces (FORCE)" line: the REQUIRE on it failed. */
TEST_CASE("Subcommand: hpo: -F overrides FORCE false in the -c file and the "
          "journal records it",
          "[TadahCLI][solvers][validation-metric]") {
  ScratchCwd cwd("frmse_cli_force");
  write_frmse_fixture("config_ffalse.tadah", "FORCE false\nSTRESS false\n");
  const CliRun r = run_nested({"tadah", "hpo", "-c", "config_ffalse.tadah",
                              "-F", "--hpotarget", "config.hpo",
                              "--validation", "config.val"});
  INFO("hpo stderr:\n" << r.err << r.what);
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("best_pot.tadah"));
  CHECK(pot_key("best_pot.tadah", "FORCE").empty());
  CHECK(pot_key("best_pot.tadah", "STRESS").empty());

  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  const std::string setup = journal_section(journal, "POTENTIAL SETUP");
  const auto force = kv_value(setup, "Fit forces (FORCE)");
  REQUIRE(force);
  CHECK(leading_word(*force) == "yes");
  CHECK(contains(*force, "command line -F/--force"));
  CHECK(contains(*force, "overrides FORCE false in"));
  CHECK(contains(*force, "config_ffalse.tadah"));
  const auto stress = kv_value(setup, "Fit stresses (STRESS)");
  REQUIRE(stress);
  CHECK(leading_word(*stress) == "no");
  CHECK(contains(*stress, "(configuration file "));
  CHECK(contains(*stress, "config_ffalse.tadah)"));
  CHECK_FALSE(contains(*stress, "command line"));

  check_frmse_measured(journal, "best_pot.tadah");
}

/* Pins: FORCE in the --validation file is refused (validation follows the
 * metric, so the key has no role there): non-zero exit, no best_pot.tadah,
 * and the refusal (the escaping exception, stderr, stdout or the journal)
 * names FORCE as a word, "not accepted", "line 2" and the file
 * config_force.val. The training configuration has FORCE true, so the run
 * is valid apart from that line.
 * Before the fix the key was silently ignored and the run exited 0. */
TEST_CASE("Subcommand: hpo: FORCE in the --validation file is refused at its "
          "line",
          "[TadahCLI][solvers][validation-metric]") {
  ScratchCwd cwd("frmse_val_force");
  write_frmse_fixture("config_ftrue.tadah", "FORCE true\nSTRESS false\n");
  { std::ofstream os("config_force.val"); os << "DBFILE val.db\nFORCE true\n"; }
  const CliRun r = run_tadah({"tadah", "hpo", "-c", "config_ftrue.tadah",
                              "--hpotarget", "config.hpo",
                              "--validation", "config_force.val"});
  const std::string journal = std::filesystem::exists("train.log")
                                  ? slurp("train.log")
                                  : std::string();
  INFO("exception: " << r.what << "\nstderr:\n" << r.err
                     << "\ntrain.log:\n" << journal);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));

  /* FORCE as a word: not the tail of ZERO_COM_FORCE. */
  auto has_word_force = [](const std::string& s) {
    for (auto p = s.find("FORCE"); p != std::string::npos;
         p = s.find("FORCE", p + 1)) {
      const bool left_ok =
          p == 0 || !(std::isalnum(static_cast<unsigned char>(s[p - 1])) ||
                      s[p - 1] == '_');
      const auto q = p + 5;
      const bool right_ok =
          q == s.size() || !(std::isalnum(static_cast<unsigned char>(s[q])) ||
                             s[q] == '_');
      if (left_ok && right_ok) return true;
    }
    return false;
  };
  auto names_refusal = [&](const std::string& s) {
    return has_word_force(s) && contains(s, "not accepted") &&
           names_line(s, 2) && contains(s, "config_force.val");
  };
  CHECK((names_refusal(r.what) || names_refusal(r.err) ||
         names_refusal(r.out) || names_refusal(journal)));
}

/* Pins: `tadah train` of a nested fit whose STAGE2 SOLVER block, with an
 * EXPLORE block (STRATEGY TYPE PRESTAGE of a target file), refines with
 * NLOPT:GN_DIRECT_L -- DIRECT evaluates the midpoint of the bounds first and
 * never reads the candidate it is given -- is refused at startup: a non-zero
 * exit, no pot_nfp.tadah and no stage2_loss.tadah (nothing is evaluated), and the
 * refusal (the escaping exception, stderr, stdout or the journal) names line
 * 52 of config.train (ENDSOLVER), says "the SOLVER block cannot refine the
 * candidates of its EXPLORE block with NLOPT:GN_DIRECT_L: it does not start
 * at the point it is given" and lists NLOPT:LN_BOBYQA and DLIB:BFGS among
 * the local algorithms that start at each candidate (before the wording of
 * tadah train it said "STRATEGY TYPE PRESTAGE cannot refine with ...").
 * Before the fix the run was accepted: it explored, refined with DIRECT
 * from the centre of the box, never at the candidate, and exited 0 with a
 * pot_nfp.tadah: the checks fail. */
TEST_CASE("Subcommand: hpo: a PRESTAGE refinement on a search that does not "
          "start at its candidate is refused at startup, naming the line",
          "[TadahCLI][solvers][startup]") {
  ScratchCwd cwd("prestage_direct");
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  {
    std::ofstream os("config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO GN_DIRECT_L\n"  // line 44: the refinement
          "            MAXEVAL 4\n"
          "            EXPLORE\n"
          "                LIB TADAH\n"
          "                ALGO RANDOM\n"
          "                MAXEVAL 3\n"
          "                SEED 1\n"
          "            ENDEXPLORE\n"
          "        ENDSOLVER\n"  // line 52
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
  const std::string journal = std::filesystem::exists("train.log")
                                  ? slurp("train.log")
                                  : std::string();
  INFO("exception: " << r.what << "\nstderr:\n" << r.err
                     << "\ntrain.log:\n" << journal);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
  CHECK_FALSE(std::filesystem::exists("stage2_loss.tadah"));
  auto names_refusal = [&](const std::string& s) {
    return names_line(s, 52) && contains(s, "ENDSOLVER") &&
           contains(s, "the SOLVER block cannot refine the candidates of "
                       "its EXPLORE block with NLOPT:GN_DIRECT_L: it does not "
                       "start at the point it is given") &&
           contains(s, "NLOPT:LN_BOBYQA") && contains(s, "DLIB:BFGS");
  };
  CHECK((names_refusal(r.what) || names_refusal(r.err) ||
         names_refusal(r.out) || names_refusal(journal)));
}

/* Pins: `tadah train` of a nested fit whose STAGE2 SOLVER block runs
 * NLOPT:GN_DIRECT_L alone (a PLAIN search) -- which never reads the
 * point it is given and draws no random numbers:
 *  - under an INIT block with a METHOD line (METHOD CONFIG on line 44 of
 *    config.train) is refused at startup: a non-zero exit, no
 *    pot_nfp.tadah and no stage2_loss.tadah, and the refusal names line 44 and
 *    says "the
 *    solver NLOPT:GN_DIRECT_L does not start at the
 *    point it is given (DIRECT evaluates the midpoint of the bounds first
 *    and then divides the whole box between them; NLopt never reads the
 *    point it is given), so the search would never evaluate the starting
 *    points of
 *    this INIT block";
 *  - under an active RESTART block (line 46) runs (exit 0, a
 *    pot_nfp.tadah) and warns about it at startup, once, on standard error
 *    ("[stage 2] WARNING: ") and in the journal: "the RESTART block on
 *    line 46: the solver NLOPT:GN_DIRECT_L does not start
 *    ... and draws no random numbers, so every RESTART round, whatever
 *    points it starts from, asks for round 0's points again, which the
 *    run's record answers: no round after round 0 evaluates a new point,
 *    ...".
 * Before the fix: the run with the INIT block exited 0, with a WARNING
 * that the search never evaluates the block's INIT points (the first
 * checks fail). Before the wording of tadah train: "the STRATEGY-level
 * optimiser NLOPT:GN_DIRECT_L ...". */
TEST_CASE("Subcommand: hpo: an INIT block on a search that does not start "
          "at its point is refused at its METHOD line, a RESTART block "
          "warned about at startup",
          "[TadahCLI][solvers][startup]") {
  const std::string direct =
      "the solver NLOPT:GN_DIRECT_L does not start at the "
      "point it is given (DIRECT evaluates the midpoint of the bounds first "
      "and then divides the whole region between them; NLopt never reads the "
      "point it is given)";
  const auto count = [](const std::string& text, const std::string& what) {
    std::size_t n = 0;
    for (auto p = text.find(what); p != std::string::npos;
         p = text.find(what, p + what.size()))
      ++n;
    return n;
  };
  SECTION("an INIT block with a METHOD line is refused") {
    ScratchCwd cwd("plain_direct_init");
    { std::ofstream os("val.db"); os << kRattledTaDb; }
    {
      std::ofstream os("config.train");
      os << "ATOM Ta\n"
            "WATOM 1\n"
            "INIT2B true\n"
            "INITMB false\n"
            "TYPE2B D2_BP 5 5 Ta Ta\n"
            "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
            "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
            "RCTYPE2B Cut_PT\n"
            "RCUT2B 5.0\n"
            "BIAS false\n"
            "NORM false\n"
            "MODEL M_BLR BF_Linear\n"
            "\n"
            "FITMODE\n"
            "    STRATEGY NFP\n"
            "    VERBOSE 0\n"
            "    DATA\n"
            "        ID val\n"
            "        DBFILE val.db\n"
            "    ENDDATA\n"
            "    STAGE1\n"
            "        TRAINING NONE\n"
            "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
            "        OBJECTIVE\n"
            "            LAMBDA 1e-3\n"
            "            FORCE true\n"
            "            STRESS false\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            LIB TADAH\n"
            "            ALGO CHOLESKY\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE1\n"
            "    STAGE2\n"
            "        VALIDATION val\n"
            "        FIT   WEIGHTS (1) -30.0 0.0\n"
            "        OBJECTIVE\n"
            "            LOSS L2\n"
            "            PC_ERMSE 0 1\n"
            "            PC_FRMSE 0 1\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            INIT\n"  // line 43
            "                METHOD CONFIG\n"  // line 44
            "            ENDINIT\n"
            "            LIB NLOPT\n"
            "            ALGO GN_DIRECT_L\n"
            "            MAXEVAL 6\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE2\n"
            "ENDFITMODE\n";
    }
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    const std::string journal = std::filesystem::exists("train.log")
                                    ? slurp("train.log")
                                    : std::string();
    INFO("exception: " << r.what << "\nstderr:\n" << r.err
                       << "\ntrain.log:\n" << journal);
    CHECK(r.status != 0);
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    CHECK_FALSE(std::filesystem::exists("stage2_loss.tadah"));
    auto names_refusal = [&](const std::string& s) {
      return names_line(s, 44) && contains(s, "METHOD CONFIG") &&
             contains(s, direct + ", so the run would never evaluate the "
                                  "starting points of this INIT block");
    };
    CHECK((names_refusal(r.what) || names_refusal(r.err) ||
           names_refusal(r.out) || names_refusal(journal)));
  }
  SECTION("a RESTART block is warned about") {
    ScratchCwd cwd("plain_direct_restart");
    { std::ofstream os("val.db"); os << kRattledTaDb; }
    {
      std::ofstream os("config.train");
      os << "ATOM Ta\n"
            "WATOM 1\n"
            "INIT2B true\n"
            "INITMB false\n"
            "TYPE2B D2_BP 5 5 Ta Ta\n"
            "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
            "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
            "RCTYPE2B Cut_PT\n"
            "RCUT2B 5.0\n"
            "BIAS false\n"
            "NORM false\n"
            "MODEL M_BLR BF_Linear\n"
            "\n"
            "FITMODE\n"
            "    STRATEGY NFP\n"
            "    VERBOSE 0\n"
            "    DATA\n"
            "        ID val\n"
            "        DBFILE val.db\n"
            "    ENDDATA\n"
            "    STAGE1\n"
            "        TRAINING NONE\n"
            "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
            "        OBJECTIVE\n"
            "            LAMBDA 1e-3\n"
            "            FORCE true\n"
            "            STRESS false\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            LIB TADAH\n"
            "            ALGO CHOLESKY\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE1\n"
            "    STAGE2\n"
            "        VALIDATION val\n"
            "        FIT   WEIGHTS (1) -30.0 0.0\n"
            "        OBJECTIVE\n"
            "            LOSS L2\n"
            "            PC_ERMSE 0 1\n"
            "            PC_FRMSE 0 1\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            LIB NLOPT\n"
            "            ALGO GN_DIRECT_L\n"
            "            MAXEVAL 6\n"
            "            RESTART\n"  // line 46
            "                AFTER_STAGNATION 2\n"
            "                MAX 1\n"
            "            ENDRESTART\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE2\n"
            "ENDFITMODE\n";
    }
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    const std::string journal = std::filesystem::exists("train.log")
                                    ? slurp("train.log")
                                    : std::string();
    INFO("exception: " << r.what << "\nstderr:\n" << r.err
                       << "\ntrain.log:\n" << journal);
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("pot_nfp.tadah"));
    const std::string restart =
        "the RESTART block on line 46: " + direct +
        " and draws no random numbers, so every RESTART round, whatever "
        "points it starts from, asks for round 0's points again, which the "
        "run's record answers: no round after round 0 evaluates a new point";
    CHECK(count(r.err, "[stage 2] WARNING: " + restart) == 1);
    CHECK(count(journal, restart) == 1);
    CHECK(count(journal, "the INIT block") == 0);
  }
}

/* Pins: `tadah train` of a nested fit whose STAGE2 SOLVER block runs
 * NLOPT:G_MLSL_LDS with an INNER block that names NLOPT:GN_CRS2_LM, a global
 * optimiser, is refused at startup (no nested global search): a non-zero
 * exit, no pot_nfp.tadah and no stage2_loss.tadah (nothing is evaluated), and the
 * refusal (the escaping exception, stderr, stdout or the journal) names line
 * 50 of config.train (ENDINNER), says "the INNER block of the solver:
 * NLOPT:G_MLSL_LDS cannot run NLOPT:GN_CRS2_LM as its INNER search: an INNER
 * search is a local search" (before the wording of tadah train: "the INNER
 * block of the STRATEGY-level optimiser: ...") and lists NLOPT:LN_BOBYQA
 * among the local NLopt algorithms to use, and that NLOPT:GN_CRS2_LM runs
 * once as the algorithm of the SOLVER block without N_STARTS.
 * Before the fix the run was accepted: MLSL ran a CRS2 search of the whole
 * box as each of its local searches and the run exited 0 with a
 * pot_nfp.tadah: the checks fail. */
TEST_CASE("Subcommand: hpo: an INNER block that names a global optimiser is "
          "refused at startup, naming its ENDINNER line",
          "[TadahCLI][solvers][startup]") {
  ScratchCwd cwd("inner_global");
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  {
    std::ofstream os("config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO G_MLSL_LDS\n"  // line 44
          "            MAXEVAL 6\n"
          "            INNER\n"
          "                LIB NLOPT\n"
          "                ALGO "
          "GN_CRS2_LM\n"  // line 48: the local search of the INNER block
          "                MAXEVAL 3\n"
          "            ENDINNER\n"  // line 50
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
  const std::string journal = std::filesystem::exists("train.log")
                                  ? slurp("train.log")
                                  : std::string();
  INFO("exception: " << r.what << "\nstderr:\n" << r.err
                     << "\ntrain.log:\n" << journal);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
  CHECK_FALSE(std::filesystem::exists("stage2_loss.tadah"));
  auto names_refusal = [&](const std::string& s) {
    return names_line(s, 50) && contains(s, "ENDINNER") &&
           contains(s, "the INNER block of the solver: NLOPT:G_MLSL_LDS "
                       "cannot run NLOPT:GN_CRS2_LM in its INNER block: the "
                       "algorithm of an INNER block runs a local search, "
                       "which NLOPT:G_MLSL_LDS starts at the points it "
                       "samples between the bounds") &&
           contains(s, "NLOPT:LN_BOBYQA") &&
           contains(s, "NLOPT:GN_CRS2_LM runs as the exploration (EXPLORE "
                       "block) or once, as the algorithm of the SOLVER block "
                       "without N_STARTS.");
  };
  CHECK((names_refusal(r.what) || names_refusal(r.err) ||
         names_refusal(r.out) || names_refusal(journal)));
}

#endif  // TADAH_ENABLE_SOLVERS

/* ---- the [data] cases ---------------------------------------------------
 *
 * Inputs are written into a scratch working directory (ScratchCwd), which
 * each case removes. */

/* Pins: `tadah data convert --dft-file <POSCAR>` (a valid structure file,
 * not DFT output) exits non-zero without writing the output file, and the
 * report names the file and the recognised formats OUTCAR, vasprun.xml,
 * .castep, .md and .geom.
 * Before the fix: DatasetReaderSelector returned nullptr ("Unknown type!
 * Returning nullptr.") and DataConvertEngine called parse_data() on it:
 * SIGSEGV (exit 139 from the binary; here the test process died). */
TEST_CASE("Subcommand: data convert: a structure file is refused, naming it "
          "and the recognised formats",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("convert_poscar");
  {
    std::ofstream os("POSCAR_fe_bcc");
    os << "Fe bcc\n1.0\n2.87 0 0\n0 2.87 0\n0 0 2.87\nFe\n2\nDirect\n"
          "0 0 0\n0.5 0.5 0.5\n";
  }
  const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file",
                              "POSCAR_fe_bcc", "-o", "out.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("out.tadah"));
  CHECK(contains(rep, "POSCAR_fe_bcc"));
  for (const char* fmt : {"OUTCAR", "vasprun.xml", ".castep", ".md", ".geom"})
    CHECK(contains(rep, fmt));
}

/* Pins: `tadah data convert --dft-file <missing file>` exits non-zero
 * without writing the output file, and the report names the file, says it
 * cannot be opened (it holds "open", in any case) and, as for an
 * unrecognised file, names the recognised formats.
 * Before the fix: "Could not open file: ...", then the same nullptr
 * dereference: SIGSEGV. */
TEST_CASE("Subcommand: data convert: a missing file is refused, naming it "
          "and the recognised formats",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("convert_missing");
  REQUIRE_FALSE(std::filesystem::exists("no_such_file.xyz"));
  const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file",
                              "no_such_file.xyz", "-o", "out.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("out.tadah"));
  CHECK(contains(rep, "no_such_file.xyz"));
  std::string lower = rep;
  for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  CHECK(contains(lower, "open"));
  for (const char* fmt : {"OUTCAR", "vasprun.xml", ".castep", ".md", ".geom"})
    CHECK(contains(rep, fmt));
}

/* Pins: `tadah data print -s missing.cif`, a path of a CIF name that does
 * not exist, exits 1 with "the structure file missing.cif does not exist"
 * and not with the refusal of a format tadah does not read ("is neither a
 * structure file tadah reads"); `tadah data write -s sub/POSCAR -o x.vasp
 * -f vasp` alike, writing nothing.
 * Before the fix: "missing.cif is neither a structure file tadah reads (CIF,
 * POSCAR or CASTEP .cell) nor an online id (mp-..., cod-..., aflow:... or a
 * NOMAD entry id)": a missing file read as an unknown format. */
TEST_CASE("Subcommand: data print -s of a structure file that does not "
          "exist names it as missing",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("print_missing");
  REQUIRE_FALSE(std::filesystem::exists("missing.cif"));
  {
    const CliRun r = run_tadah({"tadah", "data", "print", "-s",
                                "missing.cif"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "the structure file missing.cif does not exist"));
    CHECK_FALSE(contains(rep, "is neither a structure file"));
  }
  {
    const CliRun r = run_tadah({"tadah", "data", "write", "-s", "sub/POSCAR",
                                "-o", "x.vasp", "-f", "vasp"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "the structure file sub/POSCAR does not exist"));
    CHECK_FALSE(std::filesystem::exists("x.vasp"));
  }
}

/* Pins: `tadah data print -s <cif>` (the help's own example) prints the
 * structure and exits 0: the summary has 2 atoms, the elements Na and Cl,
 * and the volume 4 * 5 * 6 = 120 A^3 (printed with 6 decimals, so checked
 * to 1e-6).
 * Before the fix: DataPrintEngine asked the context for the size of DBFILE,
 * which -s does not set: "Key not found in the Context object: DBFILE",
 * status 1. */
TEST_CASE("Subcommand: data print -s prints a structure read from a CIF file",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("print_cif");
  { std::ofstream os("nacl_p1.cif"); os << kNaClP1Cif; }
  const CliRun r = run_tadah({"tadah", "data", "print", "-s", "nacl_p1.cif"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK_FALSE(contains(reported(r), "Key not found"));

  const auto atoms = line_tokens(r.out, "Atoms");
  REQUIRE(atoms.size() >= 3);
  CHECK(atoms[2] == "2");
  CHECK(std::find(atoms.begin(), atoms.end(), "Na") != atoms.end());
  CHECK(std::find(atoms.begin(), atoms.end(), "Cl") != atoms.end());
  const auto volume = line_tokens(r.out, "Volume");
  REQUIRE(volume.size() >= 3);
  CHECK(std::strtod(volume[2].c_str(), nullptr) == Approx(120.0).margin(1e-6));
}

/* Pins: `tadah data write -s <cif> -o nacl.vasp -f vasp` exits 0 and
 * writes a POSCAR that Tadah's POSCAR reader reads back as the CIF's
 * structure: lattice rows (4, 0, 0), (0, 5, 0), (0, 0, 6), Na at (0, 0, 0)
 * and Cl at (2, 2.5, 3) A (by hand from the fractional coordinates; the
 * file is written with 18 significant digits, so 1e-9 A).
 * Before the fix: DataWriteEngine generated the indices 0-based and then
 * decremented them, so index 0 became SIZE_MAX: "Index i is out of
 * range.", status 1, no file. */
TEST_CASE("Subcommand: data write -s -f vasp writes a CIF structure as a "
          "readable POSCAR",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("write_cif");
  { std::ofstream os("nacl_p1.cif"); os << kNaClP1Cif; }
  const CliRun r = run_tadah({"tadah", "data", "write", "-s", "nacl_p1.cif",
                              "-o", "nacl.vasp", "-f", "vasp"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("nacl.vasp"));
  INFO("nacl.vasp:\n" << slurp("nacl.vasp"));

  tadah::core::PeriodicTable::initialize();
  tadah::mlip::VaspPoscarReader reader;
  REQUIRE_NOTHROW(reader.read("nacl.vasp"));
  const tadah::mlip::Structure st = reader.getStructure();
  const double cell[3][3] = {{4, 0, 0}, {0, 5, 0}, {0, 0, 6}};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) {
      INFO("cell(" << i << "," << j << ")");
      CHECK(st.cell(i, j) == Approx(cell[i][j]).margin(1e-9));
    }
  REQUIRE(st.natoms() == 2);
  for (const auto& a : st.atoms) {
    INFO("atom " << a.symbol);
    const bool na = a.symbol == "Na";
    CHECK((na || a.symbol == "Cl"));
    CHECK(a.position[0] == Approx(na ? 0.0 : 2.0).margin(1e-9));
    CHECK(a.position[1] == Approx(na ? 0.0 : 2.5).margin(1e-9));
    CHECK(a.position[2] == Approx(na ? 0.0 : 3.0).margin(1e-9));
  }
  CHECK(st.atoms[0].symbol != st.atoms[1].symbol);
}

/* A dataset of `n` one-atom structures labelled S1 ... Sn, in that order. */
void write_numbered_dataset(const std::string& path, int n) {
  std::ofstream os(path);
  for (int k = 1; k <= n; ++k)
    os << dataset_entry("S" + std::to_string(k), {"Na 0 0 0"});
}

std::vector<std::string> numbered_labels(std::initializer_list<int> ks) {
  std::vector<std::string> v;
  for (int k : ks) v.push_back("S" + std::to_string(k));
  return v;
}

/* Pins: `tadah data sample --uniform N` keeps every N-th structure,
 * starting with the first: of S1 ... S5, N = 1 keeps all five, N = 2 S1, S3,
 * S5, N = 3 S1, S4 and N = 5 S1.
 * Before the fix: the loop counter was incremented twice per pass and read
 * after the increment, so the sample started at S2, skipped structures and
 * read one past the last (N = 1: S2, S4 and the structure after S5). */
TEST_CASE("Subcommand: data sample --uniform keeps every N-th structure",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_uniform");
  write_numbered_dataset("db.tadah", 5);
  const std::vector<std::pair<int, std::vector<std::string>>> cases = {
      {1, numbered_labels({1, 2, 3, 4, 5})},
      {2, numbered_labels({1, 3, 5})},
      {3, numbered_labels({1, 4})},
      {5, numbered_labels({1})}};
  for (const auto& c : cases) {
    INFO("--uniform " << c.first);
    std::filesystem::remove("out.tadah");
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "--uniform", std::to_string(c.first)});
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(dataset_labels("out.tadah") == c.second);
  }
}

/* Pins: `tadah data sample --uniform 0` is refused with exit status 1 and a
 * message naming --uniform, without writing the output; so is a step larger
 * than the number of structures (6 of 5), naming both numbers.
 * Before the fix: --uniform 0 divided by zero (SIGFPE); --uniform 6 said
 * only "Selected number is larger than total number of configurations
 * available." */
TEST_CASE("Subcommand: data sample --uniform 0 is refused",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_uniform_zero");
  write_numbered_dataset("db.tadah", 5);
  {
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "--uniform", "0"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "--uniform"));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
  {
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "--uniform", "6"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "--uniform 6"));
    CHECK(contains(rep, "5 structures"));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
}

/* Pins: `tadah data sample --random N` draws N distinct structures from
 * the whole dataset, each with the same chance, and writes them in their
 * dataset order: of S1 ... S10, 40 draws of 5 each give 5 distinct
 * structures in increasing order, and together every one of the ten (a
 * correct draw misses a given structure in all 40 with probability 2^-40);
 * --random 10 gives all ten in order.
 * Before the fix: only the indices 0 ... N-1 were shuffled, so every draw
 * was S1 ... S5 in some order and S6 ... S10 were never sampled. */
TEST_CASE("Subcommand: data sample --random draws from the whole dataset",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_random");
  write_numbered_dataset("db.tadah", 10);
  std::set<std::string> seen;
  for (int draw = 0; draw < 40; ++draw) {
    INFO("draw " << draw + 1);
    std::filesystem::remove("out.tadah");
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "--random", "5"});
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const std::vector<std::string> labels = dataset_labels("out.tadah");
    REQUIRE(labels.size() == 5);
    std::vector<int> ks;
    for (const auto& l : labels) ks.push_back(std::stoi(l.substr(1)));
    CHECK(std::is_sorted(ks.begin(), ks.end()));
    CHECK(std::adjacent_find(ks.begin(), ks.end()) == ks.end());
    seen.insert(labels.begin(), labels.end());
  }
  CHECK(seen.size() == 10);
  std::filesystem::remove("out.tadah");
  const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                              "out.tadah", "--random", "10"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(dataset_labels("out.tadah") == numbered_labels({1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));
}

/* Pins: `tadah data sample -i` takes 1-based indices: of S1 ... S5, -i 5
 * gives S5 and -i 1-5 all five; -i 0 and -i 6 are refused with exit status
 * 1 and a message naming the index and the 5 structures, without writing
 * the output.
 * Before the fix: the last index and the whole dataset were refused
 * ("Selected index is larger than the number of available structures.",
 * "Number of indices is larger ..."), and index 0 read the structure
 * before the first. */
TEST_CASE("Subcommand: data sample -i takes 1-based indices up to the last structure",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_index");
  write_numbered_dataset("db.tadah", 5);
  const std::vector<std::pair<std::string, std::vector<std::string>>> ok = {
      {"5", numbered_labels({5})}, {"1-5", numbered_labels({1, 2, 3, 4, 5})}};
  for (const auto& c : ok) {
    INFO("-i " << c.first);
    std::filesystem::remove("out.tadah");
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "-i", c.first});
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(dataset_labels("out.tadah") == c.second);
  }
  for (const char* bad : {"0", "6"}) {
    INFO("-i " << bad);
    std::filesystem::remove("out.tadah");
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                "out.tadah", "-i", bad});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, std::string("index ") + bad));
    CHECK(contains(rep, "5 structures"));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
}

/* Pins: `tadah data sample` needs exactly one selection: without --uniform,
 * --random or --index (the help's former example) it exits 1 naming the
 * three options, "tadah data sample needs one selection: --uniform N
 * (every N-th structure), --random N (N structures at random) or --index
 * <indices>", and writes nothing (two selections, which the command line
 * refuses as excluding each other: test_command_inputs.cpp of MLIP).
 * Before the fix: no selection wrote an empty dataset with exit 0; with two,
 * the first (UNIFORM, then RANDOM, then INDEX) ran and the other was ignored
 * silently. Then the message of no selection ended with a note on the keys
 * of a file, which the check of its end fails on, and began "tadah data
 * sample: say what to sample: ...". */
TEST_CASE("Subcommand: data sample needs exactly one selection",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_selection");
  write_numbered_dataset("db.tadah", 5);
  {
    const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o", "out.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah data sample needs one selection: --uniform N "
                        "(every N-th structure), --random N (N structures at "
                        "random) or --index <indices>\n"));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
}

/* Pins: `tadah data sample -i` parses every value strictly and checks the
 * bounds before expanding a range, on S1 ... S5:
 *  - a descending range (-i 1,5-3) is refused, naming the segment (a value
 *    that is not an index pattern, like -i x, the command line refuses
 *    already);
 *  - -i 1-10000000 is refused at once, naming 10000000;
 *  - several -i values are one list: -i 1,3 5 gives S1, S3, S5;
 *  - repeated indices are removed: -i 1,1,2 gives S1, S2.
 * Before the fix: 5-3 and the second value were dropped silently (S1, exit
 * 0), and the range was expanded to ten million indices before the check. */
TEST_CASE("Subcommand: data sample -i parses strictly and checks bounds first",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_index_parse");
  write_numbered_dataset("db.tadah", 5);
  const std::vector<std::pair<std::vector<std::string>, std::string>> bad = {
      {{"1,5-3"}, "'5-3'"}, {{"1-10000000"}, "index 10000000"}};
  for (const auto& b : bad) {
    INFO("-i " << b.first[0]);
    std::filesystem::remove("out.tadah");
    std::vector<std::string> args = {"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                     "out.tadah", "-i"};
    args.insert(args.end(), b.first.begin(), b.first.end());
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, b.second));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
  const std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>> ok = {
      {{"1,3", "5"}, numbered_labels({1, 3, 5})}, {{"1,1,2"}, numbered_labels({1, 2})}};
  for (const auto& c : ok) {
    INFO("-i " << c.first[0] << (c.first.size() > 1 ? " " + c.first[1] : ""));
    std::filesystem::remove("out.tadah");
    std::vector<std::string> args = {"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                     "out.tadah", "-i"};
    args.insert(args.end(), c.first.begin(), c.first.end());
    const CliRun r = run_tadah(args);
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(dataset_labels("out.tadah") == c.second);
  }
}

/* Pins: a data command whose output file cannot be written exits 1 with a
 * message naming the file: `tadah data sample -o nodir/out.tadah` (a
 * missing directory).
 * Before the fix: StructureDB::dump_to_file printed 'Error: Could not open
 * file for writing' and returned; the command logged 'Sampled data written
 * to' and exited 0. */
TEST_CASE("Subcommand: data sample to an unwritable file exits 1",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_unwritable");
  write_numbered_dataset("db.tadah", 5);
  const CliRun r = run_tadah({"tadah", "data", "sample", "-d", "db.tadah", "-o",
                              "nodir/out.tadah", "--uniform", "2"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "nodir/out.tadah"));
  CHECK_FALSE(std::filesystem::exists("nodir"));
}

/* Pins: the index list of `tadah data sample -i` is one list however it
 * is spaced, as the command-line schema accepts it: on S1 ... S5, '-i "1, 3"' and '-i 1, 3' give S1, S3,
 * '-i "1 - 3"' S1, S2, S3, '-i "1-5 : 2"' S1, S3, S5, and '-i "1, 3, 5"'
 * S1, S3, S5.
 * Before the fix: each command-line value was parsed on its own, so '1,'
 * left an empty segment and '-' or ':' a segment of its own, all refused
 * ("index '' is not an index"). */
TEST_CASE("Subcommand: data sample -i accepts the spacing the schema allows",
          "[TadahCLI][exit-status][data][sample]") {
  ScratchCwd cwd("sample_index_spacing");
  write_numbered_dataset("db.tadah", 5);
  const std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>> cases = {
      {{"1, 3"}, numbered_labels({1, 3})},
      {{"1,", "3"}, numbered_labels({1, 3})},
      {{"1 - 3"}, numbered_labels({1, 2, 3})},
      {{"1-5 : 2"}, numbered_labels({1, 3, 5})},
      {{"1, 3, 5"}, numbered_labels({1, 3, 5})}};
  for (const auto& c : cases) {
    std::string shown;
    for (const auto& v : c.first) shown += " '" + v + "'";
    INFO("-i" << shown);
    std::filesystem::remove("out.tadah");
    std::vector<std::string> args = {"tadah", "data", "sample", "-d", "db.tadah", "-o",
                                     "out.tadah", "-i"};
    args.insert(args.end(), c.first.begin(), c.first.end());
    const CliRun r = run_tadah(args);
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(dataset_labels("out.tadah") == c.second);
  }
}

/* Pins: `tadah data balance -i` takes the same strict 1-based list as data
 * sample: on S1 ... S5 (energy -1 eV each), '--eshift 1.0 -i 5' shifts only
 * S5 (the last structure) to -2 eV; '-i 0' and '-i 5-3' are refused with
 * exit 1, naming the index, without writing the output.
 * Before the fix: '-i 5' was refused ("Index out of range."), '-i 0' wrote
 * far out of bounds (element SIZE_MAX of a vector<bool>: undefined
 * behaviour, a crash of the test executable) and '-i 5-3' silently selected
 * nothing. */
TEST_CASE("Subcommand: data balance -i takes 1-based indices up to the last structure",
          "[TadahCLI][exit-status][data][balance]") {
  ScratchCwd cwd("balance_index");
  write_numbered_dataset("db.tadah", 5);
  {
    const CliRun r = run_tadah({"tadah", "data", "balance", "-d", "db.tadah", "-o",
                                "out.tadah", "--eshift", "1.0", "-i", "5"});
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    tadah::core::PeriodicTable::initialize();
    tadah::mlip::StructureDB db;
    db.add("out.tadah");
    REQUIRE(db.size() == 5);
    for (size_t k = 0; k < 4; ++k) CHECK(db(k).energy == Approx(-1.0));
    CHECK(db(4).energy == Approx(-2.0));
  }
  for (const auto& bad : std::vector<std::pair<std::string, std::string>>{
           {"0", "index 0"}, {"5-3", "'5-3'"}}) {
    INFO("-i " << bad.first);
    std::filesystem::remove("out.tadah");
    const CliRun r = run_tadah({"tadah", "data", "balance", "-d", "db.tadah", "-o",
                                "out.tadah", "--eshift", "1.0", "-i", bad.first});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, bad.second));
    CHECK_FALSE(std::filesystem::exists("out.tadah"));
  }
}

/* Pins: `tadah data write` exits 1, naming the file, when the structure file
 * cannot be written (-f castep, vasp and lammps to /dev/full, which refuses
 * every write). Skipped where /dev/full does not exist.
 * Before the fix: the CASTEP cell, POSCAR and LAMMPS writers checked only
 * that the file opened, so data write exited 0 with nothing written. */
TEST_CASE("Subcommand: data write to a file that cannot be written exits 1",
          "[TadahCLI][exit-status][data]") {
  if (!std::filesystem::exists("/dev/full")) TADAH_SKIP("/dev/full does not exist here");
  ScratchCwd cwd("write_full");
  write_numbered_dataset("db.tadah", 2);
  for (const char* format : {"castep", "vasp", "lammps"}) {
    INFO("-f " << format);
    const CliRun r = run_tadah({"tadah", "data", "write", "-d", "db.tadah", "-o", "/dev/full",
                                "-f", format, "-i", "1"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "/dev/full"));
  }
}

/* Pins: a data command with several output files checks that all of them can
 * be written before it writes any: `tadah data split -o p1.tadah
 * nodir/p2.tadah --even --append` (nodir missing) exits 1 naming
 * nodir/p2.tadah and leaves p1.tadah unwritten.
 * Before the fix: p1.tadah received its half before the second file failed,
 * so a rerun after creating nodir appended that half twice. */
TEST_CASE("Subcommand: data split checks every output before writing any",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("split_outputs");
  write_numbered_dataset("db.tadah", 4);
  const CliRun r = run_tadah({"tadah", "data", "split", "-d", "db.tadah", "-o", "p1.tadah",
                              "nodir/p2.tadah", "--even", "--append"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "nodir/p2.tadah"));
  CHECK_FALSE(std::filesystem::exists("p1.tadah"));
}

/* Pins: data dedup, balance and write, which also write several files,
 * check them all before writing any: with a second output in a missing
 * directory (nodir), each exits 1 naming nodir/... and leaves the first
 * output unwritten:
 *  - `data dedup -d a.tadah b.tadah -o o1.tadah nodir/o2.tadah --threshold 1e-6`;
 *  - `data balance -d a.tadah b.tadah -o o1.tadah nodir/o2.tadah --eshift 1.0`;
 *  - `data write -d a.tadah -i 1,2 -o o1.cell nodir/o2.cell -f castep`.
 * Before the fix: each wrote o1 before the second output failed. */
TEST_CASE("Subcommand: data dedup, balance and write check every output before writing any",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("multi_outputs");
  write_numbered_dataset("a.tadah", 2);
  { std::ofstream os("b.tadah"); os << dataset_entry("T1", {"Na 1 1 1"}); }
  const std::vector<std::pair<std::vector<std::string>, std::string>> runs = {
      {{"tadah", "data", "dedup", "-d", "a.tadah", "b.tadah", "-o", "o1.tadah",
        "nodir/o2.tadah", "--threshold", "1e-6"}, "o1.tadah"},
      {{"tadah", "data", "balance", "-d", "a.tadah", "b.tadah", "-o", "o1.tadah",
        "nodir/o2.tadah", "--eshift", "1.0"}, "o1.tadah"},
      {{"tadah", "data", "write", "-d", "a.tadah", "-i", "1,2", "-o", "o1.cell",
        "nodir/o2.cell", "-f", "castep"}, "o1.cell"}};
  for (const auto& run : runs) {
    INFO(run.first[2]);
    const CliRun r = run_tadah(run.first);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "nodir/o2"));
    CHECK_FALSE(std::filesystem::exists(run.second));
  }
}

/* Pins: `tadah data write -i` takes the strict 1-based list of data sample
 * and checks every selected structure before writing any file: on S1 ... S3,
 *  - `-i 1 3 -o a.cell b.cell` (two values, one list) writes S1 and S3;
 *  - `-i 1,4 -o a.cell b.cell` and `-i 0 -o a.cell` exit 1 naming the index
 *    (index 4, index 0), with nothing written;
 *  - with S2's cell singular, `-f vasp -i 1,2 -o a.vasp b.vasp` exits 1
 *    naming the singular cell, with a.vasp not written.
 * Before the fix: the two values were read as one malformed entry, '1 3', and
 * dropped ("Number of OUTFILE must be equal to the number of INDEX"); index 4
 * and the singular cell were refused only after a.cell or a.vasp had been
 * written; index 0 became the largest size_t ("Index i is out of range."). */
TEST_CASE("Subcommand: data write checks every index and structure before writing any",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("write_indices");
  write_numbered_dataset("db.tadah", 3);
  {
    const CliRun r = run_tadah({"tadah", "data", "write", "-d", "db.tadah", "-i", "1", "3",
                                "-o", "a.cell", "b.cell", "-f", "castep"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(slurp("a.cell"), "S1"));
    CHECK(contains(slurp("b.cell"), "S3"));
  }
  const std::vector<std::pair<std::vector<std::string>, std::string>> bad = {
      {{"tadah", "data", "write", "-d", "db.tadah", "-i", "1,4", "-o", "c.cell", "d.cell",
        "-f", "castep"}, "index 4"},
      {{"tadah", "data", "write", "-d", "db.tadah", "-i", "0", "-o", "c.cell", "-f", "castep"},
       "index 0"}};
  for (const auto& b : bad) {
    INFO(b.second);
    const CliRun r = run_tadah(b.first);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, b.second));
    CHECK_FALSE(std::filesystem::exists("c.cell"));
  }
  {
    std::ofstream os("singular.tadah");
    os << dataset_entry("S1", {"Na 0 0 0"});
    os << "S2\n1 1 1\n-1.0 0.0\n5 0 0\n0 5 0\n10 0 0\n0 0 0\n0 0 0\n0 0 0\nNa 0 0 0 0 0 0\n\n";
  }
  const CliRun r = run_tadah({"tadah", "data", "write", "-d", "singular.tadah", "-i", "1,2",
                              "-o", "a.vasp", "b.vasp", "-f", "vasp"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "singular cell"));
  CHECK_FALSE(std::filesystem::exists("a.vasp"));
}

/* ---- helpers of the [weight0] cases ------------------------------------ */

/* A linear two-body potential (D2_BP, Ta, cutoff 4.5 A) with fixed weights,
 * in the format of the published potentials: the key lines of its model. */
const char* const kPairPotential =
    "POTENTIAL_FORMAT 1\n"
    "ATOM     Ta\nBIAS     false\nCGRID2B     2.5     3.0     3.5     4.0\n"
    "DIMER     false     0     false\nINIT2B     true\n"
    "INITMB     false\nMODEL     M_BLR     BF_Linear\nNORM     false\n"
    "RCTYPE2B     Cut_PT\nRCUT2B     4.5\nSGRID2B     0.5     0.5     0.5     0.5\n"
    "TYPE2B     D2_BP     4     4     Ta     Ta\n"
    "WATOM     73\nWEIGHTS     0.02     -0.01     0.005     0.04\n";

/* The potential text @p pot (written by tadah) as an earlier release wrote
 * its key lines: without the format line and without comment lines (its
 * training record). */
std::string earlier_form(const std::string& pot) {
  std::istringstream in(pot);
  std::string out;
  for (std::string l; std::getline(in, l);) {
    const std::size_t at = l.find_first_not_of(" \t");
    if (at != std::string::npos && l[at] == '#') continue;
    if (l.rfind("POTENTIAL_FORMAT", 0) == 0) continue;
    out += l + "\n";
  }
  return out;
}

/* The number of lines of @p text (each ends with a newline). */
std::size_t lines_in(const std::string& text) {
  return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
}

/* The checks of a line that no potential with the format line holds, for
 * `tadah predict -p <file> -d @p db -o <file>.pred` in the working
 * directory: @p pot, a potential that tadah wrote, with the line @p line
 * (of the key @p key, which is @p what: "a retired key", "a setting of a
 * run", ...) appended, saved as @p name, is refused at that line, and no
 * prediction is written; the same as an earlier release wrote it (no
 * format line, no record: earlier_form()), saved as "old_" @p name, is
 * refused naming tadah upgrade; tadah upgrade writes it (exit 0), its
 * report naming the line with @p report after it ("(line N): a retired
 * key."), and the upgraded file predicts @p expected, the prediction of
 * @p pot itself (the text of its output file). */
void check_line_not_of_a_potential(const std::string& pot,
                                   const std::string& key,
                                   const std::string& line,
                                   const std::string& what,
                                   const std::string& name,
                                   const std::string& db,
                                   const std::string& expected,
                                   const std::string& report) {
  std::ofstream(name) << pot << line << "\n";
  {
    const CliRun r = run_tadah({"tadah", "predict", "-p", name, "-d", db,
                                "-o", name + ".pred"});
    const std::string rep = reported(r);
    INFO("predict " << name << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key " + key + " on line " +
                            std::to_string(lines_in(pot) + 1) + " of " +
                            name + " is not accepted here: " + key + " is " +
                            what + ", and a potential with the line "
                            "POTENTIAL_FORMAT 1 holds the keys of its model "
                            "alone. A potential of an earlier release, a "
                            "file without the POTENTIAL_FORMAT line, is "
                            "written in this format by tadah upgrade"));
    CHECK_FALSE(std::filesystem::exists(name + ".pred"));
  }
  const std::string old = "old_" + name;
  const std::string upgraded = tadah::core::upgraded_path(old);
  const std::string earlier = earlier_form(pot);
  std::ofstream(old) << earlier << line << "\n";
  {
    const CliRun r = run_tadah({"tadah", "predict", "-p", old, "-d", db,
                                "-o", old + ".pred"});
    const std::string rep = reported(r);
    INFO("predict " << old << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, old + " has WEIGHTS and no POTENTIAL_FORMAT line. "
                              "tadah upgrade -p " + old + " -o " + upgraded +
                              " writes it with the line."));
    CHECK_FALSE(std::filesystem::exists(old + ".pred"));
  }
  const CliRun u = run_tadah({"tadah", "upgrade", "-p", old, "-o",
                              upgraded});
  INFO("upgrade " << old << ": status " << u.status << "\n" << reported(u));
  REQUIRE(u.status == 0);
  std::string words;
  {
    std::istringstream in(line);
    for (std::string w; in >> w;) words += (words.empty() ? "" : " ") + w;
  }
  CHECK(contains(u.out, "  " + words + " (line " +
                            std::to_string(lines_in(earlier) + 1) + ")" +
                            report));
  const CliRun p = run_tadah({"tadah", "predict", "-p", upgraded, "-d", db,
                              "-o", upgraded + ".pred"});
  INFO("predict " << upgraded << ": status " << p.status << "\n"
                  << reported(p));
  REQUIRE(p.status == 0);
  CHECK(slurp(upgraded + ".pred") == expected);
}

/* kPairPotential as an earlier version wrote it, without the format line. */
std::string earlier_pair_potential() {
  const std::string pot = kPairPotential;
  return pot.substr(pot.find('\n') + 1);
}

/* A two-atom Ta structure in a 5 A cubic cell, with the weights line
 * `weights`, reference forces `f` on every component and reference stress
 * `s` on every entry. */
std::string weighted_entry(const std::string& label, const std::string& weights,
                           const std::string& second_atom, const std::string& f,
                           const std::string& s) {
  std::string e = label + "\n" + weights + "\n-1.0\n5 0 0\n0 5 0\n0 0 5\n";
  for (int r = 0; r < 3; ++r) e += s + " " + s + " " + s + "\n";
  e += "Ta 0 0 0 " + f + " " + f + " " + f + "\n";
  e += "Ta " + second_atom + " " + f + " " + f + " " + f + "\n\n";
  return e;
}

/* The lines of `out` that start with `metric` (e.g. "Force RMSE"). */
std::string metric_line(const std::string& out, const std::string& metric) {
  std::istringstream is(out);
  for (std::string line; std::getline(is, line);)
    if (line.rfind(metric, 0) == 0) return line;
  return "";
}

/* The whitespace-separated fields after the row name `metric` of the line
 * of `out` that starts with it (e.g. "Force RMSE (eV/Å)": the value of
 * All, then, with several datasets, one value per dataset); none without
 * such a line. */
std::vector<std::string> metric_fields(const std::string& out,
                                       const std::string& metric) {
  const std::string line = metric_line(out, metric);
  std::vector<std::string> f;
  if (line.empty()) return f;
  std::istringstream is(line.substr(metric.size()));
  for (std::string w; is >> w;) f.push_back(w);
  return f;
}

/* Pins: `tadah predict -F -S -A` leaves a structure stored with force and
 * stress priority 0 (priorities line `1 0 0`) out of the force and stress
 * metrics: on S1, W, S3, where W's reference forces (50 eV/A) and stress
 * (0.5 eV/A^3) are far from the prediction, every Force and Stress MAE,
 * RMSE and R^2 line equals the one for S1, S3 alone.
 * Before the fix: W was included, so the force metrics were off by O(10)
 * eV/A and the stress metrics by O(0.1) eV/A^3. */
TEST_CASE("Subcommand: predict -A leaves structures with priority 0 out of "
          "the force and stress metrics",
          "[TadahCLI][predict][weight0]") {
  ScratchCwd cwd("predict_weight0");
  std::ofstream("pot.tadah") << kPairPotential;
  const std::string s1 = weighted_entry("S1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001");
  const std::string w = weighted_entry("W", "1 0 0", "1.50 1.45 1.35", "50", "0.5");
  const std::string s3 = weighted_entry("S3", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  std::ofstream("full.tadah") << s1 << w << s3;
  std::ofstream("kept.tadah") << s1 << s3;
  const CliRun full = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "full.tadah",
                                 "-F", "-S", "-A"});
  INFO("full: status " << full.status << "\n" << reported(full));
  REQUIRE(full.status == 0);
  const CliRun kept = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "kept.tadah",
                                 "-F", "-S", "-A"});
  INFO("kept: status " << kept.status << "\n" << reported(kept));
  REQUIRE(kept.status == 0);
  for (const char* metric : {"Force MAE", "Force RMSE", "Force R^2", "Stress MAE",
                             "Stress RMSE", "Stress R^2"}) {
    INFO(metric);
    const std::string line = metric_line(kept.out, metric);
    REQUIRE_FALSE(line.empty());
    CHECK(metric_line(full.out, metric) == line);
  }
}

/* Pins: `tadah predict -A` measures a dataset whose structures all have force
 * priority 0 (stress priority 0) in no force (stress) metric: with -F -A on
 * S.tadah (priorities 1) and nof.tadah (fweight 0) it exits 0, prints nan
 * for nof.tadah in each Force line, an All equal to S.tadah's value, and a
 * line naming nof.tadah as not measured; the same with -S for nos.tadah
 * (sweight 0). With only the file without the data it exits 1 before
 * predicting, naming it and the priority ("force priority 0", "stress
 * priority 0"). The other priority refuses nothing (nof.tadah -S -A and
 * nos.tadah -F -A, and -A alone, exit 0).
 * Before the fix: the run with both files was refused. (Until the priority
 * wording the refusal said "force weight 0".) */
TEST_CASE("Subcommand: predict -A leaves out a dataset without the data, and "
          "refuses when no dataset has it",
          "[TadahCLI][predict][weight0]") {
  ScratchCwd cwd("predict_all_weight0");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("S.tadah") << weighted_entry("S1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001")
                           << weighted_entry("S3", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  std::ofstream("nof.tadah") << weighted_entry("N1", "1 0 1", "1.40 1.30 1.20", "0", "0.001")
                             << weighted_entry("N2", "1 0 1", "1.60 1.25 1.30", "0", "0.002");
  std::ofstream("nos.tadah") << weighted_entry("N1", "1 1 0", "1.40 1.30 1.20", "0.1", "0")
                             << weighted_entry("N2", "1 1 0", "1.60 1.25 1.30", "-0.1", "0");
  struct Case { std::string file, flag, metric, unit, weight; };
  for (const Case& c : {Case{"nof.tadah", "-F", "Force", " (eV/Å)", "force priority 0"},
                        Case{"nos.tadah", "-S", "Stress", " (GPa)", "stress priority 0"}}) {
    INFO(c.file);
    {
      const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "S.tadah",
                                  c.file, c.flag, "-A"});
      const std::string rep = reported(r);
      INFO("both files: status " << r.status << "\n" << rep);
      CHECK(r.status == 0);
      for (const std::string kind : {" MAE" + c.unit, " RMSE" + c.unit, std::string(" R^2")}) {
        const std::vector<std::string> f = metric_fields(r.out, c.metric + kind);
        INFO(c.metric + kind << ": " << metric_line(r.out, c.metric + kind));
        REQUIRE(f.size() == 3u);  // All, Val1, Val2
        CHECK(f[0] == f[1]);
        CHECK((f[2] == "nan" || f[2] == "-nan"));  // as printed (no isnan: fast-math)
      }
      CHECK(contains(rep, c.file));
      CHECK(contains(rep, "not measured"));
    }
    {
      std::filesystem::remove("energy.pred");
      const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", c.file,
                                  c.flag, "-A"});
      const std::string rep = reported(r);
      INFO("alone: status " << r.status << "\n" << rep);
      CHECK(r.status == 1);
      CHECK(contains(rep, c.file));
      CHECK(contains(rep, c.weight));
      CHECK_FALSE(std::filesystem::exists("energy.pred"));
    }
  }
  // The other priority refuses nothing: nof.tadah has sweight 1 and
  // nos.tadah fweight 1.
  const std::vector<std::tuple<std::string, std::string, std::string>> other = {
      {"nof.tadah", "-S", "Stress RMSE"}, {"nos.tadah", "-F", "Force RMSE"}};
  for (const auto& c : other) {
    INFO(std::get<0>(c) << " " << std::get<1>(c) << " -A");
    const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", std::get<0>(c),
                                std::get<1>(c), "-A"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK_FALSE(metric_line(r.out, std::get<2>(c)).empty());
    const CliRun e = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", std::get<0>(c), "-A"});
    INFO("-A alone: status " << e.status << "\n" << reported(e));
    CHECK(e.status == 0);
    CHECK_FALSE(metric_line(e.out, "Energy RMSE").empty());
  }
}

/* Pins: `tadah predict -F -A` gives no R^2 for a dataset whose reference
 * values are all equal (no spread for the residual to be measured
 * against): on V.tadah (forces 0.1 and -0.1) and Z.tadah (every force 0),
 * the Force R^2 line has nan for Z.tadah, and a note says why: "Note:
 * dataset 2 (Z.tadah): every reference force component has the same value,
 * so its Force R^2 has no value (nan).". Its All is the R^2 of the forces of
 * both files, as the table of VZ.tadah, their structures in one dataset,
 * gives it. The energies per atom of the files are all equal (-0.5 eV), so
 * no Energy R^2 has a value, All's neither, with the notes.
 * Before the fix: Z.tadah's Force R^2 was -inf (1 - SS_res / 0) and so was
 * the mean; the Energy R^2 were -inf. (Until the column All, the first
 * column was the mean of the values of the datasets that have one, and the
 * notes ended "and is left out of the mean.".) */
TEST_CASE("Subcommand: predict -A gives no R^2 for a dataset whose reference "
          "values are all equal",
          "[TadahCLI][predict][r_sq]") {
  ScratchCwd cwd("predict_r_sq_equal");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("V.tadah") << weighted_entry("V1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001")
                           << weighted_entry("V2", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  std::ofstream("Z.tadah") << weighted_entry("Z1", "1 1 1", "1.40 1.30 1.20", "0", "0.001")
                           << weighted_entry("Z2", "1 1 1", "1.60 1.25 1.30", "0", "0.002");
  {
    std::ofstream vz("VZ.tadah");
    vz << slurp("V.tadah") << slurp("Z.tadah");
  }
  const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "V.tadah",
                              "Z.tadah", "-F", "-A"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  const CliRun one = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "VZ.tadah",
                                "-F", "-A"});
  INFO("VZ.tadah: status " << one.status << "\n" << reported(one));
  REQUIRE(one.status == 0);
  const std::vector<std::string> f = metric_fields(r.out, "Force R^2");
  REQUIRE(f.size() == 3u);  // All, Val1, Val2
  for (const std::size_t k : {0u, 1u})
    CHECK((f[k] != "nan" && f[k] != "-nan" && f[k] != "-inf" && f[k] != "inf"));
  CHECK(f[0] != f[1]);
  CHECK(metric_fields(one.out, "Force R^2") == std::vector<std::string>{f[0]});
  CHECK((f[2] == "nan" || f[2] == "-nan"));  // as printed (no isnan: fast-math)
  CHECK(contains(r.out, "Note: dataset 2 (Z.tadah): every reference force "
                        "component has the same value, so its Force R^2 has no "
                        "value (nan).\n"));
  CHECK(contains(r.out, "Note: dataset 1 (V.tadah): every reference energy "
                        "per atom has the same value, so its Energy R^2 has no "
                        "value (nan).\n"));
  const std::vector<std::string> e = metric_fields(r.out, "Energy R^2");
  REQUIRE(e.size() == 3u);
  for (const auto& v : e) CHECK((v == "nan" || v == "-nan"));
}

/* A one-atom Ta structure in a 10 A cubic cell, of priorities 1, with the
 * reference energy `e` (eV), forces `f` (eV/A) on every component and
 * stress `s` (eV/A^3) on every entry. The nearest image of the atom is
 * 10 A away, beyond the 4.5 A cutoff of kPairPotential, which predicts the
 * energy, the forces and the stress 0: the residuals are the reference
 * values. */
std::string isolated_entry(const std::string& label, const std::string& e,
                           const std::string& f, const std::string& s) {
  std::string t = label + "\n1 1 1\n" + e + "\n10 0 0\n0 10 0\n0 0 10\n";
  for (int r = 0; r < 3; ++r) t += s + " " + s + " " + s + "\n";
  t += "Ta 0 0 0 " + f + " " + f + " " + f + "\n\n";
  return t;
}

/* Pins: the first column of the table of `tadah predict -F -S -A`, All,
 * holds each metric over the structures of every dataset together. On
 * one.tadah (one structure; residuals: energy 4 meV/atom, force 0.4 eV/A,
 * stress 4 meV/A^3) and three.tadah (three structures; 1, 2 and 3 meV/atom,
 * 0.1, 0.2 and 0.3 eV/A, 1, 2 and 3 meV/A^3), All has the energy MAE 2.5 and
 * RMSE sqrt(7.5) meV/atom, not the means of the two datasets' values, 3 and
 * (4 + sqrt(14/3)) / 2; the force MAE 0.25 and RMSE sqrt(0.075) eV/A; the
 * stress MAE 2.5 and RMSE sqrt(7.5) meV/A^3, in GPa; and every R^2 -5, that
 * of the pooled values (three.tadah's is -6, one.tadah has none). Val1 and
 * Val2 hold each dataset's values (2e-6, the digits printed), and lines
 * under the table name the file of each column: "All: the 4 structures of
 * the 2 datasets together.", "Val1: one.tadah", "Val2: three.tadah". On
 * all.tadah, the four structures in one dataset, the table has the column
 * All alone, every row as the All of the two files, and the line "All:
 * all.tadah".
 * Before the fix: the first column, Mean, held the mean of the datasets'
 * values (of R^2, three.tadah's alone), and no line named a file. */
TEST_CASE("Subcommand: predict -A gives each metric over every dataset together",
          "[TadahCLI][predict][pooled]") {
  ScratchCwd cwd("predict_pooled");
  std::ofstream("pot.tadah") << kPairPotential;
  const std::string a = isolated_entry("A", "-0.004", "0.4", "0.004");
  const std::string b = isolated_entry("B1", "-0.001", "0.1", "0.001") +
                        isolated_entry("B2", "-0.002", "0.2", "0.002") +
                        isolated_entry("B3", "-0.003", "0.3", "0.003");
  std::ofstream("one.tadah") << a;
  std::ofstream("three.tadah") << b;
  std::ofstream("all.tadah") << a << b;
  const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "one.tadah",
                              "three.tadah", "-F", "-S", "-A"});
  INFO("two datasets: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(metric_fields(r.out, "Metric") ==
        std::vector<std::string>{"All", "Val1", "Val2"});
  const std::optional<double> none;  // printed nan
  const double g = 1e-3 / tadah::mlip::kGPaInEvPerA3;  // 1 meV/A^3 in GPa
  struct Row { const char* metric; std::optional<double> all, val1, val2; };
  const Row rows[] = {
      {"Energy MAE (meV/atom)", 2.5, 4.0, 2.0},
      {"Energy RMSE (meV/atom)", std::sqrt(7.5), 4.0, std::sqrt(14.0 / 3)},
      {"Energy R^2", -5.0, none, -6.0},
      {"Force MAE (eV/Å)", 0.25, 0.4, 0.2},
      {"Force RMSE (eV/Å)", std::sqrt(0.075), 0.4, std::sqrt(0.14 / 3)},
      {"Force R^2", -5.0, none, -6.0},
      {"Stress MAE (GPa)", 2.5 * g, 4.0 * g, 2.0 * g},
      {"Stress RMSE (GPa)", std::sqrt(7.5) * g, 4.0 * g, std::sqrt(14.0 / 3) * g},
      {"Stress R^2", -5.0, none, -6.0}};
  const CliRun one = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "all.tadah",
                                "-F", "-S", "-A"});
  INFO("one dataset: status " << one.status << "\n" << reported(one));
  REQUIRE(one.status == 0);
  for (const Row& row : rows) {
    INFO(metric_line(r.out, row.metric));
    const std::vector<std::string> f = metric_fields(r.out, row.metric);
    REQUIRE(f.size() == 3u);  // All, Val1, Val2
    const std::optional<double> want[] = {row.all, row.val1, row.val2};
    for (std::size_t k = 0; k < 3; ++k) {
      INFO("column " << k + 1);
      if (!want[k])
        CHECK((f[k] == "nan" || f[k] == "-nan"));  // as printed (no isnan: fast-math)
      else
        CHECK(std::stod(f[k]) == Approx(*want[k]).epsilon(2e-6));
    }
    INFO(metric_line(one.out, row.metric));
    CHECK(metric_fields(one.out, row.metric) == std::vector<std::string>{f[0]});
  }
  CHECK(contains(r.out, "\nAll: the 4 structures of the 2 datasets together.\n"
                        "Val1: one.tadah\nVal2: three.tadah\n"));
  CHECK(metric_fields(one.out, "Metric") == std::vector<std::string>{"All"});
  CHECK(contains(one.out, "\nAll: all.tadah\n"));
  CHECK_FALSE(contains(one.out, "Val1"));
}

/* The entry of weighted_entry() with the reference energy `energy`. */
std::string entry_with_energy_weight(const std::string& label, const std::string& weights,
                                     const std::string& energy,
                                     const std::string& second_atom) {
  std::string e = weighted_entry(label, weights, second_atom, "0.1", "0.001");
  const std::string from = "\n-1.0\n";
  e.replace(e.find(from), from.size(), "\n" + energy + "\n");
  return e;
}

/* Pins: `tadah predict -A` leaves a structure stored with energy priority 0
 * (priorities line `0 1 1`, a placeholder energy of 1000 eV) out of the
 * energy metrics: on S1, W, S3 every Energy MAE, RMSE and R^2 line equals
 * the one for S1, S3 alone. A dataset whose structures all have energy
 * priority 0 (noe.tadah) is not measured: with S.tadah, each Energy line
 * prints nan for it and an All equal to S.tadah's value, and a note names
 * it and "energy priority 0"; alone it exits 0 (the energy is predicted
 * whatever the metrics measure).
 * Before the fix: W's 1000 eV were counted, and noe.tadah's placeholders
 * gave numbers. (Until the priority wording the note said "energy weight
 * 0".) */
TEST_CASE("Subcommand: predict -A leaves structures with energy priority 0 "
          "out of the energy metrics",
          "[TadahCLI][predict][weight0]") {
  ScratchCwd cwd("predict_eweight0");
  std::ofstream("pot.tadah") << kPairPotential;
  const std::string s1 = entry_with_energy_weight("S1", "1 1 1", "-1.0", "1.40 1.30 1.20");
  const std::string w = entry_with_energy_weight("W", "0 1 1", "1000.0", "1.50 1.45 1.35");
  const std::string s3 = entry_with_energy_weight("S3", "1 1 1", "-1.2", "1.60 1.25 1.30");
  std::ofstream("full.tadah") << s1 << w << s3;
  std::ofstream("kept.tadah") << s1 << s3;
  std::ofstream("S.tadah") << s1 << s3;
  std::ofstream("noe.tadah")
      << entry_with_energy_weight("N1", "0 1 1", "1000.0", "1.40 1.30 1.20")
      << entry_with_energy_weight("N2", "0 1 1", "2000.0", "1.60 1.25 1.30");
  const CliRun full = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "full.tadah", "-A"});
  INFO("full: status " << full.status << "\n" << reported(full));
  REQUIRE(full.status == 0);
  const CliRun kept = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "kept.tadah", "-A"});
  INFO("kept: status " << kept.status << "\n" << reported(kept));
  REQUIRE(kept.status == 0);
  for (const char* metric : {"Energy MAE", "Energy RMSE", "Energy R^2"}) {
    INFO(metric);
    const std::string line = metric_line(kept.out, metric);
    REQUIRE_FALSE(line.empty());
    CHECK(metric_line(full.out, metric) == line);
  }
  const CliRun both = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "S.tadah",
                                 "noe.tadah", "-A"});
  const std::string rep = reported(both);
  INFO("both files: status " << both.status << "\n" << rep);
  CHECK(both.status == 0);
  for (const std::string kind : {" MAE (meV/atom)", " RMSE (meV/atom)", " R^2"}) {
    const std::vector<std::string> f = metric_fields(both.out, "Energy" + kind);
    INFO("Energy" + kind << ": " << metric_line(both.out, "Energy" + kind));
    REQUIRE(f.size() == 3u);  // All, Val1, Val2
    CHECK(f[0] == f[1]);
    CHECK((f[2] == "nan" || f[2] == "-nan"));  // as printed (no isnan: fast-math)
  }
  CHECK(contains(rep, "noe.tadah"));
  CHECK(contains(rep, "energy priority 0"));
  const CliRun alone = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "noe.tadah", "-A"});
  INFO("alone: status " << alone.status << "\n" << reported(alone));
  CHECK(alone.status == 0);
}

/* Pins: `tadah predict` does not re-apply the training-only weight knobs a
 * potential of an earlier release records as key lines (`tadah train` of
 * that release wrote its whole configuration into pot.tadah): it refuses
 * the potential with `WDBFILE 1 0`, which has no format line, naming tadah
 * upgrade; the file that `tadah upgrade` writes from it, whose training
 * record holds the WDBFILE line, predicts with `-F -A` on two files of
 * weight 1 (exit 0) the same force metrics as the potential without it.
 * Before the fix: WDBFILE multiplied the weights of the second file by 0 at
 * predict time, so its structures were left out of the force metrics and
 * the dataset was refused. Before the refusal: predict read the potential
 * of the earlier release and ignored its WDBFILE line. */
TEST_CASE("Subcommand: predict ignores the training-only weights a potential records",
          "[TadahCLI][predict][weight0]") {
  ScratchCwd cwd("predict_wdbfile");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("pot_w.tadah")
      << earlier_pair_potential() << "WDBFILE     1     0\n";
  std::ofstream("a.tadah") << weighted_entry("S1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001");
  std::ofstream("b.tadah") << weighted_entry("S3", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  const CliRun plain = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "a.tadah",
                                  "b.tadah", "-F", "-A"});
  INFO("plain: status " << plain.status << "\n" << reported(plain));
  REQUIRE(plain.status == 0);
  const CliRun refused = run_tadah({"tadah", "predict", "-p", "pot_w.tadah", "-d",
                                    "a.tadah", "b.tadah", "-F", "-A"});
  INFO("WDBFILE: status " << refused.status << "\n" << reported(refused));
  CHECK(refused.status == 1);
  CHECK(contains(reported(refused),
                 "pot_w.tadah has WEIGHTS and no POTENTIAL_FORMAT line. tadah "
                 "upgrade -p pot_w.tadah -o pot_w.upgraded.tadah writes it "
                 "with the line."));
  REQUIRE(run_tadah({"tadah", "upgrade", "-p", "pot_w.tadah", "-o",
                     "pot_w.upgraded.tadah"})
              .status == 0);
  const CliRun w = run_tadah({"tadah", "predict", "-p", "pot_w.upgraded.tadah", "-d",
                              "a.tadah", "b.tadah", "-F", "-A"});
  INFO("WDBFILE, upgraded: status " << w.status << "\n" << reported(w));
  REQUIRE(w.status == 0);
  for (const char* metric : {"Force MAE", "Force RMSE", "Force R^2"}) {
    INFO(metric);
    CHECK(metric_line(w.out, metric) == metric_line(plain.out, metric));
  }
}

/* The predicted column of a `tadah predict` output file (a header line, then
 * `index true predicted [error]` per line). */
std::vector<double> predicted_values(const std::string& file) {
  std::ifstream in(file);
  std::vector<double> out;
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    double index, truth, pred;
    if (ls >> index >> truth >> pred) out.push_back(pred);
  }
  return out;
}

/* Pins: `tadah predict -A` refuses, before predicting, a dataset that
 * loading leaves without structures (here every structure is dropped by
 * --ffilter 0.01, below its reference forces of 0.1 eV/A), naming the file
 * and saying so, with or without -F.
 * Before the fix: with -F it said every structure had force weight 0 (their
 * fweight is 1); without -F it printed energy metrics of no structure. The
 * check that the message names no priority 0 reads both wordings. */
TEST_CASE("Subcommand: predict -A refuses a dataset left empty by the filters",
          "[TadahCLI][predict][weight0]") {
  ScratchCwd cwd("predict_filtered_empty");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("hot.tadah") << weighted_entry("H1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001")
                             << weighted_entry("H2", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  for (const bool force : {true, false}) {
    INFO("-F " << force);
    std::filesystem::remove("energy.pred");
    std::vector<std::string> args = {"tadah", "predict", "-p", "pot.tadah", "-d", "hot.tadah",
                                     "--ffilter", "0.01", "-A"};
    if (force) args.push_back("-F");
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "hot.tadah"));
    CHECK(contains(rep, "no structures after loading"));
    CHECK_FALSE(contains(rep, "force weight 0"));
    CHECK_FALSE(contains(rep, "force priority 0"));
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
  }
}

/* Pins: the help example of `tadah data merge`, '-d db1.tadah db2.tadah -o
 * merged.tadah', merges the two files.
 * Before the fix: -d was registered twice (as a key and in the input group),
 * so every command-line merge exited 106 ("Exactly 1 option from
 * [-t,--task,-d,--dbfile] is required"). */
TEST_CASE("Subcommand: data merge merges its -d files",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("merge_example");
  write_numbered_dataset("db1.tadah", 2);
  { std::ofstream os("db2.tadah"); os << dataset_entry("T1", {"Na 0 0 0"}); }
  const CliRun r = run_tadah({"tadah", "data", "merge", "-d", "db1.tadah", "db2.tadah",
                              "-o", "merged.tadah"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(dataset_labels("merged.tadah") == std::vector<std::string>{"S1", "S2", "T1"});
}

/* Pins: `tadah data dedup` without --threshold (as the help examples were
 * written) exits non-zero without writing the output file, and the report
 * says that --threshold is needed (it names "--threshold"), not the
 * internal "Key not found".
 * Before the fix: "Key not found in the Context object: THRESHOLD",
 * status 1, so the "--threshold" and "Key not found" CHECKs failed. */
TEST_CASE("Subcommand: data dedup without --threshold says it needs "
          "--threshold",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("dedup_nothreshold");
  {
    std::ofstream os("db.tadah");
    os << dataset_entry("T1", {"Na 0 0 0", "Cl 2.5 2.5 2.5"})
       << dataset_entry("T2", {"Na 0 0 0", "Cl 2.5 2.5 2.5"});
  }
  const CliRun r = run_tadah({"tadah", "data", "dedup", "-d", "db.tadah",
                              "-o", "out.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status != 0);
  CHECK_FALSE(std::filesystem::exists("out.tadah"));
  CHECK(contains(rep, "--threshold"));
  CHECK_FALSE(contains(rep, "Key not found"));
  CHECK(contains(rep, "at which two atom positions count as equal, such as "
                      "--threshold 1e-6\n"));
  CHECK_FALSE(contains(rep, "e.g."));
}

/* Pins: tadah analysis dataset_stats says what it lacks: with a -c
 * configuration without an RCUT2B or RCUTMB line or a DESCRIPTOR block,
 * and -d, "analysis dataset_stats: no cutoff: the statistics take the
 * largest cutoff of a configuration given with -c (RCUT2B, RCUTMB or the
 * cutoff RADIUS of a DESCRIPTOR block), and no line gives one (--dbfile
 * and --structure give none)"; with a -c
 * configuration of "RCUT2B 0" "analysis dataset_stats: the cutoff of the
 * statistics is the largest RCUT2B or RCUTMB value, 0, which is not above
 * 0", before the data are read (its DBFILE line names absent.tadah, a file
 * that does not exist); with a -c configuration without DBFILE or STRUCTURE
 * "analysis dataset_stats: no structures loaded: the configuration has no
 * DBFILE or STRUCTURE line"; with -c and -d of a file of no structure
 * "analysis dataset_stats: no structures loaded: the datasets of DBFILE
 * (empty.tadah) hold no structure". Each exits 1 and writes no report.
 * Before the fix: "... RCUTMAX is not set or <= 0. Set at least one of
 * RCUT2B / RCUTMB in your config so the audit cutoff is well-defined." and
 * "... no structures loaded — provide at least one DBFILE or STRUCTURE.",
 * and, for the configuration of "RCUT2B 0", "DBFILE does not exist:
 * absent.tadah" (the data were read before the cutoff was checked).
 * Before the fix that names only what the input accepts: "... RCUTMAX is
 * not set or <= 0; an RCUT2B or RCUTMB line in the configuration (-c) sets
 * it" with -d, which -c could not join, and "... no structures loaded; a
 * DBFILE or STRUCTURE line in the configuration, --dbfile or --structure
 * gives them" with -c, which --dbfile and --structure could not join: the
 * four checks of the messages fail.
 * Before the fix that lets -c join -d and -s: the first and the fourth
 * command lines (then -d alone, without the -c) are refused, "--dbfile
 * excludes --config" (status 108): their two checks fail; the second
 * reads the DBFILE of the configuration before its cutoff is checked,
 * "DBFILE does not exist: absent.tadah" (status 1): its check of the
 * message fails. (-d without -c is refused on the command line since that
 * fix, "--dbfile requires --config", before the data are read.)
 * Before the fix that takes the cutoff RADIUS of a DESCRIPTOR block as a
 * cutoff of the configuration: the first message named RCUT2B and RCUTMB
 * alone, "... no cutoff: the statistics take the largest RCUT2B or RCUTMB
 * value of a configuration given with -c as their cutoff, and no line gives
 * one ...": its check fails. */
TEST_CASE("Subcommand: analysis dataset_stats names what it lacks and "
          "what its input accepts",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_lacks");
  std::ofstream("db.tadah") << dataset_entry("T1", {"Na 0 0 0",
                                                    "Cl 2.5 2.5 2.5"});
  std::ofstream("stats.config") << "RCUT2B 4.0\n";
  std::ofstream("nocut.config") << "DBFILE db.tadah\n";
  std::ofstream("zero.config") << "RCUT2B 0\nDBFILE absent.tadah\n";
  std::ofstream("empty.tadah") << "";
  for (const auto& [args, message] :
       std::vector<std::pair<std::vector<std::string>, std::string>>{
           {{"tadah", "analysis", "dataset_stats", "-c", "nocut.config",
             "-d", "db.tadah", "-o", "st.tadah"},
            "analysis dataset_stats: no cutoff: the statistics take the "
            "largest cutoff of a configuration given with -c (RCUT2B, RCUTMB "
            "or the cutoff RADIUS of a DESCRIPTOR block), and no line gives "
            "one (--dbfile and --structure give none)"},
           {{"tadah", "analysis", "dataset_stats", "-c", "zero.config", "-o",
             "st.tadah"},
            "analysis dataset_stats: the cutoff of the statistics is the "
            "largest RCUT2B or RCUTMB value, 0, which is not above 0"},
           {{"tadah", "analysis", "dataset_stats", "-c", "stats.config", "-o",
             "st.tadah"},
            "analysis dataset_stats: no structures loaded: the configuration "
            "has no DBFILE or STRUCTURE line"},
           {{"tadah", "analysis", "dataset_stats", "-c", "stats.config",
             "-d", "empty.tadah", "-o", "st.tadah"},
            "analysis dataset_stats: no structures loaded: the datasets of "
            "DBFILE (empty.tadah) hold no structure"}}) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    std::string line;
    for (std::size_t i = 3; i < args.size(); ++i) line += " " + args[i];
    INFO(line << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, message));
    CHECK_FALSE(std::filesystem::exists("st.tadah"));
  }
}

/* The four structures of the dedup cases: T1 = T2 = T3, and T4 (Cl at x =
 * 2.0 instead of 2.5). */
void write_dedup_dataset(const std::string& path) {
  std::ofstream os(path);
  for (const char* l : {"T1", "T2", "T3"})
    os << dataset_entry(l, {"Na 0 0 0", "Cl 2.5 2.5 2.5"});
  os << dataset_entry("T4", {"Na 0 0 0", "Cl 2.0 2.5 2.5"});
}

/* Pins: `tadah data dedup --threshold 1e-6` on T1 = T2 = T3 and a different
 * T4 (Cl at x = 2.0 instead of 2.5) keeps the first of the three equal
 * structures and T4: exactly T1, T4, in that order.
 * Before the fix: the prune removed the first index of every duplicate pair
 * ((1,2), (1,3), (2,3)), so index 1 was removed three times and the later
 * structures shifted into it: "Removed: 3", only T4 kept. */
TEST_CASE("Subcommand: data dedup keeps the first of three equal structures",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("dedup_triple");
  write_dedup_dataset("db.tadah");
  const CliRun r = run_tadah({"tadah", "data", "dedup", "-d", "db.tadah",
                              "-o", "out.tadah", "--threshold", "1e-6"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("out.tadah"));
  CHECK(dataset_labels("out.tadah") == std::vector<std::string>{"T1", "T4"});
}

/* Pins: at the default verbosity each command of tadah data that writes a
 * dataset prints, after its output is written, one line on standard output
 * of what it read and wrote, and at -v 0 none. Of db.tadah (T1 = T2 = T3
 * and T4) and d.tadah (its dedup, T1 and T4):
 * - convert of OUTCAR_1 (3 structures, its cut last step skipped): "tadah
 *   data convert: 1 file read, 3 structures written to c.tadah";
 * - dedup of db.tadah: "4 structures read, 2 duplicates removed, 2
 *   structures written to d.tadah"; --merge of db.tadah twice: "8 ..., 6
 *   ..., 2 ... dm.tadah"; of db.tadah and d.tadah to two files: "6 ..., 4
 *   ..., 2 structures written to d1.tadah and 0 to d2.tadah";
 * - balance of db.tadah: "4 of 4 structures shifted, 4 structures written
 *   to b.tadah"; of both, --index 2,5 (the second of db.tadah and the first
 *   of d.tadah): "2 of 6 structures shifted, 4 structures written to
 *   b1.tadah and 2 to b2.tadah";
 * - sample --uniform 2: "2 of 4 structures written to s.tadah";
 * - merge of both: "6 structures written to m.tadah";
 * - split --even into three: "2 structures written to p1.tadah, 1 to
 *   p2.tadah and 1 to p3.tadah".
 * Before the fix: each line was at INFO (VERBOSE 2) or missing (convert,
 * balance, merge, split and dedup --merge gave no count at any verbosity):
 * none printed. */
TEST_CASE("Subcommand: each data command that writes a dataset says what it "
          "read and wrote",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("data_result_lines");
  write_dedup_dataset("db.tadah");
  const std::string outcar =
      std::string(TADAH_MLIP_TESTS_DATA_DIR) + "/valid_outcars/OUTCAR_1";
  const std::vector<std::pair<std::vector<std::string>, std::string>> runs = {
      {{"convert", "--dft-file", outcar, "-o", "c.tadah"},
       "tadah data convert: 1 file read, 3 structures written to c.tadah\n"},
      {{"dedup", "-d", "db.tadah", "-o", "d.tadah", "--threshold", "1e-6"},
       "tadah data dedup: 4 structures read, 2 duplicates removed, 2 "
       "structures written to d.tadah\n"},
      {{"dedup", "-d", "db.tadah", "db.tadah", "--merge", "-o", "dm.tadah",
        "--threshold", "1e-6"},
       "tadah data dedup: 8 structures read, 6 duplicates removed, 2 "
       "structures written to dm.tadah\n"},
      {{"dedup", "-d", "db.tadah", "d.tadah", "-o", "d1.tadah", "d2.tadah",
        "--threshold", "1e-6"},
       "tadah data dedup: 6 structures read, 4 duplicates removed, 2 "
       "structures written to d1.tadah and 0 to d2.tadah\n"},
      {{"balance", "-d", "db.tadah", "--eshift", "Na", "-1", "Cl", "-2", "-o",
        "b.tadah"},
       "tadah data balance: 4 of 4 structures shifted, 4 structures written "
       "to b.tadah\n"},
      {{"balance", "-d", "db.tadah", "d.tadah", "--eshift", "Na", "-1", "Cl",
        "-2", "--index", "2,5", "-o", "b1.tadah", "b2.tadah"},
       "tadah data balance: 2 of 6 structures shifted, 4 structures written "
       "to b1.tadah and 2 to b2.tadah\n"},
      {{"sample", "-d", "db.tadah", "-o", "s.tadah", "--uniform", "2"},
       "tadah data sample: 2 of 4 structures written to s.tadah\n"},
      {{"merge", "-d", "db.tadah", "d.tadah", "-o", "m.tadah"},
       "tadah data merge: 6 structures written to m.tadah\n"},
      {{"split", "-d", "db.tadah", "-o", "p1.tadah", "p2.tadah", "p3.tadah",
        "--even"},
       "tadah data split: 2 structures written to p1.tadah, 1 to p2.tadah "
       "and 1 to p3.tadah\n"}};
  for (const auto& [command, line] : runs) {
    std::vector<std::string> args{"tadah", "data"};
    args.insert(args.end(), command.begin(), command.end());
    const CliRun r = run_tadah(args);
    INFO(command[0] << ": status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(contains(r.out, line));
    args.insert(args.end(), {"-v", "0"});
    const CliRun quiet = run_tadah(args);
    INFO("-v 0: status " << quiet.status << "\n" << reported(quiet));
    REQUIRE(quiet.status == 0);
    CHECK_FALSE(contains(reported(quiet), "tadah data " + command[0] + ":"));
  }
  CHECK(dataset_labels("d.tadah") == std::vector<std::string>{"T1", "T4"});
}

/* @p distinct one-atom structures S1, S2, ..., each with Na at its own x
 * (0.003 A apart) in the cell of dataset_entry(), then @p copies copies of
 * S1, S2, ..., labelled C1, C2, .... */
void write_one_atom_dataset(const std::string& path, std::size_t distinct,
                            std::size_t copies) {
  std::ofstream os(path);
  const auto na = [](std::size_t k) {
    return "Na " + std::to_string(0.003 * static_cast<double>(k)) + " 0 0";
  };
  for (std::size_t k = 0; k < distinct; ++k)
    os << dataset_entry("S" + std::to_string(k + 1), {na(k)});
  for (std::size_t k = 0; k < copies; ++k)
    os << dataset_entry("C" + std::to_string(k + 1), {na(k)});
}

/* The structures done and the percentage of each progress line of tadah
 * data dedup in @p out, "tadah data dedup: <k> of <total> structures,
 * <p>% of the comparisons, <time>", in order; each line that starts with
 * "tadah data dedup: <k> of " is checked against that form. */
std::vector<std::pair<std::size_t, std::size_t>> dedup_progress(
    const std::string& out, std::size_t total) {
  static const std::regex form(
      R"(tadah data dedup: (\d+) of (\d+) structures, (\d+)% of the )"
      R"(comparisons, (\d+ h )?(\d+ min )?\d+ s)");
  static const std::regex start(R"(tadah data dedup: \d+ of .*)");
  std::vector<std::pair<std::size_t, std::size_t>> lines;
  std::istringstream in(out);
  for (std::string l; std::getline(in, l);) {
    if (!std::regex_match(l, start)) continue;
    INFO(l);
    std::smatch m;
    REQUIRE(std::regex_match(l, m, form));
    CHECK(std::stoul(m[2].str()) == total);
    lines.emplace_back(std::stoul(m[1].str()), std::stoul(m[3].str()));
  }
  return lines;
}

/* Pins: `tadah data dedup --threshold 1e-6` of 1410 distinct one-atom
 * structures and copies of the first five (1415 structures, at most
 * 1415 * 1414 / 2 = 1000405 comparisons, the fewest structures of a
 * million) prints at the default verbosity, before its result line, ten
 * progress lines "tadah data dedup: <k> of 1415 structures, <p>% of the
 * comparisons, <time>": k = 448, 634, 776, 896, 1001, 1097, 1184, 1266,
 * 1343 and 1415, the first k whose k(k-1)/2 comparisons reach p = 10, 20,
 * ..., 100% of them. It keeps S1 to S1410, and its result line is "1415
 * structures read, 5 duplicates removed, 1410 structures written to
 * d.tadah". The same run at -v 0, 1414 distinct structures (998991
 * comparisons) and the four structures of write_dedup_dataset() print no
 * progress line.
 * Before the change: no run printed a progress line (the run of 1415
 * structures fails). */
TEST_CASE("Subcommand: data dedup of a million comparisons or more prints "
          "its progress",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("dedup_progress");
  write_one_atom_dataset("db.tadah", 1410, 5);
  const std::vector<std::string> args{"tadah", "data", "dedup", "-d",
                                      "db.tadah", "-o", "d.tadah",
                                      "--threshold", "1e-6"};
  const CliRun r = run_tadah(args);
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  const std::string result =
      "tadah data dedup: 1415 structures read, 5 duplicates removed, 1410 "
      "structures written to d.tadah\n";
  CHECK(contains(r.out, result));
  CHECK(dedup_progress(r.out, 1415) ==
        std::vector<std::pair<std::size_t, std::size_t>>{
            {448, 10}, {634, 20}, {776, 30}, {896, 40}, {1001, 50},
            {1097, 60}, {1184, 70}, {1266, 80}, {1343, 90}, {1415, 100}});
  CHECK(r.out.find("tadah data dedup: 1415 of 1415 structures") <
        r.out.find(result));
  std::vector<std::string> kept;
  for (std::size_t k = 1; k <= 1410; ++k)
    kept.push_back("S" + std::to_string(k));
  CHECK(dataset_labels("d.tadah") == kept);

  std::vector<std::string> quiet_args = args;
  quiet_args.insert(quiet_args.end(), {"-v", "0"});
  const CliRun quiet = run_tadah(quiet_args);
  INFO("-v 0: status " << quiet.status << "\n" << reported(quiet));
  REQUIRE(quiet.status == 0);
  CHECK_FALSE(contains(reported(quiet), "tadah data dedup:"));

  write_one_atom_dataset("db1414.tadah", 1414, 0);
  const CliRun smaller =
      run_tadah({"tadah", "data", "dedup", "-d", "db1414.tadah", "-o",
                 "d1414.tadah", "--threshold", "1e-6"});
  INFO("1414 structures: status " << smaller.status << "\n"
                                  << reported(smaller));
  REQUIRE(smaller.status == 0);
  CHECK(contains(smaller.out, "tadah data dedup: 1414 structures read, 0 "
                              "duplicates removed, 1414 structures written "
                              "to d1414.tadah\n"));
  CHECK(dedup_progress(smaller.out, 1414).empty());
  CHECK_FALSE(contains(smaller.out, "of the comparisons"));

  write_dedup_dataset("db4.tadah");
  const CliRun four = run_tadah({"tadah", "data", "dedup", "-d", "db4.tadah",
                                 "-o", "d4.tadah", "--threshold", "1e-6"});
  INFO("4 structures: status " << four.status << "\n" << reported(four));
  REQUIRE(four.status == 0);
  CHECK(contains(four.out, "tadah data dedup: 4 structures read"));
  CHECK_FALSE(contains(four.out, "of the comparisons"));
}

/* Pins: tadah data convert of a vasprun.xml cut inside its first
 * calculation (the first 700 lines of vasprun_2.xml; calculation 1 spans
 * lines 675-979) exits 1 with "tadah data convert: no structure read from
 * cut.xml; c.tadah is not written", after the reader's WARNING, and writes
 * no file; of two such files it names both ("from cut.xml and cut2.xml");
 * beside OUTCAR_1 (3 structures) the run goes on, keeps the WARNING of
 * cut.xml and writes the 3 structures ("2 files read, 3 structures written
 * to c.tadah").
 * Before the fix: exit 0 and an empty c.tadah. */
TEST_CASE("Subcommand: data convert refuses files that give no structure",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("convert_no_structure");
  const std::string data = TADAH_MLIP_TESTS_DATA_DIR;
  {
    std::ifstream in(data + "/valid_vaspruns/vasprun_2.xml");
    std::ofstream out("cut.xml");
    std::string line;
    for (int n = 1; n <= 700 && std::getline(in, line); ++n) {
      if (n == 675) REQUIRE(line == " <calculation>");
      out << line << "\n";
    }
  }
  std::filesystem::copy_file("cut.xml", "cut2.xml");
  const std::string warning = "the file ends inside calculation 1";
  {
    const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file",
                                "cut.xml", "-o", "c.tadah"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(r.what ==
          "tadah data convert: no structure read from cut.xml; c.tadah is "
          "not written");
    CHECK(contains(reported(r), warning));
    CHECK_FALSE(std::filesystem::exists("c.tadah"));
  }
  {
    const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file",
                                "cut.xml", "cut2.xml", "-o", "c.tadah"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(r.what ==
          "tadah data convert: no structure read from cut.xml and cut2.xml; "
          "c.tadah is not written");
    CHECK_FALSE(std::filesystem::exists("c.tadah"));
  }
  const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file",
                              "cut.xml", data + "/valid_outcars/OUTCAR_1",
                              "-o", "c.tadah"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(reported(r), warning));
  CHECK(contains(r.out, "tadah data convert: 2 files read, 3 structures "
                        "written to c.tadah\n"));
  CHECK(dataset_labels("c.tadah").size() == 3);
}

/* Pins: tadah data convert labels each structure of a .castep file with the
 * file, as given to --dft-file, its first and last lines and its step, and
 * tadah data write -f lammps writes that label as the first line of the
 * data file: md_stress.castep, given as run/md.castep, gives the four MD
 * steps 0-3, lines 139-511, 517-716, 725-913 and 922-1110.
 * Before the fix: the labels also held the reader's state, the kind of
 * run, the stress switch and the lines of each block, and so did the first
 * line of the data file. */
TEST_CASE("Subcommand: data convert labels a .castep structure by its file, "
          "lines and step, and data write writes the label",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("convert_castep_label");
  std::filesystem::create_directories("run");
  std::filesystem::copy_file(std::string(TADAH_MLIP_TESTS_DATA_DIR) +
                                 "/valid_castep_castep/md_stress.castep",
                             "run/md.castep");
  const CliRun c = run_tadah({"tadah", "data", "convert", "--dft-file",
                              "run/md.castep", "-o", "md.tadah"});
  INFO("convert: status " << c.status << "\n" << reported(c));
  REQUIRE(c.status == 0);
  const std::vector<std::string> labels = {
      "File: run/md.castep Lines: (139 : 511) Step: 0",
      "File: run/md.castep Lines: (517 : 716) Step: 1",
      "File: run/md.castep Lines: (725 : 913) Step: 2",
      "File: run/md.castep Lines: (922 : 1110) Step: 3"};
  CHECK(dataset_labels("md.tadah") == labels);
  const CliRun w = run_tadah({"tadah", "data", "write", "-d", "md.tadah",
                              "-i", "2", "-o", "md.data", "-f", "lammps"});
  INFO("write: status " << w.status << "\n" << reported(w));
  REQUIRE(w.status == 0);
  std::ifstream data("md.data");
  std::string header;
  REQUIRE(std::getline(data, header));
  CHECK(header == labels[1]);
}

/* Pins: the summary of tadah data convert and the list of duplicates of
 * tadah data dedup, printed at -v 2, are printed at -v 3 and -v 4 too:
 * convert of OUTCAR_1 gives "Total number of configurations: 3"; dedup of
 * T1 = T2 = T3 and T4 gives "INFO: Duplicates found:" and two lines of a
 * pair, T2 and T3 each beside T1 (four " : #").
 * Before the fix: both tested the level for INFO alone, so -v 3 and -v 4
 * printed neither. */
TEST_CASE("Subcommand: data convert and dedup print at -v 3 and -v 4 what "
          "they print at -v 2",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("data_verbose_above_info");
  write_dedup_dataset("db.tadah");
  const std::string outcar =
      std::string(TADAH_MLIP_TESTS_DATA_DIR) + "/valid_outcars/OUTCAR_1";
  for (const char* v : {"2", "3", "4"}) {
    const CliRun c = run_tadah({"tadah", "data", "convert", "--dft-file",
                                outcar, "-o", "c.tadah", "-v", v});
    INFO("convert -v " << v << ": status " << c.status << "\n"
                       << reported(c));
    CHECK(c.status == 0);
    CHECK(contains(c.out, "Total number of configurations: 3\n"));
    const CliRun d = run_tadah({"tadah", "data", "dedup", "-d", "db.tadah",
                                "-o", "d.tadah", "--threshold", "1e-6", "-v",
                                v});
    INFO("dedup -v " << v << ": status " << d.status << "\n"
                     << reported(d));
    CHECK(d.status == 0);
    CHECK(contains(d.out, "INFO: Duplicates found:\n"));
    std::size_t pairs = 0;
    for (std::size_t at = d.out.find(" : #"); at != std::string::npos;
         at = d.out.find(" : #", at + 1))
      ++pairs;
    CHECK(pairs == 4);
  }
}

/* Pins: `tadah data balance --eshift -5` shifts the energy of each
 * structure by -5 eV per atom and writes the priorities of the data file
 * as they are: of B1 (priorities 1 1 1, -11.5 eV) and B2 (1 0 0, no forces
 * or stress data, -11.4 eV), two atoms each, the output has B1 at -1.5 eV
 * with 1 1 1 and B2 at -1.4 eV with 1 0 0. The options of the retired
 * rescaling, --rescale, --threshold, --force (-F) and --stress (-S), are
 * refused: each exits non-zero, naming the option and why ("tadah data
 * balance shifts energies only"), without writing the output.
 * Before the fix: --rescale replaced the priorities by inverse magnitudes
 * (B1's fweight 1/0.2 and sweight 1/sqrt(3 * 0.01^2), B2's 0 kept), so the
 * runs with the four options exited 0 and wrote the output; then the
 * command line refused them as unknown options ("The following argument
 * was not expected"). */
TEST_CASE("Subcommand: data balance shifts energies, keeps the priorities and "
          "refuses the options of the removed rescaling",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("balance_priorities");
  {
    std::ofstream os("db.tadah");
    os << "B1\n1 1 1\n-11.5\n3.3 0 0\n0 3.3 0\n0 0 3.3\n0.01 0 0\n0 0.01 0\n0 0 0.01\n"
          "Ta 0 0 0 0.1 0 0\nTa 1.65 1.65 1.65 -0.1 0 0\n\n"
       << "B2\n1 0 0\n-11.4\n3.31 0 0\n0 3.31 0\n0 0 3.31\n0 0 0\n0 0 0\n0 0 0\n"
          "Ta 0 0 0 0 0 0\nTa 1.655 1.655 1.655 0 0 0\n\n";
  }
  {
    const CliRun r = run_tadah({"tadah", "data", "balance", "-d", "db.tadah",
                                "-o", "out.tadah", "--eshift", "-5.0"});
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    tadah::core::PeriodicTable::initialize();
    tadah::mlip::StructureDB db;
    db.add("out.tadah");
    REQUIRE(db.size() == 2);
    CHECK(db(0).energy == Approx(-1.5).margin(1e-12));
    CHECK(db(1).energy == Approx(-1.4).margin(1e-12));
    CHECK(db(0).eweight == 1.0);
    CHECK(db(0).fweight == 1.0);
    CHECK(db(0).sweight == 1.0);
    CHECK(db(1).eweight == 1.0);
    CHECK(db(1).fweight == 0.0);
    CHECK(db(1).sweight == 0.0);
  }
  const std::vector<std::vector<std::string>> removed = {
      {"--rescale"}, {"--threshold", "0.1"}, {"--force"}, {"-F"},
      {"--stress"}, {"-S"}};
  for (const auto& option : removed) {
    std::filesystem::remove("out2.tadah");
    std::vector<std::string> args = {"tadah", "data", "balance", "-d",
                                     "db.tadah", "-o", "out2.tadah",
                                     "--eshift", "-5.0"};
    args.insert(args.end(), option.begin(), option.end());
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(option[0] << ": status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(contains(rep, option[0]));
    CHECK(contains(rep, "tadah data balance shifts energies only"));
    CHECK_FALSE(std::filesystem::exists("out2.tadah"));
  }
}

/* Pins: `tadah data dedup` on two copies of a structure whose cell block
 * is all zeros exits 1 without writing the output, and the report names
 * the file, the structure and the singular cell.
 * Before the fix: no atom matched through the NaN inverse cell, so it
 * exited 0 and kept both copies, silently. */
TEST_CASE("Subcommand: data dedup refuses a structure with a singular cell",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("dedup_singular");
  {
    std::ofstream os("db.tadah");
    for (const char* l : {"Z1", "Z2"})
      os << l << "\n1 1 1\n-1.0 0.0\n0 0 0\n0 0 0\n0 0 0\n"
         << "0 0 0\n0 0 0\n0 0 0\n"
         << "Ta 0 0 0 0 0 0\nTa 1.5 1.5 1.5 0 0 0\n\n";
  }
  const CliRun r = run_tadah({"tadah", "data", "dedup", "-d", "db.tadah",
                              "-o", "out.tadah", "--threshold", "1e-6"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK_FALSE(std::filesystem::exists("out.tadah"));
  CHECK(contains(rep, "db.tadah"));
  CHECK(contains(rep, "singular"));
  CHECK(contains(rep, "Z1"));
}

/* Pins: `tadah data dedup --threshold 1e-6` matches atoms independently of
 * their order, periodically, and each atom at most once. Of
 *   S1 = [Na (0,0,0), Cl (2.5,2.5,2.5)],
 *   S2 = S1 with Cl listed first,
 *   S3 = S1 with Na stored at x + a0 = (5,0,0),
 *   F1 = [Na, Na (coincident), Cl], F2 = [Na, Na (coincident), K elsewhere],
 * it keeps exactly S1, F1, F2: S2 and S3 are copies of S1, and F1 and F2
 * differ.
 * Before the fix: is_the_same depended on the atom order and ignored the
 * cell, and counted the coincident Na of F2 twice; so S2 and S3 were kept
 * and F1 was removed as a duplicate of F2: S1, S2, S3, F2. */
TEST_CASE("Subcommand: data dedup removes copies with the atoms in another "
          "order or as a periodic image, and not coincident-atom look-alikes",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("dedup_perm");
  {
    std::ofstream os("db.tadah");
    os << dataset_entry("S1", {"Na 0 0 0", "Cl 2.5 2.5 2.5"})
       << dataset_entry("S2", {"Cl 2.5 2.5 2.5", "Na 0 0 0"})
       << dataset_entry("S3", {"Na 5.0 0 0", "Cl 2.5 2.5 2.5"})
       << dataset_entry("F1", {"Na 0 0 0", "Na 0 0 0", "Cl 2.5 2.5 2.5"})
       << dataset_entry("F2", {"Na 0 0 0", "Na 0 0 0", "K 1.0 1.0 1.0"});
  }
  const CliRun r = run_tadah({"tadah", "data", "dedup", "-d", "db.tadah",
                              "-o", "out.tadah", "--threshold", "1e-6"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("out.tadah"));
  CHECK(dataset_labels("out.tadah") ==
        std::vector<std::string>{"S1", "F1", "F2"});
}

/* ---- the [coincident] cases ---------------------------------------------
 *
 * NNFinder refuses a structure with two atoms at one position, naming the
 * structure and the atoms. `tadah predict`, `tadah train` and `tadah hpo`
 * build their neighbour lists before they predict, train or evaluate, so
 * each stops there with that message. */

namespace {

/* A bcc Ta structure and "Ta3 coincident", whose atoms 1 and 3 are both at
 * the origin (5 A cubes, see dataset_entry). */
std::string coincident_dataset() {
  return dataset_entry("bcc Ta", {"Ta 0 0 0", "Ta 2.5 2.5 2.5"}) +
         dataset_entry("Ta3 coincident",
                       {"Ta 0 0 0", "Ta 2.5 2.5 2.5", "Ta 0 0 0"});
}

/* `rep` names the structure (`which`, e.g. "structure 2 of 2", and its
 * label) and the atoms, as NNFinder's refusal does. */
void check_names_coincident(const std::string& rep, const std::string& which) {
  CHECK(contains(rep, which));
  CHECK(contains(rep, "'Ta3 coincident'"));
  CHECK(contains(rep, "atoms 1 and 3 (Ta, Ta)"));
  CHECK(contains(rep, "same position"));
}

}  // namespace

/* Pins: `tadah predict` with a fixed pair potential (kPairPotential) on a
 * dataset whose second structure has two Ta atoms at the same position exits
 * 1 without writing energy.pred, and the report names the structure
 * ("structure 2 of 2", 'Ta3 coincident') and the atoms ("atoms 1 and 3 (Ta,
 * Ta)", "same position"); with -F -S and without them.
 * Before the fix: both runs exited 0 and wrote energy.pred (with -F -S the
 * structure's forces and stresses were nan; without them its energy was a
 * number), and nothing named the structure, so every CHECK failed. */
TEST_CASE("Subcommand: predict refuses a structure with two atoms at the same "
          "position, naming it",
          "[TadahCLI][predict][coincident]") {
  ScratchCwd cwd("predict_coincident");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("db.tadah") << coincident_dataset();
  for (const bool with_fs : {true, false}) {
    INFO("-F -S: " << with_fs);
    for (const char* f : {"energy.pred", "forces.pred", "stress.pred"})
      std::filesystem::remove(f);
    std::vector<std::string> args = {"tadah", "predict", "-p", "pot.tadah",
                                     "-d", "db.tadah"};
    if (with_fs) {
      args.push_back("-F");
      args.push_back("-S");
    }
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
    check_names_coincident(rep, "structure 2 of 2");
  }
}

/* Pins: `tadah train` on the same dataset exits 1 without writing the
 * potential, and the report names the structure and the atoms, both when
 * the fit uses forces and stresses (FORCE/STRESS true in the OBJECTIVE
 * block of the configuration's FITMODE block) and in an energy-only fit
 * (FORCE/STRESS false).
 * Before the fix: with FORCE/STRESS true, exit 1 with only a LAPACK error
 * naming no structure (here "On entry to DLASCL parameter number 4 had an
 * illegal value" and "Error in DGELSD: info = 4"; with MKL "Parameter 4 was
 * incorrect on entry to DGELSD", info = -4), so the four name CHECKs failed; energy-only, exit 0 and
 * pot.tadah written, fitted to the unphysical structure (the D2_BP energy is
 * finite at r = 0), so every CHECK failed. */
TEST_CASE("Subcommand: train refuses a structure with two atoms at the same "
          "position, naming it",
          "[TadahCLI][train][coincident]") {
  ScratchCwd cwd("train_coincident");
  std::ofstream("db.tadah") << coincident_dataset();
  for (const bool with_fs : {true, false}) {
    INFO("FORCE/STRESS " << (with_fs ? "true" : "false"));
    std::filesystem::remove("pot.tadah");
    write_plain_fit(
        "config",
        std::string("ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
                    "TYPE2B D2_BP 5 5 Ta Ta\n"
                    "CGRID2B 0.3 0.6 1.0 1.4 1.8\nSGRID2B 2.0 2.7 3.4 4.2 5.0\n"
                    "RCTYPE2B Cut_PT\nRCUT2B 5.0\n"
                    "BIAS false\nNORM false\n"
                    "MODEL M_BLR BF_Linear\n"
                    "\n"
                    "FITMODE\n"
                    "    VERBOSE 0\n"
                    "    DATA\n"
                    "        DBFILE db.tadah\n"
                    "    ENDDATA\n"
                    "    STAGE1\n"
                    "        OBJECTIVE\n") +
            (with_fs ? "            FORCE true\n"
                       "            STRESS true\n"
                     : "            FORCE false\n"
                       "            STRESS false\n") +
            "            LAMBDA 1e-3\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            LIB TADAH\n"
            "            ALGO SVD\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE1\n"
            "ENDFITMODE\n");
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    check_names_coincident(rep, "structure 2 of 2");
  }
}

namespace {
/* A dataset of one structure, 'empty', with no atom line: a blank line
 * straight after its stress lines. */
const char* const kNoAtomsDb =
    "empty\n1 1 1\n0.0\n3.3 0 0\n0 3.3 0\n0 0 3.3\n0 0 0\n0 0 0\n0 0 0\n\n";

/* `rep` names the dataset none.db, the structure (its position and its label
 * 'empty') and the missing atom line. */
void check_names_no_atoms(const std::string& rep) {
  CHECK(contains(rep, "none.db"));
  CHECK(contains(rep, "structure 1"));
  CHECK(contains(rep, "'empty'"));
  CHECK(contains(rep, "no atom line"));
}
}  // namespace

/* Pins: `tadah predict -p pot.tadah -d none.db -o e.pred`, with and without
 * -A, exits 1 on a structure without an atom line (kNoAtomsDb), naming
 * none.db, the structure and the missing atom line, and writes no e.pred.
 * Before the fix: exit 0, and e.pred held -nan as the true and the predicted
 * energy per atom (with -A the metrics were -nan too). */
TEST_CASE("Subcommand: predict refuses a structure without an atom line, "
          "naming it",
          "[TadahCLI][predict][no-atoms]") {
  ScratchCwd cwd("predict_no_atoms");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("none.db") << kNoAtomsDb;
  for (const bool analyse : {false, true}) {
    INFO("-A: " << analyse);
    std::filesystem::remove("e.pred");
    std::vector<std::string> args = {"tadah", "predict", "-p", "pot.tadah",
                                     "-d", "none.db", "-o", "e.pred"};
    if (analyse) args.push_back("-A");
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("e.pred"));
    check_names_no_atoms(rep);
  }
}

/* Pins: `tadah train` of a plain fit whose dataset is none.db (kNoAtomsDb),
 * with and without an ATOM line, exits 1 without writing the potential,
 * naming none.db, the structure and the missing atom line.
 * Before the fix: exit 1 with "the design matrix holds a value that is not
 * finite (nan or inf)", which named neither the structure nor the cause (with
 * the ATOM line: the ATOM line refused for elements the datasets lack). */
TEST_CASE("Subcommand: train refuses a structure without an atom line, "
          "naming it",
          "[TadahCLI][train][no-atoms]") {
  ScratchCwd cwd("train_no_atoms");
  std::ofstream("none.db") << kNoAtomsDb;
  for (const bool atom_line : {false, true}) {
    INFO("ATOM line: " << atom_line);
    std::filesystem::remove("pot.tadah");
    write_plain_fit(
        "config",
        std::string(atom_line ? "ATOM Ta\nWATOM 1\n" : "") +
            "INIT2B true\nINITMB false\n"
            "TYPE2B D2_BP 5 5 Ta Ta\n"
            "CGRID2B 0.3 0.6 1.0 1.4 1.8\nSGRID2B 2.0 2.7 3.4 4.2 5.0\n"
            "RCTYPE2B Cut_PT\nRCUT2B 5.0\n"
            "BIAS false\nNORM false\n"
            "MODEL M_BLR BF_Linear\n"
            "\n"
            "FITMODE\n"
            "    VERBOSE 0\n"
            "    DATA\n"
            "        DBFILE none.db\n"
            "    ENDDATA\n"
            "    STAGE1\n"
            "        OBJECTIVE\n"
            "            FORCE false\n"
            "            STRESS false\n"
            "            LAMBDA 1e-3\n"
            "        ENDOBJECTIVE\n"
            "        SOLVER\n"
            "            LIB TADAH\n"
            "            ALGO SVD\n"
            "        ENDSOLVER\n"
            "    ENDSTAGE1\n"
            "ENDFITMODE\n");
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    check_names_no_atoms(rep);
    CHECK_FALSE(contains(rep, "design matrix"));
  }
}

namespace {
/* The configuration of a plain fit of a D2_BP pair potential on the dataset
 * db.tadah, whose TYPE2B line names the elements @p pair ("Ta Ta"); no ATOM
 * line: the elements are those of the dataset. */
std::string symbol_fit(const std::string& pair) {
  return "INIT2B true\nINITMB false\n"
         "TYPE2B D2_BP 5 5 " + pair + "\n"
         "CGRID2B 0.3 0.6 1.0 1.4 1.8\nSGRID2B 2.0 2.7 3.4 4.2 5.0\n"
         "RCTYPE2B Cut_PT\nRCUT2B 5.0\n"
         "BIAS false\nNORM false\n"
         "MODEL M_BLR BF_Linear\n"
         "\n"
         "FITMODE\n"
         "    VERBOSE 0\n"
         "    DATA\n"
         "        DBFILE db.tadah\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE false\n"
         "            STRESS false\n"
         "            LAMBDA 1e-3\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO SVD\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* A dataset of two structures: S1, two Ta atoms; S2, a Ta atom and the atom
 * line '@p symbol 2.5 2.5 2.5 0 0 0'. */
std::string dataset_with_symbol(const std::string& symbol) {
  return dataset_entry("S1", {"Ta 0 0 0", "Ta 2.5 2.5 2.5"}) +
         dataset_entry("S2", {"Ta 0 0 0", symbol + " 2.5 2.5 2.5"});
}
}  // namespace

/* Pins: on the dataset db.tadah whose structure 2, 'S2', holds the atom line
 * 'Xx 2.5 2.5 2.5 0 0 0' (resp. 'ta ...'), `tadah train` of a plain fit,
 * `tadah predict -p pair.tadah -d db.tadah` and `tadah data print -d
 * db.tadah` each exit 1 with the one message (train writes no potential):
 *   "DBFILE db.tadah: structure 2: structure 'S2': the atom line 'Xx 2.5 2.5
 *    2.5 0 0 0' starts with 'Xx', which is not an element symbol"
 * and for 'ta' the same, ending with "; element symbols are case-sensitive,
 * and 'Ta' differs from 'ta' only in letter case"; 'Xx' gets no such clause.
 * Before the fix: train exited 1 with "Unknown symbol: Xx" (resp. "Unknown
 * symbol: ta"), naming neither the dataset nor the structure nor the line,
 * and predict and data print gave the message without the clause for 'ta'. */
TEST_CASE("Subcommand: train, predict and data print refuse an atom line "
          "whose symbol names no element, naming the dataset, the structure "
          "and the line",
          "[TadahCLI][train][element-symbol]") {
  ScratchCwd cwd("train_element_symbol");
  std::ofstream("pair.tadah") << kPairPotential;
  write_plain_fit("config", symbol_fit("Ta Ta"));
  for (const std::string symbol : {"Xx", "ta"}) {
    std::ofstream("db.tadah") << dataset_with_symbol(symbol);
    std::filesystem::remove("fit.tadah");
    const std::string expected =
        "DBFILE db.tadah: structure 2: structure 'S2': the atom line '" +
        symbol + " 2.5 2.5 2.5 0 0 0' starts with '" + symbol +
        "', which is not an element symbol" +
        (symbol == "ta" ? "; element symbols are case-sensitive, and 'Ta' "
                          "differs from 'ta' only in letter case"
                        : "");
    const std::vector<std::vector<std::string>> commands = {
        {"tadah", "train", "-c", "config", "-o", "fit.tadah"},
        {"tadah", "predict", "-p", "pair.tadah", "-d", "db.tadah", "-o",
         "e.pred"},
        {"tadah", "data", "print", "-d", "db.tadah"}};
    for (const auto& command : commands) {
      const CliRun r = run_tadah(command);
      const std::string rep = reported(r);
      INFO("the symbol " << symbol << ", tadah " << command[1] << ": status "
                         << r.status << "\n" << rep);
      CHECK(r.status == 1);
      CHECK(r.what == expected);
      CHECK_FALSE(contains(rep, "Unknown symbol"));
    }
    CHECK_FALSE(std::filesystem::exists("fit.tadah"));
  }
}

/* Pins: `tadah train` of a plain fit whose TYPE2B line names 'ta ta', on a
 * dataset of Ta, exits 1 without writing the potential, with "Unknown
 * symbol: ta; element symbols are case-sensitive, and 'Ta' differs from 'ta'
 * only in letter case"; with 'Xx Xx' it names Xx and gives no such clause.
 * Before the fix: "Unknown symbol: ta", the same as for Xx. */
TEST_CASE("Subcommand: train refuses an element of TYPE2B in another letter "
          "case, naming the element",
          "[TadahCLI][train][element-symbol]") {
  ScratchCwd cwd("train_type2b_letter_case");
  std::ofstream("db.tadah") << dataset_with_symbol("Ta");
  for (const std::string symbol : {"ta", "Xx"}) {
    std::filesystem::remove("fit.tadah");
    write_plain_fit("config", symbol_fit(symbol + " " + symbol));
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "fit.tadah"});
    const std::string rep = reported(r);
    INFO("TYPE2B ... " << symbol << " " << symbol << ": status " << r.status
                       << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("fit.tadah"));
    if (symbol == "ta") {
      CHECK(contains(rep, "Unknown symbol: ta; element symbols are "
                          "case-sensitive, and 'Ta' differs from 'ta' only "
                          "in letter case"));
    } else {
      CHECK(contains(rep, "Unknown symbol: Xx"));
      CHECK_FALSE(contains(rep, "case-sensitive"));
    }
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train` of a nested fit (that of write_frmse_fixture(),
 * written as one configuration) whose validation datasets, its DATA block
 * val, hold, after the two rattled Ta cells, a structure with two Ta atoms at
 * the same position stops at startup: exit 1, no evaluation (no stage2_loss.tadah,
 * no pot_nfp.tadah), and both the report and the journal (its startup ERROR)
 * name the structure ("structure 3 of 3", 'Ta3 coincident') and the atoms.
 * Before the fix: the host started and made its evaluation, so stage2_loss.tadah
 * was written; the structure's predicted forces were nan; nothing named the
 * structure. The stage2_loss.tadah CHECK and the name CHECKs failed. */
TEST_CASE("Subcommand: hpo: a validation structure with two atoms at the same "
          "position stops the run at startup, naming it",
          "[TadahCLI][solvers][coincident]") {
  ScratchCwd cwd("nfp_coincident");
  { std::ofstream os("val.db"); os << kRattledTaDb; }
  {
    std::ofstream os("config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  {
    std::ofstream os("val.db", std::ios::app);
    os << "Ta3 coincident\n1.0 1.0 1.0\n-0.30 0.0\n"
          "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 3.301\n"
          "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
          "Ta 0.0 0.0 0.0  0.0 0.0 0.0\n"
          "Ta 1.6505 1.6505 1.6505  0.0 0.0 0.0\n"
          "Ta 0.0 0.0 0.0  0.0 0.0 0.0\n\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
  const std::string journal = std::filesystem::exists("train.log")
                                  ? slurp("train.log")
                                  : std::string();
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep << "\ntrain.log:\n" << journal);
  CHECK(r.status == 1);
  CHECK_FALSE(std::filesystem::exists("stage2_loss.tadah"));
  CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
  check_names_coincident(rep, "structure 3 of 3");
  CHECK(contains(journal, "startup"));
  check_names_coincident(journal, "structure 3 of 3");
}
#endif  // TADAH_ENABLE_SOLVERS

namespace {

/* ---- helpers of the [analysis] dataset_stats case -------------------- */

/* The first line of `text` that contains `what`; empty when there is none. */
std::string first_line_with(const std::string& text, const std::string& what) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line))
    if (contains(line, what)) return line;
  return {};
}

/* The number written after "distance " in `line`; nullopt when there is no
 * such text or no number after it. */
std::optional<double> distance_after(const std::string& line) {
  const std::string key = "distance ";
  const auto p = line.find(key);
  if (p == std::string::npos) return std::nullopt;
  const char* begin = line.c_str() + p + key.size();
  char* end = nullptr;
  const double v = std::strtod(begin, &end);
  if (end == begin) return std::nullopt;
  return v;
}

/* The r_min of the element pair `a b` in a dataset_stats file
 * (TADAH_DATASTATS_V1: "<a> <b> n_pairs <n> r_min <x> r_max <y>"); nullopt
 * when the file has no such line. */
std::optional<double> stats_pair_r_min(const std::string& text,
                                       const std::string& a,
                                       const std::string& b) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::vector<std::string> tok;
    for (std::string t; ss >> t;) tok.push_back(t);
    if (tok.size() >= 6 && tok[0] == a && tok[1] == b &&
        tok[2] == "n_pairs" && tok[4] == "r_min")
      return std::strtod(tok[5].c_str(), nullptr);
  }
  return std::nullopt;
}

/* The n_pairs and r_max of the element pair `a b` in a dataset_stats file
 * (TADAH_DATASTATS_V1: "<a> <b> n_pairs <n> r_min <x> r_max <y>"); nullopt
 * when the file has no such line. */
std::optional<std::pair<long, double>> stats_pair_count_r_max(
    const std::string& text, const std::string& a, const std::string& b) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::vector<std::string> tok;
    for (std::string t; ss >> t;) tok.push_back(t);
    if (tok.size() >= 8 && tok[0] == a && tok[1] == b &&
        tok[2] == "n_pairs" && tok[6] == "r_max")
      return std::make_pair(std::strtol(tok[3].c_str(), nullptr, 10),
                            std::strtod(tok[7].c_str(), nullptr));
  }
  return std::nullopt;
}

}  // namespace

/* Pins: `tadah analysis dataset_stats -c <config> --close-contact 0.5`, the
 * help's -c route with the new option, lists on standard output every pair
 * of atoms closer than 0.5 A, by structure (1-based index and label), atoms
 * (1-based, with symbols) and distance, after the line "Atom pairs closer
 * than 0.5 A (CLOSE_CONTACT): <K>"; and the r_min it writes counts a pair
 * at distance 0. Of
 *   clean-Ta      Ta (0,0,0), Ta (2.5,2.5,2.5) in a 5 A cell (4.33 A apart),
 *   close-Ta      the same plus Ta (0.3,0,0): atoms 1 and 3 at 0.3 A,
 *   coincident-Ta the same plus Ta (0,0,0): atoms 1 and 3 at 0,
 * it lists exactly the pairs of structures 2 and 3.
 * Before the fix: there was no --close-contact option; the command line was
 * refused (CLI11 "The following arguments were not expected: --close-contact
 * 0.5", status 109) and nothing ran. The r_min check fails on its own while
 * the pair loop skips rij <= 0: r_min is then the 0.3 A pair. */
TEST_CASE("Subcommand: analysis dataset_stats --close-contact lists the "
          "close pairs, and r_min counts coincident atoms",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_close");
  {
    std::ofstream os("db.tadah");
    os << dataset_entry("clean-Ta", {"Ta 0 0 0", "Ta 2.5 2.5 2.5"})
       << dataset_entry("close-Ta",
                        {"Ta 0 0 0", "Ta 2.5 2.5 2.5", "Ta 0.3 0 0"})
       << dataset_entry("coincident-Ta",
                        {"Ta 0 0 0", "Ta 2.5 2.5 2.5", "Ta 0 0 0"});
  }
  { std::ofstream os("stats.cfg"); os << "DBFILE db.tadah\nRCUT2B 4.5\n"; }

  const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "stats.cfg", "-o", "stats.tadah",
                              "--close-contact", "0.5"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);

  CHECK(contains(r.out, "Atom pairs closer than 0.5 A (CLOSE_CONTACT): 2"));
  const std::string close = first_line_with(r.out, "structure 2 ('close-Ta'):");
  const std::string coinc =
      first_line_with(r.out, "structure 3 ('coincident-Ta'):");
  REQUIRE_FALSE(close.empty());
  REQUIRE_FALSE(coinc.empty());
  CHECK(contains(close, "atoms 1 and 3 (Ta, Ta)"));
  CHECK(contains(coinc, "atoms 1 and 3 (Ta, Ta)"));
  const auto r_close = distance_after(close);
  const auto r_coinc = distance_after(coinc);
  REQUIRE(r_close);
  REQUIRE(r_coinc);
  CHECK(*r_close == Approx(0.3).margin(1e-6));
  CHECK(*r_coinc == Approx(0.0).margin(1e-6));
  CHECK_FALSE(contains(r.out, "('clean-Ta')"));

  REQUIRE(std::filesystem::exists("stats.tadah"));
  const auto r_min = stats_pair_r_min(slurp("stats.tadah"), "Ta", "Ta");
  REQUIRE(r_min);
  CHECK(*r_min == 0.0);
}

/* Pins: `tadah analysis dataset_stats -c run.cfg -d ta.tadah -o st.tadah`,
 * where run.cfg has RCUT2B 5.5, a DBFILE line of nacl.tadah and a STRUCTURE
 * line of nacl.cif, exits 0 and writes the report that `-c ref.cfg -o
 * ref.tadah` writes (ref.cfg: RCUT2B 5.5 and DBFILE ta.tadah), byte for
 * byte: the statistics of the datasets of -d alone, at the cutoff of the
 * configuration. bcc-Ta (Ta at (0, 0, 0) and (2.5, 2.5, 2.5) in a 5 A
 * cube) gives one structure, elements Ta, and inside 5.5 A the 8
 * neighbours at 4.33 A and the 6 images at 5 A of each atom: 28 ordered
 * Ta-Ta pairs, r_max 5 (16 pairs at a cutoff of 4.5 A).
 * Before the fix: -c excluded -d; the command line was refused, "--dbfile
 * excludes --config" (status 108), and no report was written. */
TEST_CASE("Subcommand: analysis dataset_stats -c with -d gives the "
          "statistics of the datasets of -d at the cutoff of the "
          "configuration",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_c_d");
  std::ofstream("ta.tadah") << dataset_entry("bcc-Ta",
                                             {"Ta 0 0 0", "Ta 2.5 2.5 2.5"});
  std::ofstream("nacl.tadah") << dataset_entry("NaCl",
                                               {"Na 0 0 0", "Cl 2.5 2.5 2.5"});
  std::ofstream("nacl.cif") << kNaClP1Cif;
  std::ofstream("run.cfg")
      << "RCUT2B 5.5\nDBFILE nacl.tadah\nSTRUCTURE nacl.cif\n";
  std::ofstream("ref.cfg") << "RCUT2B 5.5\nDBFILE ta.tadah\n";

  const CliRun ref = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                                "ref.cfg", "-o", "ref.tadah"});
  INFO("reference: status " << ref.status << "\n" << reported(ref));
  REQUIRE(ref.status == 0);
  const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "run.cfg", "-d", "ta.tadah", "-o", "st.tadah"});
  INFO("-c run.cfg -d ta.tadah: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("st.tadah"));

  const std::string st = slurp("st.tadah");
  CHECK(st == slurp("ref.tadah"));
  CHECK(line_tokens(st, "n_structures") ==
        std::vector<std::string>{"n_structures", "1"});
  CHECK(line_tokens(st, "elements") ==
        std::vector<std::string>{"elements", "1", "Ta"});
  const auto tata = stats_pair_count_r_max(st, "Ta", "Ta");
  REQUIRE(tata);
  CHECK(tata->first == 28);
  CHECK(tata->second == Approx(5.0).margin(1e-12));
}

/* Pins: `tadah analysis dataset_stats -c run.cfg -s nacl.cif -o st.tadah`,
 * where run.cfg has RCUT2B 4.5 and a DBFILE line of ta.tadah, exits 0 and
 * writes the report that `-c ref.cfg -o ref.tadah` writes (ref.cfg: RCUT2B
 * 4.5 and STRUCTURE nacl.cif), byte for byte: the statistics of the
 * structures of -s alone, at the cutoff of the configuration, whose DBFILE
 * line is not read. The NaCl cell (4 x 5 x 6 A) gives one structure,
 * elements Cl Na, and inside 4.5 A the Na-Na pair of the cell's 4 A images
 * (2 ordered pairs, r_max 4), which a cutoff below 4 A would not hold.
 * Before the fix: -c excluded -s; the command line was refused,
 * "--structure excludes --config" (status 108), and no report was
 * written. */
TEST_CASE("Subcommand: analysis dataset_stats -c with -s gives the "
          "statistics of the structures of -s at the cutoff of the "
          "configuration, without its DBFILE",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_c_s");
  std::ofstream("ta.tadah") << dataset_entry("bcc-Ta",
                                             {"Ta 0 0 0", "Ta 2.5 2.5 2.5"});
  std::ofstream("nacl.cif") << kNaClP1Cif;
  std::ofstream("run.cfg") << "RCUT2B 4.5\nDBFILE ta.tadah\n";
  std::ofstream("ref.cfg") << "RCUT2B 4.5\nSTRUCTURE nacl.cif\n";

  const CliRun ref = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                                "ref.cfg", "-o", "ref.tadah"});
  INFO("reference: status " << ref.status << "\n" << reported(ref));
  REQUIRE(ref.status == 0);
  const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "run.cfg", "-s", "nacl.cif", "-o", "st.tadah"});
  INFO("-c run.cfg -s nacl.cif: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  REQUIRE(std::filesystem::exists("st.tadah"));

  const std::string st = slurp("st.tadah");
  CHECK(st == slurp("ref.tadah"));
  CHECK(line_tokens(st, "n_structures") ==
        std::vector<std::string>{"n_structures", "1"});
  CHECK(line_tokens(st, "elements") ==
        std::vector<std::string>{"elements", "2", "Cl", "Na"});
  const auto nana = stats_pair_count_r_max(st, "Na", "Na");
  REQUIRE(nana);
  CHECK(nana->first == 2);
  CHECK(nana->second == Approx(4.0).margin(1e-12));
}

/* Pins: `tadah analysis dataset_stats` with -d or -s and without -c, the
 * configuration that gives the cutoff, is refused on the command line,
 * before any data are read: "--dbfile requires --config" and "--structure
 * requires --config", for files that do not exist (absent.tadah,
 * absent.cif), which the refusal does not name; no report is written.
 * Before the fix: -d and -s ran without -c; the data were read first, so
 * the runs stopped at the missing files, "DBFILE does not exist:
 * absent.tadah" and "the structure file absent.cif does not exist" (with a
 * dataset that exists, at "analysis dataset_stats: no cutoff: ..."). */
TEST_CASE("Subcommand: analysis dataset_stats refuses -d or -s without -c, "
          "naming --config, before the data are read",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_no_c");
  for (const auto& [option, file] :
       std::vector<std::pair<std::string, std::string>>{
           {"-d", "absent.tadah"}, {"-s", "absent.cif"}}) {
    const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", option,
                                file, "-o", "st.tadah"});
    const std::string rep = reported(r);
    INFO(option << ": status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(contains(rep, std::string(option == "-d" ? "--dbfile"
                                                   : "--structure") +
                            " requires --config"));
    CHECK_FALSE(contains(rep, file));
    CHECK_FALSE(std::filesystem::exists("st.tadah"));
  }
}

/* Pins: `tadah analysis dataset_stats -c cfg -d ta.tadah -s nacl.cif` is
 * refused on the command line, "--structure excludes --dbfile": the data
 * are the datasets of -d or the structures of -s, with the cutoff of -c.
 * No report is written.
 * Before the fix: -c excluded both, and the refusal named that,
 * "--structure excludes --config" (status 108). */
TEST_CASE("Subcommand: analysis dataset_stats refuses -d with -s",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("dataset_stats_d_s");
  std::ofstream("ta.tadah") << dataset_entry("bcc-Ta",
                                             {"Ta 0 0 0", "Ta 2.5 2.5 2.5"});
  std::ofstream("nacl.cif") << kNaClP1Cif;
  std::ofstream("cfg") << "RCUT2B 4.5\n";
  const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "cfg", "-d", "ta.tadah", "-s", "nacl.cif",
                              "-o", "st.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status != 0);
  CHECK(contains(rep, "--structure excludes --dbfile"));
  CHECK_FALSE(std::filesystem::exists("st.tadah"));
}

/* ---- [kernel_line]: the settings line of a kernel --------------------- */

namespace {

/* Writes db.tadah, three Ta dimers. */
void write_ta_dimers() {
  std::ofstream("db.tadah")
      << weighted_entry("S1", "1 1 1", "2.60 0.40 0.30", "0", "0")
      << weighted_entry("S2", "1 1 1", "3.10 0.20 0.50", "0", "0")
      << weighted_entry("S3", "1 1 1", "3.70 0.10 0.20", "0", "0");
}

/* Writes db.tadah, three Ta dimers, and config.train, a D2_BP pair
 * potential with four basis functions trained on it (to pot.tadah). */
void write_ta_dimer_training() {
  write_ta_dimers();
  std::ofstream("config.train")
      << "DBFILE db.tadah\nATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
         "TYPE2B D2_BP 4 4 Ta Ta\nCGRID2B 2.5 3.0 3.5 4.0\n"
         "SGRID2B 0.5 0.5 0.5 0.5\nRCTYPE2B Cut_PT\nRCUT2B 4.5\n"
         "FORCE false\nSTRESS false\nBIAS false\nNORM false\n"
         "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nOALGO 1\n";
}

/* The lines of the model of write_ta_dimer_training's config.train: the
 * configuration that the writer writes of it holds them, then
 * plain_fit_block("", "db.tadah", "1e-3"). */
const char* const kTaDimerModel =
    "ATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
    "TYPE2B D2_BP 4 4 Ta Ta\nCGRID2B 2.5 3.0 3.5 4.0\n"
    "SGRID2B 0.5 0.5 0.5 0.5\nRCTYPE2B Cut_PT\nRCUT2B 4.5\n"
    "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n";

/* The FITMODE block, after a blank line, that the writer writes of a
 * configuration whose lines of the block are, in this order, @p run (the
 * lines directly in FITMODE: VERBOSE, NUMERIC, OUTFILE, ...), DBFILE
 * @p db, FORCE false, STRESS false, LAMBDA @p lambda and OALGO 1 (ALGO
 * SVD), as in write_ta_dimer_training's config.train (VERBOSE and OUTFILE
 * may stand anywhere among them). */
std::string plain_fit_block(const std::string& run, const std::string& db,
                            const std::string& lambda) {
  return std::string("\nFITMODE\n") + run + "    DATA\n        DBFILE " + db +
         "\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE false\n"
         "            STRESS false\n"
         "            LAMBDA " + lambda + "\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO SVD\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* Writes db.tadah, the three Ta dimers, and config.train, the
 * configuration that the writer writes of write_ta_dimer_training's
 * (write_plain_fit()). */
void write_ta_dimer_plain_fit() {
  write_ta_dimers();
  write_plain_fit("config.train",
                  kTaDimerModel + plain_fit_block("", "db.tadah", "1e-3"));
}

}  // namespace

namespace {

/* The number of lines of @p text that contain @p needle. */
std::size_t lines_with(const std::string& text, const std::string& needle) {
  std::istringstream in(text);
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);)
    if (line.find(needle) != std::string::npos) ++n;
  return n;
}

}  // namespace

/* Pins: each run prints the settings line of the kernel it builds at
 * VERBOSE 1, also when one process runs several (run_tadah runs tadah in
 * this process): on the three Ta dimers with M_KRR Kern_RBF (SBASIS 3),
 * `tadah train -c config.a -v 1` (MPARAMS 1.0, OUTFILE pot_a.tadah in its
 * FITMODE block), `tadah train -c config.b -v 1` (MPARAMS 2.0,
 * pot_b.tadah) and `tadah predict -d
 * db.tadah -p pot_a.tadah -v 1` exit 0, and their standard output has
 * "Kern_RBF | sigma: 1 | gamma: 1" once, "Kern_RBF | sigma: 2 | gamma:
 * 0.25" once and "Kern_RBF | sigma: 1 | gamma: 1" once, and no other
 * "Kern_RBF |" line.
 * Before the fix: one line in all, the first training's: the line was
 * printed by the first kernel of its kind in the process and by no later
 * one, so the second training's settings were never printed. (The three
 * runs were the three sections of one input, run by one tadah command.) */
TEST_CASE("Subcommand: each run prints the settings line of the kernel it "
          "builds",
          "[TadahCLI][kernel_line]") {
  ScratchCwd cwd("task_kernel_line");
  write_ta_dimers();
  std::string base = kTaDimerModel;
  const std::string linear = "MODEL M_BLR BF_Linear\n";
  const auto at = base.find(linear);
  REQUIRE(at != std::string::npos);
  base.replace(at, linear.size(), "MODEL M_KRR Kern_RBF\nSBASIS 3\n");
  write_plain_fit("config.a",
                  base + "MPARAMS 1.0\n" +
                      plain_fit_block("    OUTFILE pot_a.tadah\n", "db.tadah",
                                      "1e-3"));
  write_plain_fit("config.b",
                  base + "MPARAMS 2.0\n" +
                      plain_fit_block("    OUTFILE pot_b.tadah\n", "db.tadah",
                                      "1e-3"));
  const std::vector<std::pair<std::vector<std::string>, std::string>> runs = {
      {{"tadah", "train", "-c", "config.a", "-v", "1"},
       "Kern_RBF | sigma: 1 | gamma: 1"},
      {{"tadah", "train", "-c", "config.b", "-v", "1"},
       "Kern_RBF | sigma: 2 | gamma: 0.25"},
      {{"tadah", "predict", "-d", "db.tadah", "-p", "pot_a.tadah", "-v", "1"},
       "Kern_RBF | sigma: 1 | gamma: 1"}};
  for (const auto& run : runs) {
    const CliRun r = run_tadah(run.first);
    INFO(run.first[1] << " " << run.first[3] << ": status " << r.status
                      << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(lines_with(r.out, run.second) == 1u);
    CHECK(lines_with(r.out, "Kern_RBF |") == 1u);
  }
  CHECK(std::filesystem::exists("pot_a.tadah"));
  CHECK(std::filesystem::exists("pot_b.tadah"));
}

/* Pins: `tadah train` on the three Ta dimers (D2_BP, 4 weights) reads
 * FIXINDEX given as separate values as the comma list: 'FIXINDEX 1 2 3 4'
 * with FIXWEIGHT 14 2500 -3 0.5 (every weight pinned) exits 0 and writes
 * exactly 'WEIGHTS 14 2500 -3 0.5'; 'FIXINDEX 1 3' (FIXWEIGHT 0.5 -0.25)
 * writes the WEIGHTS line 'FIXINDEX 1,3' writes, weights 1 and 3 the pinned
 * values; 'FIXINDEX 1,1' with one FIXWEIGHT value exits 1 ("FIXINDEX 1,1
 * names coefficient 1 twice") and 'FIXINDEX 3-1' exits 1 naming the descending
 * range, neither writing pot.tadah. Each configuration, which tadah train
 * refuses, runs as the configuration that it prints (train_printed(): the
 * line FIX WEIGHTS of the indices and values); a list that today's fit
 * refuses is refused so before a FIX line is written of it (else the FIX
 * line was refused as one that names no coefficients).
 * Before the fix: the separate values were joined into one malformed
 * segment and dropped ("Error: Non-numeric value or incorrect syntax
 * found: 1 2 3 4", then "FIXWEIGHT and FIXINDEX differ in size: 4 and
 * 0", exit 1), '3-1' expanded to nothing ("differ in size: 3 and 0"), and
 * '1,1' was deduplicated with a stderr warning and trained (exit 0). After
 * core::parse_fixindex first read FIXINDEX, '1,1' exited 1 with "FIXINDEX
 * 1,1 has 2 indices but FIXWEIGHT has 1 value" (this case pinned that): it
 * compared the count before it looked for a repeat. */
TEST_CASE("Subcommand: train reads FIXINDEX given as separate values as the "
          "comma list",
          "[TadahCLI][exit-status][train][fixindex]") {
  ScratchCwd cwd("train_fixindex");
  write_ta_dimer_training();
  const std::string base = slurp("config.train");
  // The configuration in the form without the block, whose refusal prints
  // it with the block, run (train_printed()).
  auto train = [&](const std::string& name, const std::string& keys) {
    std::ofstream(name) << base << keys;
    std::filesystem::remove("pot.tadah");
    return train_printed(name, {"-o", "pot.tadah"});
  };
  SECTION("every weight pinned") {
    const CliRun r =
        train("all.cfg", "FIXINDEX 1 2 3 4\nFIXWEIGHT 14 2500 -3 0.5\n");
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    CHECK(line_tokens(slurp("pot.tadah"), "WEIGHTS") ==
          std::vector<std::string>{"WEIGHTS", "14", "2500", "-3", "0.5"});
  }
  SECTION("two weights pinned, as with the comma list") {
    const CliRun c = train("comma.cfg", "FIXINDEX 1,3\nFIXWEIGHT 0.5 -0.25\n");
    INFO("comma: status " << c.status << "\n" << reported(c));
    REQUIRE(c.status == 0);
    const auto comma = line_tokens(slurp("pot.tadah"), "WEIGHTS");
    REQUIRE(comma.size() == 5u);
    CHECK(comma[1] == "0.5");
    CHECK(comma[3] == "-0.25");
    const CliRun s = train("space.cfg", "FIXINDEX 1 3\nFIXWEIGHT 0.5 -0.25\n");
    INFO("space: status " << s.status << "\n" << reported(s));
    REQUIRE(s.status == 0);
    CHECK(line_tokens(slurp("pot.tadah"), "WEIGHTS") == comma);
  }
  SECTION("a weight named twice and a descending range are refused") {
    const CliRun t = train("twice.cfg", "FIXINDEX 1,1\nFIXWEIGHT 0.5\n");
    const std::string rt = reported(t);
    INFO("twice: status " << t.status << "\n" << rt);
    CHECK(t.status == 1);
    CHECK(contains(rt, "FIXINDEX 1,1 names coefficient 1 twice"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    const CliRun d = train("desc.cfg", "FIXINDEX 3-1\nFIXWEIGHT 0.5 -0.25 1\n");
    const std::string rd = reported(d);
    INFO("descending: status " << d.status << "\n" << rd);
    CHECK(d.status == 1);
    CHECK(contains(rd, "FIXINDEX: index '3-1' is a descending range"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

/* Pins: `tadah train` with M_KRR implementation 2 on the three Ta dimers
 * (MODEL M_KRR Kern_Linear 2 or Kern_RBF 2 with MPARAMS 1.0, SBASIS 3)
 * trains without FIXINDEX (exit 0: Kern_Linear with 4 weights, the
 * descriptor weights of its basis vectors, DSIZE 4; Kern_RBF with 3, one
 * per basis vector; Kern_Linear's potential had the 3 coefficients of its
 * basis vectors until the potential-content fix, a potential `tadah
 * predict` refused), and refuses FIXINDEX 1 / FIXWEIGHT 14 and FIXINDEX
 * 99 / FIXWEIGHT 14 alike, exit 1 and no potential: its solve, (K +
 * LAMBDA I) w = t, fits every weight at once. Each runs as the
 * configuration that tadah train prints (train_printed()): the refusal is
 * the block's, at the FIX line beside FORM KERNEL ("the objective of stage
 * 1 is the kernel system ... holds none"; today's fit said "MODEL M_KRR
 * <kernel> 2 cannot pin weights"), and FIXINDEX 2-1 is refused as a
 * descending range before a FIX line is written of it.
 * Before the fix: implementation 2 never read FIXINDEX or FIXWEIGHT: each
 * of them exited 0 and wrote the WEIGHTS of the run without them (Kern_RBF
 * with FIXINDEX 1 gave weight 1 = 1.47e-272, not 14), copying FIXINDEX and
 * FIXWEIGHT into the potential. */
TEST_CASE("Subcommand: train refuses FIXINDEX with M_KRR implementation 2",
          "[TadahCLI][exit-status][train][fixindex][krr]") {
  ScratchCwd cwd("train_fixindex_krr2");
  write_ta_dimer_training();
  const std::string base = slurp("config.train");
  const std::string blr = "MODEL M_BLR BF_Linear\n";
  REQUIRE(base.find(blr) != std::string::npos);
  for (const char* kern : {"Kern_Linear", "Kern_RBF"}) DYNAMIC_SECTION(kern) {
    std::string cfg = base;
    cfg.replace(cfg.find(blr), blr.size(),
                std::string("MODEL M_KRR ") + kern + " 2\nSBASIS 3\n" +
                    (std::string(kern) == "Kern_RBF" ? "MPARAMS 1.0\n" : ""));
    auto train = [&](const std::string& name, const std::string& keys) {
      std::ofstream(name) << cfg << keys;
      std::filesystem::remove("pot.tadah");
      return train_printed(name, {"-o", "pot.tadah"});
    };
    const CliRun plain = train("plain.cfg", "");
    INFO("no FIXINDEX: status " << plain.status << "\n" << reported(plain));
    REQUIRE(plain.status == 0);
    // key + 4 (DSIZE) for Kern_Linear, key + 3 (SBASIS) for Kern_RBF
    CHECK(line_tokens(slurp("pot.tadah"), "WEIGHTS").size() ==
          (std::string(kern) == "Kern_Linear" ? 5u : 4u));
    // The block's form of the refusal: a FIX line beside FORM KERNEL, the
    // objective of implementation 2; a descending range is refused as
    // today's fit refuses it, before a FIX line is written of it.
    const std::string refusal =
        "is not accepted here: the objective of stage 1 is the kernel system "
        "(FORM KERNEL on line ";
    const std::string holds =
        "which determines the linear parameters of all its basis vectors at "
        "once and holds none; without the FIX line the stage fits every one";
    for (const char* keys : {"FIXINDEX 1\nFIXWEIGHT 14\n",
                             "FIXINDEX 2-1\nFIXWEIGHT 14 3\n",
                             "FIXINDEX 99\nFIXWEIGHT 14\n"}) {
      const CliRun r = train("pinned.cfg", keys);
      const std::string rep = reported(r);
      INFO(keys << "status " << r.status << "\n" << rep);
      CHECK(r.status == 1);
      if (std::string(keys).rfind("FIXINDEX 2-1", 0) == 0) {
        CHECK(contains(rep, "FIXINDEX: index '2-1' is a descending range"));
      } else {
        CHECK(contains(rep, "Key FIX on line "));
        CHECK(contains(rep, refusal));
        CHECK(contains(rep, holds));
      }
      CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    }
  }
}

/* ---- the [bias] cases ----------------------------------------------------
 *
 * BIAS true with two species (Nb, Ta): one one-hot intercept column per ATOM
 * species on every path. Before the fix `tadah train` gave every atom one
 * intercept column shared by the species (DSIZE = 1 + descriptors), while
 * pair_style tadah builds one per species, so the potential's LAMMPS
 * energies and forces were wrong. */

namespace {

/* A 4-atom bcc cell (a = 3.3 A, 3.3 x 3.3 x 6.6) with the given elements,
 * moved a little by `shift`; energy -7.6 per Nb and -8.9 per Ta plus
 * `extra` (the fits below need determined intercepts, not physics). */
std::string nbta_entry(const std::string& label,
                       const std::vector<std::string>& el, double shift,
                       double extra) {
  const double p[4][3] = {{0.0, 0.0, 0.0},
                          {1.65, 1.65, 1.65},
                          {0.0, 0.0, 3.3},
                          {1.65, 1.65, 4.95}};
  double e = extra;
  std::ostringstream os;
  for (int a = 0; a < 4; ++a) {
    e += el[a] == "Nb" ? -7.6 : -8.9;
    os << el[a] << " " << p[a][0] + shift * (a + 1) << " "
       << p[a][1] - 0.5 * shift * a << " " << p[a][2] + 0.3 * shift
       << " 0 0 0\n";
  }
  std::ostringstream s;
  s << label << "\n1 1 1\n" << e << " 0.0\n3.3 0 0\n0 3.3 0\n0 0 6.6\n"
    << "0 0 0\n0 0 0\n0 0 0\n" << os.str() << "\n";
  return s.str();
}

/* Eight cells of every Nb-Ta composition (`fixed`: all Nb2 Ta2). */
std::string nbta_dataset(bool fixed) {
  const std::vector<std::vector<std::string>> varied = {
      {"Nb", "Nb", "Nb", "Nb"}, {"Nb", "Nb", "Nb", "Ta"},
      {"Nb", "Ta", "Nb", "Ta"}, {"Nb", "Ta", "Ta", "Ta"},
      {"Ta", "Ta", "Ta", "Ta"}, {"Ta", "Nb", "Ta", "Ta"},
      {"Ta", "Nb", "Nb", "Ta"}, {"Nb", "Ta", "Nb", "Nb"}};
  std::string db;
  for (std::size_t i = 0; i < varied.size(); ++i)
    db += nbta_entry("S" + std::to_string(i + 1),
                     fixed ? std::vector<std::string>{"Nb", "Ta", "Ta", "Nb"}
                           : varied[i],
                     0.02 * double(i + 1), 0.05 * std::sin(double(i)));
  return db;
}

/* D2_BP (3 functions, every pair), Cut_PT 5 A, M_BLR BF_Linear, BIAS true:
 * the keys of a training configuration and of its potential. */
const char* const kNbTaKeys =
    "ATOM Nb Ta\nINIT2B true\nINITMB false\nTYPE2B D2_BP 3 3 * *\n"
    "CGRID2B 2.4 3.1 3.9\nSGRID2B 1.0 1.2 0.9\nRCTYPE2B Cut_PT\n"
    "RCUT2B 5.0\nFORCE false\nSTRESS false\nBIAS true\nNORM false\n"
    "LAMBDA 0\nOALGO 1\nMODEL M_BLR BF_Linear\n";

/* The lines of the model of kNbTaKeys: the configuration that the writer
 * writes of "DBFILE <db>" and kNbTaKeys holds them, then nbta_block(). */
const char* const kNbTaModel =
    "ATOM Nb Ta\nINIT2B true\nINITMB false\nTYPE2B D2_BP 3 3 * *\n"
    "CGRID2B 2.4 3.1 3.9\nSGRID2B 1.0 1.2 0.9\nRCTYPE2B Cut_PT\n"
    "RCUT2B 5.0\nBIAS true\nNORM false\nMODEL M_BLR BF_Linear\n";

/* The FITMODE block, after a blank line, that the writer writes of
 * "DBFILE @p db" and the fit lines of kNbTaKeys (FORCE false, STRESS
 * false, LAMBDA 0, OALGO 1 as ALGO SVD): @p run, lines directly in FITMODE
 * above the DATA block (ESHIFT_DBATOM); @p stage, lines of STAGE1 above
 * its OBJECTIVE block (the FIX WEIGHTS line of FIXINDEX and FIXWEIGHT);
 * @p kernel, the fit of MODEL M_KRR <kernel> 2: FORM KERNEL, which reads
 * no OALGO, and no SOLVER block. */
std::string nbta_block(const std::string& db, const std::string& run = "",
                       const std::string& stage = "", bool kernel = false) {
  return std::string("\nFITMODE\n") + run + "    DATA\n        DBFILE " + db +
         "\n"
         "    ENDDATA\n"
         "    STAGE1\n" +
         stage +
         "        OBJECTIVE\n"
         "            FORCE false\n"
         "            STRESS false\n"
         "            LAMBDA 0\n" +
         (kernel ? "            FORM KERNEL\n" : "") +
         "        ENDOBJECTIVE\n" +
         (kernel ? ""
                 : "        SOLVER\n"
                   "            LIB TADAH\n"
                   "            ALGO SVD\n"
                   "        ENDSOLVER\n") +
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* Pins: `tadah train` on Nb-Ta cells of varied composition with BIAS true
 * writes 2 + 3 WEIGHTS (one per species' intercept, then the D2_BP
 * weights), and `tadah predict` with that potential exits 0 and predicts
 * every structure; with FIX WEIGHTS (3) 0.05 in STAGE1 (FIXINDEX 3,
 * FIXWEIGHT 0.05) it prints a WARNING that the descriptor weights start at
 * index 3, naming the FIX line as written and where, and no release.
 * Before the fix: 1 + 3 WEIGHTS (one intercept shared by Nb and Ta), and no
 * WARNING.
 * Before the fix that names the FIX line: the WARNING began "FIXINDEX with
 * BIAS true", a line the configuration refuses, and said what the layout
 * was "Before 2.0.0". */
TEST_CASE("Subcommand: train with BIAS true and two species writes one "
          "weight per species' intercept",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_train");
  std::ofstream("db.tadah") << nbta_dataset(false);
  write_plain_fit("config", kNbTaModel + nbta_block("db.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(line_tokens(slurp("pot.tadah"), "WEIGHTS").size() == 6u);  // key + 5
  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                              "db.tadah"});
  INFO("predict: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(predicted_values("energy.pred").size() == 8u);

  write_plain_fit("config_fix",
                  kNbTaModel + nbta_block("db.tadah", "",
                                          "        FIX WEIGHTS (3) 0.05\n"));
  const CliRun f = run_tadah({"tadah", "train", "-c", "config_fix", "-o",
                              "pot_fix.tadah"});
  const std::string rep = reported(f);
  INFO("FIXINDEX: status " << f.status << "\n" << rep);
  CHECK(f.status == 0);
  CHECK(contains(rep, "FIX WEIGHTS (3) on line 18 of config_fix, with BIAS "
                      "true and 2 ATOM species (Nb Ta): "));
  CHECK(contains(rep, "start at index 3"));
  CHECK_FALSE(contains(rep, "FIXINDEX"));
  CHECK_FALSE(contains(rep, "2.0.0"));
}

/* Pins: `tadah train` with M_BLR BF_Polynomial2, BIAS true on the Nb-Ta
 * cells (DSIZE 5: 15 weights, the products (i,ii), i <= ii) and FIX
 * WEIGHTS (4) 0.05 (FIXINDEX 4) prints a WARNING naming the function's
 * intercept weights, "weights 1 (Nb) and 6 (Ta)" (the products (0,0) and
 * (1,1)), and not the linear models' "descriptor weights start at index
 * 3"; it trains (exit 0).
 * Before the fix: the WARNING said "weights 1 to 2 are the per-species
 * intercepts ... the descriptor weights start at index 3", wrong for
 * BF_Polynomial2, whose weight 2 is the Nb x Ta product.
 * Before the fix that names the FIX line: it began "FIXINDEX with BIAS
 * true". */
TEST_CASE("Subcommand: train warns of FIXINDEX with BIAS true naming the "
          "intercept weights of BF_Polynomial2",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_poly2_fixindex");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::string keys = kNbTaModel;
  keys.replace(keys.find("MODEL M_BLR BF_Linear"), 21,
               "MODEL M_BLR BF_Polynomial2");
  write_plain_fit("config",
                  keys + nbta_block("db.tadah", "",
                                    "        FIX WEIGHTS (4) 0.05\n"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 0);
  CHECK(contains(rep, "FIX WEIGHTS (4) on line 18 of config, with BIAS true "
                      "and 2 ATOM species (Nb Ta): "));
  CHECK(contains(rep, "weights 1 (Nb) and 6 (Ta)"));
  CHECK_FALSE(contains(rep, "start at index 3"));
  CHECK_FALSE(contains(rep, "FIXINDEX"));
  CHECK_FALSE(contains(rep, "2.0.0"));
}

/* Pins: a two-species BIAS potential with one intercept column shared by
 * the species (1 + 3 WEIGHTS, as tadah trained it before 2.0.0), as that
 * release wrote it (no format line): `tadah predict` refuses it (exit 1, no
 * energy.pred) naming tadah upgrade, and so does a retrain that includes
 * it; `tadah upgrade` refuses it and writes nothing, naming WEIGHTS, DSIZE,
 * BIAS and ATOM ("has 4 WEIGHTS", "5 components (DSIZE)") and saying to
 * retrain. The same WEIGHTS in a file with the format line and the lines of
 * its model: `tadah predict` exits 1 without writing energy.pred, with the
 * same text; `tadah train -c current.train`, a configuration that includes
 * that file with CONFIG and holds the FITMODE block of its data
 * (write_retrain()), retrains it into 2 + 3 WEIGHTS (exit 0).
 * Before the fix: predict exited 0 with the shared intercept (and LAMMPS
 * used the weights with one intercept column per species); the retrained
 * potential had 1 + 3 WEIGHTS again. Before the one-guard rewording: the
 * message said "WEIGHTS has 4 values" and "DSIZE 5". Before every reader
 * refused a potential without the format line: predict gave the shape's
 * refusal of the earlier file, and the retrain included it. */
TEST_CASE("Subcommand: predict refuses a two-species BIAS potential with one "
          "shared intercept column; train -c retrains it",
          "[TadahCLI][predict][bias]") {
  ScratchCwd cwd("bias_legacy");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::ofstream("legacy.tadah") << kNbTaKeys
                                << "WEIGHTS -8.2 0.1 -0.05 0.02\n";
  {
    const CliRun r = run_tadah({"tadah", "predict", "-p", "legacy.tadah",
                                "-d", "db.tadah"});
    const std::string rep = reported(r);
    INFO("earlier: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
    CHECK(contains(rep, "legacy.tadah has WEIGHTS and no POTENTIAL_FORMAT "
                        "line. tadah upgrade -p legacy.tadah -o "
                        "legacy.upgraded.tadah writes it with the line."));
    write_retrain("legacy.train",
                  "CONFIG legacy.tadah\n" + data_block("db.tadah"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "legacy.train", "-o",
                                "retrained.tadah"});
    INFO("train -c legacy: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "legacy.tadah (CONFIG on line 1 of "
                                "legacy.train) has WEIGHTS and no "
                                "POTENTIAL_FORMAT line"));
    CHECK_FALSE(std::filesystem::exists("retrained.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "legacy.tadah",
                                "-o", "legacy.upgraded.tadah"});
    const std::string urep = reported(u);
    INFO("upgrade: status " << u.status << "\n" << urep);
    CHECK(u.status == 1);
    CHECK_FALSE(std::filesystem::exists("legacy.upgraded.tadah"));
    CHECK(contains(urep, "has 4 WEIGHTS"));
    CHECK(contains(urep, "5 components (DSIZE)"));
    CHECK(contains(urep, "ATOM Nb Ta"));
    CHECK(contains(urep, "retrain"));
  }
  std::ofstream("current.tadah") << "POTENTIAL_FORMAT 1\n" << kNbTaModel
                                 << "WEIGHTS -8.2 0.1 -0.05 0.02\n";
  const CliRun r = run_tadah({"tadah", "predict", "-p", "current.tadah", "-d",
                              "db.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK_FALSE(std::filesystem::exists("energy.pred"));
  CHECK(contains(rep, "has 4 WEIGHTS"));
  CHECK(contains(rep, "5 components (DSIZE)"));
  CHECK(contains(rep, "ATOM Nb Ta"));
  CHECK(contains(rep, "retrain"));

  write_retrain("current.train",
                "CONFIG current.tadah\n" + data_block("db.tadah"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "current.train", "-o",
                              "retrained.tadah"});
  INFO("train -c legacy: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  REQUIRE(std::filesystem::exists("retrained.tadah"));
  CHECK(line_tokens(slurp("retrained.tadah"), "WEIGHTS").size() == 6u);
}

/* Pins: `tadah train` refuses (exit 1, no potential) BIAS true data whose
 * every structure has the composition Nb2 Ta2 (the intercepts cannot be
 * determined: rank 1 of 2), naming the problem and the remedies; and NORM
 * true with M_KRR Kern_Linear and BIAS false (exit 1, as for BF_Linear).
 * Before the fix: both trained (exit 0): the fixed composition with one
 * shared intercept, and the Kern_Linear NORM potential with its mean
 * correction folded into its first descriptor weight.
 * Before the fix that states the rule: the refusal of NORM true under
 * Kern_Linear without BIAS read "Configuration: NORM=true with
 * MODEL=Kern_Linear requires BIAS=true. ... Set BIAS=true or NORM=false.":
 * the checks of it fail. */
TEST_CASE("Subcommand: train refuses intercepts the data cannot determine "
          "and NORM with Kern_Linear without BIAS",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_refusals");
  std::ofstream("fixed.tadah") << nbta_dataset(true);
  write_plain_fit("config", kNbTaModel + nbta_block("fixed.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  const std::string rep = reported(r);
  INFO("fixed composition: status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  CHECK(contains(rep, "cannot determine"));
  CHECK(contains(rep, "Nb2 Ta2"));
  CHECK(contains(rep, "BIAS false"));

  std::ofstream("db.tadah") << nbta_dataset(false);
  std::string keys = kNbTaModel;
  keys.replace(keys.find("BIAS true"), 9, "BIAS false");
  keys.replace(keys.find("NORM false"), 10, "NORM true");
  keys.replace(keys.find("MODEL M_BLR BF_Linear"), 21,
               "MODEL M_KRR Kern_Linear");
  write_plain_fit("config_norm", keys + nbta_block("db.tadah"));
  const CliRun n = run_tadah({"tadah", "train", "-c", "config_norm", "-o",
                              "pot_norm.tadah"});
  const std::string nrep = reported(n);
  INFO("NORM Kern_Linear: status " << n.status << "\n" << nrep);
  CHECK(n.status == 1);
  CHECK_FALSE(std::filesystem::exists("pot_norm.tadah"));
  CHECK(contains(nrep,
                 "NORM true with MODEL Kern_Linear requires BIAS true: "));
  CHECK(contains(nrep, "; BIAS true or NORM false is accepted."));
}

/* Pins: `tadah train` refuses FIXINDEX/FIXWEIGHT with NORM true (exit 1,
 * no potential): the Nb-Ta cells, BIAS true, NORM true, FIXINDEX 1 /
 * FIXWEIGHT -7.6 (the Nb intercept the composition refusal says to pin),
 * for M_BLR BF_Linear and M_KRR Kern_Linear, naming FIXINDEX/FIXWEIGHT and
 * NORM true, as tadah hpo refuses the same file at startup. The
 * configuration, which tadah train refuses, runs as the configuration that
 * it prints (train_printed()), refused at its FIX line ("FIX is not
 * supported with NORM true").
 * Before the fix: both trained (exit 0), and the potential's WEIGHTS began
 * -7.64937, not the FIXWEIGHT -7.6 it also recorded (the pinned
 * normalised-space intercept moved by the conversion to raw-descriptor
 * weights). */
TEST_CASE("Subcommand: train refuses FIXINDEX/FIXWEIGHT with NORM true",
          "[TadahCLI][train][norm][fixindex]") {
  ScratchCwd cwd("norm_fixindex");
  std::ofstream("db.tadah") << nbta_dataset(false);
  for (const char* model : {"MODEL M_BLR BF_Linear", "MODEL M_KRR Kern_Linear"}) {
    INFO(model);
    std::string keys = kNbTaKeys;
    keys.replace(keys.find("NORM false"), 10, "NORM true");
    keys.replace(keys.find("MODEL M_BLR BF_Linear"), 21, model);
    std::ofstream("config") << "DBFILE db.tadah\n" << keys
                            << "FIXINDEX 1\nFIXWEIGHT -7.6\n";
    std::filesystem::remove("pot.tadah");
    const CliRun r = train_printed("config", {"-o", "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    // The block's form of the refusal, at the FIX line of FIXINDEX and
    // FIXWEIGHT.
    CHECK(contains(rep, "FIX is not supported with NORM true"));
  }
}

/* Pins: the composition refusal (every cell Nb2 Ta2, BIAS true) names the
 * remedies its configuration can take: under NORM false BIAS false with
 * explicit ESHIFT values or ESHIFT_ATOM, and the line FIX WEIGHTS (1-2)
 * with their values in STAGE1, the intercepts of BF_Linear (FIXINDEX and
 * FIXWEIGHT, which the configuration refuses, before that fix);
 * under NORM true neither (NORM true with BF_Linear needs BIAS true, and
 * FIXINDEX is refused there), but NORM false; never ESHIFT_DBATOM, whose
 * fit of the species energies is singular on such data: BIAS false with
 * ESHIFT_DBATOM true on the same cells is refused, naming the one
 * composition of the cells.
 * Before the fix: both refusals said "Use BIAS false (ESHIFT_ATOM,
 * ESHIFT_DBATOM or ESHIFT remove a per-species reference energy), ... or
 * pin intercepts with FIXINDEX/FIXWEIGHT".
 * Before the fix that states the remedies: "Use BIAS false with explicit
 * ESHIFT values ... or pin intercepts with FIXINDEX/FIXWEIGHT": the checks
 * fail. */
TEST_CASE("Subcommand: train's composition refusal names the remedies the "
          "configuration can take",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_remedies");
  std::ofstream("fixed.tadah") << nbta_dataset(true);
  write_plain_fit("config", kNbTaModel + nbta_block("fixed.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  const std::string rep = reported(r);
  INFO("NORM false: status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, " BIAS false with explicit ESHIFT values"));
  CHECK_FALSE(contains(rep, "Use BIAS false"));
  CHECK(contains(rep, "ESHIFT_ATOM"));
  CHECK(contains(rep, ", or the line FIX WEIGHTS (1-2) with their values in "
                      "STAGE1 (the intercepts of BF_Linear are weights 1 "
                      "(Nb) and 2 (Ta))."));
  CHECK_FALSE(contains(rep, "FIXINDEX"));
  CHECK_FALSE(contains(rep, "FIXWEIGHT"));
  CHECK_FALSE(contains(rep, "ESHIFT_DBATOM"));

  std::string keys = kNbTaModel;
  keys.replace(keys.find("NORM false"), 10, "NORM true");
  write_plain_fit("config_norm", keys + nbta_block("fixed.tadah"));
  const CliRun n = run_tadah({"tadah", "train", "-c", "config_norm", "-o",
                              "pot.tadah"});
  const std::string nrep = reported(n);
  INFO("NORM true: status " << n.status << "\n" << nrep);
  CHECK(n.status == 1);
  CHECK(contains(nrep, "cannot determine"));
  CHECK(contains(nrep, "NORM false"));
  CHECK(contains(nrep, "or intercepts held by a FIX WEIGHTS line."));
  CHECK_FALSE(contains(nrep, "FIXINDEX"));
  CHECK_FALSE(contains(nrep, "BIAS false"));
  CHECK_FALSE(contains(nrep, "ESHIFT_DBATOM"));

  // BIAS false with ESHIFT_DBATOM true on the same cells, whose one
  // composition determines no reference energy of each element, is refused
  // at its line (it trained with ESHIFT 0 0 and the WARNING
  // "normal-equations matrix is singular").
  keys = kNbTaModel;
  keys.replace(keys.find("BIAS true"), 9, "BIAS false");
  write_plain_fit("config_dbatom",
                  keys + nbta_block("fixed.tadah", "    ESHIFT_DBATOM true\n"));
  const CliRun d = run_tadah({"tadah", "train", "-c", "config_dbatom", "-o",
                              "pot_dbatom.tadah"});
  const std::string drep = reported(d);
  INFO("ESHIFT_DBATOM: status " << d.status << "\n" << drep);
  CHECK(d.status == 1);
  CHECK(contains(drep, "ESHIFT_DBATOM true on line 14 of config_dbatom: "
                       "every structure with an energy of the training data "
                       "has the composition Nb1 Ta1, so one reference energy "
                       "for each element is not determined; ESHIFT with "
                       "values, or ESHIFT_ATOM true with one-atom structures "
                       "in the data, gives them"));
  CHECK_FALSE(std::filesystem::exists("pot_dbatom.tadah"));
}

namespace {
/* The lines of a potential's training record (defined with the
 * training-record cases below). */
std::vector<std::string> record_of(const std::string& pot);
/* `text` with the line of `key` replaced by `line` ("" removes it; defined
 * with the [retrain] cases below). */
std::string with_line(const std::string& text, const std::string& key,
                      const std::string& line);
}  // namespace

namespace {
/* The True Energy column (energy per atom) of a predict output file. */
std::vector<double> true_energies(const std::string& file) {
  std::ifstream in(file);
  std::vector<double> out;
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    double index, truth;
    if (ls >> index >> truth) out.push_back(truth);
  }
  return out;
}

/* Whether the ESHIFT line of the potential `pot` is "ESHIFT Nb -7.6 Ta
 * -8.9" (the values as the potential writes them). */
bool nbta_eshift_line(const std::string& pot) {
  const std::vector<std::string> t = line_tokens(pot, "ESHIFT");
  return t.size() == 5u && t[1] == "Nb" && t[3] == "Ta" &&
         std::stod(t[2]) == -7.6 && std::stod(t[4]) == -8.9;
}

/* Three Ta4 cells of nbta_entry: energy -8.9 per Ta plus 0.04, 0.08,
 * 0.12. */
std::string ta_only_dataset() {
  std::string db;
  for (int i = 1; i <= 3; ++i)
    db += nbta_entry("T" + std::to_string(i), {"Ta", "Ta", "Ta", "Ta"},
                     0.01 * i, 0.04 * i);
  return db;
}
}  // namespace

/* Pins: `tadah train` on the Nb-Ta cells with "ESHIFT -7.6 -8.9" (values
 * alone, in order of atomic number) writes "ESHIFT Nb -7.6 Ta -8.9" into
 * the potential, and `tadah predict` with it on three Ta4 cells (energy
 * -8.9 per Ta plus 0.04, 0.08, 0.12) exits 0 with the true energies 0.01,
 * 0.02, 0.03 per atom: the Ta value, by name. The same holds for the line
 * written as "ESHIFT Ta -8.9 Nb -7.6" (another order) and as "ESHIFT -7.6
 * -8.9" (values alone, one per element of ATOM Nb Ta). A potential whose
 * ESHIFT is "ESHIFT Nb -7.6" is refused (exit 1) on the Ta cells, naming
 * Ta: "ESHIFT has no value for Ta, an element of the data (Ta): it gives
 * Nb". --eshift -8.9 (values alone, one per element of the data predicted)
 * gives the same true energies.
 * Before the fix: the potential's line was "ESHIFT -7.6 -8.9", and predict
 * on the Ta cells was refused, "ESHIFT size (2) does not match number of
 * unique elements (1).". */
TEST_CASE("Subcommand: predict applies a potential's ESHIFT by element "
          "name to data with a subset of its elements",
          "[TadahCLI][predict][eshift]") {
  ScratchCwd cwd("eshift_by_name");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::ofstream("ta.tadah") << ta_only_dataset();
  std::string keys = kNbTaModel;
  keys.replace(keys.find("BIAS true"), 9, "BIAS false\nESHIFT -7.6 -8.9");
  write_plain_fit("config", keys + nbta_block("db.tadah"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const std::string pot = slurp("pot.tadah");
  CHECK(nbta_eshift_line(pot));

  auto predicts_ta = [](const std::vector<std::string>& args) {
    const CliRun p = run_tadah(args);
    INFO("predict: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    const std::vector<double> e = true_energies("energy.pred");
    REQUIRE(e.size() == 3u);
    for (int i = 0; i < 3; ++i)
      CHECK(e[i] == Approx(0.01 * (i + 1)).margin(1e-12));
  };
  SECTION("pairs, as written") {
    predicts_ta({"tadah", "predict", "-p", "pot.tadah", "-d", "ta.tadah"});
  }
  SECTION("pairs in another order") {
    std::ofstream("pot2.tadah")
        << with_line(pot, "ESHIFT", "ESHIFT Ta -8.9 Nb -7.6");
    predicts_ta({"tadah", "predict", "-p", "pot2.tadah", "-d", "ta.tadah"});
  }
  SECTION("values alone, one per element of ATOM") {
    std::ofstream("pot3.tadah")
        << with_line(pot, "ESHIFT", "ESHIFT -7.6 -8.9");
    predicts_ta({"tadah", "predict", "-p", "pot3.tadah", "-d", "ta.tadah"});
  }
  SECTION("--eshift, values alone, one per element of the data") {
    predicts_ta({"tadah", "predict", "-p", "pot.tadah", "-d", "ta.tadah",
                 "--eshift", "-8.9"});
  }
  SECTION("an element without a value") {
    std::ofstream("pot4.tadah") << with_line(pot, "ESHIFT", "ESHIFT Nb -7.6");
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot4.tadah", "-d",
                                "ta.tadah"});
    const std::string rep = reported(p);
    INFO("predict: status " << p.status << "\n" << rep);
    CHECK(p.status == 1);
    CHECK(contains(rep, "ESHIFT has no value for Ta, an element of the data "
                        "(Ta): it gives Nb"));
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train` of a nested fit (the keys of kNbTaKeys with BIAS false
 * and ESHIFT, written as one configuration) with the Nb-Ta cells as training
 * data, "ESHIFT -7.6 -8.9" and a validation set of three Ta4 cells (one
 * element) exits 0, and pot_nfp.tadah has "ESHIFT Nb -7.6 Ta -8.9".
 * Before the fix: the run was refused when it read the validation set,
 * "ESHIFT size (2) does not match number of unique elements (1).". */
TEST_CASE("Subcommand: hpo applies the training's ESHIFT by element name to "
          "a validation set with a subset of its elements",
          "[TadahCLI][solvers][eshift]") {
  ScratchCwd cwd("eshift_by_name_nfp");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::ofstream("ta.tadah") << ta_only_dataset();
  std::ofstream("config.train") << "ATOM Nb Ta\n"
                                   "INIT2B true\n"
                                   "INITMB false\n"
                                   "TYPE2B D2_BP 3 3 * *\n"
                                   "CGRID2B 2.4 3.1 3.9\n"
                                   "SGRID2B 1.0 1.2 0.9\n"
                                   "RCTYPE2B Cut_PT\n"
                                   "RCUT2B 5.0\n"
                                   "BIAS false\n"
                                   "ESHIFT -7.6 -8.9\n"
                                   "NORM false\n"
                                   "MODEL M_BLR BF_Linear\n"
                                   "\n"
                                   "FITMODE\n"
                                   "    STRATEGY NFP\n"
                                   "    DATA\n"
                                   "        ID train\n"
                                   "        DBFILE db.tadah\n"
                                   "    ENDDATA\n"
                                   "    DATA\n"
                                   "        ID val\n"
                                   "        DBFILE ta.tadah\n"
                                   "    ENDDATA\n"
                                   "    STAGE1\n"
                                   "        TRAINING train\n"
                                   "        OBJECTIVE\n"
                                   "            FORCE false\n"
                                   "            STRESS false\n"
                                   "            LAMBDA 0\n"
                                   "        ENDOBJECTIVE\n"
                                   "        SOLVER\n"
                                   "            LIB TADAH\n"
                                   "            ALGO SVD\n"
                                   "        ENDSOLVER\n"
                                   "    ENDSTAGE1\n"
                                   "    STAGE2\n"
                                   "        VALIDATION val\n"
                                   "        FIT   CGRID2B (1) 2.3 2.7\n"
                                   "        OBJECTIVE\n"
                                   "            LOSS L2\n"
                                   "            PC_ERMSE 0 1\n"
                                   "        ENDOBJECTIVE\n"
                                   "        SOLVER\n"
                                   "            LIB NLOPT\n"
                                   "            ALGO LN_SBPLX\n"
                                   "            MAXEVAL 1\n"
                                   "        ENDSOLVER\n"
                                   "    ENDSTAGE2\n"
                                   "ENDFITMODE\n";
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
  INFO("train: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(nbta_eshift_line(slurp("pot_nfp.tadah")));
}
#endif  // TADAH_ENABLE_SOLVERS

/* Pins: a retrain (`tadah train -c legacy.train`: a configuration that
 * includes the potential with CONFIG and holds the FITMODE block of its
 * data) from a potential with the UNCERTAINTY line tadah train 1.0.0 to
 * 1.5.0 wrote into every potential (two species, BIAS true: 2 + 3 WEIGHTS,
 * OALGO 1, UNCERTAINTY true; no format line) is refused (exit 1) naming
 * tadah upgrade, and writes neither a potential nor weights.tadah; tadah
 * upgrade writes it, its report naming the line as a retired key with the
 * conversion ("UNCERTAINTY true (line 16): a retired key. Deleting the
 * option, or the UNCERTAINTY line, converts it"), and the retrain from the
 * upgraded potential exits 0, its potential with 2 + 3 WEIGHTS and no
 * UNCERTAINTY line or record line; the UNCERTAINTY line in a potential with
 * the format line is refused at its line as a retired key; a training
 * configuration (no WEIGHTS) with UNCERTAINTY true is refused naming the
 * line as a retired key marked as converted by deleting it ("UNCERTAINTY
 * true (line N of config.train; converted by deleting the line)"); and
 * --uncertainty on the command line of a retrain is refused as the option
 * of the retired key.
 * Before the fix: the potential's line was not read (a WARNING said that
 * it asked the run that wrote it for weights.tadah) and the retrain exited
 * 0; the configuration's line and --uncertainty were requests, refused
 * with OALGO 1 for needing OALGO 3; then the refusal did not mark the
 * line, gave no reason and said to put converted keys in its place. Before
 * every reader refused a potential without the format line: the retrain
 * refused the potential's line as the configuration's, with the reason and
 * the conversion, and retrained the potential with the line deleted. */
TEST_CASE("Subcommand: train -c refuses the UNCERTAINTY line of a potential "
          "and of a configuration",
          "[TadahCLI][train][uncertainty][bias]") {
  ScratchCwd cwd("uncertainty_legacy");
  std::ofstream("db.tadah") << nbta_dataset(false);
  const std::string weights = "WEIGHTS -8.2 -7.9 0.1 -0.05 0.02\n";
  std::ofstream("legacy.tadah") << std::string(kNbTaKeys)
                                << "UNCERTAINTY true\n" << weights;
  write_retrain("legacy.train",
                "CONFIG legacy.tadah\n" + data_block("db.tadah"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "legacy.train", "-o",
                              "re.tadah"});
  const std::string rep = reported(t);
  INFO("retrain: status " << t.status << "\n" << rep);
  CHECK(t.status == 1);
  CHECK(contains(rep, "legacy.tadah (CONFIG on line 1 of legacy.train) has "
                      "WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade "
                      "-p legacy.tadah -o legacy.upgraded.tadah writes it "
                      "with the line, and the CONFIG line then names the "
                      "new file."));
  CHECK_FALSE(std::filesystem::exists("re.tadah"));
  CHECK_FALSE(std::filesystem::exists("weights.tadah"));

  const CliRun up = run_tadah({"tadah", "upgrade", "-p", "legacy.tadah",
                               "-o", "legacy.upgraded.tadah"});
  INFO("upgrade: status " << up.status << "\n" << reported(up));
  REQUIRE(up.status == 0);
  CHECK(contains(up.out, "UNCERTAINTY true (line 16): a retired key. "
                         "Deleting the option, or the UNCERTAINTY line, "
                         "converts it"));
  write_retrain("upgraded.train",
                "CONFIG legacy.upgraded.tadah\n" + data_block("db.tadah"));
  const CliRun ok = run_tadah({"tadah", "train", "-c", "upgraded.train",
                               "-o", "re.tadah"});
  const std::string okrep = reported(ok);
  INFO("converted: status " << ok.status << "\n" << okrep);
  CHECK(ok.status == 0);
  CHECK_FALSE(contains(okrep, "UNCERTAINTY"));
  CHECK_FALSE(std::filesystem::exists("weights.tadah"));
  REQUIRE(std::filesystem::exists("re.tadah"));
  const std::string pot = slurp("re.tadah");
  CHECK(line_tokens(pot, "WEIGHTS").size() == 6u);
  CHECK(line_tokens(pot, "UNCERTAINTY").empty());
  for (const std::string& line : record_of(pot)) {
    INFO("record line: " << line);
    std::istringstream words(line);
    std::string first;
    words >> first;
    CHECK(first != "UNCERTAINTY");
  }

  // The line in a potential with the format line.
  std::ofstream("lined.tadah") << "POTENTIAL_FORMAT 1\n" << kNbTaModel
                               << "UNCERTAINTY true\n" << weights;
  write_retrain("lined.train",
                "CONFIG lined.tadah\n" + data_block("db.tadah"));
  const CliRun l = run_tadah({"tadah", "train", "-c", "lined.train", "-o",
                              "re4.tadah"});
  INFO("format line: status " << l.status << "\n" << reported(l));
  CHECK(l.status == 1);
  CHECK(contains(reported(l),
                 "Key UNCERTAINTY on line 13 of lined.tadah (CONFIG on line "
                 "1 of lined.train) is not accepted here: UNCERTAINTY is a "
                 "retired key, and a potential with the line "
                 "POTENTIAL_FORMAT 1 holds the keys of its model alone"));
  CHECK_FALSE(std::filesystem::exists("re4.tadah"));

  // The line under the writer's note of the retired key.
  write_plain_fit(
      "config.train",
      kNbTaModel +
          std::string(
                      "# UNCERTAINTY is a retired key: tadah train --uncertainty wrote weights.tadah,\n"
                      "# each coefficient of the fit beside a diagonal entry of SIGMA. The errors\n"
                      "# computed from SIGMA were not standard deviations. Replaced by: nothing.\n"
                      "# Deleting the option, or the UNCERTAINTY line, converts it: the fit and its\n"
                      "# coefficients are unaffected.\n"
                      "UNCERTAINTY true\n") +
          nbta_block("db.tadah"));
  const CliRun c = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "re3.tadah"});
  const std::string crep = reported(c);
  INFO("configuration: status " << c.status << "\n" << crep);
  CHECK(c.status == 1);
  CHECK(contains(crep, "UNCERTAINTY true (line "));
  CHECK(contains(crep, " of config.train; converted by deleting the line)"));
  CHECK(contains(crep, "retired"));
  CHECK(contains(crep, "UNCERTAINTY: tadah train --uncertainty wrote "
                       "weights.tadah, each coefficient of the fit beside a "
                       "diagonal entry of SIGMA."));
  CHECK(contains(crep, "Deleting the option, or the UNCERTAINTY line, "
                       "converts it"));
  CHECK(contains(crep, "With this line deleted (in the file that has it"));
  CHECK_FALSE(std::filesystem::exists("re3.tadah"));
  CHECK_FALSE(std::filesystem::exists("weights.tadah"));

  // The option, given to the retrain from the upgraded potential.
  const CliRun u = run_tadah({"tadah", "train", "-c", "upgraded.train",
                              "-o", "re2.tadah", "--uncertainty"});
  const std::string urep = reported(u);
  INFO("--uncertainty: status " << u.status << "\n" << urep);
  CHECK(u.status == 1);
  CHECK(contains(urep, "--uncertainty: UNCERTAINTY is a retired key"));
  CHECK_FALSE(std::filesystem::exists("re2.tadah"));
}

/* Pins: a linear NORM potential (M_BLR BF_Linear, BIAS true, NORM true on
 * the Nb-Ta cells, 5 WEIGHTS) predicts the same energies whatever its NMEAN
 * and NSTDEV hold: a linear model predicts with its converted weights. The
 * potential with NMEAN and NSTDEV of 10 values, the trained 5 preceded by 5
 * others (what `tadah train -c <potential>` wrote before 2.0.0: the
 * potential's values, then the new fit's), exits 0 and writes an
 * energy.pred identical to the trained potential's, as it did before the
 * per-species fix.
 * Before the fix: predict refused it, exit 1, "NORM true: NMEAN has 10
 * values, but the descriptor has DSIZE 5 entries". */
TEST_CASE("Subcommand: predict runs a linear NORM potential whose NMEAN and "
          "NSTDEV a retrain appended to",
          "[TadahCLI][predict][bias][norm]") {
  ScratchCwd cwd("bias_norm_appended");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::string keys = kNbTaModel;
  keys.replace(keys.find("NORM false"), 10, "NORM true");
  write_plain_fit("config", keys + nbta_block("db.tadah"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const std::string pot = slurp("pot.tadah");
  REQUIRE(line_tokens(pot, "NMEAN").size() == 6u);   // key + 5
  REQUIRE(line_tokens(pot, "NSTDEV").size() == 6u);
  // The same potential with 5 other values before each of NMEAN, NSTDEV.
  std::istringstream in(pot);
  std::ostringstream appended;
  for (std::string line; std::getline(in, line);) {
    std::istringstream ss(line);
    std::string key;
    ss >> key;
    if (key == "NMEAN" || key == "NSTDEV") {
      std::vector<std::string> v;
      for (std::string x; ss >> x;) v.push_back(x);
      appended << key;
      for (const std::string& x : v) appended << " " << 1.1 * std::stod(x) + 0.01;
      for (const std::string& x : v) appended << " " << x;
      appended << "\n";
    } else {
      appended << line << "\n";
    }
  }
  std::ofstream("appended.tadah") << appended.str();
  REQUIRE(line_tokens(slurp("appended.tadah"), "NMEAN").size() == 11u);

  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                              "db.tadah", "-o", "energy_pot.pred"});
  INFO("predict pot.tadah: status " << p.status << "\n" << reported(p));
  REQUIRE(p.status == 0);
  const CliRun a = run_tadah({"tadah", "predict", "-p", "appended.tadah",
                              "-d", "db.tadah", "-o", "energy_app.pred"});
  INFO("predict appended.tadah: status " << a.status << "\n" << reported(a));
  CHECK(a.status == 0);
  REQUIRE(std::filesystem::exists("energy_app.pred"));
  CHECK(slurp("energy_app.pred") == slurp("energy_pot.pred"));
}

/* Pins: `tadah predict` refuses (exit 1, no energy.pred) a linear potential
 * with NORM true and BIAS false, M_KRR Kern_Linear and M_BLR BF_Linear on
 * the Nb-Ta cells (3 WEIGHTS, NMEAN and NSTDEV), naming NORM true and BIAS
 * false and saying to retrain: the conversion that wrote such weights took
 * descriptor component 0 for an intercept, so their energies are wrong;
 * tadah train refuses the configuration (NORM true with a linear model
 * needs BIAS true). As an earlier version wrote it (no format line),
 * predict refuses it naming tadah upgrade, and tadah upgrade refuses it
 * with that text and writes nothing; with the format line and the lines of
 * its model, predict refuses it with that text.
 * Before the fix: predict exited 0 and wrote the potential's wrong energies
 * (an M_KRR Kern_Linear NORM potential of the quickstart Ta data predicted
 * -0.44 eV/atom against -8.04 eV/atom of its NORM false fit). */
TEST_CASE("Subcommand: predict refuses a linear potential with NORM true and "
          "BIAS false",
          "[TadahCLI][predict][norm]") {
  ScratchCwd cwd("norm_no_bias");
  std::ofstream("db.tadah") << nbta_dataset(false);
  for (const std::string model : {"MODEL M_KRR Kern_Linear", "MODEL M_BLR BF_Linear"}) {
    std::string keys = kNbTaKeys;
    keys.replace(keys.find("BIAS true"), 9, "BIAS false");
    keys.replace(keys.find("NORM false"), 10, "NORM true");
    keys.replace(keys.find("MODEL M_BLR BF_Linear"), 21, model);
    const std::string values = "WEIGHTS 0.19 -0.8 0.02\n"
                               "NMEAN 0.4 0.3 0.2\nNSTDEV 0.2 0.3 0.4\n";
    std::ofstream("earlier.tadah") << keys << values;
    std::filesystem::remove("energy.pred");
    std::filesystem::remove("earlier.upgraded.tadah");
    {
      const CliRun r = run_tadah({"tadah", "predict", "-p", "earlier.tadah",
                                  "-d", "db.tadah"});
      INFO(model << ", earlier: status " << r.status << "\n" << reported(r));
      CHECK(r.status == 1);
      CHECK_FALSE(std::filesystem::exists("energy.pred"));
      CHECK(contains(reported(r),
                     "earlier.tadah has WEIGHTS and no POTENTIAL_FORMAT line. "
                     "tadah upgrade -p earlier.tadah -o "
                     "earlier.upgraded.tadah writes it with the line."));
      const CliRun u = run_tadah({"tadah", "upgrade", "-p", "earlier.tadah",
                                  "-o", "earlier.upgraded.tadah"});
      const std::string urep = reported(u);
      INFO(model << ", upgrade: status " << u.status << "\n" << urep);
      CHECK(u.status == 1);
      CHECK_FALSE(std::filesystem::exists("earlier.upgraded.tadah"));
      CHECK(contains(urep, "NORM true"));
      CHECK(contains(urep, "BIAS false"));
      CHECK(contains(urep, "retrain"));
    }
    std::string lines = kNbTaModel;
    lines.replace(lines.find("BIAS true"), 9, "BIAS false");
    lines.replace(lines.find("NORM false"), 10, "NORM true");
    lines.replace(lines.find("MODEL M_BLR BF_Linear"), 21, model);
    std::ofstream("pot.tadah") << "POTENTIAL_FORMAT 1\n" << lines << values;
    const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                "db.tadah"});
    const std::string rep = reported(r);
    INFO(model << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
    CHECK(contains(rep, "NORM true"));
    CHECK(contains(rep, "BIAS false"));
    CHECK(contains(rep, "retrain"));
  }
}

/* Pins: `tadah analysis bfunc -c <training configuration> --type 2b -r 1
 * 5 5` plots the D2_Blip5 basis of a configuration with BIAS true and no
 * ATOM (as in the shipped examples/CLI/train_predict/config.train: tadah train
 * takes ATOM from the DBFILE): exit 0, 4 functions x 5 points, and the
 * same output, byte for byte, as with BIAS false (the radial basis does
 * not depend on the intercept columns).
 * Before the fix: exit 1, "BIAS true needs ATOM: BIAS gives one intercept
 * column per ATOM species, and the configuration lists no ATOM species"
 * (the engine built the DC_Selector of a whole model to read the
 * descriptor's basis); with BIAS false it plotted. */
TEST_CASE("Subcommand: analysis bfunc plots the basis of a BIAS true "
          "configuration without ATOM",
          "[TadahCLI][analysis][bias]") {
  ScratchCwd cwd("bfunc_bias_no_atom");
  const std::string keys =
      "DBFILE tdata.db\nINIT2B true\nMODEL M_BLR BF_Linear\n"
      "TYPE2B D2_Blip5 4 4 Ta Ta\nRCTYPE2B Cut_PT\nRCUT2B 5.3\n"
      "SGRID2B GEOM 4 0.1 1.0\nCGRID2B LIN 4 1.0 5.3\nLAMBDA 1e-7\n"
      "OALGO 1\n";
  std::ofstream("config_bias") << keys << "BIAS true\n";
  std::ofstream("config_nobias") << keys << "BIAS false\n";
  const CliRun f = run_tadah({"tadah", "analysis", "bfunc", "-c",
                              "config_nobias", "--type", "2b", "-r", "1",
                              "5", "5", "-o", "nobias.out"});
  INFO("BIAS false: status " << f.status << "\n" << reported(f));
  REQUIRE(f.status == 0);
  const CliRun t = run_tadah({"tadah", "analysis", "bfunc", "-c",
                              "config_bias", "--type", "2b", "-r", "1", "5",
                              "5", "-o", "bias.out"});
  INFO("BIAS true: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  REQUIRE(std::filesystem::exists("bias.out"));
  std::istringstream in(slurp("bias.out"));
  std::size_t rows = 0;
  for (std::string line; std::getline(in, line);)
    if (line.find_first_not_of(" \t") != std::string::npos) ++rows;
  CHECK(rows == 20u);
  CHECK(slurp("bias.out") == slurp("nobias.out"));
}

/* Pins: `tadah analysis bfunc -c config.train --type 2b N -r 1 5.3 5` of
 * the training configuration of examples/CLI/train_predict (a D2_Blip5
 * descriptor and a FITMODE block) prints the same table, byte for byte,
 * as `tadah analysis bfunc -p` of the potential that `tadah train -c
 * config.train` writes: exit 0, 4 functions x 5 points.
 * Before the fix: exit 1, "Invalid key FITMODE on line 12 of config.train
 * (closest key: FIXINDEX)": the task factory read a FITMODE block only in
 * the configuration of tadah train and of the analysis commands that check
 * its data and its bounds. */
TEST_CASE("Subcommand: analysis bfunc -c reads a training configuration "
          "with a FITMODE block",
          "[TadahCLI][analysis][fitmode]") {
  ScratchCwd cwd("bfunc_fitmode");
  const std::filesystem::path example =
      std::filesystem::path(TADAH_CLI_EXAMPLES_DIR) / "train_predict";
  for (const char* name : {"config.train", "tdata.db"})
    std::filesystem::copy_file(example / name, name);
  const CliRun c = run_tadah({"tadah", "analysis", "bfunc", "-c",
                              "config.train", "--type", "2b", "N", "-r", "1",
                              "5.3", "5", "-o", "config.out"});
  INFO("bfunc -c: status " << c.status << "\n" << reported(c));
  REQUIRE(c.status == 0);
  const CliRun t =
      run_tadah({"tadah", "train", "-c", "config.train", "-o", "pot.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const CliRun p = run_tadah({"tadah", "analysis", "bfunc", "-p",
                              "pot.tadah", "--type", "2b", "N", "-r", "1",
                              "5.3", "5", "-o", "pot.out"});
  INFO("bfunc -p: status " << p.status << "\n" << reported(p));
  REQUIRE(p.status == 0);
  std::istringstream in(slurp("config.out"));
  std::size_t rows = 0;
  for (std::string line; std::getline(in, line);)
    if (line.find_first_not_of(" \t") != std::string::npos) ++rows;
  CHECK(rows == 20u);
  CHECK(slurp("config.out") == slurp("pot.out"));
}

/* ---- [nfp-input]: the input files of tadah hpo ------------------------ */

/* The message of the refusal of tadah hpo, which is retired, without the
 * configuration that its files give: what replaces the command, and that
 * tadah hpo with -c, --hpotarget and --validation prints it. */
const char* const kRetiredCommand =
    "tadah hpo is retired: tadah train runs nested fitting, from one "
    "configuration. Replaced by: a configuration with a FITMODE block of "
    "STRATEGY NFP, run with tadah train -c; tadah hpo with -c, --hpotarget "
    "and --validation prints it on standard output from its three files.";

/* Pins: tadah hpo, which is retired, needs -c for the configuration that it
 * prints: `tadah hpo --hpotarget config.hpo`, `tadah hpo --validation
 * config.val` and `tadah hpo --check --hpotarget config.hpo` each exit
 * non-zero with the message alone, which names -c, before any file is
 * read, print nothing on standard output and write no best_pot.tadah. The
 * case needs no Nested Fitting build: the message is the same in both.
 * Before tadah hpo was retired: each was refused at the command line with
 * "<option> requires --config"; before that fix, the three lines passed the
 * command line, and a build with the Nested Fitting Procedure started the
 * run on an empty training configuration and refused it with "INIT2B and
 * INITMB are both false". */
TEST_CASE("Subcommand: hpo without --config is refused at the command line, "
          "naming --config",
          "[TadahCLI][exit-status][nfp-input]") {
  ScratchCwd cwd("nfp_without_config");
  std::ofstream("config.hpo") << "LOSS L2\nPC_ERMSE 0 1\n"
                                 "OPTIM CGRID2B (1) 2.3 2.7\n";
  std::ofstream("config.val") << "DBFILE val.db\n";
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{
           {"tadah", "hpo", "--hpotarget", "config.hpo"},
           {"tadah", "hpo", "--validation", "config.val"},
           {"tadah", "hpo", "--check", "--hpotarget", "config.hpo"}}) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    std::string cmd;
    for (const auto& a : args) cmd += a + " ";
    INFO(cmd << ": status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(r.what == kRetiredCommand);
    CHECK(r.out.empty());
    CHECK_FALSE(contains(rep, "INIT2B and INITMB are both false"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
}

/* Pins: `tadah hpo -h` and `tadah hpo` without options exit non-zero with
 * the message of the refusal of tadah hpo, which is retired, alone: it
 * names -c and --hpotarget, which give the configuration that it prints.
 * The case needs no Nested Fitting build: the message is the same in both.
 * Before tadah hpo was retired: the help said "--config and --hpotarget are
 * required; --validation is optional." and "[Between 2 and 3 of the
 * following options are required]", and `tadah hpo` alone was refused
 * asking for at least 2 options. */
TEST_CASE("Subcommand: hpo -h and hpo without options ask for --config and "
          "--hpotarget",
          "[TadahCLI][exit-status][nfp-input]") {
  ScratchCwd cwd("nfp_input_count");
  for (const std::vector<std::string>& args :
       std::vector<std::vector<std::string>>{{"tadah", "hpo", "-h"},
                                             {"tadah", "hpo"}}) {
    const CliRun r = run_tadah(args);
    INFO(args.back() << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status != 0);
    CHECK(r.what == kRetiredCommand);
    CHECK(r.out.empty());
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
}

/* ---- [not-built]: tadah hpo in a tadah built without NFP -------------- */

namespace {

/* What a tadah built without TADAH_ENABLE_SOLVERS says of hpo: what the build
 * lacks and the option that has it (it was "... which this tadah was built
 * without; reconfigure with -DTADAH_ENABLE_SOLVERS=ON (see Installation)"). */
const char* const kRetiredCommandNotBuilt =
    "tadah hpo needs the Nested Fitting Procedure, which this build of "
    "tadah does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see "
    "Installation) has it";

/* `text` with each run of whitespace one space (the help wraps its lines). */
std::string one_line(const std::string& text) {
  std::string out;
  bool blank = false;
  for (char ch : text) {
    if (std::isspace(static_cast<unsigned char>(ch))) {
      blank = true;
      continue;
    }
    if (blank && !out.empty()) out += ' ';
    blank = false;
    out += ch;
  }
  return out;
}

/* The hpo target of the [not-built] cases: one OPTIM line and a loss. */
void write_nfp_target() {
  std::ofstream("config.hpo") << "LOSS L2\nPC_ERMSE 0 1\n"
                                 "OPTIM CGRID2B (1) 2.3 2.7\n";
}

}  // namespace

#ifndef TADAH_ENABLE_SOLVERS
/* Pins: in a tadah built without TADAH_ENABLE_SOLVERS, `tadah hpo -c
 * config.train --hpotarget config.hpo` exits 1 with "tadah hpo needs the
 * Nested Fitting Procedure, which this build of tadah does not have; a
 * build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) has it" and writes no
 * best_pot.tadah: tadah hpo is retired, and the configuration that its
 * refusal prints for its files needs the reader of a target file, which
 * that build lacks.
 * Before the fix: it exited 1 with "EngineFactory::create: No engine found
 * for HPO". */
TEST_CASE("Subcommand: hpo in a tadah built without NFP is refused, naming "
          "TADAH_ENABLE_SOLVERS",
          "[TadahCLI][exit-status][not-built]") {
  ScratchCwd cwd("nfp_not_built");
  write_ta_dimer_training();
  write_nfp_target();
  {
    const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.train",
                                "--hpotarget", "config.hpo"});
    const std::string rep = reported(r);
    INFO("tadah hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, kRetiredCommandNotBuilt));
    CHECK_FALSE(contains(rep, "No engine found"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
}

/* Pins: in a tadah built without TADAH_ENABLE_SOLVERS, `tadah -h` lists no
 * hpo, and `tadah hpo -h` (status 1) and `tadah explain hpo` (status 0)
 * give the message of the refusal of tadah hpo, which is retired, alone:
 * without its files it needs no build to say what replaces it.
 * Before tadah hpo was retired: `tadah -h` listed hpo as "hpo Searches the
 * hyperparameters of a potential by nested fitting. tadah hpo needs the
 * Nested Fitting Procedure, ...; a build with -DTADAH_ENABLE_SOLVERS=ON (see
 * Installation) has it.", `tadah hpo -h` had the same two sentences, and
 * `tadah explain hpo` ended with a blank line and that message. */
TEST_CASE("Subcommand: tadah -h, tadah hpo -h and tadah explain hpo say "
          "that a tadah built without NFP has no hpo",
          "[TadahCLI][exit-status][not-built]") {
  ScratchCwd cwd("nfp_not_built_help");
  {
    const CliRun r = run_tadah({"tadah", "-h"});
    INFO("tadah -h: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK_FALSE(contains(one_line(r.out), "hpo"));
  }
  {
    const CliRun r = run_tadah({"tadah", "hpo", "-h"});
    INFO("tadah hpo -h: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(r.what == kRetiredCommand);
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "hpo"});
    INFO("tadah explain hpo: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(r.out == std::string(kRetiredCommand) + "\n");
  }
}
#else
/* Pins: in a tadah built with TADAH_ENABLE_SOLVERS, `tadah -h` lists no hpo,
 * and `tadah hpo -h` (status 1) and `tadah explain hpo` (status 0) give the
 * message of the refusal of tadah hpo, which is retired; none of them has
 * the message of a tadah without NFP, kRetiredCommandNotBuilt (whitespace collapsed:
 * the help wraps its lines).
 * Before tadah hpo was retired: `tadah -h` listed hpo as "hpo Searches the
 * hyperparameters of a potential by nested fitting.", and `tadah hpo -h`
 * and `tadah explain hpo` printed its help. */
TEST_CASE("Subcommand: tadah -h, tadah hpo -h and tadah explain hpo of a "
          "tadah built with NFP do not say hpo is not built",
          "[TadahCLI][exit-status][not-built]") {
  ScratchCwd cwd("nfp_built_help");
  for (const auto& args : std::vector<std::vector<std::string>>{
           {"tadah", "-h"}, {"tadah", "hpo", "-h"}, {"tadah", "explain", "hpo"}}) {
    const CliRun r = run_tadah(args);
    INFO(args[1] << ": status " << r.status << "\n" << reported(r));
    CHECK_FALSE(contains(one_line(reported(r)), kRetiredCommandNotBuilt));
  }
  const CliRun h = run_tadah({"tadah", "-h"});
  CHECK(h.status == 0);
  CHECK_FALSE(h.out.empty());
  CHECK_FALSE(contains(one_line(h.out), "hpo"));
  const CliRun help = run_tadah({"tadah", "hpo", "-h"});
  CHECK(help.status == 1);
  CHECK(help.what == kRetiredCommand);
  const CliRun x = run_tadah({"tadah", "explain", "hpo"});
  CHECK(x.status == 0);
  CHECK(x.out == std::string(kRetiredCommand) + "\n");
}
#endif  // TADAH_ENABLE_SOLVERS

/* Pins: `tadah explain MAXEVAL` exits 0 and explains the key of a SOLVER,
 * EXPLORE or INNER block of FITMODE, which only the module of the iterative
 * solvers reads, in every build ("MAXEVAL: a solver setting in a SOLVER,
 * EXPLORE or INNER block.", its synopsis and its text); a tadah built
 * without TADAH_ENABLE_SOLVERS ends it with the line that names the build that
 * has it, "MAXEVAL needs the Nested Fitting Procedure, which this build of
 * tadah does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see
 * Installation) has it." (whitespace collapsed: the line wraps), which a
 * tadah built with it does not print.
 * Before the fix: exit 1, "tadah explain: no command or configuration key
 * 'MAXEVAL'", in both builds. */
TEST_CASE("Subcommand: explain: MAXEVAL is explained in every build, and "
          "one without NFP names the build that reads it",
          "[TadahCLI][exit-status][not-built]") {
  ScratchCwd cwd("explain_maxeval");
  const CliRun r = run_tadah({"tadah", "explain", "MAXEVAL"});
  INFO("tadah explain MAXEVAL: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(r.out.rfind("MAXEVAL: a solver setting in a SOLVER, EXPLORE or INNER "
                    "block.\n  MAXEVAL <n>\n",
                    0) == 0);
  const std::string line =
      "MAXEVAL needs the Nested Fitting Procedure, which this build of tadah "
      "does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) "
      "has it.";
#ifndef TADAH_ENABLE_SOLVERS
  const std::string flat = one_line(r.out);
  CHECK(flat.size() > line.size());
  CHECK(flat.compare(flat.size() - line.size(), line.size(), line) == 0);
#else
  CHECK_FALSE(contains(one_line(r.out), line));
#endif
}

/* Pins: `tadah explain PC_LAMMPS.--hotvar` exits 0 and prints that option
 * of the PC_LAMMPS line, in every build: its head, "--hotvar: an option of
 * a PC_LAMMPS line.", its synopsis, "--hotvar <name> <min> <max>
 * [<initial>]", and its text; `tadah explain PC_LAMMPS` exits 0 and prints
 * the synopsis of each option of the line in the module's registry, from
 * --script to --ncpu, after a text that says the line takes "the options
 * listed below" but those marked refused (whitespace collapsed: the text
 * wraps), the same on the reference page, where the options follow the
 * line too, and --ncpu is headed as refused; `tadah explain FIT` exits 0
 * and prints the form AUTO of the line and its options, RATIO to ASINH,
 * and `tadah explain FIT.RATIO` one of them; `tadah explain FIT.WEIGHTS`
 * exits 1 with "tadah explain: FIT, a key of FITMODE, has no option
 * 'WEIGHTS'; tadah explain FIT lists its options"; `tadah explain --help`
 * names the form <LINE>.<OPTION> of its argument, with `tadah explain
 * PC_LAMMPS.--hotvar`.
 * Before the fix: PC_LAMMPS printed the line alone, whose text says that it
 * takes "the options of this page", and none of them; PC_LAMMPS.--hotvar
 * exited 1 with "tadah explain: no command 'PC_LAMMPS'", FIT.WEIGHTS with
 * "tadah explain: no command 'FIT'", FIT printed no option and FIT.RATIO
 * threw as FIT.WEIGHTS, and the help named no such form. */
TEST_CASE("Subcommand: explain: a line of FITMODE lists its options, "
          "LINE.OPTION prints one, and KEY.NAME of another key is refused",
          "[TadahCLI][exit-status][explain]") {
  ScratchCwd cwd("explain_line_options");
  {
    const CliRun r = run_tadah({"tadah", "explain", "PC_LAMMPS.--hotvar"});
    INFO("PC_LAMMPS.--hotvar: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(r.out.rfind("--hotvar: an option of a PC_LAMMPS line.\n"
                      "  --hotvar <name> <min> <max> [<initial>]\n",
                      0) == 0);
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "PC_LAMMPS"});
    INFO("PC_LAMMPS: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    for (const char* synopsis :
         {"--script <file>",
          "--varloss <name> <target> <weight> [<loss> [<param>]]",
          "--invar <name> <value>", "--outvar <name>", "--failscore <value>",
          "--maxtime <time>", "--hotvar <name> <min> <max> [<initial>]",
          "--failvar <name> [<scale>]", "--ncpu <n>"}) {
      INFO(synopsis);
      CHECK(contains(r.out, "\n  " + std::string(synopsis) + "\n"));
    }
    CHECK(contains(one_line(r.out), "The line takes the options listed "
                                    "below, which start with -- (those "
                                    "marked refused aside),"));
    CHECK(contains(r.out, "\n--ncpu: a refused option of a PC_LAMMPS or "
                          "PC_FAILPROBE line.\n"));
    CHECK_FALSE(contains(r.out, "this page"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "FIT"});
    INFO("FIT: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    for (const char* head :
         {"AUTO: a form of a FIT line.", "RATIO: an option of a FIT AUTO line.",
          "FRAC: an option of a FIT AUTO line.",
          "FLOOR: an option of a FIT AUTO line.",
          "GROUP_FLOOR: an option of a FIT AUTO line.",
          "LIN: an option of a FIT line.", "LOG: an option of a FIT line.",
          "ASINH: an option of a FIT line."}) {
      INFO(head);
      CHECK(contains(r.out, "\n" + std::string(head) + "\n"));
    }
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "FIT.RATIO"});
    INFO("FIT.RATIO: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(r.out.rfind("RATIO: an option of a FIT AUTO line.\n  RATIO <f>\n",
                      0) == 0);
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "FIT.WEIGHTS"});
    INFO("FIT.WEIGHTS: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "tadah explain: FIT, a key of FITMODE, has no "
                                "option 'WEIGHTS'; tadah explain FIT lists "
                                "its options"));
  }
  const CliRun r = run_tadah({"tadah", "explain", "--help"});
  INFO("--help: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "<LINE>.<OPTION>"));
  CHECK(contains(r.out, "tadah explain PC_LAMMPS.--hotvar"));
}

/* ---- [descriptor]: a TYPE2B line needs its list keys -------------------- */

/* Pins: `tadah train` refuses a D2_BP 5 5 model without CGRID2B and
 * SGRID2B: exit 1 naming both keys and the line,
 *   TYPE2B D2_BP takes 5 CGRID2B values and 5 SGRID2B values, but CGRID2B
 *   and SGRID2B are not set: TYPE2B D2_BP 5 5 * *
 * and no potential written; with the grids the same configuration trains
 * (exit 0).
 * Before the fix: a segmentation fault (exit status 139 from the shell)
 * that ends the test process. */
TEST_CASE("Subcommand: train refuses a TYPE2B descriptor without its grid "
          "keys, naming them",
          "[TadahCLI][exit-status][train][descriptor]") {
  ScratchCwd cwd("train_no_grids");
  write_ta_dimers();
  const std::string head =
      "ATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_BP 5 5 * *\nRCTYPE2B Cut_PT\nRCUT2B 4.5\n"
      "BIAS false\nNORM false\n"
      "MODEL M_BLR BF_Linear\n";
  const std::string block =
      plain_fit_block("    VERBOSE 0\n", "db.tadah", "1e-3");
  write_plain_fit("nogrid.train", head + block);
  const CliRun r = run_tadah({"tadah", "train", "-c", "nogrid.train", "-o",
                              "pot.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "TYPE2B D2_BP takes 5 CGRID2B values and 5 SGRID2B "
                      "values, but CGRID2B and SGRID2B are not set: TYPE2B "
                      "D2_BP 5 5 * *"));
  CHECK_FALSE(std::filesystem::exists("pot.tadah"));

  write_plain_fit("grid.train",
                  head + "CGRID2B 2.5 3.0 3.5 4.0 4.5\n"
                         "SGRID2B 0.5 0.5 0.5 0.5 0.5\n" + block);
  const CliRun g = run_tadah({"tadah", "train", "-c", "grid.train", "-o",
                              "pot.tadah"});
  INFO("with the grids: status " << g.status << "\n" << reported(g));
  CHECK(g.status == 0);
  CHECK(std::filesystem::exists("pot.tadah"));
}

/* ---- [oalgo]: fewer data rows than weights ----------------------------- */

namespace {

/* What the OALGO 2 and 4 messages say of the zero data rows. */
const char *const kZeroDataRows =
    " (a data row that is zero in every column adds nothing to the rank: a "
    "row of priority 0, or a row the descriptors make zero, such as the y "
    "and z force rows of a linear molecule along x)";

/* The beginning of the remedies of the OALGO 2 and 4 messages with LAMBDA 0
 * in a run with a FITMODE block, which names the algorithms as its SOLVER
 * block writes them. */
const char *const kBlockRemedies =
    " A fit is possible with TADAH:SVD or TADAH:SVD_EVIDENCE, which give the "
    "minimum-norm weights, with LAMBDA > 0";

/* The configuration that the writer writes of the head of the two cases
 * below (D2_BP 3 3 on db.tadah, energies only, LAMBDA 0, VERBOSE 0) with
 * OALGO <n>: the closed-form algorithm @p algo of its SOLVER block (OALGO 4
 * CHOLESKY, OALGO 2 QR, OALGO 1 SVD). */
std::string few_rows_config(const std::string& algo) {
  return std::string("ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
                     "TYPE2B D2_BP 3 3 Ta Ta\nCGRID2B 0.3 1.0 1.8\n"
                     "SGRID2B 2.0 3.4 5.0\nRCTYPE2B Cut_PT\nRCUT2B 5.0\n"
                     "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n"
                     "\n"
                     "FITMODE\n"
                     "    VERBOSE 0\n"
                     "    DATA\n"
                     "        DBFILE db.tadah\n"
                     "    ENDDATA\n"
                     "    STAGE1\n"
                     "        OBJECTIVE\n"
                     "            FORCE false\n"
                     "            STRESS false\n"
                     "            LAMBDA 0\n"
                     "        ENDOBJECTIVE\n") +
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO " + algo + "\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* Pins: `tadah train` with M_BLR BF_Linear, TYPE2B D2_BP 3 3 (3 weights),
 * two structures and energies only (2 data rows), LAMBDA 0 and OALGO 4
 * (ALGO CHOLESKY in the SOLVER block of the configuration's FITMODE block;
 * OALGO 2 ALGO QR, OALGO 1 ALGO SVD) exits 1 with "TADAH:CHOLESKY cannot
 * fit these 3 weights: the design matrix has 2 data rows for 3 weights,
 * LAMBDA 0: fewer data rows than weights, so it does not have full column
 * rank and the least-squares weights are not unique. A fit is possible with
 * TADAH:SVD or TADAH:SVD_EVIDENCE, which give the minimum-norm weights, with
 * LAMBDA > 0 ...", and writes no potential; ALGO QR the same with
 * "TADAH:QR"; ALGO SVD fits it (exit 0, the minimum-norm weights).
 * Before the fix that names the algorithms of the block: "OALGO 4 (normal
 * equations, Cholesky) cannot fit ... A fit is possible with OALGO 1
 * (DGELSD) or OALGO 3 (SVD), ...", in the numbers of OALGO, which the block
 * does not take.
 * Before the fix: whether OALGO 4 stopped depended on the rounding of
 * Phi^T Phi: the tadah executable exited 0 and wrote 'WEIGHTS
 * -120782.129684208601 36264.9827692464169 -27.1111461915769318' (DPOTRF
 * factored the rounded matrix; with D2_BP 4 4 or 5 5 it stopped), while in
 * this test process DPOTRF stopped with "the matrix Phi^T Phi of the design
 * matrix (2 data rows for 3 weights, LAMBDA 0) is not positive definite (its
 * leading minor of order 3 is not), ..."; OALGO 2 said "the design matrix
 * (2 data rows for 3 weights, LAMBDA 0) does not have full column rank: its
 * column 3 is zero or a linear combination of the columns before it (fewer
 * data rows than weights), ...".
 * Before the fix that states the remedies: the refusal read "... are not
 * unique. Use OALGO 1 (DGELSD) or OALGO 3 (SVD), which give the minimum-norm
 * weights, LAMBDA > 0 ...", an instruction: the check fails. Before the fix
 * of the remedies' wording: "... The fit is made with OALGO 1 (DGELSD) ...",
 * which reads as a fit that was made. */
TEST_CASE("Subcommand: train with OALGO 4 or 2 refuses fewer data rows than "
          "weights",
          "[TadahCLI][exit-status][train][oalgo]") {
  ScratchCwd cwd("train_oalgo_few_rows");
  std::ofstream("db.tadah")
      << "s1\n1.0 1.0 1.0\n-0.30\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
         "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
         "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
         "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n\n"
         "s2\n1.0 1.0 1.0\n-0.24\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.10 0.00 -0.05  -0.27 0.08 0.14\n"
         "Ta 1.66 1.58 1.62  0.19 -0.23 0.06\n"
         "Ta 0.02 -0.08 3.27  0.11 0.16 -0.21\n"
         "Ta 1.69 1.71 5.00  -0.03 -0.01 0.01\n\n";
  const std::string few =
      " cannot fit these 3 weights: the design matrix has 2 data rows for 3 "
      "weights, LAMBDA 0: fewer data rows than weights, so it does not have "
      "full column rank and the least-squares weights are not unique." +
      std::string(kBlockRemedies);
  for (const auto& [oalgo, algo] :
       {std::pair<std::string, std::string>{"4", "CHOLESKY"}, {"2", "QR"}}) {
    INFO("OALGO " << oalgo << " (ALGO " << algo << ")");
    write_plain_fit("c" + oalgo + ".train", few_rows_config(algo));
    const CliRun r = run_tadah({"tadah", "train", "-c", "c" + oalgo + ".train",
                                "-o", "pot" + oalgo + ".tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "TADAH:" + algo + few));
    CHECK_FALSE(contains(rep, "OALGO"));
    CHECK_FALSE(std::filesystem::exists("pot" + oalgo + ".tadah"));
  }
  write_plain_fit("c1.train", few_rows_config("SVD"));
  const CliRun g = run_tadah({"tadah", "train", "-c", "c1.train", "-o",
                              "pot1.tadah"});
  INFO("OALGO 1: status " << g.status << "\n" << reported(g));
  CHECK(g.status == 0);
  CHECK(std::filesystem::exists("pot1.tadah"));
}

/* Pins: the case above with a third structure of energy priority 0 (its
 * priorities line '0.0 1.0 1.0'), whose energy row is zero in the design
 * matrix: `tadah train` with OALGO 4 (ALGO CHOLESKY) exits 1 with
 * "TADAH:CHOLESKY cannot fit these 3 weights: the design matrix has 2
 * non-zero data rows of 3 (a data row that is zero in every column adds
 * nothing to the rank: a row of priority 0, or a row the descriptors make
 * zero, such as the y and z force rows of a linear molecule along x) for 3
 * weights, LAMBDA 0: fewer non-zero data rows than weights, so it does not
 * have full column rank and the least-squares weights are not unique." and
 * the remedies, which name TADAH:SVD and TADAH:SVD_EVIDENCE, and writes no
 * potential; ALGO QR the same with "TADAH:QR"; ALGO SVD fits it (exit 0).
 * Before the fix that names the algorithms of the block, the messages
 * named OALGO 4 (normal equations, Cholesky), OALGO 2 (DGELS, QR), OALGO 1
 * (DGELSD) and OALGO 3 (SVD). Zero rows of priority 1: the
 * next case. (Until the zero-row wording fix the parenthesis was "(a row of
 * weight 0 is zero)", and until the priority wording "a row of weight 0".)
 * Before the fix: the pre-check counted the zero row as data (3 data rows
 * for 3 weights) and LAPACK decided: both exited 1, OALGO 4 with "the
 * matrix Phi^T Phi of the design matrix (3 data rows for 3 weights, LAMBDA
 * 0) is not positive definite (its leading minor of order 3 is not), ..."
 * and OALGO 2 with "the design matrix (3 data rows for 3 weights, LAMBDA 0)
 * does not have full column rank: its column 3 is zero or a linear
 * combination of the columns before it, ..." (whether DPOTRF stops depends
 * on the rounding of Phi^T Phi: on 2 other rows, of sine values, and a
 * zero row for 3 weights, test_linear_regressor_messages.cpp's OALGO 4
 * fitted without an error).
 * Before the fix that states the remedies: the refusal read "... are not
 * unique. Use OALGO 1 (DGELSD) or OALGO 3 (SVD), which give the minimum-norm
 * weights, LAMBDA > 0 ...", an instruction: the check fails. Before the fix
 * of the remedies' wording: "... The fit is made with OALGO 1 (DGELSD) ...",
 * which reads as a fit that was made. */
TEST_CASE("Subcommand: train with OALGO 4 or 2 refuses fewer non-zero data "
          "rows than weights, a structure of priority 0 included",
          "[TadahCLI][exit-status][train][oalgo]") {
  ScratchCwd cwd("train_oalgo_weight_zero_rows");
  std::ofstream("db.tadah")
      << "s1\n1.0 1.0 1.0\n-0.30\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
         "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
         "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
         "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n\n"
         "s2\n1.0 1.0 1.0\n-0.24\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.10 0.00 -0.05  -0.27 0.08 0.14\n"
         "Ta 1.66 1.58 1.62  0.19 -0.23 0.06\n"
         "Ta 0.02 -0.08 3.27  0.11 0.16 -0.21\n"
         "Ta 1.69 1.71 5.00  -0.03 -0.01 0.01\n\n"
         "s3\n0.0 1.0 1.0\n-0.27\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.00 0.04 0.03  0.12 -0.05 0.07\n"
         "Ta 1.64 1.66 1.70  -0.11 0.09 -0.02\n"
         "Ta 0.06 -0.02 3.30  0.03 0.10 -0.08\n"
         "Ta 1.66 1.63 4.96  -0.05 -0.12 0.06\n\n";
  const std::string few =
      " cannot fit these 3 weights: the design matrix has 2 non-zero data "
      "rows of 3" + std::string(kZeroDataRows) + " for 3 weights, LAMBDA 0: "
      "fewer non-zero data rows than weights, so it does not have full column "
      "rank and the least-squares weights are not unique." +
      std::string(kBlockRemedies);
  for (const auto& [oalgo, algo] :
       {std::pair<std::string, std::string>{"4", "CHOLESKY"}, {"2", "QR"}}) {
    INFO("OALGO " << oalgo << " (ALGO " << algo << ")");
    write_plain_fit("c" + oalgo + ".train", few_rows_config(algo));
    const CliRun r = run_tadah({"tadah", "train", "-c", "c" + oalgo + ".train",
                                "-o", "pot" + oalgo + ".tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "TADAH:" + algo + few));
    CHECK_FALSE(contains(rep, "OALGO"));
    CHECK_FALSE(std::filesystem::exists("pot" + oalgo + ".tadah"));
  }
  write_plain_fit("c1.train", few_rows_config("SVD"));
  const CliRun g = run_tadah({"tadah", "train", "-c", "c1.train", "-o",
                              "pot1.tadah"});
  INFO("OALGO 1: status " << g.status << "\n" << reported(g));
  CHECK(g.status == 0);
  CHECK(std::filesystem::exists("pot1.tadah"));
}

/* Pins: data rows that are zero with priority 1 are counted as zero, and
 * the message does not blame priority 0 (every priorities line is '1.0 1.0
 * 1.0'): `tadah train` with OALGO 4 and with OALGO 2 (ALGO CHOLESKY and
 * ALGO QR in the FITMODE block of its configuration) exits 1 and writes no
 * potential,
 *  - on a Ta dimer along x with FORCE true and TYPE2B D2_BP 4 4 (4
 *    weights), whose y and z force rows are zero (1 energy and 6 force
 *    rows, 3 not zero): "... cannot fit these 4 weights: the design matrix
 *    has 3 non-zero data rows of 7 (a data row that is zero in every
 *    column adds nothing to the rank: a row of priority 0, or a row the
 *    descriptors make zero, such as the y and z force rows of a linear
 *    molecule along x) for 4 weights, LAMBDA 0: fewer non-zero data rows
 *    than weights, ...";
 *  - on the two structures of the cases above and an isolated Ta atom (no
 *    neighbour within RCUT2B 5 in a 30 A box), energies only, BIAS false,
 *    D2_BP 3 3, whose energy row is zero: "... cannot fit these 3 weights:
 *    the design matrix has 2 non-zero data rows of 3 (a data row that is
 *    zero ...) for 3 weights, ...".
 * Before the fix: the counts and the refusals were the same, but the
 * parenthesis was "(a row of weight 0 is zero)", which sent the user to
 * look for a weight 0 that none of these rows has.
 * Before the fix that states the remedies: the refusal read "... are not
 * unique. Use OALGO 1 (DGELSD) or OALGO 3 (SVD), which give the minimum-norm
 * weights, LAMBDA > 0 ...", an instruction: the check fails. Before the fix
 * of the remedies' wording: "... The fit is made with OALGO 1 (DGELSD) ...",
 * which reads as a fit that was made.
 * Before the fix that names the algorithms of the block: the messages began
 * "OALGO 4 (normal equations, Cholesky)" and "OALGO 2 (DGELS, QR)", and
 * their remedies named OALGO 1 (DGELSD) and OALGO 3 (SVD). */
TEST_CASE("Subcommand: train with OALGO 4 or 2 counts zero data rows of "
          "priority 1, a dimer's y and z forces and an isolated atom's energy",
          "[TadahCLI][exit-status][train][oalgo]") {
  ScratchCwd cwd("train_oalgo_zero_rows_weight_one");
  std::ofstream("dimer.tadah")
      << "dimer\n1.0 1.0 1.0\n-1.20\n"
         "20.0 0.0 0.0\n0.0 20.0 0.0\n0.0 0.0 20.0\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 5.0 5.0 5.0  0.31 0.0 0.0\n"
         "Ta 7.3 5.0 5.0  -0.31 0.0 0.0\n\n";
  std::ofstream("isolated.tadah")
      << "s1\n1.0 1.0 1.0\n-0.30\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
         "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
         "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
         "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n\n"
         "s2\n1.0 1.0 1.0\n-0.24\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.10 0.00 -0.05  -0.27 0.08 0.14\n"
         "Ta 1.66 1.58 1.62  0.19 -0.23 0.06\n"
         "Ta 0.02 -0.08 3.27  0.11 0.16 -0.21\n"
         "Ta 1.69 1.71 5.00  -0.03 -0.01 0.01\n\n"
         "isolated Ta atom\n1.0 1.0 1.0\n-0.01\n"
         "30.0 0.0 0.0\n0.0 30.0 0.0\n0.0 0.0 30.0\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.0 0.0 0.0  0.0 0.0 0.0\n\n";
  // The configuration that the writer writes of the lines common to both
  // fits (ATOM Ta, Cut_PT 5 A, STRESS false, VERBOSE 0, LAMBDA 0), the
  // dataset db, the descriptor `model`, FORCE `force` and OALGO <n> (the
  // ALGO `algo`).
  auto config = [](const std::string& db, const std::string& model,
                   const std::string& force, const std::string& algo) {
    return "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\nRCTYPE2B Cut_PT\n"
           "RCUT2B 5.0\nBIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
           model +
           "\n"
           "FITMODE\n"
           "    VERBOSE 0\n"
           "    DATA\n"
           "        DBFILE " + db + "\n"
           "    ENDDATA\n"
           "    STAGE1\n"
           "        OBJECTIVE\n"
           "            STRESS false\n"
           "            LAMBDA 0\n"
           "            FORCE " + force + "\n"
           "        ENDOBJECTIVE\n"
           "        SOLVER\n"
           "            LIB TADAH\n"
           "            ALGO " + algo + "\n"
           "        ENDSOLVER\n"
           "    ENDSTAGE1\n"
           "ENDFITMODE\n";
  };
  const std::string dimer_model =
      "TYPE2B D2_BP 4 4 Ta Ta\nCGRID2B 0.3 1.0 1.8 2.5\n"
      "SGRID2B 2.0 3.4 5.0 1.0\n";
  const std::string isolated_model =
      "TYPE2B D2_BP 3 3 Ta Ta\nCGRID2B 0.3 1.0 1.8\nSGRID2B 2.0 3.4 5.0\n";
  const std::string tail =
      " LAMBDA 0: fewer non-zero data rows than weights, so it does not have "
      "full column rank and the least-squares weights are not unique." +
      std::string(kBlockRemedies);
  for (const auto& [oalgo, algo] :
       {std::pair<std::string, std::string>{"4", "CHOLESKY"}, {"2", "QR"}}) {
    for (const auto& [label, text, expected] :
         {std::tuple<std::string, std::string, std::string>{
              "dimer", config("dimer.tadah", dimer_model, "true", algo),
              " cannot fit these 4 weights: the design matrix has 3 non-zero "
              "data rows of 7" + std::string(kZeroDataRows) + " for 4 weights,"},
          {"isolated", config("isolated.tadah", isolated_model, "false", algo),
           " cannot fit these 3 weights: the design matrix has 2 non-zero data "
           "rows of 3" + std::string(kZeroDataRows) + " for 3 weights,"}}) {
      INFO(label << ", OALGO " << oalgo << " (ALGO " << algo << ")");
      const std::string base = label + oalgo;
      write_plain_fit(base + ".train", text);
      const CliRun r = run_tadah({"tadah", "train", "-c", base + ".train",
                                  "-o", base + ".pot"});
      const std::string rep = reported(r);
      INFO("status " << r.status << "\n" << rep);
      CHECK(r.status == 1);
      CHECK(contains(rep, "TADAH:" + algo + expected + tail));
      CHECK_FALSE(contains(rep, "OALGO"));
      CHECK_FALSE(contains(rep, "weight 0 is zero"));
      CHECK_FALSE(std::filesystem::exists(base + ".pot"));
    }
  }
}

/* Pins: in a run with a FITMODE block, the texts of the linear fit of
 * stage 1 name its algorithm as the SOLVER block writes it and its rank
 * threshold RANK_TOL, and their remedies name only algorithms that the
 * block takes. Three configurations of H2 (D2_BP 4 4, 4 weights; two
 * structures, energies only: 2 data rows; LAMBDA 0):
 *  - ALGO QR: exits 1 with "TADAH:QR cannot fit these 4 weights: the design
 *    matrix has 2 data rows for 4 weights, LAMBDA 0: fewer data rows than
 *    weights, so it does not have full column rank and the least-squares
 *    weights are not unique. A fit is possible with TADAH:SVD or
 *    TADAH:SVD_EVIDENCE, which give the minimum-norm weights, with LAMBDA >
 *    0 (a ridge penalty makes every column it penalises full rank; it does
 *    not penalise the intercept columns of BIAS), or with more data
 *    (structures, FORCE or STRESS rows).", and writes no potential;
 *  - ALGO CHOLESKY: the same with "TADAH:CHOLESKY";
 *  - ALGO QR with the line FIX WEIGHTS (1) 0.1 in STAGE1: exits 1 with
 *    "TADAH:QR cannot fit these 3 free weights (the FIX lines of STAGE1
 *    hold 1 of the 4 weights): the design matrix has 2 data rows for 3
 *    weights, ...", and writes no potential;
 *  - ALGO SVD_EVIDENCE with RANK_TOL 0.999: exits 0, writes the potential
 *    and warns "TADAH:SVD_EVIDENCE: 3 of 4 singular directions of the
 *    design matrix are at or below the rank threshold (RANK_TOL 0.999 times
 *    the largest singular value): the solve leaves them out of the
 *    coefficients.".
 * No text names OALGO or FIXINDEX.
 * Before the fix: "OALGO 2 (DGELS, QR) cannot fit these 4 weights: ... A fit
 * is possible with OALGO 1 (DGELSD) or OALGO 3 (SVD), ...", the same with
 * "OALGO 4 (normal equations, Cholesky)", and "OALGO 3: 3 of 4 singular
 * directions ... (OALGO's rcond 0.999 times the largest singular value)
 * ...": OALGO, which the block does not take, and "SVD" for the algorithm
 * that the block calls TADAH:SVD_EVIDENCE; with the FIX line, "OALGO 2
 * (DGELS, QR) cannot fit these 3 free weights (FIXINDEX pins 1 of the 4
 * weights): ...". */
TEST_CASE("Subcommand: train with a FITMODE block names the algorithm of its "
          "SOLVER block and RANK_TOL in the texts of the linear fit",
          "[TadahCLI][exit-status][train][oalgo]") {
  ScratchCwd cwd("train_oalgo_block_terms");
  std::ofstream("h2.db")
      << "H2 at 0.8 A\n1 1 1\n-1.2 0\n6 0 0\n0 6 0\n0 0 6\n"
         "0.01 0 0\n0 0.01 0\n0 0 0.01\n"
         "H 0 0 0 0.1 0 0\nH 0.8 0 0 -0.1 0 0\n\n"
         "H2 at 1.0 A\n1 1 1\n-1.3 0\n6 0 0\n0 6 0\n0 0 6\n"
         "0.01 0 0\n0 0.01 0\n0 0 0.01\n"
         "H 0 0 0 0.1 0 0\nH 1.0 0 0 -0.1 0 0\n\n";
  // The configuration of the algorithm @p algo, with the line @p rank_tol
  // in its SOLVER block and the line @p fix in STAGE1 when they are not
  // empty.
  auto config = [](const std::string& algo, const std::string& rank_tol,
                   const std::string& fix = std::string()) {
    return "ATOM H\nWATOM 1.0\nINIT2B true\nINITMB false\n"
           "TYPE2B D2_BP 4 4 H H\nCGRID2B 0.5 1.0 1.5 2.0\n"
           "SGRID2B 0.5 0.5 0.5 0.5\nRCTYPE2B Cut_PT\nRCUT2B 5.0\n"
           "MODEL M_BLR BF_Linear\n"
           "\n"
           "FITMODE\n"
           "    STRATEGY SINGLE\n"
           "    DATA\n"
           "        ID train\n"
           "        DBFILE h2.db\n"
           "    ENDDATA\n"
           "    STAGE1\n"
           "        TRAINING train\n" +
           (fix.empty() ? std::string() : "        " + fix + "\n") +
           "        OBJECTIVE\n"
           "            FORCE false\n"
           "            STRESS false\n"
           "            LAMBDA 0\n"
           "        ENDOBJECTIVE\n"
           "        SOLVER\n"
           "            LIB TADAH\n"
           "            ALGO " + algo + "\n" +
           (rank_tol.empty() ? std::string()
                             : "            RANK_TOL " + rank_tol + "\n") +
           "        ENDSOLVER\n"
           "    ENDSTAGE1\n"
           "ENDFITMODE\n";
  };
  const std::string few =
      " cannot fit these 4 weights: the design matrix has 2 data rows for 4 "
      "weights, LAMBDA 0: fewer data rows than weights, so it does not have "
      "full column rank and the least-squares weights are not unique. A fit "
      "is possible with TADAH:SVD or TADAH:SVD_EVIDENCE, which give the "
      "minimum-norm weights, with LAMBDA > 0 (a ridge penalty makes every "
      "column it penalises full rank; it does not penalise the intercept "
      "columns of BIAS), or with more data (structures, FORCE or STRESS "
      "rows).";
  for (const std::string algo : {"QR", "CHOLESKY"}) {
    INFO("ALGO " << algo);
    const std::string name = "rows_" + algo;
    write_plain_fit(name + ".train", config(algo, ""));
    const CliRun r = run_tadah({"tadah", "train", "-c", name + ".train", "-o",
                                name + ".tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "TADAH:" + algo + few));
    CHECK_FALSE(contains(rep, "OALGO"));
    CHECK_FALSE(std::filesystem::exists(name + ".tadah"));
  }
  write_plain_fit("fixed.train", config("QR", "", "FIX WEIGHTS (1) 0.1"));
  const CliRun f = run_tadah({"tadah", "train", "-c", "fixed.train", "-o",
                              "fixed.tadah"});
  const std::string fixed = reported(f);
  INFO("FIX WEIGHTS (1): status " << f.status << "\n" << fixed);
  CHECK(f.status == 1);
  CHECK(contains(fixed,
                 "TADAH:QR cannot fit these 3 free weights (the FIX lines of "
                 "STAGE1 hold 1 of the 4 weights): the design matrix has 2 "
                 "data rows for 3 weights, LAMBDA 0: fewer data rows than "
                 "weights, so it does not have full column rank and the "
                 "least-squares weights are not unique. A fit is possible "
                 "with TADAH:SVD or TADAH:SVD_EVIDENCE"));
  CHECK_FALSE(contains(fixed, "OALGO"));
  CHECK_FALSE(contains(fixed, "FIXINDEX"));
  CHECK_FALSE(std::filesystem::exists("fixed.tadah"));
  write_plain_fit("ranktol.train", config("SVD_EVIDENCE", "0.999"));
  const CliRun w = run_tadah({"tadah", "train", "-c", "ranktol.train", "-o",
                              "ranktol.tadah"});
  const std::string rep = reported(w);
  INFO("status " << w.status << "\n" << rep);
  CHECK(w.status == 0);
  CHECK(contains(rep,
                 "TADAH:SVD_EVIDENCE: 3 of 4 singular directions of the "
                 "design matrix are at or below the rank threshold (RANK_TOL "
                 "0.999 times the largest singular value): the solve leaves "
                 "them out of the coefficients."));
  CHECK_FALSE(contains(rep, "OALGO"));
  CHECK(std::filesystem::exists("ranktol.tadah"));
}

/* ---- [eam]: D2_EAM and DM_EAM read the setfl file named by SETFL ------ */

namespace {

/* A single-element (Ta) setfl file with analytic tables, cutoff `rc_text`
 * (4.5 A unless given), rc: F(rho) = -sqrt(rho) on rho in [0, 50],
 * rho(r) = (rc - r)^2 and phi(r) = 0.5 (rc - r)^3 (z2r = r phi) below the
 * cutoff, 0 beyond (tables to 5 A). */
std::string small_ta_setfl(const std::string& rc_text = "4.5") {
  const int nrho = 501, nr = 501;
  const double drho = 0.1, dr = 0.01, rc = std::stod(rc_text);
  std::ostringstream os;
  os.precision(17);
  os << "Small Ta setfl of the DM_EAM CLI test\nanalytic tables\n\n"
     << "1 Ta\n"
     << nrho << " " << drho << " " << nr << " " << dr << " " << rc_text
     << "\n"
     << "73 180.95 3.304 bcc\n";
  for (int i = 0; i < nrho; ++i) os << -std::sqrt(i * drho) << "\n";
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? (rc - r) * (rc - r) : 0.0) << "\n";
  }
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? r * 0.5 * (rc - r) * (rc - r) * (rc - r) : 0.0) << "\n";
  }
  return os.str();
}

/* A two-atom bcc Ta cell with lattice parameter `a`, energy `e`, no forces. */
std::string bcc_ta_entry(const std::string& label, double a, double e) {
  std::ostringstream os;
  os.precision(17);
  os << label << "\n1 1 1\n" << e << " 0.0\n"
     << a << " 0 0\n0 " << a << " 0\n0 0 " << a << "\n"
     << "0 0 0\n0 0 0\n0 0 0\n"
     << "Ta 0 0 0 0 0 0\n"
     << "Ta " << a / 2 << " " << a / 2 << " " << a / 2 << " 0 0 0\n\n";
  return os.str();
}

/* The lines @p lines of a model that reads a setfl file (its INIT2B,
 * TYPE2B, ..., SETFL lines) as the potential eam_model.tadah, with
 * @p weights linear parameters of 1, and the line of a configuration that
 * includes it: a fit takes D2_EAM and DM_EAM, below C^3, from the lines of
 * a potential alone. */
std::string eam_model(const std::string& lines, int weights) {
  std::ofstream os("eam_model.tadah");
  os << "POTENTIAL_FORMAT 1\n" << lines << "WEIGHTS";
  for (int i = 0; i < weights; ++i) os << " 1";
  os << "\n";
  return "CONFIG eam_model.tadah\n";
}

}  // namespace

/* Pins: `tadah train` builds a DM_EAM model from a configuration file, the
 * many-body block alone (INIT2B false) and with the D2_EAM pair term, both
 * reading the one SETFL file (`TYPEMB DM_EAM 0 Ta Ta`, `TYPE2B D2_EAM 0 Ta
 * Ta`, the cutoffs the file's 4.5 A; the lines of a potential that the
 * configuration includes, as a fit takes them from a potential alone):
 * exit 0, and the potential carries
 * `SETFL eam_small.alloy` and the TYPEMB (and TYPE2B) line as written;
 * `tadah predict` loads that potential (exit 0) and writes energy.pred.
 * Before the fix: DM_EAM read its setfl path from TYPEMB parameter 1, the
 * placeholder the TYPEMB format requires to be an unsigned integer, so no
 * configuration could build it: train exited 1 with "EAMSetflIO: setfl file
 * does not exist: 0" and wrote no potential. */
TEST_CASE("Subcommand: train builds a DM_EAM model from the SETFL file",
          "[TadahCLI][train][eam]") {
  ScratchCwd cwd("train_dm_eam");
  { std::ofstream os("eam_small.alloy"); os << small_ta_setfl(); }
  {
    std::ofstream os("db.tadah");
    os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
       << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
       << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1);
  }
  for (const bool with_pair : {false, true}) {
    INFO("D2_EAM pair term: " << with_pair);
    for (const char* f : {"pot.tadah", "energy.pred"})
      std::filesystem::remove(f);
    write_plain_fit(
        "config",
        std::string("ATOM Ta\nWATOM 1\n") +
            eam_model(std::string(with_pair
                                      ? "INIT2B true\nTYPE2B D2_EAM 0 Ta Ta\n"
                                        "RCTYPE2B Cut_Dummy\nRCUT2B 4.5\n"
                                      : "INIT2B false\n") +
                          "INITMB true\nTYPEMB DM_EAM 0 Ta Ta\n"
                          "RCTYPEMB Cut_Dummy\nRCUTMB 4.5\n"
                          "SETFL eam_small.alloy\n",
                      with_pair ? 2 : 1) +
            "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
            plain_fit_block("    VERBOSE 0\n", "db.tadah", "1e-3"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    INFO("train status " << t.status << "\n" << reported(t));
    CHECK_FALSE(contains(reported(t), "does not exist"));
    REQUIRE(t.status == 0);
    REQUIRE(std::filesystem::exists("pot.tadah"));
    const std::string pot = slurp("pot.tadah");
    INFO("pot.tadah:\n" << pot);
    CHECK(line_tokens(pot, "SETFL") ==
          std::vector<std::string>{"SETFL", "eam_small.alloy"});
    CHECK(line_tokens(pot, "TYPEMB") ==
          std::vector<std::string>{"TYPEMB", "DM_EAM", "0", "Ta", "Ta"});
    if (with_pair)
      CHECK(line_tokens(pot, "TYPE2B") ==
            std::vector<std::string>{"TYPE2B", "D2_EAM", "0", "Ta", "Ta"});

    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                "db.tadah"});
    INFO("predict status " << p.status << "\n" << reported(p));
    CHECK(p.status == 0);
    CHECK(std::filesystem::exists("energy.pred"));
  }
}

/* Pins: `tadah train` refuses an EAM cutoff other than the setfl file's
 * (4.5 A): a DM_EAM model with RCUTMB 3.5, and a D2_EAM model with RCUT2B
 * 3.5, exit 1 naming the descriptor, the key, both values and the file,
 *   DM_EAM: RCUTMB 3.5 differs from the cutoff 4.5 of the setfl file
 *   'eam_small.alloy' (SETFL); the RCUTMB of DM_EAM is the file's cutoff,
 *   4.5.
 * and write no potential.
 * Before the fix: both exited 0 and wrote a potential that records the
 * file's cutoff (RCUTMB 4.5, RCUT2B 4.5), while the weights had been fitted
 * with the descriptor evaluated at 3.5, so `tadah predict` on that file
 * evaluated a model that was never fitted.
 * Before the fix that states the rule: the refusal ended "(SETFL); set RCUTMB
 * to the file's cutoff, 4.5.", an instruction: the check fails. */
TEST_CASE("Subcommand: train refuses an EAM cutoff other than the setfl "
          "file's",
          "[TadahCLI][train][eam]") {
  ScratchCwd cwd("train_eam_cutoff");
  { std::ofstream os("eam_small.alloy"); os << small_ta_setfl(); }
  {
    std::ofstream os("db.tadah");
    os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
       << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
       << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1);
  }
  for (const bool pair : {false, true}) {
    const std::string label = pair ? "D2_EAM" : "DM_EAM";
    const std::string key = pair ? "RCUT2B" : "RCUTMB";
    INFO(label << " with " << key << " 3.5");
    std::filesystem::remove("pot.tadah");
    write_plain_fit(
        "config",
        std::string("ATOM Ta\nWATOM 1\n") +
            (pair ? "INIT2B true\nTYPE2B D2_EAM 0 Ta Ta\n"
                    "RCTYPE2B Cut_Dummy\nRCUT2B 3.5\nINITMB false\n"
                  : "INIT2B false\nINITMB true\nTYPEMB DM_EAM 0 Ta Ta\n"
                    "RCTYPEMB Cut_Dummy\nRCUTMB 3.5\n") +
            "SETFL eam_small.alloy\n"
            "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
            plain_fit_block("    VERBOSE 0\n", "db.tadah", "0"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string rep = reported(t);
    INFO("train status " << t.status << "\n" << rep);
    const std::string pot = std::filesystem::exists("pot.tadah")
                                ? slurp("pot.tadah")
                                : std::string("(none)");
    INFO("pot.tadah:\n" << pot);
    CHECK(t.status == 1);
    CHECK(contains(rep, label + ": " + key +
                            " 3.5 differs from the cutoff 4.5 of the setfl "
                            "file 'eam_small.alloy' (SETFL); the " + key +
                            " of " + label + " is the file's cutoff, 4.5."));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

namespace {

/* The significant digits of a decimal token (leading zeros, sign, point
 * and exponent do not count). */
std::size_t significant_digits(const std::string& tok) {
  const std::string mant = tok.substr(0, tok.find_first_of("eE"));
  std::size_t n = 0;
  bool lead = true;
  for (const char ch : mant) {
    if (ch < '0' || ch > '9') continue;
    if (lead && ch == '0') continue;
    lead = false;
    ++n;
  }
  return n;
}

/* The NUMERIC EAM case of `label`: its lines of the model (the setfl
 * file eam_rc.alloy), its number of linear parameters and the line of the
 * cutoff key it writes. */
struct NumericEamCase {
  const char* label;
  const char* config;
  int weights;
  const char* key;
  std::vector<std::string> cutoff_line;
};

}  // namespace

/* Pins: `tadah train` with NUMERIC 6 and with NUMERIC 3 of a model that
 * reads the setfl file eam_rc.alloy, whose cutoff is 4.51234567891 (12
 * significant digits), writes the cutoff exactly and `tadah predict` loads
 * the potential (exit 0, energy.pred written), the lines of each model
 * those of a potential that the configuration includes, as a fit takes
 * them from a potential alone: D2_EAM ('RCUT2B
 * 4.51234567891'), DM_EAM ('RCUTMB 4.51234567891') and a D2_mJoin of D2_BP
 * and D2_EAM ('RCUT2B 4.123456789 4.51234567891', the D2_BP cutoff exact
 * too), each WEIGHTS value with at most NUMERIC significant digits (the
 * rounding NUMERIC asks for).
 * Before the fix: train wrote the cutoff rounded ('RCUT2B 4.51235',
 * 'RCUT2B 4.51' at NUMERIC 3; the mJoin line '4.12346 4.51235'), with only
 * the general NUMERIC warning, and predict exited 1 on the potential train
 * had just written: 'D2_EAM: RCUT2B 4.51235 differs from the cutoff
 * 4.51234567891 of the setfl file 'eam_rc.alloy' (SETFL); set RCUT2B to the
 * file's cutoff, 4.51234567891.' */
TEST_CASE("Subcommand: train with NUMERIC below 17 writes the EAM cutoff "
          "exactly and predict loads the potential",
          "[TadahCLI][train][eam][numeric]") {
  ScratchCwd cwd("train_eam_numeric");
  { std::ofstream os("eam_rc.alloy"); os << small_ta_setfl("4.51234567891"); }
  {
    std::ofstream os("db.tadah");
    os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
       << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
       << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1);
  }
  const std::vector<NumericEamCase> cases = {
      {"D2_EAM",
       "INIT2B true\nTYPE2B D2_EAM 0 Ta Ta\nRCTYPE2B Cut_Dummy\n"
       "RCUT2B 4.51234567891\nINITMB false\n",
       1, "RCUT2B", {"RCUT2B", "4.51234567891"}},
      {"DM_EAM",
       "INIT2B false\nINITMB true\nTYPEMB DM_EAM 0 Ta Ta\n"
       "RCTYPEMB Cut_Dummy\nRCUTMB 4.51234567891\n",
       1, "RCUTMB", {"RCUTMB", "4.51234567891"}},
      {"D2_mJoin D2_BP + D2_EAM",
       "INIT2B true\nTYPE2B D2_mJoin\nTYPE2B D2_BP 2 2 Ta Ta\n"
       "TYPE2B D2_EAM 0 Ta Ta\nRCTYPE2B Cut_PT Cut_Dummy\n"
       "RCUT2B 4.123456789 4.51234567891\nCGRID2B 2.6 3.3\n"
       "SGRID2B 1.0 1.0\nINITMB false\n",
       3, "RCUT2B", {"RCUT2B", "4.123456789", "4.51234567891"}}};
  for (const NumericEamCase& tc : cases) {
    for (const int numeric : {6, 3}) {
      INFO(tc.label << ", NUMERIC " << numeric);
      for (const char* f : {"pot.tadah", "energy.pred"})
        std::filesystem::remove(f);
      write_plain_fit(
          "config",
          std::string("ATOM Ta\nWATOM 1\n") +
              eam_model(std::string(tc.config) + "SETFL eam_rc.alloy\n",
                        tc.weights) +
              "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
              plain_fit_block("    NUMERIC " + std::to_string(numeric) +
                                  "\n    VERBOSE 0\n",
                              "db.tadah", "1e-3"));
      const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                  "pot.tadah"});
      INFO("train status " << t.status << "\n" << reported(t));
      REQUIRE(t.status == 0);
      REQUIRE(std::filesystem::exists("pot.tadah"));
      const std::string pot = slurp("pot.tadah");
      INFO("pot.tadah:\n" << pot);
      CHECK(line_tokens(pot, tc.key) == tc.cutoff_line);
      const std::vector<std::string> w = line_tokens(pot, "WEIGHTS");
      REQUIRE(w.size() > 1);
      for (std::size_t i = 1; i < w.size(); ++i)
        CHECK(significant_digits(w[i]) <= static_cast<std::size_t>(numeric));

      const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah",
                                  "-d", "db.tadah"});
      INFO("predict status " << p.status << "\n" << reported(p));
      CHECK_FALSE(contains(reported(p), "differs from the cutoff"));
      CHECK(p.status == 0);
      CHECK(std::filesystem::exists("energy.pred"));
    }
  }
}

/* Pins: `tadah train` of a D2_Blip5 model with NUMERIC 6 and NUMERIC 3 writes
 * its cutoff and grids exactly, 'RCUT2B 5.123456789', 'CGRID2B 2.81234567
 * 3.51234567 4.21234567', 'SGRID2B 2.0123456789 2 2' (the shortest text
 * that reads back as the configured value), every WEIGHTS value with at
 * most NUMERIC significant digits and at least one with exactly NUMERIC
 * (they are fitted numbers), and `tadah predict` loads the potential.
 * Before the fix: the cutoff and grids were rounded like the weights
 * ('RCUT2B 5.12346', 'CGRID2B 2.81235 3.51235 4.21235', 'SGRID2B 2.01235 2
 * 2' at NUMERIC 6), so the potential described another descriptor than the
 * one its weights were fitted with. The weights' rounding passes as well (a
 * pin: NUMERIC still rounds them). */
TEST_CASE("Subcommand: train with NUMERIC below 17 rounds the weights and "
          "writes the cutoff and grids exactly",
          "[TadahCLI][train][numeric]") {
  ScratchCwd cwd("train_blip_numeric");
  {
    std::ofstream os("db.tadah");
    os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
       << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
       << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1)
       << bcc_ta_entry("bcc-Ta-3.40", 3.40, -15.9);
  }
  for (const int numeric : {6, 3}) {
    INFO("NUMERIC " << numeric);
    for (const char* f : {"pot.tadah", "energy.pred"})
      std::filesystem::remove(f);
    write_plain_fit(
        "config",
        "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
        "TYPE2B D2_Blip5 3 3 Ta Ta\nRCTYPE2B Cut_PT\n"
        "RCUT2B 5.123456789\nCGRID2B 2.81234567 3.51234567 4.21234567\n"
        "SGRID2B 2.0123456789 2.0 2.0\n"
        "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
            plain_fit_block("    NUMERIC " + std::to_string(numeric) +
                                "\n    VERBOSE 0\n",
                            "db.tadah", "1e-3"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    INFO("train status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const std::string pot = slurp("pot.tadah");
    INFO("pot.tadah:\n" << pot);
    CHECK(line_tokens(pot, "RCUT2B") ==
          std::vector<std::string>{"RCUT2B", "5.123456789"});
    CHECK(line_tokens(pot, "CGRID2B") ==
          std::vector<std::string>{"CGRID2B", "2.81234567", "3.51234567",
                                   "4.21234567"});
    CHECK(line_tokens(pot, "SGRID2B") ==
          std::vector<std::string>{"SGRID2B", "2.0123456789", "2", "2"});
    const std::vector<std::string> w = line_tokens(pot, "WEIGHTS");
    REQUIRE(w.size() == 4);
    std::size_t most = 0;
    for (std::size_t i = 1; i < w.size(); ++i) {
      CHECK(significant_digits(w[i]) <= static_cast<std::size_t>(numeric));
      most = std::max(most, significant_digits(w[i]));
    }
    CHECK(most == static_cast<std::size_t>(numeric));

    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                "db.tadah"});
    INFO("predict status " << p.status << "\n" << reported(p));
    CHECK(p.status == 0);
    CHECK(std::filesystem::exists("energy.pred"));
  }
}

namespace {

/* A bump case of the NUMERIC test below: its descriptor lines and the key
 * lines the potential must carry exactly. */
struct NumericBumpCase {
  const char* label;
  const char* config;
  std::vector<std::vector<std::string>> exact_lines;
};

}  // namespace

/* Pins: `tadah train` with NUMERIC 6 and NUMERIC 3 of a model with one bump
 * under a Cut_Dummy cutoff writes the cutoff and the bump's centre and width
 * exactly, so the bump support c + w/eta of the potential stays within the
 * cutoff, as in the fitted model: `tadah predict` loads the potential
 * without the bump-support WARNING ('has support reaching'), and, in an NFP
 * build, `tadah train` of a nested fit whose configuration includes the
 * potential (seed.tadah, a copy of it) with a CONFIG line, as the writer
 * writes `tadah hpo -c` of a seed, passes the startup bump-support gate
 * (exit 0, no 'bump-support gate'); the potential holds the lines of its
 * model alone, as every reader requires of a potential with the format
 * line. The cases: a D2_Blip5 bump inside the
 * line's cutoff (RCUT2B 4.9964, CGRID2B 1.9951, SGRID2B 0.9996: c + 3/eta =
 * 4.99630), whose potential has RCUT2B 4.996300480192077, the end of the
 * bump, as D2_Blip5 under Cut_Dummy takes its cutoff from its bumps; a
 * D2_Blip5 bump that reaches the cutoff (RCUT2B 5.5549999,
 * CGRID2B 3.3350001, SGRID2B 1.351351473094727 = 3/(RCUT2B - CGRID2B), a bump
 * at the edge as the gate of a nested fit allows it), and a DM_REAM Blip5
 * density bump inside the cutoff (the numbers of the first case on RCUTMB,
 * CGRIDMB and SGRIDMB).
 * Before the fix: each number was rounded on its own, which keeps the order
 * of the cutoff and the knots but not c + w/eta <= RCUT. At NUMERIC 3 the
 * potentials recorded 'RCUT2B 5', 'CGRID2B 2', 'SGRID2B 0.666' (reach
 * 5.003003), 'RCUT2B 5.55', 'CGRID2B 3.34', 'SGRID2B 1.35' (reach 5.562222)
 * and 'RCUTMB 5', 'CGRIDMB 2', 'SGRIDMB 0.666'; predict printed 'WARNING:
 * D2_Blip: bump 1 of CGRID2B (centre 2.000000, eta 0.666000) has support
 * reaching 5.003003, past RCUT2B = 5.000000 ...', and the D2_Blip5 and
 * DM_REAM ones; and hpo exited 1: 'bump-support gate: ... CGRID2B bump 1
 * (centre 2, eta 0.666) reaches 5.003, past RCUT2B = 5 ...'. At NUMERIC 6
 * the D2_Blip and DM_REAM lines (five digits) were written as they are (a
 * pin), and the D2_Blip5 ones were rounded ('RCUT2B 5.555', 'CGRID2B
 * 3.335', 'SGRID2B 1.35135') with a reach of 5.555002, within the
 * tolerance of the checks (no WARNING, hpo exit 0). */
TEST_CASE("Subcommand: a Cut_Dummy bump that train writes with NUMERIC "
          "below 17 stays inside the cutoff for predict and hpo",
          "[TadahCLI][train][numeric][bump]") {
  const std::vector<NumericBumpCase> cases = {
      {"D2_Blip5, a bump inside RCUT2B",
       "INIT2B true\nINITMB false\nTYPE2B D2_Blip5 1 1 Ta Ta\n"
       "RCTYPE2B Cut_Dummy\nRCUT2B 4.9964\nCGRID2B 1.9951\nSGRID2B 0.9996\n",
       {{"RCUT2B", "4.996300480192077"},
        {"CGRID2B", "1.9951"},
        {"SGRID2B", "0.9996"}}},
      {"D2_Blip5, a bump reaching RCUT2B",
       "INIT2B true\nINITMB false\nTYPE2B D2_Blip5 1 1 Ta Ta\n"
       "RCTYPE2B Cut_Dummy\nRCUT2B 5.5549999\nCGRID2B 3.3350001\n"
       "SGRID2B 1.351351473094727\n",
       {{"RCUT2B", "5.5549999"},
        {"CGRID2B", "3.3350001"},
        {"SGRID2B", "1.351351473094727"}}},
      {"DM_REAM Blip5 density, a bump inside RCUTMB",
       "INIT2B false\nINITMB true\nTYPEMB DM_REAM 3 1 1 1 2 2 0 0 Ta Ta\n"
       "RCTYPEMB Cut_Dummy\nRCUTMB 4.9964\nCGRIDMB 1.9951\nSGRIDMB 0.9996\n"
       "AMPGRIDMB 1\nRHOFORM SIGNED\nCEMBFUNC 0 1\nSEMBFUNC 1 1\n",
       {{"RCUTMB", "4.9964"}, {"CGRIDMB", "1.9951"}, {"SGRIDMB", "0.9996"}}}};
  for (std::size_t i = 0; i < cases.size(); ++i) {
    const NumericBumpCase& tc = cases[i];
    for (const int numeric : {6, 3}) {
      INFO(tc.label << ", NUMERIC " << numeric);
      ScratchCwd cwd("train_bump_numeric_" + std::to_string(i) + "_" +
                     std::to_string(numeric));
      {
        std::ofstream os("db.tadah");
        os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
           << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
           << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1)
           << bcc_ta_entry("bcc-Ta-3.40", 3.40, -15.9);
      }
      write_plain_fit(
          "config",
          std::string("ATOM Ta\nWATOM 1\n") + tc.config +
              "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
              plain_fit_block("    NUMERIC " + std::to_string(numeric) +
                                  "\n    VERBOSE 0\n",
                              "db.tadah", "1e-3"));
      const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                  "pot.tadah"});
      INFO("train status " << t.status << "\n" << reported(t));
      REQUIRE(t.status == 0);
      const std::string pot = slurp("pot.tadah");
      INFO("pot.tadah:\n" << pot);
      for (const std::vector<std::string>& line : tc.exact_lines)
        CHECK(line_tokens(pot, line.front()) == line);

      const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah",
                                  "-d", "db.tadah"});
      INFO("predict status " << p.status << "\n" << reported(p));
      CHECK_FALSE(contains(reported(p), "has support reaching"));
      CHECK(p.status == 0);
      CHECK(std::filesystem::exists("energy.pred"));

#ifdef TADAH_ENABLE_SOLVERS
      { std::ofstream os("seed.tadah"); os << pot; }
      /* The validation data: a copy of the training data under a name of
       * its own, as a nest reads each file in one role. */
      std::filesystem::copy_file(
          "db.tadah", "val.tadah",
          std::filesystem::copy_options::overwrite_existing);
      {
        std::ofstream os("nested.train");
        os << "CONFIG seed.tadah\n"
              "\n"
              "FITMODE\n"
              "    STRATEGY NFP\n"
              "    DATA\n"
              "        ID train\n"
              "        DBFILE db.tadah\n"
              "    ENDDATA\n"
              "    DATA\n"
              "        ID val\n"
              "        DBFILE val.tadah\n"
              "    ENDDATA\n"
              "    STAGE1\n"
              "        TRAINING train\n"
              "        OBJECTIVE\n"
              "            LAMBDA 0.001\n"
              "        ENDOBJECTIVE\n"
              "    ENDSTAGE1\n"
              "    STAGE2\n"
              "        VALIDATION val\n"
              "        FIT   STAGE1.OBJECTIVE.LAMBDA (1) 1e-4 1e-2\n"
              "        OBJECTIVE\n"
              "            LOSS L2\n"
              "            PC_ERMSE 0 1\n"
              "        ENDOBJECTIVE\n"
              "        SOLVER\n"
              "            LIB NLOPT\n"
              "            ALGO LN_SBPLX\n"
              "            MAXEVAL 2\n"
              "        ENDSOLVER\n"
              "    ENDSTAGE2\n"
              "ENDFITMODE\n";
      }
      const CliRun h = run_tadah({"tadah", "train", "-c", "nested.train"});
      INFO("nested fit status " << h.status << "\n" << reported(h));
      CHECK_FALSE(contains(reported(h), "bump-support gate"));
      CHECK_FALSE(contains(reported(h), "has support reaching"));
      CHECK(h.status == 0);
#endif  // TADAH_ENABLE_SOLVERS
    }
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train` of a nested fit with NUMERIC 6 in its FITMODE block (a
 * D2_mJoin of D2_BP, FIT CGRID2B (1) in STAGE2, and D2_EAM of the setfl
 * cutoff 4.51234567891, the lines of a potential that the configuration
 * includes, as a fit takes D2_EAM from a potential alone; DUMP 1 and
 * BDUMP 1) writes pot_nfp.tadah and the
 * archives dumps/pot_<N>.tadah and bdumps/best_pot_<N>.tadah with 'RCUT2B
 * 4.123456789 4.51234567891', and `tadah predict` loads pot_nfp.tadah and
 * the first archive of each directory (exit 0).
 * Before the fix: they recorded 'RCUT2B 4.12346 4.51235', and predict
 * exited 1 on each: 'D2_EAM: RCUT2B 4.51235 differs from the cutoff
 * 4.51234567891 of the setfl file ...'. */
TEST_CASE("Subcommand: hpo with NUMERIC below 17 writes potentials whose "
          "EAM cutoff predict accepts",
          "[TadahCLI][solvers][eam][numeric]") {
  ScratchCwd cwd("nfp_eam_numeric");
  { std::ofstream os("eam_rc.alloy"); os << small_ta_setfl("4.51234567891"); }
  {
    std::ofstream os("db.tadah");
    os << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
       << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
       << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1)
       << bcc_ta_entry("bcc-Ta-3.40", 3.40, -15.9);
  }
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("db.tadah", "val.tadah");
  {
    const std::string model = eam_model("INIT2B true\n"
                                        "TYPE2B D2_mJoin\n"
                                        "TYPE2B D2_BP 2 2 Ta Ta\n"
                                        "TYPE2B D2_EAM 0 Ta Ta\n"
                                        "RCTYPE2B Cut_PT Cut_Dummy\n"
                                        "RCUT2B 4.123456789 4.51234567891\n"
                                        "CGRID2B 2.6 3.3\n"
                                        "SGRID2B 1.0 1.0\n"
                                        "INITMB false\n"
                                        "SETFL eam_rc.alloy\n",
                                        3);
    std::ofstream os("config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
       << model
       << "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    NUMERIC 6\n"
          "    VERBOSE 0\n"
          "    DUMP 1 dumps\n"
          "    BDUMP 1 bdumps\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO SVD\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.2 3.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 3\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
  INFO("train status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  std::vector<std::string> pots = {"pot_nfp.tadah"};
  for (const char* dir : {"dumps", "bdumps"}) {
    std::vector<std::string> files;
    for (const auto& e : std::filesystem::directory_iterator(dir))
      files.push_back(e.path().string());
    std::sort(files.begin(), files.end());
    INFO(dir);
    REQUIRE_FALSE(files.empty());
    pots.push_back(files.front());
  }
  for (const std::string& pot_file : pots) {
    INFO(pot_file);
    const std::string pot = slurp(pot_file);
    INFO(pot);
    CHECK(line_tokens(pot, "RCUT2B") ==
          std::vector<std::string>{"RCUT2B", "4.123456789", "4.51234567891"});
    const CliRun p = run_tadah({"tadah", "predict", "-p", pot_file, "-d",
                                "db.tadah"});
    INFO("predict status " << p.status << "\n" << reported(p));
    CHECK_FALSE(contains(reported(p), "differs from the cutoff"));
    CHECK(p.status == 0);
  }
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- [eam_table]: the table and the crystal of its header ------------- */

/* Pins: `tadah expand --eam` of the small Ta setfl exits 1 and writes no
 * potential when
 *  - its element line gives a0 = 330.4 (tantalum's lattice constant in
 *    picometres), whose bcc crystal at a/a0 = 0.75, the smallest of the
 *    scan, has its nearest neighbours 214.6 A apart, beyond the table's
 *    cutoff, 4.5 A: the refusal names the crystal and the scan ("the
 *    nearest neighbours of the bcc crystal at a/a0 = 0.75 (SCAN)"), "at or
 *    beyond the table's cutoff, 4.5 A" and that "the lattice constant,
 *    330.4, is in Angstrom";
 *  - its grid line gives dr = 1e-300, so that its r tables of 501 points
 *    end at 5e-298, short of rcut 4.5: the refusal names the key and the
 *    file, line 5 ("EAM file 'eam_dr.alloy', line 5:"), "the r tables do
 *    not reach the cutoff", "nr = 501 points dr = 1e-300 apart", "rcut =
 *    4.5" and the grid line to correct;
 *  - the file does not exist: "EAM file 'missing.alloy' does not exist".
 * `tadah train` with that table as the SETFL of a DM_EAM model is refused
 * the same way, naming its key ("SETFL file 'eam_dr.alloy', line 5:"; the
 * reader is the one every SETFL user reads with). No refusal names a C++
 * class. The table as written expands (exit 0, pot.tadah written).
 * Before the gates, a fit of either table exited 0 and wrote pot.tadah
 * (the first with crystals without a neighbour; the second evaluating
 * every distance at a spline index past int), and the train crashed the
 * test process (segmentation fault: DM_EAM read its table at that
 * index). Before the fix that dropped the C++ name, each refusal of the
 * file began "EAMSetflIO: setfl file", whatever its key. */
TEST_CASE("Subcommand: expand and train refuse a header lattice constant "
          "beyond the cutoff and a table whose r grid does not reach it",
          "[TadahCLI][exit-status][eam_table]") {
  ScratchCwd cwd("eam_table_gates");
  const std::string good = small_ta_setfl();
  const auto replaced = [&](const std::string& from, const std::string& to) {
    std::string t = good;
    const auto at = t.find(from);
    REQUIRE(at != std::string::npos);
    t.replace(at, from.size(), to);
    return t;
  };
  { std::ofstream os("eam_pm.alloy");
    os << replaced("\n73 180.95 3.304 bcc\n", "\n73 180.95 330.4 bcc\n"); }
  // the grid line is "501 <drho> 501 0.01 4.5"
  { std::ofstream os("eam_dr.alloy");
    os << replaced(" 501 0.01 4.5\n", " 501 1e-300 4.5\n"); }
  for (const auto& [eam, needles] :
       std::vector<std::pair<std::string, std::vector<std::string>>>{
           {"eam_pm.alloy",
            {"tadah expand: the nearest neighbours of the bcc crystal at "
             "a/a0 = 0.75 (SCAN)",
             "at or beyond the table's cutoff, 4.5 A",
             "the lattice constant, 330.4, is in Angstrom"}},
           {"eam_dr.alloy",
            {"EAM file 'eam_dr.alloy', line 5: the r tables do not reach the "
             "cutoff: nr = 501 points dr = 1e-300 apart",
             "rcut = 4.5", "the grid line ('nrho drho nr dr rcut')"}}}) {
    const CliRun r = run_tadah({"tadah", "expand", "--eam", eam});
    const std::string rep = reported(r);
    INFO(eam << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    for (const std::string& n : needles) {
      INFO("needle: " << n);
      CHECK(contains(rep, n));
    }
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    std::filesystem::remove("pot.tadah");
  }
  {
    const CliRun r = run_tadah({"tadah", "expand", "--eam", "missing.alloy"});
    const std::string rep = reported(r);
    INFO("missing.alloy: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "EAM file 'missing.alloy' does not exist"));
    CHECK_FALSE(contains(rep, "EAMSetflIO"));
  }
  {
    std::ofstream("eam_small.alloy") << good;
    const CliRun r = run_tadah({"tadah", "expand", "--eam", "eam_small.alloy"});
    INFO("eam_small.alloy: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("pot.tadah"));
    std::filesystem::remove("pot.tadah");
  }
  {
    write_plain_fit("config.train",
                    "ATOM Ta\nWATOM 1\nINIT2B false\n"
                    "INITMB true\nTYPEMB DM_EAM 0 Ta Ta\n"
                    "RCTYPEMB Cut_Dummy\nRCUTMB 4.5\nSETFL eam_dr.alloy\n"
                    "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
                        plain_fit_block("    VERBOSE 0\n", "db.tadah", "1e-3"));
    std::ofstream("db.tadah") << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
                              << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
                              << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1);
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train",
                                "-o", "pot.tadah"});
    const std::string rep = reported(r);
    INFO("train: status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(contains(rep, "SETFL file 'eam_dr.alloy', line 5: the r tables "
                        "do not reach the cutoff"));
    CHECK_FALSE(contains(rep, "EAMSetflIO"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

/* ---- explain: a long description is printed as text ------------------ */

/* Pins: `tadah explain SETFL` exits 0 and prints the key's long
 * description as text: a paragraph's closing '::' as ':' ("The lines of a
 * potential with both descriptors and one setfl file:"), then a blank line
 * and the literal block with its indentation ("    INIT2B    true", "    TYPE2B
 * D2_EAM 0 Ta Ta"); no line ends with "::".
 * Before the fix: the RST was printed as written, "A configuration with
 * both descriptors and one setfl file::". */
TEST_CASE("Subcommand: explain: a long description is printed as text",
          "[TadahCLI][exit-status][explain]") {
  ScratchCwd cwd("explain_text");
  const CliRun r = run_tadah({"tadah", "explain", "SETFL"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "The lines of a potential with both descriptors and one "
                        "setfl file:\n\n    INIT2B    true\n"
                        "    TYPE2B    D2_EAM 0 Ta Ta\n"));
  CHECK_FALSE(contains(r.out, "::\n"));
}

/* Pins: `tadah explain` exits 1 for an option that names no command, no
 * option of its command and no configuration key, naming what it did not
 * find: "tadah explain: no command 'bogus'" (bogus.key: a dotted option
 * starts with a command), "tadah explain: expand has no option
 * 'nosuchkey', and it is no configuration key" (expand.nosuchkey), "tadah
 * explain: no command or configuration key 'bogus'" (bogus). (Until `tadah
 * explain` read the configuration keys, the message of an option a command
 * lacks ended at the option and bogus's was "tadah explain: no command
 * 'bogus'".)
 * Before the fix: bogus.key dereferenced the end of the command map and
 * the process died of SIGSEGV; an option a command lacks and bogus exited
 * 0 and printed nothing. */
TEST_CASE("Subcommand: explain: an unknown command or option is refused "
          "with status 1",
          "[TadahCLI][exit-status][explain]") {
  ScratchCwd cwd("explain_unknown");
  for (const auto& [option, message] :
       std::vector<std::pair<std::string, std::string>>{
           {"expand.nosuchkey", "tadah explain: expand has no option "
                                "'nosuchkey', and it is no configuration "
                                "key"},
           {"bogus", "tadah explain: no command or configuration key "
                     "'bogus'"},
           {"bogus.key", "tadah explain: no command 'bogus'"}}) {
    const CliRun r = run_tadah({"tadah", "explain", option});
    INFO(option << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), message));
  }
}

/* Pins: `tadah explain <KEY>` and `tadah explain <command>.<KEY>` exit 0
 * and print a configuration key that is no option of a command: `tadah
 * explain SETFL` its long description as text ("The lines of a potential
 * with both descriptors and one setfl file:", a blank line, "    INIT2B    true"),
 * `tadah explain TYPE2B` its examples of several lines with each line
 * indented ("EXAMPLES: \n  D2_Blip5 6 6 Ta Ta\n  D2_mJoin\n  D2_MIE 11 6
 * Ti Ti\n"), `tadah explain expand.rhoform` RHOFORM's text, as `tadah
 * explain RHOFORM` does.
 * Before the fix: the three exited 1, "tadah explain: no command 'SETFL'",
 * "... 'TYPE2B'" and "tadah explain: expand has no option 'rhoform'". */
TEST_CASE("Subcommand: explain: a configuration key that is no option of a "
          "command is explained",
          "[TadahCLI][exit-status][explain]") {
  ScratchCwd cwd("explain_config_keys");
  {
    const CliRun r = run_tadah({"tadah", "explain", "SETFL"});
    INFO("SETFL: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "The lines of a potential with both descriptors and "
                          "one setfl file:\n\n    INIT2B    true\n"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "TYPE2B"});
    INFO("TYPE2B: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "EXAMPLES: \n  D2_Blip5 6 6 Ta Ta\n  D2_mJoin\n"
                          "  D2_MIE 11 6 Ti Ti\n"));
  }
  const CliRun r = run_tadah({"tadah", "explain", "expand.rhoform"});
  INFO("expand.rhoform: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  const CliRun key = run_tadah({"tadah", "explain", "RHOFORM"});
  INFO("RHOFORM: status " << key.status << "\n" << reported(key));
  CHECK(key.status == 0);
  CHECK_FALSE(r.out.empty());
  CHECK(r.out == key.out);
}

/* ---- explain: the optimisers of tadah hpo ---------------------------- */

/* Pins: in a build with HPO (TADAH_ENABLE_SOLVERS), `tadah explain ALGO` (in
 * any letter case, and LIB) exits 0 and prints the table of the optimisers
 * a `tadah hpo` target's LIB and ALGO can name ("LIB NLOPT", its LD_MMA
 * row, the refused NLOPT:LN_NEWUOA), and `tadah explain <LIB>:<ALGO>` or
 * `<ALGO>` one optimiser's help: ld_mma ("Options for NLOPT:LD_MMA", its
 * stops), DLIB:BFGS (its PARAM keys), NLOPT:LN_NEWUOA (REFUSED); an unknown
 * NLOPT:LD_FOO
 * exits 1 naming what is wrong. A name that is no command, no configuration
 * key and no optimiser is refused as before. Without HPO, `tadah explain
 * ALGO` exits 1 saying that this tadah has no HPO.
 * Before the fix: `tadah explain ALGO` and the others exited 1 with
 * "tadah explain: no command or configuration key 'ALGO'" (and 'ld_lbfgs',
 * ...): print_caps, the ALGO help, was reachable only from HPO's tests.
 * A refusal names its recommended replacement ("The recommended
 * replacement is NLOPT:LN_BOBYQA"); before HPO's help was rewritten for a
 * user it said "Use ...", and the check of the replacement fails on that
 * text. */
TEST_CASE("Subcommand: explain: ALGO lists the algorithms of tadah hpo, and "
          "LIB:ALGO describes one",
          "[TadahCLI][exit-status][explain][explain_algo]") {
  ScratchCwd cwd("explain_algo");
#ifdef TADAH_ENABLE_SOLVERS
  for (const char* name : {"ALGO", "algo", "LIB"}) {
    const CliRun r = run_tadah({"tadah", "explain", name});
    INFO(name << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "ALGO, with LIB its library, names the algorithm "
                          "of a SOLVER block, or of an\nEXPLORE or INNER "
                          "block inside it. The iterative algorithms of this "
                          "build:\n"));
    CHECK(contains(r.out, "\nLIB NLOPT\n"));
    CHECK(contains(r.out, "\n  LD_MMA "));
    CHECK(contains(r.out, "NLOPT:LN_NEWUOA,"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "ld_mma"});
    INFO("ld_mma: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(r.out.rfind("Options for NLOPT:LD_MMA\n", 0) == 0);
    CHECK(contains(r.out, "Stops that end its run: MAXEVAL"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "DLIB:BFGS"});
    INFO("DLIB:BFGS: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "Options for DLIB:BFGS\n"));
    CHECK(contains(r.out, "PARAM tol_gradinf"));
    CHECK_FALSE(contains(r.out, "ignores the bounds"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "NLOPT:LN_NEWUOA"});
    INFO("NLOPT:LN_NEWUOA: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "Options for NLOPT:LN_NEWUOA\n   * REFUSED: "));
    CHECK(contains(r.out, "The recommended replacement is NLOPT:LN_BOBYQA"));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "NLOPT:LD_FOO"});
    INFO("NLOPT:LD_FOO: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "tadah explain: unknown algorithm "
                                "NLOPT:LD_FOO: LIB NLOPT has no ALGO LD_FOO"));
  }
  /* Pins: MLSL's and AUGLAG's help says that their INNER block takes a
   * local optimiser (no nested global search). Before the fix: no such
   * entry, the checks fail. */
  {
    const CliRun r = run_tadah({"tadah", "explain", "NLOPT:G_MLSL_LDS"});
    INFO("NLOPT:G_MLSL_LDS: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    /* It said "the local search it runs, from the points it\n     samples
     * in the OPTIM box: LIB NLOPT and a local ALGO; a global one ...". */
    CHECK(contains(r.out, "\n   * INNER ... ENDINNER: the local search it "
                          "runs from the points it samples\n     between the "
                          "bounds. The block takes LIB NLOPT and a local "
                          "ALGO (`tadah\n     explain ALGO` marks each); a "
                          "global ALGO is refused"));
    CHECK(contains(r.out, "The block is required: NLopt has no\n     "
                          "default local algorithm for it."));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "LN_AUGLAG"});
    INFO("LN_AUGLAG: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "\n   * INNER ... ENDINNER: the local search it "
                          "runs from its own starting\n     point. The block "
                          "takes LIB NLOPT and a local ALGO"));
    CHECK(contains(r.out, "Without one NLopt runs its default LN_COBYLA."));
  }
#else
  /* Without HPO, the key ALGO of FITMODE with its closed-form algorithms,
   * then the line that the iterative algorithms need the build that has
   * them (it was an error, exit 1, that this tadah has no HPO). */
  const CliRun r = run_tadah({"tadah", "explain", "ALGO"});
  INFO("ALGO: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "\n  TADAH:SVD "));
  CHECK(contains(one_line(r.out),
                 "The iterative algorithms need the Nested Fitting Procedure, "
                 "which this build of tadah does not have; a build with "
                 "-DTADAH_ENABLE_SOLVERS=ON (see Installation) has it."));
#endif
  const CliRun bogus = run_tadah({"tadah", "explain", "bogus"});
  CHECK(bogus.status == 1);
  CHECK(contains(reported(bogus),
                 "tadah explain: no command or configuration key 'bogus'"));
}

/* Pins: a name with two meanings prints both: `tadah explain RANDOM` (and
 * `random`) exits 0 and prints the configuration key RANDOM's text (a data
 * key: "Keeps N structures drawn at random ..."), then, in a build with
 * HPO, a blank line, "RANDOM also names an algorithm of a SOLVER block:"
 * (the name as written) and TADAH:RANDOM's help ("Options for TADAH:RANDOM", its
 * stops),
 * so `tadah explain <ALGO>`, which the optimiser table and `tadah hpo
 * --help` point to, reaches it; `tadah explain TADAH:RANDOM` prints the
 * optimiser's help alone. Without HPO the key's text alone.
 * Before the fix: `tadah explain RANDOM` printed the data key's text alone
 * (a configuration key answered first and the optimiser help was not
 * asked), with nothing to say that TADAH:RANDOM was meant: the "also names"
 * and "Options for TADAH:RANDOM" checks fail; then the line named "an
 * optimiser of `tadah hpo`", a retired command. */
TEST_CASE("Subcommand: explain: a name that is a configuration key and an "
          "optimiser prints both",
          "[TadahCLI][exit-status][explain][explain_algo]") {
  ScratchCwd cwd("explain_random");
  const std::string key_text = "Keeps N structures drawn at random";
  for (const char* name : {"RANDOM", "random"}) {
    const CliRun r = run_tadah({"tadah", "explain", name});
    INFO(name << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(r.out.rfind(key_text, 0) == 0);
#ifdef TADAH_ENABLE_SOLVERS
    const std::size_t also = r.out.find(
        "\n\n" + std::string(name) +
        " also names an algorithm of a SOLVER block:\nOptions for "
        "TADAH:RANDOM\n");
    CHECK(also != std::string::npos);
    CHECK(contains(r.out, "Stops that end its run: MAXEVAL"));
    CHECK(r.out.find(key_text, 1) == std::string::npos);
#else
    CHECK_FALSE(contains(r.out, "also names"));
    CHECK_FALSE(contains(r.out, "Options for TADAH:RANDOM"));
#endif
  }
#ifdef TADAH_ENABLE_SOLVERS
  const CliRun r = run_tadah({"tadah", "explain", "TADAH:RANDOM"});
  INFO("TADAH:RANDOM: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(r.out.rfind("Options for TADAH:RANDOM\n", 0) == 0);
  CHECK_FALSE(contains(r.out, key_text));
  CHECK_FALSE(contains(r.out, "also names"));
#endif
}

/* Pins: `tadah explain --help`, the help of the command that prints the
 * optimisers, names `tadah explain ALGO`, where the closed-form algorithms
 * and the optimisers of a target's LIB and ALGO are listed ("ALGO lists the
 * closed-form algorithms, and in a build with nested fitting the algorithms
 * of its solvers after them", whitespace collapsed: the help wraps it;
 * it was "ALGO lists them", of the optimisers alone), and the form
 * <LIB>:<ALGO> of its argument, with `tadah explain NLOPT:LN_BOBYQA`.
 * Before the fix: the help of tadah hpo said nothing of them (its long
 * description named no optimiser), and the check fails; then tadah hpo
 * --help named them, a text that belongs to tadah explain. */
TEST_CASE("Subcommand: explain --help points to tadah explain ALGO",
          "[TadahCLI][exit-status][explain][explain_algo]") {
  ScratchCwd cwd("explain_help_algo");
  const CliRun r = run_tadah({"tadah", "explain", "--help"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "tadah explain ALGO"));
  CHECK(contains(one_line(r.out),
                 "ALGO lists the closed-form algorithms, and in a build with "
                 "nested fitting the algorithms of its solvers after "
                 "them"));
  CHECK(contains(r.out, "<LIB>:<ALGO>"));
  CHECK(contains(r.out, "tadah explain NLOPT:LN_BOBYQA"));
}

/* ---- explain: the description of a key without a long description --- */

/* Pins: `tadah explain <command>.<key>` exits 0 and prints the key's
 * description when it has no long description, then its EXAMPLES
 * (data.dedup.threshold, properties.pairwise.range, data.write.format); a
 * key with a long description prints its description, then that (lattice:
 * "The crystal of the lattice scan", "(with the ideal c/a)"), and a number's
 * long description gives its range (expand.maxbasis "from 8 to 4096").
 * Before the fix: only the long description was printed, so a key without
 * one printed an empty line and its EXAMPLES (the description is not
 * found in the output). */
TEST_CASE("Subcommand: explain: a key without a long description prints its "
          "description",
          "[TadahCLI][exit-status][explain]") {
  ScratchCwd cwd("explain_description");
  for (const auto& [key, text] :
       std::vector<std::pair<std::string, std::string>>{
           {"data.dedup.threshold",
            "Largest difference, in Angstrom, in each Cartesian component"},
           {"properties.pairwise.range",
            "Points at which the output is evaluated and written: NPOINTS "
            "points from START to STOP."},
           {"data.write.format",
            "Output format: castep, lammps or vasp, in any letter case."}}) {
    const CliRun r = run_tadah({"tadah", "explain", key});
    INFO(key << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, text));
    CHECK(contains(r.out, "EXAMPLES:"));
  }
  const CliRun lattice = run_tadah({"tadah", "explain", "expand.lattice"});
  INFO("expand.lattice: status " << lattice.status << "\n"
                                 << reported(lattice));
  CHECK(lattice.status == 0);
  CHECK(contains(lattice.out, "fcc, bcc or hcp (with the ideal c/a)"));
  CHECK(lattice.out.find("The crystal of the lattice scan") <
        lattice.out.find("fcc, bcc or hcp (with the ideal c/a)"));
  const CliRun maxbasis = run_tadah({"tadah", "explain", "expand.maxbasis"});
  INFO("expand.maxbasis: status " << maxbasis.status << "\n"
                                  << reported(maxbasis));
  CHECK(maxbasis.status == 0);
  CHECK(contains(maxbasis.out, "from 8 to 4096. At each of the sizes"));
}

/* Pins: `tadah data print -s si.cif` on diamond Si given only by its
 * space-group number (227, Si at 1/8 1/8 1/8, a = 5.431 A) exits 0 and
 * prints the structure's label with the space group the cell is built
 * with, origin choice 2 (8 atoms):
 *   Structure  :    CIF file: si.cif | Symmetry: F d -3 m:2 | Volume: ...
 * Before the fix: the label showed the H-M text, which this CIF has not:
 * "CIF file: si.cif | Symmetry:  | Volume: 160.191478" (an empty field). */
TEST_CASE("Subcommand: data print -s names the space group a CIF's cell is "
          "built with",
          "[TadahCLI][exit-status][data]") {
  ScratchCwd cwd("print_cif_group");
  {
    std::ofstream os("si.cif");
    os << "data_Si_number_only\n"
          "_cell_length_a 5.431\n_cell_length_b 5.431\n_cell_length_c 5.431\n"
          "_cell_angle_alpha 90\n_cell_angle_beta 90\n_cell_angle_gamma 90\n"
          "_symmetry_Int_Tables_number 227\n"
          "loop_\n_atom_site_label\n_atom_site_type_symbol\n"
          "_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n"
          "Si1 Si 0.125 0.125 0.125\n";
  }
  const CliRun r = run_tadah({"tadah", "data", "print", "-s", "si.cif"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  const auto structure = line_tokens(r.out, "Structure");
  REQUIRE_FALSE(structure.empty());
  CHECK(contains(r.out, "CIF file: si.cif | Symmetry: F d -3 m:2 | Volume: "));
  CHECK_FALSE(contains(r.out, "Symmetry:  |"));
  const auto atoms = line_tokens(r.out, "Atoms");
  REQUIRE(atoms.size() >= 3);
  CHECK(atoms[2] == "8");
}


/* ---- the [nonlinear] cases --------------------------------------------- */

namespace {

/* The non-linear models of the [nonlinear] cases: the MODEL and MPARAMS
 * lines (MPARAMS for the scale of the descriptor below, as in MLIP's
 * test_nonlinear_model_training.cpp). */
struct NonlinearModel {
  const char* model;    // the MODEL line
  const char* mparams;  // the MPARAMS line, "" for none
  bool kernel;          // M_KRR with SBASIS/BASIS
};
const NonlinearModel kNonlinearModels[] = {
    {"MODEL M_KRR Kern_RBF 1", "MPARAMS 1.0", true},
    {"MODEL M_KRR Kern_Polynomial 1", "MPARAMS 3 0.5 1.0", true},
    {"MODEL M_KRR Kern_Quadratic 1", "", true},
    {"MODEL M_KRR Kern_LQ 1", "", true},
    {"MODEL M_KRR Kern_Sigmoid 1", "MPARAMS 0.5 -1.0", true},
    {"MODEL M_BLR BF_Polynomial2", "", false},
    {"MODEL M_BLR BF_Expand", "MPARAMS 2", false},
};

/* One cell of the dataset below: lattice constant, shear, fractional
 * coordinates. */
struct CellSpec {
  double a;
  double s0, s1, s2;
  std::vector<std::array<double, 3>> frac;
};

/* Six sheared, rattled Ta cells of 3 and 4 atoms (21 atoms: every atomic
 * descriptor differs from every other) in the dataset format, with
 * arbitrary smooth reference energies, forces and stresses. */
std::string nonlinear_dataset() {
  const std::vector<CellSpec> cells = {
      {3.30, 0.05, 0.02, -0.03,
       {{0.00, 0.01, 0.02}, {0.48, 0.52, 0.05}, {0.27, 0.55, 0.51}}},
      {3.45, -0.04, 0.03, 0.06,
       {{0.01, -0.02, 0.00}, {0.52, 0.47, 0.03}, {0.49, 0.02, 0.53},
        {-0.03, 0.51, 0.48}}},
      {3.15, 0.07, -0.05, 0.02,
       {{0.02, -0.01, 0.00}, {0.33, 0.31, 0.36}, {0.68, 0.64, 0.70}}},
      {3.60, 0.00, 0.08, -0.02,
       {{0.00, 0.00, 0.03}, {0.46, 0.50, 0.01}, {0.53, 0.04, 0.47},
        {0.02, 0.55, 0.52}}},
      {3.22, -0.06, 0.01, 0.04,
       {{0.01, 0.03, -0.02}, {0.51, 0.43, 0.10}, {0.22, 0.61, 0.57}}},
      {3.52, 0.03, -0.02, -0.05,
       {{-0.02, 0.01, 0.01}, {0.49, 0.53, -0.02}, {0.47, -0.03, 0.50},
        {0.04, 0.48, 0.55}}},
  };
  std::ostringstream os;
  os.precision(17);
  for (std::size_t s = 0; s < cells.size(); ++s) {
    const CellSpec& c = cells[s];
    const double ds = static_cast<double>(s);
    const double cell[3][3] = {{c.a, 0, 0},
                               {c.s0 * c.a, c.a, 0},
                               {c.s1 * c.a, c.s2 * c.a, c.a}};
    os << "cell_" << s << "\n1.0 1.0 1.0\n"
       << -8.1 * static_cast<double>(c.frac.size()) +
              0.37 * std::sin(1.3 * ds + 0.2)
       << "\n";
    for (const auto& row : cell) os << row[0] << " " << row[1] << " " << row[2] << "\n";
    for (int x = 0; x < 3; ++x) {
      for (int y = 0; y < 3; ++y)
        os << 0.02 * std::cos(0.9 * std::min(x, y) + 1.7 * std::max(x, y) + 0.5 * ds)
           << (y < 2 ? " " : "\n");
    }
    for (std::size_t a = 0; a < c.frac.size(); ++a) {
      os << "Ta";
      for (int k = 0; k < 3; ++k)
        os << " " << c.frac[a][0] * cell[0][k] + c.frac[a][1] * cell[1][k] +
                         c.frac[a][2] * cell[2][k];
      for (int k = 0; k < 3; ++k)
        os << " " << 0.25 * std::sin(0.7 * static_cast<double>(a) + 1.1 * k + 0.3 * ds);
      os << "\n";
    }
    os << "\n";
  }
  return os.str();
}

/* A training configuration of `m` on db.tadah: D2_Blip5 with 3 functions
 * (descriptor size 3, 4 with BIAS true), Cut_PT 5 A, SBASIS 5 for a
 * kernel, and the `extra` lines (BIAS, NORM, LAMBDA, OALGO). */
std::string nonlinear_config(const NonlinearModel& m, const std::string& extra) {
  std::string c =
      "DBFILE db.tadah\nATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_Blip5 3 3 Ta Ta\nCGRID2B 2.8 3.5 4.2\nSGRID2B 2.0 2.0 2.0\n"
      "RCTYPE2B Cut_PT\nRCUT2B 5.0\nVERBOSE 0\n";
  c += std::string(m.model) + "\n";
  if (*m.mparams) c += std::string(m.mparams) + "\n";
  if (m.kernel) c += "SBASIS 5\n";
  return c + extra;
}

/* `text` with the line of `key` replaced by `line` ("" removes it). */
std::string with_line(const std::string& text, const std::string& key,
                      const std::string& line) {
  std::istringstream in(text);
  std::string out;
  for (std::string l; std::getline(in, l);) {
    std::istringstream ss(l);
    std::string k;
    ss >> k;
    if (k == key) {
      if (!line.empty()) out += line + "\n";
      continue;
    }
    out += l + "\n";
  }
  return out;
}

}  // namespace

/* Pins: for each non-linear model (M_KRR Kern_RBF, Kern_Polynomial,
 * Kern_Quadratic, Kern_LQ, Kern_Sigmoid; M_BLR BF_Polynomial2, BF_Expand
 * with MPARAMS 2) and each of
 * BIAS false (LAMBDA 0), BIAS true with LAMBDA 1e-3 (the intercept rules of
 * the ridge) and NORM true, the configuration that tadah train prints as
 * it refuses `-c config -F -S` (FORCE true and STRESS true in its block;
 * train_printed()), run with -o pot.tadah, exits 0; the potential has the
 * MODEL line without the third value of M_KRR (a setting of the fit:
 * reversed on purpose, the line had it), and for a kernel SBASIS 5 and
 * 5 x 3 (5 x 4 with BIAS) BASIS values; a second training, the same
 * command with the first potential moved aside, writes the same file byte
 * for byte (the basis draw is fixed); `tadah predict -p pot.tadah -d
 * db.tadah -F -S` exits 0 with 6 energies and 63 force components, each a
 * number (|value| < 1e3).
 * Before the fix: the first training (M_KRR Kern_RBF, BIAS false) exited
 * 1 with "ColumnLayout: total_cols=3 disagrees with design-matrix width=5"
 * and wrote no potential (the REQUIRE stops there; the check refused every
 * non-linear model: width 6 for BF_Polynomial2, and with BIAS true
 * total_cols=4 against 5 or 10).
 * Before the training record: passes as well (a pin); the second training
 * wrote pot2.tadah (-o pot2.tadah), compared with pot.tadah: the record
 * names the run's -o (OUTFILE pot2.tadah), so the second training now runs
 * the same command. */
TEST_CASE("Subcommand: train and predict work for every non-linear model",
          "[TadahCLI][train][predict][nonlinear]") {
  ScratchCwd cwd("nonlinear_train");
  std::ofstream("db.tadah") << nonlinear_dataset();
  const std::vector<std::pair<std::string, std::string>> variants = {
      {"BIAS false", "BIAS false\nNORM false\nLAMBDA 0\nOALGO 1\n"},
      {"BIAS true, LAMBDA 1e-3", "BIAS true\nNORM false\nLAMBDA 1e-3\nOALGO 1\n"},
      {"NORM true", "BIAS false\nNORM true\nLAMBDA 0\nOALGO 1\n"}};
  for (const NonlinearModel& m : kNonlinearModels) {
    for (const auto& v : variants) {
      INFO(m.model << ", " << v.first);
      std::ofstream("config") << nonlinear_config(m, v.second);
      for (const char* f : {"pot.tadah", "pot1.tadah", "energy.pred", "forces.pred"})
        std::filesystem::remove(f);
      const CliRun t =
          train_printed("config", {"-o", "pot.tadah"}, {"-F", "-S"});
      INFO("train: status " << t.status << "\n" << reported(t));
      REQUIRE(t.status == 0);
      const std::string pot = slurp("pot.tadah");
      // The MODEL line without the third value of M_KRR, the form of the
      // fit.
      std::vector<std::string> want_model;
      {
        std::istringstream ms(m.model);
        for (std::string tok; ms >> tok;) want_model.push_back(tok);
      }
      if (want_model.size() > 3) want_model.resize(3);
      CHECK(line_tokens(pot, "MODEL") == want_model);
      if (m.kernel) {
        const std::size_t dsize = v.first.rfind("BIAS true", 0) == 0 ? 4 : 3;
        CHECK(line_tokens(pot, "SBASIS") == std::vector<std::string>{"SBASIS", "5"});
        CHECK(line_tokens(pot, "BASIS").size() == 1 + 5 * dsize);
      }
      std::filesystem::rename("pot.tadah", "pot1.tadah");
      const CliRun t2 =
          train_printed("config", {"-o", "pot.tadah"}, {"-F", "-S"});
      REQUIRE(t2.status == 0);
      CHECK(slurp("pot.tadah") == pot);

      const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                  "db.tadah", "-F", "-S"});
      INFO("predict: status " << p.status << "\n" << reported(p));
      REQUIRE(p.status == 0);
      const std::vector<double> e = predicted_values("energy.pred");
      const std::vector<double> f = predicted_values("forces.pred");
      CHECK(e.size() == 6);
      CHECK(f.size() == 63);
      for (double x : e) CHECK(std::fabs(x) < 1e3);
      for (double x : f) CHECK(std::fabs(x) < 1e3);
    }
  }
}

/* Pins: for each non-linear model, with NORM false and NORM true, `tadah
 * train` with OALGO 3 (LAMBDA 0) exits 0 and writes a potential without
 * WCOV, WNOISE or SIGMA (the uncertainty output of SIGMA is removed),
 * and `tadah predict -F -S` with it exits 0 with 6 energies and 63 force
 * components, each a number (|value| < 1e3).
 * Before the fix: the potentials had WCOV and WNOISE (this case, then named
 * "Subcommand: predict --error predicts what predict predicts for every
 * non-linear model", compared `predict --error` with `predict`). Before
 * that: the trainings exited 1 (the ColumnLayout check). */
TEST_CASE("Subcommand: every non-linear model trains with OALGO 3 and "
          "predicts",
          "[TadahCLI][train][predict][nonlinear]") {
  ScratchCwd cwd("nonlinear_oalgo3");
  std::ofstream("db.tadah") << nonlinear_dataset();
  for (const NonlinearModel& m : kNonlinearModels) {
    for (const char* norm : {"false", "true"}) {
      INFO(m.model << ", NORM " << norm);
      for (const char* f : {"pot.tadah", "energy.pred", "forces.pred"})
        std::filesystem::remove(f);
      std::ofstream("config") << nonlinear_config(
          m, std::string("BIAS false\nNORM ") + norm + "\nLAMBDA 0\nOALGO 3\n");
      const CliRun t =
          train_printed("config", {"-o", "pot.tadah"}, {"-F", "-S"});
      INFO("train: status " << t.status << "\n" << reported(t));
      REQUIRE(t.status == 0);
      const std::string pot = slurp("pot.tadah");
      for (const char* key : {"WCOV", "WNOISE", "SIGMA"}) {
        INFO(key);
        CHECK(line_tokens(pot, key).empty());
      }
      const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                  "db.tadah", "-F", "-S"});
      INFO("predict: status " << p.status << "\n" << reported(p));
      REQUIRE(p.status == 0);
      const std::vector<double> e = predicted_values("energy.pred");
      const std::vector<double> f = predicted_values("forces.pred");
      CHECK(e.size() == 6);
      CHECK(f.size() == 63);
      for (double x : e) CHECK(std::fabs(x) < 1e3);
      for (double x : f) CHECK(std::fabs(x) < 1e3);
    }
  }
}

/* Pins: `tadah train` of M_KRR Kern_RBF with SBASIS 0 or 1 exits 1, naming
 * SBASIS ("SBASIS 0", "at least 2"), and writes no potential.
 * Before the fix: SBASIS 0 wrote into a basis of 0 columns (SIGSEGV, the
 * process died); SBASIS 1 built the basis e0 alone and exited 1 with the
 * ColumnLayout message, which names no SBASIS. */
TEST_CASE("Subcommand: train refuses SBASIS 0 and 1 for a non-linear kernel",
          "[TadahCLI][train][nonlinear]") {
  ScratchCwd cwd("nonlinear_sbasis");
  std::ofstream("db.tadah") << nonlinear_dataset();
  for (const char* s : {"1", "0"}) {
    INFO("SBASIS " << s);
    std::filesystem::remove("pot.tadah");
    std::ofstream("config") << with_line(
        nonlinear_config(kNonlinearModels[0],
                         "BIAS false\nNORM false\nLAMBDA 0\nOALGO 1\n"),
        "SBASIS", std::string("SBASIS ") + s);
    const CliRun r =
        train_printed("config", {"-o", "pot.tadah"}, {"-F", "-S"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, std::string("SBASIS ") + s));
    CHECK(contains(rep, "at least 2"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

/* Pins: `tadah predict` refuses an M_KRR Kern_RBF potential (written
 * here, the format line and the lines of its model: SBASIS 5, descriptor
 * size 3) whose basis does not fit, exiting 1
 * with a message naming the keys and writing no energy.pred: without the
 * BASIS line ("no basis vectors (SBASIS and BASIS)"); with 4 WEIGHTS ("4
 * WEIGHTS but SBASIS 5"); with 7 BASIS values ("not a multiple of SBASIS
 * 5"); with 5 vectors of 4 values ("basis vectors of 4 values each", "has
 * 3 components (DSIZE)"). With 15 BASIS values and 5 WEIGHTS it predicts
 * (a pin).
 * Before the fix: without BASIS it exited 0 and predicted E = 0 for every
 * structure; with 4 WEIGHTS it exited 0, having read past them; with 7
 * values it wrote past a vector of 5 and the process aborted (a heap
 * corruption), so the last case did not run (with vectors of 4 values
 * every kernel evaluation reads past the descriptors). */
TEST_CASE("Subcommand: predict refuses a non-linear KRR potential whose "
          "basis does not fit, naming the keys",
          "[TadahCLI][predict][nonlinear]") {
  ScratchCwd cwd("nonlinear_basis_load");
  std::ofstream("db.tadah") << nonlinear_dataset();
  auto values = [](const char* key, int n, double step) {
    std::ostringstream o;
    o << key;
    for (int v = 0; v < n; ++v) o << " " << step * (v + 1);
    return o.str();
  };
  // The configuration without the lines of its fit and run, which a
  // potential with the format line does not hold.
  std::string model = nonlinear_config(kNonlinearModels[0],
                                       "BIAS false\nNORM false\n");
  for (const char* key : {"DBFILE", "VERBOSE"}) model = with_line(model, key, "");
  model = with_line(model, "MODEL", "MODEL M_KRR Kern_RBF");
  const std::string pot = "POTENTIAL_FORMAT 1\n" + model +
                          values("BASIS", 15, 0.1) + "\n" +
                          values("WEIGHTS", 5, 0.5) + "\n";
  {
    std::ofstream("pot.tadah") << pot;
    const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                "db.tadah"});
    INFO("15 BASIS values, 5 WEIGHTS: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(predicted_values("energy.pred").size() == 6);
  }
  const std::vector<std::pair<std::string, std::vector<std::string>>> bad = {
      {with_line(pot, "BASIS", ""),
       {"no basis vectors (SBASIS and BASIS)"}},
      {with_line(pot, "WEIGHTS", values("WEIGHTS", 4, 0.5)),
       {"4 WEIGHTS but SBASIS 5"}},
      {with_line(pot, "BASIS", values("BASIS", 7, 0.1)),
       {"not a multiple of SBASIS 5"}},
      {with_line(pot, "BASIS", values("BASIS", 20, 0.1)),
       {"basis vectors of 4 values each", "has 3 components (DSIZE)"}}};
  for (const auto& b : bad) {
    INFO("expected: " << b.second.front());
    std::ofstream("bad.tadah") << b.first;
    std::filesystem::remove("energy.pred");
    const CliRun r = run_tadah({"tadah", "predict", "-p", "bad.tadah", "-d",
                                "db.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    for (const std::string& what : b.second) CHECK(contains(rep, what));
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
  }
}

/* ---- the [retrain] cases ----------------------------------------------
 *
 * `tadah train -c pot.tadah`, with a DBFILE, retrains a potential from its
 * own file: the fit replaces what the potential holds of its own fit
 * (WEIGHTS, a kernel's BASIS, NMEAN, NSTDEV, SIGMA), so none of it is read
 * when the model to train is built. */

namespace {

/* The numbers of the line of `key` in `text` (its tokens after the key). */
std::vector<double> line_numbers(const std::string& text,
                                 const std::string& key) {
  std::vector<double> v;
  const std::vector<std::string> tok = line_tokens(text, key);
  for (std::size_t i = 1; i < tok.size(); ++i) v.push_back(std::stod(tok[i]));
  return v;
}

/* The potential `pot` as a training configuration of the dataset `db`: its
 * DBFILE line, if it has one (a potential has none; an M_BLR potential
 * written before the potential-content fix kept the one it was trained
 * with), replaced by `DBFILE db`. */
std::string as_training_config(const std::string& pot, const std::string& db) {
  return with_line(pot, "DBFILE", "") + "DBFILE " + db + "\n";
}

/* The Nb-Ta keys with D2_BP of `n` functions (3 or 4). */
std::string nbta_keys_bp(const std::string& keys, int n) {
  std::string k = with_line(keys, "TYPE2B", "TYPE2B D2_BP " +
                                                std::to_string(n) + " " +
                                                std::to_string(n) + " * *");
  k = with_line(k, "CGRID2B",
                n == 4 ? "CGRID2B 2.4 3.1 3.9 4.5" : "CGRID2B 2.4 3.1 3.9");
  return with_line(k, "SGRID2B",
                   n == 4 ? "SGRID2B 1.0 1.2 0.9 1.1" : "SGRID2B 1.0 1.2 0.9");
}

}  // namespace

/* Pins: on Nb-Ta cells all of the composition Nb2 Ta2, M_KRR Kern_Quadratic
 * implementation 2 with BIAS true (SBASIS 5, LAMBDA 1e-3) trains (exit 0:
 * its energies-only solve is not composition-checked), and `tadah train -c`
 * of a configuration that includes its potential with CONFIG (and the
 * FITMODE block of the data and of its LAMBDA and FORM KERNEL) retrains it
 * (exit 0, 5 WEIGHTS and 5 x 5 BASIS values), also the potential of a
 * 4-function D2_BP (BASIS vectors of 6 values) with its lines edited to a
 * 3-function D2_BP (DSIZE 5: 5 x 5 BASIS values).
 * Before the fix: both retrains exited 1, "cannot determine ... rank 1,
 * while 2 intercepts are fitted": the check before the fit took the
 * intercepts of the potential's basis e_0, e_1 (for the 4-function
 * potential evaluating its 6-value vectors at the 5-entry descriptor, past
 * its end). */
TEST_CASE("Subcommand: train -c retrains an M_KRR implementation 2 BIAS "
          "potential from its own file",
          "[TadahCLI][train][bias][retrain]") {
  ScratchCwd cwd("retrain_krr2");
  std::ofstream("fixed.tadah") << nbta_dataset(true);
  // MODEL M_KRR Kern_Quadratic 2 and LAMBDA 1e-3: FORM KERNEL in the
  // block.
  const std::string model =
      with_line(kNbTaModel, "MODEL", "MODEL M_KRR Kern_Quadratic\nSBASIS 5");
  const std::string block = with_line(nbta_block("fixed.tadah", "", "", true),
                                      "LAMBDA", "            LAMBDA 1e-3");
  auto train = [](const std::string& cfg, const std::string& out) {
    const CliRun r = run_tadah({"tadah", "train", "-c", cfg, "-o", out});
    INFO("train -c " << cfg << ": status " << r.status << "\n"
                     << reported(r));
    CHECK(r.status == 0);
    return r.status == 0 && std::filesystem::exists(out);
  };
  write_plain_fit("config", model + block);
  REQUIRE(train("config", "pot.tadah"));
  // The block of the retrain: its data, the potential's LAMBDA and FORM
  // KERNEL.
  const std::string retrain =
      data_block("fixed.tadah", objective_lines("            LAMBDA 0.001\n"
                                                "            FORM KERNEL\n"));
  write_retrain("re.train", "CONFIG pot.tadah\n" + retrain);
  if (train("re.train", "re.tadah")) {
    CHECK(line_numbers(slurp("re.tadah"), "WEIGHTS").size() == 5u);
    CHECK(line_numbers(slurp("re.tadah"), "BASIS").size() == 25u);
  }

  write_plain_fit("config4", nbta_keys_bp(model, 4) + block);
  REQUIRE(train("config4", "pot4.tadah"));
  REQUIRE(line_numbers(slurp("pot4.tadah"), "BASIS").size() == 30u);
  std::ofstream("pot4_3.tadah") << nbta_keys_bp(slurp("pot4.tadah"), 3);
  write_retrain("re3.train", "CONFIG pot4_3.tadah\n" + retrain);
  if (train("re3.train", "re3.tadah"))
    CHECK(line_numbers(slurp("re3.tadah"), "BASIS").size() == 25u);
}

/* Pins: on Nb-Ta cells of varied composition, `tadah train -c` of a
 * configuration that includes the potential with CONFIG (and the FITMODE
 * block of its data) retrains an M_KRR Kern_Quadratic potential (BIAS true,
 * SBASIS 6: 6 WEIGHTS, 6 x 5 BASIS values) with its SBASIS line edited to
 * 10 and to 7 (exit 0; 10 and 7 WEIGHTS, 10 x 5 and 7 x 5 BASIS values),
 * and trains an M_BLR BF_Linear potential (5 WEIGHTS) with its MODEL line
 * edited to MODEL M_KRR Kern_RBF, MPARAMS 1.0 and SBASIS 6 (exit 0, 6
 * WEIGHTS; implementation 1, the default: a potential with the format line
 * holds MODEL of two values).
 * Before the fix: all three exited 1 when the model was built from the
 * potential: "the potential has 6 WEIGHTS but SBASIS 10 basis vectors
 * (BASIS)", "BASIS has 30 values, which is not a multiple of SBASIS 7",
 * "the potential has WEIGHTS but no basis vectors (SBASIS and BASIS)". */
TEST_CASE("Subcommand: train -c retrains a kernel potential with another "
          "SBASIS, and a linear potential as a kernel model",
          "[TadahCLI][train][bias][retrain]") {
  ScratchCwd cwd("retrain_krr_sbasis");
  std::ofstream("db.tadah") << nbta_dataset(false);
  // MODEL M_KRR Kern_Quadratic 1: no FORM line.
  write_plain_fit("config", with_line(kNbTaModel, "MODEL",
                                      "MODEL M_KRR Kern_Quadratic\nSBASIS 6") +
                                nbta_block("db.tadah"));
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string pot = slurp("pot.tadah");
  REQUIRE(line_numbers(pot, "WEIGHTS").size() == 6u);
  REQUIRE(line_numbers(pot, "BASIS").size() == 30u);
  for (int s : {10, 7}) {
    CAPTURE(s);
    std::ofstream("edited.tadah")
        << with_line(pot, "SBASIS", "SBASIS " + std::to_string(s));
    write_retrain("re.train", "CONFIG edited.tadah\n" + data_block("db.tadah"));
    std::filesystem::remove("re.tadah");
    const CliRun r = run_tadah({"tadah", "train", "-c", "re.train", "-o",
                                "re.tadah"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    if (!std::filesystem::exists("re.tadah")) continue;
    const std::string re = slurp("re.tadah");
    CHECK(line_numbers(re, "WEIGHTS").size() == std::size_t(s));
    CHECK(line_numbers(re, "BASIS").size() == std::size_t(5 * s));
  }

  write_plain_fit("lin_cfg", kNbTaModel + nbta_block("db.tadah"));
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "lin_cfg", "-o",
                                "lin.tadah"});
    INFO("train linear: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string lin = slurp("lin.tadah");
  REQUIRE(line_numbers(lin, "WEIGHTS").size() == 5u);
  std::ofstream("rbf_lin.tadah") << with_line(
      lin, "MODEL", "MODEL M_KRR Kern_RBF\nMPARAMS 1.0\nSBASIS 6");
  write_retrain("rbf.train", "CONFIG rbf_lin.tadah\n" + data_block("db.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "rbf.train", "-o",
                              "rbf.tadah"});
  INFO("linear potential as Kern_RBF: status " << r.status << "\n"
                                               << reported(r));
  CHECK(r.status == 0);
  if (std::filesystem::exists("rbf.tadah"))
    CHECK(line_numbers(slurp("rbf.tadah"), "WEIGHTS").size() == 6u);
}

/* Pins: `tadah train` of an M_BLR BF_Linear model with OALGO 3 (ALGO
 * SVD_EVIDENCE; BIAS true on the Nb-Ta cells, LAMBDA 0) writes 5 WEIGHTS
 * and no WCOV, WNOISE or SIGMA; `tadah train -c` of a configuration that
 * includes that potential with CONFIG and holds the FITMODE block of the
 * data and of an OALGO 1 or 3 (the default ALGO SVD, or ALGO SVD_EVIDENCE)
 * exits 0 and writes no WCOV, WNOISE or SIGMA, and with OALGO 3 the WEIGHTS
 * of the first fit (1e-12 relative: the same fit of the same data). With a
 * SIGMA line of 1 + 5 x 5 values appended (as an OALGO 3 potential of
 * Tadah! 1.5.0 has one) the retrain is refused (status 1, no re.tadah),
 * naming the line, a deprecated key, which a potential with the format line
 * does not hold ("Key SIGMA on line N of edited.tadah (CONFIG on line 1 of
 * re.train) is not accepted here: SIGMA is a deprecated key"). The
 * potential as Tadah! 1.5.0 wrote it (no format line, its OALGO line and
 * the SIGMA line) is refused naming tadah upgrade; tadah upgrade writes it,
 * naming the SIGMA line as a deprecated key ("SIGMA 5 1e-6 0 and 23 more
 * values (line N): a deprecated key"), and the retrain from the upgraded
 * potential gives what the retrain of the potential gives.
 * Before the fix: the potentials had the WCOV and WNOISE of their fit (this
 * case, then named "Subcommand: train -c replaces the covariance of an
 * OALGO 3 potential", compared them). Before the fix of a reused trainer: the
 * OALGO 1 potential kept the old SIGMA, and with OALGO 3 the new SIGMA was
 * appended to it. Until a fit refused the deprecated keys: the retrain
 * with the SIGMA line exited 0, the line ignored with a notice. Until every
 * reader refused a potential without the format line: the retrain refused
 * the SIGMA line of either with the reason of the deprecated key. */
TEST_CASE("Subcommand: train -c of an OALGO 3 potential writes the weights "
          "of its own fit and no covariance",
          "[TadahCLI][train][retrain]") {
  ScratchCwd cwd("retrain_sigma");
  std::ofstream("db.tadah") << nbta_dataset(false);
  // OALGO 3: ALGO SVD_EVIDENCE.
  write_plain_fit("config", kNbTaModel + with_line(nbta_block("db.tadah"),
                                                   "ALGO",
                                                   "            ALGO "
                                                   "SVD_EVIDENCE"));
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string pot = slurp("pot.tadah");
  const std::vector<double> w = line_numbers(pot, "WEIGHTS");
  REQUIRE(w.size() == 5u);
  for (const char* key : {"WCOV", "WNOISE", "SIGMA"}) {
    INFO(key);
    CHECK(line_tokens(pot, key).empty());
  }
  std::string sigma = "SIGMA 5";
  for (int i = 0; i < 5; ++i)
    for (int j = 0; j < 5; ++j) sigma += i == j ? " 1e-6" : " 0";
  for (int oalgo : {1, 3}) {
    CAPTURE(oalgo);
    std::filesystem::remove("re.tadah");
    const std::string edited =
        with_line(pot, "OALGO", "OALGO " + std::to_string(oalgo));
    // The block of the retrain: its data, and OALGO 3 as ALGO SVD_EVIDENCE.
    const std::string block =
        data_block("db.tadah", oalgo == 1 ? ""
                                          : "        SOLVER\n"
                                            "            LIB TADAH\n"
                                            "            ALGO SVD_EVIDENCE\n"
                                            "        ENDSOLVER\n");
    std::ofstream("edited.tadah") << edited << sigma << "\n";
    write_retrain("re.train", "CONFIG edited.tadah\n" + block);
    {
      const CliRun s = run_tadah({"tadah", "train", "-c", "re.train", "-o",
                                  "re.tadah"});
      const std::string rep = reported(s);
      INFO("with SIGMA: status " << s.status << "\n" << rep);
      CHECK(s.status == 1);
      CHECK(contains(rep, "Key SIGMA on line " +
                              std::to_string(lines_in(edited) + 1) +
                              " of edited.tadah (CONFIG on line 1 of "
                              "re.train) is not accepted here: SIGMA is a "
                              "deprecated key, and a potential with the line "
                              "POTENTIAL_FORMAT 1 holds the keys of its "
                              "model alone"));
      CHECK_FALSE(std::filesystem::exists("re.tadah"));
    }
    // The potential as Tadah! 1.5.0 wrote it: no format line, its OALGO
    // line and the SIGMA line.
    const std::string old = earlier_form(pot) + "OALGO " +
                            std::to_string(oalgo) + "\n";
    std::ofstream("old.tadah") << old << sigma << "\n";
    std::filesystem::remove("old.upgraded.tadah");
    write_retrain("old.train", "CONFIG old.tadah\n" + block);
    {
      const CliRun s = run_tadah({"tadah", "train", "-c", "old.train", "-o",
                                  "re.tadah"});
      const std::string rep = reported(s);
      INFO("earlier, with SIGMA: status " << s.status << "\n" << rep);
      CHECK(s.status == 1);
      CHECK(contains(rep, "old.tadah (CONFIG on line 1 of old.train) has "
                          "WEIGHTS and no POTENTIAL_FORMAT line. tadah "
                          "upgrade -p old.tadah -o old.upgraded.tadah "
                          "writes it with the line"));
      CHECK_FALSE(std::filesystem::exists("re.tadah"));
      const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah",
                                  "-o", "old.upgraded.tadah"});
      INFO("upgrade: status " << u.status << "\n" << reported(u));
      REQUIRE(u.status == 0);
      CHECK(contains(u.out, "SIGMA 5 1e-6 0 and 23 more values (line " +
                                std::to_string(lines_in(old) + 1) +
                                "): a deprecated key."));
    }
    const auto retrain = [&](const std::string& included) {
      std::filesystem::remove("re.tadah");
      write_retrain("re.train", "CONFIG " + included + "\n" + block);
      const CliRun r = run_tadah({"tadah", "train", "-c", "re.train", "-o",
                                  "re.tadah"});
      INFO(included << ": status " << r.status << "\n" << reported(r));
      REQUIRE(r.status == 0);
      const std::string re = slurp("re.tadah");
      for (const char* key : {"WCOV", "WNOISE", "SIGMA"}) {
        INFO(key);
        CHECK(line_tokens(re, key).empty());
      }
      const std::vector<double> out = line_numbers(re, "WEIGHTS");
      REQUIRE(out.size() == w.size());
      if (oalgo == 3)
        for (std::size_t i = 0; i < out.size(); ++i)
          CHECK(out[i] == Approx(w[i]).epsilon(1e-12).margin(1e-300));
    };
    std::ofstream("edited.tadah") << edited;
    retrain("edited.tadah");
    retrain("old.upgraded.tadah");
  }
}

/* Pins: `tadah train` of M_KRR Kern_Quadratic with BIAS true on the Nb-Ta
 * cells (SBASIS 6) and FIX WEIGHTS (3) 0.05 (FIXINDEX 3) prints the
 * FIXINDEX WARNING naming the kernel's intercepts, "its intercepts are
 * weights 1 (Nb) and 2 (Ta)" (the intercept vectors e_0 and e_1 its fit
 * draws first), and trains (exit 0).
 * Before the fix: the WARNING said "weights 1 to 2 belong to its intercept
 * basis vectors e_0 .. e_1, one per species" (the kernel has no basis
 * before its fit).
 * Before the fix that names the FIX line: it began "FIXINDEX with BIAS
 * true" and said what the layout was "Before 2.0.0". */
TEST_CASE("Subcommand: train warns of FIXINDEX with BIAS true naming the "
          "intercept weights of a kernel",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_kernel_fixindex");
  std::ofstream("db.tadah") << nbta_dataset(false);
  write_plain_fit(
      "config",
      with_line(kNbTaModel, "MODEL", "MODEL M_KRR Kern_Quadratic\nSBASIS 6") +
          nbta_block("db.tadah", "", "        FIX WEIGHTS (3) 0.05\n"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 0);
  CHECK(contains(rep, "FIX WEIGHTS (3) on line 19 of config, with BIAS true "
                      "and 2 ATOM species (Nb Ta): "));
  CHECK(contains(rep, "its intercepts are weights 1 (Nb) and 2 (Ta)"));
  CHECK_FALSE(contains(rep, "FIXINDEX"));
  CHECK_FALSE(contains(rep, "2.0.0"));
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: the dry run of a nested fit on the Nb-Ta cells with BIAS true and
 * FIX WEIGHTS (3) 0.05 in STAGE1 prints the WARNING of the stage-2 startup
 * check, "[stage 2] WARNING: FIX WEIGHTS (3) on line 26 of config, with
 * BIAS true and 2 ATOM species (Nb Ta): ...", naming the FIX line as
 * written, and no release.
 * Before the fix: "[stage 2] WARNING: FIXINDEX with BIAS true and 2 ATOM
 * species (Nb Ta): ... Before 2.0.0 BIAS true had one intercept ...". */
TEST_CASE("Subcommand: train of a nested fit warns of a FIX WEIGHTS line "
          "with BIAS true naming the line",
          "[TadahCLI][train][bias]") {
  ScratchCwd cwd("bias_nested_fix");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::ofstream("val.tadah") << nbta_dataset(false);
  std::ofstream("config") << kNbTaModel
                          << "\n"
                             "FITMODE\n"
                             "    STRATEGY NFP\n"
                             "    WORKERS 1\n"
                             "    DATA\n"
                             "        ID train\n"
                             "        DBFILE db.tadah\n"
                             "    ENDDATA\n"
                             "    DATA\n"
                             "        ID val\n"
                             "        DBFILE val.tadah\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        TRAINING train\n"
                             "        FIX WEIGHTS (3) 0.05\n"
                             "        OBJECTIVE\n"
                             "            FORCE false\n"
                             "            STRESS false\n"
                             "            LAMBDA 0\n"
                             "        ENDOBJECTIVE\n"
                             "    ENDSTAGE1\n"
                             "    STAGE2\n"
                             "        VALIDATION val\n"
                             "        FIT RCUT2B (1) 4.5 5.5\n"
                             "        OBJECTIVE\n"
                             "            PC_ERMSE 0 1\n"
                             "        ENDOBJECTIVE\n"
                             "        SOLVER\n"
                             "            LIB NLOPT\n"
                             "            ALGO LN_BOBYQA\n"
                             "            MAXEVAL 3\n"
                             "        ENDSOLVER\n"
                             "    ENDSTAGE2\n"
                             "ENDFITMODE\n";
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "--dry-run"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 0);
  CHECK(contains(rep, "[stage 2] WARNING: FIX WEIGHTS (3) on line 26 of "
                      "config, with BIAS true and 2 ATOM species (Nb Ta): "
                      "weights 1 to 2 are the per-species intercepts"));
  CHECK_FALSE(contains(rep, "FIXINDEX"));
  CHECK_FALSE(contains(rep, "2.0.0"));
}
#endif

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train` of a nested fit (the configuration of
 * nonlinear_config() for Kern_RBF, written as one configuration) with
 * M_KRR Kern_RBF (SBASIS 5) and FIT WATOM (1)
 * 0.5 2.0 in STAGE2 (every evaluation changes the descriptors, so the cached
 * trainer redraws the basis and fits it again; LN_SBPLX, MAXEVAL 3,
 * PC_ERMSE and PC_FRMSE, a copy of the training set, val.tadah, as the
 * validation set: a nest reads each file in one role) exits 0 and writes
 * pot_nfp.tadah with the model's MODEL, without the third value of M_KRR
 * (a setting of the fit: reversed on purpose, the line had it), SBASIS 5
 * and 15 BASIS values;
 * every evaluation has a finite ERMSE[1] in stage2_stats.tadah; the ERMSE[1] of
 * the evaluation with the smallest TOTAL_LOSS/N (stage2_loss.tadah) equals the
 * Energy RMSE of `tadah predict -A` with pot_nfp.tadah on the same set
 * (2e-6 relative: stage2_stats.tadah and -A each print 7 significant digits), so
 * the potential written is the model evaluated; a second run in the same
 * process gives the same losses, column by column (the ITERATION numbers
 * go on), as the basis draw is fixed.
 * Before the fix: every evaluation's training threw the ColumnLayout
 * check, no evaluation produced a loss, and the run exited 1 without
 * pot_nfp.tadah. */
TEST_CASE("Subcommand: hpo trains a non-linear KRR model in every evaluation",
          "[TadahCLI][solvers][nonlinear]") {
  ScratchCwd cwd("nonlinear_nfp");
  std::ofstream("db.tadah") << nonlinear_dataset();
  std::ofstream("val.tadah") << nonlinear_dataset();
  {
    std::ofstream os("config.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_Blip5 3 3 Ta Ta\n"
          "CGRID2B 2.8 3.5 4.2\n"
          "SGRID2B 2.0 2.0 2.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "MODEL M_KRR Kern_RBF\n"
          "MPARAMS 1.0\n"
          "SBASIS 5\n"
          "BIAS false\n"
          "NORM false\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            LAMBDA 0\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO SVD\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WATOM (1) 0.5 2.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 3\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const std::vector<std::string> loss_columns = {
      "L(ERMSE)[1]", "L(FRMSE)[1]", "TOTAL_LOSS/N"};
  std::vector<std::vector<std::string>> losses[2];
  for (int run = 0; run < 2; ++run) {
    INFO("run " << run + 1);
    for (const char* f : {"pot_nfp.tadah", "stage2_loss.tadah", "stage2_stats.tadah"})
      std::filesystem::remove(f);
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    INFO("status " << r.status << "\n" << reported(r) << "\ntrain.log:\n"
                   << (std::filesystem::exists("train.log")
                           ? slurp("train.log")
                           : std::string()));
    REQUIRE(r.status == 0);
    REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
    const std::string best = slurp("pot_nfp.tadah");
    CHECK(line_tokens(best, "MODEL") ==
          std::vector<std::string>{"MODEL", "M_KRR", "Kern_RBF"});
    CHECK(line_tokens(best, "SBASIS") == std::vector<std::string>{"SBASIS", "5"});
    CHECK(line_tokens(best, "BASIS").size() == 1 + 5 * 3);
    INFO("stage2_stats.tadah:\n" << slurp("stage2_stats.tadah") << "\nstage2_loss.tadah:\n"
                          << slurp("stage2_loss.tadah"));
    const auto ermse = table_column("stage2_stats.tadah", "ERMSE[1]");
    const auto total = table_column("stage2_loss.tadah", "TOTAL_LOSS/N");
    REQUIRE(ermse);
    REQUIRE(total);
    REQUIRE(ermse->size() == 3);
    REQUIRE(total->size() == 3);
    CHECK(table_column("stage2_stats.tadah", "#ITERATION") ==
          table_column("stage2_loss.tadah", "#ITERATION"));
    std::size_t ibest = 0;
    for (std::size_t i = 0; i < 3; ++i) {
      REQUIRE(is_finite_number((*ermse)[i]));
      REQUIRE(is_finite_number((*total)[i]));
      if (std::strtod((*total)[i].c_str(), nullptr) <
          std::strtod((*total)[ibest].c_str(), nullptr))
        ibest = i;
    }
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_nfp.tadah",
                                "-d", "db.tadah", "-A"});
    INFO("predict: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    const std::vector<std::string> ml =
        metric_fields(p.out, "Energy RMSE (meV/atom)");
    REQUIRE_FALSE(ml.empty());
    const double mean = std::stod(ml[0]);  // meV/atom, as stage2_stats.tadah
    CHECK(mean == Approx(std::strtod((*ermse)[ibest].c_str(), nullptr))
                      .epsilon(2e-6));
    for (const std::string& col : loss_columns) {
      const auto v = table_column("stage2_loss.tadah", col);
      REQUIRE(v);
      losses[run].push_back(*v);
    }
  }
  CHECK(losses[0] == losses[1]);
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- [index]: data print, analysis descriptor and analysis bfunc -i ---- */

namespace {

/* The labels of the structures `tadah data print` printed, in order: the
 * third token of each "Structure  :    <label>" line. */
std::vector<std::string> printed_labels(const std::string& out) {
  std::vector<std::string> labels;
  std::istringstream in(out);
  for (std::string line; std::getline(in, line);) {
    std::istringstream ss(line);
    std::string key, colon, label;
    if (ss >> key >> colon >> label && key == "Structure" && colon == ":")
      labels.push_back(label);
  }
  return labels;
}

/* `tadah data print -d db.tadah -i <values...>`. */
CliRun print_indices(const std::vector<std::string>& values) {
  std::vector<std::string> args = {"tadah", "data", "print", "-d", "db.tadah", "-i"};
  args.insert(args.end(), values.begin(), values.end());
  return run_tadah(args);
}

/* Writes db.tadah, Ta dimers S1 ... S5 (5 A cubic cells), and pot.tadah,
 * the D2_BP pair potential kPairPotential. */
void write_descriptor_fixture() {
  std::ofstream os("db.tadah");
  for (int k = 1; k <= 5; ++k)
    os << weighted_entry("S" + std::to_string(k), "1 1 1",
                         std::to_string(2.4 + 0.2 * k) + " 0.3 0.2", "0", "0");
  std::ofstream("pot.tadah") << kPairPotential;
}

/* `tadah analysis descriptor -d db.tadah -p pot.tadah -o d.out -i
 * <values...>`, after removing d.out. */
CliRun descriptor_indices(const std::vector<std::string>& values) {
  std::filesystem::remove("d.out");
  std::vector<std::string> args = {"tadah", "analysis", "descriptor", "-d", "db.tadah",
                                   "-p", "pot.tadah", "-o", "d.out", "-i"};
  args.insert(args.end(), values.begin(), values.end());
  return run_tadah(args);
}

/* The structure labels of a descriptor output file, in order: the text
 * after "# Structure: " on each such line. */
std::vector<std::string> descriptor_labels(const std::string& path) {
  std::vector<std::string> labels;
  std::ifstream in(path);
  const std::string head = "# Structure: ";
  for (std::string line; std::getline(in, line);)
    if (line.rfind(head, 0) == 0) labels.push_back(line.substr(head.size()));
  return labels;
}

/* Writes blip.cfg: a D2_Blip5 model with 4 basis functions (centres 2, 3, 4
 * and 5 A). */
void write_bfunc_fixture() {
  std::ofstream("blip.cfg") << "ATOM Ta\nTYPE2B D2_Blip5 4 4 Ta Ta\nRCTYPE2B Cut_PT\n"
                               "RCUT2B 9.0\nCGRID2B 2.0 3.0 4.0 5.0\n"
                               "SGRID2B 1.0 1.0 1.0 1.0\nMODEL M_KRR Kern_Linear\n"
                               "INIT2B true\n";
}

/* `tadah analysis bfunc -c blip.cfg -r 1 5 4 --type 2b Y -o b.out
 * [-i <values...>]`, after removing b.out. */
CliRun bfunc_indices(const std::vector<std::string>& values) {
  std::filesystem::remove("b.out");
  std::vector<std::string> args = {"tadah", "analysis", "bfunc", "-c", "blip.cfg", "-r",
                                   "1", "5", "4", "--type", "2b", "Y", "-o", "b.out"};
  if (!values.empty()) {
    args.push_back("-i");
    args.insert(args.end(), values.begin(), values.end());
  }
  return run_tadah(args);
}

/* The blocks of a bfunc output file: its runs of non-blank lines. */
std::vector<std::string> bfunc_blocks(const std::string& path) {
  std::vector<std::string> blocks;
  std::ifstream in(path);
  std::string block;
  for (std::string line; std::getline(in, line);) {
    if (line.find_first_not_of(" \t\r") == std::string::npos) {
      if (!block.empty()) blocks.push_back(block);
      block.clear();
    } else {
      block += line + "\n";
    }
  }
  if (!block.empty()) blocks.push_back(block);
  return blocks;
}

}  // namespace

/* Pins: `tadah data print -i` parses its values strictly and checks them
 * against the 5 structures of the dataset before reading any:
 *  - -i 4-9 exits 1 with "index 9 (in '4-9') is outside 1-5 (the dataset
 *    has 5 structures)" and prints no structure;
 *  - -i 5-2 exits 1 naming the descending range ("'5-2' is a descending
 *    range"); -i 6 exits 1 naming the bound ("index 6 is outside 1-5");
 *  - -i 1 3 (two values) is one list: exit 0, S1 and S3 printed;
 *  - -i 3,1 prints S3 then S1 (the given order); -i 2,2 prints S2 once.
 * Before the fix: 4-9 printed S4 and S5 with exit 0 (6-9 dropped
 * silently), 5-2 and 6 stopped with 'No structures found in the database
 * with the given indices.', and 1 3 was dropped as 'Non-numeric' (exit 1). */
TEST_CASE("Subcommand: data print -i parses strictly and checks bounds first",
          "[TadahCLI][exit-status][data][index]") {
  ScratchCwd cwd("print_index");
  write_numbered_dataset("db.tadah", 5);
  const std::vector<std::pair<std::vector<std::string>, std::string>> bad = {
      {{"4-9"}, "index 9 (in '4-9') is outside 1-5 (the dataset has 5 structures)"},
      {{"5-2"}, "'5-2' is a descending range"},
      {{"6"}, "index 6 is outside 1-5"}};
  for (const auto& b : bad) {
    INFO("-i " << b.first[0]);
    const CliRun r = print_indices(b.first);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah data print: "));
    CHECK(contains(rep, b.second));
    CHECK(printed_labels(r.out).empty());
  }
  const std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>> ok = {
      {{"1", "3"}, numbered_labels({1, 3})},
      {{"3,1"}, numbered_labels({3, 1})},
      {{"2,2"}, numbered_labels({2})}};
  for (const auto& c : ok) {
    INFO("-i " << c.first[0] << (c.first.size() > 1 ? " " + c.first[1] : ""));
    const CliRun r = print_indices(c.first);
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(printed_labels(r.out) == c.second);
  }
}

/* Pins: `tadah data print -i 1-10000000` on 5 structures exits 1 at once,
 * naming index 10000000, before any structure is read.
 * Before the fix: the range was expanded to ten million indices and each
 * re-read the file from its start (StructureDB::add(file, i - 1) per
 * index): the command ran for minutes (killed by the test's timeout). */
TEST_CASE("Subcommand: data print -i refuses a range past the dataset at once",
          "[TadahCLI][exit-status][data][index]") {
  ScratchCwd cwd("print_index_range");
  write_numbered_dataset("db.tadah", 5);
  const CliRun r = print_indices({"1-10000000"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "index 10000000 (in '1-10000000') is outside 1-5"));
}

/* Pins: `tadah analysis descriptor -i` selects structures by their 1-based
 * index in the DBFILE, S1 ... S5:
 *  - -i 2 exits 0 and the output has structure S2 alone;
 *  - --index 1,3,5 (the example of the command's help) has S1, S3 and S5;
 *  - -i 6 exits 1 with "index 6 is outside 1-5 (the dataset has 5
 *    structures)" and writes no output.
 * Before the fix: every index above 1 was refused with 'Index out of bounds
 * for DBFILE.' (the largest index was compared with the number of DBFILEs,
 * 1), so -i 2 and the help's example failed; -i 6 gave the same message. */
TEST_CASE("Subcommand: analysis descriptor -i selects structures by 1-based index",
          "[TadahCLI][exit-status][analysis][index]") {
  ScratchCwd cwd("descriptor_index");
  write_descriptor_fixture();
  {
    const CliRun r = descriptor_indices({"2"});
    INFO("-i 2: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(descriptor_labels("d.out") == std::vector<std::string>{"S2"});
  }
  {
    std::filesystem::remove("d.out");
    const CliRun r = run_tadah({"tadah", "analysis", "descriptor", "-d", "db.tadah", "-p",
                                "pot.tadah", "-o", "d.out", "--index", "1,3,5"});
    INFO("--index 1,3,5: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(descriptor_labels("d.out") == numbered_labels({1, 3, 5}));
  }
  {
    const CliRun r = descriptor_indices({"6"});
    const std::string rep = reported(r);
    INFO("-i 6: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah analysis descriptor: index 6 is outside 1-5 (the dataset has "
                        "5 structures)"));
    CHECK_FALSE(std::filesystem::exists("d.out"));
  }
}

/* Pins: `tadah analysis descriptor -i 5-2` exits 1 naming the descending
 * range, and writes no output.
 * Before the fix: 5-2 expanded to no index, and the largest element of the
 * empty list was read: a segmentation fault that ends the test process. */
TEST_CASE("Subcommand: analysis descriptor -i refuses a descending range",
          "[TadahCLI][exit-status][analysis][index]") {
  ScratchCwd cwd("descriptor_index_descending");
  write_descriptor_fixture();
  const CliRun r = descriptor_indices({"5-2"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "tadah analysis descriptor: index '5-2' is a descending range"));
  CHECK_FALSE(std::filesystem::exists("d.out"));
}

/* Pins: `tadah analysis descriptor -i 1 3` (two values) is one list: exit
 * 0, the output has S1 and S3.
 * Before the fix: the values were joined into the one entry '1 3', dropped
 * as 'Non-numeric', and the largest element of the empty list was read: a
 * segmentation fault that ends the test process. */
TEST_CASE("Subcommand: analysis descriptor -i takes several values as one list",
          "[TadahCLI][exit-status][analysis][index]") {
  ScratchCwd cwd("descriptor_index_values");
  write_descriptor_fixture();
  const CliRun r = descriptor_indices({"1", "3"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(descriptor_labels("d.out") == numbered_labels({1, 3}));
}

/* Pins: `tadah analysis descriptor -i 0` exits 1 with "index 0 is outside
 * 1-5", at once.
 * Before the fix: index 0 became StructureDB::add(file, SIZE_MAX), which
 * skipped structures past the end of the file without end: the command hung
 * (the test runs until CTest's timeout). */
TEST_CASE("Subcommand: analysis descriptor -i refuses index 0",
          "[TadahCLI][exit-status][analysis][index]") {
  ScratchCwd cwd("descriptor_index_zero");
  write_descriptor_fixture();
  const CliRun r = descriptor_indices({"0"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "tadah analysis descriptor: index 0 is outside 1-5"));
  CHECK_FALSE(std::filesystem::exists("d.out"));
}

/* Pins: `tadah analysis bfunc -i` takes basis-function indices 1 ... 4 of
 * the D2_Blip5 model of blip.cfg:
 *  - -i 0, -i 9 and -i 5-2 exit 1 naming the index or range and the 4
 *    functions ("index 0 is outside 1-4 (the D2_Blip5 basis has 4
 *    functions)", "index 9 is outside 1-4", "'5-2' is a descending range"),
 *    and write no output;
 *  - -i 1 3 (two values) exits 0 with exactly three blocks, functions 1 and
 *    3 (as printed without -i) and the cutoff function.
 * Before the fix: -i 0 exited 0 with a function built from the grid entry
 * before the first (an out-of-bounds read), -i 9 was dropped with a WARNING
 * and exit 0, -i 5-2 printed only the cutoff function (exit 0), and -i 1 3
 * was dropped as 'Non-numeric', leaving only the cutoff function. */
TEST_CASE("Subcommand: analysis bfunc -i takes basis-function indices 1..N",
          "[TadahCLI][exit-status][analysis][index]") {
  ScratchCwd cwd("bfunc_index");
  write_bfunc_fixture();
  const CliRun all = bfunc_indices({});
  INFO("without -i: status " << all.status << "\n" << reported(all));
  REQUIRE(all.status == 0);
  const std::vector<std::string> every = bfunc_blocks("b.out");
  REQUIRE(every.size() == 5u);  // 4 functions and the cutoff
  const std::vector<std::pair<std::string, std::string>> bad = {
      {"0", "index 0 is outside 1-4 (the D2_Blip5 basis has 4 functions)"},
      {"9", "index 9 is outside 1-4"},
      {"5-2", "'5-2' is a descending range"}};
  for (const auto& b : bad) {
    INFO("-i " << b.first);
    const CliRun r = bfunc_indices({b.first});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah analysis bfunc: "));
    CHECK(contains(rep, b.second));
    CHECK_FALSE(std::filesystem::exists("b.out"));
  }
  const CliRun r = bfunc_indices({"1", "3"});
  INFO("-i 1 3: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  const std::vector<std::string> blocks = bfunc_blocks("b.out");
  REQUIRE(blocks.size() == 3u);
  CHECK(blocks[0] == every[0]);
  CHECK(blocks[1] == every[2]);
  CHECK(blocks[2] == every[4]);
}

namespace {
/* The rows (distance, value) of each block of a bfunc output file. */
std::vector<std::vector<std::pair<double, double>>> bfunc_rows(const std::string& path) {
  std::vector<std::vector<std::pair<double, double>>> rows;
  for (const std::string& block : bfunc_blocks(path)) {
    std::istringstream in(block);
    rows.emplace_back();
    for (double q, v; in >> q >> v;) rows.back().emplace_back(q, v);
  }
  return rows;
}

/* The values of the two-body descriptor of configuration @p path for the
 * pair Zi Zj at the distance r, as a fit evaluates them: the function
 * values with the descriptor's cutoff (value) and their derivatives in r
 * (derivative), and the cutoff function at r (cutoff). */
struct PairValues {
  std::vector<double> value, derivative;
  double cutoff = 0;
};
PairValues pair_values(const std::string& path, int Zi, int Zj, double r) {
  tadah::core::PeriodicTable::initialize();
  const tadah::core::Context c = tadah::core::parse_potential_file(path);
  std::unique_ptr<tadah::models::D2_Base> d(
      tadah::core::factory<tadah::models::D2_Base, const tadah::core::Context&>(
          c.get<std::string>("TYPE2B"), c));
  d->set_fidx(0);
  tadah::core::aed_type aed(d->size());
  tadah::core::fd_type fd(d->size());
  aed.set_zero();
  fd.set_zero();
  d->calc_all(Zi, Zj, r, r * r, aed, fd);
  PairValues v;
  for (std::size_t k = 0; k < d->size(); ++k) {
    v.value.push_back(aed(k));
    v.derivative.push_back(fd(k, 0));
  }
  double rcut = c.get<double>("RCUT2BMAX");
  std::unique_ptr<tadah::models::Cut_Base> fc(
      tadah::core::factory<tadah::models::Cut_Base, double&>(
          c.get<std::string>("RCTYPE2B"), rcut));
  v.cutoff = fc->calc(r);
  return v;
}

/* `tadah analysis bfunc -c <config> -r 0.5 1.5 11 --numeric 17 -o b.out`
 * with the other options @p more, after removing b.out. */
CliRun bfunc_pairs(const std::string& config, std::vector<std::string> more) {
  std::filesystem::remove("b.out");
  std::vector<std::string> args = {"tadah", "analysis", "bfunc", "-c", config, "-r", "0.5",
                                   "1.5", "11", "--numeric", "17", "-o", "b.out"};
  args.insert(args.end(), more.begin(), more.end());
  return run_tadah(args);
}

/* The distances at which the printed values are checked: points 2 and 6 of
 * -r 0.5 1.5 11, 0.6 and 1.0 A. */
const std::vector<std::size_t> kCheckedPoints = {1, 5};
}  // namespace

/* Pins: `tadah analysis bfunc` evaluates a two-body descriptor without a
 * grid through the descriptor itself. With the configuration zbl.tadah
 * (ATOM H, TYPE2B D2_ZBL -1 -1 -1 -1 H H, RCUT2B 1.5, Cut_Poly, no CGRID2B):
 *  - --type 2b Y -r 0.5 1.5 11 exits 0 with two blocks of 11 rows, the ZBL
 *    function of H H and the cutoff function; at 0.6 and 1.0 A the function
 *    is the descriptor's value over its cutoff function (the bare function)
 *    and the cutoff block the cutoff function; at 1.5 A, the end of the
 *    range and the cutoff radius, the function is that of the descriptor
 *    with RCUT2B 3, not 0;
 *  - with --rescale the function is the descriptor's value, and with
 *    --rescale --derivative its derivative in r.
 * Before the fix: exit 1 with "Key not found in the Context object:
 * CGRID2B"; with CGRID2B 1 and SGRID2B 1 the descriptor refused the grid
 * ("TYPE2B D2_ZBL takes 0 CGRID2B values"). */
TEST_CASE("Subcommand: analysis bfunc prints the D2_ZBL function of a "
          "configuration without a grid",
          "[TadahCLI][analysis][bfunc]") {
  ScratchCwd cwd("bfunc_zbl");
  std::ofstream("zbl.tadah") << "ATOM H\nINIT2B true\nTYPE2B D2_ZBL -1 -1 -1 -1 H H\n"
                                "RCUT2B 1.5\nRCTYPE2B Cut_Poly\n";
  std::ofstream("wide.tadah") << "ATOM H\nINIT2B true\nTYPE2B D2_ZBL -1 -1 -1 -1 H H\n"
                                 "RCUT2B 3\nRCTYPE2B Cut_Poly\n";
  const std::vector<double> q = tadah::core::linspace(0.5, 1.5, 11);
  {
    const CliRun r = bfunc_pairs("zbl.tadah", {"--type", "2b", "Y"});
    INFO("--type 2b Y: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 2u);
    REQUIRE(rows[0].size() == 11u);
    REQUIRE(rows[1].size() == 11u);
    for (const std::size_t i : kCheckedPoints) {
      const PairValues v = pair_values("zbl.tadah", 1, 1, q[i]);
      INFO("r = " << q[i]);
      CHECK(rows[0][i].first == Approx(q[i]));
      CHECK(rows[0][i].second == Approx(v.value[0] / v.cutoff).epsilon(1e-12));
      CHECK(rows[1][i].second == Approx(v.cutoff).epsilon(1e-12));
    }
    const PairValues end = pair_values("wide.tadah", 1, 1, q[10]);
    CHECK(rows[0][10].second > 0);
    CHECK(rows[0][10].second == Approx(end.value[0] / end.cutoff).epsilon(1e-12));
  }
  {
    const CliRun r = bfunc_pairs("zbl.tadah", {"--type", "2b", "--rescale"});
    INFO("--rescale: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 1u);
    for (const std::size_t i : kCheckedPoints)
      CHECK(rows[0][i].second ==
            Approx(pair_values("zbl.tadah", 1, 1, q[i]).value[0]).epsilon(1e-12));
  }
  {
    const CliRun r =
        bfunc_pairs("zbl.tadah", {"--type", "2b", "--rescale", "--derivative"});
    INFO("--rescale --derivative: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 1u);
    for (const std::size_t i : kCheckedPoints)
      CHECK(rows[0][i].second ==
            Approx(pair_values("zbl.tadah", 1, 1, q[i]).derivative[0]).epsilon(1e-12));
  }
}

/* Pins: with TYPE2B D2_LJ H H in place of the D2_ZBL line, --type 2b N
 * exits 0 with two blocks of 11 rows, the two functions of D2_LJ, which at
 * 0.6 and 1.0 A are the descriptor's values over its cutoff function, and
 * with --rescale its values; -i 2 prints the second function alone, and -i 3
 * exits 1 with "index 3 is outside 1-2 (the D2_LJ descriptor has 2
 * functions)". Before the fix: exit 1 with "Key not found in the Context
 * object: CGRID2B". */
TEST_CASE("Subcommand: analysis bfunc prints the D2_LJ functions of a "
          "configuration without a grid",
          "[TadahCLI][analysis][bfunc]") {
  ScratchCwd cwd("bfunc_lj");
  std::ofstream("lj.tadah") << "ATOM H\nINIT2B true\nTYPE2B D2_LJ H H\n"
                               "RCUT2B 1.5\nRCTYPE2B Cut_Poly\n";
  const std::vector<double> q = tadah::core::linspace(0.5, 1.5, 11);
  {
    const CliRun r = bfunc_pairs("lj.tadah", {"--type", "2b", "N"});
    INFO("--type 2b N: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 2u);
    for (std::size_t k = 0; k < 2; ++k) {
      REQUIRE(rows[k].size() == 11u);
      for (const std::size_t i : kCheckedPoints) {
        const PairValues v = pair_values("lj.tadah", 1, 1, q[i]);
        INFO("function " << k + 1 << ", r = " << q[i]);
        CHECK(rows[k][i].second == Approx(v.value[k] / v.cutoff).epsilon(1e-12));
      }
    }
  }
  {
    const CliRun r = bfunc_pairs("lj.tadah", {"--type", "2b", "--rescale"});
    INFO("--rescale: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 2u);
    for (std::size_t k = 0; k < 2; ++k)
      for (const std::size_t i : kCheckedPoints)
        CHECK(rows[k][i].second ==
              Approx(pair_values("lj.tadah", 1, 1, q[i]).value[k]).epsilon(1e-12));
  }
  {
    const CliRun r = bfunc_pairs("lj.tadah", {"--type", "2b", "--rescale", "-i", "2"});
    INFO("-i 2: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    const auto rows = bfunc_rows("b.out");
    REQUIRE(rows.size() == 1u);
    CHECK(rows[0][1].second ==
          Approx(pair_values("lj.tadah", 1, 1, q[1]).value[1]).epsilon(1e-12));
  }
  {
    const CliRun r = bfunc_pairs("lj.tadah", {"--type", "2b", "-i", "3"});
    const std::string rep = reported(r);
    INFO("-i 3: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "index 3 is outside 1-2 (the D2_LJ descriptor has 2 functions)"));
  }
}

/* Pins: a two-body descriptor without a grid prints its functions for each
 * element pair of its TYPE2B line, a wildcard standing for each element of
 * ATOM, with the pair weight 1: with ATOM C H, WATOM 2 3 and TYPE2B D2_ZBL
 * -1 -1 -1 -1 * *, --type 2b --rescale exits 0 with three blocks, the pairs
 * C C, C H and H H, each the values of the descriptor of the configuration
 * without WATOM. With TYPE2B D2_LJ * * and no ATOM line it exits 1, naming
 * the missing ATOM line. Before the fix: exit 1 with "Key not found in the
 * Context object: CGRID2B". */
TEST_CASE("Subcommand: analysis bfunc prints a two-body descriptor without a "
          "grid for each element pair",
          "[TadahCLI][analysis][bfunc]") {
  ScratchCwd cwd("bfunc_pairs");
  const std::string keys = "ATOM C H\nINIT2B true\nTYPE2B D2_ZBL -1 -1 -1 -1 * *\n"
                           "RCUT2B 1.5\nRCTYPE2B Cut_Poly\n";
  std::ofstream("weighted.tadah") << keys << "WATOM 2 3\n";
  std::ofstream("unweighted.tadah") << keys;
  const std::vector<double> q = tadah::core::linspace(0.5, 1.5, 11);
  const CliRun r = bfunc_pairs("weighted.tadah", {"--type", "2b", "--rescale"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  const auto rows = bfunc_rows("b.out");
  REQUIRE(rows.size() == 3u);
  const std::vector<std::pair<int, int>> pairs = {{6, 6}, {6, 1}, {1, 1}};
  for (std::size_t p = 0; p < pairs.size(); ++p)
    for (const std::size_t i : kCheckedPoints) {
      INFO("pair " << pairs[p].first << " " << pairs[p].second << ", r = " << q[i]);
      CHECK(rows[p][i].second ==
            Approx(pair_values("unweighted.tadah", pairs[p].first, pairs[p].second, q[i])
                       .value[0])
                .epsilon(1e-12));
    }
  std::ofstream("noatom.tadah") << "INIT2B true\nTYPE2B D2_LJ * *\nRCUT2B 1.5\n"
                                   "RCTYPE2B Cut_Poly\n";
  const CliRun n = bfunc_pairs("noatom.tadah", {"--type", "2b"});
  const std::string rep = reported(n);
  INFO("no ATOM: status " << n.status << "\n" << rep);
  CHECK(n.status == 1);
  CHECK(contains(rep, "add an ATOM line"));
}

/* Pins: a many-body descriptor without a radial basis, which has no grid,
 * is refused as one without a radial basis: TYPEMB DM_EAM 0 Ta Ta (with
 * the small Ta setfl file) and --type mb exits 1 with "Unsupported: DM_EAM
 * (descriptor has no analytic radial basis for bfunc analysis)". Before
 * the fix: exit 1 with "Key not found in the Context object: CGRIDMB" (the
 * grid was read first). */
TEST_CASE("Subcommand: analysis bfunc refuses a many-body descriptor without "
          "a radial basis before reading its grid",
          "[TadahCLI][analysis][bfunc]") {
  ScratchCwd cwd("bfunc_mb_eam");
  { std::ofstream os("eam_small.alloy"); os << small_ta_setfl(); }
  std::ofstream("eam.tadah") << "ATOM Ta\nINIT2B false\nINITMB true\n"
                                "TYPEMB DM_EAM 0 Ta Ta\nRCTYPEMB Cut_Dummy\n"
                                "RCUTMB 4.5\nSETFL eam_small.alloy\n";
  const CliRun r = bfunc_pairs("eam.tadah", {"--type", "mb"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "Unsupported: DM_EAM (descriptor has no analytic radial basis"));
  CHECK_FALSE(contains(rep, "CGRIDMB"));
}

/* Pins: `tadah data print -i`, `tadah analysis descriptor -i` and `tadah data
 * write -i` count a structure without atoms (its blank line straight after
 * the stress lines) as one structure, which they refuse to read:
 *  - on S1, E2 (no atoms), S3: data print -i 3 prints S3 (exit 0); -i 2
 *    exits 1 naming db.tadah, structure 2 and 'E2', with no atom line; -i 4
 *    exits 1 with "index 4 is outside 1-3 (the dataset has 3 structures)";
 *  - on E1, S2: data print -i 2 prints S2 (exit 0);
 *  - on S1, E2, S3: analysis descriptor -i 3 writes S3 alone (exit 0), -i 4
 *    exits 1 with "index 4 is outside 1-3 (the dataset has 3 structures)";
 *    data write -i 3 -o c.cell -f castep, which reads every structure,
 *    exits 1 naming db.tadah, structure 2 and 'E2', and writes no c.cell.
 * Before the fix: the structures were counted up to the first one without
 * atoms, so every index past it was refused with a false count ("index 3 is
 * outside 1-1 (the dataset has 1 structures)" for S1, E2, S3; "index 2 is
 * outside 1-0 (the dataset has 0 structures)" for E1, S2), by all three
 * commands. And before structures without atoms were refused, data print
 * -i 2 printed E2 and data write -i 3 wrote S3 (exit 0). */
TEST_CASE("Subcommand: data print, analysis descriptor and data write -i count a "
          "structure without atoms",
          "[TadahCLI][exit-status][data][index]") {
  ScratchCwd cwd("index_no_atoms");
  {
    std::ofstream os("db.tadah");
    os << weighted_entry("S1", "1 1 1", "2.6 0.3 0.2", "0", "0") << dataset_entry("E2", {})
       << weighted_entry("S3", "1 1 1", "3.0 0.3 0.2", "0", "0");
  }
  {
    std::ofstream os("first.tadah");
    os << dataset_entry("E1", {}) << dataset_entry("S2", {"Na 0 0 0"});
  }
  std::ofstream("pot.tadah") << kPairPotential;
  {
    const CliRun r = print_indices({"3"});
    INFO("data print -i 3: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(printed_labels(r.out) == std::vector<std::string>{"S3"});
  }
  {
    const CliRun r = print_indices({"2"});
    const std::string rep = reported(r);
    INFO("data print -i 2: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "db.tadah"));
    CHECK(contains(rep, "structure 2"));
    CHECK(contains(rep, "'E2'"));
    CHECK(contains(rep, "no atom line"));
  }
  {
    const CliRun r = print_indices({"4"});
    const std::string rep = reported(r);
    INFO("data print -i 4: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah data print: index 4 is outside 1-3 (the dataset has 3 "
                        "structures)"));
  }
  {
    const CliRun r =
        run_tadah({"tadah", "data", "print", "-d", "first.tadah", "-i", "2"});
    INFO("data print -d first.tadah -i 2: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(printed_labels(r.out) == std::vector<std::string>{"S2"});
  }
  {
    const CliRun r = descriptor_indices({"3"});
    INFO("analysis descriptor -i 3: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(descriptor_labels("d.out") == std::vector<std::string>{"S3"});
  }
  {
    const CliRun r = descriptor_indices({"4"});
    const std::string rep = reported(r);
    INFO("analysis descriptor -i 4: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah analysis descriptor: index 4 is outside 1-3 (the dataset has "
                        "3 structures)"));
  }
  {
    const CliRun r = run_tadah({"tadah", "data", "write", "-d", "db.tadah", "-i", "3", "-o",
                                "c.cell", "-f", "castep"});
    const std::string rep = reported(r);
    INFO("data write -i 3: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "db.tadah"));
    CHECK(contains(rep, "structure 2"));
    CHECK(contains(rep, "'E2'"));
    CHECK(contains(rep, "no atom line"));
    CHECK_FALSE(std::filesystem::exists("c.cell"));
  }
}

/* Pins: `tadah data print -i` and `tadah analysis descriptor -i` read only
 * the selected structures: with S1's atom line 'Ta 0 0 0 abc 0 0' (not a
 * number), data print -i 2 prints S2 and analysis descriptor -i 2 writes S2
 * alone (exit 0); data print -i 1 exits 1 naming the file, structure 1 and
 * 'abc'.
 * Before the fix: every structure up to the largest index was read (and
 * kept), so -i 2 exited 1 for S1's 'abc' ("DBFILE db.tadah: structure 1:
 * ... 'abc' is not a finite number") in both commands. */
TEST_CASE("Subcommand: data print and analysis descriptor -i read only the selected "
          "structures",
          "[TadahCLI][exit-status][data][index]") {
  ScratchCwd cwd("index_selected_only");
  {
    std::ofstream os("db.tadah");
    os << "S1\n1 1 1\n-1.0\n5 0 0\n0 5 0\n0 0 5\n0 0 0\n0 0 0\n0 0 0\n"
          "Ta 0 0 0 abc 0 0\nTa 2.6 0.3 0.2 0 0 0\n\n"
       << weighted_entry("S2", "1 1 1", "2.8 0.3 0.2", "0", "0");
  }
  std::ofstream("pot.tadah") << kPairPotential;
  {
    const CliRun r = print_indices({"2"});
    INFO("data print -i 2: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(printed_labels(r.out) == std::vector<std::string>{"S2"});
  }
  {
    const CliRun r = descriptor_indices({"2"});
    INFO("analysis descriptor -i 2: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(descriptor_labels("d.out") == std::vector<std::string>{"S2"});
  }
  {
    const CliRun r = print_indices({"1"});
    const std::string rep = reported(r);
    INFO("data print -i 1: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "DBFILE db.tadah: structure 1: "));
    CHECK(contains(rep, "'abc'"));
    CHECK(printed_labels(r.out).empty());
  }
}

/* ---- [retrain]: a potential used as the training configuration -------- */

namespace {

/* Three Ta dimers with reference forces (FORCE true: 21 rows for the 4
 * weights of D2_BP 4). */
std::string retrain_dataset() {
  return weighted_entry("R1", "1 1 1", "2.60 0.40 0.30", "0.12", "0") +
         weighted_entry("R2", "1 1 1", "3.10 0.20 0.50", "-0.07", "0") +
         weighted_entry("R3", "1 1 1", "3.70 0.10 0.20", "0.03", "0");
}

/* The D2_BP pair configuration of the [retrain] cases with FORCE true,
 * the model `model` and the fit lines `fit`, training on db.tadah. */
std::string retrain_config(const std::string& model, const std::string& fit) {
  return "DBFILE db.tadah\nATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
         "TYPE2B D2_BP 4 4 Ta Ta\nCGRID2B 2.5 3.0 3.5 4.0\n"
         "SGRID2B 0.5 0.5 0.5 0.5\nRCTYPE2B Cut_PT\nRCUT2B 4.5\n"
         "FORCE true\nSTRESS false\nBIAS false\nNORM false\nVERBOSE 0\n"
         "MODEL " + model + "\n" + fit;
}

/* The lines of the model of retrain_config(@p model, ...): the
 * configuration that the writer writes of it holds them above its FITMODE
 * block, then the lines of the fit that the block does not hold (SBASIS,
 * MPARAMS). */
std::string retrain_model(const std::string& model) {
  return "ATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
         "TYPE2B D2_BP 4 4 Ta Ta\nCGRID2B 2.5 3.0 3.5 4.0\n"
         "SGRID2B 0.5 0.5 0.5 0.5\nRCTYPE2B Cut_PT\nRCUT2B 4.5\n"
         "BIAS false\nNORM false\nMODEL " + model + "\n";
}

/* The configuration that the writer writes of retrain_config("M_BLR
 * BF_Linear", "LAMBDA 0.1\nOALGO 4\n") with DBFILE @p db, as
 * dataset_keys_config(@p db, ...) gives it (the config.tadah of
 * write_nfp_potential_fixture() with db.tadah): its model, then @p model
 * (lines of the model below it: LSCALE) and its FITMODE block, of VERBOSE
 * 0 and @p run (ESHIFT_DBATOM), the DATA block of DBFILE @p db and
 * @p data (EFILTER, FFILTER, ZERO_COM_FORCE), FORCE true, STRESS false,
 * LAMBDA 0.1 and OALGO 4, ALGO CHOLESKY. */
std::string pair_plain_fit(const std::string& db,
                           const std::string& model = "",
                           const std::string& run = "",
                           const std::string& data = "") {
  return retrain_model("M_BLR BF_Linear") + model +
         "\n"
         "FITMODE\n"
         "    VERBOSE 0\n" +
         run + "    DATA\n        DBFILE " + db + "\n" + data +
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE true\n"
         "            STRESS false\n"
         "            LAMBDA 0.1\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO CHOLESKY\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* The configuration that the writer writes of retrain_config(@p model,
 * "LAMBDA <lambda>\nOALGO <n>\n") with the DBFILE lines @p data, as they
 * stand in its DATA block: its model, then its FITMODE block of VERBOSE 0,
 * @p data, FORCE true, STRESS false, LAMBDA @p lambda and the ALGO @p algo
 * of the OALGO (1: SVD, 3: SVD_EVIDENCE, 4: CHOLESKY). */
std::string retrain_plain_fit(const std::string& model,
                              const std::string& lambda,
                              const std::string& algo,
                              const std::string& data =
                                  "        DBFILE db.tadah\n") {
  return retrain_model(model) +
         "\n"
         "FITMODE\n"
         "    VERBOSE 0\n"
         "    DATA\n" +
         data +
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE true\n"
         "            STRESS false\n"
         "            LAMBDA " + lambda + "\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO " + algo + "\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* Column `col` (0-based) of every line after the header of a `tadah
 * predict` output file with numbers in it (energy.pred, forces.pred, ...). */
std::vector<double> column_values(const std::string& file, std::size_t col) {
  std::ifstream in(file);
  std::vector<double> out;
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    std::vector<std::string> tok;
    for (std::string t; ls >> t;) tok.push_back(t);
    if (tok.size() > col) out.push_back(std::stod(tok[col]));
  }
  return out;
}

/* `text` with the line of `key` replaced by `line`. */
std::string replace_key_line(const std::string& text, const std::string& key,
                             const std::string& line) {
  std::istringstream in(text);
  std::ostringstream out;
  for (std::string l; std::getline(in, l);) {
    std::istringstream ls(l);
    std::string k;
    ls >> k;
    out << (k == key ? line : l) << "\n";
  }
  return out.str();
}

}  // namespace

/* Pins: `tadah train -c` of a configuration that includes pot1.tadah with
 * CONFIG and holds the FITMODE block of the data and of the fit of
 * pot1.tadah (the documented route), pot1.tadah the potential of an OALGO
 * 3 fit (ALGO SVD_EVIDENCE, LAMBDA 1e-3), writes a potential with the
 * WEIGHTS of pot1.tadah (the same tokens: the same data and fit) and no
 * WCOV, WNOISE or SIGMA, and so does a third train from that potential;
 * `tadah predict` with it exits 0 and predicts the 3 energies.
 * Before the fix: the potentials had WCOV and WNOISE (this case, then named
 * "Subcommand: train -c with an OALGO 3 potential writes the covariance of
 * its own fit", compared them, and ran `tadah predict --error`). Before
 * the fix of a reused trainer: the retrain wrote 34 SIGMA values (each fit
 * appended its SIGMA to the one of the configuration).
 * Before the potential-content fix: the M_BLR potential kept its DBFILE
 * line, so with the DBFILE line added the configuration listed db.tadah
 * twice. */
TEST_CASE("Subcommand: train -c with an OALGO 3 potential writes the "
          "weights of its own fit",
          "[TadahCLI][train][retrain][sigma]") {
  ScratchCwd cwd("retrain_sigma");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train",
                  retrain_plain_fit("M_BLR BF_Linear", "1e-3", "SVD_EVIDENCE"));
  const CliRun t1 = run_tadah({"tadah", "train", "-c", "config.train", "-o", "pot1.tadah"});
  INFO("train: status " << t1.status << "\n" << reported(t1));
  REQUIRE(t1.status == 0);
  const auto w1 = line_tokens(slurp("pot1.tadah"), "WEIGHTS");
  REQUIRE(w1.size() == 1 + 4);
  std::string from = "pot1.tadah";
  for (const char* to : {"pot2.tadah", "pot3.tadah"}) {
    INFO("train -c from.train (CONFIG " << from << ") -o " << to);
    write_retrain("from.train",
                  "CONFIG " + from + "\n" +
                      data_block("db.tadah",
                                 objective_lines("            FORCE true\n"
                                                 "            LAMBDA 0.001\n") +
                                     "        SOLVER\n"
                                     "            LIB TADAH\n"
                                     "            ALGO SVD_EVIDENCE\n"
                                     "        ENDSOLVER\n"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "from.train", "-o",
                                to});
    INFO("status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const std::string pot = slurp(to);
    CHECK(line_tokens(pot, "WEIGHTS") == w1);
    for (const char* key : {"WCOV", "WNOISE", "SIGMA"}) {
      INFO(key);
      CHECK(line_tokens(pot, key).empty());
    }
    from = to;
  }
  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot3.tadah", "-d", "db.tadah"});
  INFO("predict: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(predicted_values("energy.pred").size() == 3u);
}

/* Pins: `tadah train -c potk.train`, a configuration that includes potk.tadah,
 * the potential of an M_KRR Kern_Linear fit, with CONFIG and holds the
 * FITMODE block of the data and of its fit, exits 0 and writes the weights
 * of the same fit (the tokens of potk.tadah's WEIGHTS line).
 * Before the fix: exit 1, "This object is already trained!" (the WEIGHTS of
 * the potential marked the M_KRR model trained). */
TEST_CASE("Subcommand: train -c with an M_KRR potential trains it",
          "[TadahCLI][train][retrain]") {
  ScratchCwd cwd("retrain_krr");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train",
                  retrain_plain_fit("M_KRR Kern_Linear", "1e-3", "SVD"));
  const CliRun t1 = run_tadah({"tadah", "train", "-c", "config.train", "-o", "potk.tadah"});
  INFO("train: status " << t1.status << "\n" << reported(t1));
  REQUIRE(t1.status == 0);
  const auto w1 = line_tokens(slurp("potk.tadah"), "WEIGHTS");
  REQUIRE(w1.size() == 1 + 4);
  write_retrain("potk.train",
                "CONFIG potk.tadah\n" +
                    data_block("db.tadah",
                               objective_lines("            FORCE true\n"
                                               "            LAMBDA 0.001\n")));
  const CliRun t2 = run_tadah({"tadah", "train", "-c", "potk.train", "-o",
                               "potk2.tadah"});
  INFO("retrain: status " << t2.status << "\n" << reported(t2));
  REQUIRE(t2.status == 0);
  CHECK(line_tokens(slurp("potk2.tadah"), "WEIGHTS") == w1);
}

/* ---- [potential-content]: a potential records no training data -------- */

namespace {

/* The keys of a potential: the first token of every line that has one and
 * is no comment. */
std::set<std::string> pot_keys(const std::string& text) {
  std::set<std::string> keys;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    std::istringstream ls(line);
    std::string k;
    if ((ls >> k) && k[0] != '#') keys.insert(k);
  }
  return keys;
}

/* The numbers after `key` on its line in `text`. */
std::vector<double> key_numbers(const std::string& text,
                                const std::string& key) {
  std::vector<double> v;
  const std::vector<std::string> tok = line_tokens(text, key);
  for (std::size_t i = 1; i < tok.size(); ++i) v.push_back(std::stod(tok[i]));
  return v;
}

/* The three Ta dimers of retrain_dataset() with the energies -1.3, -0.9 and
 * -0.4 eV (-0.65, -0.45 and -0.2 eV/atom). */
std::string distinct_energy_dataset() {
  std::string db = retrain_dataset();
  std::size_t at = 0;
  for (const char* e : {"-1.3", "-0.9", "-0.4"}) {
    at = db.find("\n-1.0\n", at);
    db.replace(at + 1, 4, e);
    at += 1;
  }
  return db;
}

}  // namespace

/* Pins: `tadah train` of one configuration (the three Ta dimers of the
 * [retrain] cases, FIT LAMBDA in STAGE1, which is LAMBDA -1 with OALGO 3:
 * the evidence approximation)
 * with MODEL M_BLR BF_Linear and with M_KRR Kern_Linear writes potentials
 * of the same keys: neither has a DBFILE line, nor a LAMBDA, ALPHA or BETA
 * line (settings of the fit); both have the coefficients of the same fit
 * (equal to 1e-10 relative), and the lambda that the evidence
 * approximation found, which their balance tables give, is the same and
 * not that of the starting guesses ALPHA 1 and BETA 1.
 * Before the fix: the M_BLR potential had the DBFILE, ALPHA and BETA lines
 * (ALPHA 2.719, BETA 72.11), the M_KRR one none of the three.
 * Reversed on purpose when the key lines became the keys of the
 * architecture alone: the case was named "... potentials: no DBFILE, the
 * ALPHA and BETA of the fit", and held the lines LAMBDA -1 and ALPHA and
 * BETA, the values found, equal to 1e-10 relative. */
TEST_CASE("Subcommand: train writes the same keys into M_BLR and M_KRR "
          "potentials: no DBFILE, and no ALPHA, BETA or LAMBDA of the fit",
          "[TadahCLI][train][retrain][potential-content]") {
  ScratchCwd cwd("pot_content_keys");
  std::ofstream("db.tadah") << retrain_dataset();
  std::string pot[2];
  const char* models[2] = {"M_BLR BF_Linear", "M_KRR Kern_Linear"};
  for (int m = 0; m < 2; ++m) {
    // LAMBDA -1 with OALGO 3: FIT LAMBDA in STAGE1.
    write_plain_fit("config.train", retrain_model(models[m]) +
                                        "\n"
                                        "FITMODE\n"
                                        "    VERBOSE 0\n"
                                        "    DATA\n"
                                        "        DBFILE db.tadah\n"
                                        "    ENDDATA\n"
                                        "    STAGE1\n"
                                        "        FIT LAMBDA\n"
                                        "        OBJECTIVE\n"
                                        "            FORCE true\n"
                                        "            STRESS false\n"
                                        "        ENDOBJECTIVE\n"
                                        "    ENDSTAGE1\n"
                                        "ENDFITMODE\n");
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah"});
    INFO(models[m] << ": status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    pot[m] = slurp("pot.tadah");
  }
  INFO("M_BLR potential:\n" << pot[0] << "\nM_KRR potential:\n" << pot[1]);
  CHECK(pot_keys(pot[0]) == pot_keys(pot[1]));
  for (const std::string& p : pot)
    for (const char* key : {"DBFILE", "LAMBDA", "ALPHA", "BETA"}) {
      INFO(key);
      CHECK(line_tokens(p, key).empty());
    }
  const std::vector<double> b = key_numbers(pot[0], "WEIGHTS");
  const std::vector<double> k = key_numbers(pot[1], "WEIGHTS");
  REQUIRE_FALSE(b.empty());
  REQUIRE(k.size() == b.size());
  for (std::size_t i = 0; i < b.size(); ++i)
    CHECK(k[i] == Approx(b[i]).epsilon(1e-10));
  // The lambda found: "Fit balance: FIT LAMBDA (evidence approximation:
  // <lambda>); ...", the line of the configuration (it gave LAMBDA -1,
  // which the configuration refuses, before that fix).
  const auto found = [](const std::string& p) {
    const std::string at = "Fit balance: FIT LAMBDA (evidence approximation: ";
    const std::size_t i = p.find(at);
    REQUIRE(i != std::string::npos);
    return std::stod(p.substr(i + at.size()));
  };
  CHECK(found(pot[0]) == Approx(found(pot[1])).epsilon(1e-5));
  CHECK(found(pot[0]) != 1.0);
}

/* Pins: the potential of the three Ta dimers (LAMBDA 0.1, OALGO 1),
 * pot1.tadah, has no DBFILE line, and `tadah train -c pot1.train`, a
 * configuration that includes it with CONFIG and holds the FITMODE block of
 * the DBFILE line of the retrain and of the fit of the potential, writes the
 * WEIGHTS of the first fit (1e-12 relative: the same data, the same fit),
 * for MODEL M_BLR BF_Linear and M_KRR Kern_Linear alike.
 * Before the fix: the M_BLR potential kept its DBFILE line, so its
 * configuration listed db.tadah twice and every structure was fitted twice
 * (LAMBDA at half strength): the first weight was -0.2095 for -0.1884; the
 * M_KRR case passed (a pin). */
TEST_CASE("Subcommand: train -c retrains an M_BLR or M_KRR potential with "
          "the DBFILE line added as it was trained",
          "[TadahCLI][train][retrain][potential-content]") {
  ScratchCwd cwd("pot_content_retrain");
  std::ofstream("db.tadah") << retrain_dataset();
  for (const char* model : {"M_BLR BF_Linear", "M_KRR Kern_Linear"})
    DYNAMIC_SECTION(model) {
      write_plain_fit("config.train", retrain_plain_fit(model, "0.1", "SVD"));
      const CliRun t1 = run_tadah({"tadah", "train", "-c", "config.train",
                                   "-o", "pot1.tadah"});
      INFO("train: status " << t1.status << "\n" << reported(t1));
      REQUIRE(t1.status == 0);
      const std::string pot1 = slurp("pot1.tadah");
      CHECK(line_tokens(pot1, "DBFILE").empty());
      write_retrain(
          "pot1.train",
          "CONFIG pot1.tadah\n" +
              data_block("db.tadah",
                         objective_lines("            FORCE true\n"
                                         "            LAMBDA 0.1\n")));
      const CliRun t2 = run_tadah({"tadah", "train", "-c", "pot1.train", "-o",
                                   "pot2.tadah"});
      INFO("retrain: status " << t2.status << "\n" << reported(t2));
      REQUIRE(t2.status == 0);
      const std::vector<double> w1 = key_numbers(pot1, "WEIGHTS");
      const std::vector<double> w2 = key_numbers(slurp("pot2.tadah"), "WEIGHTS");
      REQUIRE(w1.size() == 4u);
      REQUIRE(w2.size() == w1.size());
      for (std::size_t i = 0; i < w1.size(); ++i) {
        INFO("weight " << i + 1);
        CHECK(w2[i] == Approx(w1[i]).epsilon(1e-12));
      }
    }
}

/* Pins: `tadah train` refuses a DBFILE that lists one dataset twice, exit 1
 * without a potential, naming both entries: the same path on two lines of
 * the DATA block ("DBFILE db.tadah" twice: "entry 1 (db.tadah) and entry 2
 * (db.tadah)"), two spellings of it on one line ("DBFILE db.tadah
 * ./db.tadah": "entry 2 (./db.tadah)"), and an M_BLR potential written
 * before the potential-content fix (its own "DBFILE db.tadah" line, no
 * format line) with the DBFILE line of the retrain added (the message says
 * that such a potential records its DBFILE); a configuration of two
 * different files trains (exit 0). The retrain from the M_BLR potential
 * keeps the form without a FITMODE block, a copy of the potential with a
 * DBFILE line: tadah train refuses it, and the configuration it prints
 * includes the file that tadah upgrade writes of it, which the message
 * names; once tadah upgrade has written it, the printed configuration is
 * refused for the dataset listed twice. A copy of a potential with the
 * format line and a DBFILE line is refused at that line.
 * Before the fix: each trained (exit 0), fitting every structure of
 * db.tadah twice; the two files passed as well (a pin). Before every
 * reader refused a potential without the format line: the printed
 * configuration included the copy itself. */
TEST_CASE("Subcommand: train refuses a DBFILE that lists one dataset twice",
          "[TadahCLI][train][retrain][potential-content]") {
  ScratchCwd cwd("pot_content_twice");
  std::ofstream("db.tadah") << retrain_dataset();
  std::ofstream("db2.tadah") << distinct_energy_dataset();
  // The configuration that the writer writes of retrain_config("M_BLR
  // BF_Linear", "LAMBDA 0.1\nOALGO 1\n") with the DBFILE lines @p data,
  // which its DATA block holds as they stand.
  const auto fit = [](const std::string& data) {
    return retrain_plain_fit("M_BLR BF_Linear", "0.1", "SVD", data);
  };
  {
    write_plain_fit("old.train", fit("        DBFILE db.tadah\n"));
    const CliRun r = run_tadah({"tadah", "train", "-c", "old.train", "-o",
                                "old.tadah"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  // An M_BLR potential as written before the fix: with its DBFILE line,
  // and without the format line.
  const std::string legacy =
      as_training_config(earlier_form(slurp("old.tadah")), "db.tadah");
  const struct {
    const char* name;
    std::string config;
    std::vector<std::string> named;
  } cases[] = {
      {"two lines",
       fit("        DBFILE db.tadah\n"
           "        DBFILE db.tadah\n"),
       {"entry 1 (db.tadah) and entry 2 (db.tadah)"}},
      {"two spellings", fit("        DBFILE db.tadah ./db.tadah\n"),
       {"entry 1 (db.tadah) and entry 2 (./db.tadah)"}},
  };
  for (const auto& c : cases) DYNAMIC_SECTION(c.name) {
    std::filesystem::remove("pot.tadah");
    write_plain_fit("twice.train", c.config);
    const CliRun r = run_tadah({"tadah", "train", "-c", "twice.train", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "DBFILE lists one dataset twice"));
    for (const std::string& what : c.named) CHECK(contains(rep, what));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
  SECTION("a legacy M_BLR potential plus the DBFILE of the retrain") {
    // The copy of the potential, which tadah train refuses: the
    // configuration that it prints of it includes the upgraded potential.
    std::ofstream("twice.train") << legacy << "DBFILE db.tadah\n";
    const CliRun refused = run_tadah({"tadah", "train", "-c", "twice.train",
                                      "-o", "pot.tadah"});
    INFO("refusal: status " << refused.status << "\n" << reported(refused));
    REQUIRE(refused.status == 1);
    CHECK(contains(reported(refused),
                   "The printed configuration includes twice.upgraded.train "
                   "in place of twice.train, a potential without the "
                   "POTENTIAL_FORMAT line, which tadah upgrade -p "
                   "twice.train -o twice.upgraded.train writes first"));
    REQUIRE(contains(refused.out, "CONFIG twice.upgraded.train\n"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "twice.train",
                                "-o", "twice.upgraded.train"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
    write_plain_fit("twice.train.fit", refused.out);
    const CliRun r = run_tadah({"tadah", "train", "-c", "twice.train.fit",
                                "-o", "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "DBFILE lists one dataset twice"));
    CHECK(contains(rep, "entry 1 (db.tadah) and entry 2 (db.tadah)"));
    CHECK(contains(rep, "M_BLR potential"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
  SECTION("a copy of a potential with the format line and a DBFILE line") {
    const std::string copy = as_training_config(slurp("old.tadah"),
                                                "db.tadah");
    std::ofstream("twice.train") << copy << "DBFILE db.tadah\n";
    const CliRun r = run_tadah({"tadah", "train", "-c", "twice.train", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key DBFILE on line " +
                            std::to_string(lines_in(copy)) +
                            " of twice.train is not accepted here: DBFILE "
                            "is a setting of a fit, and a potential with "
                            "the line POTENTIAL_FORMAT 1 holds the keys of "
                            "its model alone"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
  SECTION("two datasets") {
    write_plain_fit("two.train", fit("        DBFILE db.tadah db2.tadah\n"));
    const CliRun r = run_tadah({"tadah", "train", "-c", "two.train", "-o",
                                "pot.tadah"});
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("pot.tadah"));
  }
}

/* Pins: `tadah train` with MODEL M_KRR Kern_Linear 2 on three Ta dimers of
 * energies -1.3, -0.9 and -0.4 eV (D2_BP 4, BIAS false: DSIZE 4; LAMBDA 0;
 * FORCE false: implementation 2 fits energies only and refuses FORCE true)
 * writes 4 WEIGHTS, the descriptor weights of its basis vectors, and no
 * BASIS, with SBASIS 3 and 4 (e0 and 2 or 3 drawn dimers); `tadah predict`
 * with the potential exits 0, and with SBASIS 4 (every dimer drawn) it
 * predicts each dimer's energy per atom, -0.65, -0.45 and -0.2 eV, to 1e-9
 * (the solve fits them exactly at LAMBDA 0).
 * Before the fix: the potential's WEIGHTS were the SBASIS coefficients of
 * the basis vectors: 3 with SBASIS 3, which `tadah predict` refused (exit
 * 1, "has 3 WEIGHTS, but Kern_Linear needs 4 weights"), and 4 with SBASIS
 * 4, which it took for the descriptor weights (-2.14, -2.50 and -2.30
 * eV/atom). */
TEST_CASE("Subcommand: train with M_KRR Kern_Linear 2 writes descriptor "
          "weights that predict the fitted energies",
          "[TadahCLI][train][predict][krr][potential-content]") {
  ScratchCwd cwd("pot_content_krr2");
  std::ofstream("db.tadah") << distinct_energy_dataset();
  for (const char* sbasis : {"3", "4"}) DYNAMIC_SECTION("SBASIS " << sbasis) {
    // MODEL M_KRR Kern_Linear 2: FORM KERNEL, which reads no OALGO.
    write_plain_fit("config.train",
                    retrain_model("M_KRR Kern_Linear") + "SBASIS " + sbasis +
                        "\n"
                        "\n"
                        "FITMODE\n"
                        "    VERBOSE 0\n"
                        "    DATA\n"
                        "        DBFILE db.tadah\n"
                        "    ENDDATA\n"
                        "    STAGE1\n"
                        "        OBJECTIVE\n"
                        "            FORCE false\n"
                        "            STRESS false\n"
                        "            FORM KERNEL\n"
                        "            LAMBDA 0\n"
                        "        ENDOBJECTIVE\n"
                        "    ENDSTAGE1\n"
                        "ENDFITMODE\n");
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const std::string pot = slurp("pot.tadah");
    CHECK(key_numbers(pot, "WEIGHTS").size() == 4u);
    CHECK(line_tokens(pot, "BASIS").empty());
    std::filesystem::remove("energy.pred");
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                                "db.tadah"});
    INFO("predict: status " << p.status << "\n" << reported(p));
    CHECK(p.status == 0);
    if (std::string(sbasis) == "4") {
      const std::vector<double> e = predicted_values("energy.pred");
      REQUIRE(e.size() == 3u);
      const double want[3] = {-0.65, -0.45, -0.2};
      for (int s = 0; s < 3; ++s) {
        INFO("dimer " << s + 1);
        CHECK(e[s] == Approx(want[s]).epsilon(1e-9));
      }
    }
  }
}

/* Pins: `tadah train` refuses the SBASIS of a fit that draws basis vectors
 * before it reads the training data, exit 1 without a potential, with the
 * whole refusal that starts with the MODEL line as the configuration writes
 * it, and FORM KERNEL for the kernel fit: MODEL M_KRR Kern_Linear with FORM
 * KERNEL in the configuration's FITMODE block, with SBASIS 1 ("MODEL M_KRR
 * Kern_Linear with FORM KERNEL: SBASIS 1: the fit needs at least 2 basis
 * vectors ..."), also with a DBFILE that does not exist (the SBASIS refusal,
 * not the file's), and without SBASIS ("MODEL M_KRR Kern_Linear with FORM
 * KERNEL needs SBASIS, ..."); MODEL M_KRR Kern_RBF, without SBASIS ("MODEL
 * M_KRR Kern_RBF needs SBASIS, ...") and with SBASIS 1 ("MODEL M_KRR
 * Kern_RBF: SBASIS 1: ..."). No report has the word "non-linear", or a
 * number after the kernel ("Kern_Linear 2", "Kern_RBF 1").
 * Before the fix: SBASIS 1 was refused by the fit, after the data was read,
 * as "a non-linear M_KRR model" (with the missing DBFILE: the file's error);
 * without SBASIS: "Key not found in the Context object: SBASIS", for both
 * kernels. Before the fix of the name: each refusal named the model by the
 * third value of MODEL, "M_KRR Kern_Linear 2" and "M_KRR Kern_RBF 1", a
 * MODEL line that a configuration refuses. */
TEST_CASE("Subcommand: train refuses the SBASIS of a basis-drawing M_KRR "
          "fit before it reads the data",
          "[TadahCLI][train][krr][potential-content]") {
  ScratchCwd cwd("krr_sbasis_refused");
  std::ofstream("db.tadah") << distinct_energy_dataset();
  // The FITMODE block of the fit lines of retrain_config() (FORCE true),
  // LAMBDA 0 and OALGO 1, on DBFILE db: MODEL M_KRR <kernel> 2 (kernel) is
  // FORM KERNEL, which reads no OALGO; OALGO 1 is ALGO SVD.
  auto block = [](const std::string& db, bool kernel) {
    return "\n"
           "FITMODE\n"
           "    VERBOSE 0\n"
           "    DATA\n"
           "        DBFILE " + db + "\n"
           "    ENDDATA\n"
           "    STAGE1\n"
           "        OBJECTIVE\n"
           "            FORCE true\n"
           "            STRESS false\n" +
           std::string(kernel ? "            FORM KERNEL\n" : "") +
           "            LAMBDA 0\n"
           "        ENDOBJECTIVE\n" +
           (kernel ? ""
                   : "        SOLVER\n"
                     "            LIB TADAH\n"
                     "            ALGO SVD\n"
                     "        ENDSOLVER\n") +
           "    ENDSTAGE1\n"
           "ENDFITMODE\n";
  };
  // The refusals of a missing SBASIS and of SBASIS 1, after the name of the
  // fit: the basis vectors are drawn from the training AEDs (Kern_RBF) or
  // the training structures (FORM KERNEL).
  auto missing = [](const std::string& fit, const std::string& from) {
    return fit + " needs SBASIS, the number of basis vectors training draws "
           "(column 0 is the bias vector e0, the others are drawn from the "
           "training " + from + ").";
  };
  auto too_small = [](const std::string& fit, const std::string& from) {
    return fit + ": SBASIS 1: the fit needs at least 2 basis vectors (column "
           "0 is the bias vector e0, the others are drawn from the training " +
           from + "); SBASIS 2 or more gives them.";
  };
  const std::string linear = "MODEL M_KRR Kern_Linear with FORM KERNEL";
  const std::string rbf = "MODEL M_KRR Kern_RBF";
  const struct {
    const char* name;
    std::string config;
    std::string refusal;
  } cases[] = {
      {"Kern_Linear with FORM KERNEL, SBASIS 1",
       retrain_model("M_KRR Kern_Linear") + "SBASIS 1\n" +
           block("db.tadah", true),
       too_small(linear, "structures")},
      {"Kern_Linear with FORM KERNEL, SBASIS 1, no such DBFILE",
       retrain_model("M_KRR Kern_Linear") + "SBASIS 1\n" +
           block("no_such.tadah", true),
       too_small(linear, "structures")},
      {"Kern_Linear with FORM KERNEL, no SBASIS",
       retrain_model("M_KRR Kern_Linear") + block("db.tadah", true),
       missing(linear, "structures")},
      {"Kern_RBF, no SBASIS",
       retrain_model("M_KRR Kern_RBF") + "MPARAMS 1.0\n" +
           block("db.tadah", false),
       missing(rbf, "AEDs")},
      {"Kern_RBF, SBASIS 1",
       retrain_model("M_KRR Kern_RBF") + "MPARAMS 1.0\nSBASIS 1\n" +
           block("db.tadah", false),
       too_small(rbf, "AEDs")},
  };
  for (const auto& c : cases) DYNAMIC_SECTION(c.name) {
    write_plain_fit("config.train", c.config);
    std::filesystem::remove("pot.tadah");
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, c.refusal));
    CHECK_FALSE(contains(rep, "Kern_Linear 2"));
    CHECK_FALSE(contains(rep, "Kern_RBF 1"));
    CHECK_FALSE(contains(rep, "non-linear"));
    CHECK_FALSE(contains(rep, "Key not found"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

/* Pins: with BIAS true and no ATOM line, `tadah train` takes ATOM from the
 * datasets (the eight Nb-Ta cells of the [bias] cases: Nb Ta, two intercept
 * vectors) and checks the SBASIS of M_KRR Kern_Linear 2 (FORM KERNEL in
 * the configuration's FITMODE block) against them before the fit: SBASIS
 * 2 is refused, exit 1 without a potential, naming "MODEL M_KRR
 * Kern_Linear with FORM KERNEL: SBASIS 2", "at least 3 basis vectors" and
 * "the 2 intercept vectors", without the word "non-linear" or the third
 * value of MODEL ("Kern_Linear 2"); SBASIS 3 trains (exit 0, 5 WEIGHTS:
 * DSIZE, 2 intercepts and the 3 D2_BP weights).
 * Before the fix: SBASIS 2 was refused by the fit's basis draw, without the
 * model, as "SBASIS 2: a non-linear M_KRR model needs at least 3 basis
 * vectors"; SBASIS 3 trained as well (a pin). Before the fix of the name:
 * the refusal started "M_KRR Kern_Linear 2: SBASIS 2". */
TEST_CASE("Subcommand: train refuses the SBASIS of M_KRR Kern_Linear 2 "
          "against the species of the datasets with BIAS true and no ATOM",
          "[TadahCLI][train][krr][bias][potential-content]") {
  ScratchCwd cwd("krr2_sbasis_no_atom");
  std::ofstream("db.tadah") << nbta_dataset(false);
  // MODEL M_KRR Kern_Linear 2: FORM KERNEL in the block.
  const std::string keys =
      with_line(with_line(kNbTaModel, "ATOM", ""), "MODEL",
                "MODEL M_KRR Kern_Linear");
  const std::string block = nbta_block("db.tadah", "", "", true);
  {
    write_plain_fit("config", keys + "SBASIS 2\n" + block);
    const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string rep = reported(r);
    INFO("SBASIS 2: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep,
                   "MODEL M_KRR Kern_Linear with FORM KERNEL: SBASIS 2"));
    CHECK(contains(rep, "at least 3 basis vectors"));
    CHECK(contains(rep, "the 2 intercept vectors"));
    CHECK_FALSE(contains(rep, "Kern_Linear 2"));
    CHECK_FALSE(contains(rep, "non-linear"));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
  write_plain_fit("config", keys + "SBASIS 3\n" + block);
  const CliRun r = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("SBASIS 3: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(line_tokens(slurp("pot.tadah"), "WEIGHTS").size() == 6u);  // key + 5
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: two runs of `tadah train` of a nested fit in one process
 * (run_tadah runs tadah in
 * this process; one evaluation each, at the CONFIG seed of FIT CGRID2B
 * (1) in STAGE2; PC_ERMSE and PC_FRMSE), A (configA.train) with LAMBDA 1e-4
 * and FSIGMA 1, then B (configB.train) with
 * LAMBDA 0.1 and FSIGMA 0.1: both exit 0, and the pot_nfp.tadah the second
 * run writes is B's: LAMBDA 0.1, FSIGMA 0.1 in its training record (no key
 * line holds them: reversed on purpose, they were key lines), and the
 * weights of `tadah
 * train -c` with B's plain-fit configuration, configB.tadah, its FITMODE
 * block of LAMBDA 0.1 and FSIGMA 0.1 (1e-10 relative: the same fit at the
 * seed).
 * Before the fix: the second run evaluated the first run's model (the
 * thread's trainer of A, with only CGRID2B rewritten): best_pot.tadah had
 * LAMBDA 1e-4, A's error scale (FSIGMA 1) and A's weights. (The two runs
 * were two sections of one input of one tadah command.) */
TEST_CASE("Subcommand: a second hpo run in the process evaluates its own "
          "configuration",
          "[TadahCLI][solvers][retrain]") {
  ScratchCwd cwd("two_nfp_tasks");
  std::ofstream("db.tadah") << retrain_dataset();
  /* The validation data of both nests: a copy of the training data under a
   * name of its own, as a nest reads each file in one role. */
  std::ofstream("val.tadah") << retrain_dataset();
  write_plain_fit("configB.tadah", retrain_model("M_BLR BF_Linear") +
                                       "\n"
                                       "FITMODE\n"
                                       "    VERBOSE 0\n"
                                       "    DATA\n"
                                       "        DBFILE db.tadah\n"
                                       "    ENDDATA\n"
                                       "    STAGE1\n"
                                       "        OBJECTIVE\n"
                                       "            FORCE true\n"
                                       "            STRESS false\n"
                                       "            LAMBDA 0.1\n"
                                       "            FSIGMA 0.1\n"
                                       "        ENDOBJECTIVE\n"
                                       "        SOLVER\n"
                                       "            LIB TADAH\n"
                                       "            ALGO CHOLESKY\n"
                                       "        ENDSOLVER\n"
                                       "    ENDSTAGE1\n"
                                       "ENDFITMODE\n");
  {
    std::ofstream os("configA.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 1e-4\n"
          "            FSIGMA 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  {
    std::ofstream os("configB.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 0.1\n"
          "            FSIGMA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "            PC_FRMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  for (const char* config : {"configA.train", "configB.train"}) {
    const CliRun r = run_tadah({"tadah", "train", "-c", config});
    INFO(config << ": status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
  const std::string best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << best);
  // The settings of the fit stand in the training record, no key line.
  CHECK(line_tokens(best, "LAMBDA").empty());
  CHECK(line_tokens(best, "FSIGMA").empty());
  const auto lambda = record_key("pot_nfp.tadah", "LAMBDA");
  const auto fsigma = record_key("pot_nfp.tadah", "FSIGMA");
  REQUIRE(lambda.size() == 1);
  REQUIRE(fsigma.size() >= 1);
  CHECK(std::strtod(lambda[0].c_str(), nullptr) == 0.1);
  CHECK(std::strtod(fsigma[0].c_str(), nullptr) == 0.1);

  const CliRun t = run_tadah({"tadah", "train", "-c", "configB.tadah", "-o", "potB.tadah"});
  INFO("train B: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const auto wb = line_tokens(slurp("potB.tadah"), "WEIGHTS");
  const auto wh = line_tokens(best, "WEIGHTS");
  REQUIRE(wb.size() == 1 + 4);
  REQUIRE(wh.size() == wb.size());
  for (std::size_t i = 1; i < wb.size(); ++i) {
    const double b = std::strtod(wb[i].c_str(), nullptr);
    const double h = std::strtod(wh[i].c_str(), nullptr);
    INFO("weight " << i << ": hpo " << wh[i] << ", train " << wb[i]);
    CHECK(h == Approx(b).epsilon(1e-10));
  }
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- [uncertainty]: the uncertainty output of SIGMA is removed ----
 *
 * The errors of Tadah! 1.0.0 to 1.5.0 were not standard deviations:
 * tadah predict --error and tadah
 * properties pairwise --error are retired options, tadah train
 * --uncertainty the option of the retired key UNCERTAINTY, and ERROR (the
 * key of --error) and WCOV and WNOISE, which a development build of
 * Tadah! 2.0.0 wrote for an OALGO 3 fit, retired keys. The predictions and
 * the fit are unaffected. */

namespace {

const std::string kRemoved =
    "The errors computed from SIGMA were not standard deviations.";

/* Two Ta dimers in 5 A cells (the [weight0] entries). */
std::string two_dimers() {
  return weighted_entry("S1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001") +
         weighted_entry("S2", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
}

}  // namespace

/* Pins: `tadah predict --error` and `tadah properties pairwise --error`
 * exit 1 before writing anything, with the reason: "--error of tadah
 * predict is retired: tadah predict --error wrote an error computed from
 * SIGMA beside every predicted value (some of the errors negative).
 * The errors computed from SIGMA were not standard deviations. Replaced
 * by: nothing. Deleting the option converts it: ...", and
 * likewise for tadah properties pairwise; without --error both exit 0.
 * Before the fix: both exited 0 and wrote errors (energy.pred with a
 * fourth column and error.pred; the curve's error column); then the
 * reasons said that they gave standard deviations, too narrow for many
 * structures (what a development build gave, not a release); then that
 * uncertainty output was not part of Tadah! 2.0.0, replaced by "nothing in
 * Tadah! 2.0.0". */
TEST_CASE("Subcommand: predict --error and properties pairwise --error are "
          "refused with the reason",
          "[TadahCLI][predict][uncertainty]") {
  ScratchCwd cwd("error_retired");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("d.tadah") << two_dimers();
  const CliRun e = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                              "d.tadah", "--error"});
  const std::string re = reported(e);
  INFO("predict --error: status " << e.status << "\n" << re);
  CHECK(e.status == 1);
  CHECK(contains(re, "--error of tadah predict is retired: tadah predict "
                     "--error wrote an error computed from SIGMA beside "
                     "every predicted value"));
  CHECK(contains(re, kRemoved));
  CHECK(contains(re, "Replaced by: nothing. Deleting the option converts "
                     "it"));
  CHECK_FALSE(std::filesystem::exists("energy.pred"));
  CHECK_FALSE(std::filesystem::exists("error.pred"));
  const CliRun p = run_tadah({"tadah", "properties", "pairwise", "-p",
                              "pot.tadah", "-r", "2.0", "5.0", "4",
                              "--atompair", "Ta", "Ta", "-o", "pw.dat",
                              "--error"});
  const std::string rp = reported(p);
  INFO("properties pairwise --error: status " << p.status << "\n" << rp);
  CHECK(p.status == 1);
  CHECK(contains(rp, "--error of tadah properties pairwise is retired: "
                     "tadah properties pairwise --error wrote an error "
                     "computed from SIGMA beside every value of the energy "
                     "curve"));
  CHECK(contains(rp, kRemoved));
  CHECK_FALSE(std::filesystem::exists("pw.dat"));

  const CliRun ok = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                               "d.tadah"});
  INFO("predict: status " << ok.status << "\n" << reported(ok));
  CHECK(ok.status == 0);
  CHECK(std::filesystem::exists("energy.pred"));
  const CliRun okp = run_tadah({"tadah", "properties", "pairwise", "-p",
                                "pot.tadah", "-r", "2.0", "5.0", "4",
                                "--atompair", "Ta", "Ta", "-o", "pw.dat"});
  INFO("properties pairwise: status " << okp.status << "\n" << reported(okp));
  CHECK(okp.status == 0);
  CHECK(std::filesystem::exists("pw.dat"));
}

/* Pins: `tadah train --uncertainty` exits 1 before training, with the
 * reason ("--uncertainty: UNCERTAINTY is a retired key: tadah train
 * --uncertainty wrote ... The errors computed from SIGMA were not
 * standard deviations; ..."), and
 * writes neither pot.tadah nor weights.tadah; without it the OALGO 3
 * configuration trains (exit 0) and its potential has no WCOV and no
 * WNOISE line.
 * Before the fix: it trained and wrote weights.tadah, and the potential had
 * WCOV and WNOISE. */
TEST_CASE("Subcommand: train --uncertainty is refused with the reason",
          "[TadahCLI][train][uncertainty]") {
  ScratchCwd cwd("uncertainty_retired");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train", retrain_plain_fit("M_BLR BF_Linear", "1e-3",
                                                    "SVD_EVIDENCE"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "pot.tadah", "--uncertainty"});
  const std::string rep = reported(t);
  INFO("train --uncertainty: status " << t.status << "\n" << rep);
  CHECK(t.status == 1);
  CHECK(contains(rep, "--uncertainty: UNCERTAINTY is a retired key: tadah "
                      "train --uncertainty wrote weights.tadah, each "
                      "coefficient of the fit beside a diagonal entry of "
                      "SIGMA."));
  CHECK(contains(rep, kRemoved));
  CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  CHECK_FALSE(std::filesystem::exists("weights.tadah"));
  const CliRun ok = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                               "pot.tadah"});
  INFO("train: status " << ok.status << "\n" << reported(ok));
  REQUIRE(ok.status == 0);
  const std::string pot = slurp("pot.tadah");
  CHECK(line_tokens(pot, "WCOV").empty());
  CHECK(line_tokens(pot, "WNOISE").empty());
  CHECK_FALSE(std::filesystem::exists("weights.tadah"));
}

/* Pins: an ERROR line (the key of --error of tadah predict) in the
 * configuration of `tadah train` (the OALGO 3 configuration with its
 * FITMODE block, ERROR true on line 17 under the writer's note of the
 * retired key) is refused (exit 1), naming the line marked as converted by
 * deleting it ("ERROR true (line 17 of config.train; converted by deleting
 * the line)") and the reason, and no potential is written; the potential
 * of the configuration without it (fit.train), with an ERROR line added,
 * is refused by tadah predict at that line, a retired key that a potential
 * with the format line does not hold; as an earlier release wrote it, it
 * is refused naming tadah upgrade, and the file that tadah upgrade writes,
 * whose report names the line as a retired key, predicts what the
 * potential predicts (check_line_not_of_a_potential()); a configuration file that
 * includes the configuration with CONFIG (plain.train, in the form without
 * a FITMODE block: the writer writes the lines of an included
 * configuration in place of its CONFIG line) and has an UNCERTAINTY line,
 * or an ERROR line above its CONFIG line, is refused by tadah train, and
 * the configuration that it prints, which holds the line as it stands
 * (train_printed()), is refused alike, with the reason, naming its line.
 * Before the fix: the configuration trained and its potential had the line
 * "ERROR true", which nothing read; the potential's line gave no notice;
 * an UNCERTAINTY line was refused without the mark and the reason. Until
 * every reader held a potential to the lines of its model: the potential
 * with the line predicted, with one notice ("Retired key ERROR (line N of
 * err.tadah) is ignored"). */
TEST_CASE("Subcommand: train refuses an ERROR or UNCERTAINTY line of its "
          "configuration with the reason",
          "[TadahCLI][train][uncertainty]") {
  ScratchCwd cwd("error_key_retired");
  std::ofstream("db.tadah") << retrain_dataset();
  const std::string config =
      retrain_config("M_BLR BF_Linear", "LAMBDA 1e-3\nOALGO 3\n");
  // The FITMODE block of the fit lines of `config`: OALGO 3 is ALGO
  // SVD_EVIDENCE.
  const std::string block =
      "\n"
      "FITMODE\n"
      "    VERBOSE 0\n"
      "    DATA\n"
      "        DBFILE db.tadah\n"
      "    ENDDATA\n"
      "    STAGE1\n"
      "        OBJECTIVE\n"
      "            FORCE true\n"
      "            STRESS false\n"
      "            LAMBDA 1e-3\n"
      "        ENDOBJECTIVE\n"
      "        SOLVER\n"
      "            LIB TADAH\n"
      "            ALGO SVD_EVIDENCE\n"
      "        ENDSOLVER\n"
      "    ENDSTAGE1\n"
      "ENDFITMODE\n";
  write_plain_fit(
      "config.train",
      retrain_model("M_BLR BF_Linear") +
          "# ERROR is a retired key: ERROR, the key of --error, asked tadah predict and\n"
          "# tadah properties pairwise for errors computed from SIGMA. The errors computed\n"
          "# from SIGMA were not standard deviations. Replaced by: nothing. Deleting the\n"
          "# line converts it: no command reads it, and the fit is unaffected.\n"
          "ERROR true\n" +
          block);
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "e.tadah"});
  const std::string rep = reported(t);
  INFO("train: status " << t.status << "\n" << rep);
  CHECK(t.status == 1);
  CHECK(contains(rep, "ERROR true (line 17 of config.train; converted by "
                      "deleting the line)"));
  CHECK(contains(rep, "ERROR: ERROR, the key of --error, asked tadah "
                      "predict and tadah properties pairwise for errors "
                      "computed from SIGMA."));
  CHECK(contains(rep, kRemoved));
  CHECK_FALSE(std::filesystem::exists("e.tadah"));

  write_plain_fit("fit.train", retrain_model("M_BLR BF_Linear") + block);
  const CliRun ok = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                               "plain.tadah"});
  INFO("train: status " << ok.status << "\n" << reported(ok));
  REQUIRE(ok.status == 0);
  CHECK(line_tokens(slurp("plain.tadah"), "ERROR").empty());
  const CliRun p0 = run_tadah({"tadah", "predict", "-p", "plain.tadah", "-d",
                               "db.tadah", "-o", "plain.pred"});
  REQUIRE(p0.status == 0);
  check_line_not_of_a_potential(slurp("plain.tadah"), "ERROR", "ERROR true",
                                "a retired key", "err.tadah", "db.tadah",
                                slurp("plain.pred"),
                                ": a retired key. Deleting the line converts "
                                "it");

  std::ofstream("plain.train") << config;
  std::ofstream("u.train") << "CONFIG plain.train\n"
                              "OUTFILE t.tadah\nUNCERTAINTY true\n";
  const CliRun tf = train_printed("u.train");
  const std::string rtf = reported(tf);
  INFO("UNCERTAINTY: status " << tf.status << "\n" << rtf);
  CHECK(tf.status == 1);
  CHECK(contains(rtf, "UNCERTAINTY true (line 18 of u.train.fit; converted "
                      "by deleting the line)"));
  CHECK(contains(rtf, "UNCERTAINTY: tadah train --uncertainty wrote "
                      "weights.tadah"));
  CHECK(contains(rtf, kRemoved));
  CHECK_FALSE(std::filesystem::exists("t.tadah"));

  std::ofstream("g.train") << "ERROR true\nCONFIG plain.train\n"
                              "OUTFILE g.tadah\n";
  const CliRun g = train_printed("g.train");
  const std::string rg = reported(g);
  INFO("ERROR above CONFIG: status " << g.status << "\n" << rg);
  CHECK(g.status == 1);
  CHECK(contains(rg, "ERROR true (line 5 of g.train.fit; converted by "
                     "deleting the line)"));
  CHECK(contains(rg, kRemoved));
  CHECK_FALSE(std::filesystem::exists("g.tadah"));
}

/* A QUANTITY line, which tadah train of Tadah! 1.5.0 wrote into the
 * potential when its configuration set the key ("QUANTITY          volume"),
 * is a retired key: the configuration of `tadah train` with it (with its
 * FITMODE block, the line under the writer's note of the retired key) is
 * refused (exit 1), naming the line marked as converted by deleting it and
 * the reason, without writing a potential; a potential with the format
 * line and the line is refused by tadah predict at that line; as Tadah!
 * 1.5.0 wrote it (no format line) it is refused naming tadah upgrade, and
 * the file that tadah upgrade writes, whose report names the line as a
 * retired key, predicts what the potential without the line predicts
 * (check_line_not_of_a_potential()).
 * Before the fix: the key was deleted from the blueprint, so the
 * prediction exited 1 with "Invalid key QUANTITY on line N of q.tadah" and
 * the training with "Invalid key QUANTITY on line N of config.train
 * (closest key: ...)". Until every reader held a potential to the lines of
 * its model: the potential with the line predicted (exit 0) what it
 * predicts without it, with one notice ("Retired key QUANTITY (line N of
 * q.tadah) is ignored"). */
TEST_CASE("Subcommand: a potential with a QUANTITY line predicts, and train "
          "refuses the line with the reason",
          "[TadahCLI][train][retired]") {
  ScratchCwd cwd("quantity_retired");
  std::ofstream("db.tadah") << retrain_dataset();
  // The model of retrain_config("M_BLR BF_Linear", "LAMBDA 1e-3\n") and
  // the FITMODE block of its fit lines (OALGO at its default: no SOLVER
  // block).
  const std::string model = retrain_model("M_BLR BF_Linear");
  const std::string block =
      "\n"
      "FITMODE\n"
      "    VERBOSE 0\n"
      "    DATA\n"
      "        DBFILE db.tadah\n"
      "    ENDDATA\n"
      "    STAGE1\n"
      "        OBJECTIVE\n"
      "            FORCE true\n"
      "            STRESS false\n"
      "            LAMBDA 1e-3\n"
      "        ENDOBJECTIVE\n"
      "    ENDSTAGE1\n"
      "ENDFITMODE\n";
  // QUANTITY volume under the writer's note of the retired key, 4 lines.
  const std::string line_no =
      std::to_string(std::count(model.begin(), model.end(), '\n') + 5);
  write_plain_fit(
      "config.train",
      model +
          "# QUANTITY is a retired key: QUANTITY was read by no command; tadah "
          "train wrote\n"
          "# it into a potential when a configuration set it. Replaced by: "
          "nothing.\n"
          "# Deleting the line converts it: no command reads it, and the fit "
          "is\n"
          "# unaffected.\n"
          "QUANTITY volume\n" +
          block);
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "q.tadah"});
  const std::string rep = reported(t);
  INFO("train: status " << t.status << "\n" << rep);
  CHECK(t.status == 1);
  CHECK(contains(rep, "QUANTITY volume (line " + line_no +
                          " of config.train; converted by deleting the "
                          "line)"));
  CHECK(contains(rep, "QUANTITY: QUANTITY was read by no command"));
  CHECK_FALSE(std::filesystem::exists("q.tadah"));

  write_plain_fit("plain.train", model + block);
  const CliRun ok = run_tadah({"tadah", "train", "-c", "plain.train", "-o",
                               "plain.tadah"});
  INFO("train: status " << ok.status << "\n" << reported(ok));
  REQUIRE(ok.status == 0);
  const CliRun p0 = run_tadah({"tadah", "predict", "-p", "plain.tadah", "-d",
                               "db.tadah", "-o", "plain.pred"});
  REQUIRE(p0.status == 0);
  check_line_not_of_a_potential(slurp("plain.tadah"), "QUANTITY",
                                "QUANTITY          volume", "a retired key",
                                "q.tadah", "db.tadah", slurp("plain.pred"),
                                ": a retired key. Deleting the line converts "
                                "it");
}

/* Pins: `tadah explain` of predict.error, properties.pairwise.error,
 * train.uncertainty, UNCERTAINTY, ERROR, WCOV and WNOISE exits 0 and gives
 * the reason, after "RETIRED: " (that the errors of Tadah! 1.0.0 to 1.5.0
 * were not standard deviations), the line "REPLACED BY:
 * nothing" and
 * the conversion.
 * Before the fix: each explained a working option or key (ERROR the key
 * of a configuration); then the reasons said that the error bars were too
 * narrow for many structures; then that uncertainty output was not part
 * of Tadah! 2.0.0, replaced by "nothing in Tadah! 2.0.0". */
TEST_CASE("Subcommand: explain gives why --error, --uncertainty, ERROR, "
          "WCOV and WNOISE are retired",
          "[TadahCLI][explain][uncertainty]") {
  ScratchCwd cwd("explain_uncertainty");
  for (const char* name : {"predict.error", "properties.pairwise.error",
                           "train.uncertainty", "UNCERTAINTY", "ERROR",
                           "WCOV", "WNOISE"}) {
    const CliRun x = run_tadah({"tadah", "explain", name});
    INFO("explain " << name << ": status " << x.status << "\n"
                    << reported(x));
    CHECK(x.status == 0);
    CHECK(contains(x.out, "RETIRED: "));
    CHECK(contains(x.out, kRemoved));
    CHECK(contains(x.out, "\nREPLACED BY: nothing\n"));
    CHECK(contains(x.out, "CONVERSION: Deleting the"));
  }
}

/* Pins: a potential with the WCOV and WNOISE lines a development build of
 * Tadah! 2.0.0 wrote for an OALGO 3 fit (the [weight0] pair potential as an
 * earlier release wrote it, without the format line, with OALGO 3 on line
 * 18, WCOV of N = 4 on line 19 and WNOISE E 1 F 1 S 1 on line 20) is
 * refused by `tadah predict` (exit 1), naming tadah upgrade; the file that
 * `tadah upgrade` writes from it predicts what the file that it writes from
 * the potential without the two lines predicts (exit 0, energy.pred the
 * same), with no notice of retired keys; `tadah train -c retrain.train`, a
 * configuration that includes it with CONFIG and holds the FITMODE block of
 * the data and of its OALGO 3 (ALGO SVD_EVIDENCE), exits 1 naming the CONFIG
 * line and tadah upgrade, and writes no potential; with the CONFIG line of
 * its upgrade, which holds neither line, the retrain runs.
 * Before the fix: no notice, and the retrain wrote the WCOV and WNOISE of
 * its own fit. Before the refusal of a potential without the format line:
 * predict read it, with one notice "Retired keys WCOV (line 19 of
 * pot.tadah) and WNOISE (line 20 of pot.tadah) are ignored", and the
 * retrain was refused naming the two lines with their conversion. */
TEST_CASE("Subcommand: a potential with WCOV and WNOISE is refused, naming "
          "tadah upgrade, and its upgrade predicts and retrains",
          "[TadahCLI][predict][train][uncertainty][potential_format]") {
  ScratchCwd cwd("wcov_retired");
  const std::string with_covariance =
      earlier_pair_potential() + "OALGO     3\n" +
      "WCOV     4     1 0 0 0     0 1 0 0     0 0 1 0     0 0 0 1\n" +
      "WNOISE     E 1     F 1     S 1\n";
  std::ofstream("pot.tadah") << with_covariance;
  std::ofstream("plain.tadah") << earlier_pair_potential() << "OALGO     3\n";
  std::ofstream("d.tadah") << two_dimers();
  for (const char *f : {"pot", "plain"})
    REQUIRE(run_tadah({"tadah", "upgrade", "-p", std::string(f) + ".tadah",
                       "-o", std::string(f) + ".upgraded.tadah"})
                .status == 0);
  const CliRun refused = run_tadah({"tadah", "predict", "-p", "pot.tadah",
                                    "-d", "d.tadah", "-o", "refused.pred"});
  INFO("predict: status " << refused.status << "\n" << reported(refused));
  CHECK(refused.status == 1);
  CHECK(contains(reported(refused),
                 "pot.tadah has WEIGHTS and no POTENTIAL_FORMAT line. tadah "
                 "upgrade -p pot.tadah -o pot.upgraded.tadah writes it with "
                 "the line."));
  const CliRun plain = run_tadah({"tadah", "predict", "-p",
                                  "plain.upgraded.tadah", "-d", "d.tadah",
                                  "-o", "plain.pred"});
  REQUIRE(plain.status == 0);
  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.upgraded.tadah",
                              "-d", "d.tadah", "-o", "pot.pred"});
  const std::string rp = reported(p);
  INFO("predict, upgraded: status " << p.status << "\n" << rp);
  CHECK(p.status == 0);
  CHECK(slurp("pot.pred") == slurp("plain.pred"));
  CHECK_FALSE(contains(rp, "Retired key"));
  std::ofstream("db.tadah") << retrain_dataset();
  const std::string solver = "        SOLVER\n"
                             "            LIB TADAH\n"
                             "            ALGO SVD_EVIDENCE\n"
                             "        ENDSOLVER\n";
  write_retrain("retrain.train",
                "CONFIG pot.tadah\n" + data_block("db.tadah", solver));
  const CliRun t = run_tadah({"tadah", "train", "-c", "retrain.train", "-o",
                              "re.tadah"});
  const std::string rt = reported(t);
  INFO("train: status " << t.status << "\n" << rt);
  CHECK(t.status == 1);
  CHECK(contains(rt, "pot.tadah (CONFIG on line 1 of retrain.train) has "
                     "WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade -p "
                     "pot.tadah -o pot.upgraded.tadah writes it with the "
                     "line, and the CONFIG line then names the new file."));
  CHECK_FALSE(std::filesystem::exists("re.tadah"));
  write_retrain("upgraded.train", "CONFIG pot.upgraded.tadah\n" +
                                      data_block("db.tadah", solver));
  const CliRun u = run_tadah({"tadah", "train", "-c", "upgraded.train", "-o",
                              "re.tadah"});
  INFO("train, upgraded: status " << u.status << "\n" << reported(u));
  CHECK(u.status == 0);
  CHECK(std::filesystem::exists("re.tadah"));
}

/* ---- the pairwise blocks, and SIGMA ------------------------------------
 *
 * SIGMA, what Tadah! 1.0.0 to 1.5.0 wrote for an OALGO 3 fit, is a
 * deprecated key; its uncertainty output is removed (the [uncertainty]
 * cases above). */

namespace {

/* The data rows of each block ("# <title>" then a header line) of a
 * `tadah properties pairwise` output file. */
std::map<std::string, std::vector<std::vector<double>>> pairwise_blocks(
    const std::string& file) {
  std::map<std::string, std::vector<std::vector<double>>> blocks;
  std::ifstream in(file);
  std::string title;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("# ", 0) == 0) {
      if (line.find("r (") == std::string::npos) title = line.substr(2);
      continue;
    }
    std::istringstream ls(line);
    std::vector<double> r;
    for (double v; ls >> v;) r.push_back(v);
    if (!r.empty()) blocks[title].push_back(r);
  }
  return blocks;
}

/* A D2_BP pair term (4 functions, 4.5 A) and a DM_REAM embedding of a
 * Gaussian density (5 functions, 5 A) for Ta, M_BLR BF_Linear, OALGO 3,
 * LAMBDA 1e-3: the configuration that the writer writes of
 * retrain_config() with these lines, its FITMODE block of OALGO 3 as ALGO
 * SVD_EVIDENCE. */
std::string twobody_manybody_config() {
  return replace_key_line(retrain_model("M_BLR BF_Linear"), "INITMB",
                          "INITMB true") +
         "TYPEMB DM_REAM 1 1 1 1 5 5 0 0 Ta Ta\nRHOFORM NONNEG\n"
         "RCUTMB 5.0\nRCTYPEMB Cut_PT\n"
         "CGRIDMB 2.88\nSGRIDMB 8.0\nAMPGRIDMB 1.0\n"
         "CEMBFUNC 0.5 0.75 1.0 1.25 1.5\nSEMBFUNC 2.0 2.0 2.0 2.0 2.0\n"
         "\n"
         "FITMODE\n"
         "    VERBOSE 0\n"
         "    DATA\n"
         "        DBFILE db.tadah\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE true\n"
         "            STRESS false\n"
         "            LAMBDA 1e-3\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO SVD_EVIDENCE\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* Pins: a potential with a SIGMA line (an OALGO 3 potential of Tadah!
 * 1.0.0 to 1.5.0, without the format line) is refused by `tadah predict`
 * (exit 1), naming tadah upgrade, with no deprecation notice of SIGMA; the
 * file that `tadah upgrade` writes from it, which leaves SIGMA out,
 * predicts (exit 0) with no such notice.
 * Before the deprecation: no notice. (This case, then named "Subcommand:
 * predict refuses --error for a potential with SIGMA only", also ran
 * `tadah predict --error`, which every potential is refused now.) Before
 * the refusal of a potential without the format line: predict read it and
 * reported the deprecation notice of SIGMA once ("Deprecated key SIGMA is
 * ignored", naming the transposed formula). */
TEST_CASE("Subcommand: predict refuses a potential with SIGMA of an "
          "earlier release, and predicts with its upgrade",
          "[TadahCLI][predict][sigma][potential_format]") {
  ScratchCwd cwd("legacy_sigma");
  std::ofstream("pot.tadah")
      << earlier_pair_potential() << "OALGO     3\n"
      << "SIGMA     4     1 0 0 0     0 1 0 0     0 0 1 0     0 0 0 1\n";
  std::ofstream("d.tadah")
      << weighted_entry("S1", "1 1 1", "1.40 1.30 1.20", "0.1", "0.001")
      << weighted_entry("S2", "1 1 1", "1.60 1.25 1.30", "-0.1", "0.002");
  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "d.tadah"});
  const std::string rp = reported(p);
  INFO("predict: status " << p.status << "\n" << rp);
  CHECK(p.status == 1);
  CHECK(contains(rp, "pot.tadah has WEIGHTS and no POTENTIAL_FORMAT line. "
                     "tadah upgrade -p pot.tadah -o pot.upgraded.tadah "
                     "writes it with the line."));
  CHECK_FALSE(contains(rp, "deprecated item"));
  REQUIRE(run_tadah({"tadah", "upgrade", "-p", "pot.tadah", "-o",
                     "pot.upgraded.tadah"})
              .status == 0);
  const CliRun u = run_tadah({"tadah", "predict", "-p", "pot.upgraded.tadah",
                              "-d", "d.tadah"});
  const std::string ru = reported(u);
  INFO("predict, upgraded: status " << u.status << "\n" << ru);
  CHECK(u.status == 0);
  CHECK_FALSE(contains(ru, "deprecated item"));
}

/* Pins: `tadah properties pairwise` with a two-body plus many-body
 * potential (D2_BP 4 + DM_REAM 5, BIAS false) reports the energy per
 * atom in all three blocks ("Total potential", "Two-body potential",
 * "Many-body potential", headed "Energy eV/atom"): at every distance the
 * two-body and many-body energies add up to the total (1e-10 relative).
 * Before the fix: the two-body and many-body blocks gave the energy of the
 * dimer (twice the per-atom value), so they added up to twice the total. */
TEST_CASE("Subcommand: properties pairwise gives every block's energy per "
          "atom",
          "[TadahCLI][properties]") {
  ScratchCwd cwd("pairwise_blocks");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train", twobody_manybody_config());
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "pot.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const CliRun p = run_tadah({"tadah", "properties", "pairwise", "-p",
                              "pot.tadah", "--range", "2.0", "6.0", "9",
                              "--atompair", "Ta", "Ta", "-o", "pw.dat"});
  INFO("pairwise: status " << p.status << "\n" << reported(p));
  REQUIRE(p.status == 0);
  auto blocks = pairwise_blocks("pw.dat");
  const auto& tot = blocks["Total potential"];
  const auto& b2 = blocks["Two-body potential"];
  const auto& mb = blocks["Many-body potential"];
  REQUIRE(tot.size() == 9u);
  REQUIRE(b2.size() == 9u);
  REQUIRE(mb.size() == 9u);
  for (std::size_t j = 0; j < 9; ++j) {
    INFO("r = " << tot[j][0]);
    CHECK(b2[j][1] + mb[j][1] == Approx(tot[j][1]).epsilon(1e-10).margin(1e-14));
  }
}

/* ---- a potential as a configuration; validation files -------------------
 *
 * A potential's key lines are the model's settings and its fit, neither
 * the training data (no DBFILE line) nor the inputs of the run that wrote
 * it (no HPOTARGET, VALIDATION or VERBOSE line); its training record, a
 * comment block no loader of a potential reads, names them for the user's
 * record ([potential record] below). */

namespace {

/* The advice every refusal of a configuration without a training DBFILE
 * ends with. */
const char* const kNoDatasetsAdvice =
    "A potential has no DBFILE line (no potential tadah writes one; its "
    "training record, the comment block above its key lines, lists the "
    "datasets its weights were fitted to in a '# DBFILE' line when there "
    "were any): a retrain from one is a configuration that includes it "
    "with CONFIG and names the datasets in a DATA block of its FITMODE "
    "block (the Training page of the documentation, Retraining from a "
    "potential).";

}  // namespace

/* Pins: `tadah train -c pot.tadah`, with the potential tadah train wrote
 * from the three Ta dimers (M_BLR BF_Linear and M_KRR Kern_Linear; it has
 * no DBFILE line), exits 1 without writing re.tadah, saying "tadah train:
 * pot.tadah has no FITMODE block: it describes a potential and no fit. A
 * fit names its data: ...", with nothing on standard output, and no "Key
 * not found"; the copy with the DBFILE line added is refused at that line,
 * which a potential with the format line does not hold; the copy as an
 * earlier release wrote it (no format line), which tadah train refuses
 * too, trains as the configuration that the refusal prints once tadah
 * upgrade has written the potential it includes (exit 0;
 * train_printed_upgraded()).
 * Before tadah train refused a configuration without a FITMODE block: it
 * said "The training configuration has no DBFILE: tadah train fits the
 * datasets it lists." and the advice (kNoDatasetsAdvice), which the plain
 * fit of a context without DBFILE still gives (the tests of TrainEngine),
 * and the copy trained as it stood.
 * Before the fix of the advice's wording: "... to train from one, add a
 * DBFILE line to a copy of it; ..., so delete them from the copy for the
 * fit to change the weights ...", instructions to the reader.
 * Before the fix: exit 1 with "Key not found in the Context object:
 * DBFILE" (and the Logger's "Context::operator() -> Key not found:
 * DBFILE"), naming neither potentials nor the retrain.
 * Before the advice named the pins: it ended "add a DBFILE line to a copy of
 * it (the Training page ...).", which a potential whose pins cover every
 * weight so retrained followed to a fit of nothing (the next case).
 * Before the training record: the advice began "A potential records no
 * DBFILE (no potential tadah writes has one): ...".
 * Before the advice said when the record lists a DBFILE: it said "the
 * DBFILE of the run that wrote it is in its training record, a comment
 * block tadah does not read", which a potential of a fit without training
 * datasets and one of an earlier version contradict: the advice checks
 * fail.
 * Before every reader held a potential to the lines of its model: the
 * copy with the format line and the DBFILE line trained as the
 * configuration that its refusal printed.
 * Its retrains keep the form without a FITMODE block, a potential given with
 * -c and its copy with a DBFILE line: the refusal of that form is its
 * subject. */
TEST_CASE("Subcommand: train -c of a potential without a DBFILE line is "
          "refused, pointing to the retrain route",
          "[TadahCLI][train][retrain][potential-content]") {
  for (const char* model : {"M_BLR BF_Linear", "M_KRR Kern_Linear"})
    DYNAMIC_SECTION(model) {
      ScratchCwd cwd("retrain_no_dbfile");
      std::ofstream("db.tadah") << retrain_dataset();
      write_plain_fit("config", retrain_plain_fit(model, "0.1", "SVD"));
      {
        const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                    "pot.tadah"});
        INFO("train: status " << t.status << "\n" << reported(t));
        REQUIRE(t.status == 0);
      }
      REQUIRE(line_tokens(slurp("pot.tadah"), "DBFILE").empty());
      const CliRun r = run_tadah({"tadah", "train", "-c", "pot.tadah", "-o",
                                  "re.tadah"});
      const std::string rep = reported(r);
      INFO("train -c pot.tadah: status " << r.status << "\n" << rep);
      CHECK(r.status == 1);
      CHECK(contains(rep, "tadah train: pot.tadah has no FITMODE block: it "
                          "describes a potential and no fit. A fit names its "
                          "data: the lines FITMODE, DATA, DBFILE with the "
                          "datasets, ENDDATA, ENDFITMODE"));
      CHECK(r.out.empty());
      CHECK_FALSE(contains(rep, "Key not found"));
      CHECK_FALSE(std::filesystem::exists("re.tadah"));

      const std::string copy =
          as_training_config(slurp("pot.tadah"), "db.tadah");
      std::ofstream("re_cfg.tadah") << copy;
      {
        const CliRun c = run_tadah({"tadah", "train", "-c", "re_cfg.tadah",
                                    "-o", "re.tadah"});
        INFO("with the DBFILE line: status " << c.status << "\n"
                                              << reported(c));
        CHECK(c.status == 1);
        CHECK(contains(reported(c),
                       "Key DBFILE on line " +
                           std::to_string(lines_in(copy)) +
                           " of re_cfg.tadah is not accepted here: DBFILE is "
                           "a setting of a fit, and a potential with the "
                           "line POTENTIAL_FORMAT 1 holds the keys of its "
                           "model alone"));
        CHECK_FALSE(std::filesystem::exists("re.tadah"));
      }
      std::ofstream("old_cfg.tadah")
          << as_training_config(earlier_form(slurp("pot.tadah")), "db.tadah");
      const CliRun ok =
          train_printed_upgraded("old_cfg.tadah", {"-o", "re.tadah"});
      INFO("earlier, with the DBFILE line: status " << ok.status << "\n"
                                                     << reported(ok));
      CHECK(ok.status == 0);
      CHECK(std::filesystem::exists("re.tadah"));
    }
}

/* Pins: a retrain that includes with CONFIG a potential whose FIXINDEX and
 * FIXWEIGHT lines hold every weight -- the D2_BP potential tadah train
 * writes from the three Ta dimers (4 weights), with FIXINDEX 1-4 and
 * FIXWEIGHT 0.5 1.5 -2 3 added -- beside a FITMODE block on db.tadah:
 *   - with the format line (held.tadah), the retrain without a FIX line
 *     (fits.train) is refused at the FIXINDEX line, a setting of a fit
 *     that a potential with the format line does not hold;
 *   - as an earlier release wrote it (old_held.tadah, no format line), the
 *     retrain is refused naming tadah upgrade; tadah upgrade writes it,
 *     its record holding the line FIX WEIGHTS (1-4) 0.5 1.5 -2 3, and the
 *     retrain from the upgraded potential without a FIX line exits 0, fits
 *     the 4 weights of pot1.tadah and names no line of the potential;
 *   - with that line (retrain.train, the block that the writer writes of
 *     the copy of the potential with the line DBFILE db.tadah), including
 *     the upgraded potential, it fits no weight, and tadah train says so:
 *     exit 0 with the WARNING "tadah train: FIX WEIGHTS (1-4) on line 8 of
 *     retrain.train holds every linear parameter, all 4 of them, so the fit
 *     changes none: the WEIGHTS of the potential written are the values it
 *     holds; without the FIX line the stage fits every one", once, no
 *     sentence of the potential's two lines, and pot2.tadah has the
 *     WEIGHTS 0.5 1.5 -2 3.
 * Until every reader held a potential to the lines of its model: the
 * retrain of fits.train from held.tadah exited 0, fitted the 4 weights and
 * named the two lines in the WARNING "tadah train: held.tadah, which the
 * configuration file fits.train includes with CONFIG, is a potential (it
 * has WEIGHTS): its FIXINDEX 1-4 and FIXWEIGHT 0.5 1.5 -2 3 held linear
 * parameters in the fit that wrote it and are ignored: this run fits
 * WEIGHTS (1-4). The line FIX WEIGHTS (1-4) 0.5 1.5 -2 3 in STAGE1, which
 * opens on line 7 of fits.train, holds them (...)."
 * Before the WARNING named the two lines: fits.train exits 0 and fits the
 * 4 weights, and nothing names the lines that the run passes over: the
 * check of that WARNING fails.
 * Before the retrain held its FITMODE block: it read the copy of the
 * potential with a DBFILE line, whose own lines held the weights, with the
 * WARNING "tadah train: FIXINDEX and FIXWEIGHT pin every weight (all 4 of
 * them), so the fit changes none: the WEIGHTS of the potential written are
 * the FIXWEIGHT values. ..." (the case of that WARNING is TrainEngine's).
 * Before the fix of its wording the WARNING ended "...: to fit the weights
 * to the DBFILE data, delete both lines from the training configuration
 * ...", an instruction.
 * Before the fix: exit 0 and no WARNING about the pins: the potential
 * written had the FIXWEIGHT values and nothing said that none was fitted. */
TEST_CASE("Subcommand: train of a potential whose FIXINDEX pins every "
          "weight warns that its pins leave no weight to fit",
          "[TadahCLI][train][retrain][potential-content]") {
  ScratchCwd cwd("retrain_all_pinned");
  write_ta_dimer_plain_fit();
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string pot = slurp("pot.tadah");
  REQUIRE(line_tokens(pot, "WEIGHTS").size() == 5u);
  REQUIRE(line_tokens(pot, "DBFILE").empty());
  const std::string pins = "FIXINDEX 1-4\nFIXWEIGHT 0.5 1.5 -2 3\n";
  std::ofstream("held.tadah") << pot + pins;
  std::ofstream("old_held.tadah") << earlier_form(pot) + pins;
  const std::vector<double> held = {0.5, 1.5, -2.0, 3.0};
  // The LAMBDA of the potential, which the writer writes into the block.
  const std::string lambda = "            LAMBDA 0.001\n";
  {
    write_retrain("fits.train",
                  "CONFIG held.tadah\n" +
                      data_block("db.tadah", objective_lines(lambda)));
    const CliRun f = run_tadah({"tadah", "train", "-c", "fits.train", "-o",
                                "pot1.tadah"});
    const std::string rep = reported(f);
    INFO("fits.train, held.tadah: status " << f.status << "\n" << rep);
    CHECK(f.status == 1);
    CHECK(contains(rep, "Key FIXINDEX on line " +
                            std::to_string(lines_in(pot) + 1) +
                            " of held.tadah (CONFIG on line 1 of fits.train) "
                            "is not accepted here: FIXINDEX is a setting of "
                            "a fit, and a potential with the line "
                            "POTENTIAL_FORMAT 1 holds the keys of its model "
                            "alone"));
    CHECK_FALSE(std::filesystem::exists("pot1.tadah"));
  }
  {
    write_retrain("fits.train",
                  "CONFIG old_held.tadah\n" +
                      data_block("db.tadah", objective_lines(lambda)));
    const CliRun f = run_tadah({"tadah", "train", "-c", "fits.train", "-o",
                                "pot1.tadah"});
    const std::string rep = reported(f);
    INFO("fits.train, old_held.tadah: status " << f.status << "\n" << rep);
    CHECK(f.status == 1);
    CHECK(contains(rep, "old_held.tadah (CONFIG on line 1 of fits.train) has "
                        "WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade "
                        "-p old_held.tadah -o old_held.upgraded.tadah writes "
                        "it with the line"));
    CHECK_FALSE(std::filesystem::exists("pot1.tadah"));
  }
  {
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old_held.tadah",
                                "-o", "old_held.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
    // The record of the upgraded potential holds the pins as the FIX line
    // of its reconstructed block.
    bool fix_line = false;
    std::istringstream in(slurp("old_held.upgraded.tadah"));
    for (std::string l; std::getline(in, l);) {
      std::istringstream words(l);
      std::vector<std::string> w;
      for (std::string t; words >> t;) w.push_back(t);
      fix_line = fix_line ||
                 w == std::vector<std::string>{"#", "FIX", "WEIGHTS",
                                               "(1-4)", "0.5", "1.5", "-2",
                                               "3"};
    }
    INFO(slurp("old_held.upgraded.tadah"));
    CHECK(fix_line);
    write_retrain("fits.train",
                  "CONFIG old_held.upgraded.tadah\n" +
                      data_block("db.tadah", objective_lines(lambda)));
    const CliRun f = run_tadah({"tadah", "train", "-c", "fits.train", "-o",
                                "pot1.tadah"});
    const std::string rep = reported(f);
    INFO("fits.train, upgraded: status " << f.status << "\n" << rep);
    CHECK(f.status == 0);
    CHECK_FALSE(contains(rep, "held linear parameters"));
    const std::vector<double> fitted =
        line_numbers(slurp("pot1.tadah"), "WEIGHTS");
    CHECK(fitted.size() == held.size());
    CHECK(fitted != held);
  }
  write_retrain("retrain.train",
                "CONFIG old_held.upgraded.tadah\n" +
                    data_block("db.tadah",
                               "        FIX WEIGHTS (1-4) 0.5 1.5 -2 3\n" +
                                   objective_lines(lambda)));
  const CliRun t = run_tadah({"tadah", "train", "-c", "retrain.train", "-o",
                              "pot2.tadah"});
  const std::string rep = reported(t);
  INFO("train: status " << t.status << "\n" << rep);
  CHECK(t.status == 0);
  const std::string warning =
      "tadah train: FIX WEIGHTS (1-4) on line 8 of retrain.train holds every "
      "linear parameter, all 4 of them, so the fit changes none: the WEIGHTS "
      "of the potential written are the values it holds; without the FIX "
      "line the stage fits every one";
  CHECK(contains(rep, warning));
  CHECK(rep.find("holds every linear parameter") ==
        rep.rfind("holds every linear parameter"));
  CHECK_FALSE(contains(rep, "FIXWEIGHT 0.5 1.5 -2 3 held"));
  REQUIRE(std::filesystem::exists("pot2.tadah"));
  const std::vector<std::string> w =
      line_tokens(slurp("pot2.tadah"), "WEIGHTS");
  REQUIRE(w.size() == 5u);
  CHECK(std::stod(w[1]) == 0.5);
  CHECK(std::stod(w[2]) == 1.5);
  CHECK(std::stod(w[3]) == -2.0);
  CHECK(std::stod(w[4]) == 3.0);
}

#ifdef TADAH_ENABLE_SOLVERS
namespace {

/* Writes, in the working directory, db.tadah (the three Ta dimers),
 * val.tadah (the same three under another name: a header names the
 * validation dataset apart from the training one), config.val (DBFILE
 * val.tadah), config.tadah (M_BLR BF_Linear on db.tadah) and config.hpo
 * (one evaluation, LN_SBPLX at the CONFIG seed of OPTIM CGRID2B (1);
 * PC_ERMSE). */
void write_nfp_potential_fixture() {
  std::ofstream("db.tadah") << retrain_dataset();
  std::ofstream("val.tadah") << retrain_dataset();
  std::ofstream("config.val") << "DBFILE val.tadah\n";
  std::ofstream("config.tadah")
      << retrain_config("M_BLR BF_Linear", "LAMBDA 0.1\nOALGO 4\n");
  std::ofstream("config.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\nOPTIM CGRID2B (1) 2.3 2.7\n";
}

/* Writes config.train, the configuration that the writer writes of
 * write_nfp_potential_fixture's config.tadah (pair_plain_fit() of
 * db.tadah): the plain fit of the cases below that train the potential a
 * search starts from. */
void write_nfp_potential_plain_fit() {
  write_plain_fit("config.train", pair_plain_fit("db.tadah"));
}

}  // namespace

/* Pins: `tadah hpo -c pot.tadah` with the potential tadah train wrote from
 * config.train (write_nfp_potential_plain_fit: no FIX line) exits 1 without
 * best_pot.tadah, refusing "No training DBFILE and no FIXINDEX/FIXWEIGHT:
 * the model weights cannot be determined" and ending with the advice ("A
 * potential has no DBFILE line ... Retraining from a potential)."); the
 * potential without its ATOM line is refused "No training DBFILE and no
 * ATOM key: without training data the training configuration declares the
 * element set with the ATOM key, such as ATOM Ta." (it was "No training
 * DBFILE: the training configuration declares the element set ...", which
 * did not name the missing key, and before that "the ATOM key is required
 * in the training configuration to declare the element set (e.g. 'ATOM
 * Ta')."), with the same advice.
 * Before the fix: both refusals ended with their own remedy ("... or pin
 * every weight with FIXINDEX/FIXWEIGHT.", "(e.g. 'ATOM Ta')."), without the
 * advice.
 * Before the training record: the advice began "A potential records no
 * DBFILE (no potential tadah writes has one): ...", and the case was named
 * "..., says that a potential records none".
 * Before the advice said when the record lists a DBFILE: it said "the DBFILE
 * of the run that wrote it is in its training record, a comment block tadah
 * does not read": the advice checks fail. */
TEST_CASE("Subcommand: hpo -c of a potential without a DBFILE line says "
          "that a potential has no DBFILE line",
          "[TadahCLI][solvers][retrain][potential-content]") {
  ScratchCwd cwd("nfp_pot_no_dbfile");
  write_nfp_potential_fixture();
  write_nfp_potential_plain_fit();
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  struct Case {
    const char* name;
    std::string pot;
    const char* reason;
  };
  const Case cases[] = {
      {"the potential", slurp("pot.tadah"),
       "No training DBFILE and no FIXINDEX/FIXWEIGHT: the model weights "
       "cannot be determined"},
      {"the potential without ATOM", with_line(slurp("pot.tadah"), "ATOM", ""),
       "No training DBFILE and no ATOM key: without training data the "
       "training configuration declares the element set with the ATOM key, "
       "such as ATOM Ta. "},
  };
  for (const Case& c : cases) DYNAMIC_SECTION(c.name) {
    std::ofstream("seed.tadah") << c.pot;
    const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, c.reason));
    CHECK(contains(rep, kNoDatasetsAdvice));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
}

/* Pins: the pot_nfp.tadah of `tadah train -c nested.train -v 1` (one
 * evaluation; nested.train the files of write_nfp_potential_fixture,
 * config.tadah, config.hpo and config.val, written as one configuration)
 * has no HPOTARGET, VALIDATION or VERBOSE key line (its training record, a
 * comment block, names them: the case "Subcommand: hpo records ... in
 * best_pot.tadah's training record") and still its MODEL and WEIGHTS,
 * and its header still names the validation dataset: the line after the
 * header's "#   Validation " line is "#   [1] 3 structs, ..." ending in
 * " val.tadah" (the training dataset is db.tadah); `tadah hpo -c
 * seed.tadah --hpotarget config.hpo`, seed.tadah being that pot_nfp.tadah
 * as an earlier release wrote it (no format line, no record) with the
 * DBFILE line added and no --validation given, exits 1, refusing PC_ERMSE
 * "but no --validation file was given" (a run of tadah hpo -c of a
 * potential and its option --validation, which stays one of tadah hpo);
 * the copy of pot_nfp.tadah itself with the DBFILE line is refused at that
 * line, which a potential with the format line does not hold.
 * Before the fix: best_pot.tadah had the lines "HPOTARGET config.hpo",
 * "VALIDATION config.val" and "VERBOSE 1", and the second run validated on
 * the config.val its seed named, which no --validation asked for (exit 0).
 * The header's validation dataset passes before the fix as well (a pin);
 * the case checked only that best_pot.tadah has "Validation" and
 * "db.tadah", which the training dataset's line has.
 * Before the training record: passes as well (a pin); the case was named
 * "Subcommand: hpo writes no HPOTARGET, VALIDATION or VERBOSE into
 * best_pot.tadah, ...". */
TEST_CASE("Subcommand: hpo writes no HPOTARGET, VALIDATION or VERBOSE line "
          "into best_pot.tadah, and a seed potential names no validation "
          "file",
          "[TadahCLI][solvers][potential-content]") {
  ScratchCwd cwd("nfp_pot_run_inputs");
  write_nfp_potential_fixture();
  {
    std::ofstream os("nested.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "nested.train", "-v", "1"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
  const std::string best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << best);
  for (const char* key : {"HPOTARGET", "VALIDATION", "VERBOSE", "DBFILE"}) {
    INFO("key " << key);
    CHECK(line_tokens(best, key).empty());
  }
  CHECK(line_tokens(best, "MODEL") ==
        std::vector<std::string>{"MODEL", "M_BLR", "BF_Linear"});
  CHECK(line_tokens(best, "WEIGHTS").size() == 1 + 4);
  {
    std::istringstream in(best);
    std::string line, after_validation;
    bool seen = false;
    while (std::getline(in, line)) {
      if (seen) {
        after_validation = line;
        break;
      }
      seen = line.rfind("#   Validation ", 0) == 0;
    }
    INFO("the line after the header's Validation line: " << after_validation);
    CHECK(seen);
    CHECK(after_validation.rfind("#   [1] 3 structs, ", 0) == 0);
    const std::string tail = " val.tadah";
    const bool names_val =
        after_validation.size() > tail.size() &&
        after_validation.compare(after_validation.size() - tail.size(),
                                 tail.size(), tail) == 0;
    CHECK(names_val);
  }

  std::filesystem::rename("pot_nfp.tadah", "first_best.tadah");
  {
    const std::string copy =
        as_training_config(slurp("first_best.tadah"), "db.tadah");
    std::ofstream("seed.tadah") << copy;
    const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                                "--hpotarget", "config.hpo"});
    const std::string rep = reported(r);
    INFO("hpo -c seed.tadah, the format line: status " << r.status << "\n"
                                                        << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key DBFILE on line " +
                            std::to_string(lines_in(copy)) +
                            " of seed.tadah is not accepted here: DBFILE is "
                            "a setting of a fit"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  std::ofstream("seed.tadah") << as_training_config(
      earlier_form(slurp("first_best.tadah")), "db.tadah");
  const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                              "--hpotarget", "config.hpo"});
  const std::string rep = reported(r);
  INFO("hpo -c seed.tadah: status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "but no --validation file was given"));
  CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
}

/* Pins: `tadah hpo` with a --validation file whose DBFILE lists one dataset
 * twice -- "DBFILE db.tadah" and "DBFILE ./db.tadah" -- exits 1 without
 * best_pot.tadah, refusing it naming the file (config.val), "DBFILE lists
 * one dataset twice" and both entries ("entry 1 (db.tadah) and entry 2
 * (./db.tadah)").
 * Before the fix: exit 0; every validation metric took the dataset twice
 * into its average over the validation datasets. */
TEST_CASE("Subcommand: hpo refuses a validation DBFILE that lists one "
          "dataset twice",
          "[TadahCLI][solvers][validation_file]") {
  ScratchCwd cwd("nfp_val_twice");
  write_nfp_potential_fixture();
  std::ofstream("config.val") << "DBFILE db.tadah\nDBFILE ./db.tadah\n";
  const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "config.val"));
  CHECK(contains(rep, "DBFILE lists one dataset twice"));
  CHECK(contains(rep, "entry 1 (db.tadah) and entry 2 (./db.tadah)"));
  CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
}

/* Pins: `tadah hpo ... --validation a.val b.val` (two validation files, of
 * the same dataset) exits 1 without best_pot.tadah, refusing "--validation
 * (VALIDATION) takes one validation configuration file" and naming both
 * ("a.val b.val").
 * Before the fix: exit 0; the run validated on a.val and b.val was not
 * read. */
TEST_CASE("Subcommand: hpo --validation takes one file",
          "[TadahCLI][solvers][validation_file]") {
  ScratchCwd cwd("nfp_two_val_files");
  write_nfp_potential_fixture();
  std::ofstream("a.val") << "DBFILE db.tadah\n";
  std::ofstream("b.val") << "DBFILE db.tadah\n";
  const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "a.val", "b.val"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "--validation (VALIDATION) takes one validation "
                      "configuration file"));
  CHECK(contains(rep, "a.val b.val"));
  CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- [potential record]: the training record of a potential --------------
 *
 * A potential keeps the keys it does not use -- the DBFILE, VALIDATION,
 * HPOTARGET, VERBOSE, NUMERIC, OUTFILE, AUDIT, AUDIT_SAMPLE
 * and HEALTH_LOG its run was given, and the keys that prepared its
 * training data ([dataset keys] below) -- in a comment block above its key
 * lines, for the user's record; no loader of a potential reads it (tadah
 * predict, tadah train -c, tadah hpo -c, pair_style tadah). */

namespace {

/* The opening line said "(not read by tadah)" before it was corrected:
 * tadah hpo reads the block, to print its balance table. Every case below
 * that finds a record fails on a potential with that line. */
const char* const kRecordOpen =
    "# --- training record (no key is read from it) ---";
const char* const kRecordEnd = "# --- end of training record ---";

/* The lines of the training record of the potential text @p pot, without
 * their leading "# ", those of its fit balance table (balance_of) left
 * out; empty when it has none. */
std::vector<std::string> record_lines(const std::string& pot, bool balance) {
  std::istringstream in(pot);
  std::vector<std::string> out;
  bool in_block = false, in_table = false;
  for (std::string l; std::getline(in, l);) {
    if (!in_block) {
      in_block = l == kRecordOpen;
      continue;
    }
    if (l == kRecordEnd) break;
    const std::string line = l.rfind("# ", 0) == 0 ? l.substr(2) : l;
    if (line.rfind("Fit balance:", 0) == 0)
      in_table = true;
    else if (line.rfind("  ", 0) != 0)
      in_table = false;
    if (in_table == balance) out.push_back(line);
  }
  return out;
}
std::vector<std::string> record_of(const std::string& pot) {
  return record_lines(pot, false);
}

/* The fit balance table of the training record of @p pot (its lines from
 * "Fit balance:" on), which tadah train and best_pot.tadah end the record
 * with; empty when it has none. */
std::vector<std::string> balance_of(const std::string& pot) {
  return record_lines(pot, true);
}

/* Whether @p table is a fit balance table of the energies (and forces) of
 * one dataset: "Fit balance: LAMBDA ...", the line of the error scales, the
 * column header, the rows of the quantities over every dataset and the
 * prior's row. */
bool is_balance_table(const std::vector<std::string>& table) {
  return table.size() >= 5 &&
         table[0].rfind("Fit balance: LAMBDA ", 0) == 0 &&
         table[1].rfind("  error scales: ESIGMA ", 0) == 0 &&
         table[2].rfind("  quantity  dataset", 0) == 0 &&
         table[3].rfind("  energy    all ", 0) == 0 &&
         table.back().rfind("  prior", 0) == 0;
}

/* @p pot without its training record (the block's lines). */
std::string without_record(const std::string& pot) {
  std::istringstream in(pot);
  std::string out;
  bool in_block = false;
  for (std::string l; std::getline(in, l);) {
    if (l == kRecordOpen) in_block = true;
    if (!in_block) out += l + "\n";
    if (l == kRecordEnd) in_block = false;
  }
  return out;
}

/* Whether the line after the training record of @p pot is a key line (the
 * record is the comment block right above the key lines). */
bool record_precedes_keys(const std::string& pot) {
  std::istringstream in(pot);
  bool closed = false;
  for (std::string l; std::getline(in, l);) {
    if (closed) {
      std::istringstream ls(l);
      std::string k;
      return (ls >> k) && k[0] != '#';
    }
    closed = l == kRecordEnd;
  }
  return false;
}

}  // namespace

/* Pins: `tadah train -c config` (config: DBFILE db.tadah and the Nb-Ta keys
 * of the BIAS cases, with its FITMODE block) writes pot_single.tadah whose
 * training record, right above its key lines, is the completed FITMODE
 * block of the run: every setting with the value the run used, "DBFILE
 * db.tadah" in its DATA block and the blueprint defaults that nobody wrote
 * (VERBOSE 1, OUTFILE pot_single.tadah) among them; `tadah train -c config
 * -o pot2.tadah -v 0` records "VERBOSE 0" and "OUTFILE pot2.tadah" (the
 * command line's values) in their place, and no key line of DBFILE, VERBOSE
 * or OUTFILE; `tadah predict -p pot_single.tadah -d db.tadah` writes
 * energy.pred byte for byte as with bare.tadah, pot_single.tadah without
 * its record; and the documented retrain, `tadah train -c retrain.train -o
 * pot3.tadah` (a configuration that includes pot_single.tadah, its record
 * a comment, with CONFIG and holds the FITMODE block of "DBFILE
 * db2.tadah"), records "DBFILE db2.tadah" and "OUTFILE pot3.tadah" in its
 * completed block, and db.tadah appears nowhere in pot3.tadah. Each record
 * ends with the fit balance table of its fit (pot_single.tadah's and
 * pot2.tadah's the same).
 * Before the fix: no potential had a training record (an earlier rule
 * dropped the keys).
 * Before the opening line was corrected: it read
 * "# --- training record (not read by tadah) ---": record_of finds no
 * record and the record checks fail.
 * Before the configurations held their FITMODE block: the records were the
 * keys the run was given, "DBFILE db.tadah" alone; "DBFILE db.tadah",
 * "VERBOSE 0" and "OUTFILE pot2.tadah"; "DBFILE db2.tadah" and "OUTFILE
 * pot3.tadah". */
TEST_CASE("Subcommand: train records the keys the run was given in the "
          "potential's training record",
          "[TadahCLI][train][potential-content][training-record]") {
  ScratchCwd cwd("train_record");
  std::ofstream("db.tadah") << nbta_dataset(false);
  std::ofstream("db2.tadah") << nbta_dataset(false);
  write_plain_fit("config", kNbTaModel + nbta_block("db.tadah"));
  // The completed FITMODE block of a run on @p db at VERBOSE @p verbose
  // that writes @p out: every setting of config (FORCE false, STRESS false,
  // LAMBDA 0, ALGO SVD) and every default.
  const auto completed = [](const std::string& verbose,
                            const std::string& out, const std::string& db) {
    return std::vector<std::string>{"FITMODE",
                                    "    STRATEGY SINGLE",
                                    "    VERBOSE " + verbose,
                                    "    NUMERIC 18",
                                    "    OUTFILE " + out,
                                    "    AUDIT off",
                                    "    AUDIT_SAMPLE 256",
                                    "    ESHIFT_ATOM false",
                                    "    ESHIFT_DBATOM false",
                                    "    DATA",
                                    "        DBFILE " + db,
                                    "        WDBFILE 1",
                                    "        ZERO_COM_FORCE false",
                                    "    ENDDATA",
                                    "    STAGE1",
                                    "        FIT LINEAR",
                                    "        OBJECTIVE",
                                    "            FORM SUM",
                                    "            ENERGY true",
                                    "            FORCE false",
                                    "            STRESS false",
                                    "            ESIGMA 1",
                                    "            FSIGMA 0.1 0",
                                    "            SSIGMA 0.5 0",
                                    "            ENORM ATOM",
                                    "            LAMBDA 0",
                                    "            ALPHA 1.0",
                                    "            BETA 1.0",
                                    "        ENDOBJECTIVE",
                                    "        SOLVER",
                                    "            LIB TADAH",
                                    "            ALGO SVD",
                                    "            RANK_TOL 1e-8",
                                    "        ENDSOLVER",
                                    "    ENDSTAGE1",
                                    "ENDFITMODE"};
  };
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  CHECK(record_of(pot) == completed("1", "pot_single.tadah", "db.tadah"));
  CHECK(is_balance_table(balance_of(pot)));
  CHECK(record_precedes_keys(pot));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot2.tadah", "-v", "0"});
    INFO("train -o -v: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot2 = slurp("pot2.tadah");
  INFO("pot2.tadah:\n" << pot2);
  CHECK(record_of(pot2) == completed("0", "pot2.tadah", "db.tadah"));
  CHECK(balance_of(pot2) == balance_of(pot));
  for (const char* key : {"DBFILE", "VERBOSE", "OUTFILE"}) {
    INFO("key " << key);
    CHECK(line_tokens(pot2, key).empty());
  }

  std::ofstream("bare.tadah") << without_record(pot);
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_single.tadah",
                                "-d", "db.tadah"});
    INFO("predict pot_single.tadah: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    std::filesystem::rename("energy.pred", "energy_record.pred");
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "bare.tadah", "-d",
                                "db.tadah"});
    INFO("predict bare.tadah: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
  }
  CHECK_FALSE(slurp("energy.pred").empty());
  CHECK(slurp("energy_record.pred") == slurp("energy.pred"));

  write_retrain("retrain.train",
                "CONFIG pot_single.tadah\n" + data_block("db2.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "retrain.train", "-o",
                                "pot3.tadah"});
    INFO("retrain: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot3 = slurp("pot3.tadah");
  INFO("pot3.tadah:\n" << pot3);
  CHECK(record_of(pot3) == completed("1", "pot3.tadah", "db2.tadah"));
  CHECK(is_balance_table(balance_of(pot3)));
  CHECK(pot3.find("db.tadah") == std::string::npos);
}

#ifdef TADAH_ENABLE_SOLVERS
namespace {

/* The training record of the best potential that `tadah train` writes of
 * the nested fit of write_nfp_potential_fixture()'s files written as one
 * configuration (its configuration, or a potential of it that the
 * configuration includes with CONFIG): the completed FITMODE block of the
 * run, of VERBOSE @p verbose, OUTFILE pot_nfp.tadah (its default),
 * ESHIFT_DBATOM @p dbatom, the lines @p data
 * of the DATA block of its training data (DBFILE, WDBFILE, EFILTER,
 * ZERO_COM_FORCE, in the order of the block), the DATA block of its
 * validation data val.tadah, the fit of config.tadah in STAGE1 (FORCE
 * true, LAMBDA 0.1, ALGO CHOLESKY), the search of config.hpo in STAGE2 on
 * the validation data, and every other setting at its default;
 * PC_ISOLATION THREAD, and no PC_WORKER_TIMEOUT, in a build with
 * TADAH_SOLVERS_MPI. */
std::vector<std::string> nested_record(const std::string& verbose,
                                       const std::string& dbatom,
                                       const std::vector<std::string>& data) {
  std::vector<std::string> r = {"FITMODE",
                                "    STRATEGY NFP",
                                "    WORKERS 1",
                                "    VERBOSE " + verbose,
                                "    NUMERIC 18",
                                "    OUTFILE pot_nfp.tadah",
                                "    AUDIT off",
                                "    AUDIT_SAMPLE 256",
                                "    HEALTH_LOG summary",
#ifdef TADAH_SOLVERS_MPI
                                "    PC_ISOLATION THREAD",
#else
                                "    PC_ISOLATION PROCESS",
                                "    PC_WORKER_TIMEOUT 0",
#endif
                                "    ESHIFT_ATOM false",
                                "    ESHIFT_DBATOM " + dbatom,
                                "    OUTPUT 1",
                                "    BOUTPUT 1",
                                "    QFLUSH 10",
                                "    DIGITS 6",
                                "    DATA",
                                "        ID train"};
  for (const std::string& line : data) r.push_back("        " + line);
  for (const char* line :
       {"    ENDDATA", "    DATA", "        ID val",
        "        DBFILE val.tadah", "    ENDDATA", "    STAGE1",
        "        FIT LINEAR", "        TRAINING train", "        OBJECTIVE",
        "            FORM SUM", "            ENERGY true",
        "            FORCE true", "            STRESS false",
        "            ESIGMA 1", "            FSIGMA 0.1 0",
        "            SSIGMA 0.5 0", "            ENORM ATOM",
        "            LAMBDA 0.1", "            ALPHA 1.0",
        "            BETA 1.0", "        ENDOBJECTIVE", "        SOLVER",
        "            LIB TADAH", "            ALGO CHOLESKY",
        "        ENDSOLVER", "    ENDSTAGE1", "    STAGE2",
        "        FIT CGRID2B (1) 2.3 2.7", "        VALIDATION val",
        "        OBJECTIVE", "            FORM LOSS",
        "            PC_ERMSE 0 1", "            LOSS L2",
        "        ENDOBJECTIVE", "        SOLVER", "            LIB NLOPT",
        "            ALGO LN_SBPLX", "            MAXEVAL 1",
        "        ENDSOLVER", "    ENDSTAGE2", "ENDFITMODE"})
    r.push_back(line);
  return r;
}

}  // namespace

/* Pins: `tadah train -c nested.train` (nested.train the files of
 * write_nfp_potential_fixture, config.tadah, config.hpo and config.val,
 * written as one configuration: one evaluation; config.tadah
 * sets DBFILE db.tadah and VERBOSE 0) writes pot_nfp.tadah whose training
 * record, right above its key lines, is the completed FITMODE block of the
 * run (nested_record()): "DBFILE db.tadah" in the DATA block of the
 * training data, "DBFILE val.tadah" in that of the validation data, the
 * search of the target file in STAGE2 with "VALIDATION val", and "VERBOSE
 * 0" (the configuration's values), then the fit balance table of the
 * evaluation's fit, with no key line of DBFILE, VALIDATION, HPOTARGET or
 * VERBOSE; the
 * header's training dataset line ("#   [1] 3 structs, ..." after
 * "#   Training ") names no db.tadah, which the record names; and `tadah
 * predict -p pot_nfp.tadah -d db.tadah` writes energy.pred byte for byte as
 * with pot_nfp.tadah without its record.
 * Before the fix: best_pot.tadah had no training record, and the header's
 * training dataset line ended with "  db.tadah".
 * Before the opening line was corrected: it
 * read "# --- training record (not read by tadah) ---": record_of finds no
 * record and the record checks fail.
 * Before the search ran as tadah train on one configuration: it was `tadah
 * hpo -c config.tadah --hpotarget config.hpo --validation config.val`, and
 * the record was "DBFILE db.tadah", "VALIDATION config.val", "HPOTARGET
 * config.hpo" and "VERBOSE 0" (the configuration file's and the command
 * line's values). */
TEST_CASE("Subcommand: hpo records the run's DBFILE, --validation, "
          "--hpotarget and VERBOSE in best_pot.tadah's training record",
          "[TadahCLI][solvers][potential-content][training-record]") {
  ScratchCwd cwd("nfp_record");
  write_nfp_potential_fixture();
  {
    std::ofstream os("nested.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train"});
    INFO("train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << best);
  CHECK(record_of(best) ==
        nested_record("0", "false",
                      {"DBFILE db.tadah", "WDBFILE 1",
                       "ZERO_COM_FORCE false"}));
  CHECK(is_balance_table(balance_of(best)));
  CHECK(record_precedes_keys(best));
  for (const char* key : {"DBFILE", "VALIDATION", "HPOTARGET", "VERBOSE"}) {
    INFO("key " << key);
    CHECK(line_tokens(best, key).empty());
  }
  {
    std::istringstream in(best);
    std::string line, after_training;
    bool seen = false;
    while (std::getline(in, line)) {
      if (seen) {
        after_training = line;
        break;
      }
      seen = line.rfind("#   Training ", 0) == 0;
    }
    INFO("the line after the header's Training line: " << after_training);
    CHECK(seen);
    CHECK(after_training.rfind("#   [1] 3 structs, ", 0) == 0);
    CHECK(after_training.find("db.tadah") == std::string::npos);
  }
  std::ofstream("bare.tadah") << without_record(best);
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_nfp.tadah",
                                "-d", "db.tadah"});
    INFO("predict pot_nfp.tadah: status " << p.status << "\n"
                                           << reported(p));
    REQUIRE(p.status == 0);
    std::filesystem::rename("energy.pred", "energy_record.pred");
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "bare.tadah", "-d",
                                "db.tadah"});
    INFO("predict bare.tadah: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
  }
  CHECK_FALSE(slurp("energy.pred").empty());
  CHECK(slurp("energy_record.pred") == slurp("energy.pred"));
}

/* Pins: `tadah hpo -c config.tadah --hpotarget config.hpo --validation
 * config.val` without -v, config.tadah being write_nfp_potential_fixture's
 * without its "VERBOSE 0" line, writes best_pot.tadah whose training record
 * is exactly "DBFILE db.tadah", "VALIDATION config.val" and "HPOTARGET
 * config.hpo": the VERBOSE 1 the run takes is the blueprint default nobody
 * wrote (the hpo task's only record key with a default; run_nfp passes the
 * task's KeyProvenance, whose origin of it is Default), so it is not
 * recorded, and there is no VERBOSE key line either.
 * Before the fix: passes as well (a pin of the provenance rule the HPO
 * CHANGELOG and the Training page state: with NFPTargets built without
 * the provenance, nfp_run_from_startup passing nullptr, the record ends with
 * "VERBOSE 1" and this case fails; the case above sets VERBOSE 0 and
 * passes either way).
 * Before the opening line was corrected: it
 * read "# --- training record (not read by tadah) ---": record_of finds no
 * record and the record check fails.
 * It keeps the form of tadah hpo on the three files: the training record of
 * a nested fit of tadah train, its completed FITMODE block, holds every
 * setting with the value the run used, the VERBOSE 1 that nobody wrote
 * among them (the case above, nested_record()). */
TEST_CASE("Subcommand: hpo leaves the VERBOSE nobody wrote out of "
          "best_pot.tadah's training record",
          "[TadahCLI][solvers][potential-content][training-record]") {
  ScratchCwd cwd("nfp_record_defaults");
  write_nfp_potential_fixture();
  {
    std::istringstream in(slurp("config.tadah"));
    std::ostringstream out;
    bool dropped = false;
    for (std::string l; std::getline(in, l);) {
      if (l == "VERBOSE 0") {
        dropped = true;
        continue;
      }
      out << l << "\n";
    }
    REQUIRE(dropped);
    std::ofstream("config.tadah") << out.str();
  }
  {
    const CliRun r = run_nested({"tadah", "hpo", "-c", "config.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    INFO("hpo: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  const std::string best = slurp("best_pot.tadah");
  INFO("best_pot.tadah:\n" << best);
  CHECK(record_of(best) ==
        std::vector<std::string>{"DBFILE db.tadah", "VALIDATION config.val",
                                 "HPOTARGET config.hpo"});
  CHECK(line_tokens(best, "VERBOSE").empty());
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- [dataset keys]: the keys that prepared the training data -----------
 *
 * A potential's key lines are only what is needed to use the model -- the
 * model's keys, its error scales, the resolved ESHIFT values and LSCALE.
 * EFILTER, FFILTER, ESHIFT_ATOM, ESHIFT_DBATOM, ZERO_COM_FORCE and WDBFILE
 * prepared the training data: tadah writes them into the training record;
 * tadah predict ignores them in a potential (an older one has them as key
 * lines too), so a filter applies to the data predicted only when predict
 * is given it; --no-eshift compares the model with the reference energies
 * as they are; a retrain from a potential (and tadah hpo -c of one) takes
 * none of them from the potential, so it works with any number of
 * datasets. The retired EWEIGHT_TEMP and WDBFILE_AUTO, which prepared the
 * training data of a potential of an earlier version, are no key of a
 * potential tadah writes either: a load of one that has them gives one
 * notice that lists them. */

namespace {

/* weighted_entry() with the energy @p energy instead of -1.0. */
std::string entry_with_energy(const std::string& label,
                              const std::string& energy,
                              const std::string& second_atom,
                              const std::string& f) {
  std::string e = weighted_entry(label, "1 1 1", second_atom, f, "0");
  const std::string from = "\n-1.0\n";
  const std::size_t at = e.find(from);
  REQUIRE(at != std::string::npos);
  return e.replace(at, from.size(), "\n" + energy + "\n");
}

/* The three dimers of retrain_dataset() with the energy @p energy each. */
std::string dimers_with_energy(const std::string& energy) {
  return entry_with_energy("D1", energy, "2.60 0.40 0.30", "0.12") +
         entry_with_energy("D2", energy, "3.10 0.20 0.50", "-0.07") +
         entry_with_energy("D3", energy, "3.70 0.10 0.20", "0.03");
}

/* The pair configuration of retrain_config() (M_BLR BF_Linear, LAMBDA 0.1,
 * OALGO 4) with DBFILE @p dbfile and the lines @p extra. */
std::string dataset_keys_config(const std::string& dbfile,
                                const std::string& extra) {
  return with_line(retrain_config("M_BLR BF_Linear", "LAMBDA 0.1\nOALGO 4\n"),
                   "DBFILE", "DBFILE " + dbfile) +
         extra;
}

/* The FITMODE block, after a blank line, that the writer writes of a
 * retrain from the potential of pair_plain_fit() (FORCE true, LAMBDA 0.1,
 * OALGO 4: ALGO CHOLESKY): @p run, its lines directly in FITMODE
 * (OUTFILE), and @p data, the lines of its DATA block (DBFILE, WDBFILE,
 * EFILTER, ZERO_COM_FORCE), as they stand. */
std::string pair_retrain_block(const std::string& data,
                               const std::string& run = "") {
  return "\n"
         "FITMODE\n" +
         run +
         "    DATA\n" +
         data +
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE true\n"
         "            LAMBDA 0.1\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n"
         "            LIB TADAH\n"
         "            ALGO CHOLESKY\n"
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* The training record of a fit beside pair_retrain_block(), at VERBOSE 1
 * (the default): the completed FITMODE block of the run, OUTFILE @p out,
 * the lines @p data of its DATA block (DBFILE, WDBFILE, EFILTER,
 * ZERO_COM_FORCE, in the order of the block), the potential's FORCE true,
 * LAMBDA 0.1 and ALGO CHOLESKY, and every other setting at its default. */
std::vector<std::string> pair_retrain_record(
    const std::string& out, const std::vector<std::string>& data) {
  std::vector<std::string> r = {"FITMODE",
                                "    STRATEGY SINGLE",
                                "    VERBOSE 1",
                                "    NUMERIC 18",
                                "    OUTFILE " + out,
                                "    AUDIT off",
                                "    AUDIT_SAMPLE 256",
                                "    ESHIFT_ATOM false",
                                "    ESHIFT_DBATOM false",
                                "    DATA"};
  for (const std::string& line : data) r.push_back("        " + line);
  for (const char* line :
       {"    ENDDATA", "    STAGE1", "        FIT LINEAR", "        OBJECTIVE",
        "            FORM SUM", "            ENERGY true",
        "            FORCE true", "            STRESS false",
        "            ESIGMA 1", "            FSIGMA 0.1 0",
        "            SSIGMA 0.5 0", "            ENORM ATOM",
        "            LAMBDA 0.1", "            ALPHA 1.0",
        "            BETA 1.0", "        ENDOBJECTIVE", "        SOLVER",
        "            LIB TADAH", "            ALGO CHOLESKY",
        "        ENDSOLVER", "    ENDSTAGE1", "ENDFITMODE"})
    r.push_back(line);
  return r;
}

/* The training-only dataset keys. */
const char* const kDatasetKeys[] = {"EFILTER",        "FFILTER",
                                    "ESHIFT_ATOM",    "ESHIFT_DBATOM",
                                    "ZERO_COM_FORCE", "WDBFILE"};

/* The keys retired in Tadah! 2.0.0: no potential tadah writes has a line of
 * them. */
const char* const kRetiredKeys[] = {"EWEIGHT", "FWEIGHT", "SWEIGHT",
                                    "WDBFILE_AUTO", "EWEIGHT_TEMP"};

/* The error scales and switches of a fit, settings of the fit that no
 * potential tadah writes has a line of: its training record holds them.
 * (Every potential a fit wrote had a line of each before the key lines
 * became the keys of the architecture alone.) */
const char* const kErrorScaleKeys[] = {"ESIGMA", "FSIGMA", "SSIGMA", "ENORM",
                                       "ENERGY"};

/* The key lines of the six and of the retired EWEIGHT_TEMP and
 * WDBFILE_AUTO with the values of a potential of an earlier version trained
 * with them (as the training configuration set them), in this order. */
const char* const kOlderDatasetKeyLines =
    "EFILTER -0.6 -0.4\nFFILTER 1.0\nZERO_COM_FORCE true\n"
    "ESHIFT_DBATOM true\nEWEIGHT_TEMP 300\nWDBFILE 1 0\nWDBFILE_AUTO 1\n";

/* The lines of @p text that contain @p needle. */
std::size_t count_lines_with(const std::string& text,
                             const std::string& needle) {
  std::istringstream in(text);
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);)
    if (line.find(needle) != std::string::npos) ++n;
  return n;
}

}  // namespace

/* Pins: `tadah train -c config` (DBFILE db.tadah: the three dimers of
 * retrain_dataset(), E/N -0.5 eV and forces of 0.2 eV/A at most; with
 * EFILTER -0.6 -0.4, FFILTER 1.0 and ZERO_COM_FORCE true in its DATA block
 * and ESHIFT_DBATOM true in its FITMODE block, which keep them all) writes
 * pot_single.tadah with no key line of any of
 * the six dataset keys (its ESHIFT line, the shift ESHIFT_DBATOM resolved,
 * stays) or of the retired EWEIGHT, FWEIGHT, SWEIGHT, WDBFILE_AUTO and
 * EWEIGHT_TEMP, no line of ESIGMA, FSIGMA, SSIGMA, ENORM or ENERGY either
 * (settings of the fit: reversed on purpose, it had a line of each), and
 * the training record of the completed block: "FITMODE", ...,
 * "    ESHIFT_DBATOM true", the DATA block of "DBFILE db.tadah", "WDBFILE
 * 1", "EFILTER -0.6 -0.4", "FFILTER 1.0" and "ZERO_COM_FORCE true", ...;
 * `tadah predict
 * -p pot_single.tadah -d pred.tadah -F`, pred.tadah being the three dimers, LOW
 * (E/N -1.5 eV, outside the EFILTER window) and HOT (forces of 8.7 eV/A,
 * above FFILTER), exits 0, predicts all five structures (energy.pred has 5
 * rows) and prints no "Multiple ESHIFT sources" WARNING; with --efilter
 * -0.6 -0.4 --ffilter 1.0 on the predict command line it predicts the
 * three (the filters apply to the data predicted when predict is given
 * them).
 * Before the fix: the four were key lines of pot_single.tadah, with ESHIFT_ATOM
 * false and WDBFILE_AUTO 0 (the blueprint defaults of the train task), and
 * its record was "DBFILE db.tadah", "VERBOSE 0" after the opening line
 * "(not read by tadah)"; predict applied the potential's filters: 3 rows,
 * and the WARNING "Multiple ESHIFT sources set; precedence: explicit > ATOM
 * > DBATOM." (ESHIFT_DBATOM true beside the ESHIFT line). Before the error
 * scales the potential had EWEIGHT, FWEIGHT and SWEIGHT lines and no
 * ESIGMA, FSIGMA, SSIGMA, ENORM or ENERGY line. Before the configuration
 * held its FITMODE block: the record was "DBFILE db.tadah", "EFILTER -0.6
 * -0.4", "FFILTER 1.0", "ESHIFT_DBATOM true", "ZERO_COM_FORCE true",
 * "VERBOSE 0", the keys the run was given. */
TEST_CASE("Subcommand: predict of a potential trained with filters and "
          "ESHIFT_DBATOM predicts every structure it is given",
          "[TadahCLI][predict][dataset-keys][training-record]") {
  ScratchCwd cwd("dataset_keys_predict_new");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config",
                  pair_plain_fit("db.tadah", "", "    ESHIFT_DBATOM true\n",
                                 "        EFILTER -0.6 -0.4\n"
                                 "        FFILTER 1.0\n"
                                 "        ZERO_COM_FORCE true\n"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  // The completed FITMODE block of the configuration.
  CHECK(record_of(pot) == std::vector<std::string>{
                              "FITMODE",
                              "    STRATEGY SINGLE",
                              "    VERBOSE 0",
                              "    NUMERIC 18",
                              "    OUTFILE pot_single.tadah",
                              "    AUDIT off",
                              "    AUDIT_SAMPLE 256",
                              "    ESHIFT_ATOM false",
                              "    ESHIFT_DBATOM true",
                              "    DATA",
                              "        DBFILE db.tadah",
                              "        WDBFILE 1",
                              "        EFILTER -0.6 -0.4",
                              "        FFILTER 1.0",
                              "        ZERO_COM_FORCE true",
                              "    ENDDATA",
                              "    STAGE1",
                              "        FIT LINEAR",
                              "        OBJECTIVE",
                              "            FORM SUM",
                              "            ENERGY true",
                              "            FORCE true",
                              "            STRESS false",
                              "            ESIGMA 1",
                              "            FSIGMA 0.1 0",
                              "            SSIGMA 0.5 0",
                              "            ENORM ATOM",
                              "            LAMBDA 0.1",
                              "            ALPHA 1.0",
                              "            BETA 1.0",
                              "        ENDOBJECTIVE",
                              "        SOLVER",
                              "            LIB TADAH",
                              "            ALGO CHOLESKY",
                              "        ENDSOLVER",
                              "    ENDSTAGE1",
                              "ENDFITMODE"});
  for (const char* key : kDatasetKeys) {
    INFO("key " << key);
    CHECK(line_tokens(pot, key).empty());
  }
  for (const char* key : kRetiredKeys) {
    INFO("key " << key);
    CHECK(line_tokens(pot, key).empty());
  }
  for (const char* key : kErrorScaleKeys) {
    INFO("key " << key);
    CHECK(line_tokens(pot, key).empty());
  }
  // ESHIFT, the element and its value.
  CHECK(line_tokens(pot, "ESHIFT").size() == 3u);

  std::ofstream("pred.tadah")
      << retrain_dataset()
      << entry_with_energy("LOW", "-3.0", "2.60 0.40 0.30", "0.12")
      << weighted_entry("HOT", "1 1 1", "3.10 0.20 0.50", "5.0", "0");
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_single.tadah",
                                "-d", "pred.tadah", "-F"});
    const std::string rep = reported(p);
    INFO("predict: status " << p.status << "\n" << rep);
    REQUIRE(p.status == 0);
    CHECK(predicted_values("energy.pred").size() == 5u);
    CHECK_FALSE(contains(rep, "Multiple ESHIFT sources"));
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_single.tadah",
                                "-d", "pred.tadah", "-F", "--efilter", "-0.6",
                                "-0.4", "--ffilter", "1.0"});
    INFO("predict --efilter --ffilter: status " << p.status << "\n"
                                                << reported(p));
    REQUIRE(p.status == 0);
    CHECK(predicted_values("energy.pred").size() == 3u);
  }
}

/* Pins: old.tadah, the potential of the plain configuration as a potential
 * of an earlier version trained with EFILTER -0.6 -0.4, FFILTER 1.0,
 * ZERO_COM_FORCE true, ESHIFT_DBATOM true, EWEIGHT_TEMP 300, WDBFILE 1 0
 * and WDBFILE_AUTO 1 holds it (no format line, no record, those key lines):
 * `tadah predict -F` refuses it naming tadah upgrade; tadah upgrade writes
 * it, its report naming the retired EWEIGHT_TEMP and WDBFILE_AUTO with
 * their lines; and `tadah predict -F` of the upgraded potential on
 * pred.tadah (the three dimers, LOW and HOT of the case above) writes
 * energy.pred and forces.pred byte for byte as bare.tadah (the potential
 * without its record) does (five structures, the reference energies
 * unshifted: none of those keys is applied to the data predicted). The
 * same key lines in a copy of bare.tadah, which has the format line, are
 * refused at the first of them (EFILTER, a setting of a fit).
 * Before the fix: predict applied old.tadah's EFILTER and FFILTER (3 rows)
 * and its ESHIFT_DBATOM, which fitted a shift to the data predicted and
 * subtracted it from the reference energies: energy.pred differs. Before
 * the error scales the INFO line named EWEIGHT_TEMP 300 and WDBFILE_AUTO 1
 * among the seven, and no notice named them retired. Until every reader
 * held a potential to the lines of its model: predict of old.tadah wrote
 * the energies of bare.tadah, and at -v 2 said in one INFO line that the
 * five keys "prepared the training data of the potential and are not
 * applied to the data predicted", with one notice of the retired keys. */
TEST_CASE("Subcommand: predict ignores the keys that prepared the training "
          "data of an older potential",
          "[TadahCLI][predict][dataset-keys]") {
  ScratchCwd cwd("dataset_keys_predict_old");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config", pair_plain_fit("db.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string bare = without_record(slurp("trained.tadah"));
  std::ofstream("bare.tadah") << bare;
  const std::string earlier = earlier_form(bare);
  std::ofstream("old.tadah") << earlier << kOlderDatasetKeyLines;
  std::ofstream("lined.tadah") << bare << kOlderDatasetKeyLines;
  std::ofstream("pred.tadah")
      << retrain_dataset()
      << entry_with_energy("LOW", "-3.0", "2.60 0.40 0.30", "0.12")
      << weighted_entry("HOT", "1 1 1", "3.10 0.20 0.50", "5.0", "0");
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "bare.tadah", "-d",
                                "pred.tadah", "-F"});
    INFO("predict bare.tadah: status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    std::filesystem::rename("energy.pred", "energy_bare.pred");
    std::filesystem::rename("forces.pred", "forces_bare.pred");
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "lined.tadah", "-d",
                                "pred.tadah", "-F"});
    const std::string rep = reported(p);
    INFO("predict lined.tadah: status " << p.status << "\n" << rep);
    CHECK(p.status == 1);
    CHECK(contains(rep, "Key EFILTER on line " +
                            std::to_string(lines_in(bare) + 1) +
                            " of lined.tadah is not accepted here: EFILTER "
                            "is a setting of a fit, and a potential with the "
                            "line POTENTIAL_FORMAT 1 holds the keys of its "
                            "model alone"));
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "old.tadah", "-d",
                                "pred.tadah", "-F"});
    const std::string rep = reported(p);
    INFO("predict old.tadah: status " << p.status << "\n" << rep);
    CHECK(p.status == 1);
    CHECK(contains(rep, "old.tadah has WEIGHTS and no POTENTIAL_FORMAT line. "
                        "tadah upgrade -p old.tadah -o old.upgraded.tadah "
                        "writes it with the line."));
    CHECK_FALSE(std::filesystem::exists("energy.pred"));
  }
  const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                              "old.upgraded.tadah"});
  INFO("upgrade: status " << u.status << "\n" << reported(u));
  REQUIRE(u.status == 0);
  const std::size_t first = lines_in(earlier);  // EFILTER is line first + 1
  CHECK(contains(u.out, "  EWEIGHT_TEMP 300 (line " +
                            std::to_string(first + 5) +
                            "): a retired key."));
  CHECK(contains(u.out, "  WDBFILE_AUTO 1 (line " +
                            std::to_string(first + 7) +
                            "): a retired key."));
  const CliRun p = run_tadah({"tadah", "predict", "-p", "old.upgraded.tadah",
                              "-d", "pred.tadah", "-F", "-v", "2"});
  const std::string rep = reported(p);
  INFO("predict old.upgraded.tadah: status " << p.status << "\n" << rep);
  REQUIRE(p.status == 0);
  CHECK(predicted_values("energy_bare.pred").size() == 5u);
  CHECK(slurp("energy.pred") == slurp("energy_bare.pred"));
  CHECK(slurp("forces.pred") == slurp("forces_bare.pred"));
  CHECK_FALSE(contains(rep, "Retired key"));
  CHECK_FALSE(contains(rep, "Multiple ESHIFT sources"));
}

/* Pins: `tadah predict --no-eshift -d db.tadah` (the three dimers, E/N -0.5
 * eV) compares the model with the reference energies as they are: the
 * True column of energy.pred is -0.5 for each structure, with
 *   - pot.tadah, trained on db.tadah with ESHIFT_DBATOM true (its ESHIFT
 *     line -0.5), and
 *   - the file that tadah upgrade writes of old.tadah, the potential
 *     trained without a shift as an earlier version wrote it (no format
 *     line, no record) with the key lines "ESHIFT -0.5" and "ESHIFT_DBATOM
 *     true" (tadah predict refuses old.tadah itself, naming tadah upgrade);
 * without --no-eshift the True column of each is 0 (-0.5 - (-0.5)).
 * Before the fix: pot.tadah had ESHIFT_DBATOM true as a key line, and with
 * the ESHIFT removed by --no-eshift the toggle fitted a shift to the data
 * predicted (-0.5 again): the True column of both was 0. */
TEST_CASE("Subcommand: predict --no-eshift compares the model with the "
          "reference energies as they are",
          "[TadahCLI][predict][dataset-keys]") {
  ScratchCwd cwd("dataset_keys_no_eshift");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config",
                  pair_plain_fit("db.tadah", "", "    ESHIFT_DBATOM true\n"));
  write_plain_fit("plain", pair_plain_fit("db.tadah"));
  for (const auto& [cfg, out] :
       {std::pair<std::string, std::string>{"config", "pot.tadah"},
        {"plain", "trained.tadah"}}) {
    const CliRun t = run_tadah({"tadah", "train", "-c", cfg, "-o", out});
    INFO("train " << cfg << ": status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  {
    const std::vector<std::string> eshift =
        line_tokens(slurp("pot.tadah"), "ESHIFT");
    REQUIRE(eshift.size() == 3u);
    CHECK(eshift[1] == "Ta");
    CHECK(std::stod(eshift[2]) == Approx(-0.5).epsilon(1e-12));
  }
  std::ofstream("old.tadah") << earlier_form(slurp("trained.tadah"))
                             << "ESHIFT -0.5\nESHIFT_DBATOM true\n";
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "old.tadah", "-d",
                                "db.tadah", "--no-eshift"});
    INFO("old.tadah: status " << p.status << "\n" << reported(p));
    CHECK(p.status == 1);
    CHECK(contains(reported(p), "old.tadah has WEIGHTS and no "
                                "POTENTIAL_FORMAT line. tadah upgrade -p "
                                "old.tadah -o old.upgraded.tadah writes it "
                                "with the line."));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                                "old.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  for (const char* pot : {"pot.tadah", "old.upgraded.tadah"}) {
    INFO(pot);
    {
      const CliRun p = run_tadah({"tadah", "predict", "-p", pot, "-d",
                                  "db.tadah", "--no-eshift"});
      INFO("--no-eshift: status " << p.status << "\n" << reported(p));
      REQUIRE(p.status == 0);
      const std::vector<double> truth = column_values("energy.pred", 1);
      REQUIRE(truth.size() == 3u);
      for (double t : truth) CHECK(t == Approx(-0.5).margin(1e-12));
    }
    {
      const CliRun p = run_tadah({"tadah", "predict", "-p", pot, "-d",
                                  "db.tadah"});
      INFO("predict: status " << p.status << "\n" << reported(p));
      REQUIRE(p.status == 0);
      const std::vector<double> truth = column_values("energy.pred", 1);
      REQUIRE(truth.size() == 3u);
      for (double t : truth) CHECK(t == Approx(0.0).margin(1e-12));
    }
  }
}

/* Pins: `tadah predict -F -o e.dat` (one file for two outputs) exits 1
 * before it predicts, with one message, "tadah predict writes the energies
 * and the forces (--force): --outfile names 1 file, e.dat, and takes 2, the
 * energy file and the force file, or 3, the energy, force and stress
 * files", no ERROR line before it, and writes no e.dat; `-F -o e.dat f.dat`
 * exits 0 and writes both.
 * Before the fix: an ERROR line "Provide 2 output files: one for energy
 * and one for forces." came first, and the refusal that stopped the run
 * read "Invalid OUTFILE size 1. Expected either 2 for the requested outputs
 * or 3 for the default [energy, force, stress] layout.". */
TEST_CASE("Subcommand: predict -F with one --outfile file is refused in one "
          "message",
          "[TadahCLI][exit-status][predict]") {
  ScratchCwd cwd("predict_outfile_count");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config", pair_plain_fit("db.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_single.tadah",
                                "-d", "db.tadah", "-F", "-o", "e.dat"});
    const std::string rep = reported(p);
    INFO("-o e.dat: status " << p.status << "\n" << rep);
    CHECK(p.status == 1);
    CHECK(contains(rep, "tadah predict writes the energies and the forces "
                        "(--force): --outfile names 1 file, e.dat, and takes "
                        "2, the energy file and the force file, or 3, the "
                        "energy, force and stress files"));
    CHECK_FALSE(contains(rep, "Provide"));
    CHECK_FALSE(contains(rep, "Invalid OUTFILE size"));
    CHECK_FALSE(std::filesystem::exists("e.dat"));
  }
  {
    const CliRun p = run_tadah({"tadah", "predict", "-p", "pot_single.tadah",
                                "-d", "db.tadah", "-F", "-o", "e.dat", "f.dat"});
    INFO("-o e.dat f.dat: status " << p.status << "\n" << reported(p));
    CHECK(p.status == 0);
    CHECK(std::filesystem::exists("e.dat"));
    CHECK(std::filesystem::exists("f.dat"));
  }
}

/* Pins: `tadah predict -F` of pot_single.tadah, trained on db.tadah with LSCALE
 * 1.1 (its LSCALE line), rescales the data predicted by the potential's
 * LSCALE: energy.pred and forces.pred are byte for byte those of the same
 * predict with --lscale 1.1, and the predicted energies differ from those
 * of --no-lscale.
 * Before the fix: predict replaced the potential's LSCALE with 1.0, the
 * predict task's blueprint default (the merge of the potential and the
 * task's context put the task's keys last): the output was that of
 * --no-lscale. */
TEST_CASE("Subcommand: predict applies the LSCALE of the potential",
          "[TadahCLI][predict][dataset-keys][lscale]") {
  ScratchCwd cwd("dataset_keys_lscale");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config", pair_plain_fit("db.tadah", "LSCALE 1.1\n"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  REQUIRE(line_tokens(slurp("pot_single.tadah"), "LSCALE").size() == 2u);
  const auto predict = [](std::vector<std::string> extra,
                          const std::string& tag) {
    std::vector<std::string> args = {"tadah", "predict", "-p",
                                     "pot_single.tadah", "-d", "db.tadah", "-F"};
    args.insert(args.end(), extra.begin(), extra.end());
    const CliRun p = run_tadah(args);
    INFO(tag << ": status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    std::filesystem::rename("energy.pred", "energy_" + tag + ".pred");
    std::filesystem::rename("forces.pred", "forces_" + tag + ".pred");
  };
  predict({}, "default");
  predict({"--lscale", "1.1"}, "lscale");
  predict({"--no-lscale"}, "none");
  CHECK_FALSE(slurp("energy_default.pred").empty());
  CHECK(slurp("energy_default.pred") == slurp("energy_lscale.pred"));
  CHECK(slurp("forces_default.pred") == slurp("forces_lscale.pred"));
  CHECK(predicted_values("energy_default.pred") !=
        predicted_values("energy_none.pred"));
}

/* Pins: a retrain from a potential takes none of the keys that prepared its
 * training data from it, so it works with any number of datasets. The
 * retrains include the potential with CONFIG and hold the FITMODE block of
 * "DBFILE a.tadah b.tadah c.tadah" (c.tadah at E/N -0.45 eV) and of the fit
 * of the potential; those given an option of tadah train, which it refuses,
 * read the configuration that tadah train prints of a copy of the potential
 * as an earlier release wrote it (no format line, no record) with that
 * DBFILE line and the option, once tadah upgrade has written the potential
 * that it includes (train_printed_upgraded()):
 *   - `tadah train -c config` (DBFILE a.tadah b.tadah, the dimers at E/N
 *     -0.5 and -0.55 eV, with WDBFILE 1 0.5, EFILTER -0.7 -0.3 and
 *     ESHIFT_DBATOM true) writes pot_single.tadah (its ESHIFT line e0);
 *   - `tadah train -c retrain.train -o pot2.tadah`, retrain.train including
 *     pot_single.tadah, exits 0; pot2.tadah has the ESHIFT e0 (the model's
 *     energy reference, not re-derived) and the record of its completed
 *     block: the three datasets, "WDBFILE 1 1 1", "OUTFILE pot2.tadah";
 *   - rederive.train, the copy without its ESHIFT line, with
 *     --eshift-dbatom (the line ESHIFT_DBATOM true in the configuration
 *     printed: delete the ESHIFT line and give the run the toggle), gives
 *     pot3.tadah the ESHIFT of a training configuration of the three datasets
 *     with ESHIFT_DBATOM true (pot4.tadah), not e0; rederive_line.train,
 *     which includes the potential without its ESHIFT line and with its own
 *     line "ESHIFT_DBATOM true", is refused at that line, a setting of a
 *     fit that a potential with the format line does not hold; the same
 *     potential as an earlier release wrote it is refused naming tadah
 *     upgrade, and the retrain from the file that tadah upgrade writes of
 *     it (pot7.tadah) reads no ESHIFT_DBATOM of it: pot7.tadah has no
 *     ESHIFT line, and nothing names a line of the potential;
 *   - older.train, which includes old.tadah, pot_single.tadah as an earlier
 *     version wrote it (no format line, no record) with the key lines
 *     "WDBFILE 1 0.5", "EFILTER 5 6" and "ESHIFT_DBATOM true", is refused
 *     naming tadah upgrade (with the format line, at the WDBFILE line); the
 *     retrain from the file that tadah upgrade writes of it exits 0
 *     (pot5.tadah, ESHIFT e0) and names no line of the potential;
 *     old.train, the copy of old.tadah, with --wdbfile 1 1 2 (pot6.tadah;
 *     the configuration that tadah train prints of it, with the line of the
 *     option): the WDBFILE of the option applies and is recorded in the
 *     completed block: "DBFILE a.tadah b.tadah c.tadah", "WDBFILE 1 1 2",
 *     "OUTFILE pot6.tadah".
 * Before the fix: pot_single.tadah had the key lines "WDBFILE 1 0.5", "EFILTER
 * -0.7 -0.3" and "ESHIFT_DBATOM true", and the retrain with three datasets
 * was refused ("WDBFILE size (2) does not match number of datasets (3).",
 * exit 1, after the WARNING "Multiple ESHIFT sources set; precedence:
 * explicit > ATOM > DBATOM."): the REQUIRE stops the case.
 * Before the fix that reads no ESHIFT_ATOM, ESHIFT_DBATOM or UNCERTAINTY
 * line of a potential: the copy's own ESHIFT_DBATOM true, beside no ESHIFT
 * line, was read and derived the shift (the documented way then), so
 * pot7.tadah had an ESHIFT line and no WARNING named the line: those two
 * checks fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --eshift-dbatom on the command line, or an ESHIFT_DBATOM line in a
 * configuration file that includes the potential with CONFIG, to apply it to
 * this run": the check of that WARNING fails.
 * Before the retrains held their FITMODE block: they read the copy of the
 * potential with the DBFILE line, rederive_line.train and old.train with
 * the lines of an earlier version, and the WARNINGs named "the
 * configuration file rederive_line.train" and "the configuration file
 * old.train", with the advice "This run takes its own ESHIFT_DBATOM from
 * --eshift-dbatom on the command line, or from an ESHIFT_DBATOM line in a
 * configuration file that includes the potential with CONFIG"; the record
 * of pot2.tadah was "DBFILE a.tadah b.tadah c.tadah", "OUTFILE pot2.tadah".
 * Until every reader held a potential to the lines of its model: the
 * retrains read the potentials with those lines, with the WARNINGs
 * "tadah train: rederive_line.tadah, which the configuration file
 * rederive_line.train includes with CONFIG, is a potential (it has
 * WEIGHTS): its ESHIFT_DBATOM true prepared the training data of the fit
 * that wrote it, not of this run, and is ignored (...)" and "tadah train:
 * old.tadah, which the configuration file older.train includes with
 * CONFIG, is a potential (it has WEIGHTS): its EFILTER 5 6, ESHIFT_DBATOM
 * true and WDBFILE 1 0.5 prepared ..., and are ignored (...)", with their
 * advice. */
TEST_CASE("Subcommand: train -c retrains a potential on any number of "
          "datasets, with the potential's ESHIFT",
          "[TadahCLI][train][retrain][dataset-keys][training-record]") {
  ScratchCwd cwd("dataset_keys_retrain");
  std::ofstream("a.tadah") << retrain_dataset();
  std::ofstream("b.tadah") << dimers_with_energy("-1.1");
  std::ofstream("c.tadah") << dimers_with_energy("-0.9");
  write_plain_fit("config", pair_plain_fit("a.tadah b.tadah", "",
                                           "    ESHIFT_DBATOM true\n",
                                           "        WDBFILE 1 0.5\n"
                                           "        EFILTER -0.7 -0.3\n"));
  const auto train = [](std::vector<std::string> args) {
    std::vector<std::string> argv = {"tadah", "train"};
    argv.insert(argv.end(), args.begin(), args.end());
    return run_tadah(argv);
  };
  {
    const CliRun t = train({"-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  const std::vector<std::string> e0 = line_tokens(pot, "ESHIFT");
  REQUIRE(e0.size() == 3u);  // ESHIFT, the element and its value
  const std::string datasets = "DBFILE a.tadah b.tadah c.tadah";
  // The FITMODE block of a retrain on the three datasets.
  const std::string block = pair_retrain_block("        " + datasets + "\n");
  write_retrain("retrain.train", "CONFIG pot_single.tadah\n" + block);
  {
    const CliRun t = train({"-c", "retrain.train", "-o", "pot2.tadah"});
    INFO("retrain: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const std::string pot2 = slurp("pot2.tadah");
    INFO("pot2.tadah:\n" << pot2);
    CHECK(line_tokens(pot2, "ESHIFT") == e0);
    CHECK(record_of(pot2) ==
          pair_retrain_record("pot2.tadah", {datasets, "WDBFILE 1 1 1",
                                             "ZERO_COM_FORCE false"}));
  }
  // The copy of the potential with the three datasets, of the runs given an
  // option, as an earlier release wrote it.
  const std::string copy =
      with_line(earlier_form(pot), "DBFILE", "") + datasets + "\n";
  std::ofstream("rederive.train") << with_line(copy, "ESHIFT", "");
  const std::string unshifted = with_line(pot, "ESHIFT", "");
  std::ofstream("rederive_line.tadah")
      << unshifted << "ESHIFT_DBATOM true\n";
  write_retrain("rederive_line.train", "CONFIG rederive_line.tadah\n" + block);
  std::ofstream("old_rederive_line.tadah")
      << earlier_form(unshifted) << "ESHIFT_DBATOM true\n";
  write_retrain("old_rederive_line.train",
                "CONFIG old_rederive_line.tadah\n" + block);
  write_plain_fit("fresh.train",
                  pair_plain_fit("a.tadah b.tadah c.tadah", "",
                                 "    ESHIFT_DBATOM true\n"));
  {
    // The copy, which tadah train refuses with the option: the
    // configuration that it prints, with the line of the option.
    const CliRun t = train_printed_upgraded(
        "rederive.train", {"-o", "pot3.tadah"}, {"--eshift-dbatom"});
    INFO("rederive: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const CliRun f = train({"-c", "fresh.train", "-o", "pot4.tadah"});
    INFO("fresh: status " << f.status << "\n" << reported(f));
    REQUIRE(f.status == 0);
    const std::vector<std::string> e3 =
        line_tokens(slurp("pot3.tadah"), "ESHIFT");
    REQUIRE(e3.size() == 3u);  // ESHIFT, the element and its value
    CHECK(e3 == line_tokens(slurp("pot4.tadah"), "ESHIFT"));
    CHECK(e3 != e0);
  }
  {
    const CliRun t = train({"-c", "rederive_line.train", "-o", "pot7.tadah"});
    const std::string rep = reported(t);
    INFO("rederive_line: status " << t.status << "\n" << rep);
    CHECK(t.status == 1);
    CHECK(contains(rep, "Key ESHIFT_DBATOM on line " +
                            std::to_string(lines_in(unshifted) + 1) +
                            " of rederive_line.tadah (CONFIG on line 1 of "
                            "rederive_line.train) is not accepted here: "
                            "ESHIFT_DBATOM is a setting of a fit, and a "
                            "potential with the line POTENTIAL_FORMAT 1 "
                            "holds the keys of its model alone"));
    CHECK_FALSE(std::filesystem::exists("pot7.tadah"));
  }
  {
    const CliRun t =
        train({"-c", "old_rederive_line.train", "-o", "pot7.tadah"});
    const std::string rep = reported(t);
    INFO("old_rederive_line: status " << t.status << "\n" << rep);
    CHECK(t.status == 1);
    CHECK(contains(rep, "old_rederive_line.tadah (CONFIG on line 1 of "
                        "old_rederive_line.train) has WEIGHTS and no "
                        "POTENTIAL_FORMAT line"));
    CHECK_FALSE(std::filesystem::exists("pot7.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p",
                                "old_rederive_line.tadah", "-o",
                                "old_rederive_line.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  write_retrain("upgraded_line.train",
                "CONFIG old_rederive_line.upgraded.tadah\n" + block);
  {
    const CliRun t = train({"-c", "upgraded_line.train", "-o", "pot7.tadah"});
    const std::string rep = reported(t);
    INFO("upgraded_line: status " << t.status << "\n" << rep);
    REQUIRE(t.status == 0);
    CHECK(line_tokens(slurp("pot7.tadah"), "ESHIFT").empty());
    CHECK_FALSE(contains(rep, "is a potential"));
  }
  const std::string fit_lines =
      "WDBFILE 1 0.5\nEFILTER 5 6\nESHIFT_DBATOM true\n";
  const std::string lined = with_line(without_record(pot), "DBFILE", "");
  std::ofstream("lined.tadah") << lined << fit_lines;
  write_retrain("lined.train", "CONFIG lined.tadah\n" + block);
  {
    const CliRun t = train({"-c", "lined.train", "-o", "pot5.tadah"});
    const std::string rep = reported(t);
    INFO("lined.train: status " << t.status << "\n" << rep);
    CHECK(t.status == 1);
    CHECK(contains(rep, "Key WDBFILE on line " +
                            std::to_string(lines_in(lined) + 1) +
                            " of lined.tadah (CONFIG on line 1 of "
                            "lined.train) is not accepted here: WDBFILE is a "
                            "setting of a fit"));
    CHECK_FALSE(std::filesystem::exists("pot5.tadah"));
  }
  const std::string older =
      with_line(earlier_form(pot), "DBFILE", "") + fit_lines;
  std::ofstream("old.tadah") << older;
  write_retrain("older.train", "CONFIG old.tadah\n" + block);
  {
    const CliRun t = train({"-c", "older.train", "-o", "pot5.tadah"});
    const std::string rep = reported(t);
    INFO("older.train: status " << t.status << "\n" << rep);
    CHECK(t.status == 1);
    CHECK(contains(rep, "old.tadah (CONFIG on line 1 of older.train) has "
                        "WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade "
                        "-p old.tadah -o old.upgraded.tadah writes it with "
                        "the line, and the CONFIG line then names the new "
                        "file."));
    CHECK_FALSE(std::filesystem::exists("pot5.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                                "old.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  write_retrain("upgraded.train", "CONFIG old.upgraded.tadah\n" + block);
  {
    const CliRun t = train({"-c", "upgraded.train", "-o", "pot5.tadah"});
    const std::string rep = reported(t);
    INFO("upgraded.train: status " << t.status << "\n" << rep);
    REQUIRE(t.status == 0);
    CHECK_FALSE(contains(rep, "is a potential"));
    CHECK_FALSE(contains(rep, "Multiple ESHIFT sources"));
    CHECK(line_tokens(slurp("pot5.tadah"), "ESHIFT") == e0);
  }
  // The option, given to a retrain from the copy of the potential with
  // the three datasets.
  std::ofstream("old.train") << older << datasets << "\n";
  {
    const CliRun t = train_printed_upgraded(
        "old.train", {"-o", "pot6.tadah"}, {"--wdbfile", "1", "1", "2"});
    INFO("old.train --wdbfile: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    const std::vector<std::string> record = record_of(slurp("pot6.tadah"));
    for (const std::string& line :
         {"        " + datasets, std::string("        WDBFILE 1 1 2"),
          std::string("    OUTFILE pot6.tadah")})
      CHECK(std::find(record.begin(), record.end(), line) != record.end());
  }
}

/* Pins: a retrain that includes a potential with CONFIG in a configuration
 * file applies the keys that prepare the training data its own lines give,
 * and records them; only the potential's lines of them are not read.
 * pot_single.tadah is `tadah train -c config` (a.tadah b.tadah, WDBFILE 1
 * 0.5); the retrains fit a.tadah b.tadah c.tadah, and each holds the
 * FITMODE block that the writer writes of its lines and of the fit of the
 * potential (FORCE true, LAMBDA 0.1, ALGO CHOLESKY):
 *   - `tadah train -c run.train` ("CONFIG pot_single.tadah", the three
 *     datasets and "WDBFILE 1 0.001 1" in its DATA block, "OUTFILE
 *     pot2.tadah") exits 0 with no WARNING about a potential, and
 *     pot2.tadah has the record of its completed block, of the three
 *     datasets, "WDBFILE 1 0.001 1" and "OUTFILE pot2.tadah", and the
 *     WEIGHTS of `tadah train -c retrain.train --wdbfile 1 0.001 1`
 *     (pot3.tadah; retrain.train: pot_single.tadah as a potential of an
 *     earlier form holds it, no format line or record and the settings of
 *     its fit as key lines, FORCE true, LAMBDA 0.1 and OALGO 4, and the
 *     three datasets, the form of the option, which tadah train refuses:
 *     the configuration that it prints, with the line of the option, once
 *     tadah upgrade has written the potential it includes;
 *     train_printed_upgraded()), which
 *     differ from those of the same file without its
 *     WDBFILE
 *     line (none.train, pot4.tadah);
 *   - `tadah train -c outer.train -o pot6.tadah`, outer.train being run.train
 *     without its OUTFILE line, gives the WEIGHTS of pot2.tadah and the
 *     record of the three datasets, "WDBFILE 1 0.001 1" and "OUTFILE
 *     pot6.tadah";
 *   - `tadah train -c old.train`, old.train being "CONFIG old.tadah" and a
 *     block of "ZERO_COM_FORCE true", the three datasets, "WDBFILE 1 0.001
 *     1" and "EFILTER -0.7 -0.3" in its DATA block, and "OUTFILE pot5.tadah",
 *     old.tadah being pot_single.tadah as an earlier version wrote it (no
 *     format line, no record) with the key lines "WDBFILE 1 0.5", "EFILTER
 *     5 6", "FFILTER 0.001" (it would drop every structure) and
 *     "ZERO_COM_FORCE false", is refused naming tadah upgrade (with the
 *     format line, at the WDBFILE line); the same block including the file
 *     that tadah upgrade writes of old.tadah exits 0, names no line of the
 *     potential, and pot5.tadah's record holds "WDBFILE 1 0.001 1",
 *     "EFILTER -0.7 -0.3" and "ZERO_COM_FORCE true".
 * Before the fix: a key of a configuration with WEIGHTS was applied only
 * when it was a command-line option, and the include mixed the potential's
 * lines with the run's: the WDBFILE of the including file was ignored with
 * the WARNING "... is a potential (it has WEIGHTS): its WDBFILE 1 0.001 1
 * prepared the training data of the fit that wrote it ... Give --wdbfile
 * on the command line ...", so pot2.tadah had the record "DBFILE ...",
 * "OUTFILE pot2.tadah" and the WEIGHTS of pot4.tadah; outer.train's
 * WDBFILE likewise; old.train stopped with "Exceeded capacity for key:
 * EFILTER" (exit 1: the potential's two values were there).
 * Before the fix that states the advice in the impersonal voice: the
 * WARNING of old.train read "Give --ffilter on the command line, or an
 * FFILTER line in old.train, to apply it to this run": the check of that
 * WARNING fails.
 * Before the retrains held their FITMODE block: their lines stood beside
 * the CONFIG line (old.train's ZERO_COM_FORCE above it), the records were
 * the keys the run was given, and the advice of the WARNING was "This run
 * takes its own FFILTER from --ffilter on the command line, or from an
 * FFILTER line in old.train".
 * Until every reader held a potential to the lines of its model: old.train
 * included old.tadah itself, exited 0, and its WARNING named the one line
 * of the potential the run does not give: "tadah train: old.tadah, which
 * the configuration file old.train includes with CONFIG, is a potential (it
 * has WEIGHTS): its FFILTER 0.001 prepared the training data of the fit
 * that wrote it, not of this run, and is ignored (...). This run takes its
 * own FFILTER from an FFILTER line in the DATA block, which opens on line 5
 * of old.train (...)". */
TEST_CASE("Subcommand: a retrain that includes a potential with CONFIG "
          "applies the keys of its own lines that prepare the training data",
          "[TadahCLI][train][retrain][dataset-keys]") {
  ScratchCwd cwd("dataset_keys_task_retrain");
  std::ofstream("a.tadah") << retrain_dataset();
  std::ofstream("b.tadah") << dimers_with_energy("-1.1");
  std::ofstream("c.tadah") << dimers_with_energy("-0.9");
  write_plain_fit("config", pair_plain_fit("a.tadah b.tadah", "", "",
                                           "        WDBFILE 1 0.5\n"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  const std::string datasets = "DBFILE a.tadah b.tadah c.tadah";
  // The lines of the DATA block of the three datasets and "WDBFILE 1 0.001
  // 1".
  const std::string priorities =
      "        " + datasets + "\n        WDBFILE 1 0.001 1\n";
  const auto run_config = [](const std::string& file,
                              const std::string& body) {
    write_retrain(file, body);
    return run_tadah({"tadah", "train", "-c", file});
  };
  {
    const CliRun r = run_config(
        "run.train", "CONFIG pot_single.tadah\n" +
                         pair_retrain_block(priorities,
                                            "    OUTFILE pot2.tadah\n"));
    const std::string rep = reported(r);
    INFO("-c run.train: status " << r.status << "\n" << rep);
    REQUIRE(r.status == 0);
    CHECK_FALSE(contains(rep, "is a potential"));
    const std::string pot2 = slurp("pot2.tadah");
    INFO("pot2.tadah:\n" << pot2);
    CHECK(record_of(pot2) ==
          pair_retrain_record("pot2.tadah", {datasets, "WDBFILE 1 0.001 1",
                                             "ZERO_COM_FORCE false"}));
  }
  {
    const CliRun r = run_config(
        "none.train", "CONFIG pot_single.tadah\n" +
                          pair_retrain_block("        " + datasets + "\n",
                                             "    OUTFILE pot4.tadah\n"));
    INFO("-c none.train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  // The option, given to a retrain from the copy of the potential with the
  // settings of its fit, which an earlier form of the potential held as key
  // lines and the writer reads into the block (a potential holds none), and
  // the three datasets.
  std::ofstream("retrain.train") << earlier_form(pot)
                                 << "FORCE true\nLAMBDA 0.1\nOALGO 4\n"
                                 << datasets << "\n";
  {
    const CliRun t = train_printed_upgraded(
        "retrain.train", {"-o", "pot3.tadah"},
        {"--wdbfile", "1", "0.001", "1"});
    INFO("train -c retrain.train --wdbfile: status " << t.status << "\n"
                                                     << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::vector<std::string> w2 =
      line_tokens(slurp("pot2.tadah"), "WEIGHTS");
  REQUIRE(w2.size() > 1u);
  CHECK(w2 == line_tokens(slurp("pot3.tadah"), "WEIGHTS"));
  CHECK(w2 != line_tokens(slurp("pot4.tadah"), "WEIGHTS"));
  write_retrain("outer.train",
                "CONFIG pot_single.tadah\n" + pair_retrain_block(priorities));
  {
    const CliRun t =
        run_tadah({"tadah", "train", "-c", "outer.train", "-o", "pot6.tadah"});
    const std::string rep = reported(t);
    INFO("train -c outer.train: status " << t.status << "\n" << rep);
    REQUIRE(t.status == 0);
    CHECK_FALSE(contains(rep, "is a potential"));
    const std::string pot6 = slurp("pot6.tadah");
    INFO("pot6.tadah:\n" << pot6);
    CHECK(line_tokens(pot6, "WEIGHTS") == w2);
    CHECK(record_of(pot6) ==
          pair_retrain_record("pot6.tadah", {datasets, "WDBFILE 1 0.001 1",
                                             "ZERO_COM_FORCE false"}));
  }
  const std::string fit_lines =
      "WDBFILE 1 0.5\nEFILTER 5 6\nFFILTER 0.001\nZERO_COM_FORCE false\n";
  const std::string old_block =
      pair_retrain_block("        ZERO_COM_FORCE true\n" + priorities +
                             "        EFILTER -0.7 -0.3\n",
                         "    OUTFILE pot5.tadah\n");
  std::ofstream("lined.tadah") << without_record(pot) << fit_lines;
  {
    const CliRun r = run_config("lined.train", "CONFIG lined.tadah\n" +
                                                   old_block);
    const std::string rep = reported(r);
    INFO("-c lined.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key WDBFILE on line " +
                            std::to_string(lines_in(without_record(pot)) +
                                           1) +
                            " of lined.tadah (CONFIG on line 1 of "
                            "lined.train) is not accepted here: WDBFILE is a "
                            "setting of a fit"));
    CHECK_FALSE(std::filesystem::exists("pot5.tadah"));
  }
  std::ofstream("old.tadah") << earlier_form(pot) << fit_lines;
  {
    const CliRun r = run_config("old.train", "CONFIG old.tadah\n" +
                                                 old_block);
    const std::string rep = reported(r);
    INFO("-c old.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "old.tadah (CONFIG on line 1 of old.train) has "
                        "WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade "
                        "-p old.tadah -o old.upgraded.tadah writes it with "
                        "the line, and the CONFIG line then names the new "
                        "file."));
    CHECK_FALSE(std::filesystem::exists("pot5.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                                "old.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  {
    const CliRun r = run_config("upgraded.train",
                                "CONFIG old.upgraded.tadah\n" + old_block);
    const std::string rep = reported(r);
    INFO("-c upgraded.train: status " << r.status << "\n" << rep);
    REQUIRE(r.status == 0);
    CHECK_FALSE(contains(rep, "is a potential"));
    const std::string pot5 = slurp("pot5.tadah");
    INFO("pot5.tadah:\n" << pot5);
    CHECK(record_of(pot5) ==
          pair_retrain_record("pot5.tadah",
                              {datasets, "WDBFILE 1 0.001 1",
                               "EFILTER -0.7 -0.3", "ZERO_COM_FORCE true"}));
  }
}

/* Pins: `tadah train -c` reads a configuration as the concatenation of its
 * lines, a CONFIG include in place of its line. inc.train is the pair
 * configuration of the [retrain] cases on b.tadah (its line 13 is "BIAS
 * false"):
 *   - run.train "BIAS true", "CONFIG inc.train" exits 1 with "Key BIAS is
 *     set on line 1 of run.train and on line 13 of inc.train (CONFIG on line
 *     2 of run.train): a key of one value is set once in a configuration
 *     file and the files it includes with CONFIG", and writes no potential;
 *   - below.train "CONFIG inc.train", "BIAS true" exits 1 with "Key BIAS is
 *     set on line 13 of inc.train (CONFIG on line 1 of below.train) and on
 *     line 2 of below.train: ...";
 *   - two.train "DBFILE a.tadah", "CONFIG inc.train", "OUTFILE two.tadah",
 *     which tadah train refuses, runs as the configuration that it prints
 *     (train_printed()) and exits 0, and the training record of two.tadah,
 *     its completed block, holds "DBFILE a.tadah" and "DBFILE b.tadah" (both
 *     datasets, in line order), "VERBOSE 0" (inc.train's) and "OUTFILE
 *     two.tadah".
 * Before the fix: run.train trained with the include's BIAS false and
 * below.train with BIAS true (exit 0, a potential written), and two.tadah
 * recorded "DBFILE b.tadah": the include's DBFILE replaced a.tadah without
 * a message.
 * Its configurations keep the form without a FITMODE block: they include a
 * configuration, not a potential, and the writer writes the lines of an
 * included configuration in place of its CONFIG line, so its text would hold
 * no include. The refusals of a key set twice are those of the parse, which
 * come before the refusal of a configuration without the block. */
TEST_CASE("Subcommand: train -c reads a CONFIG include in place of its line: "
          "a key of one value set twice is refused, DBFILE lines add up",
          "[TadahCLI][train][config-include]") {
  ScratchCwd cwd("config_includes");
  std::ofstream("a.tadah") << retrain_dataset();
  std::ofstream("b.tadah") << dimers_with_energy("-1.1");
  std::ofstream("inc.train") << dataset_keys_config("b.tadah", "");
  const std::string once =
      ": a key of one value is set once in a configuration file and the "
      "files it includes with CONFIG";
  {
    std::ofstream("run.train") << "BIAS true\nCONFIG inc.train\n";
    const CliRun r = run_tadah({"tadah", "train", "-c", "run.train"});
    const std::string rep = reported(r);
    INFO("-c run.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key BIAS is set on line 1 of run.train and on line "
                        "13 of inc.train (CONFIG on line 2 of run.train)" +
                            once));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }
  {
    std::ofstream("below.train") << "CONFIG inc.train\nBIAS true\n";
    const CliRun r = run_tadah({"tadah", "train", "-c", "below.train"});
    const std::string rep = reported(r);
    INFO("-c below.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key BIAS is set on line 13 of inc.train (CONFIG on "
                        "line 1 of below.train) and on line 2 of below.train" +
                            once));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }
  std::ofstream("two.train") << "DBFILE a.tadah\nCONFIG inc.train\n"
                                "OUTFILE two.tadah\n";
  const CliRun r = train_printed("two.train");
  INFO("-c two.train: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  const std::string two = slurp("two.tadah");
  INFO("two.tadah:\n" << two);
  const std::vector<std::string> record = record_of(two);
  for (const char* line : {"    VERBOSE 0", "    OUTFILE two.tadah"})
    CHECK(std::find(record.begin(), record.end(), line) != record.end());
  const auto a = std::find(record.begin(), record.end(),
                           "        DBFILE a.tadah");
  CHECK(a != record.end());
  CHECK(std::find(a, record.end(), "        DBFILE b.tadah") != record.end());
}

/* A retrain that includes a potential with CONFIG reads a line of the
 * including file of a key the potential's own lines set as a second line
 * of that key. pot_single.tadah is `tadah train` of the pair configuration
 * of the [retrain] cases on a.tadah (D2_BP, one descriptor; RCUT2B 4.5 on
 * line <r>, BIAS false, MODEL M_BLR BF_Linear); each retrain holds, below
 * its lines, the FITMODE block that the writer writes of "CONFIG
 * pot_single.tadah", "DBFILE a.tadah" and its OUTFILE line:
 *   - bias.train "BIAS true", "CONFIG pot_single.tadah"
 *     exits 1 with "Key BIAS is set on line 1 of bias.train and on line <n>
 *     of pot_single.tadah (CONFIG on line 2 of bias.train): a key of one
 *     value is set once in a configuration file and the files it includes
 *     with CONFIG; a potential's value is changed by editing its line in a
 *     copy of the potential (the Training page of the documentation,
 *     Retraining from a potential)", <n> the line of BIAS in the potential,
 *     and writes no potential;
 *   - model.train "CONFIG pot_single.tadah", "MODEL M_BLR BF_Linear" exits
 *     1 with "Too many values for key MODEL on line 2 of
 *     model.train: MODEL takes at most 3, and its lines read so far give 4,
 *     with line <m> of pot_single.tadah (CONFIG on line 1 of model.train)
 *     before it; a potential's value is changed ...", <m> the line of MODEL;
 *   - larger.train "RCUT2B 5.0", "CONFIG pot_single.tadah", OUTFILE
 *     larger.tadah in its block, exits 1 with "TYPE2B names 1
 *     descriptor (D2_BP) but RCUT2B has 2 values, set on line 1 of
 *     larger.train and on line <r> of pot_single.tadah (CONFIG on line 2 of
 *     larger.train): each descriptor takes one RCUT2B value, in the order of
 *     the TYPE2B lines" and writes no potential: the line is read as one of
 *     a training configuration;
 *   - smaller.train "CONFIG pot_single.tadah", "RCUT2B 4.0", OUTFILE
 *     smaller.tadah in its block, exits 1 with "... set on line <r> of
 *     pot_single.tadah (CONFIG on line 1 of smaller.train) and on line 2 of
 *     smaller.train: ..." and writes no potential.
 * Before the fix: larger.train exited 0 with "WARNING: Part of RCUT2B (4.5)
 * is ignored: TYPE2B D2_BP takes one RCUT2B value, and its cutoff is the
 * largest, 5.0; the potential works unchanged with RCUT2B 5.0 alone" and
 * wrote RCUT2B 5 (the largest cutoff was the model's), and smaller.train
 * exited 0 with the potential's RCUT2B 4.5, the line ignored with a
 * WARNING. Until the refusals of the parser named the lines of the key
 * before a line and the way to change a potential's value, the BIAS
 * refusal ended at the rule and the MODEL one at "... read so far give 4".
 * Before the retrains held their FITMODE block: each had the line "DBFILE
 * a.tadah" below its CONFIG line, and its OUTFILE line (model.train: the
 * MODEL line on line 3; smaller.train: the RCUT2B line on line 3).
 */
TEST_CASE("Subcommand: a retrain that includes a potential with CONFIG reads "
          "a line of the potential's keys as a second line: BIAS, MODEL and "
          "RCUT2B refused",
          "[TadahCLI][train][retrain][config-include]") {
  ScratchCwd cwd("config_include_retrain_keys");
  std::ofstream("a.tadah") << retrain_dataset();
  write_plain_fit("config", pair_plain_fit("a.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  const std::vector<std::string> rcut = line_tokens(pot, "RCUT2B");
  REQUIRE(rcut.size() == 2u);
  // the number of the line of @p key in pot_single.tadah
  const auto line_of = [&pot](const std::string& key) {
    std::istringstream in(pot);
    std::size_t n = 0, at = 0;
    for (std::string l; std::getline(in, l);) {
      ++n;
      std::istringstream ls(l);
      std::string k;
      if (ls >> k && k == key) at = n;
    }
    return at;
  };
  const std::size_t bias_line = line_of("BIAS");
  REQUIRE(bias_line > 0u);
  const std::size_t model_line = line_of("MODEL");
  REQUIRE(model_line > 0u);
  const std::string copy_advice =
      "; a potential's value is changed by editing its line in a copy of the "
      "potential (the Training page of the documentation, Retraining from a "
      "potential)";
  // The FITMODE block that the writer writes of "CONFIG pot_single.tadah",
  // "DBFILE a.tadah" and "OUTFILE @p out": the FORCE true, LAMBDA 0.1 and
  // OALGO 4 (ALGO CHOLESKY) of the potential.
  const auto block = [](const std::string& out) {
    return "\n"
           "FITMODE\n"
           "    OUTFILE " + out + "\n"
           "    DATA\n"
           "        DBFILE a.tadah\n"
           "    ENDDATA\n"
           "    STAGE1\n" +
           objective_lines("            FORCE true\n"
                           "            LAMBDA 0.1\n") +
           "        SOLVER\n"
           "            LIB TADAH\n"
           "            ALGO CHOLESKY\n"
           "        ENDSOLVER\n"
           "    ENDSTAGE1\n"
           "ENDFITMODE\n";
  };
  const auto run_config = [](const std::string& file,
                             const std::string& body) {
    write_retrain(file, body);
    return run_tadah({"tadah", "train", "-c", file});
  };
  {
    const CliRun r = run_config(
        "bias.train",
        "BIAS true\nCONFIG pot_single.tadah\n" + block("bias.tadah"));
    const std::string rep = reported(r);
    INFO("-c bias.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key BIAS is set on line 1 of bias.train and on line " +
                            std::to_string(bias_line) +
                            " of pot_single.tadah (CONFIG on line 2 of "
                            "bias.train): a key of one value is set once in a "
                            "configuration file and the files it includes "
                            "with CONFIG" + copy_advice));
    CHECK_FALSE(std::filesystem::exists("bias.tadah"));
  }
  {
    const CliRun r = run_config("model.train",
                                "CONFIG pot_single.tadah\n"
                                "MODEL M_BLR BF_Linear\n" +
                                    block("model.tadah"));
    const std::string rep = reported(r);
    INFO("-c model.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Too many values for key MODEL on line 2 of "
                        "model.train: MODEL takes at most 3, and its lines "
                        "read so far give 4, with line " +
                            std::to_string(model_line) +
                            " of pot_single.tadah (CONFIG on line 1 of "
                            "model.train) before it" + copy_advice));
    CHECK_FALSE(std::filesystem::exists("model.tadah"));
  }
  const std::size_t rcut_line = line_of("RCUT2B");
  REQUIRE(rcut_line > 0u);
  const std::string pot_rcut =
      "line " + std::to_string(rcut_line) + " of pot_single.tadah";
  const std::string counts =
      "TYPE2B names 1 descriptor (D2_BP) but RCUT2B has 2 values, set on ";
  const std::string one =
      ": each descriptor takes one RCUT2B value, in the order of the TYPE2B "
      "lines";
  {
    const CliRun r = run_config(
        "larger.train",
        "RCUT2B 5.0\nCONFIG pot_single.tadah\n" + block("larger.tadah"));
    const std::string rep = reported(r);
    INFO("-c larger.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, counts + "line 1 of larger.train and on " + pot_rcut +
                            " (CONFIG on line 2 of larger.train)" + one));
    CHECK_FALSE(std::filesystem::exists("larger.tadah"));
  }
  {
    const CliRun r = run_config(
        "smaller.train",
        "CONFIG pot_single.tadah\nRCUT2B 4.0\n" + block("smaller.tadah"));
    const std::string rep = reported(r);
    INFO("-c smaller.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, counts + pot_rcut +
                            " (CONFIG on line 1 of smaller.train) and on line "
                            "2 of smaller.train" + one));
    CHECK_FALSE(std::filesystem::exists("smaller.tadah"));
  }
}

/* A configuration file of a command that writes one file takes one
 * OUTFILE value, as the option -o does, over its lines and the files they
 * include with CONFIG. inc.train is the pair configuration of the
 * [retrain] cases on b.tadah with "OUTFILE b_out.tadah" on its last line,
 * <o>; plain.train is that configuration without it:
 *   - out.train "OUTFILE a_out.tadah", "CONFIG inc.train": `tadah train -c`
 *     exits 1 with "Key OUTFILE is set on line 1 of out.train and on line
 *     <o> of inc.train (CONFIG on line 2 of out.train): a key of one value
 *     is set once in a configuration file and the files it includes with
 *     CONFIG" and writes neither file;
 *   - one.train "OUTFILE a_out.tadah b_out.tadah", "CONFIG plain.train":
 *     `tadah train -c` exits 1 with "Too many values for key OUTFILE on line
 *     1 of one.train: OUTFILE of tadah train takes at most 1, and its lines
 *     read so far give 2" and writes neither file.
 * Before the fix: each run exited 0 and wrote a_out.tadah, b_out.tadah
 * ignored without a message (Tadah! 1.5.0 wrote b_out.tadah for out.train:
 * the include replaced the line above it). `tadah analysis suggest_bounds
 * -c one.train` was checked here as well ("... OUTFILE of tadah analysis
 * suggest_bounds takes at most 1, ...") until its -c needed -o, so that
 * its configuration refuses an OUTFILE line (the case of
 * [suggest_bounds_outfile]). */
TEST_CASE("Subcommand: a configuration file takes one OUTFILE value over "
          "its CONFIG includes",
          "[TadahCLI][train][config-include]") {
  ScratchCwd cwd("config_include_outfile");
  std::ofstream("b.tadah") << dimers_with_energy("-1.1");
  const std::string plain = dataset_keys_config("b.tadah", "");
  std::ofstream("plain.train") << plain;
  std::ofstream("inc.train") << plain << "OUTFILE b_out.tadah\n";
  const std::size_t o = lines_in(plain) + 1;
  {
    std::ofstream("out.train") << "OUTFILE a_out.tadah\nCONFIG inc.train\n";
    const CliRun r = run_tadah({"tadah", "train", "-c", "out.train"});
    const std::string rep = reported(r);
    INFO("-c out.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key OUTFILE is set on line 1 of out.train and on "
                        "line " + std::to_string(o) +
                            " of inc.train (CONFIG on line 2 of out.train): a "
                            "key of one value is set once in a configuration "
                            "file and the files it includes with CONFIG"));
    CHECK_FALSE(std::filesystem::exists("a_out.tadah"));
    CHECK_FALSE(std::filesystem::exists("b_out.tadah"));
  }
  std::ofstream("one.train")
      << "OUTFILE a_out.tadah b_out.tadah\nCONFIG plain.train\n";
  for (const std::vector<std::string> command :
       {std::vector<std::string>{"train"}}) {
    std::vector<std::string> args{"tadah"};
    std::string words = "tadah";
    for (const std::string& w : command) {
      args.push_back(w);
      words += " " + w;
    }
    args.insert(args.end(), {"-c", "one.train"});
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(words << " -c one.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Too many values for key OUTFILE on line 1 of "
                        "one.train: OUTFILE of " + words +
                            " takes at most 1, and its lines read so far "
                            "give 2"));
    CHECK_FALSE(std::filesystem::exists("a_out.tadah"));
    CHECK_FALSE(std::filesystem::exists("b_out.tadah"));
  }
}

/* Pins: the example of the Quick Start (Config File). common.train has
 * "DBFILE eos.tadahdb", "BIAS false"; run.train "CONFIG common.train",
 * "DBFILE elastic.tadahdb", "BIAS true": `tadah train -c run.train` exits 1
 * with the message the page quotes, "Key BIAS is set on line 2 of
 * common.train (CONFIG on line 1 of run.train) and on line 3 of run.train:
 * a key of one value is set once in a configuration file and the files it
 * includes with CONFIG". An unknown key of an included file is named with
 * the CONFIG line that includes it: wrong.train "BIAS false", "CONFIG
 * bad.train", bad.train "FOOBAR 1", "Invalid key FOOBAR on line 1 of
 * bad.train (CONFIG on line 2 of wrong.train) (closest key: ".
 * Before the fix: the first passes as well; the second named bad.train
 * alone ("Invalid key FOOBAR on line 1 of bad.train (closest key: "). */
TEST_CASE("Subcommand: train -c names the lines of a key set twice and the "
          "CONFIG line of an included line, as the Quick Start shows",
          "[TadahCLI][train][config-include]") {
  ScratchCwd cwd("config_include_quickstart");
  std::ofstream("common.train") << "DBFILE eos.tadahdb\nBIAS false\n";
  std::ofstream("run.train")
      << "CONFIG common.train\nDBFILE elastic.tadahdb\nBIAS true\n";
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "run.train"});
    const std::string rep = reported(r);
    INFO("-c run.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key BIAS is set on line 2 of common.train (CONFIG on "
                        "line 1 of run.train) and on line 3 of run.train: a "
                        "key of one value is set once in a configuration "
                        "file and the files it includes with CONFIG"));
  }
  std::ofstream("bad.train") << "FOOBAR 1\n";
  std::ofstream("wrong.train") << "BIAS false\nCONFIG bad.train\n";
  const CliRun r = run_tadah({"tadah", "train", "-c", "wrong.train"});
  const std::string rep = reported(r);
  INFO("-c wrong.train: status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "Invalid key FOOBAR on line 1 of bad.train (CONFIG on "
                      "line 2 of wrong.train) (closest key: "));
}

/* Pins: `tadah predict -F --zero-com-force` zeroes the net reference force
 * of each structure predicted: pot_single.tadah trained on db.tadah (the three
 * dimers, both atoms of each with the force f f f, so the net force is 2f
 * per component); the True column of forces.pred is 0 everywhere with
 * --zero-com-force and not without it, and the predicted column is the
 * same in both runs (the option changes the reference forces, not the
 * model).
 * Before the fix: passes as well (a pin: ZERO_COM_FORCE is an option of
 * tadah predict; a removal of every key that prepared the training data
 * from predict's merged context makes it fail). */
TEST_CASE("Subcommand: predict --zero-com-force zeroes the net reference "
          "force of the data predicted",
          "[TadahCLI][predict][dataset-keys]") {
  ScratchCwd cwd("dataset_keys_zero_com_force");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config", pair_plain_fit("db.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const auto forces = [](std::vector<std::string> extra,
                         const std::string& tag) {
    std::vector<std::string> args = {"tadah", "predict", "-p",
                                     "pot_single.tadah", "-d", "db.tadah", "-F"};
    args.insert(args.end(), extra.begin(), extra.end());
    const CliRun p = run_tadah(args);
    INFO(tag << ": status " << p.status << "\n" << reported(p));
    REQUIRE(p.status == 0);
    std::filesystem::rename("forces.pred", "forces_" + tag + ".pred");
  };
  forces({}, "plain");
  forces({"--zero-com-force"}, "zeroed");
  const std::vector<double> plain = column_values("forces_plain.pred", 1);
  const std::vector<double> zeroed = column_values("forces_zeroed.pred", 1);
  REQUIRE(plain.size() == 18u);  // 3 structures x 2 atoms x 3 components
  REQUIRE(zeroed.size() == plain.size());
  CHECK(std::any_of(plain.begin(), plain.end(),
                    [](double f) { return f != 0.0; }));
  for (double f : zeroed) CHECK(f == Approx(0.0).margin(1e-12));
  CHECK(column_values("forces_plain.pred", 2) ==
        column_values("forces_zeroed.pred", 2));
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train -c keys.train` (keys.train the files of
 * write_nfp_potential_fixture written as one configuration, config.tadah
 * with EFILTER -0.6
 * -0.4, ESHIFT_DBATOM true and WDBFILE 1 added) writes pot_nfp.tadah with
 * no key line of the three, its ESHIFT line (resolved on the training
 * data), no line of the error scales and switches (settings of the fit:
 * reversed on purpose, it had a line of each), and the training record of
 * its completed FITMODE block
 * (nested_record()): "ESHIFT_DBATOM true" directly in FITMODE, "WDBFILE 1"
 * and "EFILTER -0.6 -0.4" in the DATA block of the training data, and
 * "VERBOSE 0"; and `tadah train -c seed.train`, the
 * configuration that the writer writes of `tadah hpo -c seed.tadah
 * --hpotarget config.hpo --validation config.val` (a CONFIG line of
 * seed.tadah beside the FITMODE block of the search), seed.tadah
 * being the potential `tadah train -c config.train` writes
 * (write_nfp_potential_plain_fit: the fixture's own config.tadah with its
 * FITMODE block) as an earlier version wrote it (no format line, no
 * record), with the key lines "WDBFILE 1 1" (two values, one dataset) and
 * "EFILTER 5 6" (it drops every structure) and "DBFILE db.tadah", is
 * refused naming tadah upgrade (with the format line, at the WDBFILE line);
 * the same configuration including the file that tadah upgrade writes of
 * seed.tadah exits 0 with pot_nfp.tadah, its journal (train.log) naming no
 * line of the potential.
 * Before the fix: the three were key lines of best_pot.tadah (with
 * ESHIFT_ATOM false, WDBFILE_AUTO 0 and ZERO_COM_FORCE false, the hpo
 * task's defaults) and its record, after the opening line "(not read by
 * tadah)", listed DBFILE, VALIDATION, HPOTARGET and VERBOSE alone; the
 * seed's WDBFILE and EFILTER applied to the run's training data, and the
 * run was refused at startup ("NfpStrategy error: WDBFILE size (2) does not
 * match number of datasets (1).", exit 1).
 * Before the first search ran as tadah train on one configuration: it was
 * `tadah hpo -c keys.tadah --hpotarget config.hpo --validation config.val`,
 * keys.tadah being config.tadah with the three lines, and the record was
 * "DBFILE db.tadah", "EFILTER -0.6 -0.4", "ESHIFT_DBATOM true", "WDBFILE
 * 1", "VALIDATION config.val", "HPOTARGET config.hpo", "VERBOSE 0".
 * `tadah hpo -c seed.tadah --hpotarget config.hpo --validation config.val`,
 * after the run of seed.train, exits 0, writes best_pot.tadah and gives the
 * WARNING "tadah hpo: the configuration file seed.tadah is a potential (it
 * has WEIGHTS): its EFILTER 5 6 and WDBFILE 1 1 prepared the training data
 * of the fit that wrote it ..." (the parse of the retired command reads a
 * potential of an earlier release as it did); with the format line, the
 * seed is refused at its WDBFILE line.
 * Until every reader held a potential to the lines of its model: the
 * seed.train of the potential with the format line and those lines exited
 * 0, with the WARNING "tadah train: seed.tadah, which the configuration
 * file seed.train includes with CONFIG, is a potential (it has WEIGHTS):
 * its EFILTER 5 6 and WDBFILE 1 1 prepared the training data of the fit
 * that wrote it, not of this run, and are ignored (...)". */
TEST_CASE("Subcommand: hpo keeps the keys that prepared the training data in "
          "best_pot.tadah's record and ignores those of a -c potential",
          "[TadahCLI][solvers][dataset-keys][training-record]") {
  ScratchCwd cwd("dataset_keys_nfp");
  write_nfp_potential_fixture();
  {
    std::ofstream os("keys.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    ESHIFT_DBATOM true\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "        EFILTER -0.6 -0.4\n"
          "        WDBFILE 1\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "keys.train"});
    INFO("train -c keys.train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  {
    const std::string best = slurp("pot_nfp.tadah");
    INFO("pot_nfp.tadah:\n" << best);
    CHECK(record_of(best) ==
          nested_record("0", "true",
                        {"DBFILE db.tadah", "WDBFILE 1", "EFILTER -0.6 -0.4",
                         "ZERO_COM_FORCE false"}));
    for (const char* key : kDatasetKeys) {
      INFO("key " << key);
      CHECK(line_tokens(best, key).empty());
    }
    for (const char* key : kRetiredKeys) {
      INFO("key " << key);
      CHECK(line_tokens(best, key).empty());
    }
    for (const char* key : kErrorScaleKeys) {
      INFO("key " << key);
      CHECK(line_tokens(best, key).empty());
    }
    CHECK(line_tokens(best, "ESHIFT").size() == 3u);
  }
  for (const char* f : {"pot_nfp.tadah", "train.log"})
    std::filesystem::remove(f);
  write_nfp_potential_plain_fit();
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string lines = "WDBFILE 1 1\nEFILTER 5 6\nDBFILE db.tadah\n";
  const std::string bare = without_record(slurp("trained.tadah"));
  std::ofstream("lined.tadah") << bare << lines;
  std::ofstream("seed.tadah") << earlier_form(bare) << lines;
  // The configuration of the search that includes the potential @p pot.
  const auto write_seed_train = [](const std::string& file,
                                   const std::string& pot) {
    std::ofstream os(file);
    os << "CONFIG " << pot << "\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  };
  {
    write_seed_train("lined.train", "lined.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "lined.train"});
    INFO("train -c lined.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "Key WDBFILE on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah (CONFIG on line 1 of "
                                    "lined.train) is not accepted here: "
                                    "WDBFILE is a setting of a fit"));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    const CliRun h = run_nested({"tadah", "hpo", "-c", "lined.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    INFO("hpo -c lined.tadah: status " << h.status << "\n" << reported(h));
    CHECK(h.status == 1);
    CHECK(contains(reported(h), "Key WDBFILE on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah is not accepted here"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    write_seed_train("seed.train", "seed.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "seed.train"});
    INFO("train -c seed.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "seed.tadah (CONFIG on line 1 of seed.train) "
                                "has WEIGHTS and no POTENTIAL_FORMAT line. "
                                "tadah upgrade -p seed.tadah -o "
                                "seed.upgraded.tadah writes it with the "
                                "line, and the CONFIG line then names the "
                                "new file."));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "seed.tadah", "-o",
                                "seed.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  write_seed_train("upgraded.train", "seed.upgraded.tadah");
  const CliRun nested = run_tadah({"tadah", "train", "-c", "upgraded.train"});
  INFO("train -c upgraded.train: status " << nested.status << "\n"
                                          << reported(nested));
  REQUIRE(nested.status == 0);
  CHECK(std::filesystem::exists("pot_nfp.tadah"));
  const std::string nested_journal = slurp("train.log");
  INFO("train.log:\n" << nested_journal);
  CHECK_FALSE(contains(nested_journal, "is a potential (it has WEIGHTS)"));
  // The files of the nested fit: the run of tadah hpo below writes its
  // own.
  std::filesystem::remove("pot_nfp.tadah");
  std::filesystem::remove("train.log");
  const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  INFO("hpo -c seed.tadah: status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(std::filesystem::exists("best_pot.tadah"));
  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  CHECK(contains(journal, "tadah hpo: the configuration file seed.tadah is "
                          "a potential (it has WEIGHTS): its EFILTER 5 6 and "
                          "WDBFILE 1 1 prepared the training data of the fit "
                          "that wrote it"));
}

/* Pins: `tadah train -c seed.train`, the configuration that the writer
 * writes of `tadah hpo -c seed.tadah --hpotarget config.hpo --validation
 * config.val` (write_nfp_potential_fixture; a CONFIG line of seed.tadah
 * beside the FITMODE block of the search), seed.tadah being the potential
 * `tadah train -c config.train` writes (write_nfp_potential_plain_fit; no
 * ESHIFT line) as an earlier version wrote it (no format line, no record),
 * with the key lines "ESHIFT_ATOM false" and "ESHIFT_DBATOM true" and
 * "DBFILE db.tadah", is refused naming tadah upgrade (with the format
 * line, at the ESHIFT_ATOM line, by tadah train and by tadah hpo); the same
 * configuration including the file that tadah upgrade writes of it exits
 * 0, and neither toggle is read: pot_nfp.tadah has no ESHIFT line (no
 * shift is derived from the run's data), its training record is the
 * completed FITMODE block of the run (nested_record()), of "ESHIFT_ATOM
 * false" and "ESHIFT_DBATOM false", and its journal names no line of the
 * potential.
 * Before the fix: the toggles of a potential without an ESHIFT line were
 * read: ESHIFT_DBATOM derived a shift (best_pot.tadah had an ESHIFT line),
 * the record listed "ESHIFT_ATOM false" and "ESHIFT_DBATOM true" as the
 * run's, and no WARNING named the toggle: the ESHIFT, record and WARNING
 * checks fail.
 * Before the fix that states the advice in the impersonal voice: the journal
 * read "Give --eshift-dbatom on the command line, or an ESHIFT_DBATOM line in
 * a configuration file that includes the potential with CONFIG, to apply it
 * to this run": the journal check fails.
 * `tadah hpo -c seed.tadah --hpotarget config.hpo --validation config.val`
 * of the same files, after it, exits 0 as well (the parse of the retired
 * command reads a potential of an earlier release as it did): no ESHIFT
 * line, the record "DBFILE db.tadah", "VALIDATION config.val", "HPOTARGET
 * config.hpo", and the WARNING "tadah hpo: the configuration file
 * seed.tadah is a potential (it has WEIGHTS): its ESHIFT_DBATOM true ...
 * This run takes its own ESHIFT_DBATOM from --eshift-dbatom on the command
 * line, or from an ESHIFT_DBATOM line in a configuration file that
 * includes the potential with CONFIG ...".
 * Until every reader held a potential to the lines of its model:
 * seed.train included the potential with the format line and the toggles
 * and exited 0 with the WARNING "tadah train: seed.tadah, which the
 * configuration file seed.train includes with CONFIG, is a potential (it
 * has WEIGHTS): its ESHIFT_DBATOM true prepared the training data of the
 * fit that wrote it, not of this run, and is ignored (...). This run takes
 * its own ESHIFT_DBATOM from an ESHIFT_DBATOM line directly in FITMODE,
 * which opens on line 3 of seed.train (...)." */
TEST_CASE("Subcommand: hpo -c reads no ESHIFT_ATOM or ESHIFT_DBATOM line of "
          "a seed potential",
          "[TadahCLI][solvers][dataset-keys][training-record]") {
  ScratchCwd cwd("dataset_keys_nfp_seed_toggles");
  write_nfp_potential_fixture();
  write_nfp_potential_plain_fit();
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string trained = slurp("trained.tadah");
  REQUIRE(line_tokens(trained, "ESHIFT").empty());
  const std::string toggles =
      "ESHIFT_ATOM false\nESHIFT_DBATOM true\nDBFILE db.tadah\n";
  const std::string bare = without_record(trained);
  std::ofstream("lined.tadah") << bare << toggles;
  std::ofstream("seed.tadah") << earlier_form(bare) << toggles;
  // The configuration of the search that includes the potential @p pot.
  const auto write_seed_train = [](const std::string& file,
                                   const std::string& pot) {
    std::ofstream os(file);
    os << "CONFIG " << pot << "\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  };
  const std::string at_line = "Key ESHIFT_ATOM on line " +
                              std::to_string(lines_in(bare) + 1) +
                              " of lined.tadah";
  {
    write_seed_train("lined.train", "lined.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "lined.train"});
    INFO("train -c lined.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), at_line + " (CONFIG on line 1 of "
                                          "lined.train) is not accepted "
                                          "here: ESHIFT_ATOM is a setting of "
                                          "a fit"));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    const CliRun h = run_nested({"tadah", "hpo", "-c", "lined.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    INFO("hpo -c lined.tadah: status " << h.status << "\n" << reported(h));
    CHECK(h.status == 1);
    CHECK(contains(reported(h), at_line + " is not accepted here"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    write_seed_train("seed.train", "seed.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "seed.train"});
    INFO("train -c seed.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "seed.tadah (CONFIG on line 1 of seed.train) "
                                "has WEIGHTS and no POTENTIAL_FORMAT line"));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "seed.tadah", "-o",
                                "seed.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  std::filesystem::remove("train.log");
  write_seed_train("upgraded.train", "seed.upgraded.tadah");
  const CliRun nested = run_tadah({"tadah", "train", "-c", "upgraded.train"});
  const std::string nested_rep = reported(nested);
  INFO("train -c upgraded.train: status " << nested.status << "\n"
                                          << nested_rep);
  REQUIRE(nested.status == 0);
  const std::string nested_journal = slurp("train.log");
  INFO("train.log:\n" << nested_journal);
  CHECK_FALSE(contains(nested_journal, "is a potential (it has WEIGHTS)"));
  const std::string nested_best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << nested_best);
  CHECK(line_tokens(nested_best, "ESHIFT").empty());
  CHECK(record_of(nested_best) ==
        nested_record("1", "false",
                      {"DBFILE db.tadah", "WDBFILE 1",
                       "ZERO_COM_FORCE false"}));
  // The files of the nested fit: the run of tadah hpo below writes its
  // own.
  std::filesystem::remove("pot_nfp.tadah");
  std::filesystem::remove("train.log");
  const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  const std::string rep = reported(r);
  INFO("hpo -c seed.tadah: status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  CHECK(contains(journal, "tadah hpo: the configuration file seed.tadah is "
                          "a potential (it has WEIGHTS): its ESHIFT_DBATOM "
                          "true prepared the training data of the fit that "
                          "wrote it, not of this run, and is ignored"));
  CHECK(contains(journal, "This run takes its own ESHIFT_DBATOM from "
                          "--eshift-dbatom on the command line, or from an "
                          "ESHIFT_DBATOM line in a configuration file that "
                          "includes the potential with CONFIG"));
  const std::string best = slurp("best_pot.tadah");
  INFO("best_pot.tadah:\n" << best);
  CHECK(line_tokens(best, "ESHIFT").empty());
  CHECK(record_of(best) ==
        std::vector<std::string>{"DBFILE db.tadah", "VALIDATION config.val",
                                 "HPOTARGET config.hpo"});
}

/* Pins: `tadah hpo -c seed.tadah --hpotarget config.hpo --validation
 * config.val`, and `tadah train -c nested.train` of the same nested fit
 * whose configuration includes, with a CONFIG line, a seed potential with
 * the UNCERTAINTY line tadah train 1.0.0 to 1.5.0 wrote into every
 * potential ("UNCERTAINTY true", the potential `tadah train -c
 * config.train` writes (write_nfp_potential_plain_fit), as an earlier
 * version wrote it (no format line, no record), with that line and "DBFILE
 * db.tadah"; nested.train the configuration the writer writes of the three
 * files) is refused (exit 1) before any evaluation, and writes no
 * best_pot.tadah or pot_nfp.tadah: tadah hpo, whose parse reads a potential
 * of an earlier release as it did, names the line as a retired key marked
 * as converted by deleting it ("UNCERTAINTY true (line N of seed.tadah;
 * converted by deleting the line)") and its conversion; tadah train names
 * tadah upgrade. tadah upgrade writes the seed, naming the line with its
 * conversion, and the nested fit that includes the upgraded seed exits 0.
 * The seed with the format line and the line is refused at that line, a
 * retired key, by both.
 * Before the fix: the line was not read (tadah hpo takes no UNCERTAINTY)
 * and the run exited 0. Until every reader held a potential to the lines
 * of its model: tadah train refused the line of the seed with the format
 * line as tadah hpo refuses it. */
TEST_CASE("Subcommand: hpo -c refuses the UNCERTAINTY line of a seed "
          "potential",
          "[TadahCLI][solvers][uncertainty]") {
  ScratchCwd cwd("nfp_seed_uncertainty");
  write_nfp_potential_fixture();
  write_nfp_potential_plain_fit();
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string bare = without_record(slurp("trained.tadah"));
  const std::string retired = "UNCERTAINTY true\nDBFILE db.tadah\n";
  std::ofstream("lined.tadah") << bare << retired;
  std::ofstream("seed.tadah") << earlier_form(bare) << retired;
  // The configuration of the search that includes the potential @p pot.
  const auto write_nested = [](const std::string& file,
                               const std::string& pot) {
    std::ofstream os(file);
    os << "CONFIG " << pot << "\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  };
  write_nested("nested.train", "seed.tadah");
  write_nested("lined.train", "lined.tadah");
  /* tadah hpo on the three files, then tadah train on the configuration. */
  for (const bool nested : {false, true}) {
    std::filesystem::remove("train.log");  // the journal of this run alone
    const CliRun r =
        nested ? run_tadah({"tadah", "train", "-c", "nested.train"})
               : run_nested({"tadah", "hpo", "-c", "seed.tadah",
                            "--hpotarget", "config.hpo", "--validation",
                            "config.val"});
    const std::string rep = reported(r) + slurp("train.log");
    INFO((nested ? "train -c nested.train" : "hpo -c seed.tadah")
         << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    if (nested) {
      CHECK(contains(rep, "seed.tadah (CONFIG on line 1 of nested.train) has "
                          "WEIGHTS and no POTENTIAL_FORMAT line"));
    } else {
      CHECK(contains(rep, "UNCERTAINTY true (line "));
      CHECK(contains(rep, " of seed.tadah; converted by deleting the line)"));
      CHECK(contains(rep, "Deleting the option, or the UNCERTAINTY line, "
                          "converts it"));
    }
    CHECK_FALSE(std::filesystem::exists(nested ? "pot_nfp.tadah"
                                               : "best_pot.tadah"));
  }
  /* The seed with the format line: refused at its line by both. */
  const std::string at_line = "Key UNCERTAINTY on line " +
                              std::to_string(lines_in(bare) + 1) +
                              " of lined.tadah";
  for (const bool nested : {false, true}) {
    const CliRun r =
        nested ? run_tadah({"tadah", "train", "-c", "lined.train"})
               : run_nested({"tadah", "hpo", "-c", "lined.tadah",
                            "--hpotarget", "config.hpo", "--validation",
                            "config.val"});
    const std::string rep = reported(r);
    INFO((nested ? "train -c lined.train" : "hpo -c lined.tadah")
         << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, at_line));
    CHECK(contains(rep, "is not accepted here: UNCERTAINTY is a retired key"));
    CHECK_FALSE(std::filesystem::exists(nested ? "pot_nfp.tadah"
                                               : "best_pot.tadah"));
  }
  /* The upgrade converts the line, and the search of the upgraded seed
   * runs. */
  const CliRun u = run_tadah({"tadah", "upgrade", "-p", "seed.tadah", "-o",
                              "seed.upgraded.tadah"});
  INFO("upgrade: status " << u.status << "\n" << reported(u));
  REQUIRE(u.status == 0);
  CHECK(contains(u.out, "  UNCERTAINTY true (line " +
                            std::to_string(lines_in(earlier_form(bare)) +
                                           1) +
                            "): a retired key. Deleting the option, or the "
                            "UNCERTAINTY line, converts it"));
  write_nested("upgraded.train", "seed.upgraded.tadah");
  const CliRun t = run_tadah({"tadah", "train", "-c", "upgraded.train"});
  INFO("train -c upgraded.train: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  CHECK(std::filesystem::exists("pot_nfp.tadah"));
}

/* Pins: train -c and hpo -c of a potential of a zero-referenced DM_Embed
 * component say how to give it a per-atom reference energy, and the advice
 * works. On the potential that `tadah expand` writes from the small Ta
 * setfl (pot.tadah: D2_Blip5 and a DM_Embed component of REFERENCE ZERO,
 * BIAS false, no ESHIFT), with config.train being pot.tadah as an earlier
 * release wrote it (no format line, no record) plus FIXINDEX and FIXWEIGHT
 * pinning every weight at its value and "DBFILE db.tadah" (three Ta
 * dimers, retrain_dataset), and t.hpo a search of
 * FIXWEIGHT (1) with PC_ERMSE and MAXEVAL 1:
 *   - `tadah train -c retrain.train -o p2.tadah`, retrain.train being the
 *     configuration the writer writes of config.train (a CONFIG line of the
 *     potential and its FITMODE block, the FIX WEIGHTS line of its pins
 *     with their values in the shortest form that reads back as the same
 *     number, as the writer writes the numbers of a potential), its CONFIG
 *     line naming pot.tadah, exits 0 with the HINT
 *     "WARNING: HINT: REFERENCE ZERO fixes the DM_Embed isolated-atom
 *     energy at 0 ... For absolute reference energies, such as DFT totals,
 *     ESHIFT, or ESHIFT_ATOM true or ESHIFT_DBATOM true directly in FITMODE
 *     (a potential's own line of them is not read), gives that constant,
 *     BIAS true also adds ..." (it read "If
 *     the reference energies are absolute (e.g. DFT totals), set ESHIFT or
 *     give the run ..., or BIAS true ..."; then "... ESHIFT_ATOM or
 *     ESHIFT_DBATOM for the run (--eshift-atom, --eshift-dbatom: ...)",
 *     options that tadah train retires);
 *   - `tadah train -c nested.train`, nested.train being the configuration
 *     the writer writes of `tadah hpo -c config.train --hpotarget
 *     t.hpo --validation config.val` (a CONFIG line of the file that
 *     tadah upgrade writes of config.train, config.upgraded.train, and the
 *     FIX WEIGHTS line of its pins, whose values the run gives, in
 *     the shortest form that reads back as the same number, as the writer
 *     writes the numbers of a potential), exits 0 with the journal HINT
 *     "... For absolute reference energies, such as DFT totals, ESHIFT, or
 *     ESHIFT_ATOM true or ESHIFT_DBATOM true directly in FITMODE (...),
 *     gives that constant. ..." (it was "If
 *     reference energies are absolute (e.g. DFT
 *     totals), set ESHIFT or give the run ESHIFT_ATOM or ESHIFT_DBATOM
 *     (...), all compatible with EAMFAST.");
 *   - with --eshift-dbatom `tadah train -c config.train` (the configuration
 *     that tadah train prints of it, with the line of the option, which
 *     tadah train refuses, once tadah upgrade has written the potential it
 *     includes; train_printed_upgraded()) and `tadah hpo -c config.train
 *     --hpotarget t.hpo --validation config.val` (an option of tadah
 *     hpo) exit 0 with no such HINT, and p3.tadah and
 *     best_pot.tadah have an ESHIFT line and "ESHIFT_DBATOM true" in their
 *     training record (a pin: the run's own toggle applied before the fix
 *     too).
 * Before the fix: both HINTs said "set ESHIFT_ATOM, ESHIFT_DBATOM or
 * ESHIFT": a toggle line added to config.train, a potential, is not read,
 * so that advice applies no shift; the text CHECKs fail. */
TEST_CASE("Subcommand: train -c and hpo -c of a potential of tadah expand: "
          "the REFERENCE ZERO advice names the run's toggles",
          "[TadahCLI][expand][solvers][embf0][dataset-keys]") {
  ScratchCwd cwd("expand_embf0_eshift_advice");
  { std::ofstream os("eam_small.alloy"); os << small_ta_setfl(); }
  {
    const CliRun fit =
        run_tadah({"tadah", "expand", "--eam", "eam_small.alloy"});
    INFO("expand: status " << fit.status << "\n" << reported(fit));
    REQUIRE(fit.status == 0);
  }
  std::ofstream("t.hpo")
      << "OPTIM FIXWEIGHT (1) AUTO FRAC 0.05 FLOOR 0.01\nPC_ERMSE 0 1\n"
         "OPTIMIZER\n  LIB NLOPT\n  ALGO LN_SBPLX\n  MAXEVAL 1\n"
         "ENDOPTIMIZER\n";
  const std::string pot = slurp("pot.tadah");
  REQUIRE(line_tokens(pot, "ESHIFT").empty());
  REQUIRE(line_tokens(pot, "REFERENCE") ==
          std::vector<std::string>{"REFERENCE", "ZERO"});
  std::ofstream("db.tadah") << retrain_dataset();
  std::ofstream("val.tadah") << retrain_dataset();
  std::ofstream("config.val") << "DBFILE val.tadah\n";
  const std::vector<std::string> weights = line_tokens(pot, "WEIGHTS");
  REQUIRE(weights.size() > 1u);
  std::string pins = "FIXINDEX 1-" + std::to_string(weights.size() - 1) +
                     "\nFIXWEIGHT";
  for (std::size_t i = 1; i < weights.size(); ++i) pins += " " + weights[i];
  std::ofstream("config.train") << earlier_form(pot) << pins
                                << "\nDBFILE db.tadah\n";
  // The FIX WEIGHTS line of the pins, their values in the writer's form.
  std::string fix = "        FIX WEIGHTS (1-" +
                    std::to_string(weights.size() - 1) + ")";
  {
    char buf[tadah::core::kReformatBufferSize];
    for (std::size_t i = 1; i < weights.size(); ++i) {
      const std::size_t n = tadah::core::reformat_double_token_exact(
          weights[i], buf, sizeof buf);
      fix += " " + (n > 0 ? std::string(buf, n) : weights[i]);
    }
  }
  const std::string hint = "REFERENCE ZERO fixes the DM_Embed isolated-atom "
                           "energy at 0";
  const std::string toggles =
      "ESHIFT, or ESHIFT_ATOM true or ESHIFT_DBATOM true directly in FITMODE "
      "(a potential's own line of them is not read), gives that constant";
  {
    write_retrain("retrain.train",
                  "CONFIG pot.tadah\n" + data_block("db.tadah", fix + "\n"));
    const CliRun t = run_tadah({"tadah", "train", "-c", "retrain.train", "-o",
                                "p2.tadah"});
    const std::string rep = reported(t);
    INFO("train: status " << t.status << "\n" << rep);
    REQUIRE(t.status == 0);
    CHECK(contains(rep, "HINT: " + hint));
    CHECK(contains(rep, "For absolute reference energies, such as DFT "
                        "totals, " + toggles +
                        ". BIAS true also adds a per-atom constant, but its "
                        "intercept columns, one per ATOM species, precede "
                        "the descriptor weights (the numbers of a FIX "
                        "WEIGHTS line shift).\n"));
    CHECK_FALSE(contains(rep, "e.g."));
  }
  {
    // config.train, a copy of the potential, which tadah train refuses:
    // the configuration that it prints, with the line of the option.
    const CliRun t = train_printed_upgraded("config.train", {"-o", "p3.tadah"},
                                            {"--eshift-dbatom"});
    const std::string rep = reported(t);
    INFO("train --eshift-dbatom: status " << t.status << "\n" << rep);
    REQUIRE(t.status == 0);
    CHECK_FALSE(contains(rep, hint));
    const std::string p3 = slurp("p3.tadah");
    INFO("p3.tadah:\n" << p3);
    // ESHIFT, the element and its value.
    CHECK(line_tokens(p3, "ESHIFT").size() == 3u);
    const std::vector<std::string> rec = record_of(p3);
    CHECK(std::find(rec.begin(), rec.end(), "    ESHIFT_DBATOM true") !=
          rec.end());
  }
  {
    std::ofstream("nested.train")
        << "CONFIG config.upgraded.train\n"
           "\n"
           "FITMODE\n"
           "    STRATEGY NFP\n"
           "    DATA\n"
           "        ID train\n"
           "        DBFILE db.tadah\n"
           "    ENDDATA\n"
           "    DATA\n"
           "        ID val\n"
           "        DBFILE val.tadah\n"
           "    ENDDATA\n"
           "    STAGE1\n"
           "        TRAINING train\n"
        << fix << "\n"
        << "    ENDSTAGE1\n"
           "    STAGE2\n"
           "        VALIDATION val\n"
           "        FIT   WEIGHTS (1) AUTO FRAC 0.05 FLOOR 0.01\n"
           "        OBJECTIVE\n"
           "            PC_ERMSE 0 1\n"
           "        ENDOBJECTIVE\n"
           "        SOLVER\n"
           "            LIB NLOPT\n"
           "            ALGO LN_SBPLX\n"
           "            MAXEVAL 1\n"
           "        ENDSOLVER\n"
           "    ENDSTAGE2\n"
           "ENDFITMODE\n";
    const CliRun h = run_tadah({"tadah", "train", "-c", "nested.train"});
    INFO("train -c nested.train: status " << h.status << "\n"
                                          << reported(h));
    REQUIRE(h.status == 0);
    const std::string journal = slurp("train.log");
    INFO("train.log:\n" << journal);
    CHECK(contains(journal, hint));
    CHECK(contains(journal, "For absolute reference energies, such as DFT "
                            "totals, " + toggles + ". BIAS true"));
  }
  // The nested fit of the three files with the option, run without the
  // command, which is retired (run_nested()).
  const CliRun h = run_nested({"tadah", "hpo", "-c", "config.train",
                               "--hpotarget", "t.hpo", "--validation",
                               "config.val", "--eshift-dbatom"});
  INFO("hpo --eshift-dbatom: status " << h.status << "\n" << reported(h));
  REQUIRE(h.status == 0);
  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  CHECK_FALSE(contains(journal, hint));
  const std::string best = slurp("best_pot.tadah");
  INFO("best_pot.tadah:\n" << best);
  CHECK(line_tokens(best, "ESHIFT").size() == 3u);
  const std::vector<std::string> rec = record_of(best);
  CHECK(std::find(rec.begin(), rec.end(), "ESHIFT_DBATOM true") != rec.end());
}

/* Pins: `tadah train -c run.train`, run.train being the configuration that
 * the writer writes of `tadah hpo -c run.train --hpotarget config.hpo
 * --validation config.val` with run.train "CONFIG trained.tadah" (the
 * potential `tadah train -c config.train` writes,
 * write_nfp_potential_plain_fit), "DBFILE db.tadah", "WDBFILE 2" and
 * "EFILTER -0.6 -0.4": the CONFIG line of trained.tadah beside the FITMODE
 * block of the search, the other three lines in its DATA block of training
 * data (the EFILTER keeps the
 * three dimers), exits 0; best_pot.tadah's training record is "DBFILE
 * db.tadah", "WDBFILE 2" and "EFILTER -0.6 -0.4" in the DATA block of the
 * training data and every other setting of the completed FITMODE block of
 * the run (nested_record()) (the configuration file's keys applied to the
 * run and recorded), and neither the run's output nor the journal says
 * that a file is a potential.
 * Before the fix: run_nfp removed every key of a configuration
 * with WEIGHTS that was not a command-line option: the journal had the
 * WARNING "tadah hpo: ... is a potential (it has WEIGHTS): its EFILTER -0.6
 * -0.4 and WDBFILE 2 prepared the training data of the fit that wrote it
 * ...", and the record had no EFILTER and no WDBFILE.
 * Before the search ran as tadah train on one configuration: it was `tadah
 * hpo` on the three files, and the record was "DBFILE db.tadah", "EFILTER
 * -0.6 -0.4", "WDBFILE 2", "VALIDATION config.val", "HPOTARGET
 * config.hpo". */
TEST_CASE("Subcommand: hpo seeded from a potential with CONFIG applies the "
          "configuration file's keys that prepare the training data",
          "[TadahCLI][solvers][dataset-keys][training-record]") {
  ScratchCwd cwd("dataset_keys_nfp_task");
  write_nfp_potential_fixture();
  write_nfp_potential_plain_fit();
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  {
    std::ofstream os("run.train");
    os << "CONFIG trained.tadah\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "        WDBFILE 2\n"
          "        EFILTER -0.6 -0.4\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun r = run_tadah({"tadah", "train", "-c", "run.train"});
  const std::string rep = reported(r);
  INFO("-c run.train: status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  CHECK_FALSE(contains(rep, "is a potential"));
  CHECK_FALSE(contains(journal, "is a potential"));
  const std::string best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << best);
  CHECK(record_of(best) ==
        nested_record("1", "false",
                      {"DBFILE db.tadah", "WDBFILE 2", "EFILTER -0.6 -0.4",
                       "ZERO_COM_FORCE false"}));
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---- an older potential's run settings (completing the training record
 * rule): VALIDATION, HPOTARGET, VERBOSE, NUMERIC, OUTFILE, AUDIT,
 * AUDIT_SAMPLE and HEALTH_LOG were settings of the run that wrote it; a
 * potential of an earlier version has them as key lines (a 1.5.x
 * best_pot.tadah has HPOTARGET, VERBOSE and NUMERIC, and VALIDATION when
 * its run had a validation file). No run that reads the potential, and no
 * program that loads it, takes them. */

/* Pins: `tadah train -c old.train`, old.train being a configuration that
 * includes old.tadah with CONFIG and holds the FITMODE block of "DBFILE
 * db.tadah" and of the fit of the potential, old.tadah the potential
 * `tadah train -c config.tadah -o trained.tadah` writes (pair_plain_fit)
 * as an earlier version wrote it (no format line, no record), with the key
 * lines VALIDATION config.val, HPOTARGET config.hpo, VERBOSE 2, NUMERIC 12,
 * OUTFILE old_out.tadah, AUDIT warn, AUDIT_SAMPLE 2 and HEALTH_LOG full of
 * its run, is refused naming tadah upgrade (with the format line, at the
 * VALIDATION line, a setting of a run); the same retrain including the file
 * that tadah upgrade writes of old.tadah (up.train) exits 0 and writes
 * pot_single.tadah (the default -o), not old_out.tadah; prints no INFO line
 * (its own default verbosity) and no NUMERIC WARNING ("NUMERIC 12
 * limits"); its WEIGHTS are those of the same retrain without the eight
 * lines (bare.train -o re_bare.tadah), token for token (18 digits); its
 * training record is its completed block, of "DBFILE db.tadah", VERBOSE 1
 * and OUTFILE pot_single.tadah; and nothing names a line of the potential.
 * Until every reader held a potential to the lines of its model: old.train
 * included the potential with the format line and those lines, exited 0,
 * and the WARNING named VERBOSE 2, NUMERIC 12, OUTFILE old_out.tadah, AUDIT
 * warn and AUDIT_SAMPLE 2 ("were settings of the run that wrote it, not of
 * this run, and are ignored") with the advice "This run takes its own
 * VERBOSE, NUMERIC, OUTFILE, AUDIT or AUDIT_SAMPLE from a VERBOSE, NUMERIC,
 * OUTFILE, AUDIT or AUDIT_SAMPLE line directly in FITMODE, which opens on
 * line 3 of old.train, or VERBOSE or OUTFILE from --verbose or --outfile on
 * the command line".
 * Before the fix: the eight lines were read as the run's: the retrain wrote
 * old_out.tadah at VERBOSE 2 (INFO lines) and NUMERIC 12 (the WARNING
 * "NUMERIC 12 limits ..."), so the REQUIRE on pot_single.tadah stops the case.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --verbose or --outfile on the command line, or a VERBOSE, NUMERIC,
 * OUTFILE, AUDIT or AUDIT_SAMPLE line in a configuration file that includes
 * the potential with CONFIG, to apply one to this run": the check fails.
 * Before the fix that pairs the options with their keys: "... from
 * --verbose or --outfile on the command line, or from a VERBOSE, ...
 * line ...", which offered an option for NUMERIC, AUDIT and AUDIT_SAMPLE:
 * the check fails.
 * Before the retrains held their FITMODE block: they read copies of the
 * potential with the line "DBFILE db.tadah", the record was "DBFILE
 * db.tadah", and the WARNING named "the configuration file old.train", its
 * advice "... line in a configuration file that includes the potential with
 * CONFIG, or ...". */
TEST_CASE("Subcommand: train -c of an older potential reads none of its run "
          "settings",
          "[TadahCLI][train][retrain][training-record][run-settings]") {
  ScratchCwd cwd("old_run_settings_train");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.tadah", pair_plain_fit("db.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.tadah", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string bare = without_record(slurp("trained.tadah"));
  std::ofstream("bare.tadah") << bare;
  const std::string settings =
      "VALIDATION config.val\nHPOTARGET config.hpo\n"
      "VERBOSE 2\nNUMERIC 12\nOUTFILE old_out.tadah\n"
      "AUDIT warn\nAUDIT_SAMPLE 2\nHEALTH_LOG full\n";
  std::ofstream("lined.tadah") << bare << settings;
  std::ofstream("old.tadah") << earlier_form(bare) << settings;
  const std::string block = pair_retrain_block("        DBFILE db.tadah\n");
  write_retrain("bare.train", "CONFIG bare.tadah\n" + block);
  write_retrain("lined.train", "CONFIG lined.tadah\n" + block);
  write_retrain("old.train", "CONFIG old.tadah\n" + block);
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "bare.train", "-o",
                                "re_bare.tadah"});
    INFO("bare.train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "lined.train"});
    INFO("lined.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "Key VALIDATION on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah (CONFIG on line 1 of "
                                    "lined.train) is not accepted here: "
                                    "VALIDATION is a setting of a run"));
    const CliRun o = run_tadah({"tadah", "train", "-c", "old.train"});
    INFO("old.train: status " << o.status << "\n" << reported(o));
    CHECK(o.status == 1);
    CHECK(contains(reported(o), "old.tadah (CONFIG on line 1 of old.train) "
                                "has WEIGHTS and no POTENTIAL_FORMAT line"));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
    CHECK_FALSE(std::filesystem::exists("old_out.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                                "old.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  write_retrain("up.train", "CONFIG old.upgraded.tadah\n" + block);
  const CliRun r = run_tadah({"tadah", "train", "-c", "up.train"});
  const std::string rep = reported(r);
  INFO("up.train: status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  CHECK_FALSE(std::filesystem::exists("old_out.tadah"));
  REQUIRE(std::filesystem::exists("pot_single.tadah"));
  const std::string pot = slurp("pot_single.tadah");
  INFO("pot_single.tadah:\n" << pot);
  CHECK_FALSE(contains(rep, "INFO:"));
  CHECK_FALSE(contains(rep, "NUMERIC 12 limits"));
  REQUIRE(line_tokens(pot, "WEIGHTS").size() == 5u);
  CHECK(line_tokens(pot, "WEIGHTS") ==
        line_tokens(slurp("re_bare.tadah"), "WEIGHTS"));
  CHECK(record_of(pot) ==
        pair_retrain_record("pot_single.tadah",
                            {"DBFILE db.tadah", "WDBFILE 1",
                             "ZERO_COM_FORCE false"}));
  CHECK_FALSE(contains(rep, "is a potential"));
  CHECK_FALSE(contains(rep, "VALIDATION"));
  CHECK_FALSE(contains(rep, "HPOTARGET"));
  CHECK_FALSE(contains(rep, "HEALTH_LOG"));
}

/* Pins: tadah predict takes its verbosity from its own -v alone, whatever
 * VERBOSE line the potential had (a potential of an earlier version: the
 * potential of pair_plain_fit as that version wrote it, no format line and
 * no record): p2.tadah, with "VERBOSE 2" and "EFILTER -8 -2", and p0.tadah,
 * with "VERBOSE 0" and the same EFILTER, are refused by tadah predict
 * naming tadah upgrade (with the format line, at the VERBOSE line, a
 * setting of a run); of the files that tadah upgrade writes of them, `tadah
 * predict -p p2.upgraded.tadah -d db.tadah` (-v 1, the default) prints no
 * INFO line, and `tadah predict -p p0.upgraded.tadah -d db.tadah -v 2`
 * prints INFO lines.
 * Until every reader held a potential to the lines of its model: predict
 * read p2.tadah and p0.tadah with the format line and those lines, and at
 * -v 2 printed the INFO line "tadah predict: p0.tadah: EFILTER -8 -2
 * prepared the training data of the potential and is not applied to the
 * data predicted".
 * Before the fix: the parse of the potential set the log level from its
 * VERBOSE line until predict merged in its own: p2.tadah's VERBOSE 2 printed
 * that INFO line at -v 1, and p0.tadah's VERBOSE 0 hid it at -v 2: both
 * checks fail. */
TEST_CASE("Subcommand: predict takes no verbosity from a potential's VERBOSE "
          "line",
          "[TadahCLI][predict][run-settings]") {
  ScratchCwd cwd("old_run_settings_predict");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train", pair_plain_fit("db.tadah"));
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string body = without_record(slurp("trained.tadah"));
  {
    std::ofstream("lined.tadah") << body << "VERBOSE 2\nEFILTER -8 -2\n";
    const CliRun r = run_tadah(
        {"tadah", "predict", "-p", "lined.tadah", "-d", "db.tadah"});
    INFO("lined.tadah: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "Key VERBOSE on line " +
                                    std::to_string(lines_in(body) + 1) +
                                    " of lined.tadah is not accepted here: "
                                    "VERBOSE is a setting of a run"));
  }
  std::ofstream("p2.tadah") << earlier_form(body)
                            << "VERBOSE 2\nEFILTER -8 -2\n";
  std::ofstream("p0.tadah") << earlier_form(body)
                            << "VERBOSE 0\nEFILTER -8 -2\n";
  for (const char* pot : {"p2", "p0"}) {
    const std::string file = std::string(pot) + ".tadah";
    const std::string upgraded = std::string(pot) + ".upgraded.tadah";
    const CliRun r =
        run_tadah({"tadah", "predict", "-p", file, "-d", "db.tadah"});
    INFO(file << ": status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), file + " has WEIGHTS and no POTENTIAL_FORMAT "
                                       "line. tadah upgrade -p " + file +
                                       " -o " + upgraded +
                                       " writes it with the line."));
    const CliRun u =
        run_tadah({"tadah", "upgrade", "-p", file, "-o", upgraded});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  {
    const CliRun r = run_tadah(
        {"tadah", "predict", "-p", "p2.upgraded.tadah", "-d", "db.tadah"});
    const std::string rep = reported(r);
    INFO("p2.upgraded.tadah: status " << r.status << "\n" << rep);
    REQUIRE(r.status == 0);
    CHECK_FALSE(contains(rep, "INFO:"));
  }
  const CliRun r = run_tadah({"tadah", "predict", "-p", "p0.upgraded.tadah",
                              "-d", "db.tadah", "-v", "2"});
  const std::string rep = reported(r);
  INFO("p0.upgraded.tadah -v 2: status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  CHECK(contains(rep, "INFO:"));
}

/* Pins: `tadah analysis check_bounds -c old_best.tadah`, old_best.tadah
 * being the potential `tadah train -c config.train` writes (pair_plain_fit)
 * as a 1.5.x tadah hpo seed holds it (no format line, no record), with
 * "DBFILE db.tadah" and the key lines HPOTARGET config.hpo, VALIDATION
 * config.val, VERBOSE 2 and NUMERIC 12, is refused naming tadah upgrade
 * (with the format line, at the DBFILE line, a setting of a fit); tadah
 * upgrade writes it, naming the HPOTARGET line it drops, and check_bounds
 * of seed.check, which includes the upgraded seed and names db.tadah, does
 * not read the seed's run settings:
 *   - without --hpotarget it exits 1, refused as a configuration without a
 *     FITMODE block: "tadah analysis check_bounds: seed.check has no
 *     FITMODE block, and 1 of its lines is a key of that block (DBFILE on
 *     line 2). ...", no HPOTARGET line of the seed in its stead;
 *   - with --hpotarget config.hpo (OPTIM CGRID2B (1) 2.3 2.7), a retired
 *     option, the configuration that its refusal prints exits 0 under
 *     check_bounds -c (check_bounds_printed());
 *   and nothing names a line of the seed.
 * Before --hpotarget of check_bounds was retired: without it the refusal
 * was "tadah analysis check_bounds: no HPOTARGET: the target file is given
 * with --hpotarget, or with an HPOTARGET line in a configuration file
 * without WEIGHTS.", and with it the run read config.hpo and exited 0.
 * Until every reader held a potential to the lines of its model:
 * check_bounds -c of the seed with the format line and those lines read
 * it, and named its lines: the refusal without --hpotarget ended
 * "old_best.tadah is a potential (it has WEIGHTS): its HPOTARGET config.hpo
 * line was a setting of the run that wrote it and is not read.", after the
 * WARNING "tadah analysis check_bounds: the configuration file
 * old_best.tadah is a potential (it has WEIGHTS): its HPOTARGET config.hpo
 * and VERBOSE 2 were settings of the run that wrote it, not of this run,
 * and are ignored (...). This run takes its own HPOTARGET or VERBOSE from
 * --hpotarget or --verbose on the command line, or from an HPOTARGET or
 * VERBOSE line in a configuration file that includes the potential with
 * CONFIG (...)."; with --hpotarget the WARNING named VERBOSE 2 alone.
 * Before the fix: no WARNING named a line of old_best.tadah, and without
 * --hpotarget it was refused "analysis check_bounds: HPOTARGET is required
 * (set HPOTARGET in config or pass via the CLI).": the refusal and WARNING
 * CHECKs fail. (On main the parse stored the seed's HPOTARGET line and
 * the run used it.)
 * Before the fix that states the refusal and the advice in the impersonal
 * voice: the refusal read "tadah analysis check_bounds: no HPOTARGET: name
 * the hpotarget file with --hpotarget, or with an HPOTARGET line in a
 * configuration file without WEIGHTS. ..." and the advice "Give --hpotarget
 * or --verbose on the command line, or an HPOTARGET or VERBOSE line in a
 * configuration file that includes the potential with CONFIG, to apply one to
 * this run": the checks fail. */
TEST_CASE("Subcommand: analysis check_bounds -c of an older seed potential "
          "does not read its HPOTARGET line",
          "[TadahCLI][analysis][check_bounds][run-settings]") {
  ScratchCwd cwd("old_run_settings_check_bounds");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("config.train", pair_plain_fit("db.tadah"));
  std::ofstream("config.hpo") << "OPTIM CGRID2B (1) 2.3 2.7\n";
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string bare = without_record(slurp("trained.tadah"));
  const std::string lines =
      "DBFILE db.tadah\nHPOTARGET config.hpo\nVALIDATION config.val\n"
      "VERBOSE 2\nNUMERIC 12\n";
  {
    std::ofstream("lined.tadah") << bare << lines;
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "lined.tadah"});
    INFO("lined.tadah: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "Key DBFILE on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah is not accepted here: "
                                    "DBFILE is a setting of a fit"));
  }
  std::ofstream("old_best.tadah") << earlier_form(bare) << lines;
  {
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "old_best.tadah"});
    INFO("old_best.tadah: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "old_best.tadah has WEIGHTS and no "
                                "POTENTIAL_FORMAT line. tadah upgrade -p "
                                "old_best.tadah -o old_best.upgraded.tadah "
                                "writes it with the line."));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old_best.tadah",
                                "-o", "old_best.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
    CHECK(contains(u.out, "  HPOTARGET config.hpo (line "));
  }
  std::ofstream("seed.check") << "CONFIG old_best.upgraded.tadah\n"
                                 "DBFILE db.tadah\n";
  {
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "seed.check"});
    const std::string rep = reported(r);
    INFO("no --hpotarget: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(r.what, "tadah analysis check_bounds: seed.check has no "
                           "FITMODE block, and 1 of its lines is a key of "
                           "that block (DBFILE on line 2)."));
    CHECK_FALSE(contains(rep, "is a potential (it has WEIGHTS)"));
    CHECK_FALSE(contains(rep, "HPOTARGET"));
  }
  const CliRun r = check_bounds_printed("seed.check", "config.hpo");
  const std::string rep = reported(r);
  INFO("--hpotarget config.hpo: status " << r.status << "\n" << rep);
  CHECK(r.status == 0);
  CHECK_FALSE(contains(rep, "is a potential (it has WEIGHTS)"));
  CHECK_FALSE(contains(rep, "HPOTARGET config.hpo"));
}

/* Pins: `tadah analysis check_bounds -c config.tadah --hpotarget <file>`
 * reads the OPTIM lines as tadah hpo reads them (D2_BP 4 4 Ta Ta of the
 * [retrain] cases, CGRID2B 2.5 3 3.5 4); --hpotarget is retired, and the
 * run of a file is that of the configuration its refusal prints
 * (check_bounds_printed()):
 *   - a.hpo, "OPTIM CGRID2B (1-2) AUTO FRAC 0.05", exits 0, the AUTO boxes
 *     of its two values audited;
 *   - b.hpo, "OPTIM CGRID2B (5) 2 3", exits 1 with tadah hpo's reason, the
 *     error (main() writes it after "ERROR: ") "tadah analysis
 *     check_bounds: line 1 of b.hpo: OPTIM CGRID2B (5): CGRID2B has 4
 *     values in the training configuration, so the indices of OPTIM
 *     CGRID2B run from 1 to 4\nLine: OPTIM CGRID2B (5) 2 3", the refusal of
 *     --hpotarget, which prints nothing.
 * Before the fix: a.hpo was refused, "check_bounds: malformed OPTIM line 1
 * in a.hpo — missing <lo> <hi>" (exit 1); b.hpo was refused at its corner,
 * "check_bounds: OPTIM CGRID2B (5): the seed configuration has 4 value(s)
 * for CGRID2B". */
TEST_CASE("Subcommand: analysis check_bounds reads the OPTIM lines as tadah "
          "hpo reads them",
          "[TadahCLI][analysis][check_bounds][optim_reader]") {
  ScratchCwd cwd("check_bounds_optim_reader");
  std::ofstream("db.tadah") << retrain_dataset();
  std::ofstream("config.tadah")
      << retrain_config("M_BLR BF_Linear", "LAMBDA 0.1\nOALGO 4\n");
  std::ofstream("a.hpo") << "OPTIM CGRID2B (1-2) AUTO FRAC 0.05\n";
  std::ofstream("b.hpo") << "OPTIM CGRID2B (5) 2 3\n";
  {
    const CliRun r = check_bounds_printed("config.tadah", "a.hpo");
    const std::string rep = reported(r);
    INFO("a.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 0);
  }
  {
    const CliRun r = check_bounds_printed("config.tadah", "b.hpo");
    const std::string rep = reported(r);
    INFO("b.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(r.out.empty());
    CHECK(r.what == "tadah analysis check_bounds: line 1 of b.hpo: OPTIM "
                    "CGRID2B (5): CGRID2B has 4 values in the training "
                    "configuration, so the indices of OPTIM CGRID2B run from "
                    "1 to 4\nLine: OPTIM CGRID2B (5) 2 3");
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah hpo -c old.tadah --hpotarget config.hpo` (the fixture of
 * write_nfp_potential_fixture: PC_ERMSE, a validation metric), old.tadah
 * being the potential `tadah train -c config.train` writes
 * (write_nfp_potential_plain_fit) without its record, with "DBFILE
 * db.tadah" and the key lines VALIDATION config.val,
 * HPOTARGET config.hpo, VERBOSE 2 and NUMERIC 12 of an earlier version's
 * best_pot.tadah:
 *   - without --validation the run does not validate on config.val: it exits
 *     1, refused "... no --validation file was given", with no
 *     best_pot.tadah, after the WARNING "tadah hpo: the configuration file
 *     old.tadah is a potential (it has WEIGHTS): its VALIDATION config.val,
 *     VERBOSE 2 and NUMERIC 12 were settings of the run that wrote it, not of
 *     this run, and are ignored (...). This run takes its own VALIDATION,
 *     VERBOSE or NUMERIC from a VALIDATION, VERBOSE or NUMERIC line in a
 *     configuration file that includes the potential with CONFIG, or
 *     VALIDATION or VERBOSE from --validation or --verbose on the command
 *     line (...)." (HPOTARGET, given on the command line, is not named; tadah
 *     hpo has no --numeric);
 *   - `tadah train -c old.train`, old.train being the configuration that
 *     the writer writes of the run with --validation other.val (other.val:
 *     DBFILE val.tadah; a CONFIG line of old.tadah beside the FITMODE block
 *     of the search, its validation data val.tadah), validates on val.tadah
 *     ("Validation set        : val.tadah" in train.log) and names no
 *     config.val there, exits 0, prints no INFO line
 *     and no NUMERIC WARNING ("NUMERIC 12 limits"), and pot_nfp.tadah's
 *     record is the completed FITMODE block of the run (nested_record()),
 *     of "VERBOSE 1" and "NUMERIC 18", the defaults; with the WARNING
 *     "tadah train: old.tadah, which the configuration file old.train
 *     includes with CONFIG, is a potential (it has WEIGHTS): its VERBOSE 2
 *     and NUMERIC 12 were settings of the run that wrote it, not of this
 *     run, and are ignored (...). This run takes its own VERBOSE or NUMERIC
 *     from a VERBOSE or NUMERIC line directly in FITMODE, which opens on
 *     line 3 of old.train, or VERBOSE from --verbose on the command line
 *     (...)." -- not VALIDATION or HPOTARGET, which tadah train does not
 *     read.
 * Since every reader holds a potential to the lines of its model:
 * old.tadah is as that version wrote it (no format line, no record), which
 * the parse of the retired tadah hpo reads as it did, and which tadah train
 * refuses naming tadah upgrade: old.train includes the file that tadah
 * upgrade writes of it, and nothing names a line of the potential (the
 * WARNING above is reversed); the copy with the format line is refused at
 * its DBFILE line by both.
 * Before the fix: the four lines were the run's: without --validation the
 * run validated on config.val and exited 0 (the status CHECK fails); with
 * --validation other.val it ran at VERBOSE 2 and NUMERIC 12 and its record
 * listed "VERBOSE 2" and "NUMERIC 12": the INFO, NUMERIC and record checks
 * fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --validation or --verbose on the command line, or a VALIDATION,
 * VERBOSE or NUMERIC line in a configuration file that includes the potential
 * with CONFIG, to apply one to this run": the check fails.
 * Before the fix that pairs the options with their keys: "... from
 * --validation or --verbose on the command line, or from a VALIDATION,
 * VERBOSE or NUMERIC line ...", which offered an option for NUMERIC: the
 * check fails.
 * The two runs of tadah hpo keep their form: they pin the option
 * --validation of tadah hpo against the VALIDATION line of the potential,
 * which tadah train has neither of. The last,
 * `tadah hpo -c old.tadah --hpotarget config.hpo --validation other.val`
 * after the run of old.train, validates on other.val
 * ("Validation set        : other.val" in train.log), names no
 * config.val there, exits 0,
 * prints no INFO line and no NUMERIC WARNING, and its record is "DBFILE
 * db.tadah", "VALIDATION other.val", "HPOTARGET config.hpo". */
TEST_CASE("Subcommand: hpo -c of an older best_pot.tadah does not validate "
          "on its VALIDATION file unless --validation is given",
          "[TadahCLI][solvers][training-record][run-settings]") {
  ScratchCwd cwd("old_run_settings_nfp");
  write_nfp_potential_fixture();
  write_nfp_potential_plain_fit();
  std::ofstream("other.val") << "DBFILE val.tadah\n";
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "trained.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const std::string bare = without_record(slurp("trained.tadah"));
  const std::string lines =
      "DBFILE db.tadah\nVALIDATION config.val\nHPOTARGET config.hpo\n"
      "VERBOSE 2\nNUMERIC 12\n";
  std::ofstream("lined.tadah") << bare << lines;
  std::ofstream("old.tadah") << earlier_form(bare) << lines;
  {
    const CliRun r = run_nested({"tadah", "hpo", "-c", "lined.tadah",
                                "--hpotarget", "config.hpo"});
    INFO("lined.tadah: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "Key DBFILE on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah is not accepted here"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    const CliRun r = run_nested({"tadah", "hpo", "-c", "old.tadah",
                                "--hpotarget", "config.hpo"});
    const std::string rep = reported(r);
    INFO("without --validation: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "no --validation file was given"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
    CHECK(contains(rep, "tadah hpo: the configuration file old.tadah is a "
                        "potential (it has WEIGHTS): its VALIDATION "
                        "config.val, VERBOSE 2 and NUMERIC 12 were settings "
                        "of the run that wrote it, not of this run, and are "
                        "ignored"));
    CHECK(contains(rep, "This run takes its own VALIDATION, VERBOSE or "
                        "NUMERIC from a VALIDATION, VERBOSE or NUMERIC line "
                        "in a configuration file that includes the potential "
                        "with CONFIG, or VALIDATION or VERBOSE from "
                        "--validation or --verbose on the command line"));
  }
  // The configuration of the search that includes the potential @p pot.
  const auto write_old_train = [](const std::string& file,
                                  const std::string& pot) {
    std::ofstream os(file);
    os << "CONFIG " << pot << "\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  };
  {
    write_old_train("lined.train", "lined.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "lined.train"});
    INFO("train -c lined.train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 1);
    CHECK(contains(reported(t), "Key DBFILE on line " +
                                    std::to_string(lines_in(bare) + 1) +
                                    " of lined.tadah (CONFIG on line 1 of "
                                    "lined.train) is not accepted here"));
    write_old_train("old.train", "old.tadah");
    const CliRun o = run_tadah({"tadah", "train", "-c", "old.train"});
    INFO("train -c old.train: status " << o.status << "\n" << reported(o));
    CHECK(o.status == 1);
    CHECK(contains(reported(o), "old.tadah (CONFIG on line 1 of old.train) "
                                "has WEIGHTS and no POTENTIAL_FORMAT line"));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o",
                                "old.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
  }
  std::filesystem::remove("train.log");
  write_old_train("up.train", "old.upgraded.tadah");
  const CliRun nested = run_tadah({"tadah", "train", "-c", "up.train"});
  const std::string nested_rep = reported(nested);
  INFO("train -c up.train: status " << nested.status << "\n" << nested_rep);
  REQUIRE(nested.status == 0);
  const std::string nested_journal = slurp("train.log");
  INFO("train.log:\n" << nested_journal);
  CHECK(contains(nested_journal, "Validation set        : val.tadah"));
  CHECK_FALSE(contains(nested_journal, "config.val"));
  CHECK_FALSE(contains(nested_rep, "INFO:"));
  CHECK_FALSE(contains(nested_rep, "NUMERIC 12 limits"));
  CHECK_FALSE(contains(nested_rep, "is a potential"));
  CHECK_FALSE(contains(nested_rep, "VALIDATION config.val"));
  CHECK_FALSE(contains(nested_rep, "HPOTARGET"));
  const std::string nested_best = slurp("pot_nfp.tadah");
  INFO("pot_nfp.tadah:\n" << nested_best);
  CHECK(record_of(nested_best) ==
        nested_record("1", "false",
                      {"DBFILE db.tadah", "WDBFILE 1",
                       "ZERO_COM_FORCE false"}));
  // The files of the nested fit: the run of tadah hpo below writes its
  // own.
  std::filesystem::remove("pot_nfp.tadah");
  std::filesystem::remove("train.log");
  const CliRun r = run_nested({"tadah", "hpo", "-c", "old.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "other.val"});
  const std::string rep = reported(r);
  INFO("--validation other.val: status " << r.status << "\n" << rep);
  REQUIRE(r.status == 0);
  const std::string journal = slurp("train.log");
  INFO("train.log:\n" << journal);
  CHECK(contains(journal, "Validation set        : other.val"));
  CHECK_FALSE(contains(journal, "config.val"));
  CHECK_FALSE(contains(rep, "INFO:"));
  CHECK_FALSE(contains(rep, "NUMERIC 12 limits"));
  const std::string best = slurp("best_pot.tadah");
  INFO("best_pot.tadah:\n" << best);
  CHECK(record_of(best) ==
        std::vector<std::string>{"DBFILE db.tadah", "VALIDATION other.val",
                                 "HPOTARGET config.hpo"});
}

/* ---- [nfp-check]: tadah hpo --check -----------------------------------
 *
 * `tadah hpo --check` (or CHECK true in a configuration file) makes every
 * startup check of `tadah hpo` and prints a summary, without an evaluation
 * and without a file. Before the feature: `--check` is an unknown option
 * (CLI11 exits 109, "The following argument was not expected: --check")
 * and CHECK an unknown configuration key, so every case below fails. */
namespace {

/* write_nfp_potential_fixture()'s setup, with archives of every potential
 * (DUMP) and of every new best (BDUMP) in config.hpo: a run creates their
 * directories, a check does not. */
void write_nfp_check_fixture() {
  write_nfp_potential_fixture();
  std::ofstream("config.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\nOPTIM CGRID2B (1) 2.3 2.7\n"
         "DUMP 1 pots\nBDUMP 1 best_pots\n";
}

/* The entries of the working directory, the files run_tadah() captures
 * standard output and error in left out. */
std::set<std::string> run_directory_entries() {
  std::set<std::string> out;
  for (const auto& e : std::filesystem::directory_iterator(".")) {
    const std::string name = e.path().filename().string();
    if (name.rfind("cli_", 0) == 0 &&
        (contains(name, ".stdout") || contains(name, ".stderr")))
      continue;
    out.insert(name);
  }
  return out;
}

/* The checks of a check of write_nfp_check_fixture()'s setup: status 0, the
 * summary on standard output, and no file written (`before`: the entries
 * of the working directory before the run). */
void check_nfp_check_passed(const CliRun& r,
                            const std::set<std::string>& before) {
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "tadah hpo --check: config.hpo passed the startup "
                        "checks"));
  CHECK(contains(r.out, "Search parameters: 1"));
  CHECK(contains(r.out, "CGRID2B[1]  [2.3, 2.7]  LIN"));
  CHECK(contains(r.out, "Optimiser: STRATEGY TYPE PLAIN"));
  CHECK(contains(r.out, "STRATEGY  NLOPT:LN_SBPLX; stops: MAXEVAL 1"));
  /* Each term with its loss function (the heading named the last LOSS
   * line, "Loss terms: LOSS L2", and the rows had none). */
  CHECK(contains(r.out, "Loss terms:\n  PC_ERMSE  target 0, weight 1, loss L2\n"));
  CHECK(contains(r.out, "Data: 3 training structures, 3 validation "
                        "structures"));
  CHECK(contains(r.out, "No candidate was evaluated and no file was "
                        "written."));
  CHECK(run_directory_entries() == before);
  for (const char* f : {"train.log", "stage2_loss.tadah", "stage2_params.tadah",
                        "stage2_bounds.tsv", "best_pot.tadah", "pots",
                        "best_pots"}) {
    INFO(f);
    CHECK_FALSE(std::filesystem::exists(f));
  }
}

/* The message of `tadah hpo` on standard error: from the last line that
 * starts "ERROR: ", as every command prints its error, to the end; "" when
 * there is none. (It began "NfpStrategy error:", the class's name.) */
std::string engine_error(const CliRun& r) {
  std::size_t p = r.err.rfind("\nERROR: ");
  if (p != std::string::npos) ++p;
  else if (r.err.rfind("ERROR: ", 0) == 0) p = 0;
  return p == std::string::npos ? std::string() : r.err.substr(p);
}

/* Whether a potential file has a key line of `key`. */
bool has_key_line(const std::string& file, const std::string& key) {
  return !line_tokens(slurp(file), key).empty();
}

}  // namespace

/* Pins: `tadah hpo --check -c config.tadah --hpotarget config.hpo
 * --validation config.val` exits 0 and prints the summary: the search
 * parameter with its box and scale (CGRID2B[1] [2.3, 2.7] LIN), the
 * optimiser with its stops (NLOPT:LN_SBPLX, MAXEVAL 1), the loss term
 * (PC_ERMSE target 0, weight 1) and the data loaded (3 training and 3
 * validation structures). The working directory is as it was: no journal,
 * no result file, no search-space sidecar, no potential, no DUMP or BDUMP
 * directory -- no evaluation was made. */
TEST_CASE("Subcommand: hpo --check passes a valid setup with a summary, "
          "without an evaluation or a file",
          "[TadahCLI][solvers][nfp-check]") {
  ScratchCwd cwd("nfp_check_valid");
  write_nfp_check_fixture();
  const auto before = run_directory_entries();
  const CliRun r = run_nested({"tadah", "hpo", "--check", "-c", "config.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  check_nfp_check_passed(r, before);
}

/* Pins: in a configuration file without WEIGHTS, CHECK true is --check:
 * `tadah hpo -c check.cfg --hpotarget config.hpo --validation config.val`,
 * check.cfg holding "CONFIG config.tadah" and "CHECK true", exits 0 with
 * the summary and writes no file. CHECK false in such a file (run.cfg),
 * and a `tadah hpo` without --check (CHECK false by default), run: each
 * writes best_pot.tadah and its DUMP and BDUMP archives, and no potential
 * has a CHECK line (CHECK is an instruction to tadah hpo, not a key of the
 * model).
 * Before the fix: passes as well (a pin). */
TEST_CASE("Subcommand: CHECK true in a configuration file checks the setup, "
          "and a run writes no CHECK line into its potentials",
          "[TadahCLI][solvers][nfp-check]") {
  ScratchCwd cwd("nfp_check_task");
  write_nfp_check_fixture();
  std::ofstream("check.cfg") << "CONFIG config.tadah\nCHECK true\n";
  std::ofstream("run.cfg") << "CONFIG config.tadah\nCHECK false\n";
  {
    const auto before = run_directory_entries();
    const CliRun r = run_nested({"tadah", "hpo", "-c", "check.cfg",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    check_nfp_check_passed(r, before);
  }
  const std::vector<std::vector<std::string>> runs = {
      {"tadah", "hpo", "-c", "run.cfg", "--hpotarget", "config.hpo",
       "--validation", "config.val"},
      {"tadah", "hpo", "-c", "config.tadah", "--hpotarget", "config.hpo",
       "--validation", "config.val"}};
  for (const auto& args : runs) {
    for (const char* d : {"pots", "best_pots"})
      std::filesystem::remove_all(d);
    std::filesystem::remove("best_pot.tadah");
    const CliRun r = run_nested(args);
    INFO(args[1] << " " << args[2] << ": status " << r.status << "\n"
                 << reported(r));
    REQUIRE(r.status == 0);
    REQUIRE(std::filesystem::exists("best_pot.tadah"));
    std::vector<std::string> potentials = {"best_pot.tadah"};
    for (const char* d : {"pots", "best_pots"}) {
      REQUIRE(std::filesystem::is_directory(d));
      for (const auto& e : std::filesystem::directory_iterator(d))
        potentials.push_back(e.path().string());
    }
    REQUIRE(potentials.size() >= 3);
    for (const auto& p : potentials) {
      INFO(p << ":\n" << slurp(p));
      CHECK(has_key_line(p, "WEIGHTS"));
      CHECK_FALSE(has_key_line(p, "CHECK"));
    }
  }
}

/* Pins: `tadah hpo --check` on a setup `tadah hpo` refuses at startup exits
 * with the run's status and message, and writes no file (the run writes its
 * journal): a target file with an unknown key (the parser names it), a
 * training configuration whose DBFILE names a file that does not exist (the
 * message names the file), and a DUMP or a BDUMP line whose directory is in
 * a directory that does not exist (the message names the directory; no
 * directory is created).
 * Before the DUMP and BDUMP directories were checked at their line: the
 * check of such a setup passed (status 0) and the run stopped when it
 * created the directory (status 1). */
TEST_CASE("Subcommand: hpo --check refuses a setup with the message of "
          "tadah hpo, and writes no file",
          "[TadahCLI][solvers][nfp-check]") {
  struct Case {
    const char* name;
    const char* nfp_line;  // appended to config.hpo
    const char* dbfile;    // the DBFILE of config.tadah
    const char* says;      // a part of the message
  };
  const Case cases[] = {
      {"unknown key in the target file", "NOSUCHKEY 1\n", "db.tadah",
       "NOSUCHKEY"},
      {"missing training dataset", "", "absent.tadah", "absent.tadah"},
      {"DUMP directory in a missing directory", "DUMP 1 missing/pots\n",
       "db.tadah", "missing/pots"},
      {"BDUMP directory in a missing directory",
       "BDUMP 1 missing/best_pots\n", "db.tadah", "missing/best_pots"},
  };
  for (const Case& c : cases) {
    INFO("case: " << c.name);
    /* The check first, then the run, in one directory: a message can name
     * a file by its absolute path. */
    ScratchCwd cwd("nfp_check_refused");
    write_nfp_check_fixture();
    std::ofstream("config.hpo", std::ios::app) << c.nfp_line;
    /* Read before the stream that rewrites the file truncates it. */
    const std::string config =
        replace_key_line(slurp("config.tadah"), "DBFILE",
                         std::string("DBFILE ") + c.dbfile);
    std::ofstream("config.tadah") << config;
    const auto before = run_directory_entries();
    const CliRun check = run_nested({"tadah", "hpo", "--check", "-c",
                                    "config.tadah", "--hpotarget",
                                    "config.hpo", "--validation",
                                    "config.val"});
    CHECK(run_directory_entries() == before);
    const CliRun run = run_nested({"tadah", "hpo", "-c", "config.tadah",
                                  "--hpotarget", "config.hpo",
                                  "--validation", "config.val"});
    INFO("tadah hpo: status " << run.status << "\n" << reported(run)
         << "\ntadah hpo --check: status " << check.status << "\n"
         << reported(check));
    CHECK(run.status == 1);
    CHECK(check.status == run.status);
    CHECK(contains(engine_error(run), c.says));
    CHECK(engine_error(check) == engine_error(run));
    /* The error names no class (it began "NfpStrategy error: "). */
    CHECK_FALSE(contains(reported(run), "HPOEngine"));
    CHECK_FALSE(std::filesystem::exists("missing"));
  }
}

/* Pins: `tadah train` of a nested fit of a training configuration whose
 * INIT2B and INITMB are both false exits 1 with "tadah train: INIT2B and
 * INITMB are both false, so the potential has no term; tadah train needs
 * INIT2B true or INITMB true": the nested fit written by hand
 * (write_nfp_potential_fixture's files written as one configuration,
 * nested.train), and the configuration that the refusal of `tadah hpo` on
 * the three files prints, tadah hpo being retired (its message names no
 * class and no "Validating" log line). Each refusal names its command and
 * escapes to main() (it prints "ERROR: " and the text), as a plain fit's
 * does, with no class name and no "Validating" log line before it.
 * Before tadah hpo was retired: tadah hpo refused the files with "tadah
 * hpo: INIT2B and INITMB are both false, ...; tadah hpo needs INIT2B true or
 * INITMB true"; before that fix: "NfpStrategy requires INIT2B or/and INITMB
 * parameters to be set", after the INFO line "Validating NfpStrategy...". */
TEST_CASE("Subcommand: hpo refuses a configuration without a term, naming "
          "the command",
          "[cli][solvers][messages]") {
  ScratchCwd cwd("nfp_no_term");
  write_nfp_potential_fixture();
  std::string config = slurp("config.tadah");
  config = replace_key_line(config, "INIT2B", "INIT2B false");
  config = replace_key_line(config, "INITMB", "INITMB false");
  std::ofstream("config.tadah") << config;
  const CliRun nfp = run_tadah({"tadah", "hpo", "-c", "config.tadah",
                                "--hpotarget", "config.hpo",
                                "--validation", "config.val"});
  INFO("tadah hpo: status " << nfp.status << "\n" << reported(nfp));
  CHECK(nfp.status == 1);
  CHECK(nfp.what.rfind("tadah hpo is retired: ", 0) == 0);
  CHECK_FALSE(contains(reported(nfp), "HPOEngine"));
  CHECK_FALSE(contains(reported(nfp), "Validating"));
  {
    std::ofstream("printed.train") << nfp.out;
    const CliRun run = run_tadah({"tadah", "train", "-c", "printed.train"});
    INFO("printed.train:\n" << nfp.out << "\nstatus " << run.status << "\n"
                            << reported(run));
    CHECK(run.status == 1);
    CHECK(run.what ==
          "tadah train: INIT2B and INITMB are both false, so the potential "
          "has no term; tadah train needs INIT2B true or INITMB true");
    CHECK_FALSE(contains(reported(run), "Validating"));
  }
  {
    std::ofstream os("nested.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B false\n"  // line 3
          "INITMB false\n"  // line 4
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE true\n"
          "            STRESS false\n"
          "            LAMBDA 0.1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const CliRun run = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO("status " << run.status << "\n" << reported(run));
  CHECK(run.status == 1);
  CHECK(run.what ==
        "tadah train: INIT2B and INITMB are both false, so the potential has "
        "no term; tadah train needs INIT2B true or INITMB true");
  CHECK_FALSE(contains(reported(run), "HPOEngine"));
  CHECK_FALSE(contains(reported(run), "Validating"));
}

/* Pins: CHECK is a setting of the run, as HPOTARGET is, and a potential
 * neither carries nor sets it:
 *   - `tadah train -c chk.tadah -o pot.tadah`, chk.tadah the fixture's
 *     config.tadah with "CHECK true", run as the configuration that tadah
 *     train prints as it refuses it (train_printed()), exits 0, and
 *     pot.tadah has no CHECK key line; the printed configuration holds no
 *     CHECK line, and the message says that --dry-run checks it; its training record, the completed
 *     block, holds no CHECK line (tadah train reads no CHECK; the record of
 *     the form without the block listed "# CHECK true");
 *   - so do `tadah train -c g.train`, CHECK true above its line CONFIG
 *     config.tadah, and `tadah train -c t.train`, CHECK true below it;
 *   - `tadah hpo -c seed.tadah --hpotarget config.hpo --validation
 *     config.val`, seed.tadah pot.tadah as an earlier release wrote it (no
 *     format line, no record: the parse of the retired command reads it as
 *     it did) with "CHECK true" and "DBFILE db.tadah" added, runs: status
 *     0, no check summary, best_pot.tadah (without a CHECK line), and a
 *     WARNING names "CHECK true" as a setting of the run that wrote the
 *     potential; pot.tadah itself with the two lines is refused at the
 *     CHECK line, a setting of a run that a potential with the format line
 *     does not hold;
 *   - `tadah hpo --check -c seed.tadah ...` is a check: the summary, and no
 *     file.
 * Before the refusal of the line: the printed configuration held the line
 * CHECK true, which a run of it ignored and fitted. Before the fix: tadah
 * train wrote the key line "CHECK true" in each of the three, and `tadah
 * hpo -c seed.tadah` read it: it printed the check summary and exited 0
 * without a run.
 * Its fits keep the form without a FITMODE block, which tadah train
 * refuses: they run the configuration that it prints; its retrains are
 * searches of tadah hpo. */
TEST_CASE("Subcommand: CHECK is a setting of the run: tadah train writes no "
          "CHECK line, and hpo -c of a potential with CHECK true runs",
          "[TadahCLI][solvers][nfp-check][retrain]") {
  ScratchCwd cwd("nfp_check_setting");
  write_nfp_check_fixture();
  {
    const std::string config = slurp("config.tadah");
    std::ofstream("chk.tadah") << config << "CHECK true\n";
  }
  std::ofstream("g.train") << "CHECK true\nCONFIG config.tadah\n"
                              "OUTFILE potg.tadah\n";
  std::ofstream("t.train") << "CONFIG config.tadah\nOUTFILE pott.tadah\n"
                              "CHECK true\n";
  // Each configuration, which tadah train refuses, runs as the
  // configuration that it prints (train_printed()).
  const std::vector<
      std::tuple<std::string, std::vector<std::string>, std::string>>
      trains = {{"chk.tadah", {"-o", "pot.tadah"}, "pot.tadah"},
                {"g.train", {}, "potg.tadah"},
                {"t.train", {}, "pott.tadah"}};
  for (const auto& [config, options, potential] : trains) {
    // The configuration that tadah train prints for the file holds no CHECK
    // line, which a FITMODE block does not read: its message says that the
    // check is --dry-run, and the configuration runs.
    {
      const CliRun printed = run_tadah({"tadah", "train", "-c", config});
      REQUIRE(printed.status == 1);
      CHECK(contains(reported(printed),
                     "tadah train: " + config + " has no FITMODE block"));
      CHECK(contains(reported(printed),
                     "it is checked, as its CHECK line asks, with: tadah "
                     "train --dry-run -c fit.train"));
      CHECK_FALSE(contains(printed.out, "CHECK"));
    }
    const CliRun t = train_printed(config, options);
    INFO(config << ": status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
    REQUIRE(std::filesystem::exists(potential));
    const std::string text = slurp(potential);
    INFO(potential << ":\n" << text);
    CHECK(has_key_line(potential, "WEIGHTS"));
    CHECK_FALSE(has_key_line(potential, "CHECK"));
    // The record of the completed block, which holds no CHECK line.
    CHECK(contains(text, "\n# FITMODE\n"));
    CHECK_FALSE(contains(text, "CHECK true"));
  }
  {
    const std::string pot = slurp("pot.tadah");
    std::ofstream("lined.tadah") << pot << "CHECK true\nDBFILE db.tadah\n";
    std::ofstream("seed.tadah") << earlier_form(pot)
                                << "CHECK true\nDBFILE db.tadah\n";
    const CliRun r = run_nested({"tadah", "hpo", "-c", "lined.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    INFO("hpo -c lined.tadah: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r), "Key CHECK on line " +
                                    std::to_string(lines_in(pot) + 1) +
                                    " of lined.tadah is not accepted here: "
                                    "CHECK is a setting of a run"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    const CliRun r = run_nested({"tadah", "hpo", "-c", "seed.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    const std::string rep = reported(r);
    INFO("hpo -c seed.tadah: status " << r.status << "\n" << rep);
    CHECK(r.status == 0);
    CHECK_FALSE(contains(r.out, "passed the startup checks"));
    CHECK(contains(rep, "its CHECK true was a setting of the run that wrote "
                        "it, not of this run, and is ignored"));
    REQUIRE(std::filesystem::exists("best_pot.tadah"));
    CHECK_FALSE(has_key_line("best_pot.tadah", "CHECK"));
  }
  for (const char* d : {"pots", "best_pots"}) std::filesystem::remove_all(d);
  for (const char* f : {"best_pot.tadah", "train.log"})
    std::filesystem::remove(f);
  {
    const auto before = run_directory_entries();
    const CliRun r = run_nested({"tadah", "hpo", "--check", "-c", "seed.tadah",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    INFO("hpo --check -c seed.tadah: status " << r.status << "\n"
                                              << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(r.out, "tadah hpo --check: config.hpo passed the startup "
                          "checks"));
    CHECK(run_directory_entries() == before);
  }
}

/* Pins: tadah hpo is retired and has no help of its own: `tadah hpo -h`
 * exits 1 with the message of its refusal alone, and `tadah hpo --check`
 * with the configuration of its files, which runs with tadah train
 * --dry-run, the checks of a run.
 * Before tadah hpo was retired: `tadah hpo -h` listed --check with its
 * description, "Checks the setup of tadah hpo without running it: ..."
 * (before the help was in the third person: "Check the setup of tadah hpo
 * without running it: make its startup checks, ..."). */
TEST_CASE("Subcommand: hpo -h lists --check",
          "[TadahCLI][solvers][nfp-check]") {
  ScratchCwd cwd("nfp_check_help");
  write_nfp_check_fixture();
  const CliRun r = run_tadah({"tadah", "hpo", "-h"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 1);
  CHECK(r.what == kRetiredCommand);
  const CliRun c = run_tadah({"tadah", "hpo", "--check", "-c", "config.tadah",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  INFO("--check: status " << c.status << "\n" << reported(c));
  CHECK(c.status == 1);
  CHECK(contains(c.what, "Saved as a file, for example nested.train, it "
                         "runs with: tadah train --dry-run -c nested.train"));
  CHECK(contains(c.out, "FITMODE\n"));
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---------------------------------------------------------------------------
 * A potential with RCTYPE, RCUT and list values its descriptors do not
 * take, as tadah 1.5.0 wrote them (a joined line of D2_Blip5 and D2_BP with
 * a third RCTYPE2B and RCUT2B value and a KDEG2B neither reads), is
 * trained from: tadah train of a retrain and of a nested fit whose
 * configurations include it with CONFIG (the configurations the writer
 * writes of a copy of it with a DBFILE line and of tadah hpo -c of it)
 * report the values, one WARNING per key, leave them out and train the
 * potential's model.
 * Before the fix: both refused it ('TYPE2B names 2 descriptors (D2_Blip5,
 * D2_BP) but RCTYPE2B has 3 values: ...'), after the WARNINGs.
 * ------------------------------------------------------------------------- */
namespace {

const char* const kRetrainTaDb =
    "bcc_ta_a\n1.0 1.0 1.0\n-0.30 0.0\n"
    "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
    "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
    "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
    "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n"
    "\n"
    "bcc_ta_b\n1.0 1.0 1.0\n-0.24 0.0\n"
    "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.10 0.00 -0.05  -0.27 0.08 0.14\n"
    "Ta 1.66 1.58 1.62  0.19 -0.23 0.06\n"
    "Ta 0.02 -0.08 3.27  0.11 0.16 -0.21\n"
    "Ta 1.69 1.71 5.00  -0.03 -0.01 0.01\n"
    "\n";

/* Trains the joined model into pot.tadah (config.tadah, with its FITMODE
 * block), then writes old_pot.tadah: that potential with the values 1.5.0
 * kept (the third value of RCTYPE2B and of RCUT2B, and KDEG2B). */
void write_old_potential() {
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  write_plain_fit(
      "config.tadah",
      "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_mJoin\nTYPE2B D2_Blip5 2 2 Ta Ta\nTYPE2B D2_BP 2 2 Ta Ta\n"
      "RCTYPE2B Cut_PT Cut_PT\nRCUT2B 5 4.5\n"
      "CGRID2B 2 3 0.5 1.0\nSGRID2B 1 1 2 3\n"
      "BIAS true\nMODEL M_BLR BF_Linear\n"
      "\n"
      "FITMODE\n"
      "    VERBOSE 0\n"
      "    DATA\n"
      "        DBFILE train.db\n"
      "    ENDDATA\n"
      "    STAGE1\n"
      "        OBJECTIVE\n"
      "            LAMBDA 1e-3\n"
      "        ENDOBJECTIVE\n"
      "    ENDSTAGE1\n"
      "ENDFITMODE\n");
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.tadah", "-o",
                              "pot.tadah"});
  INFO("train stderr:\n" << t.err << t.what);
  REQUIRE(t.status == 0);
  std::ifstream in("pot.tadah");
  std::ofstream os("old_pot.tadah");
  for (std::string line; std::getline(in, line);) {
    std::istringstream ss(line);
    std::string k;
    ss >> k;
    if (k == "RCTYPE2B") line = "RCTYPE2B Cut_PT Cut_PT Cut_Tanh";
    else if (k == "RCUT2B") line = "RCUT2B 5 4.5 6";
    else if (k == "DBFILE") continue;
    os << line << "\n";
  }
  os << "KDEG2B 5 5\n";
}

/* The FITMODE block, after a blank line, that the writer writes of a copy
 * of pot.tadah or old_pot.tadah of write_old_potential(), or of
 * single.tadah of write_appended_copy(), with the line "DBFILE train.db":
 * its data and the LAMBDA of the potential. */
std::string train_db_block() {
  return data_block("train.db",
                    objective_lines("            LAMBDA 0.001\n"));
}

/* The keys reported once per process (core::report_ignored_key_once): a
 * case run after another in one process sees none again. */
std::vector<bool> reported_before() {
  std::vector<bool> b;
  for (const char* key : {"RCTYPE2B", "RCUT2B", "KDEG2B"})
    b.push_back(tadah::core::ignored_key_reported(key));
  return b;
}

void check_reported(const std::string& err, const std::vector<bool>& before) {
  const char* notices[] = {
      "WARNING: Part of RCTYPE2B (Cut_Tanh) is ignored: TYPE2B names 2 "
      "descriptors (D2_Blip5, D2_BP), which take its first 2 values; the "
      "potential works unchanged without it",
      "WARNING: Part of RCUT2B (6) is ignored: TYPE2B names 2 descriptors "
      "(D2_Blip5, D2_BP), which take its first 2 values; the potential "
      "works unchanged without it",
      "WARNING: Key KDEG2B (5 5) is ignored: TYPE2B names 2 descriptors "
      "(D2_Blip5, D2_BP), which take none of its values; the potential "
      "works unchanged without it"};
  for (std::size_t i = 0; i < 3; ++i) {
    INFO(notices[i]);
    CHECK(contains(err, notices[i]) == !before[i]);
  }
}

}  // namespace

TEST_CASE("Subcommand: train: a potential with values its descriptors do not "
          "take retrains, the values reported and left out",
          "[TadahCLI][train][potential]") {
  ScratchCwd cwd("retrain_old_pot");
  write_old_potential();
  write_retrain("old.train", "CONFIG old_pot.tadah\n" + train_db_block());
  const auto before = reported_before();
  const CliRun r = run_tadah({"tadah", "train", "-c", "old.train", "-o",
                              "retrained.tadah"});
  INFO("stderr:\n" << r.err << r.what);
  REQUIRE(r.status == 0);
  check_reported(r.err, before);
  CHECK(pot_key("retrained.tadah", "RCTYPE2B") ==
        std::vector<std::string>{"Cut_PT", "Cut_PT"});
  CHECK(pot_key("retrained.tadah", "RCUT2B") ==
        std::vector<std::string>{"5", "4.5"});
  CHECK(pot_key("retrained.tadah", "KDEG2B").empty());
  /* the potential's model, trained on the same data */
  CHECK(pot_key("retrained.tadah", "WEIGHTS") ==
        pot_key("pot.tadah", "WEIGHTS"));
}

#ifdef TADAH_ENABLE_SOLVERS
TEST_CASE("Subcommand: hpo: a -c potential with values its descriptors do not "
          "take is searched from, the values reported and left out",
          "[TadahCLI][solvers][potential]") {
  ScratchCwd cwd("nfp_old_pot");
  write_old_potential();
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("train.db", "val.db");
  {
    std::ofstream os("nested.train");
    os << "CONFIG old_pot.tadah\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE train.db\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            LAMBDA 0.001\n"
          "        ENDOBJECTIVE\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   CGRID2B (1) 1.5 2.5\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 2\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const auto before = reported_before();
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO("stderr:\n" << r.err << r.what);
  REQUIRE(r.status == 0);
  check_reported(r.err, before);
  REQUIRE(std::filesystem::exists("pot_nfp.tadah"));
  CHECK(pot_key("pot_nfp.tadah", "RCTYPE2B") ==
        std::vector<std::string>{"Cut_PT", "Cut_PT"});
  CHECK(pot_key("pot_nfp.tadah", "RCUT2B") ==
        std::vector<std::string>{"5", "4.5"});
  CHECK(pot_key("pot_nfp.tadah", "KDEG2B").empty());
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---------------------------------------------------------------------------
 * A configuration file that includes a potential with CONFIG is the
 * concatenation of its lines: a line of a descriptor key outside the
 * potential's own lines adds its values to the potential's and is read as
 * a line of a training configuration, by every command that reads the
 * file. The potential's own values that its descriptors do not take are
 * reported and ignored, read alone or included.
 * ------------------------------------------------------------------------- */
namespace {

/* The number of the line of `key` in the file `file` (0: none). */
std::size_t line_of_key(const std::string& file, const std::string& key) {
  std::ifstream in(file);
  std::size_t n = 0, at = 0;
  for (std::string l; std::getline(in, l);) {
    ++n;
    std::istringstream ls(l);
    std::string k;
    if (ls >> k && k == key) at = n;
  }
  return at;
}

/* After write_old_potential(): above.train has "RCUT2B 6.0" above "CONFIG
 * pot.tadah", below.train below it; the refusal each gives. Each has the
 * line "DBFILE train.db" below its CONFIG line, the form without a FITMODE
 * block of the commands that read it; with @p block, the FITMODE block
 * that the writer writes of it (train_db_block()) instead, the form of
 * tadah train. */
struct JoinedIncludes {
  std::string above, below;
};

JoinedIncludes write_joined_includes(bool block = false) {
  if (block) {
    write_retrain("above.train",
                  "RCUT2B 6.0\nCONFIG pot.tadah\n" + train_db_block());
    write_retrain("below.train",
                  "CONFIG pot.tadah\nRCUT2B 6.0\n" + train_db_block());
  } else {
    std::ofstream("above.train")
        << "RCUT2B 6.0\nCONFIG pot.tadah\nDBFILE train.db\n";
    std::ofstream("below.train")
        << "CONFIG pot.tadah\nDBFILE train.db\nRCUT2B 6.0\n";
  }
  const std::size_t r = line_of_key("pot.tadah", "RCUT2B");
  REQUIRE(r > 0u);
  const std::string pot = "line " + std::to_string(r) + " of pot.tadah";
  const std::string counts =
      "TYPE2B names 2 descriptors (D2_Blip5, D2_BP) but RCUT2B has 3 values, "
      "set on ";
  const std::string one =
      ": each descriptor takes one RCUT2B value, in the order of the TYPE2B "
      "lines";
  return {counts + "line 1 of above.train and on " + pot +
              " (CONFIG on line 2 of above.train)" + one,
          counts + pot + " (CONFIG on line 1 of below.train) and on line " +
              (block ? "2" : "3") + " of below.train" + one};
}

}  // namespace

/* `tadah train -c` of a file that includes the D2_mJoin potential pot.tadah
 * (D2_Blip5 RCUT2B 5, D2_BP 4.5: write_old_potential) with CONFIG, holds the
 * FITMODE block of its retrain (write_joined_includes(true)) and has
 * "RCUT2B 6.0" above the CONFIG line exits 1 with "TYPE2B names 2
 * descriptors (D2_Blip5, D2_BP) but RCUT2B has 3 values, set on line 1 of
 * above.train and on line <r> of pot.tadah (CONFIG on line 2 of
 * above.train): each descriptor takes one RCUT2B value, in the order of the
 * TYPE2B lines" and writes no potential; below the CONFIG line likewise
 * ("set on line <r> of pot.tadah (CONFIG on line 1 of below.train) and on
 * line 2 of below.train"). Pins: old_pot.tadah (1.5.0 values) included by
 * a file of no other line but the FITMODE block retrains with its values
 * reported and left out.
 * Before the fix: above.train exited 0 and wrote RCUT2B 6 5 (D2_BP's
 * cutoff 5), with "WARNING: Part of RCUT2B (4.5) is ignored: ... the
 * potential works unchanged without it"; below.train exited 0, 6.0
 * ignored with a WARNING. Before the files held their FITMODE block: each
 * had the line "DBFILE train.db" below its CONFIG line (below.train its
 * RCUT2B line on line 3), and old.train had its CONFIG line alone, the
 * DBFILE line of the copy old_pot.tadah giving the data. */
TEST_CASE("Subcommand: train: a line of RCUT2B in a file that includes a "
          "D2_mJoin potential is refused naming both lines",
          "[TadahCLI][train][retrain][config-include][potential]") {
  ScratchCwd cwd("joined_include_rcut");
  write_old_potential();
  const JoinedIncludes refusals = write_joined_includes(true);
  {
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "above.train", "-o", "above.tadah"});
    const std::string rep = reported(r);
    INFO("-c above.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, refusals.above));
    CHECK_FALSE(std::filesystem::exists("above.tadah"));
  }
  {
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "below.train", "-o", "below.tadah"});
    const std::string rep = reported(r);
    INFO("-c below.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, refusals.below));
    CHECK_FALSE(std::filesystem::exists("below.tadah"));
  }
  {
    write_retrain("old.train", "CONFIG old_pot.tadah\n" + train_db_block());
    const auto before = reported_before();
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "old.train", "-o", "old_retrained.tadah"});
    INFO("-c old.train: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    check_reported(r.err, before);
    CHECK(pot_key("old_retrained.tadah", "RCUT2B") ==
          std::vector<std::string>{"5", "4.5"});
  }
}

/* Pins: `tadah predict -p` of a potential with values its descriptors do
 * not take (old_pot.tadah without its DBFILE line) exits 0 with the
 * WARNINGs, given once per key and process. Before the fix: passes as
 * well. */
TEST_CASE("Subcommand: predict -p of a potential with values its "
          "descriptors do not take loads with the WARNINGs",
          "[TadahCLI][predict][potential]") {
  ScratchCwd cwd("predict_old_pot");
  write_old_potential();
  std::ofstream("old.tadah") << with_line(slurp("old_pot.tadah"), "DBFILE", "");
  const auto before = reported_before();
  const CliRun r =
      run_tadah({"tadah", "predict", "-p", "old.tadah", "-d", "train.db"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  check_reported(r.err, before);
}

/* `tadah analysis check_bounds -c --hpotarget`, `tadah analysis
 * suggest_bounds -c` and `tadah analysis bfunc -c` of above.train (an RCUT2B
 * line above the CONFIG line of the D2_mJoin potential) exit 1 with the
 * refusal of the retrain. --hpotarget is retired: its refusal reads the
 * target file as check_bounds read it, against the configuration, which
 * gives the refusal of the retrain, and prints no configuration.
 * Before the fix: each read RCUT2B 6 5 (the line moved D2_BP's cutoff) and
 * went on: check_bounds and suggest_bounds without the refusal,
 * suggest_bounds and bfunc with exit 0. */
TEST_CASE("Subcommand: analysis: a line of RCUT2B in a file that includes a "
          "D2_mJoin potential is refused naming both lines",
          "[TadahCLI][analysis][config-include][potential]") {
  ScratchCwd cwd("joined_include_analysis");
  write_old_potential();
  const JoinedIncludes refusals = write_joined_includes();
  std::ofstream("config.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\nOPTIM CGRID2B (1) 1.5 2.5\n";
  const std::vector<std::vector<std::string>> runs = {
      {"tadah", "analysis", "check_bounds", "-c", "above.train",
       "--hpotarget", "config.hpo"},
      {"tadah", "analysis", "suggest_bounds", "-c", "above.train", "-o",
       "block.hpo"},
      {"tadah", "analysis", "bfunc", "-c", "above.train", "--type", "2b",
       "-r", "1", "5", "5", "-o", "b.out"}};
  for (const auto& args : runs) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(args[2] << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, refusals.above));
    if (args[2] == "check_bounds")
      CHECK(r.out.empty());
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* `tadah hpo -c above.train` and `tadah hpo --check -c below.train` (an
 * RCUT2B line above or below the CONFIG line of the D2_mJoin potential, the
 * seed of the search) exit 1 with the refusal of the retrain and write no
 * best_pot.tadah.
 * Before the fix: the search ran from RCUT2B 6 5 (exit 0, best_pot.tadah
 * with RCUT2B 6 5), and the check passed with 6.0 ignored. */
TEST_CASE("Subcommand: hpo: a line of RCUT2B in a file that includes the "
          "seed potential is refused naming both lines",
          "[TadahCLI][solvers][config-include][potential]") {
  ScratchCwd cwd("joined_include_nfp");
  write_old_potential();
  const JoinedIncludes refusals = write_joined_includes();
  std::ofstream("config.val") << "DBFILE train.db\n";
  std::ofstream("config.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 2\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\nOPTIM CGRID2B (1) 1.5 2.5\n";
  {
    const CliRun r = run_tadah({"tadah", "hpo", "-c", "above.train",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    const std::string rep = reported(r);
    INFO("hpo -c above.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, refusals.above));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    const CliRun r = run_tadah({"tadah", "hpo", "--check", "-c",
                                "below.train", "--hpotarget", "config.hpo",
                                "--validation", "config.val"});
    const std::string rep = reported(r);
    INFO("hpo --check -c below.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, refusals.below));
  }
}
#endif  // TADAH_ENABLE_SOLVERS

/* ---------------------------------------------------------------------------
 * A line appended to a copy of a potential. A key of the potential's
 * descriptors (its RCTYPE2B, RCUT2B and list lines) is set by the line the
 * potential has for it, and its TYPE2B and TYPEMB keys by the lines tadah
 * writes for them: a command that reads the copy with -c refuses a second
 * line of the key in the copy, naming both, and a TYPE line outside those
 * tadah writes, and the copy changes a value only when its line is edited.
 * Values of one line that the descriptors do not take (a potential of
 * Tadah! 1.5.0) get the WARNING, and a copy read for prediction is read
 * with the values of all its lines.
 * ------------------------------------------------------------------------- */
namespace {

/* The numbers of the lines of @p file whose first word is @p key. */
std::vector<std::size_t> lines_of_key(const std::string& file,
                                      const std::string& key) {
  std::ifstream in(file);
  std::vector<std::size_t> out;
  std::size_t n = 0;
  for (std::string l; std::getline(in, l);) {
    ++n;
    std::istringstream ls(l);
    std::string k;
    if (ls >> k && k == key) out.push_back(n);
  }
  return out;
}

/* Trains single.tadah (TYPE2B D2_Blip5 2 2 Ta Ta, RCUT2B 5.6) on train.db
 * (kRetrainTaDb; single.train, with its FITMODE block), then writes
 * copy.tadah: single.tadah with "RCUT2B 6.0" appended (no DBFILE line: a
 * potential with the format line holds the keys of its model alone, and
 * the refusal of the appended line is that of the parse, which comes
 * before any refusal of a run). */
void write_appended_copy() {
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  write_plain_fit("single.train",
                  "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
                  "TYPE2B D2_Blip5 2 2 Ta Ta\nRCTYPE2B Cut_PT\nRCUT2B 5.6\n"
                  "CGRID2B 2 3\nSGRID2B 1 1\nBIAS true\n"
                  "MODEL M_BLR BF_Linear\n"
                  "\n"
                  "FITMODE\n"
                  "    VERBOSE 0\n"
                  "    DATA\n"
                  "        DBFILE train.db\n"
                  "    ENDDATA\n"
                  "    STAGE1\n"
                  "        OBJECTIVE\n"
                  "            LAMBDA 1e-3\n"
                  "        ENDOBJECTIVE\n"
                  "    ENDSTAGE1\n"
                  "ENDFITMODE\n");
  const CliRun t = run_tadah({"tadah", "train", "-c", "single.train", "-o",
                              "single.tadah"});
  INFO("train stderr:\n" << t.err << t.what);
  REQUIRE(t.status == 0);
  std::ofstream("copy.tadah") << slurp("single.tadah") << "RCUT2B 6.0\n";
}

/* The refusal of @p key set on the lines @p at of @p file, a potential,
 * by the command @p words ("tadah train"). */
std::string appended_refusal(const std::string& key,
                             const std::vector<std::size_t>& at,
                             const std::string& file,
                             const std::string& words) {
  std::string on;
  for (std::size_t i = 0; i < at.size(); ++i)
    on += std::string(i == 0 ? "" : i + 1 == at.size() ? " and on " : ", on ") +
          "line " + std::to_string(at[i]) + " of " + file;
  return "Key " + key + " is set on " + on +
         ", lines of one potential (a file with WEIGHTS): " + words +
         " reads a key of a potential's descriptors from the line the "
         "potential has for it, and a potential's value is changed by "
         "editing its line in a copy of the potential (the Training page of "
         "the documentation, Retraining from a potential)";
}

/* The refusal, by the command @p words, of the TYPE line @p outside of
 * @p file, a potential whose lines of the TYPE key @p key are @p written
 * (as tadah writes them) and @p outside: it names the line and those lines,
 * and says how a potential has them. */
std::string type_outside_refusal(const std::string& key, std::size_t outside,
                                 const std::vector<std::size_t>& written,
                                 const std::string& file,
                                 const std::string& words) {
  const std::string lines =
      written.size() == 1
          ? "line " + std::to_string(written.front())
          : "lines " + std::to_string(written.front()) +
                (written.size() == 2 ? " and " : " to ") +
                std::to_string(written.back());
  return "Line " + std::to_string(outside) + " of " + file + " is a " + key +
         " line of a potential (a file with WEIGHTS) outside its " + key +
         (written.size() == 1 ? " line (" : " lines (") + lines + "): " +
         words + " reads the " + key +
         " key of a potential from the lines tadah writes for it, which "
         "follow one another, a new line at each descriptor's name, and a "
         "potential's value is changed by editing its line in a copy of the "
         "potential (the Training page of the documentation, Retraining from "
         "a potential)";
}

}  // namespace

/* `tadah train -c` of a copy of a potential with a line of a key of its
 * descriptors appended exits 1, naming the key and both lines, and writes
 * no potential:
 *  - copy.tadah, the single D2_Blip5 potential (RCUT2B 5.6) with "RCUT2B
 *    6.0" appended: "Key RCUT2B is set on line <a> of copy.tadah and on
 *    line <b> of copy.tadah, lines of one potential (a file with WEIGHTS):
 *    tadah train reads a key of a potential's descriptors from the line the
 *    potential has for it, and a potential's value is changed by editing
 *    its line in a copy of the potential (the Training page of the
 *    documentation, Retraining from a potential)";
 *  - type.tadah, the same potential with "TYPE2B D2_Blip5 2 2 Ta W"
 *    appended: "Line <b> of type.tadah is a TYPE2B line of a potential (a
 *    file with WEIGHTS) outside its TYPE2B line (line <a>): tadah train
 *    reads the TYPE2B key of a potential from the lines tadah writes for
 *    it, which follow one another, a new line at each descriptor's name,
 *    and a potential's value is changed by editing its line in a copy of
 *    the potential (...)";
 *  - jcopy.tadah, the D2_mJoin potential of write_old_potential() (its three
 *    TYPE2B lines are its line) with "RCUT2B 6" appended;
 *  - jadd.tadah, old_pot.tadah of write_old_potential() (the D2_mJoin
 *    potential with the values 1.5.0 kept, RCTYPE2B Cut_PT Cut_PT
 *    Cut_Tanh and RCUT2B 5 4.5 6) with "TYPE2B D2_LJ Ta Ta" appended: the
 *    refusal of its fourth TYPE2B line, outside its first three ("lines <a>
 *    to <c>").
 * The copies have the format line and no line of a fit: the refusal of the
 * appended line is that of the parse. Until every reader held a potential
 * to the lines of its model, each copy had a "DBFILE train.db" line too,
 * which the parse now refuses first.
 * Before the fix of the TYPE lines: jadd.tadah trained (exit 0) without a
 * message, D2_LJ taking the values Cut_Tanh and 6 that the WARNINGs of
 * old_pot.tadah report as ignored, and the refusal of type.tadah said "(a
 * D2_mJoin line has one line per descriptor, each starting with the
 * descriptor's name)".
 * Before the fix of the refusal of a TYPE line: it named every TYPE2B line
 * ("Key TYPE2B is set on line <a> of jadd.tadah, on line ... and on line
 * <d> of jadd.tadah, lines of one potential (a file with WEIGHTS): tadah
 * train reads a key of a potential's descriptors from the line the
 * potential has for it (the TYPE2B lines of a potential follow one
 * another, a new line at each descriptor's name, as tadah writes them),
 * ...").
 * Before the fix: copy.tadah trained (exit 0) with RCUT2B 6.0, after
 * "WARNING: Part of RCUT2B (5.59999999999999964) is ignored: TYPE2B D2_Blip5
 * takes one RCUT2B value, and its cutoff is the largest, 6.0; ...", which
 * exists for the one line of a 1.5.0 potential, and jcopy.tadah with "Part
 * of RCUT2B (6) is ignored ..."; type.tadah was refused by the count of
 * another key ("TYPE2B names 2 descriptors (D2_Blip5, D2_Blip5) but RCTYPE2B
 * has 1 value, ..."), which did not name the appended line as the
 * change.
 * The copies keep the form without a FITMODE block: the refusal of a line
 * appended to a copy of a potential given with -c is its subject. */
TEST_CASE("Subcommand: train -c of a copy of a potential with a line of a "
          "key of its descriptors appended is refused naming both lines",
          "[TadahCLI][train][retrain][potential]") {
  ScratchCwd cwd("appended_copy");
  write_appended_copy();
  {
    const auto at = lines_of_key("copy.tadah", "RCUT2B");
    REQUIRE(at.size() == 2u);
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "copy.tadah", "-o", "re.tadah"});
    const std::string rep = reported(r);
    INFO("copy.tadah: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, appended_refusal("RCUT2B", at, "copy.tadah",
                                         "tadah train")));
    CHECK_FALSE(std::filesystem::exists("re.tadah"));
  }
  {
    std::ofstream("type.tadah")
        << slurp("single.tadah") << "TYPE2B D2_Blip5 2 2 Ta W\n";
    const auto at = lines_of_key("type.tadah", "TYPE2B");
    REQUIRE(at.size() == 2u);
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "type.tadah", "-o", "re_type.tadah"});
    const std::string rep = reported(r);
    INFO("type.tadah: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, type_outside_refusal("TYPE2B", at[1], {at[0]},
                                             "type.tadah", "tadah train")));
    CHECK_FALSE(std::filesystem::exists("re_type.tadah"));
  }
  {
    write_old_potential();
    std::ofstream("jcopy.tadah") << slurp("pot.tadah") << "RCUT2B 6\n";
    const auto at = lines_of_key("jcopy.tadah", "RCUT2B");
    REQUIRE(at.size() == 2u);
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "jcopy.tadah", "-o", "re_joined.tadah"});
    const std::string rep = reported(r);
    INFO("jcopy.tadah: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, appended_refusal("RCUT2B", at, "jcopy.tadah",
                                         "tadah train")));
    CHECK_FALSE(std::filesystem::exists("re_joined.tadah"));
  }
  {
    std::ofstream("jadd.tadah") << slurp("old_pot.tadah")
                                << "TYPE2B D2_LJ Ta Ta\n";
    const auto at = lines_of_key("jadd.tadah", "TYPE2B");
    REQUIRE(at.size() == 4u);
    REQUIRE(at[2] == at[0] + 2);
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "jadd.tadah", "-o", "re_jadd.tadah"});
    const std::string rep = reported(r);
    INFO("jadd.tadah: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, type_outside_refusal("TYPE2B", at[3],
                                             {at[0], at[1], at[2]},
                                             "jadd.tadah", "tadah train")));
    CHECK_FALSE(std::filesystem::exists("re_jadd.tadah"));
  }
}

/* Pins: the values of one line of a potential that its descriptor does not
 * take get the WARNING: old.tadah, the single D2_Blip5 potential with
 * its RCUT2B line "RCUT2B 5.6 6.0" (as tadah 1.5.0 wrote such lines),
 * retrains (`tadah train -c old.train`, a configuration that includes it
 * with CONFIG and holds the FITMODE block of its data and its LAMBDA;
 * exit 0) with "WARNING: Part of RCUT2B (5.6) is
 * ignored: TYPE2B D2_Blip5 takes one RCUT2B value, and its cutoff is the
 * largest, 6.0; the potential works unchanged with RCUT2B 6.0 alone"
 * (given once per process), and the potential written has RCUT2B 6.
 * Before the fix: passes as well (a pin of the 1.5.0 form, which a line
 * appended to a copy is not). */
TEST_CASE("Subcommand: train -c of a potential whose one RCUT2B line has a "
          "value its descriptor does not take retrains with the WARNING",
          "[TadahCLI][train][retrain][potential]") {
  ScratchCwd cwd("one_line_extra");
  write_appended_copy();
  std::ofstream("old.tadah")
      << with_line(slurp("single.tadah"), "RCUT2B", "RCUT2B 5.6 6.0");
  write_retrain("old.train", "CONFIG old.tadah\n" + train_db_block());
  const bool before = tadah::core::ignored_key_reported("RCUT2B");
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "old.train", "-o", "re_old.tadah"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(contains(r.err,
                 "WARNING: Part of RCUT2B (5.6) is ignored: TYPE2B D2_Blip5 "
                 "takes one RCUT2B value, and its cutoff is the largest, 6.0; "
                 "the potential works unchanged with RCUT2B 6.0 alone") ==
        !before);
  CHECK(pot_key("re_old.tadah", "RCUT2B") == std::vector<std::string>{"6"});
}

/* Pins: `tadah predict -p` of a copy of the single D2_Blip5 potential whose
 * RCUT2B lines are "RCUT2B 5.6" and an appended "RCUT2B 6.0" (no DBFILE
 * line) loads (exit 0, energy.pred written) with "WARNING: Part of RCUT2B
 * (5.6) is ignored: TYPE2B D2_Blip5 takes one RCUT2B value, and its cutoff
 * is the largest, 6.0; the potential works unchanged with RCUT2B 6.0
 * alone" (given once per process): a potential read for prediction is read
 * with the values of all its lines, as if they were on its one line.
 * Before the fix: passes as well (a pin). */
TEST_CASE("Subcommand: predict -p of a copy of a potential with an RCUT2B "
          "line appended loads with the WARNING",
          "[TadahCLI][predict][potential]") {
  ScratchCwd cwd("appended_predict");
  write_appended_copy();
  std::ofstream("pcopy.tadah")
      << with_line(slurp("single.tadah"), "RCUT2B", "RCUT2B 5.6")
      << "RCUT2B 6.0\n";
  const bool before = tadah::core::ignored_key_reported("RCUT2B");
  const CliRun r =
      run_tadah({"tadah", "predict", "-p", "pcopy.tadah", "-d", "train.db"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("energy.pred"));
  CHECK(contains(r.err,
                 "WARNING: Part of RCUT2B (5.6) is ignored: TYPE2B D2_Blip5 "
                 "takes one RCUT2B value, and its cutoff is the largest, 6.0; "
                 "the potential works unchanged with RCUT2B 6.0 alone") ==
        !before);
}

/* `tadah analysis check_bounds -c --hpotarget`, `analysis suggest_bounds
 * -c`, `analysis dataset_stats -c` and `analysis bfunc -c` of copy.tadah
 * (the single D2_Blip5 potential with "RCUT2B 6.0" appended) exit 1, each
 * refusal naming both RCUT2B lines and its command ("tadah analysis
 * check_bounds reads a key of a potential's descriptors ..."), which their
 * parse gives before the retired --hpotarget is refused, and `tadah hpo
 * --check -c` alike.
 * Before the fix: each read RCUT2B 6.0, the WARNING given, and went on:
 * exit 0. */
TEST_CASE("Subcommand: analysis and hpo -c of a copy of a potential with an "
          "RCUT2B line appended are refused naming both lines",
          "[TadahCLI][analysis][solvers][potential]") {
  ScratchCwd cwd("appended_analysis");
  write_appended_copy();
  const auto at = lines_of_key("copy.tadah", "RCUT2B");
  REQUIRE(at.size() == 2u);
  std::ofstream("config.val") << "DBFILE train.db\n";
  std::ofstream("config.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\nOPTIM CGRID2B (1) 1.5 2.5\n";
  std::vector<std::pair<std::string, std::vector<std::string>>> runs = {
      {"tadah analysis check_bounds",
       {"tadah", "analysis", "check_bounds", "-c", "copy.tadah",
        "--hpotarget", "config.hpo"}},
      {"tadah analysis suggest_bounds",
       {"tadah", "analysis", "suggest_bounds", "-c", "copy.tadah", "-o",
        "block.hpo"}},
      {"tadah analysis dataset_stats",
       {"tadah", "analysis", "dataset_stats", "-c", "copy.tadah", "-o",
        "stats.out"}},
      {"tadah analysis bfunc",
       {"tadah", "analysis", "bfunc", "-c", "copy.tadah", "--type", "2b",
        "-r", "1", "5", "5", "-o", "b.out"}}};
#ifdef TADAH_ENABLE_SOLVERS
  runs.push_back({"tadah hpo",
                  {"tadah", "hpo", "--check", "-c", "copy.tadah",
                   "--hpotarget", "config.hpo", "--validation",
                   "config.val"}});
#endif  // TADAH_ENABLE_SOLVERS
  for (const auto& [words, args] : runs) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(words << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, appended_refusal("RCUT2B", at, "copy.tadah", words)));
  }
}

namespace {

/* A DM_Embed block "ta" of PAIRS Ta Ta (RADIUS 5), for a training
 * configuration. */
const char* kTaEmbedBlock =
    "DESCRIPTOR ta DM_Embed\n  PAIRS Ta Ta\n  DENSITY\n    BASIS Blip5\n"
    "    FORM NONNEG\n    CENTRES 1.0 2.5 4.0\n    ETA 1.5 1.5 1.5\n"
    "    AMPLITUDES 0.4 0.2 0.1\n    CUTOFF\n      TYPE Cut_Poly7\n"
    "      RADIUS 5.0\n    ENDCUTOFF\n  ENDDENSITY\n  EMBEDDING\n"
    "    BASIS Gaussian\n    CENTRES 0.0 0.5 1.0 1.5\n"
    "    WIDTHS 0.5 0.5 0.5 0.5\n    REFERENCE ZERO\n  ENDEMBEDDING\n"
    "ENDDESCRIPTOR\n";

/* A training configuration of D2_Blip5 and of the TYPEMB lines @p typemb
 * (with RCTYPEMB, RCUTMB 4.5, CGRIDMB 2.8 and SGRIDMB 1 for one descriptor
 * of the line) and the block kTaEmbedBlock, on train.db (kRetrainTaDb),
 * with the line @p extra. */
std::string embed_config(const std::string& typemb,
                         const std::string& extra = "") {
  return "DBFILE train.db\nATOM Ta\nWATOM 1\nINIT2B true\n"
         "TYPE2B D2_Blip5 2 2 Ta Ta\nRCTYPE2B Cut_PT\nRCUT2B 5.0\n"
         "CGRID2B 2 3\nSGRID2B 1 1\nBIAS true\nVERBOSE 0\n"
         "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nINITMB true\n" +
         typemb +
         "RCTYPEMB Cut_PT\nRCUTMB 4.5\nCGRIDMB 2.8\nSGRIDMB 1.0\n" +
         extra + kTaEmbedBlock;
}

/* The lines of embed_config() above its TYPEMB lines but DBFILE, VERBOSE 0
 * and LAMBDA 1e-3: the configuration that the writer writes of it holds
 * them. */
const char* const kEmbedModel =
    "ATOM Ta\nWATOM 1\nINIT2B true\n"
    "TYPE2B D2_Blip5 2 2 Ta Ta\nRCTYPE2B Cut_PT\nRCUT2B 5.0\n"
    "CGRID2B 2 3\nSGRID2B 1 1\nBIAS true\n"
    "MODEL M_BLR BF_Linear\nINITMB true\n";

/* The FITMODE block, after a blank line, that the writer writes of the
 * lines DBFILE train.db, VERBOSE 0 and LAMBDA 1e-3 of embed_config(), and
 * of the line AUDIT @p audit when @p audit is not empty. */
std::string embed_block(const std::string& audit = "") {
  return std::string("\n"
                     "FITMODE\n"
                     "    VERBOSE 0\n") +
         (audit.empty() ? "" : "    AUDIT " + audit + "\n") +
         "    DATA\n"
         "        DBFILE train.db\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            LAMBDA 1e-3\n"
         "        ENDOBJECTIVE\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* The configuration that the writer writes of embed_config(@p typemb), with
 * the line "AUDIT <audit>" when @p audit is not empty: kEmbedModel, the
 * lines of the TYPEMB descriptors and the block, then embed_block(). */
std::string embed_plain_fit(const std::string& typemb,
                            const std::string& audit = "") {
  return kEmbedModel + typemb +
         "RCTYPEMB Cut_PT\nRCUTMB 4.5\nCGRIDMB 2.8\nSGRIDMB 1.0\n" +
         kTaEmbedBlock + embed_block(audit);
}

}  // namespace

/* Pins: a potential that tadah train writes for the TYPEMB lines "@ta"
 * then "DM_EAD 0 1 1 Ta Ta" (a DESCRIPTOR block placed before a
 * descriptor) has them on two lines one after the other, "TYPEMB @ta" and
 * "TYPEMB DM_EAD 0 1 1 Ta Ta", as written; a configuration that includes
 * it with CONFIG and holds the FITMODE block of its data and its LAMBDA
 * retrains with train -c (exit 0, re.tadah written), and analysis
 * suggest_bounds -c of copy.train, which includes it with CONFIG and has
 * the line "DBFILE train.db", exits 0. The copy of the potential with
 * that line appended, which analysis suggest_bounds -c read before every
 * reader held a potential to the lines of its model, is refused at the
 * line.
 * Before the fix: the copy was refused as two lines of TYPEMB, exit 1:
 * "Key TYPEMB is set on line <a> of copy.tadah and on line <b> of
 * copy.tadah, lines of one potential (a file with WEIGHTS): tadah train
 * reads a key of a potential's descriptors from the line the potential has
 * for it (a DM_mJoin line has one line per descriptor, each starting with
 * the descriptor's name), ...". */
TEST_CASE("Subcommand: train -c of a potential whose TYPEMB lines place a "
          "DESCRIPTOR block before a descriptor retrains",
          "[TadahCLI][train][retrain][potential][embed]") {
  ScratchCwd cwd("block_lines_retrain");
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  write_plain_fit("block.train",
                  embed_plain_fit("TYPEMB @ta\nTYPEMB DM_EAD 0 1 1 Ta Ta\n"));
  {
    const CliRun t = run_tadah(
        {"tadah", "train", "-c", "block.train", "-o", "block.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  const auto at = lines_of_key("block.tadah", "TYPEMB");
  REQUIRE(at.size() == 2u);
  CHECK(at[1] == at[0] + 1);
  std::ofstream("copy.tadah") << slurp("block.tadah") << "DBFILE train.db\n";
  std::ofstream("copy.train") << "CONFIG block.tadah\nDBFILE train.db\n";
  write_retrain("re.train", "CONFIG block.tadah\n" + train_db_block());
  {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "re.train", "-o", "re.tadah"});
    INFO("train -c re.train: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("re.tadah"));
  }
  {
    const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                "copy.train", "-o", "block.hpo"});
    INFO("suggest_bounds -c copy.train: status " << r.status << "\n"
                                                 << reported(r));
    CHECK(r.status == 0);
  }
  {
    const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                "copy.tadah", "-o", "copy.hpo"});
    INFO("suggest_bounds -c copy.tadah: status " << r.status << "\n"
                                                 << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r),
                   "Key DBFILE on line " +
                       std::to_string(lines_in(slurp("block.tadah")) + 1) +
                       " of copy.tadah is not accepted here: DBFILE is a "
                       "setting of a fit"));
  }
}

namespace {

/* The DM_Embed block "tb", kTaEmbedBlock with the ID tb and RADIUS 4.8. */
std::string tb_embed_block() {
  std::string b = kTaEmbedBlock;
  b.replace(b.find("DESCRIPTOR ta"), 13, "DESCRIPTOR tb");
  b.replace(b.find("RADIUS 5.0"), 10, "RADIUS 4.8");
  return b;
}

/* The values of each line of @p file whose first word is @p key, joined by
 * single blanks ("DM_EAD 0 1 1 Ta Ta"). */
std::vector<std::string> key_line_values(const std::string& file,
                                         const std::string& key) {
  std::ifstream in(file);
  std::vector<std::string> out;
  for (std::string l; std::getline(in, l);) {
    std::istringstream ls(l);
    std::string k, v, text;
    if (!(ls >> k) || k != key) continue;
    while (ls >> v) text += (text.empty() ? "" : " ") + v;
    out.push_back(text);
  }
  return out;
}

}  // namespace

/* A potential whose TYPEMB key places a DESCRIPTOR block after a
 * descriptor, or names two blocks, is written on lines that tadah reads,
 * a new TYPEMB line at each block's ID as at each descriptor's name:
 *  - "TYPEMB DM_EAD 0 1 1 Ta Ta" then "TYPEMB @ta" (embed_config()): tadah
 *    train writes "TYPEMB DM_EAD 0 1 1 Ta Ta" and "TYPEMB @ta", one after
 *    the other;
 *  - "TYPEMB @ta" then "TYPEMB @tb", two DM_Embed blocks: "TYPEMB @ta" and
 *    "TYPEMB @tb";
 *  - the two blocks without a TYPEMB line: the same two lines;
 * and for each, tadah predict -p of the potential exits 0 (energy.pred
 * written), and train -c of a configuration that includes it with CONFIG
 * and holds the FITMODE block of its data and its LAMBDA exits 0, writing
 * a potential.
 * Before the fix: each potential was written on one TYPEMB line, "TYPEMB
 * DM_EAD 0 1 1 Ta Ta @ta" or "TYPEMB @ta @tb", which predict -p and train
 * -c refused, exit 1: "Invalid value for key TYPEMB on line <n> of
 * after.tadah: 'DM_EAD 0 1 1 Ta Ta @ta'". */
TEST_CASE("Subcommand: a potential whose TYPEMB key places a DESCRIPTOR "
          "block after a descriptor, or names two blocks, predicts and "
          "retrains",
          "[TadahCLI][train][predict][retrain][potential][embed]") {
  ScratchCwd cwd("block_ids_written");
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  const std::vector<
      std::tuple<std::string, std::string, std::vector<std::string>>>
      cases = {{"after",
                embed_plain_fit("TYPEMB DM_EAD 0 1 1 Ta Ta\nTYPEMB @ta\n"),
                {"DM_EAD 0 1 1 Ta Ta", "@ta"}},
               {"two",
                kEmbedModel + std::string("TYPEMB @ta\nTYPEMB @tb\n") +
                    kTaEmbedBlock + tb_embed_block() + embed_block(),
                {"@ta", "@tb"}},
               {"notype",
                kEmbedModel + std::string(kTaEmbedBlock) + tb_embed_block() +
                    embed_block(),
                {"@ta", "@tb"}}};
  for (const auto& [name, config, typemb] : cases) {
    CAPTURE(name);
    write_plain_fit(name + ".train", config);
    const std::string pot = name + ".tadah";
    {
      const CliRun t =
          run_tadah({"tadah", "train", "-c", name + ".train", "-o", pot});
      INFO("train: status " << t.status << "\n" << reported(t));
      REQUIRE(t.status == 0);
    }
    CHECK(key_line_values(pot, "TYPEMB") == typemb);
    const auto at = lines_of_key(pot, "TYPEMB");
    CHECK(at.size() == 2u);
    if (at.size() == 2u) CHECK(at[1] == at[0] + 1);
    {
      std::filesystem::remove("energy.pred");
      const CliRun r =
          run_tadah({"tadah", "predict", "-p", pot, "-d", "train.db"});
      INFO("predict -p: status " << r.status << "\n" << reported(r));
      CHECK(r.status == 0);
      CHECK(std::filesystem::exists("energy.pred"));
    }
    {
      const std::string retrain = name + "_re.train";
      write_retrain(retrain, "CONFIG " + pot + "\n" + train_db_block());
      const std::string re = name + "_re.tadah";
      const CliRun r = run_tadah({"tadah", "train", "-c", retrain, "-o", re});
      INFO("train -c: status " << r.status << "\n" << reported(r));
      CHECK(r.status == 0);
      CHECK(std::filesystem::exists(re));
    }
  }
}

/* Pins: a copy of a D2_mJoin potential (pot.tadah of write_old_potential(),
 * its TYPE2B lines "D2_mJoin", "D2_Blip5 2 2 Ta Ta" and "D2_BP 2 2 Ta Ta")
 * with a comment line between its first two TYPE2B lines and a blank line
 * between the last two retrains (exit 0, re.tadah written): the TYPE2B
 * lines follow one another with only a comment and a blank line between
 * them. The copy with the format line (commented.tadah) retrains as the
 * potential that a configuration with the FITMODE block of its data
 * includes; the copy as an earlier release wrote it (no format line, no
 * record) with "DBFILE train.db" appended (old_commented.tadah) retrains as
 * the configuration that tadah train prints as it refuses the copy, which
 * includes the file that tadah upgrade writes of it
 * (train_printed_upgraded()).
 * Before the fix: refused as three lines of TYPE2B, exit 1 ("Key TYPE2B is
 * set on line <a> of commented.tadah, on line <a+2> ... and on line <a+4>
 * ..., lines of one potential (a file with WEIGHTS): ...").
 * The earlier copy keeps the form without a FITMODE block: a copy of a
 * potential, its lines read as the lines of one potential, is its subject.
 * Until every reader held a potential to the lines of its model: the copy
 * with the format line and the DBFILE line was the one copy, and its
 * refusal printed the configuration that included it. */
TEST_CASE("Subcommand: train -c of a copy of a potential with a comment and "
          "a blank line between its TYPE2B lines retrains",
          "[TadahCLI][train][retrain][potential]") {
  ScratchCwd cwd("type_lines_comment");
  write_old_potential();
  // The text @p pot with the comment and the blank line among its TYPE2B
  // lines.
  const auto commented = [](const std::string& pot) {
    int n = 0;
    std::istringstream in(pot);
    std::string out;
    for (std::string line; std::getline(in, line);) {
      std::istringstream ls(line);
      std::string k;
      ls >> k;
      if (k == "TYPE2B" && ++n == 2) out += "# the D2_Blip5 line\n";
      if (k == "TYPE2B" && n == 3) out += "\n";
      out += line + "\n";
    }
    REQUIRE(n == 3);
    return out;
  };
  std::ofstream("commented.tadah") << commented(slurp("pot.tadah"));
  write_retrain("commented.train",
                "CONFIG commented.tadah\n" + train_db_block());
  {
    const CliRun r = run_tadah({"tadah", "train", "-c", "commented.train",
                                "-o", "re.tadah"});
    INFO("commented.train: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("re.tadah"));
  }
  std::filesystem::remove("re.tadah");
  std::ofstream("old_commented.tadah")
      << commented(earlier_form(slurp("pot.tadah"))) << "DBFILE train.db\n";
  const CliRun r =
      train_printed_upgraded("old_commented.tadah", {"-o", "re.tadah"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("re.tadah"));
}

/* Pins: tadah train with AUDIT warn and with AUDIT error (in the FITMODE
 * block of embed_plain_fit()), and analysis suggest_bounds, of a
 * configuration whose TYPEMB lines place the DESCRIPTOR block among DM_EAD
 * 0 1 1 Ta Ta on bcc Ta (embed_config()):
 * "DM_mJoin", "@ta", "DM_EAD 0 1 1 Ta Ta" and "DM_mJoin", "DM_EAD 0 1 1 Ta
 * Ta", "@ta" each exit 0 (the descriptor's cutoff, 4.5, holds the Ta-Ta
 * neighbours), and suggest_bounds writes an "OPTIM RCUTMB (1)" line.
 * Before the fix: the audit and suggest_bounds read the element pairs of
 * DM_EAD from the whole TYPEMB key: the first layout exited 1 under AUDIT
 * warn, AUDIT error and in suggest_bounds ("ERROR: TYPEMB DM_mJoin takes 3
 * parameters before its element pairs; parameter 2, the number of CGRIDMB
 * values, must be a non-negative integer, not \"DM_EAD\": ..."); the
 * second exited 1 under AUDIT error ("FAIL DM_EAD.RCUTMB: RCUTMB = 4.5: no
 * (1, Ta) or (Ta, @ta) pair of atoms of the dataset lies within it, ..."),
 * and suggest_bounds gave it no OPTIM RCUTMB line ("no OPTIM line: no (1,
 * Ta) or (Ta, @ta) pair of atoms of the data ..."). */
TEST_CASE("Subcommand: train with AUDIT and analysis suggest_bounds of a "
          "descriptor placed among DESCRIPTOR blocks",
          "[TadahCLI][train][analysis][audit][embed]") {
  ScratchCwd cwd("block_lines_audit");
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  int n = 0;
  for (const char* typemb :
       {"TYPEMB DM_mJoin\nTYPEMB @ta\nTYPEMB DM_EAD 0 1 1 Ta Ta\n",
        "TYPEMB DM_mJoin\nTYPEMB DM_EAD 0 1 1 Ta Ta\nTYPEMB @ta\n"}) {
    CAPTURE(typemb);
    for (const char* audit : {"warn", "error"}) {
      CAPTURE(audit);
      const std::string cfg = "e" + std::to_string(++n) + ".train";
      write_plain_fit(cfg, embed_plain_fit(typemb, audit));
      const CliRun r = run_tadah(
          {"tadah", "train", "-c", cfg, "-o", "e" + std::to_string(n) +
                                                  ".tadah"});
      INFO("train: status " << r.status << "\n" << reported(r));
      CHECK(r.status == 0);
    }
    const std::string cfg = "s" + std::to_string(++n) + ".train";
    std::ofstream(cfg) << embed_config(typemb);
    const std::string out = "s" + std::to_string(n) + ".hpo";
    const CliRun r = run_tadah(
        {"tadah", "analysis", "suggest_bounds", "-c", cfg, "-o", out});
    INFO("suggest_bounds: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(slurp(out), "\nOPTIM RCUTMB (1) "));
  }
}

/* ---- [audit]: each element pair of a descriptor's line ----------------- */

namespace {

/* Two 20 A cells of two Ta and two W atoms: the (Ta, Ta) distances are
 * 2.86 and 2.9 A, the (W, W) ones 2.5 and 2.55 A, and the (Ta, W) ones from
 * 2.4 A. */
const char* const kTaWDb =
    "taw1\n1.0 1.0 1.0\n-40.0 0.0\n"
    "20.0 0.0 0.0\n0.0 20.0 0.0\n0.0 0.0 20.0\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.0 0.0 0.0  0.0 0.0 0.0\nTa 2.86 0.0 0.0  0.0 0.0 0.0\n"
    "W 0.0 2.4 0.0  0.0 0.0 0.0\nW 0.0 2.4 2.5  0.0 0.0 0.0\n"
    "\n"
    "taw2\n1.0 1.0 1.0\n-39.0 0.0\n"
    "20.0 0.0 0.0\n0.0 20.0 0.0\n0.0 0.0 20.0\n"
    "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
    "Ta 0.0 0.0 0.0  0.0 0.0 0.0\nTa 2.9 0.0 0.0  0.0 0.0 0.0\n"
    "W 0.0 2.45 0.0  0.0 0.0 0.0\nW 0.0 2.45 2.55  0.0 0.0 0.0\n"
    "\n";

/* A training configuration of TYPE2B D2_Blip5 2 2 Ta Ta W W on taw.db
 * (kTaWDb) with RCUT2B @p rcut and AUDIT error, at VERBOSE 1 (the findings
 * of check_bounds are WARNINGs). */
std::string ta_w_pairs_config(const std::string& rcut) {
  return "DBFILE taw.db\nATOM Ta W\nWATOM 73 74\nINIT2B true\n"
         "INITMB false\nTYPE2B D2_Blip5 2 2 Ta Ta W W\nRCTYPE2B Cut_PT\n"
         "RCUT2B " + rcut + "\nCGRID2B 1 2\nSGRID2B 1 1\nBIAS false\n"
         "VERBOSE 1\nMODEL M_BLR BF_Linear\nLAMBDA 1e-3\nAUDIT error\n";
}

/* The configuration that the writer writes of ta_w_pairs_config(@p rcut)
 * whose TYPE2B line has the element pairs @p pairs: its FITMODE block of
 * VERBOSE 1, AUDIT error, DBFILE taw.db and LAMBDA 1e-3. */
std::string ta_w_pairs_plain_fit(const std::string& rcut,
                                 const std::string& pairs = "Ta Ta W W") {
  return "ATOM Ta W\nWATOM 73 74\nINIT2B true\n"
         "INITMB false\nTYPE2B D2_Blip5 2 2 " + pairs +
         "\nRCTYPE2B Cut_PT\n"
         "RCUT2B " + rcut + "\nCGRID2B 1 2\nSGRID2B 1 1\nBIAS false\n"
         "MODEL M_BLR BF_Linear\n"
         "\n"
         "FITMODE\n"
         "    VERBOSE 1\n"
         "    AUDIT error\n"
         "    DATA\n"
         "        DBFILE taw.db\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            LAMBDA 1e-3\n"
         "        ENDOBJECTIVE\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* On the Ta-W data (kTaWDb), TYPE2B D2_Blip5 2 2 Ta Ta W W with RCUT2B 2.6,
 * which holds the (W, W) distances (from 2.5 A) and no (Ta, Ta) one (from
 * 2.86 A), is refused under AUDIT error, each pair of the line judged on its
 * own: tadah train exits 1, naming the finding "D2_Blip5.RCUT2B: RCUT2B =
 * 2.6 holds no (Ta, Ta) pair of atoms of the dataset: the (Ta, Ta) pair
 * adds nothing to the descriptor, which sums over its other element pairs
 * alone." (the statistics of the audit reach the cutoff), and writes no
 * potential; `tadah train --dry-run` of a nested fit of that configuration
 * (near_nested.train: near.train and a search of CGRID2B (1), written as
 * one configuration) exits 1 with that finding; tadah analysis
 * check_bounds of a box RCUT2B 2.6 to 5 (the configuration that the
 * refusal of a target file of it prints) exits 1, its FAIL at the corner 2.6
 * "RCUT2B = 2.6 is below the smallest (Ta, Ta) neighbour distance of the
 * dataset (2.86 Å): ..." (its statistics reach 5). With RCUT2B 5, which
 * holds every pair of the line, tadah train exits 0 (a pin). tadah train
 * reads each configuration with its FITMODE block (ta_w_pairs_plain_fit);
 * check_bounds reads far.train of the form without it.
 * Before the fix: the pairs of the line were judged together, RCUT2B 2.6
 * holding the (W, W) distances: train wrote a potential whose descriptor is
 * 0 for every Ta atom (exit 0), and tadah hpo --check (the dry run of the
 * nested fit) and check_bounds exited 0. */
TEST_CASE("Subcommand: train, hpo --check and check_bounds judge each "
          "element pair of a descriptor's line on its own",
          "[TadahCLI][train][analysis][solvers][audit]") {
  ScratchCwd cwd("audit_line_pairs");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  const std::string finding =
      "D2_Blip5.RCUT2B: RCUT2B = 2.6 holds no (Ta, Ta) pair of atoms of the "
      "dataset: the (Ta, Ta) pair adds nothing to the descriptor, which sums "
      "over its other element pairs alone.";
  write_plain_fit("near.train", ta_w_pairs_plain_fit("2.6"));
  {
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "near.train", "-o", "near.tadah"});
    const std::string rep = reported(r);
    INFO("train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, finding));
    CHECK_FALSE(std::filesystem::exists("near.tadah"));
  }
#ifdef TADAH_ENABLE_SOLVERS
  {
    /* The validation data: a copy of the training data under a name of
     * its own, as a nest reads each file in one role. */
    std::ofstream("taw_val.db") << kTaWDb;
    std::ofstream("near_nested.train") << "ATOM Ta W\n"
                                          "WATOM 73 74\n"
                                          "INIT2B true\n"
                                          "INITMB false\n"
                                          "TYPE2B D2_Blip5 2 2 Ta Ta W W\n"
                                          "RCTYPE2B Cut_PT\n"
                                          "RCUT2B 2.6\n"
                                          "CGRID2B 1 2\n"
                                          "SGRID2B 1 1\n"
                                          "BIAS false\n"
                                          "MODEL M_BLR BF_Linear\n"
                                          "\n"
                                          "FITMODE\n"
                                          "    STRATEGY NFP\n"
                                          "    VERBOSE 1\n"
                                          "    AUDIT error\n"
                                          "    DATA\n"
                                          "        ID train\n"
                                          "        DBFILE taw.db\n"
                                          "    ENDDATA\n"
                                          "    DATA\n"
                                          "        ID val\n"
                                          "        DBFILE taw_val.db\n"
                                          "    ENDDATA\n"
                                          "    STAGE1\n"
                                          "        TRAINING train\n"
                                          "        OBJECTIVE\n"
                                          "            LAMBDA 1e-3\n"
                                          "        ENDOBJECTIVE\n"
                                          "    ENDSTAGE1\n"
                                          "    STAGE2\n"
                                          "        VALIDATION val\n"
                                          "        FIT   CGRID2B (1) 0.5 1.5\n"
                                          "        OBJECTIVE\n"
                                          "            LOSS L2\n"
                                          "            PC_ERMSE 0 1\n"
                                          "        ENDOBJECTIVE\n"
                                          "        SOLVER\n"
                                          "            LIB NLOPT\n"
                                          "            ALGO LN_SBPLX\n"
                                          "            MAXEVAL 1\n"
                                          "        ENDSOLVER\n"
                                          "    ENDSTAGE2\n"
                                          "ENDFITMODE\n";
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "near_nested.train", "--dry-run"});
    const std::string rep = reported(r);
    INFO("train --dry-run of the nested fit: status " << r.status << "\n"
                                                       << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, finding));
  }
#endif  // TADAH_ENABLE_SOLVERS
  std::ofstream("far.train") << ta_w_pairs_config("5");
  {
    // --hpotarget is retired: the configuration its refusal prints.
    std::ofstream("box.hpo") << "OPTIM RCUT2B (1) 2.6 5\n";
    const CliRun r = check_bounds_printed("far.train", "box.hpo");
    const std::string rep = reported(r);
    INFO("check_bounds: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "D2_Blip5.RCUT2B: RCUT2B = 2.6 is below the smallest "
                        "(Ta, Ta) neighbour distance of the dataset (2.86 "
                        "Å): the (Ta, Ta) pair adds nothing to the "
                        "descriptor"));
  }
  {
    // check_bounds read far.train of the form without the block; tadah
    // train reads the configuration that the writer writes of it.
    write_plain_fit("far.train", ta_w_pairs_plain_fit("5"));
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "far.train", "-o", "far.tadah"});
    INFO("train RCUT2B 5: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("far.tadah"));
  }
}

/* On the Ta-W data (kTaWDb), a pair of a descriptor's line written with *
 * stands for each element pair of the data it matches, each judged on its
 * own, under AUDIT error:
 *  - TYPE2B D2_Blip5 2 2 * * with RCUT2B 2.45, which holds the (Ta, W)
 *    distances (from 2.4 A) and no (Ta, Ta) or (W, W) one: tadah train
 *    exits 1, naming the finding "D2_Blip5.RCUT2B: RCUT2B = 2.45 holds no
 *    (Ta, Ta) or (W, W) pair of atoms of the dataset: the (Ta, Ta) and (W,
 *    W) pairs add nothing to the descriptor, which sums over its other
 *    element pairs alone." (the statistics of the audit reach the cutoff),
 *    and writes no potential;
 *  - TYPE2B D2_Blip5 2 2 Ta * with RCUT2B 2.6, the (Ta, Ta) and (Ta, W)
 *    pairs: exits 1, "D2_Blip5.RCUT2B: RCUT2B = 2.6 holds no (Ta, Ta) pair of
 *    atoms of the dataset: the (Ta, Ta) pair adds nothing to the
 *    descriptor, ...", as Ta Ta Ta W does.
 * Before the fix: a pair with * was judged as one pair, by the distances of
 * every pair it matches together, from 2.4 A: both trained (exit 0). */
TEST_CASE("Subcommand: train judges a pair of a descriptor's line with * as "
          "each element pair of the data it matches",
          "[TadahCLI][train][audit]") {
  ScratchCwd cwd("audit_line_star_pairs");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  write_plain_fit("every.train", ta_w_pairs_plain_fit("2.45", "* *"));
  {
    const CliRun r = run_tadah(
        {"tadah", "train", "-c", "every.train", "-o", "every.tadah"});
    const std::string rep = reported(r);
    INFO("* * at 2.45: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "D2_Blip5.RCUT2B: RCUT2B = 2.45 holds no (Ta, Ta) or "
                        "(W, W) pair of atoms of the dataset: the (Ta, Ta) "
                        "and (W, W) pairs add nothing to the descriptor, "
                        "which sums over its other element pairs alone."));
    CHECK_FALSE(std::filesystem::exists("every.tadah"));
  }
  write_plain_fit("ta.train", ta_w_pairs_plain_fit("2.6", "Ta *"));
  {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "ta.train", "-o", "ta.tadah"});
    const std::string rep = reported(r);
    INFO("Ta * at 2.6: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "D2_Blip5.RCUT2B: RCUT2B = 2.6 holds no (Ta, Ta) pair "
                        "of atoms of the dataset: the (Ta, Ta) pair adds "
                        "nothing to the descriptor"));
    CHECK_FALSE(std::filesystem::exists("ta.tadah"));
  }
}

/* On the Ta-W data (kTaWDb), TYPEMB DM_Blip 0 4 4 Ta Ta Ta W W W with
 * RCUTMB 4.5, CGRIDMB 2.4 3.0 3.6 4.2 and SGRIDMB 5 5 5 5 (supports 0.4 A
 * wide each side), whose first channel misses the (Ta, Ta) distances (2.86
 * and 2.9 A) that the second reaches, and whose every channel reaches a
 * pair of the line: tadah train under AUDIT error trains (exit 0, the
 * potential written), the channels of the density judged together.
 * Before the fix: each channel was judged by each pair on its own: tadah
 * train exited 1, "FAIL DM_Blip.CGRIDMB: CGRIDMB(1) = 2.4 with SGRIDMB(1) =
 * 5: the support of the blip, ... holds no (Ta, Ta) neighbour distance
 * within RCUTMB = 4.5 (2.86 to 2.9 Å), so ρ gets nothing from the (Ta, Ta)
 * pairs of atoms ...", although the descriptor gets the (Ta, Ta) pairs
 * through its second channel. DM_Blip, below C^3, comes from the lines of
 * a potential (grid0.tadah), which a fit reads with a warning. */
TEST_CASE("Subcommand: train with AUDIT error takes a density whose channels "
          "together reach each element pair of its line",
          "[TadahCLI][train][audit]") {
  ScratchCwd cwd("audit_line_pairs_channels");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  std::ofstream("grid0.tadah")
      << "POTENTIAL_FORMAT 1\nATOM Ta W\nWATOM 73 74\nINIT2B false\nINITMB true\n"
         "TYPEMB DM_Blip 0 4 4 Ta Ta Ta W W W\nRCTYPEMB Cut_PT\n"
         "RCUTMB 4.5\nCGRIDMB 2.4 3.0 3.6 4.2\nSGRIDMB 5 5 5 5\nBIAS false\n"
         "MODEL M_BLR BF_Linear\nWEIGHTS 0 0 0 0\n";
  write_plain_fit(
      "grid.train",
      "CONFIG grid0.tadah\n"
      "\n"
      "FITMODE\n"
      "    VERBOSE 1\n"
      "    AUDIT error\n"
      "    DATA\n"
      "        DBFILE taw.db\n"
      "    ENDDATA\n"
      "    STAGE1\n"
      "        OBJECTIVE\n"
      "            LAMBDA 1e-3\n"
      "        ENDOBJECTIVE\n"
      "    ENDSTAGE1\n"
      "ENDFITMODE\n");
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "grid.train", "-o", "grid.tadah"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 0);
  CHECK_FALSE(contains(rep, "FAIL"));
  CHECK(std::filesystem::exists("grid.tadah"));
}

/* On the Ta-W data (kTaWDb), the OPTIM lines `tadah analysis suggest_bounds
 * -c` writes for TYPE2B D2_Blip5 2 2 Ta Ta W W with RCUT2B 5 pass `tadah
 * analysis check_bounds` with that configuration (exit 0; the configuration
 * that the refusal of --hpotarget prints of the two files): the range of the
 * cutoff starts at the largest low end of the ranges of the two pairs, the
 * median of the (Ta, Ta) distances, "OPTIM RCUT2B (1) 2.880000e+00
 * 5.000000e+00", so that each corner holds neighbour distances of each
 * pair, as the audit judges each pair of the line on its own.
 * Before the fix: the range held the range of each pair, from the median of
 * the (W, W) distances, "OPTIM RCUT2B (1) 2.525000e+00 5.000000e+00", whose
 * low end holds no (Ta, Ta) distance: check_bounds of the suggested lines
 * exited 1, "16/32 corners produced FAIL findings". */
TEST_CASE("Subcommand: the OPTIM lines analysis suggest_bounds writes for a "
          "line of several element pairs pass analysis check_bounds",
          "[TadahCLI][analysis][audit]") {
  ScratchCwd cwd("suggest_check_line_pairs");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  std::ofstream("far.train") << ta_w_pairs_config("5");
  {
    const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                "far.train", "-o", "far_sb.hpo"});
    INFO("suggest_bounds: status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
  }
  CHECK(contains(slurp("far_sb.hpo"),
                 "\nOPTIM RCUT2B (1) 2.880000e+00 5.000000e+00\n"));
  // --hpotarget is retired: the configuration its refusal prints.
  const CliRun r = check_bounds_printed("far.train", "far_sb.hpo");
  INFO("check_bounds: status " << r.status << "\n" << reported(r) << "\n"
                               << slurp("far_sb.hpo"));
  CHECK(r.status == 0);
}

/* Pins: `tadah analysis suggest_bounds -c` needs -o, and its configuration
 * refuses an OUTFILE line, which a training configuration uses for the
 * potential file. On the Ta-W data (kTaWDb), with pot.tadah standing for a
 * trained potential:
 *   - `-c far.train` (no -o) exits non-zero at the command line with
 *     "--config requires --outfile" and writes no file;
 *   - `-c out.train -o sb.hpo`, out.train far.train with "OUTFILE
 *     pot.tadah" on its last line, <n>, exits 1 with "Key OUTFILE on line
 *     <n> of out.train is not accepted here: OUTFILE is the option
 *     --outfile (-o) that --config (-c) of tadah analysis suggest_bounds
 *     needs on the command line, not a key of a configuration file of tadah
 *     analysis suggest_bounds", and writes no sb.hpo;
 *   - `-c far.train -o sb.hpo` exits 0 and writes sb.hpo with its OPTIM
 *     lines;
 * pot.tadah is unchanged after each.
 * Before the fix: `-c far.train` printed the lines on standard output and
 * `-c out.train -o sb.hpo` wrote sb.hpo, both exiting 0; `-c out.train`
 * alone wrote the suggestions into pot.tadah, over the potential. */
TEST_CASE("Subcommand: analysis suggest_bounds -c needs -o and refuses an "
          "OUTFILE line of its configuration",
          "[TadahCLI][analysis][suggest_bounds_outfile]") {
  ScratchCwd cwd("suggest_bounds_outfile");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  const std::string config = ta_w_pairs_config("5");
  std::ofstream("far.train") << config;
  std::ofstream("out.train") << config << "OUTFILE pot.tadah\n";
  const std::string potential = "WEIGHTS 1.0 2.0\n";
  std::ofstream("pot.tadah") << potential;
  {
    const CliRun r =
        run_tadah({"tadah", "analysis", "suggest_bounds", "-c", "far.train"});
    const std::string rep = reported(r);
    INFO("-c far.train: status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(contains(rep, "--config requires --outfile"));
    CHECK_FALSE(contains(rep, "OPTIM RCUT2B"));
  }
  {
    const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                "out.train", "-o", "sb.hpo"});
    const std::string rep = reported(r);
    INFO("-c out.train -o sb.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key OUTFILE on line " +
                            std::to_string(lines_in(config) + 1) +
                            " of out.train is not accepted here: OUTFILE is "
                            "the option --outfile (-o) that --config (-c) of "
                            "tadah analysis suggest_bounds needs on the "
                            "command line, not a key of a configuration file "
                            "of tadah analysis suggest_bounds"));
    CHECK_FALSE(std::filesystem::exists("sb.hpo"));
  }
  CHECK(slurp("pot.tadah") == potential);
  {
    const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                "far.train", "-o", "sb.hpo"});
    INFO("-c far.train -o sb.hpo: status " << r.status << "\n"
                                            << reported(r));
    CHECK(r.status == 0);
    CHECK(contains(slurp("sb.hpo"), "\nOPTIM RCUT2B (1) "));
  }
  CHECK(slurp("pot.tadah") == potential);
}

/* Pins: a configuration file given to `tadah hpo -c` refuses an HPOTARGET
 * line at its line, as --hpotarget, which -c needs, gives the target
 * file: `tadah hpo --check -c line.train --hpotarget config.hpo`, line.train
 * "HPOTARGET other.hpo" on line 2, exits 1 with "Key HPOTARGET on line 2
 * of line.train is not accepted here: HPOTARGET is the option --hpotarget
 * that --config (-c) of tadah hpo needs on the command line, not a key of
 * a configuration file of tadah hpo", and writes no best_pot.tadah; the
 * same command line with plain.train, without the line, has no such
 * refusal. The case needs no Nested Fitting build: the configuration is
 * read before the command runs.
 * Before the fix: the line was read and replaced by --hpotarget without a
 * message. */
TEST_CASE("Subcommand: hpo -c refuses an HPOTARGET line of its "
          "configuration",
          "[TadahCLI][exit-status][nfp-input]") {
  ScratchCwd cwd("nfp_nfptarget_line");
  std::ofstream("config.hpo") << "LOSS L2\nPC_ERMSE 0 1\n"
                                 "OPTIM CGRID2B (1) 2.3 2.7\n";
  std::ofstream("line.train") << "DBFILE db.tadah\nHPOTARGET other.hpo\n";
  std::ofstream("plain.train") << "DBFILE db.tadah\n";
  {
    const CliRun r = run_tadah({"tadah", "hpo", "--check", "-c", "line.train",
                                "--hpotarget", "config.hpo"});
    const std::string rep = reported(r);
    INFO("-c line.train: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key HPOTARGET on line 2 of line.train is not "
                        "accepted here: HPOTARGET is the option --hpotarget "
                        "that --config (-c) of tadah hpo needs on the "
                        "command line, not a key of a configuration file of "
                        "tadah hpo"));
    CHECK_FALSE(std::filesystem::exists("best_pot.tadah"));
  }
  {
    const CliRun r = run_tadah({"tadah", "hpo", "--check", "-c",
                                "plain.train", "--hpotarget", "config.hpo"});
    const std::string rep = reported(r);
    INFO("-c plain.train: status " << r.status << "\n" << rep);
    CHECK_FALSE(contains(rep, "is not accepted here"));
  }
}

/* `tadah analysis suggest_bounds -c` of a configuration whose TYPE2B line
 * names D2_Blip5 (line 5 of nocut.train) and which has no RCUT2B line exits
 * 1 before the datasets are read, naming the line, the descriptor and the
 * key: "analysis suggest_bounds: TYPE2B on line 5 of nocut.train names the
 * descriptor D2_Blip5, and the configuration has no RCUT2B line, which gives
 * its cutoff".
 * Before the fix: "ERROR: Key not found in the Context object: RCUT2B"
 * (exit 1), which names neither the command nor the descriptor. */
TEST_CASE("Subcommand: analysis suggest_bounds of a descriptor line without "
          "its cutoff is refused naming the key",
          "[TadahCLI][analysis]") {
  ScratchCwd cwd("suggest_no_cutoff");
  { std::ofstream os("taw.db"); os << kTaWDb; }
  std::ofstream("nocut.train")
      << "DBFILE taw.db\nATOM Ta W\nWATOM 73 74\nINIT2B true\n"
         "TYPE2B D2_Blip5 2 2 Ta Ta\nRCTYPE2B Cut_PT\nCGRID2B 1 2\n"
         "SGRID2B 1 1\n";
  const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                              "nocut.train", "-o", "nocut.hpo"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "analysis suggest_bounds: TYPE2B on line 5 of "
                      "nocut.train names the descriptor D2_Blip5, and the "
                      "configuration has no RCUT2B line, which gives its "
                      "cutoff"));
}

/* `tadah analysis suggest_bounds -c` of a configuration whose many-body
 * term is a DESCRIPTOR block alone (the block of PAIRS Ta Ta and RADIUS 5,
 * kTaEmbedBlock; no TYPEMB, RCUT2B or RCUTMB line) on bcc Ta exits 0 and
 * writes the row of the block's cutoff, "OPTIM TA.DENSITY.CUTOFF.RADIUS (1)
 * 4.500000e+00 5.500000e+00".
 * Before the fix: refused before the block was read, "ERROR: analysis
 * suggest_bounds: RCUTMAX is not set (set RCUT2B / RCUTMB).", exit 1. */
TEST_CASE("Subcommand: analysis suggest_bounds of a configuration of a "
          "DESCRIPTOR block alone",
          "[TadahCLI][analysis][embed]") {
  ScratchCwd cwd("suggest_block_alone");
  { std::ofstream os("train.db"); os << kRetrainTaDb; }
  std::ofstream("block.train")
      << "DBFILE train.db\nATOM Ta\nWATOM 1\nINIT2B false\nINITMB true\n"
         "BIAS true\nVERBOSE 0\nMODEL M_BLR BF_Linear\nLAMBDA 1e-3\n"
      << kTaEmbedBlock;
  const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                              "block.train", "-o", "block.hpo"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(slurp("block.hpo"),
                 "\nOPTIM TA.DENSITY.CUTOFF.RADIUS (1) 4.500000e+00 "
                 "5.500000e+00\n"));
}

/* ---- [published]: the potentials published with the documentation ------
 *
 * The potentials published with the documentation (docs/source/mlips:
 * Tadah.Kr1, Tadah.Kr2 and tadah.n2; ta-dah.kr1 and ta-dah.kr2 are in the
 * file format of the discontinued Ta-dah!, which no Tadah! reads) were fitted
 * by Tadah! before 2.0.0. Each is the file published before it
 * (tests/earlier_published) as `tadah upgrade` writes it: the format line,
 * a training record and the key lines of the model. The earlier file kept
 * the lines of the keys that weighted its fit (EWEIGHT, FWEIGHT, SWEIGHT,
 * retired in 2.0.0) and of the run that wrote it (VERBOSE, NUMERIC) in its
 * training record, the comment block above the key lines that no loader
 * reads; the upgrade drops the retired keys and holds the run setting in
 * the FITMODE block of its record. A potential with retired keys as key
 * lines (a potential of an earlier version) keeps its tests on the fixtures
 * of Tadah! 1.5.0. */

namespace {

/* The 1-based numbers of the lines of @p file whose first word is @p key. */
std::vector<std::size_t> key_line_numbers(const std::string& file,
                                          const std::string& key) {
  std::ifstream in(file);
  std::vector<std::size_t> out;
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);) {
    ++n;
    std::istringstream ls(line);
    std::string first;
    if (ls >> first && first == key) out.push_back(n);
  }
  return out;
}

/* The lines of the training record of the potential file @p file (without
 * the leading "# "), in order. */
std::vector<std::string> training_record_lines(const std::string& file) {
  std::ifstream in(file);
  std::vector<std::string> out;
  bool inside = false;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("# --- training record", 0) == 0) {
      inside = true;
    } else if (line.rfind("# --- end of training record", 0) == 0) {
      inside = false;
    } else if (inside && line.rfind("# ", 0) == 0) {
      out.push_back(line.substr(2));
    }
  }
  return out;
}

/* The number of the lines of @p record whose first word is @p key. */
std::size_t record_key_count(const std::vector<std::string>& record,
                             const std::string& key) {
  return static_cast<std::size_t>(
      std::count_if(record.begin(), record.end(), [&](const std::string& l) {
        std::istringstream ls(l);
        std::string first;
        return ls >> first && first == key;
      }));
}

}  // namespace

/* Pins: for each published potential P (Tadah.Kr1, Tadah.Kr2, tadah.n2,
 * copied into the scratch directory as a user downloads it) and the file E
 * published before it (tests/earlier_published):
 *  - `tadah upgrade -p old/P -o P` of E writes P byte for byte;
 *  - P begins with the format line, POTENTIAL_FORMAT 1; neither P nor E
 *    has a key line of the retired keys of its fit, EWEIGHT, FWEIGHT and
 *    SWEIGHT, or of the run setting of the run that wrote it (VERBOSE for
 *    the Kr potentials, NUMERIC for Tadah!N2);
 *  - E's training record lists the retired keys and the run setting, each
 *    once ("VERBOSE 0", "NUMERIC 15"); P's has none of the retired keys and
 *    holds the run setting as a line of the FITMODE block that the upgrade
 *    reconstructed ("    VERBOSE 0", "    NUMERIC 15", inside FITMODE and
 *    ENDFITMODE), beside the lines that say so;
 *  - `tadah predict -p P -d D` (D a Kr dimer 4 A apart for the Kr
 *    potentials, two N2 molecules for Tadah!N2) exits 0, gives no notice of
 *    a retired key and writes the energies of the file that `tadah upgrade`
 *    writes from E' -- E with the lines of its training record as key
 *    lines, the file as published before E -- digit for digit, with no
 *    notice of a retired key; `tadah predict` refuses E and E', which have
 *    no format line, naming tadah upgrade;
 *  - the Kr potentials retrain as the Training page says (a configuration
 *    that includes P with CONFIG and holds the FITMODE block of the data
 *    and of the settings of P's fit that are not at their default: exit 0
 *    and pot_single.tadah). (Tadah!N2 is refused by the DIMER rule of a
 *    fit, which another case checks.)
 * Before the fix: the published file had the EWEIGHT, FWEIGHT, SWEIGHT and
 * VERBOSE or NUMERIC lines as key lines (no training record): predict gave
 * the notice of its retired keys ("Retired keys EWEIGHT (line 7 of
 * Tadah.Kr1), ...") and a retrain was refused with their conversion.
 * Before the refusal of a potential without the format line: E and E'
 * predicted the energies of P, E' with one notice of its retired keys. */
TEST_CASE("Subcommand: the published potentials load without a notice of "
          "retired keys, their fit's keys in the training record",
          "[TadahCLI][predict][train][published]") {
  ScratchCwd cwd("published_record");
  const std::string dir = TADAH_PUBLISHED_MLIPS_DIR;
  const std::string earlier_dir = TADAH_EARLIER_PUBLISHED_DIR;
  std::ofstream("kr.tadah")
      << "Kr dimer\n1 1 1\n-0.01\n40 0 0\n0 40 0\n0 0 40\n0 0 0\n0 0 0\n"
         "0 0 0\nKr 10 10 10 0 0 0\nKr 14 10 10 0 0 0\n\n";
  std::ofstream("n2.tadah")
      << "N2 pair\n1 1 1\n-0.005\n40 0 0\n0 40 0\n0 0 40\n0 0 0\n0 0 0\n"
         "0 0 0\nN 10 10 9.45 0 0 0\nN 10 10 10.55 0 0 0\n"
         "N 14 10 9.45 0 0 0\nN 14 10 10.55 0 0 0\n\n";
  std::filesystem::create_directory("old");
  std::filesystem::create_directory("upgraded");
  for (const char* name : {"Tadah.Kr1", "Tadah.Kr2", "tadah.n2"}) {
    INFO(name);
    const bool n2 = std::string(name) == "tadah.n2";
    std::filesystem::copy_file(dir + "/" + name, name);
    const std::string earlier = std::string("old/") + name;
    std::filesystem::copy_file(earlier_dir + "/" + name, earlier);
    const std::string data = n2 ? "n2.tadah" : "kr.tadah";
    // P is the upgrade of E, written as old/P and upgraded to P (in a
    // directory of its own, so that P itself is not written over).
    {
      std::filesystem::create_directory(std::string("upgraded/old"));
      std::filesystem::copy_file(earlier, "upgraded/" + earlier,
                                 std::filesystem::copy_options::overwrite_existing);
      const std::filesystem::path here = std::filesystem::current_path();
      std::filesystem::current_path("upgraded");
      const CliRun u = run_tadah({"tadah", "upgrade", "-p", earlier, "-o",
                                  name});
      std::filesystem::current_path(here);
      INFO("upgrade: status " << u.status << "\n" << reported(u));
      REQUIRE(u.status == 0);
      CHECK(slurp(std::string("upgraded/") + name) == slurp(name));
    }
    CHECK(key_line_numbers(name, "POTENTIAL_FORMAT") ==
          std::vector<std::size_t>{1});
    const std::vector<std::string> record = training_record_lines(name);
    const std::vector<std::string> old_record = training_record_lines(earlier);
    INFO("training record: " << record.size() << " lines, earlier "
                             << old_record.size());
    const std::string run_setting = n2 ? "NUMERIC" : "VERBOSE";
    const std::string run_value = n2 ? "15" : "0";
    for (const std::string& key :
         {std::string("EWEIGHT"), std::string("FWEIGHT"),
          std::string("SWEIGHT"), run_setting}) {
      INFO(key);
      CHECK(key_line_numbers(name, key).empty());
      CHECK(key_line_numbers(earlier, key).empty());
      CHECK(record_key_count(old_record, key) == 1u);
      CHECK(record_key_count(record, key) == (key == run_setting ? 1u : 0u));
    }
    // The run setting of P's record, a line of its FITMODE block.
    {
      const auto open = std::find(record.begin(), record.end(), "FITMODE");
      const auto close = std::find(record.begin(), record.end(), "ENDFITMODE");
      REQUIRE(open != record.end());
      REQUIRE(close != record.end());
      CHECK(std::find(open, close, "    " + run_setting + " " + run_value) !=
            close);
      CHECK(std::find(record.begin(), record.end(),
                      "The FITMODE block is reconstructed from the lines of " +
                          earlier + "; no run resolved it.") != record.end());
    }
    // E': E's record's lines as key lines.
    {
      std::ofstream old(std::string(name) + ".keys");
      for (const std::string& l : old_record) old << l << "\n";
      std::istringstream in(slurp(earlier));
      for (std::string line; std::getline(in, line);)
        if (line.rfind("#", 0) != 0) old << line << "\n";
    }
    std::filesystem::remove("energy.pred");
    const CliRun p = run_tadah({"tadah", "predict", "-p", name, "-d", data,
                                "-o", "new.pred"});
    const std::string rep = reported(p);
    INFO("predict: status " << p.status << "\n" << rep);
    CHECK(p.status == 0);
    CHECK(count_lines_with(rep, "Retired key") == 0u);
    const CliRun e = run_tadah({"tadah", "predict", "-p", earlier, "-d", data,
                                "-o", "earlier.pred"});
    INFO("predict of the earlier file: status " << e.status << "\n"
                                                << reported(e));
    CHECK(e.status == 1);
    CHECK(contains(reported(e),
                   earlier + " has WEIGHTS and no POTENTIAL_FORMAT line. " +
                       tadah::core::upgrade_command(earlier) +
                       " writes it with the line."));
    const std::string keys = std::string(name) + ".keys";
    const CliRun q = run_tadah({"tadah", "predict", "-p", keys, "-d", data,
                                "-o", "old.pred"});
    INFO("predict of the record as key lines: status " << q.status << "\n"
                                                       << reported(q));
    CHECK(q.status == 1);
    CHECK(contains(reported(q), keys + " has WEIGHTS and no POTENTIAL_FORMAT "
                                       "line."));
    const CliRun uq = run_tadah({"tadah", "upgrade", "-p", keys, "-o",
                                 keys + ".up"});
    INFO("upgrade of the record as key lines: status " << uq.status << "\n"
                                                       << reported(uq));
    REQUIRE(uq.status == 0);
    const CliRun r = run_tadah({"tadah", "predict", "-p", keys + ".up", "-d",
                                data, "-o", "old.pred"});
    INFO("predict of its upgrade: status " << r.status << "\n"
                                           << reported(r));
    CHECK(r.status == 0);
    CHECK(count_lines_with(reported(r), "Retired key") == 0u);
    REQUIRE(std::filesystem::exists("new.pred"));
    CHECK(slurp("new.pred") == slurp("old.pred"));
    std::filesystem::remove("new.pred");
    std::filesystem::remove("earlier.pred");
    std::filesystem::remove("old.pred");
    if (n2) continue;
    std::filesystem::remove("pot_single.tadah");
    // The block of the retrain: its data, P's ALPHA and BETA beside its
    // fixed LAMBDA, and its OALGO 1 with the rank tolerance -1.
    write_retrain(std::string(name) + ".train",
                  "CONFIG " + std::string(name) + "\n" +
                      data_block(data,
                                 objective_lines("            ALPHA 1\n"
                                                 "            BETA 1\n") +
                                     "        SOLVER\n"
                                     "            LIB TADAH\n"
                                     "            ALGO SVD\n"
                                     "            RANK_TOL -1\n"
                                     "        ENDSOLVER\n"));
    const CliRun t = run_tadah({"tadah", "train", "-c",
                                std::string(name) + ".train"});
    INFO("train: status " << t.status << "\n" << reported(t));
    CHECK(t.status == 0);
    CHECK(std::filesystem::exists("pot_single.tadah"));
  }
}

namespace {

/* The words of a command line of the help (a blueprint example), as a
 * shell splits it: at blanks, a word in double quotes kept whole without
 * the quotes. */
std::vector<std::string> shell_words(const std::string& line) {
  std::vector<std::string> words;
  std::string word;
  bool quoted = false, any = false;
  for (const char ch : line) {
    if (ch == '"') {
      quoted = !quoted;
      any = true;
    } else if ((ch == ' ' || ch == '\t') && !quoted) {
      if (any) words.push_back(word);
      word.clear();
      any = false;
    } else {
      word += ch;
      any = true;
    }
  }
  if (any) words.push_back(word);
  return words;
}

}  // namespace

/* Pins: tadah has no option --task (-t), neither alone nor on a command:
 * `tadah --task run.task`, `tadah -t run.task` and `tadah train --task
 * run.task`, run.task a file of the form task files had (TASK train,
 * CONFIG config.train, OUTFILE pot.tadah), exit non-zero naming the
 * option, and nothing runs (no pot.tadah).
 * Before the fix: each ran the TASK train section of run.task (exit 0,
 * pot.tadah written), the command in front of --task ignored. */
TEST_CASE("Subcommand: tadah and its commands have no option --task",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("no_task_option");
  write_ta_dimer_training();
  std::ofstream("run.task") << "TASK train\nCONFIG config.train\n"
                               "OUTFILE pot.tadah\n";
  for (const std::vector<std::string>& args :
       {std::vector<std::string>{"tadah", "--task", "run.task"},
        std::vector<std::string>{"tadah", "-t", "run.task"},
        std::vector<std::string>{"tadah", "train", "--task", "run.task"}}) {
    std::filesystem::remove("pot.tadah");
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(args[1] << " " << args[2] << ": status " << r.status << "\n" << rep);
    CHECK(r.status != 0);
    CHECK(contains(rep, args[1] == "train" ? args[2] : args[1]));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }
}

/* Pins: tadah has no command refit, and a configuration file has none of
 * the keys or blocks that converted an EAM table before tadah expand:
 * `tadah refit -c refit.cfg` (EAM, RHOFORM and REFIT_MODE lines) exits 109,
 * naming refit among the arguments no command takes ("The following
 * arguments were not expected: ... refit"), and writes nothing
 * (no pot.tadah, refit.eam or refit.hpotarget); `tadah refit --edit
 * pot.tadah --func phi --add 2.75` and `tadah refit --retarget
 * refit.hpotarget --pct 10` exit 109 the same way; `tadah explain refit`
 * exits 1 with "tadah explain: no command or configuration key 'refit'";
 * the commands `tadah -h` lists name no refit; and `tadah train -c` of the
 * Ta dimers' configuration with a line REFIT_MODE dense, or with an
 * EXPLORE ... ENDEXPLORE block, exits 1 with "Invalid key REFIT_MODE on
 * line 18" (EXPLORE: a block of the SOLVER of a stage, out of its place).
 * Before the fix: each form of tadah refit read its input and exited 1
 * naming the file it lacks ("setfl file does not exist: Ta.eam.alloy"),
 * `tadah explain refit` printed the command's help and exited 0, `tadah
 * -h` listed refit, and tadah train refused REFIT_MODE and EXPLORE as "a
 * key of tadah refit". */
TEST_CASE("Subcommand: tadah has no command refit, and a configuration file "
          "none of its keys and blocks",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("no_refit_command");
  write_ta_dimer_training();
  std::ofstream("refit.cfg") << "EAM Ta.eam.alloy\nRHOFORM SIGNED\n"
                                "REFIT_MODE dense\n";
  for (const std::vector<std::string>& args :
       {std::vector<std::string>{"tadah", "refit", "-c", "refit.cfg"},
        std::vector<std::string>{"tadah", "refit", "--edit", "pot.tadah",
                                 "--func", "phi", "--add", "2.75"},
        std::vector<std::string>{"tadah", "refit", "--retarget",
                                 "refit.hpotarget", "--pct", "10"}}) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(args[2] << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 109);
    // The arguments CLI11 did not expect, one of them refit.
    const std::size_t from = rep.find("not expected:");
    REQUIRE(from != std::string::npos);
    std::istringstream extras(
        rep.substr(from, rep.find("Run with", from) - from));
    bool named = false;
    for (std::string word; extras >> word;) named = named || word == "refit";
    CHECK(named);
    for (const char* written : {"pot.tadah", "refit.eam", "refit.hpotarget",
                                "refit_edited.hpotarget"})
      CHECK_FALSE(std::filesystem::exists(written));
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "refit"});
    INFO("explain refit: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(contains(reported(r),
                   "tadah explain: no command or configuration key 'refit'"));
  }
  {
    const CliRun r = run_tadah({"tadah", "-h"});
    INFO("tadah -h: status " << r.status << "\n" << reported(r));
    CHECK(contains(r.out, "expand"));
    CHECK_FALSE(contains(r.out, "refit"));
  }
  const std::string train = slurp("config.train");
  for (const auto& [lines, key] :
       std::vector<std::pair<std::string, std::string>>{
           {"REFIT_MODE dense\n", "Invalid key REFIT_MODE on line 18"},
           {"EXPLORE\n  MAX_ADD 2\nENDEXPLORE\n", "EXPLORE on line 18 of " "config.train stands outside FITMODE, and an EXPLORE block stands in"}}) {
    std::ofstream("config.train") << train << lines;
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    const std::string rep = reported(r);
    INFO(key << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, key));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }
}

/* Pins: a first word of the command line that names no command, and a
 * single name that `tadah explain` does not know, are refused as before,
 * and the refusal names the closest command or key when it is a slip of
 * two letters at most, in any letter case. `tadah trian -c x` exits 109
 * with CLI11's "The following arguments were not expected: x -c trian"
 * and "tadah has no command 'trian' (closest: train)"; so do `tadah Train
 * -c x`, `tadah predcit` (closest: predict) and `tadah trian train`, which
 * lacks the option -c of train; `tadah explain LAMDA` and `tadah explain
 * trian` exit 1 with "tadah explain: no command or configuration key
 * 'LAMDA' (closest: LAMBDA)" and "... 'trian' (closest: train)". A word
 * more than two letters from every name gets no closest name: `tadah refit
 * -c x` and `tadah explain bogus`.
 * Before the fix: each refusal ended at the word, and no output named
 * train, predict or LAMBDA. */
TEST_CASE("Subcommand: a misspelt command and a misspelt name of tadah "
          "explain name the closest command or key",
          "[TadahCLI][exit-status][one_command][closest_name]") {
  ScratchCwd cwd("closest_command");
  for (const auto& [args, needles] :
       std::vector<std::pair<std::vector<std::string>,
                             std::vector<std::string>>>{
           {{"tadah", "trian", "-c", "x"},
            {"The following arguments were not expected: x -c trian\n"
             "tadah has no command 'trian' (closest: train)\n"}},
           {{"tadah", "Train", "-c", "x"},
            {"The following arguments were not expected: x -c Train\n"
             "tadah has no command 'Train' (closest: train)\n"}},
           {{"tadah", "predcit"},
            {"The following argument was not expected: predcit\n"
             "tadah has no command 'predcit' (closest: predict)\n"}},
           {{"tadah", "trian", "train"},
            {"The following argument was not expected: trian\n"
             "tadah has no command 'trian' (closest: train)\n"}}}) {
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(args[1] << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 109);
    for (const std::string& n : needles) {
      INFO("needle: " << n);
      CHECK(contains(rep, n));
    }
  }
  {
    const CliRun r = run_tadah({"tadah", "refit", "-c", "x"});
    const std::string rep = reported(r);
    INFO("refit: status " << r.status << "\n" << rep);
    CHECK(r.status == 109);
    CHECK(contains(rep, "The following arguments were not expected: x -c "
                        "refit\n"));
    CHECK_FALSE(contains(rep, "closest"));
  }
  for (const auto& [name, message] :
       std::vector<std::pair<std::string, std::string>>{
           {"LAMDA", "tadah explain: no command or configuration key "
                     "'LAMDA' (closest: LAMBDA)"},
           {"trian", "tadah explain: no command or configuration key "
                     "'trian' (closest: train)"},
           {"bogus", "tadah explain: no command or configuration key "
                     "'bogus'"}}) {
    const CliRun r = run_tadah({"tadah", "explain", name});
    INFO("explain " << name << ": status " << r.status << "\n"
                    << reported(r));
    CHECK(r.status == 1);
    CHECK(r.what == message);
  }
}

/* Pins: an argument that no command takes is named first, with CLI11's
 * exit status 109, also when the command line lacks an option, gives one
 * without an option it needs or with one it excludes: `tadah train --foo`
 * (no -c), `tadah predict -d db.tadah --foo` (-d needs -p) and `tadah data
 * sample -d db.tadah -o out.tadah --uniform 2 --random 2 --foo` (--random
 * excludes --uniform) each exit 109 with "The following argument was not
 * expected: --foo", and none says "Exactly 1 option", "requires" or
 * "excludes".
 * Before the fix: CLI11 reported what the command lacked, needed or
 * excluded first: "Exactly 1 option from [-c,--config] is required" (exit
 * 106; "[-t,--task,-c,--config]" while --task was an option), "--dbfile
 * requires --potential" (107) and "--random excludes --uniform" (108),
 * without --foo. */
TEST_CASE("Subcommand: an argument no command takes is named before what "
          "the command lacks, needs or excludes",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("extras_first");
  struct Leg {
    std::vector<std::string> args;
    const char* other;  // what CLI11 reported first before the fix
  };
  const std::vector<Leg> legs = {
      {{"tadah", "train", "--foo"}, "Exactly 1 option"},
      {{"tadah", "predict", "-d", "db.tadah", "--foo"}, "requires"},
      {{"tadah", "data", "sample", "-d", "db.tadah", "-o", "out.tadah",
        "--uniform", "2", "--random", "2", "--foo"},
       "excludes"},
  };
  for (const Leg& leg : legs) {
    std::string line;
    for (const std::string& a : leg.args) line += (line.empty() ? "" : " ") + a;
    const CliRun r = run_tadah(leg.args);
    const std::string rep = reported(r);
    INFO(line << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 109);
    CHECK(contains(rep, "The following argument was not expected: --foo"));
    CHECK_FALSE(contains(rep, leg.other));
  }
}

/* Pins: tadah runs one command per run: a command line with two commands,
 * `tadah train -c config.train -o a.tadah predict -d db.tadah -p
 * a.tadah` and `tadah train -c config.train -o a.tadah train -c
 * config.train -o b.tadah`, exits 105 before either runs (no a.tadah, no
 * b.tadah, no energy.pred), naming the commands it gives: "tadah runs
 * one command per run: the command line gives 2, tadah train and tadah
 * predict" (and "..., tadah train and tadah train"). Each command alone
 * runs.
 * Before the fix: both commands ran, one after the other (exit 0, a.tadah,
 * b.tadah and energy.pred written), the last command's VERBOSE applying to
 * both. */
TEST_CASE("Subcommand: a command line with two commands is refused before "
          "either runs",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("two_commands");
  write_ta_dimer_plain_fit();
  const std::vector<std::string> outputs = {"a.tadah", "b.tadah",
                                            "energy.pred"};
  const std::vector<std::pair<std::vector<std::string>, std::string>> cases =
      {{{"tadah", "train", "-c", "config.train", "-o", "a.tadah", "predict",
         "-d", "db.tadah", "-p", "a.tadah"},
        "tadah runs one command per run: the command line gives 2, tadah "
        "train and tadah predict"},
       {{"tadah", "train", "-c", "config.train", "-o", "a.tadah", "train",
         "-c", "config.train", "-o", "b.tadah"},
        "tadah runs one command per run: the command line gives 2, tadah "
        "train and tadah train"}};
  for (const auto& c : cases) {
    for (const auto& f : outputs) std::filesystem::remove(f);
    const CliRun r = run_tadah(c.first);
    const std::string rep = reported(r);
    INFO(c.second << "\nstatus " << r.status << "\n" << rep);
    CHECK(r.status == 105);
    CHECK(contains(rep, c.second));
    for (const auto& f : outputs) {
      INFO("written: " << f);
      CHECK_FALSE(std::filesystem::exists(f));
    }
  }
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "a.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  const CliRun p = run_tadah({"tadah", "predict", "-d", "db.tadah", "-p",
                              "a.tadah"});
  INFO("predict: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(std::filesystem::exists("energy.pred"));
}

/* Pins: a command line that gives a second command is refused before any
 * command runs, with the message of one command per run and exit status
 * 105, in every form CLI11 reads it:
 *  - the command that holds the one CLI11 reads, typed again (`tadah data
 *    print -d db.tadah data split -d db.tadah -o part1.tadah part2.tadah
 *    --even`: "the command line gives 2, tadah data print and tadah data
 *    split");
 *  - a command given before, typed again after another (`tadah predict ...
 *    analysis cutoff ... predict ...`: "gives 3, tadah predict, tadah
 *    analysis cutoff and tadah predict");
 *  - a second command that lacks an option (`tadah predict -d db.tadah -p
 *    a.tadah predict -p a.tadah`, `tadah explain train.verbose train`);
 *  - the same command and its group typed again (`tadah analysis cutoff
 *    ... analysis cutoff ...`);
 *  - a command that groups others, given alone after a command (`tadah data
 *    print -d db.tadah data`, `tadah predict ... analysis predict ...`);
 * and nothing is written (part1.tadah, part2.tadah, energy.pred,
 * cutoff.txt). An argument
 * that names no command keeps CLI11's exit status 109 ("The following
 * argument was not expected: predictx", "... --foo").
 * Before the fix: exit 109 naming the second command's words as arguments
 * no command takes ("The following argument was not expected: data", "...
 * analysis", "The following arguments were not expected: db.tadah -d
 * a.tadah -p predict"), exit 106 for what the second command lacked
 * ("At least 1 option from [-s,--structure,-d,--dbfile] is required",
 * "Exactly 1 option from [-c,--config] is required"), and exit 105 with
 * "tadah analysis takes one of its commands: ..." for the group given
 * alone after predict. */
TEST_CASE("Subcommand: a second command is refused in every form, also "
          "where CLI11 takes its name for an argument",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("second_command_forms");
  write_ta_dimer_training();
  const std::vector<std::string> outputs = {"part1.tadah", "part2.tadah",
                                            "energy.pred", "cutoff.txt"};
  const std::string head =
      "tadah runs one command per run: the command line gives ";
  const std::vector<std::string> cutoff = {
      "analysis", "cutoff", "-o", "cutoff.txt", "-r", "0", "3.14", "100",
      "--type", "Cut_PT"};
  auto line = [](std::initializer_list<std::vector<std::string>> parts) {
    std::vector<std::string> out = {"tadah"};
    for (const auto &p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
  };
  const std::vector<std::string> predict = {"predict", "-d", "db.tadah",
                                            "-p", "a.tadah"};
  const std::vector<std::pair<std::vector<std::string>, std::string>> cases =
      {{line({{"data", "print", "-d", "db.tadah", "data", "split", "-d",
               "db.tadah", "-o", "part1.tadah", "part2.tadah", "--even"}}),
        "2, tadah data print and tadah data split"},
       {line({predict, cutoff, predict}),
        "3, tadah predict, tadah analysis cutoff and tadah predict"},
       {line({predict, {"predict", "-p", "a.tadah"}}),
        "2, tadah predict and tadah predict"},
       {line({{"explain", "train.verbose", "train"}}),
        "2, tadah explain and tadah train"},
       {line({cutoff, cutoff}),
        "2, tadah analysis cutoff and tadah analysis cutoff"},
       {line({{"data", "print", "-d", "db.tadah", "data"}}),
        "2, tadah data print and tadah data"},
       {line({predict, {"analysis"}, predict}),
        "3, tadah predict, tadah analysis and tadah predict"}};
  for (const auto& c : cases) {
    for (const auto& f : outputs) std::filesystem::remove(f);
    std::string words;
    for (const std::string& a : c.first) words += (words.empty() ? "" : " ") + a;
    const CliRun r = run_tadah(c.first);
    const std::string rep = reported(r);
    INFO(words << "\nstatus " << r.status << "\n" << rep);
    CHECK(r.status == 105);
    CHECK(contains(rep, head + c.second +
                            " (each runs as a tadah command of its own)"));
    for (const auto& f : outputs) {
      INFO("written: " << f);
      CHECK_FALSE(std::filesystem::exists(f));
    }
  }
  const std::vector<std::pair<std::vector<std::string>, std::string>> extras =
      {{line({predict, {"-A", "predictx"}}), "predictx"},
       {line({{"data", "print", "-d", "db.tadah", "--foo"}}), "--foo"}};
  for (const auto& c : extras) {
    const CliRun r = run_tadah(c.first);
    const std::string rep = reported(r);
    INFO(c.second << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 109);
    CHECK(contains(rep, "The following argument was not expected: " +
                            c.second));
    CHECK_FALSE(contains(rep, head));
  }
}

/* Pins: a command that groups others runs nothing itself: `tadah data`,
 * `tadah data -v 2`, `tadah properties` and `tadah analysis` exit 105
 * naming the commands of the group: "tadah data takes one of its commands:
 * balance, convert, dedup, merge, print, sample, split or write",
 * "tadah properties takes one of its commands: pairwise", "tadah analysis
 * takes one of its commands: bfunc, check_bounds, cutoff, dataset_stats,
 * descriptor or suggest_bounds".
 * Before the fix: `tadah data`, `tadah properties` and `tadah analysis`
 * exited 0 and printed nothing, and `tadah data -v 2` exited 1 with
 * "TaskFactory::createTasksFromInput - taskInput.getTaskName() is not a
 * valid task: DATA". */
TEST_CASE("Subcommand: a command that groups others is refused without one "
          "of its commands",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("group_alone");
  const std::string data =
      "tadah data takes one of its commands: balance, convert, dedup, merge, "
      "print, sample, split or write";
  const std::vector<std::pair<std::vector<std::string>, std::string>> cases =
      {{{"tadah", "data"}, data},
       {{"tadah", "data", "-v", "2"}, data},
       {{"tadah", "properties"},
        "tadah properties takes one of its commands: pairwise"},
       {{"tadah", "analysis"},
        "tadah analysis takes one of its commands: bfunc, check_bounds, "
        "cutoff, dataset_stats, descriptor or suggest_bounds"}};
  for (const auto& c : cases) {
    const CliRun r = run_tadah(c.first);
    const std::string rep = reported(r);
    INFO(c.first.size() << " words: status " << r.status << "\n" << rep);
    CHECK(r.status == 105);
    CHECK(contains(rep, c.second));
  }
}

/* Pins: each example of the help of `tadah analysis cutoff` runs as the
 * help prints it: exit 0, its output file written (`-o cutoff.txt -r 0
 * 3.14 100 --type Cut_PT --derivative`).
 * Before the fix: the example was `... -t "CutCos" --derivative`: -t was
 * --task, so it exited non-zero ("--range excludes --task"), and CutCos is
 * no cutoff (the name is Cut_PT). */
TEST_CASE("Subcommand: the examples of analysis cutoff run",
          "[TadahCLI][exit-status][analysis]") {
  ScratchCwd cwd("cutoff_examples");
  const auto& examples = tadah::core::BlueprintParser::getTasksMapRef()
                             .at("ANALYSIS.cutoff")
                             .examples;
  REQUIRE_FALSE(examples.empty());
  for (const std::string& example : examples) {
    std::filesystem::remove("cutoff.txt");
    const CliRun r = run_tadah(shell_words(example));
    INFO(example << "\nstatus " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("cutoff.txt"));
  }
}

/* Pins: each example of the help of `tadah properties pairwise` runs as the
 * help prints it, with a Kr pair potential in pot.tadah (the linear D2_BP
 * potential of the [weight0] cases, its element Kr): exit 0, out.txt
 * written (`-p pot.tadah -o out.txt -r 1 10 100 -a Kr Kr`).
 * Before the fix: the example was `... -r 0 10 100 -a "Kr Kr"`: its first
 * distance, 0, places the two atoms at one position, which is refused. */
TEST_CASE("Subcommand: the examples of properties pairwise run",
          "[TadahCLI][exit-status][properties]") {
  ScratchCwd cwd("pairwise_examples");
  std::string pot = kPairPotential;
  for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
           {"ATOM     Ta", "ATOM     Kr"},
           {"Ta     Ta", "Kr     Kr"},
           {"WATOM     73", "WATOM     36"}}) {
    const auto at = pot.find(from);
    REQUIRE(at != std::string::npos);
    pot.replace(at, from.size(), to);
  }
  std::ofstream("pot.tadah") << pot;
  const auto& examples = tadah::core::BlueprintParser::getTasksMapRef()
                             .at("PROPERTIES.pairwise")
                             .examples;
  REQUIRE_FALSE(examples.empty());
  for (const std::string& example : examples) {
    std::filesystem::remove("out.txt");
    const CliRun r = run_tadah(shell_words(example));
    INFO(example << "\nstatus " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(std::filesystem::exists("out.txt"));
  }
}

/* ---- [one_command]: the commands are counted from the words ---------- */

/* Pins: the commands of a command line are counted from its words before
 * CLI11 checks any command's options, each option taking the words it
 * takes (a command name after an option that takes one value is that
 * value): `tadah predict -p x train -c y` exits 105 with "the command line
 * gives 2, tadah predict and tadah train", `tadah train -c a predict -p b
 * expand --eam c` with "gives 3, tadah train, tadah predict and tadah
 * expand" (it was tadah hpo, which is retired),
 * `tadah data print -d a split -d b data` with "gives 3, tadah data print,
 * tadah data split and tadah data" and `tadah data print data split` with
 * "gives 2, tadah data print and tadah data split"; `tadah train -c
 * predict` reads predict as the file of -c (no second command: exit 1, the
 * file does not open).
 * Before the fix: the count followed how far CLI11 had read: the first
 * exited 106 ("At least 1 option from [-s,--structure,-d,--dbfile] is
 * required", predict's requirement, before train was read), the second
 * gave 2 (train and predict, the third unread), the third 2 (data split absorbed
 * the trailing data) and the fourth "tadah data print and tadah data". */
TEST_CASE("Subcommand: the commands of a command line are counted from its "
          "words",
          "[TadahCLI][exit-status][one_command]") {
  ScratchCwd cwd("command_words");
  const std::string head =
      "tadah runs one command per run: the command line gives ";
  const std::vector<std::pair<std::vector<std::string>, std::string>> cases =
      {{{"tadah", "predict", "-p", "x", "train", "-c", "y"},
        "2, tadah predict and tadah train"},
       {{"tadah", "train", "-c", "a", "predict", "-p", "b", "expand", "--eam",
         "c"},
        "3, tadah train, tadah predict and tadah expand"},
       {{"tadah", "data", "print", "-d", "a", "split", "-d", "b", "data"},
        "3, tadah data print, tadah data split and tadah data"},
       {{"tadah", "data", "print", "data", "split"},
        "2, tadah data print and tadah data split"}};
  for (const auto& c : cases) {
    std::string words;
    for (const std::string& a : c.first)
      words += (words.empty() ? "" : " ") + a;
    const CliRun r = run_tadah(c.first);
    const std::string rep = reported(r);
    INFO(words << "\nstatus " << r.status << "\n" << rep);
    CHECK(r.status == 105);
    CHECK(contains(rep, head + c.second +
                            " (each runs as a tadah command of its own)"));
  }
  const CliRun f = run_tadah({"tadah", "train", "-c", "predict"});
  const std::string rf = reported(f);
  INFO("tadah train -c predict: status " << f.status << "\n" << rf);
  CHECK(f.status == 1);
  CHECK_FALSE(contains(rf, head));
  CHECK(contains(rf, "predict"));
}

/* ---- [stream_state]: tadah predict -A and the format of std::cout ----- */

/* Pins: tadah predict -A leaves the format of standard output as it found
 * it: on the three Ta dimers, `tadah predict -d db.tadah -p
 * pot_single.tadah -A` (exit 0) and then, in the same process, `tadah
 * train -c config.a -v 1` with M_KRR Kern_RBF (MPARAMS 1.0) print the
 * kernel's settings line "Kern_RBF | sigma: 1 | gamma: 1" (the kernel
 * copies the format of std::cout).
 * Before the fix: predict -A left std::cout std::scientific at precision 6,
 * and the line read "Kern_RBF | sigma: 1.000000e+00 | gamma:
 * 1.000000e+00". */
TEST_CASE("Subcommand: tadah predict -A leaves the format of standard output "
          "as it found it",
          "[TadahCLI][kernel_line][stream_state]") {
  ScratchCwd cwd("predict_stream_state");
  write_ta_dimer_plain_fit();
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const CliRun p = run_tadah(
      {"tadah", "predict", "-d", "db.tadah", "-p", "pot_single.tadah", "-A"});
  INFO("predict -A: status " << p.status << "\n" << reported(p));
  REQUIRE(p.status == 0);
  REQUIRE(contains(p.out, "Energy RMSE"));
  std::string base = kTaDimerModel;
  const std::string linear = "MODEL M_BLR BF_Linear\n";
  const auto at = base.find(linear);
  REQUIRE(at != std::string::npos);
  base.replace(at, linear.size(), "MODEL M_KRR Kern_RBF\nSBASIS 3\n");
  write_plain_fit("config.a", base + "MPARAMS 1.0\n" +
                                  plain_fit_block("    OUTFILE pot_a.tadah\n",
                                                  "db.tadah", "1e-3"));
  const CliRun k = run_tadah({"tadah", "train", "-c", "config.a", "-v", "1"});
  INFO("Kern_RBF train: status " << k.status << "\n" << reported(k));
  CHECK(k.status == 0);
  CHECK(lines_with(k.out, "Kern_RBF | sigma: 1 | gamma: 1") == 1u);
}

/* ---- [audit]: AUDIT error and the reach of a density ------------------ */

namespace {

/* Writes bcc.tadah, three bcc Ta cells (a = 3.2, 3.3 and 3.4 A, two atoms
 * each), and @p name, a fit of them by a Gaussian density (DM_EAD,
 * CGRIDMB @p cgridmb, SGRIDMB 0.2, RCUTMB 5.6 under Cut_Poly7) with AUDIT
 * error, to @p outfile, with its FITMODE block. */
void write_bcc_seed_density(const std::string& name,
                            const std::string& cgridmb,
                            const std::string& outfile) {
  {
    std::ofstream os("bcc.tadah");
    int n = 0;
    for (const char* a : {"3.2", "3.3", "3.4"}) {
      const double h = std::stod(a) / 2.0;
      os << "bcc_ta_" << ++n << "\n1 1 1\n" << -11.8 + 0.1 * n << "\n"
         << a << " 0 0\n0 " << a << " 0\n0 0 " << a << "\n"
         << "0 0 0\n0 0 0\n0 0 0\n"
         << "Ta 0 0 0 0 0 0\nTa " << h << " " << h << " " << h
         << " 0 0 0\n\n";
    }
  }
  write_plain_fit(
      name,
      "ATOM Ta\nWATOM 1\nINIT2B false\nINITMB true\n"
      "TYPEMB DM_EAD 0 1 1 Ta Ta\nRCTYPEMB Cut_Poly7\nRCUTMB 5.6\n"
      "SGRIDMB 0.2\nCGRIDMB " + cgridmb + "\n"
          "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
          plain_fit_block("    AUDIT error\n    OUTFILE " + outfile + "\n",
                          "bcc.tadah", "1e-3"));
}

}  // namespace

/* Pins: tadah train with AUDIT error trains the Ta seed of the HPO tests,
 * whose radial GTO is centred at the origin (CGRIDMB 0, SGRIDMB 0.2:
 * exp(-0.2 * 2.77^2) = 0.22 at the nearest neighbour of bcc Ta at a = 3.2
 * A): exit 0 and the potential written.
 * Before the fix: the audit failed the seed ("CGRIDMB=0.000000 is outside
 * the dataset's r_ij range ... ρ will be ~0 for every atom"), and the
 * refusal ended the process with std::exit(EXIT_FAILURE), this test
 * program with it (exit status 1, no test case after it run). */
TEST_CASE("Subcommand: train with AUDIT error trains a Gaussian density "
          "centred at the origin whose width reaches the neighbours",
          "[TadahCLI][exit-status][audit]") {
  ScratchCwd cwd("audit_reach");
  write_bcc_seed_density("seed.train", "0.0", "seed.tadah");
  const CliRun r = run_tadah({"tadah", "train", "-c", "seed.train"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("seed.tadah"));
}

/* Pins: tadah train with AUDIT error refuses a configuration with a FAIL
 * finding with exit status 1 returned to its caller, the program going
 * on: a radial GTO centred 30 A away (CGRIDMB 30) is refused naming the
 * finding ("AUDIT error: 1 FAIL finding(s) stop the run:", "CGRIDMB"),
 * and no potential is written; this
 * test case runs to its end in the process that ran tadah.
 * Before the fix: TrainEngine called std::exit(EXIT_FAILURE) inside the
 * library, which ended this test program (exit status 1) before any check
 * ran. */
TEST_CASE("Subcommand: train with AUDIT error refuses a FAIL finding with "
          "exit status 1, in the process",
          "[TadahCLI][exit-status][audit]") {
  ScratchCwd cwd("audit_refusal");
  write_bcc_seed_density("far.train", "30.0", "far.tadah");
  const CliRun r = run_tadah({"tadah", "train", "-c", "far.train"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  /* It said "preflight_audit: AUDIT=error and one or more FAIL
   * findings:". */
  CHECK(contains(rep, "AUDIT error: 1 FAIL finding(s) stop the run:"));
  CHECK(contains(rep, "CGRIDMB"));
  CHECK_FALSE(std::filesystem::exists("far.tadah"));
}

/* ---- [command_keys]: a key of another command in a -c file ------------ */

/* Pins: tadah train -c with a line of a key that only another command
 * reads -- ANALYTICS (tadah predict), EAM (tadah expand), INDEX
 * (tadah data print and others) -- exits 1 naming the key, its line and
 * file, the command that reads it and tadah train ("Key ANALYTICS on line
 * 18 of extra.train is not accepted here: ... tadah predict ... a
 * configuration file of tadah train"), and writes no potential (each file
 * the configuration of write_ta_dimer_training() with the line appended:
 * the writer refuses it with that refusal, and writes no configuration of
 * it with a FITMODE block); a potential written before (of the
 * configuration with its FITMODE block) with an ANALYTICS true line is
 * refused by tadah predict at that line, naming tadah predict as the
 * command that reads the key; as tadah train of an earlier version wrote it
 * (no format line, no record, the line ANALYTICS true), tadah predict
 * refuses it naming tadah upgrade, and the file that tadah upgrade writes,
 * whose report names the line, predicts (exit 0) with no notice of the key.
 * Before the fix: each training exited 0 and wrote the key into the
 * potential as a key line, where it changed nothing; the prediction gave
 * no notice. Until every reader held a potential to the lines of its
 * model: tadah predict read the potential with the format line without the
 * line, with one notice on standard error ("Key ANALYTICS is ignored:
 * ..."), and predicted (exit 0). */
TEST_CASE("Subcommand: a configuration file with a key of another command "
          "is refused, and a potential's line of one is not read",
          "[TadahCLI][exit-status][command_keys]") {
  ScratchCwd cwd("command_keys");
  write_ta_dimer_training();
  const std::string base = slurp("config.train");
  const std::size_t line =
      static_cast<std::size_t>(std::count(base.begin(), base.end(), '\n')) + 1;
  struct Case {
    const char* text;
    const char* key;
    const char* owner;
  };
  for (const Case& c : {Case{"ANALYTICS true", "ANALYTICS", "tadah predict"},
                        Case{"EAM Ta.eam.alloy", "EAM", "tadah expand"},
                        Case{"INDEX 1,3", "INDEX", "tadah data print"}}) {
    std::filesystem::remove("pot_single.tadah");
    std::ofstream("extra.train") << base << c.text << "\n";
    const CliRun r = run_tadah({"tadah", "train", "-c", "extra.train"});
    const std::string rep = reported(r);
    INFO(c.text << ": status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "Key " + std::string(c.key) + " on line " +
                            std::to_string(line) +
                            " of extra.train is not accepted here"));
    CHECK(contains(rep, c.owner));
    CHECK(contains(rep, "a configuration file of tadah train"));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }

  std::filesystem::remove("pot_single.tadah");
  write_plain_fit("config.train",
                  kTaDimerModel + plain_fit_block("", "db.tadah", "1e-3"));
  const CliRun t = run_tadah({"tadah", "train", "-c", "config.train"});
  INFO("train: status " << t.status << "\n" << reported(t));
  REQUIRE(t.status == 0);
  const std::string pot = slurp("pot_single.tadah");
  std::ofstream("lined_pot.tadah") << pot << "ANALYTICS true\n";
  {
    const CliRun p = run_tadah(
        {"tadah", "predict", "-d", "db.tadah", "-p", "lined_pot.tadah"});
    const std::string rp = reported(p);
    INFO("predict lined_pot.tadah: status " << p.status << "\n" << rp);
    CHECK(p.status == 1);
    CHECK(contains(rp, "Key ANALYTICS on line " +
                           std::to_string(lines_in(pot) + 1) +
                           " of lined_pot.tadah is not accepted here: "
                           "ANALYTICS is "));
    CHECK(contains(rp, "tadah predict"));
    CHECK(contains(rp, ", and a potential with the line POTENTIAL_FORMAT 1 "
                       "holds the keys of its model alone"));
  }
  const std::string earlier = earlier_form(pot);
  std::ofstream("old_pot.tadah") << earlier << "ANALYTICS true\n";
  {
    const CliRun p = run_tadah(
        {"tadah", "predict", "-d", "db.tadah", "-p", "old_pot.tadah"});
    INFO("predict old_pot.tadah: status " << p.status << "\n" << reported(p));
    CHECK(p.status == 1);
    CHECK(contains(reported(p), "old_pot.tadah has WEIGHTS and no "
                                "POTENTIAL_FORMAT line. tadah upgrade -p "
                                "old_pot.tadah -o old_pot.upgraded.tadah "
                                "writes it with the line."));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", "old_pot.tadah",
                                "-o", "old_pot.upgraded.tadah"});
    INFO("upgrade: status " << u.status << "\n" << reported(u));
    REQUIRE(u.status == 0);
    CHECK(contains(u.out, "  ANALYTICS true (line " +
                              std::to_string(lines_in(earlier) + 1) +
                              "): "));
  }
  const CliRun p = run_tadah(
      {"tadah", "predict", "-d", "db.tadah", "-p", "old_pot.upgraded.tadah"});
  const std::string rp = reported(p);
  INFO("predict: status " << p.status << "\n" << rp);
  CHECK(p.status == 0);
  CHECK_FALSE(contains(p.err, "ANALYTICS"));
}

/* Pins: tadah data print leaves the format of standard output as it found
 * it: `tadah data print -s nacl_p1.cif` (exit 0) and then, in the same
 * process, `tadah train -c config.a -v 1` on the three Ta dimers with
 * M_KRR Kern_RBF (MPARAMS 1.0) print the kernel's settings line "Kern_RBF |
 * sigma: 1 | gamma: 1" (the kernel copies the format of std::cout).
 * Before the fix: printing the structure left std::cout std::fixed at the
 * printer's precision, and the line read "Kern_RBF | sigma: 1.000000 |
 * gamma: 1.000000". */
TEST_CASE("Subcommand: tadah data print leaves the format of standard "
          "output as it found it",
          "[TadahCLI][kernel_line][stream_state]") {
  ScratchCwd cwd("print_stream_state");
  { std::ofstream os("nacl_p1.cif"); os << kNaClP1Cif; }
  const CliRun p = run_tadah({"tadah", "data", "print", "-s", "nacl_p1.cif"});
  INFO("data print: status " << p.status << "\n" << reported(p));
  REQUIRE(p.status == 0);
  REQUIRE(contains(p.out, "Volume"));
  write_ta_dimers();
  std::string base = kTaDimerModel;
  const std::string linear = "MODEL M_BLR BF_Linear\n";
  const auto at = base.find(linear);
  REQUIRE(at != std::string::npos);
  base.replace(at, linear.size(), "MODEL M_KRR Kern_RBF\nSBASIS 3\n");
  write_plain_fit("config.a", base + "MPARAMS 1.0\n" +
                                  plain_fit_block("    OUTFILE pot_a.tadah\n",
                                                  "db.tadah", "1e-3"));
  const CliRun k = run_tadah({"tadah", "train", "-c", "config.a", "-v", "1"});
  INFO("Kern_RBF train: status " << k.status << "\n" << reported(k));
  CHECK(k.status == 0);
  CHECK(lines_with(k.out, "Kern_RBF | sigma: 1 | gamma: 1") == 1u);
}

namespace {

/* Writes @p name, a fit of bcc.tadah (written by write_bcc_seed_density)
 * with
 * AUDIT error by TYPEMB DM_mJoin of DM_EAD 0 1 1 (a Gaussian channel,
 * CGRIDMB(1)) and DM_Blip 0 2 2 (two blips, CGRIDMB(2) and (3)), CGRIDMB
 * @p cgridmb, every SGRIDMB 1, RCUTMB 5.6 5.6, to @p outfile, with its
 * FITMODE block. DM_Blip, below C^3, comes from the lines of a potential
 * (@p name with ".tadah" appended, which @p name includes with CONFIG): a
 * fit reads them with a warning. */
void write_bcc_joined_density(const std::string& name,
                              const std::string& cgridmb,
                              const std::string& outfile) {
  std::ofstream(name + ".tadah")
      << "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1\n"
         "INIT2B false\nINITMB true\nTYPEMB DM_mJoin\nTYPEMB DM_EAD 0 1 1 Ta Ta\n"
         "TYPEMB DM_Blip 0 2 2 Ta Ta\nRCTYPEMB Cut_PT Cut_PT\n"
         "RCUTMB 5.6 5.6\nCGRIDMB " << cgridmb << "\nSGRIDMB 1 1 1\n"
         "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n"
         "WEIGHTS 0 0 0\n";
  write_plain_fit(
      name,
      "CONFIG " + name + ".tadah\n" +
          plain_fit_block("    AUDIT error\n    OUTFILE " + outfile + "\n",
                          "bcc.tadah", "1e-3"));
}

}  // namespace

/* Pins: tadah train with AUDIT error judges each descriptor of a DM_mJoin
 * line by its own channels: DM_EAD's Gaussian at the origin (CGRIDMB(1) =
 * 0, SGRIDMB 1: 5e-4 at the nearest neighbour of bcc Ta, 2.77 A) joined
 * with DM_Blip's blips at 3 and 3.5 trains (exit 0, the potential
 * written); with the second blip at 30 A the run exits 1 naming
 * "DM_Blip.CGRIDMB" and "CGRIDMB(3) = 30", and nothing of CGRIDMB(1).
 * Before the fix: the first exited 1, DM_Blip judging the Gaussian at the
 * origin as a blip ("[FAIL] DM_Blip.CGRIDMB -- CGRIDMB(1) = 0 with
 * SGRIDMB(1) = 1: the support of the blip ... holds no neighbour
 * distance"), while a lone DM_EAD with that channel trains; the second
 * named CGRIDMB(1) as well. */
TEST_CASE("Subcommand: train with AUDIT error judges each descriptor of a "
          "DM_mJoin line by its own channels",
          "[TadahCLI][exit-status][audit]") {
  ScratchCwd cwd("audit_join");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  write_bcc_joined_density("join.train", "0.0 3.0 3.5", "join.tadah");
  const CliRun r = run_tadah({"tadah", "train", "-c", "join.train"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("join.tadah"));
  write_bcc_joined_density("far.train", "0.0 3.0 30", "far.tadah");
  const CliRun f = run_tadah({"tadah", "train", "-c", "far.train"});
  const std::string rep = reported(f);
  INFO("far: status " << f.status << "\n" << rep);
  CHECK(f.status == 1);
  CHECK(contains(rep, "DM_Blip.CGRIDMB"));
  CHECK(contains(rep, "CGRIDMB(3) = 30"));
  CHECK_FALSE(contains(rep, "CGRIDMB(1)"));
  CHECK_FALSE(std::filesystem::exists("far.tadah"));
}

namespace {

/* The model lines of a fit of bcc.tadah. */
const char* const kBlockModel =
    "DBFILE bcc.tadah\nATOM Ta\nWATOM 1\n"
    "FORCE false\nSTRESS false\nBIAS false\nNORM false\n"
    "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nOALGO 1\n";

/* The lines of kBlockModel that the configuration the writer writes of a
 * configuration of it holds above its FITMODE block, block_model_fit(). */
const char* const kBlockModelLines =
    "ATOM Ta\nWATOM 1\nBIAS false\nNORM false\nMODEL M_BLR BF_Linear\n";

/* The FITMODE block, after a blank line, that the writer writes of a
 * configuration of kBlockModel with the lines AUDIT error and OUTFILE
 * @p outfile. */
std::string block_model_fit(const std::string& outfile) {
  return plain_fit_block("    AUDIT error\n    OUTFILE " + outfile + "\n",
                         "bcc.tadah", "1e-3");
}

}  // namespace

/* Pins: tadah train with AUDIT error refuses a D2_Knot5 seed whose cutoff
 * holds no neighbour distance (RCUT2B 2, knots 1.5 and 2, on bcc Ta cells
 * whose nearest neighbours are 2.77 A apart or more): exit 1, the FAIL
 * finding naming D2_Knot5.RCUT2B, and no potential written.
 * Before the fix: D2_Knot5's cutoff had no check: the audit passed, and a
 * potential whose descriptor is 0 for every structure was trained (exit
 * 0). */
TEST_CASE("Subcommand: train with AUDIT error refuses a cutoff that holds "
          "no neighbour distance",
          "[TadahCLI][exit-status][audit]") {
  ScratchCwd cwd("audit_short_cutoff");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  write_plain_fit(
      "knot.train",
      kBlockModelLines +
          std::string("INIT2B true\nINITMB false\nTYPE2B D2_Knot5 2 2 Ta Ta\n"
                      "RCTYPE2B Cut_Dummy\nRCUT2B 2.0\nCGRID2B 1.5 2.0\n"
                      "KDEG2B 5 5\n") +
          block_model_fit("knot.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "knot.train"});
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 1);
  CHECK(contains(reported(r), "D2_Knot5.RCUT2B"));
  CHECK_FALSE(std::filesystem::exists("knot.tadah"));
}

namespace {

/* The lines of a DESCRIPTOR block of a DM_Embed component, ta, whose
 * density cutoff has RADIUS @p radius (blips at 0.5, 1 and 1.5 A). */
std::string embed_component_lines(const std::string& radius) {
  return "DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS Blip5\n"
         "FORM NONNEG\nCENTRES 0.5 1.0 1.5\nETA 1.5 1.5 1.5\n"
         "AMPLITUDES 0.4 0.2 0.1\nCUTOFF\nTYPE Cut_Poly7\nRADIUS " +
         radius +
         "\nENDCUTOFF\nENDDENSITY\nEMBEDDING\nBASIS Gaussian\n"
         "CENTRES 0.0 0.5 1.0 1.5\nWIDTHS 0.5 0.5 0.5 0.5\n"
         "REFERENCE ZERO\nENVELOPE\nTYPE Smoothstep4\nCUTOFF 2.0\n"
         "ENDENVELOPE\nENDEMBEDDING\nENDDESCRIPTOR\n";
}

}  // namespace

/* Pins: tadah train with AUDIT error refuses a DM_Embed component whose
 * density cutoff holds no neighbour distance (RADIUS 2 on bcc Ta cells
 * whose nearest neighbours are 2.77 A apart or more): exit 1, the FAIL
 * finding naming TA.DENSITY.CUTOFF.RADIUS, and no potential written; with
 * RADIUS 5.6 the same configuration trains (exit 0, the potential
 * written).
 * Before the fix: DM_Embed's metadata had no cutoff check: the audit
 * passed, and a potential whose density is 0 for every atom was trained
 * (exit 0). */
TEST_CASE("Subcommand: train with AUDIT error refuses a DESCRIPTOR block "
          "whose density cutoff holds no neighbour distance",
          "[TadahCLI][exit-status][audit]") {
  ScratchCwd cwd("audit_embed_cutoff");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  write_plain_fit("short.train",
                  kBlockModelLines +
                      std::string("INIT2B false\nINITMB true\n") +
                      embed_component_lines("2.0") +
                      block_model_fit("short.tadah"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "short.train"});
  INFO("RADIUS 2: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 1);
  CHECK(contains(reported(r), "TA.DENSITY.CUTOFF.RADIUS"));
  CHECK_FALSE(std::filesystem::exists("short.tadah"));
  write_plain_fit("wide.train",
                  kBlockModelLines +
                      std::string("INIT2B false\nINITMB true\n") +
                      embed_component_lines("5.6") +
                      block_model_fit("wide.tadah"));
  const CliRun w = run_tadah({"tadah", "train", "-c", "wide.train"});
  INFO("RADIUS 5.6: status " << w.status << "\n" << reported(w));
  CHECK(w.status == 0);
  CHECK(std::filesystem::exists("wide.tadah"));
}

#ifdef TADAH_ENABLE_SOLVERS

/* ---- [preflight_audit]: tadah hpo and the critical-parameter audit ---- */

namespace {

/* Writes, in the working directory, val.db (one rattled bcc Ta cell),
 * config.val, fw.train (D2_BP of 5 functions, every weight pinned, no
 * training DBFILE, AUDIT off: the default) and fw.hpo (OPTIM FIXWEIGHT
 * (1) alone). The nested fits of the [preflight_audit] case, each written
 * as one configuration, are those of fw.train with fw.hpo and of wide.train
 * (the same model with DBFILE val.db, no FIXINDEX, AUDIT warn) with
 * wide.hpo (OPTIM SGRID2B (1) alone). */
void write_audit_fixture() {
  std::ofstream("val.db")
      << "rattled_bcc_ta_1\n1.0 1.0 1.0\n-0.30 0.0\n"
         "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
         "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
         "Ta 0.05 -0.03 0.02  0.31 -0.12 0.05\n"
         "Ta 1.70 1.62 1.68  -0.22 0.17 -0.09\n"
         "Ta -0.04 0.06 3.33  0.04 0.21 -0.15\n"
         "Ta 1.61 1.69 4.92  -0.13 -0.26 0.19\n\n";
  std::ofstream("config.val") << "DBFILE val.db\n";
  const std::string model =
      "ATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_BP 5 5 Ta Ta\n"
      "CGRID2B 0.3 0.6 1.0 1.4 1.8\nSGRID2B 2.0 2.7 3.4 4.2 5.0\n"
      "RCTYPE2B Cut_PT\nRCUT2B 5.0\nBIAS false\nNORM false\n"
      "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nOALGO 4\n";
  std::ofstream("fw.train")
      << model << "FIXINDEX 1-5\nFIXWEIGHT -15.0 22.5 -32.5 17.5 -10.0\n";
  const std::string head =
      "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
      "LOSS L2\nPC_ERMSE 0 1\n";
  std::ofstream("fw.hpo") << head << "OPTIM FIXWEIGHT (1) -30.0 0.0\n";
}

/* Writes @p out, the configuration that the writer
 * (tadah::mlip::fit::write_configuration) writes of the nested fit of the
 * training configuration @p train, the target file @p target and the
 * validation configuration @p validation of the working directory: the
 * search of a case whose target file holds the block that `tadah analysis
 * suggest_bounds` writes in the case, which the test cannot hold as a
 * text. */
void write_nested_configuration(const std::string& train,
                                const std::string& target,
                                const std::string& validation,
                                const std::string& out) {
  tadah::mlip::fit::WriterInput input;
  input.configuration = train;
  input.target = target;
  input.validation = validation;
  const std::string text = tadah::mlip::fit::write_configuration(input).text();
  std::ofstream(out) << text;
}

}  // namespace

/* Pins: `tadah train --dry-run` of a nested fit (the files of
 * write_audit_fixture written as one configuration: fw_nested.train of
 * fw.train and fw.hpo, wide_nested.train of wide.train and wide.hpo) of a
 * search of FIX WEIGHTS alone (D2_BP, every weight pinned, AUDIT off: the
 * default) prints no critical-parameter warning (exit 0); with AUDIT warn and
 * a search of SGRID2B alone, the fixed RCUT2B of the searched descriptor is
 * flagged once ("D2_BP.RCUT2B -- RCUT2B (1) is a critical parameter that
 * no FIT line fits: ...", one line, naming the line FIT RCUT2B (1) low
 * high).
 * Before the fix: a preview of the audit ran before every run and check,
 * whatever AUDIT said and whatever the search space held: the first check
 * printed the RCUT2B warning once, and the second twice (the preview, then
 * the audit of AUDIT warn); the warning read "Critical hyperparameter is
 * fixed in the seed config and is not in any OPTIM block ...", naming no
 * entry. */
TEST_CASE("Subcommand: hpo --check gives the critical-parameter warnings of "
          "AUDIT warn once, and none for a search of FIXWEIGHT alone",
          "[TadahCLI][exit-status][solvers][preflight_audit]") {
  ScratchCwd cwd("nfp_preflight");
  write_audit_fixture();
  {
    std::ofstream os("fw_nested.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING NONE\n"
          "        FIX WEIGHTS (1-5) -15.0 22.5 -32.5 17.5 -10.0\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WEIGHTS (1) -30.0 0.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  /* The validation data of the wide nest: a copy of its training data
   * under a name of its own, as a nest reads each file in one role. */
  std::filesystem::copy_file("val.db", "wide_val.db");
  {
    std::ofstream os("wide_nested.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 5 5 Ta Ta\n"
          "CGRID2B 0.3 0.6 1.0 1.4 1.8\n"
          "SGRID2B 2.0 2.7 3.4 4.2 5.0\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 5.0\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    AUDIT warn\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE val.db\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE wide_val.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO CHOLESKY\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   SGRID2B (1) 1.0 3.0\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 1\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const std::string warning =
      "is a critical parameter that no FIT line fits: it is fixed at its "
      "value in the configuration";
  const CliRun fw = run_tadah(
      {"tadah", "train", "-c", "fw_nested.train", "--dry-run"});
  INFO("FIXWEIGHT alone: status " << fw.status << "\n" << reported(fw));
  CHECK(fw.status == 0);
  CHECK(lines_with(reported(fw), warning) == 0u);
  const CliRun wide = run_tadah(
      {"tadah", "train", "-c", "wide_nested.train", "--dry-run"});
  INFO("AUDIT warn: status " << wide.status << "\n" << reported(wide));
  CHECK(wide.status == 0);
  CHECK(lines_with(reported(wide), "D2_BP.RCUT2B") == 1u);
  CHECK(lines_with(reported(wide), warning) == 1u);
  CHECK(lines_with(reported(wide), "RCUT2B (1) " + warning) == 1u);
  CHECK(lines_with(reported(wide),
                   "suggests bounds for a line FIT RCUT2B (1) low high.") ==
        1u);
}

/* Pins: tadah hpo --check -c of a training configuration with an
 * ANALYTICS true line (an option of tadah predict) exits 1 naming the key,
 * its line, the file, tadah predict and tadah hpo.
 * Before the fix: the check passed (exit 0) and a run would have written
 * the line into every potential. */
TEST_CASE("Subcommand: hpo -c refuses a key of another command",
          "[TadahCLI][exit-status][solvers][command_keys]") {
  ScratchCwd cwd("nfp_command_keys");
  write_audit_fixture();
  std::ofstream("extra.train") << slurp("fw.train") << "ANALYTICS true\n";
  const std::string base = slurp("fw.train");
  const std::size_t line =
      static_cast<std::size_t>(std::count(base.begin(), base.end(), '\n')) + 1;
  const CliRun r = run_tadah({"tadah", "hpo", "--check", "-c", "extra.train",
                              "--hpotarget", "fw.hpo", "--validation",
                              "config.val"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "Key ANALYTICS on line " + std::to_string(line) +
                          " of extra.train is not accepted here"));
  CHECK(contains(rep, "tadah predict"));
  CHECK(contains(rep, "a configuration file of tadah hpo"));
}

/* Pins: the OPTIM block tadah analysis suggest_bounds writes for a seed is
 * accepted by the dry run of a nested fit with that seed: for D2_Blip5 (four
 * blips, RCUT2B 5.6) and DM_EAD with Gaussian channels at 2.9, 3.3 and
 * 4.7 A (SGRIDMB 4, RCUTMB 5.6) on three bcc Ta cells, suggest_bounds
 * exits 0, and `tadah train --dry-run` of the configuration the writer
 * writes of the seed, a target file of an optimiser, PC_ERMSE and the
 * block, and config.val (seed.nested; the block's OPTIM lines its STAGE2
 * FIT lines) exits 0: every box holds the seed's value.
 * Before the fix: the RCUT2B and RCUTMB boxes ended at the 99th percentile
 * of the distances within the seed's cutoff, below 5.6, and every CGRIDMB
 * box was the first shell's, which 4.7 lies outside: tadah hpo --check
 * exited 1 ("INIT[OUTER] starting point 1: ... lies outside its OPTIM
 * bounds"). */
TEST_CASE("Subcommand: the block of analysis suggest_bounds passes hpo "
          "--check with its seed",
          "[TadahCLI][exit-status][solvers][suggest_bounds]") {
  ScratchCwd cwd("suggest_bounds_nfp");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  std::ofstream("seed.train")
      << "DBFILE bcc.tadah\nATOM Ta\nWATOM 1\nINIT2B true\nINITMB true\n"
         "TYPE2B D2_Blip5 4 4 Ta Ta\nRCTYPE2B Cut_PT\nRCUT2B 5.6\n"
         "CGRID2B 2.5 3.0 3.5 4.0\nSGRID2B 1 1 1 1\n"
         "TYPEMB DM_EAD 0 3 3 Ta Ta\nRCTYPEMB Cut_PT\nRCUTMB 5.6\n"
         "CGRIDMB 2.9 3.3 4.7\nSGRIDMB 4 4 4\n"
         "FORCE false\nSTRESS false\nBIAS false\nNORM false\n"
         "MODEL M_BLR BF_Linear\nLAMBDA 1e-3\nOALGO 1\n";
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("bcc.tadah", "bcc_val.tadah");
  std::ofstream("config.val") << "DBFILE bcc_val.tadah\n";
  const CliRun s = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                              "seed.train", "-o", "block.hpo"});
  INFO("suggest_bounds: status " << s.status << "\n" << reported(s));
  REQUIRE(s.status == 0);
  std::ofstream("target.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\n" << slurp("block.hpo");
  write_nested_configuration("seed.train", "target.hpo", "config.val",
                             "seed.nested");
  const CliRun c =
      run_tadah({"tadah", "train", "-c", "seed.nested", "--dry-run"});
  INFO("train --dry-run: status " << c.status << "\n" << reported(c) << "\n"
                                  << slurp("seed.nested"));
  CHECK(c.status == 0);
}

namespace {

/* The second value of the line of @p block that starts with @p prefix
 * ("OPTIM RCUT2B (1) "): its high bound; -1 when there is no such line. */
double high_bound(const std::string& block, const std::string& prefix) {
  std::istringstream in(block);
  for (std::string line; std::getline(in, line);) {
    if (line.compare(0, prefix.size(), prefix) != 0) continue;
    std::istringstream values(line.substr(prefix.size()));
    double lo = 0.0, hi = -1.0;
    values >> lo >> hi;
    return hi;
  }
  return -1.0;
}

/* The comment line before the line of @p block that starts with @p prefix
 * ("" when there is none). */
std::string comment_before(const std::string& block,
                           const std::string& prefix) {
  std::istringstream in(block);
  std::string last;
  for (std::string line; std::getline(in, line);) {
    if (line.compare(0, prefix.size(), prefix) == 0) return last;
    if (!line.empty()) last = line;
  }
  return "";
}

}  // namespace

/* Pins: the block tadah analysis suggest_bounds writes for each of these
 * seeds, on three bcc Ta cells, is accepted by the dry run of a nested fit
 * with that seed: `tadah train --dry-run` of the configuration the writer
 * writes of the seed, a target file of an optimiser, PC_ERMSE and the
 * block, and config.val (<name>.nested) exits 0:
 *  - "ta": the Ta seed of the HPO tests (D2_Blip5 with LIN grids, RCUT2B
 *    5.6, and DM_REAM of a Gaussian density with CGRIDMB 0), whose RCUT2B
 *    box ends past 6 A
 *    (at the 99th percentile of the distances up to 7 A, which no distance
 *    within 5.6 A gives), its comment naming the 99th percentile of the
 *    distances and their reach, 1.25 times the largest cutoff of the seed;
 *  - "zbl": D2_ZBL (its TYPE2B values have no OPTIM line);
 *  - "join": DM_mJoin of two DM_mBlipEnv, which share RCUTENV;
 *  - "blip": DM_Blip with a centre at the origin and one at 4.7 A;
 *  - "short": D2_Blip5 and DM_mBlipEnv with cutoffs of 2 A, which hold no
 *    neighbour distance (the block keeps the fixed ranges of RCUTENV,
 *    CEMBFUNC and SEMBFUNC).
 * The seeds "join", "blip" and "short", below C^3, are potentials (files
 * with WEIGHTS), whose lines a fit reads with a warning.
 * Before the fix: "ta" passed tadah hpo --check, but its RCUT2B box was
 * 5.54 to 5.64, below 6 (the 99th percentile of the distances within 5.6
 * to 1.05 times the second peak of the distances, a reversed range the
 * block swapped), its comment the scale and the role of RCUT2B; "join" was
 * refused ("the index is already selected by the OPTIM
 * RCUTENV line"), and "short" too ("the low bound 0 is not > 0", an
 * SGRID2B box widened from (0, 0)). */
TEST_CASE("Subcommand: the block of analysis suggest_bounds passes hpo "
          "--check for the Ta seed, D2_ZBL, a DM_mJoin line, a blip at the "
          "origin and cutoffs that hold no neighbour",
          "[TadahCLI][exit-status][solvers][suggest_bounds]") {
  ScratchCwd cwd("suggest_bounds_seeds");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("bcc.tadah", "bcc_val.tadah");
  std::ofstream("config.val") << "DBFILE bcc_val.tadah\n";
  const std::string mblipenv =
      "TYPEMB DM_mBlipEnv 0 1 1 7 7 Ta Ta\nRCUTENV 5.0\nRCTYPEMB Cut_Poly\n"
      "SGRIDMB 0.2\nCGRIDMB 0.0\nSEMBFUNC 1 1 1 1 1 1 1\n"
      "CEMBFUNC 1 2 3 4 5 6 7\n";
  const std::vector<std::pair<std::string, std::string>> seeds = {
      {"ta",
       "INIT2B true\nINITMB true\nTYPE2B D2_Blip5 7 7 Ta Ta\n"
       "RCTYPE2B Cut_Poly7\nSGRID2B LIN 7 1.5 1.8\nCGRID2B LIN 7 0.1 3.0\n"
       "RCUT2B 5.6\nRCUTMB 5.6\n"
       "TYPEMB DM_REAM 1 1 1 1 7 7 0 0 Ta Ta\nRHOFORM NONNEG\n"
       "RCTYPEMB Cut_Poly7\nSGRIDMB 0.2\nCGRIDMB 0.0\nAMPGRIDMB 1.0\n"
       "SEMBFUNC 1 1 1 1 1 1 1\nCEMBFUNC 1 2 3 4 5 6 7\n"},
      {"zbl",
       "INIT2B true\nINITMB false\n"
       "TYPE2B D2_ZBL 0.5292 0.88534 0.23 0.23 Ta Ta\nRCTYPE2B Cut_PT\n"
       "RCUT2B 5.0\n"},
      {"join",
       "INIT2B false\nINITMB true\nTYPEMB DM_mJoin\n"
       "TYPEMB DM_mBlipEnv 0 1 1 3 3 Ta Ta\n"
       "TYPEMB DM_mBlipEnv 0 1 1 3 3 Ta Ta\nRCUTENV 5.0\n"
       "RCTYPEMB Cut_PT Cut_PT\nRCUTMB 5.6 5.0\nSGRIDMB 0.2 0.3\n"
       "CGRIDMB 0.0 2.9\nSEMBFUNC 1 1 1 1 1 1\nCEMBFUNC 1 2 3 1 2 3\n"
       "WEIGHTS 0 0 0 0 0 0\n"},
      {"blip",
       "INIT2B false\nINITMB true\nTYPEMB DM_Blip 0 2 2 Ta Ta\n"
       "RCTYPEMB Cut_PT\nRCUTMB 5.6\nCGRIDMB 0 4.7\nSGRIDMB 0.8 1\n"
       "WEIGHTS 0 0\n"},
      {"short",
       "INIT2B true\nINITMB true\nTYPE2B D2_Blip5 2 2 Ta Ta\n"
       "RCTYPE2B Cut_PT\nRCUT2B 2.0\nCGRID2B 1.0 1.5\nSGRID2B 1 1\n"
       "RCUTMB 2.0\n" + mblipenv + "WEIGHTS 0 0 0 0 0 0 0 0 0\n"},
  };
  for (const auto& [name, lines] : seeds) {
    CAPTURE(name);
    const std::string train = name + ".train";
    const std::string block = name + ".block";
    const std::string target = name + ".hpo";
    if (lines.find("WEIGHTS") == std::string::npos) {
      std::ofstream(train) << kBlockModel << lines;
    } else {
      std::ofstream(name + ".tadah")
          << "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1\nBIAS false\n"
             "NORM false\nMODEL M_BLR BF_Linear\n" << lines;
      std::ofstream(train) << "DBFILE bcc.tadah\nFORCE false\nSTRESS false\n"
                              "LAMBDA 1e-3\nOALGO 1\nCONFIG " << name
                           << ".tadah\n";
    }
    const CliRun s = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                                train, "-o", block});
    INFO("suggest_bounds: status " << s.status << "\n" << reported(s));
    REQUIRE(s.status == 0);
    std::ofstream(target)
        << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
           "LOSS L2\nPC_ERMSE 0 1\n" << slurp(block);
    const std::string nested = name + ".nested";
    write_nested_configuration(train, target, "config.val", nested);
    const CliRun c = run_tadah({"tadah", "train", "-c", nested, "--dry-run"});
    INFO("train --dry-run: status " << c.status << "\n" << reported(c)
                                    << "\n" << slurp(nested));
    CHECK(c.status == 0);
    if (name != "ta") continue;
    const std::string text = slurp(block);
    CHECK(high_bound(text, "OPTIM RCUT2B (1) ") > 6.0);
    const std::string why = comment_before(text, "OPTIM RCUT2B (1) ");
    CHECK(contains(why, "99th percentile"));
    CHECK(contains(why, "1.25 times"));
  }
}

/* Pins: the block tadah analysis suggest_bounds writes for a seed of
 * D2_Knot5 (knots 3 4 5, RCUT2B 5) and a knot DM_REAM density (knots 3 4
 * 5, RCUTMB 5), each alone on its TYPE line, on three bcc Ta cells, has no
 * OPTIM RCUT2B or RCUTMB line (and one OPTIM CGRID2B line, the knots), and
 * `tadah train --dry-run` of the configuration the writer writes of that
 * seed, a target file of an optimiser, PC_ERMSE and the block, and
 * config.val (knot.nested) passes
 * it (exit 0) without the warning that an OPTIM line of a knot cutoff has
 * no effect ("has no effect for the knot basis family").
 * Before the fix: the block had "OPTIM RCUTMB (1) ...", and tadah hpo
 * --check warned "OPTIM RCUTMB has no effect for the knot basis family:
 * ... (a wasted search dimension)". */
TEST_CASE("Subcommand: the block of analysis suggest_bounds for knot "
          "channels passes hpo --check without an OPTIM line of a knot "
          "cutoff",
          "[TadahCLI][exit-status][solvers][suggest_bounds][knot]") {
  ScratchCwd cwd("suggest_bounds_knots");
  write_bcc_seed_density("unused.train", "0.0", "unused.tadah");
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("bcc.tadah", "bcc_val.tadah");
  std::ofstream("config.val") << "DBFILE bcc_val.tadah\n";
  std::ofstream("knot.train")
      << kBlockModel
      << "INIT2B true\nINITMB true\nTYPE2B D2_Knot5 3 0 Ta Ta\n"
         "RCTYPE2B Cut_Dummy\nRCUT2B 5.0\nCGRID2B 3 4 5\n"
         "TYPEMB DM_REAM 2 3 0 3 3 0 0 0 Ta Ta\nRCTYPEMB Cut_Dummy\n"
         "RCUTMB 5.0\nCGRIDMB 3 4 5\nAMPGRIDMB 0.3 0.2 0.1\n"
         "CEMBFUNC 0 1 2\nRHOFORM SIGNED\nEMBF0 FREE\n";
  const CliRun s = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                              "knot.train", "-o", "knot.block"});
  INFO("suggest_bounds: status " << s.status << "\n" << reported(s));
  REQUIRE(s.status == 0);
  const std::string block = slurp("knot.block");
  INFO(block);
  // A line of the block, not its comments, which name the OPTIM lines that
  // tadah hpo warns about.
  auto lines_starting = [&block](const std::string& prefix) {
    std::size_t n = 0;
    std::istringstream in(block);
    for (std::string line; std::getline(in, line);)
      if (line.compare(0, prefix.size(), prefix) == 0) ++n;
    return n;
  };
  CHECK(lines_starting("OPTIM RCUT2B") == 0u);
  CHECK(lines_starting("OPTIM RCUTMB") == 0u);
  CHECK(lines_starting("OPTIM CGRID2B") == 1u);
  std::ofstream("knot.hpo")
      << "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
         "LOSS L2\nPC_ERMSE 0 1\n" << block;
  write_nested_configuration("knot.train", "knot.hpo", "config.val",
                             "knot.nested");
  const CliRun c =
      run_tadah({"tadah", "train", "-c", "knot.nested", "--dry-run"});
  INFO("train --dry-run: status " << c.status << "\n" << reported(c));
  CHECK(c.status == 0);
  CHECK(lines_with(reported(c), "has no effect for the knot basis family") ==
        0u);
}

#endif  // TADAH_ENABLE_SOLVERS

/* ---- [inert]: keys that change nothing a fit gives -------------------- */

namespace {

/* A D2_EAM + DM_EAM training configuration on the small Ta setfl, with
 * WATOM @p watom on line 2 ("config") and the lines of the model in the
 * potential that it includes (eam_model()), and its dataset (three bcc
 * cells). */
void write_eam_training(const std::string& watom) {
  { std::ofstream os("eam_small.alloy"); os << small_ta_setfl(); }
  std::ofstream("db.tadah") << bcc_ta_entry("bcc-Ta-3.25", 3.25, -16.2)
                            << bcc_ta_entry("bcc-Ta-3.30", 3.30, -16.3)
                            << bcc_ta_entry("bcc-Ta-3.35", 3.35, -16.1);
  write_plain_fit("config",
                  "ATOM Ta\nWATOM " + watom + "\n" +
                      eam_model("INIT2B true\nTYPE2B D2_EAM 0 Ta Ta\n"
                                "RCTYPE2B Cut_Dummy\nRCUT2B 4.5\n"
                                "INITMB true\nTYPEMB DM_EAM 0 Ta Ta\n"
                                "RCTYPEMB Cut_Dummy\nRCUTMB 4.5\n"
                                "SETFL eam_small.alloy\n",
                                2) +
                      "BIAS false\nNORM false\nMODEL M_BLR BF_Linear\n" +
                      plain_fit_block("    VERBOSE 0\n", "db.tadah", "1e-3"));
}

}  // namespace

/* Pins: `tadah train -c` refuses, with status 1 and without writing a
 * potential, a configuration with a line that changes nothing a fit gives,
 * naming the key, its values, the line and the file:
 *  - MBLOCK 64, NBLOCK 64, MPIWPCKG 50 (deprecated), EMBF0 FREE and RHOFORM
 *    SIGNED (no DM_REAM block) on line 13 of config.train (a D2_BP fit, the
 *    line below its model and above its FITMODE block): "tadah train: the
 *    configuration has a line that changes nothing a fit gives, and a fit
 *    refuses it: MBLOCK 64 (line 13 of config.train): ...";
 *  - WATOM 2.5 (line 2 of config) with D2_EAM and DM_EAM, which take their
 *    functions from the SETFL file unweighted: "WATOM 2.5 (line 2 of
 *    config): no descriptor of the configuration reads it (D2_EAM and
 *    DM_EAM ...)".
 * The same configurations without those lines, and with WATOM 1, train.
 * Before the fix: each trained (exit 0, pot_single.tadah): MBLOCK, NBLOCK,
 * MPIWPCKG, EMBF0 and RHOFORM with a WARNING, WATOM without one.
 * Before the configurations held their FITMODE blocks: the lines were line
 * 18 of config.train and line 3 of config, below the lines of the fit. */
TEST_CASE("Subcommand: train refuses a line that changes nothing a fit "
          "gives, naming the key, the line and the file",
          "[TadahCLI][exit-status][train][inert]") {
  ScratchCwd cwd("train_inert");
  for (const std::string line : {"MBLOCK 64", "NBLOCK 64", "MPIWPCKG 50",
                                 "EMBF0 FREE", "RHOFORM SIGNED"}) {
    INFO(line);
    write_ta_dimers();
    write_plain_fit("config.train",
                    kTaDimerModel + line + "\n" +
                        plain_fit_block("", "db.tadah", "1e-3"));
    std::filesystem::remove("pot_single.tadah");
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah train: the configuration has a line that "
                        "changes nothing a fit gives, and a fit refuses it: " +
                            line + " (line 13 of config.train): "));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }
  {
    write_eam_training("2.5");
    std::filesystem::remove("pot_single.tadah");
    const CliRun r = run_tadah({"tadah", "train", "-c", "config"});
    const std::string rep = reported(r);
    INFO("WATOM 2.5: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "WATOM 2.5 (line 2 of config): no descriptor of the "
                        "configuration reads it (D2_EAM and DM_EAM"));
    CHECK_FALSE(std::filesystem::exists("pot_single.tadah"));
  }
  {
    write_ta_dimer_plain_fit();
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train"});
    INFO("no inert line: status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    write_eam_training("1");
    const CliRun e = run_tadah({"tadah", "train", "-c", "config"});
    INFO("WATOM 1: status " << e.status << "\n" << reported(e));
    CHECK(e.status == 0);
  }
}

/* Pins: `tadah train` of a D2_EAM + DM_EAM configuration without a WATOM
 * line exits 0, writes a potential without a WATOM line, and says nothing
 * of WATOM; `tadah predict` of that potential says nothing of WATOM either.
 * (WATOM = Z is given only to a configuration a descriptor of which reads
 * WATOM.)
 * Before the fix: the potential had a WATOM 73 line, the WATOM train gives
 * a configuration without one; with the refusal of a WATOM no descriptor
 * reads, train then gave the notice of WATOM 73 and refused it (exit 1). */
TEST_CASE("Subcommand: train of a D2_EAM and DM_EAM configuration without "
          "WATOM gives it no WATOM",
          "[TadahCLI][exit-status][train][inert]") {
  ScratchCwd cwd("train_eam_no_watom");
  write_eam_training("1");
  {
    std::istringstream in(slurp("config"));
    std::string out;
    for (std::string l; std::getline(in, l);)
      if (l.rfind("WATOM", 0) != 0) out += l + "\n";
    write_plain_fit("config_nowatom", out);
  }
  const CliRun t = run_tadah({"tadah", "train", "-c", "config_nowatom", "-o",
                              "pot.tadah"});
  INFO("train: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  CHECK(count_lines_with(reported(t), "WATOM") == 0u);
  REQUIRE(std::filesystem::exists("pot.tadah"));
  CHECK(pot_key("pot.tadah", "WATOM").empty());
  const CliRun p = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                              "db.tadah"});
  INFO("predict: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(count_lines_with(reported(p), "WATOM") == 0u);
}

/* Pins: `tadah predict` of a D2_EAM + DM_EAM potential whose WATOM is 2.5
 * (a potential trained with WATOM 1, its WATOM line edited) exits 0 with
 * one notice, "WARNING: Key WATOM (2.5) is ignored: no descriptor of the
 * potential reads it (D2_EAM and DM_EAM ...); the potential works unchanged
 * without it", and predicts the energies of the WATOM 1 potential, digit
 * for digit; the WATOM 1 potential gives no notice of WATOM.
 * Before the fix: no notice (the same energies). */
TEST_CASE("Subcommand: predict of a D2_EAM and DM_EAM potential with a "
          "WATOM other than 1 gives one notice",
          "[TadahCLI][exit-status][predict][inert]") {
  ScratchCwd cwd("predict_inert_watom");
  write_eam_training("1");
  {
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot1.tadah"});
    INFO("train: status " << t.status << "\n" << reported(t));
    REQUIRE(t.status == 0);
  }
  {
    std::istringstream in(slurp("pot1.tadah"));
    std::ofstream out("pot25.tadah");
    for (std::string l; std::getline(in, l);) {
      std::istringstream ls(l);
      std::string key;
      ls >> key;
      out << (key == "WATOM" ? std::string("WATOM 2.5") : l) << "\n";
    }
  }
  const CliRun one = run_tadah({"tadah", "predict", "-p", "pot1.tadah", "-d",
                                "db.tadah", "-o", "e1.pred"});
  INFO("WATOM 1: status " << one.status << "\n" << reported(one));
  CHECK(one.status == 0);
  CHECK(count_lines_with(reported(one), "WATOM") == 0u);
  const CliRun two = run_tadah({"tadah", "predict", "-p", "pot25.tadah",
                                "-d", "db.tadah", "-o", "e25.pred"});
  const std::string rep = reported(two);
  INFO("WATOM 2.5: status " << two.status << "\n" << rep);
  CHECK(two.status == 0);
  CHECK(count_lines_with(rep, "Key WATOM (2.5) is ignored") == 1u);
  CHECK(contains(rep, "WARNING: Key WATOM (2.5) is ignored: no descriptor of "
                      "the potential reads it (D2_EAM and DM_EAM"));
  CHECK(contains(rep, "the potential works unchanged without it"));
  REQUIRE(std::filesystem::exists("e1.pred"));
  CHECK(slurp("e25.pred") == slurp("e1.pred"));
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: `tadah train --dry-run` and the run of a nested fit (the
 * configuration the writer writes of write_ta_dimer_training's config.train
 * with MBLOCK 64 appended and a target file of CGRID2B (1), nested.train)
 * refuse, with status 1, its line that changes nothing a fit gives:
 * MBLOCK 64 on line 13 of nested.train ("tadah train: the configuration
 * has a line that changes nothing a fit gives, and a fit refuses it:
 * MBLOCK 64 (line 13 of nested.train)"; `tadah hpo` named itself in it);
 * the run writes no pot_nfp.tadah.
 * Before the fix: --check exited 0 and the run trained every evaluation,
 * MBLOCK giving a WARNING. */
TEST_CASE("Subcommand: hpo refuses a line that changes nothing a fit gives, "
          "by --check and the run",
          "[TadahCLI][exit-status][solvers][inert]") {
  ScratchCwd cwd("nfp_inert");
  write_ta_dimer_training();
  {
    std::ofstream os("nested.train");
    os << "ATOM Ta\n"
          "WATOM 73\n"
          "INIT2B true\n"
          "INITMB false\n"
          "TYPE2B D2_BP 4 4 Ta Ta\n"
          "CGRID2B 2.5 3.0 3.5 4.0\n"
          "SGRID2B 0.5 0.5 0.5 0.5\n"
          "RCTYPE2B Cut_PT\n"
          "RCUT2B 4.5\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "MBLOCK 64\n"  // line 13
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO SVD\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        FIT   CGRID2B (1) 2.3 2.7\n"
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 2\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  for (const bool check : {true, false}) {
    INFO((check ? "--dry-run" : "the run"));
    std::vector<std::string> args = {"tadah", "train", "-c", "nested.train"};
    if (check) args.push_back("--dry-run");
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO("status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah train: the configuration has a line that "
                        "changes nothing a fit gives, and a fit refuses it: "
                        "MBLOCK 64 (line 13 of nested.train)"));
    CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
  }
}

/* Pins: `tadah train --dry-run` and the run of a nested fit (the
 * configuration the writer writes of write_eam_training's config, WATOM 1,
 * and a target file of OPTIM WATOM (1) 0.5 2.0, nested.train) refuse,
 * with status 1, its STAGE2 line `FIT WATOM (1) 0.5 2.0` (line 33 of
 * nested.train) for a D2_EAM + DM_EAM model whose descriptors read no
 * WATOM: "Key FIT on line 33 of nested.train is not accepted here: no
 * descriptor of the architecture reads WATOM ..."; and so is the line `FIT
 * RCUT2B (1) 4.0 5.0` there, the cutoff of D2_EAM being that of its setfl
 * file: "Key FIT on line 33 of nested.train is not accepted here: RCUT2B
 * (1): D2_EAM takes the cutoff ... (SETFL) and refuses another value, so
 * every candidate but the value of the configuration would fail"; a dry
 * run does not pass ("passed the checks before a run"); the run evaluates
 * nothing and writes no pot_nfp.tadah.
 * Before the wording of tadah train: both named OPTIM lines ("line 41 of
 * nested.train: OPTIM WATOM is not a valid search target: no descriptor of
 * the training configuration reads WATOM ..."), which the block refuses.
 * Before the fix: --check exited 0 ("passed the startup checks") and the run
 * exited 0 with best_pot.tadah, every evaluation but the start scoring
 * FAILSCORE (its fit refused the candidate's WATOM, which no descriptor
 * reads). Then the refusal began "OPTIM WATOM (line 8 of the target file)
 * is not ...", without the file: the check fails on it. */
TEST_CASE("Subcommand: hpo refuses OPTIM WATOM when no descriptor reads "
          "WATOM, by --check and the run",
          "[TadahCLI][exit-status][solvers][inert]") {
  ScratchCwd cwd("nfp_optim_watom");
  write_eam_training("1");
  /* The validation data: a copy of the training data under a name of its
   * own, as a nest reads each file in one role. */
  std::filesystem::copy_file("db.tadah", "val.tadah");
  {
    std::ofstream os("nested.train");
    os << "ATOM Ta\n"
          "WATOM 1\n"
          "CONFIG eam_model.tadah\n"
          "BIAS false\n"
          "NORM false\n"
          "MODEL M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    STRATEGY NFP\n"
          "    VERBOSE 0\n"
          "    DATA\n"
          "        ID train\n"
          "        DBFILE db.tadah\n"
          "    ENDDATA\n"
          "    DATA\n"
          "        ID val\n"
          "        DBFILE val.tadah\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        TRAINING train\n"
          "        OBJECTIVE\n"
          "            FORCE false\n"
          "            STRESS false\n"
          "            LAMBDA 1e-3\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB TADAH\n"
          "            ALGO SVD\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE1\n"
          "    STAGE2\n"
          "        VALIDATION val\n"
          "        FIT   WATOM (1) 0.5 2.0\n"  // line 33, or the line of RCUT2B
          "        OBJECTIVE\n"
          "            LOSS L2\n"
          "            PC_ERMSE 0 1\n"
          "        ENDOBJECTIVE\n"
          "        SOLVER\n"
          "            LIB NLOPT\n"
          "            ALGO LN_SBPLX\n"
          "            MAXEVAL 3\n"
          "        ENDSOLVER\n"
          "    ENDSTAGE2\n"
          "ENDFITMODE\n";
  }
  const auto refused = [](const std::string& head, const std::string& tail) {
    for (const bool check : {true, false}) {
      INFO((check ? "--dry-run" : "the run"));
      std::vector<std::string> args = {"tadah", "train", "-c",
                                       "nested.train"};
      if (check) args.push_back("--dry-run");
      const CliRun r = run_tadah(args);
      const std::string rep = reported(r);
      INFO("status " << r.status << "\n" << rep);
      CHECK(r.status == 1);
      CHECK(contains(rep, head));
      CHECK(contains(rep, tail));
      CHECK_FALSE(contains(rep, "OPTIM"));
      CHECK_FALSE(contains(rep, "passed the checks before a run"));
      CHECK_FALSE(std::filesystem::exists("pot_nfp.tadah"));
    }
  };
  refused("Key FIT on line 33 of nested.train is not accepted here: no "
          "descriptor of the architecture reads WATOM (D2_EAM, DM_EAM, "
          "D2_Dummy and DM_Dummy read none), and a fit refuses a WATOM other "
          "than 1 that no descriptor reads, so every candidate other than 1 "
          "would fail its evaluation",
          "Key FIT on line 33");
  {
    std::ifstream in("nested.train");
    std::stringstream text;
    text << in.rdbuf();
    std::string s = text.str();
    const std::string from = "FIT   WATOM (1) 0.5 2.0";
    REQUIRE(s.find(from) != std::string::npos);
    s.replace(s.find(from), from.size(), "FIT   RCUT2B (1) 4.0 5.0");
    std::ofstream("nested.train") << s;
  }
  refused("Key FIT on line 33 of nested.train is not accepted here: RCUT2B "
          "(1): D2_EAM takes the cutoff ",
          "(SETFL) and refuses another value, so every candidate but the "
          "value of the configuration would fail");
}
#endif  // TADAH_ENABLE_SOLVERS

/* Pins: the INFO lines (-v 2) of tadah data merge, split, sample, dedup,
 * balance and write, of tadah train, tadah predict, tadah expand and tadah
 * analysis cutoff name no class of the code that runs them (no line has
 * "Engine"); tadah data sample says where it writes ("tadah data sample: 2
 * of 3 structures written to s.tadah"), tadah data dedup what it keeps
 * ("tadah data dedup: 3 structures read, 0 duplicates removed, 3 structures
 * written to d.tadah"; both lines are printed at VERBOSE 1 too, without
 * "INFO: "), tadah data balance what it does ("tadah data balance:
 * shifting the energies, E -= sum_Z N_Z eshift[Z]"); an error of tadah
 * data merge and of tadah data convert reaches the program (exit 1,
 * "DBFILE does not exist: nosuch.tadah", the DFT file that does not open)
 * as every other command's does.
 * Before the fix: "Validating DataMergeEngine...", "DataMergeEngine
 * started...", "DataSampleEngine finished. Sampled data written to:
 * s.tadah", "DataDedupEngine finished. 3 structures in 1 files.",
 * "DataBalanceEngine: Applying ESHIFT (E -= sum_Z N_Z * eshift[Z])...",
 * "AnalysisCutoffEngine finished.", and the two errors printed by the
 * command itself as "DataMergeEngine error: ..." and "DataConvertEngine
 * error: ...". Before the lines of sample and dedup were printed at VERBOSE
 * 1: "INFO: tadah data sample: the sampled structures are written to
 * s.tadah" and "INFO: tadah data dedup: 3 structures in 1 file". */
TEST_CASE("Subcommand: the log lines and errors of a command name the "
          "command, not the code that runs it",
          "[TadahCLI][data][messages]") {
  ScratchCwd cwd("engine_lines");
  std::ofstream("db.tadah") << retrain_dataset();
  write_plain_fit("train.cfg", pair_plain_fit("db.tadah"));
  std::ofstream("noeam.cfg") << "SCAN 0.75 1.1\n";
  const std::vector<std::vector<std::string>> runs = {
      {"tadah", "data", "merge", "-d", "db.tadah", "-o", "m.tadah", "-v", "2"},
      {"tadah", "data", "split", "-d", "db.tadah", "-o", "p1.tadah",
       "p2.tadah", "--even", "-v", "2"},
      {"tadah", "data", "sample", "-d", "db.tadah", "-o", "s.tadah",
       "--uniform", "2", "-v", "2"},
      {"tadah", "data", "dedup", "-d", "db.tadah", "-o", "d.tadah",
       "--threshold", "1e-6", "-v", "2"},
      {"tadah", "data", "balance", "-d", "db.tadah", "--eshift", "-1", "-o",
       "b.tadah", "-v", "2"},
      {"tadah", "data", "write", "-d", "db.tadah", "-o", "w.cell", "-f",
       "castep", "-i", "1", "-v", "2"},
      {"tadah", "train", "-c", "train.cfg", "-o", "pot.tadah", "-v", "2"},
      {"tadah", "predict", "-p", "pot.tadah", "-d", "db.tadah", "-v", "2"},
      {"tadah", "analysis", "cutoff", "-o", "c.txt", "-r", "0", "3.14", "10",
       "--type", "Cut_PT", "-v", "2"}};
  std::string all;
  for (const auto& args : runs) {
    const CliRun r = run_tadah(args);
    INFO(args[1] << " " << args[2] << ": status " << r.status << "\n"
                 << reported(r));
    CHECK(r.status == 0);
    CHECK_FALSE(contains(reported(r), "Engine"));
    all += reported(r);
  }
  CHECK(contains(all, "tadah data sample: 2 of 3 structures written to "
                      "s.tadah\n"));
  CHECK(contains(all, "tadah data dedup: 3 structures read, 0 duplicates "
                      "removed, 3 structures written to d.tadah\n"));
  CHECK(contains(all, "INFO: tadah data balance: shifting the energies, E "
                      "-= sum_Z N_Z eshift[Z]\n"));
  const CliRun expand = run_tadah({"tadah", "expand", "-c", "noeam.cfg",
                                   "-v", "2"});
  INFO("expand: status " << expand.status << "\n" << reported(expand));
  CHECK(expand.status == 1);
  CHECK_FALSE(contains(reported(expand), "Engine"));
  const CliRun merge = run_tadah({"tadah", "data", "merge", "-d",
                                  "nosuch.tadah", "-o", "y.tadah"});
  INFO("merge: status " << merge.status << "\n" << reported(merge));
  CHECK(merge.status == 1);
  CHECK(contains(merge.what, "DBFILE does not exist: nosuch.tadah"));
  CHECK_FALSE(contains(reported(merge), "Engine"));
  const CliRun convert = run_tadah({"tadah", "data", "convert", "--dft-file",
                                    "nosuch.OUTCAR", "-o", "x.tadah"});
  INFO("convert: status " << convert.status << "\n" << reported(convert));
  CHECK(convert.status == 1);
  CHECK(contains(convert.what, "cannot open 'nosuch.OUTCAR'"));
  CHECK_FALSE(contains(reported(convert), "Engine"));
}

/* Pins: tadah data write refuses a format it does not write before reading
 * anything, naming the formats it writes: -f cell (the CASTEP cell file's
 * extension) exits 1 with "tadah data write: --format cell is not a format
 * it writes: castep, lammps or vasp", naming the option (FORMAT is given
 * with -f or --format only), and no file is written; -f castep writes
 * w.cell.
 * Before the fix: StructureWriterSelector::get_writer printed "Unknown
 * type! Returning nullptr." and the run dereferenced the null writer: a
 * segmentation fault (also in Tadah! 1.5.0, whose help gave "-f cell" as
 * the example). Before the fix that names the option: "tadah data write:
 * FORMAT cell is not a format it writes: ...". */
TEST_CASE("Subcommand: data write refuses a format it does not write",
          "[TadahCLI][data][write]") {
  ScratchCwd cwd("write_format");
  std::ofstream("db.tadah") << retrain_dataset();
  const CliRun r = run_tadah({"tadah", "data", "write", "-d", "db.tadah",
                              "-o", "w.cell", "-f", "cell", "-i", "1"});
  INFO("cell: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 1);
  CHECK(r.what == "tadah data write: --format cell is not a format it "
                  "writes: castep, lammps or vasp");
  CHECK_FALSE(std::filesystem::exists("w.cell"));
  const CliRun c = run_tadah({"tadah", "data", "write", "-d", "db.tadah",
                              "-o", "w.cell", "-f", "castep", "-i", "1"});
  INFO("castep: status " << c.status << "\n" << reported(c));
  CHECK(c.status == 0);
  CHECK(std::filesystem::exists("w.cell"));
}

/* Pins: `tadah predict -d db.tadah -s POSCAR_ta` with a filter filters the
 * -s structure (a Ta dimer of a POSCAR, which holds no energy and no
 * forces) beside those of -d (K1 and H1, E/N -0.5 eV, forces 0.1 and
 * 5.0 eV/A). With --ffilter 1.0 (H1 dropped) energy.pred has the rows of
 * K1 and the dimer, the dimer's after the two blank lines that separate
 * one dataset from the next; with --efilter -1.0 -0.1 the rows of K1, H1
 * and the dimer, whose missing energy the filter does not read, and -v 2
 * names no structure left out.
 * Before the fix: the filters walked the datasets of -d only and dropped
 * every -s structure without a message (energy.pred had 1 row with
 * --ffilter); then --efilter took the missing energy for 0 and dropped the
 * dimer. */
TEST_CASE("Subcommand: predict -d -s with a filter filters the -s structures "
          "too",
          "[TadahCLI][predict]") {
  ScratchCwd cwd("predict_filter_structure");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("db.tadah") << weighted_entry("K1", "1 1 1", "2.60 0.40 0.30", "0.1", "0")
                            << weighted_entry("H1", "1 1 1", "3.10 0.20 0.50", "5.0", "0");
  std::ofstream("POSCAR_ta") << "Ta dimer\n1.0\n5 0 0\n0 5 0\n0 0 5\nTa\n2\n"
                                "Cartesian\n0 0 0\n2.70 0.30 0.20\n";
  {
    const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "db.tadah",
                                "-s", "POSCAR_ta", "--ffilter", "1.0", "-v", "2"});
    const std::string rep = reported(r);
    INFO("--ffilter: status " << r.status << "\n" << rep);
    REQUIRE(r.status == 0);
    CHECK(contains(rep, "dropped 0 by energy, 1 by force"));
    const std::string pred = slurp("energy.pred");
    INFO("energy.pred:\n" << pred);
    CHECK(predicted_values("energy.pred").size() == 2u);
    CHECK(contains(pred, "\n\n\n"));
  }
  {
    const CliRun r = run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "db.tadah",
                                "-s", "POSCAR_ta", "--efilter", "-1.0", "-0.1", "-v", "2"});
    const std::string rep = reported(r);
    INFO("--efilter: status " << r.status << "\n" << rep);
    REQUIRE(r.status == 0);
    CHECK_FALSE(contains(rep, "Outlier filter"));
    CHECK(predicted_values("energy.pred").size() == 3u);
  }
}

/* Pins: `tadah predict -s` predicts a structure of a file that holds no
 * energy (a POSCAR, a CIF and a CASTEP .cell file, a Ta dimer each)
 * whatever the window of --efilter: with -1.0 -0.1, which does not hold 0,
 * energy.pred is that of the run without the filter. Beside -d the three
 * rows stay too, and of the dataset K1 (E/N -0.5 eV) stays and LOW
 * (-4.5 eV) is left out, the one structure that -v 2 counts.
 * Before the fix: the filter read the missing energy as 0 and left the
 * three out: energy.pred had its heading alone, or the row of K1. */
TEST_CASE("Subcommand: predict --efilter keeps the -s structures whose files "
          "hold no energy",
          "[TadahCLI][predict]") {
  ScratchCwd cwd("predict_efilter_no_energy");
  std::ofstream("pot.tadah") << kPairPotential;
  std::string low = weighted_entry("LOW", "1 1 1", "3.10 0.20 0.50", "0.1", "0");
  const std::size_t energy = low.find("\n-1.0\n");
  REQUIRE(energy != std::string::npos);
  low.replace(energy, 6, "\n-9.0\n");
  std::ofstream("db.tadah") << weighted_entry("K1", "1 1 1", "2.60 0.40 0.30", "0.1", "0")
                            << low;
  std::ofstream("POSCAR_ta") << "Ta dimer\n1.0\n5 0 0\n0 5 0\n0 0 5\nTa\n2\n"
                                "Cartesian\n0 0 0\n2.70 0.30 0.20\n";
  std::ofstream("ta.cif")
      << "data_Ta_P1\n"
         "_cell_length_a 5.0\n_cell_length_b 5.0\n_cell_length_c 5.0\n"
         "_cell_angle_alpha 90\n_cell_angle_beta 90\n_cell_angle_gamma 90\n"
         "_symmetry_space_group_name_H-M 'P 1'\n"
         "loop_\n_symmetry_equiv_pos_as_xyz\n'x,y,z'\n"
         "loop_\n_atom_site_label\n_atom_site_type_symbol\n"
         "_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n"
         "Ta1 Ta 0.0 0.0 0.0\nTa2 Ta 0.56 0.06 0.04\n";
  std::ofstream("ta.cell") << "%BLOCK LATTICE_CART\n5 0 0\n0 5 0\n0 0 5\n"
                              "%ENDBLOCK LATTICE_CART\n\n"
                              "%BLOCK POSITIONS_FRAC\nTa 0 0 0\n"
                              "Ta 0.58 0.06 0.04\n%ENDBLOCK POSITIONS_FRAC\n";
  const auto predict = [](bool with_db, bool with_filter) {
    std::vector<std::string> args = {"tadah", "predict", "-p", "pot.tadah"};
    if (with_db) args.insert(args.end(), {"-d", "db.tadah"});
    args.insert(args.end(), {"-s", "POSCAR_ta", "ta.cif", "ta.cell", "-v", "2"});
    if (with_filter) args.insert(args.end(), {"--efilter", "-1.0", "-0.1"});
    const CliRun r = run_tadah(args);
    INFO("status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    return reported(r);
  };
  {
    INFO("-s alone");
    predict(false, false);
    const std::string all = slurp("energy.pred");
    REQUIRE(predicted_values("energy.pred").size() == 3u);
    std::filesystem::remove("energy.pred");
    const std::string rep = predict(false, true);
    CHECK_FALSE(contains(rep, "Outlier filter"));
    CHECK(slurp("energy.pred") == all);
  }
  {
    INFO("-d and -s");
    predict(true, false);
    std::vector<double> kept = predicted_values("energy.pred");
    REQUIRE(kept.size() == 5u);
    kept.erase(kept.begin() + 1);  // LOW
    std::filesystem::remove("energy.pred");
    const std::string rep = predict(true, true);
    CHECK(contains(rep, "dropped 1 by energy, 0 by force"));
    CHECK(predicted_values("energy.pred") == kept);
  }
}

/* Pins: tadah data convert writes the priorities 1 1 1 before the energy of
 * each structure of a VASP OUTCAR (3 structures) and of a CASTEP .castep
 * file (4), so a fit and the filters read their energies. */
TEST_CASE("Subcommand: data convert writes the priorities 1 1 1",
          "[TadahCLI][data]") {
  ScratchCwd cwd("convert_priorities");
  const std::string data = TADAH_MLIP_TESTS_DATA_DIR;
  const std::vector<std::pair<std::string, std::size_t>> files = {
      {data + "/valid_outcars/OUTCAR_1", 3},
      {data + "/valid_castep_castep/md_stress.castep", 4}};
  for (const auto& [file, structures] : files) {
    const CliRun r = run_tadah({"tadah", "data", "convert", "--dft-file", file,
                                "-o", "c.tadah"});
    INFO(file << ": status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    std::istringstream in(slurp("c.tadah"));
    std::vector<std::string> priorities;
    std::size_t in_structure = 0;
    for (std::string line; std::getline(in, line);) {
      if (line.find_first_not_of(" \t\r") == std::string::npos)
        in_structure = 0;
      else if (++in_structure == 2)
        priorities.push_back(line);
    }
    CHECK(priorities == std::vector<std::string>(structures, "1 1 1"));
  }
}

/* Pins: the logo that `tadah -h` prints is drawn as written: the third line has
 * the single backslash of the "h" in "Tadah".
 * Before the fix: that line printed two backslashes. */
TEST_CASE("Subcommand: the logo of tadah -h has no doubled backslash",
          "[TadahCLI][exit-status][logo]") {
  ScratchCwd cwd("logo_backslash");
  const CliRun r = run_tadah({"tadah", "-h"});
  INFO("tadah -h: status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(contains(r.out, "| | / _` | / _` | / _` || '_ \\ | |"));
  CHECK_FALSE(contains(r.out, "\\\\"));
}

namespace {

/* A dataset entry of `atoms` N atoms in a 40 A cubic cell: N2 molecules
 * (bond 1.1014 A, along z) `sep` A apart along x; an odd number ends with
 * a single atom. Zero forces and stress. */
std::string n2_entry(const std::string& label, int atoms, double sep,
                     double energy) {
  std::ostringstream s;
  s << label << "\n1 1 1\n" << energy
    << "\n40 0 0\n0 40 0\n0 0 40\n0 0 0\n0 0 0\n0 0 0\n";
  for (int a = 0; a < atoms; ++a)
    s << "N " << 10.0 + sep * (a / 2) << " 10 "
      << (a % 2 ? 10.5507 : 9.4493) << " 0 0 0\n";
  return s.str() + "\n";
}

/* The refusal of a structure of `n` atoms, named `where`. */
std::string dimer_refusal(const std::string& where, int n) {
  return where + " has " + std::to_string(n) + " atoms, which a DIMER "
         "potential does not describe. Outside LAMMPS it describes two "
         "diatomic molecules, four atoms: atoms 1 and 2, then atoms 3 and 4. "
         "In LAMMPS, pair_style tadah evaluates systems of more molecules.";
}

}  // namespace

/* Pins: a DIMER potential describes two diatomic molecules, four atoms.
 * `tadah predict` with the published Tadah!N2 and `tadah train` with a
 * DIMER configuration exit 1 on a dataset with a structure of two, three,
 * six or eight atoms, with a message that names the structure (its number
 * in the dataset and its label), the number of its atoms and what a DIMER
 * potential describes, and write no prediction and no potential. A dataset
 * of four-atom structures is predicted and trained on as before.
 * Before the fix: both read the first four atoms of every structure.
 * `tadah predict` gave three or four molecules the energy of the first
 * two, divided by the number of atoms, with exit status 0 and no message,
 * and ended in a segmentation fault on a structure of two or three atoms;
 * `tadah train` fitted the first four atoms to the energy of them all. */
TEST_CASE("Subcommand: predict and train with a DIMER potential refuse a "
          "structure that does not hold four atoms",
          "[TadahCLI][exit-status][predict][train][dimer]") {
  ScratchCwd cwd("dimer_four_atoms");
  std::filesystem::copy_file(std::string(TADAH_PUBLISHED_MLIPS_DIR) +
                                 "/tadah.n2", "tadah.n2");
  // The configuration that the writer writes of the N2 keys with DBFILE
  // db.tadah (FORCE false, STRESS false, LAMBDA 0, OALGO 1).
  const std::string keys =
      "ATOM N\nBIAS false\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_Blip5 2 2 * *\nCGRID2B 2.0 3.5\nSGRID2B 0.8 0.5\n"
      "RCTYPE2B Cut_PT\nRCUT2B 8.0\nDIMER true 1.1014 false\n"
      "NORM false\nMODEL M_BLR BF_Linear\n" +
      plain_fit_block("", "db.tadah", "0");
  const std::string pairs = n2_entry("pair a", 4, 3.5, -0.0074) +
                            n2_entry("pair b", 4, 4.0, -0.0062) +
                            n2_entry("pair c", 4, 4.5, -0.0050);

  for (const int atoms : {2, 3, 6, 8}) {
    INFO(atoms << " atoms");
    const std::string label = std::to_string(atoms) + " atoms";
    const std::string msg =
        dimer_refusal("structure 3 ('" + label + "')", atoms);
    std::ofstream("db.tadah") << n2_entry("pair a", 4, 3.5, -0.0074)
                              << n2_entry("pair b", 4, 4.0, -0.0062)
                              << n2_entry(label, atoms, 4.0, -0.0050)
                              << n2_entry("pair c", 4, 4.5, -0.0050);
    std::filesystem::remove("out.pred");
    const CliRun p = run_tadah({"tadah", "predict", "-p", "tadah.n2", "-d",
                                "db.tadah", "-o", "out.pred"});
    const std::string prep = reported(p);
    INFO("predict: status " << p.status << "\n" << prep);
    CHECK(p.status == 1);
    CHECK(contains(prep, msg));
    CHECK_FALSE(std::filesystem::exists("out.pred"));

    write_plain_fit("config", keys);
    std::filesystem::remove("pot.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string trep = reported(t);
    INFO("train: status " << t.status << "\n" << trep);
    CHECK(t.status == 1);
    CHECK(contains(trep, msg));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }

  std::ofstream("db.tadah") << pairs;
  const CliRun p = run_tadah({"tadah", "predict", "-p", "tadah.n2", "-d",
                              "db.tadah", "-o", "out.pred"});
  INFO("predict, four atoms: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(predicted_values("out.pred").size() == 3u);
  write_plain_fit("config", keys);
  const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("train, four atoms: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  CHECK(std::filesystem::exists("pot.tadah"));
}

namespace {

/* A dataset entry of two N2 molecules along z in a cubic cell of edge
 * `cell`: molecule 1 (bond 1.1014 A) centred at (10, 10, 10), molecule 2
 * (bond `bond2`) `sep` A further along x. Zero forces and stress. */
std::string n2_pair_entry(const std::string& label, double cell, double sep,
                          double bond2, double energy) {
  std::ostringstream s;
  s << std::setprecision(17) << label << "\n1 1 1\n" << energy << "\n"
    << cell << " 0 0\n0 " << cell << " 0\n0 0 " << cell
    << "\n0 0 0\n0 0 0\n0 0 0\n"
    << "N 10 10 9.4493 0 0 0\nN 10 10 10.5507 0 0 0\n"
    << "N " << 10.0 + sep << " 10 " << 10.0 - 0.5 * bond2 << " 0 0 0\n"
    << "N " << 10.0 + sep << " 10 " << 10.0 + 0.5 * bond2 << " 0 0 0\n";
  return s.str() + "\n";
}

}  // namespace

/* Pins: a DIMER potential describes two molecules at its bond length,
 * without periodic images. `tadah predict` with the published Tadah!N2
 * and `tadah train` with a DIMER configuration exit 1 on a dataset with a
 * molecule whose bond is more than 0.1 A from the bond length, and on one
 * whose cell brings a periodic image within the cutoff less the bond
 * length (12 - 1.1014 A for Tadah!N2, 8 - 1.1014 A for the configuration),
 * also with the molecules stored farther apart than that, with a message
 * that names the structure, the atoms or the molecules, the distance and
 * the remedy, and write no prediction and no potential.
 * Before the fix: both evaluated the four atoms as two molecules whatever
 * their bonds, and as an isolated pair whatever the cell, with exit status
 * 0 and no message: `tadah predict` gave two molecules in a 10 A cell the
 * energy of the isolated pair. */
TEST_CASE("Subcommand: predict and train with a DIMER potential refuse a "
          "molecule off the bond length and a periodic image within the "
          "cutoff", "[TadahCLI][exit-status][predict][train][dimer]") {
  ScratchCwd cwd("dimer_bond_images");
  std::filesystem::copy_file(std::string(TADAH_PUBLISHED_MLIPS_DIR) +
                                 "/tadah.n2", "tadah.n2");
  // The configuration that the writer writes of the N2 keys with DBFILE
  // db.tadah (FORCE false, STRESS false, LAMBDA 0, OALGO 1).
  const std::string keys =
      "ATOM N\nBIAS false\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_Blip5 2 2 * *\nCGRID2B 2.0 3.5\nSGRID2B 0.8 0.5\n"
      "RCTYPE2B Cut_PT\nRCUT2B 8.0\nDIMER true 1.1014 false\n"
      "NORM false\nMODEL M_BLR BF_Linear\n" +
      plain_fit_block("", "db.tadah", "0");
  const std::string bond_msg =
      "In structure 2 ('long bond'), atoms 3 and 4 are 1.3014 A apart: a "
      "DIMER potential describes molecules whose bond is within 0.1 A of "
      "its bond length, 1.1014 A. Outside LAMMPS it describes two such "
      "molecules, four atoms: atoms 1 and 2, then atoms 3 and 4.";
  // The message gives the remedy: a cell wider than twice the centre
  // cutoff in every direction.
  const auto image_msg = [](const std::string& rc, const std::string& cell) {
    return "In structure 2 ('small cell'), the centre of molecule 1 (atoms 1 "
           "and 2) is 6 A from that of a periodic image of molecule 2 (atoms "
           "3 and 4), within the cutoff less the bond length, " + rc +
           " A. Outside LAMMPS a DIMER potential describes one pair of "
           "molecules, with no periodic image within that distance: a cell "
           "more than twice that distance wide in every direction, " + cell +
           " A, has none. In LAMMPS, pair_style tadah evaluates periodic "
           "systems of molecules.";
  };
  // Molecule 2 stored beyond the cutoff with an image within it: no cell
  // helps, so the message asks for the interacting pair as stored.
  const auto far_msg = [](const std::string& rc) {
    return "In structure 2 ('far image'), the centre of molecule 1 (atoms 1 "
           "and 2) is 4 A from that of a periodic image of molecule 2 (atoms "
           "3 and 4), within the cutoff less the bond length, " + rc +
           " A, while the two molecules as stored are 36 A apart. Outside "
           "LAMMPS a DIMER potential describes one pair of molecules as "
           "stored, with no periodic image within that distance: the two "
           "molecules are to be stored as the pair that interacts, at their "
           "nearest images. In LAMMPS, pair_style tadah evaluates periodic "
           "systems of molecules.";
  };
  struct Case {
    std::string entry, predict_msg, train_msg;
  };
  const std::vector<Case> cases = {
      {n2_pair_entry("long bond", 40.0, 4.0, 1.3014, -0.0062), bond_msg,
       bond_msg},
      // Molecule 2 is 4 A from molecule 1, and its image 6 A on the other
      // side.
      {n2_pair_entry("small cell", 10.0, 4.0, 1.1014, -0.0062),
       image_msg("10.8986", "21.7972"), image_msg("6.8986", "13.7972")},
      // Molecule 2 stored 36 A from molecule 1 in a 40 A cell, its image
      // 4 A away.
      {n2_pair_entry("far image", 40.0, 36.0, 1.1014, -0.0062),
       far_msg("10.8986"), far_msg("6.8986")}};
  for (const Case& c : cases) {
    INFO(c.predict_msg);
    std::ofstream("db.tadah") << n2_pair_entry("pair a", 40.0, 3.5, 1.1014,
                                               -0.0074)
                              << c.entry
                              << n2_pair_entry("pair c", 40.0, 4.5, 1.1014,
                                               -0.0050);
    std::filesystem::remove("out.pred");
    const CliRun p = run_tadah({"tadah", "predict", "-p", "tadah.n2", "-d",
                                "db.tadah", "-o", "out.pred"});
    const std::string prep = reported(p);
    INFO("predict: status " << p.status << "\n" << prep);
    CHECK(p.status == 1);
    CHECK(contains(prep, c.predict_msg));
    CHECK_FALSE(std::filesystem::exists("out.pred"));

    write_plain_fit("config", keys);
    std::filesystem::remove("pot.tadah");
    const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                                "pot.tadah"});
    const std::string trep = reported(t);
    INFO("train: status " << t.status << "\n" << trep);
    CHECK(t.status == 1);
    CHECK(contains(trep, c.train_msg));
    CHECK_FALSE(std::filesystem::exists("pot.tadah"));
  }

  // The same molecules within 0.1 A of the bond length, and in a cell
  // whose images are beyond the cutoff less the bond length (24 - 4 = 20 A
  // from molecule 1), are predicted and trained on.
  std::ofstream("db.tadah")
      << n2_pair_entry("pair a", 40.0, 3.5, 1.1014, -0.0074)
      << n2_pair_entry("near bond", 40.0, 4.0, 1.1914, -0.0062)
      << n2_pair_entry("cell 24", 24.0, 4.0, 1.1014, -0.0062);
  const CliRun p = run_tadah({"tadah", "predict", "-p", "tadah.n2", "-d",
                              "db.tadah", "-o", "out.pred"});
  INFO("predict, accepted: status " << p.status << "\n" << reported(p));
  CHECK(p.status == 0);
  CHECK(predicted_values("out.pred").size() == 3u);
  write_plain_fit("config", keys);
  const CliRun t = run_tadah({"tadah", "train", "-c", "config", "-o",
                              "pot.tadah"});
  INFO("train, accepted: status " << t.status << "\n" << reported(t));
  CHECK(t.status == 0);
  CHECK(std::filesystem::exists("pot.tadah"));
}

/* ---- the [command_defects] cases ---------------------------------------
 *
 * Defects of commands found by running the examples and statements of
 * their help: each case runs the command as a user types it. */

namespace {

/* Two Ta atoms 2.5 A apart along x in a 5 A cubic cell, P 1. */
const char* const kTaPairP1Cif =
    "data_Ta2_P1\n"
    "_cell_length_a 5.0\n_cell_length_b 5.0\n_cell_length_c 5.0\n"
    "_cell_angle_alpha 90\n_cell_angle_beta 90\n_cell_angle_gamma 90\n"
    "_symmetry_space_group_name_H-M 'P 1'\n"
    "loop_\n_symmetry_equiv_pos_as_xyz\n'x,y,z'\n"
    "loop_\n_atom_site_label\n_atom_site_type_symbol\n"
    "_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n"
    "Ta1 Ta 0.0 0.0 0.0\nTa2 Ta 0.5 0.0 0.0\n";

/* The lines of `text` that end with `# E <n>` (the descriptor rows of the
 * atoms written by `tadah analysis descriptor`), without that tail. */
std::vector<std::string> descriptor_rows(const std::string& text) {
  std::vector<std::string> rows;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    const auto at = line.find("# E ");
    if (at != std::string::npos) rows.push_back(line.substr(0, at));
  }
  return rows;
}

}  // namespace

/* Pins: `tadah analysis descriptor -s ta2.cif -p pot.tadah -o s.txt` exits
 * 0 and writes the descriptors of the structure's two atoms, the same rows
 * as `-d` of a dataset holding that structure gives (two Ta atoms 2.5 A
 * apart in a 5 A cell, the D2_BP potential of the [weight0] cases); it
 * writes no "# Dataset:" line, as -s names no dataset.
 * Before the fix: validate() asked for the size of DBFILE, which -s does
 * not set: "Key not found ...: DBFILE", status 1, no file. */
TEST_CASE("Subcommand: analysis descriptor -s writes the descriptors of the "
          "structures of a structure file",
          "[TadahCLI][exit-status][descriptor][command_defects]") {
  ScratchCwd cwd("descriptor_structure");
  std::ofstream("pot.tadah") << kPairPotential;
  std::ofstream("ta2.cif") << kTaPairP1Cif;
  std::ofstream("db.tadah") << dataset_entry("D", {"Ta 0 0 0", "Ta 2.5 0 0"});
  const CliRun s = run_tadah({"tadah", "analysis", "descriptor", "-s",
                              "ta2.cif", "-p", "pot.tadah", "-o", "s.txt"});
  INFO("-s: status " << s.status << "\n" << reported(s));
  REQUIRE(s.status == 0);
  const CliRun d = run_tadah({"tadah", "analysis", "descriptor", "-d",
                              "db.tadah", "-p", "pot.tadah", "-o", "d.txt"});
  INFO("-d: status " << d.status << "\n" << reported(d));
  REQUIRE(d.status == 0);
  const std::string out_s = slurp("s.txt");
  INFO("s.txt:\n" << out_s << "\nd.txt:\n" << slurp("d.txt"));
  const auto rows = descriptor_rows(out_s);
  CHECK(rows.size() == 2u);
  CHECK(rows == descriptor_rows(slurp("d.txt")));
  CHECK_FALSE(contains(out_s, "# Dataset:"));
}

/* Pins: `tadah data print -d db.tadah -s nacl_p1.cif` prints the summary of
 * the dataset ("# of structures : 2", element Na) and then the structure
 * of the CIF file (its Volume line, 120 A^3), and exits 0.
 * Before the fix: it printed the summary and returned, skipping the
 * structures of -s without a word (no Volume line). */
TEST_CASE("Subcommand: data print -d with -s prints the summary and the "
          "structures",
          "[TadahCLI][exit-status][data][command_defects]") {
  ScratchCwd cwd("print_dbfile_structure");
  write_numbered_dataset("db.tadah", 2);
  std::ofstream("nacl_p1.cif") << kNaClP1Cif;
  const CliRun r = run_tadah({"tadah", "data", "print", "-d", "db.tadah",
                              "-s", "nacl_p1.cif"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(contains(r.out, "# of structures : 2"));
  const auto volume = line_tokens(r.out, "Volume");
  REQUIRE(volume.size() >= 3);
  CHECK(std::strtod(volume[2].c_str(), nullptr) == Approx(120.0).margin(1e-6));
}

/* Pins: `tadah properties pairwise --eshift 2` moves the curve as it is
 * written by 2: every energy per atom, and with --bondenergy every energy
 * of the pair, is that of the run without --eshift plus 2 (1e-9); the
 * forces are unchanged. The D2_BP potential of the [weight0] cases, Ta Ta,
 * r = 2 to 5 A in 4 points.
 * Before the fix: 2 was added to the energy of the pair before it was
 * divided by the two atoms, so the curve per atom moved by 1. */
TEST_CASE("Subcommand: properties pairwise --eshift moves the curve by its "
          "value",
          "[TadahCLI][properties][command_defects]") {
  ScratchCwd cwd("pairwise_eshift");
  std::ofstream("pot.tadah") << kPairPotential;
  auto curve = [](const std::vector<std::string>& extra,
                  const std::string& out) {
    std::vector<std::string> args = {"tadah", "properties", "pairwise", "-p",
                                     "pot.tadah", "-r", "2.0", "5.0", "4",
                                     "--atompair", "Ta", "Ta", "-F", "-o",
                                     out};
    args.insert(args.end(), extra.begin(), extra.end());
    const CliRun r = run_tadah(args);
    INFO(out << ": status " << r.status << "\n" << reported(r));
    REQUIRE(r.status == 0);
    return pairwise_blocks(out)["Total potential"];
  };
  for (const bool bond : {false, true}) {
    INFO("--bondenergy " << bond);
    std::vector<std::string> mode;
    if (bond) mode.push_back("--bondenergy");
    std::vector<std::string> shifted = mode;
    shifted.insert(shifted.end(), {"--eshift", "2"});
    const auto plain = curve(mode, "plain.dat");
    const auto moved = curve(shifted, "moved.dat");
    REQUIRE(plain.size() == 4u);
    REQUIRE(moved.size() == 4u);
    for (std::size_t j = 0; j < 4; ++j) {
      INFO("r = " << plain[j][0]);
      REQUIRE(plain[j].size() == 3u);
      REQUIRE(moved[j].size() == 3u);
      CHECK(moved[j][1] - plain[j][1] == Approx(2.0).margin(1e-9));
      CHECK(moved[j][2] == Approx(plain[j][2]).margin(1e-12));
    }
  }
}

/* Pins: `tadah properties pairwise --eshift 1 2` and `--eshift 1 2 3` on a
 * potential with only two-body terms (the D2_BP potential of the [weight0]
 * cases) exit 1 before writing anything: "tadah properties pairwise takes
 * one ESHIFT value (--eshift) for pot.tadah, a potential with only two-body
 * or only many-body terms; 2 are given" (3 alike).
 * Before the fix: both exited 0, shifting by the first value and reading
 * the others nowhere. */
TEST_CASE("Subcommand: properties pairwise refuses more than one --eshift "
          "value for a potential of one term",
          "[TadahCLI][exit-status][properties][command_defects]") {
  ScratchCwd cwd("pairwise_eshift_count");
  std::ofstream("pot.tadah") << kPairPotential;
  for (const std::vector<std::string>& values :
       {std::vector<std::string>{"1", "2"},
        std::vector<std::string>{"1", "2", "3"}}) {
    std::vector<std::string> args = {"tadah", "properties", "pairwise", "-p",
                                     "pot.tadah", "-r", "2.0", "5.0", "4",
                                     "--atompair", "Ta", "Ta", "-o", "pw.dat",
                                     "--eshift"};
    args.insert(args.end(), values.begin(), values.end());
    const CliRun r = run_tadah(args);
    const std::string rep = reported(r);
    INFO(values.size() << " values: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(contains(rep, "tadah properties pairwise takes one ESHIFT value "
                        "(--eshift) for pot.tadah, a potential with only "
                        "two-body or only many-body terms; " +
                            std::to_string(values.size()) + " are given"));
    CHECK_FALSE(std::filesystem::exists("pw.dat"));
  }
}

/* Pins: `tadah analysis cutoff --type Cut_Nope` exits 1 with "tadah
 * analysis cutoff: no cutoff function is named Cut_Nope (--type); the
 * cutoff functions are ..." listing Cut_PT among them, and writes nothing;
 * no "std::exception" and no class name of the code.
 * Before the fix: the refusal was rethrown by value (`throw e;`), which
 * kept only std::exception: "ERROR: std::exception", after a log line with
 * the mangled name of the base class. */
TEST_CASE("Subcommand: analysis cutoff refuses an unknown function by its "
          "name",
          "[TadahCLI][exit-status][cutoff][command_defects]") {
  ScratchCwd cwd("cutoff_unknown");
  const CliRun r = run_tadah({"tadah", "analysis", "cutoff", "-o", "c.txt",
                              "-r", "0", "5", "10", "--type", "Cut_Nope"});
  const std::string rep = reported(r);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(contains(rep, "tadah analysis cutoff: no cutoff function is named "
                      "Cut_Nope (--type); the cutoff functions are "));
  CHECK(contains(rep, "Cut_PT"));
  CHECK_FALSE(contains(rep, "std::exception"));
  CHECK_FALSE(contains(rep, "Cut_Base"));
  CHECK_FALSE(std::filesystem::exists("c.txt"));
}

/* Pins: the help of properties pairwise says that --eshift moves the curve as
 * it is written (per atom, or per pair with --bondenergy) and lists the
 * refusal of a wrong number of values; the help of analysis descriptor lists
 * the refusal of more than one output file for -s. Before: the help said the
 * value was added to the energy of the pair, and listed neither refusal. */
TEST_CASE("Subcommand: the help states what --eshift and -s do and refuse",
          "[TadahCLI][exit-status][explain][command_defects]") {
  ScratchCwd cwd("help_eshift");
  const CliRun e = run_tadah({"tadah", "explain", "properties.pairwise.eshift"});
  INFO("status " << e.status << "\n" << reported(e));
  CHECK(e.status == 0);
  CHECK(contains(e.out, "per atom or per pair with --bondenergy"));
  CHECK_FALSE(contains(e.out, "energy of the pair"));
  const CliRun p = run_tadah({"tadah", "properties", "pairwise", "-h"});
  CHECK(contains(p.out, "a number of --eshift values other than one"));
  const CliRun d = run_tadah({"tadah", "analysis", "descriptor", "-h"});
  CHECK(contains(d.out, "more than one output file for -s"));
}

/* Pins: `tadah data split --even` of five structures into three files gives
 * the first two parts one structure more, in order: S1 S2, S3 S4, S5 (as
 * the text of --even says). */
TEST_CASE("Subcommand: data split --even gives the first parts one "
          "structure more",
          "[TadahCLI][exit-status][data][command_defects]") {
  ScratchCwd cwd("split_even");
  write_numbered_dataset("db.tadah", 5);
  const CliRun r = run_tadah({"tadah", "data", "split", "-d", "db.tadah",
                              "-o", "p1.tadah", "p2.tadah", "p3.tadah",
                              "--even"});
  INFO("status " << r.status << "\n" << reported(r));
  REQUIRE(r.status == 0);
  CHECK(dataset_labels("p1.tadah") == numbered_labels({1, 2}));
  CHECK(dataset_labels("p2.tadah") == numbered_labels({3, 4}));
  CHECK(dataset_labels("p3.tadah") == numbered_labels({5}));
}

/* Pins: `tadah analysis check_bounds` reads a FIT line as the OPTIM line it
 * stands for. --hpotarget is retired: the run of a file is that of the
 * configuration its refusal prints (check_bounds_printed()), whose STAGE2
 * holds the OPTIM and FIT lines of the file as FIT lines. a.hpo, the OPTIM
 * line of the case "analysis check_bounds reads the OPTIM lines as tadah
 * hpo reads them" written with FIT, is checked at its corners and exits 0
 * without the warning of a file with no line to check (a.hpo and c.hpo run
 * at -v 1, which prints warnings); b.hpo, a FIT line that tadah hpo
 * refuses, is refused at its line with tadah hpo's reason (exit 1), the
 * refusal of --hpotarget, which prints nothing; c.hpo, a loss term alone,
 * gives a configuration without a FIT line with bounds, which the refusal
 * says ("c.hpo has no OPTIM or FIT line"), and its run warns "analysis
 * check_bounds: the FITMODE block of config.tadah.fit has no FIT line with
 * bounds" and exits 0.
 * Before the fix: check_bounds read no FIT line: a.hpo and b.hpo gave the
 * warning of c.hpo, "no OPTIM lines found", and exited 0. Before
 * --hpotarget was retired: the run of c.hpo warned "analysis check_bounds:
 * no OPTIM or FIT lines found in c.hpo". */
TEST_CASE("Subcommand: analysis check_bounds reads the FIT lines as the "
          "OPTIM lines they stand for",
          "[TadahCLI][analysis][check_bounds][optim_reader]") {
  ScratchCwd cwd("check_bounds_fit_lines");
  std::ofstream("db.tadah") << retrain_dataset();
  std::ofstream("config.tadah")
      << retrain_config("M_BLR BF_Linear", "LAMBDA 0.1\nOALGO 4\n");
  std::ofstream("a.hpo") << "FIT CGRID2B (1-2) AUTO FRAC 0.05\n";
  std::ofstream("b.hpo") << "fit CGRID2B (5) 2 3\n";
  std::ofstream("c.hpo") << "PC_ERMSE 0 1\n";
  const std::string none = "analysis check_bounds: the FITMODE block of "
                           "config.tadah.fit has no FIT line with bounds";
  {
    const CliRun r = check_bounds_printed("config.tadah", "a.hpo", {"-v", "1"});
    const std::string rep = reported(r);
    INFO("a.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 0);
    CHECK(rep.find(none) == std::string::npos);
  }
  {
    const CliRun r = check_bounds_printed("config.tadah", "b.hpo");
    const std::string rep = reported(r);
    INFO("b.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(r.out.empty());
    CHECK(r.what == "tadah analysis check_bounds: line 1 of b.hpo: FIT "
                    "CGRID2B (5): CGRID2B has 4 values in the training "
                    "configuration, so the indices of FIT CGRID2B run from "
                    "1 to 4\nLine: fit CGRID2B (5) 2 3");
  }
  {
    const CliRun refused = run_tadah({"tadah", "analysis", "check_bounds",
                                      "-c", "config.tadah", "--hpotarget",
                                      "c.hpo"});
    INFO("c.hpo: status " << refused.status << "\n" << reported(refused));
    CHECK(contains(refused.what, "which is config.tadah in the current "
                                 "format; c.hpo has no OPTIM or FIT line. "));
    const CliRun r = check_bounds_printed("config.tadah", "c.hpo", {"-v", "1"});
    const std::string rep = reported(r);
    INFO("c.hpo: status " << r.status << "\n" << rep);
    CHECK(r.status == 0);
    CHECK(rep.find(none) != std::string::npos);
  }
}
