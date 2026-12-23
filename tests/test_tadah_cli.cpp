// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
// #define private public
#include <tadah.mlip/cli/tadah_cli.h>
// #undef private
#include <tadah/mlip/fit/ranks.h>
#include <tadah/mlip/fit/strategy.h>
#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/solvers_mpi.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <unistd.h>

using namespace tadah::mlip::cli;

TEST_CASE("help", "[TadahCLI]") {
  TadahCLI cli;

  SECTION("Run help") {
    const char* argv[] = { "tadah", "-h"};
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_NOTHROW(cli.run(argc, const_cast<char**>(argv)));
  }

  SECTION("Run no args") {
    const char* argv[] = { "tadah",};
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_NOTHROW(cli.run(argc, const_cast<char**>(argv)));
  }
}
TEST_CASE("Subcommand: train", "[TadahCLI]") {
  TadahCLI cli;

  SECTION("Run train subcommand - config file is not specified") {
    const char* argv[] = { "tadah", "train", "-c"};
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_NOTHROW(cli.run(argc, const_cast<char**>(argv)));
  }
  SECTION("Run train subcommand - config file does not exist") {
    const char* argv[] = { "tadah", "train", "-c", "config.yabayaba" };
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_THROWS(cli.run(argc, const_cast<char**>(argv)));
  }
}

TEST_CASE("Subcommand: predict", "[TadahCLI]") {
  TadahCLI cli;

  SECTION("Run predict subcommand - config is not specified") {
    const char* argv[] = { "tadah", "predict", "-p"};
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_NOTHROW(cli.run(argc, const_cast<char**>(argv))); // incomplete command, should show warning
  }
  SECTION("Run predict subcommand - config file does not exist") {
    const char* argv[] = { "tadah", "predict", "-p", "config.yabayaba" };
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_NOTHROW(cli.run(argc, const_cast<char**>(argv))); // incomplete command, should show warning
  }


  SECTION("Run predict subcommand -  pot file does not exist") {
    const char* argv[] = { "tadah", "predict", "-p", "pot.yabayaba", "--structure", "mp-42" };
    int argc = sizeof(argv) / sizeof(argv[0]);
    REQUIRE_THROWS(cli.run(argc, const_cast<char**>(argv)));
  }
}

namespace {

/* A scratch working directory for a run's outputs, removed with its files. */
struct PredictScratchCwd {
  std::filesystem::path dir, old;
  PredictScratchCwd()
      : dir(std::filesystem::temp_directory_path() /
            ("tadah_cli_predict_nn_" + std::to_string(::getpid()))),
        old(std::filesystem::current_path()) {
    std::filesystem::create_directories(dir);
    std::filesystem::current_path(dir);
  }
  ~PredictScratchCwd() {
    std::error_code ec;
    std::filesystem::current_path(old, ec);
    std::filesystem::remove_all(dir, ec);
  }
};

/* The predicted column of a `tadah predict` output file (energy.pred,
 * forces.pred): a header line, then `index true predicted` per line. A
 * value that is not a finite number (nan, inf) does not parse, so its row
 * is missing from the result. */
std::vector<double> predicted_column(const std::string &file) {
  std::ifstream in(file);
  REQUIRE(in.is_open());
  std::vector<double> out;
  std::string line;
  REQUIRE(std::getline(in, line));  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    long index;
    double truth, pred;
    if (ls >> index >> truth >> pred) out.push_back(pred);
  }
  return out;
}

/* One structure of a Tadah! dataset: the n x n x n supercell of the 2-atom
 * bcc cell of lattice constant a (atoms at 0 and (a/2, a/2, a/2)), built
 * here along the cell rows; zero energy, stress and forces. */
std::string bcc_structure(double a, int n) {
  std::ostringstream os;
  os << "bcc Ta a=" << a << " " << n << "x" << n << "x" << n << "\n0.0\n";
  os << std::setprecision(17);
  const double L = n * a;
  os << L << " 0.0 0.0\n0.0 " << L << " 0.0\n0.0 0.0 " << L << "\n";
  os << "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n";
  for (int x = 0; x < n; ++x)
    for (int y = 0; y < n; ++y)
      for (int z = 0; z < n; ++z)
        for (double f : {0.0, 0.5})
          os << "Ta " << (x + f) * a << " " << (y + f) * a << " "
             << (z + f) * a << " 0.0 0.0 0.0\n";
  os << "\n";
  return os.str();
}

}  // namespace

TEST_CASE("Subcommand: predict: forces vanish on perfect 2-atom bcc cells "
          "thinner than the cutoff",
          "[TadahCLI][predict][nn]") {
  /* BUG-nnfinder-missing-images (2026-09-29): with a two-body potential of
   * cutoff 10 A, `tadah predict -F` printed forces of several eV/A on
   * perfect 2-atom bcc cells, whose forces vanish by inversion symmetry:
   * the neighbour list missed periodic images of the cells thinner than the
   * cutoff (a = 3.41 A, rc/a < 3; a = 2.60 A). The dataset also holds each
   * crystal as a supercell whose edges exceed the cutoff (3x3x3 and
   * 4x4x4): the 2-atom cell must give its energy per atom. The potential is
   * a linear D2_BP model in the format of the published potentials. */
  PredictScratchCwd cwd;
  {
    std::ofstream os("pot.tadah");
    os << "POTENTIAL_FORMAT 1\n"
          "ATOM     Ta\n"
          "BIAS     false\n"
          "CGRID2B     3.0     5.0     7.0     9.0\n"
          "DIMER     false     0     false\n"
          "INIT2B     true\n"
          "INITMB     false\n"
          "MODEL     M_BLR     BF_Linear\n"
          "NORM     false\n"
          "RCTYPE2B     Cut_Cos\n"
          "RCUT2B     10.0\n"
          "SGRID2B     0.5     0.5     0.5     0.5\n"
          "TYPE2B     D2_BP     4     4     Ta     Ta\n"
          "WATOM     73\n"
          "WEIGHTS     0.02     -0.01     0.005     0.04\n";
  }
  // the thin cells first, then their supercells (edges 10.23 and 10.4 A)
  const std::array<double, 2> a = {3.41, 2.60};
  const std::array<int, 2> n_super = {3, 4};
  std::vector<size_t> natoms;
  std::vector<std::string> labels;
  auto label_a = [](double x) {
    std::ostringstream os;
    os << x;
    return os.str();
  };
  {
    std::ofstream os("bcc.tadah");
    for (int k = 0; k < 2; ++k) {
      os << bcc_structure(a[k], 1);
      natoms.push_back(2);
      labels.push_back("a = " + label_a(a[k]) + " A, 2 atoms");
    }
    for (int k = 0; k < 2; ++k) {
      REQUIRE(n_super[k] * a[k] >= 10.0);
      os << bcc_structure(a[k], n_super[k]);
      const size_t n = n_super[k];
      natoms.push_back(2 * n * n * n);
      labels.push_back("a = " + label_a(a[k]) + " A, supercell");
    }
  }

  TadahCLI cli;
  const char *argv[] = {"tadah", "predict", "-p", "pot.tadah",
                        "-d", "bcc.tadah", "-F", "-v", "0"};
  int argc = sizeof(argv) / sizeof(argv[0]);
  int status = -1;
  REQUIRE_NOTHROW(status = cli.run(argc, const_cast<char **>(argv)));
  REQUIRE(status == 0);

  const std::vector<double> e = predicted_column("energy.pred");
  const std::vector<double> f = predicted_column("forces.pred");
  REQUIRE(e.size() == natoms.size());
  size_t ncomp = 0;
  for (size_t n : natoms) ncomp += 3 * n;
  REQUIRE(f.size() == ncomp);

  size_t first = 0;
  for (size_t s = 0; s < natoms.size(); ++s) {
    double f_max = 0.0;
    for (size_t c = first; c < first + 3 * natoms[s]; ++c)
      f_max = std::max(f_max, std::fabs(f[c]));
    first += 3 * natoms[s];
    INFO(labels[s] << ": E/N " << e[s] << " eV, largest force component "
                   << f_max << " eV/A");
    CHECK(f_max < 1e-10);
  }
  for (int k = 0; k < 2; ++k) {
    INFO("a = " << a[k] << " A: E/N of the 2-atom cell and of its supercell");
    CHECK(e[k] == Approx(e[2 + k]).epsilon(1e-10));
  }
}

/* Pins: the explain hook of a tadah built without HPO (TadahCLI sets it
 * when TADAH_ENABLE_SOLVERS is off): ALGO and LIB, in any letter case, the keys
 * of FITMODE that name the algorithm of a solver, whose text lists the
 * closed-form algorithms, go on with the line that the iterative
 * algorithms need the build that has them, "The iterative algorithms need
 * the Nested Fitting Procedure, which this build of\ntadah does not have; a
 * build with -DTADAH_ENABLE_SOLVERS=ON (see Installation)\nhas it.\n", lines of
 * at most 79 characters, and it returns true; any other name is not its
 * own (false, nothing written). A build with HPO sets HPO's optimiser help
 * instead (test_tadah_cli_exit_status.cpp).
 * Before the fix: it threw "tadah explain: ALGO names the optimiser of a
 * `tadah hpo` target file, and this build of tadah has no Nested Fitting
 * Procedure; a build with -DTADAH_ENABLE_SOLVERS=ON (see Installation) has it"
 * (it said "... and this tadah is built without HPO (TADAH_ENABLE_SOLVERS
 * OFF): configure it with -DTADAH_ENABLE_SOLVERS=ON", then "... has no Nested
 * Fitting: a build with ..."), so `tadah explain ALGO` explained no key
 * ALGO; before it, such a tadah said "tadah explain: no command or
 * configuration key 'ALGO'". */
TEST_CASE("explain_without_solvers: ALGO and LIB say that the iterative "
          "algorithms need the build that has them",
          "[TadahCLI][explain]") {
  for (const char* name : {"ALGO", "algo", "LIB"}) {
    INFO(name);
    std::ostringstream out;
    CHECK(explain_without_solvers(name, out));
    CHECK(out.str() ==
          "The iterative algorithms need the Nested Fitting Procedure, which "
          "this build of\ntadah does not have; a build with "
          "-DTADAH_ENABLE_SOLVERS=ON (see Installation)\nhas it.\n");
  }
  std::ostringstream out;
  CHECK_FALSE(explain_without_solvers("LD_LBFGS", out));
  CHECK_FALSE(explain_without_solvers("bogus", out));
  CHECK(out.str().empty());
}

/* Pins: TadahCLI sets the rank hook of MLIP (fit::program_ranks) of its
 * build: a hook set before is replaced. With the optional module the ranks
 * are those of its MPI functions (solvers_size, solvers_rank: one rank, rank 0,
 * for this test, a job of one process); without it no hook is set, and the
 * answer is one rank.
 * Before the fix: does not compile (tadah/mlip/fit/ranks.h does not
 * exist); with the hook but not set by TadahCLI, the ranks are those of the
 * test's own hook (7 ranks, rank 3). */
TEST_CASE("TadahCLI sets the rank hook of its build", "[TadahCLI][mpi]") {
  using tadah::mlip::fit::Ranks;
  tadah::mlip::fit::set_rank_hook([] { return Ranks{7, 3}; });
  { TadahCLI cli; }
#ifdef TADAH_ENABLE_SOLVERS
  const Ranks expected{tadah::solvers::solvers_size(), tadah::solvers::solvers_rank()};
#else
  const Ranks expected;
#endif
  const Ranks got = tadah::mlip::fit::program_ranks();
  CHECK(got.size == expected.size);
  CHECK(got.rank == expected.rank);
  CHECK(got.size == 1);
  CHECK(got.rank == 0);
}

#ifndef TADAH_ENABLE_SOLVERS
/* Pins: a tadah built without TADAH_ENABLE_SOLVERS registers NFP, the strategy
 * of tadah hpo, as not built, with the message that tadah train gives at
 * the line STRATEGY NFP of a FITMODE block: the strategy registry refuses
 * it with that message.
 * Before the fix: the registry held nothing for NFP (no strategy, no
 * message). */
TEST_CASE("TadahCLI of a tadah built without NFP registers the strategy NFP "
          "as not built, with the message of a STRATEGY line",
          "[TadahCLI][not-built]") {
  const std::string not_built =
      "STRATEGY NFP needs the Nested Fitting Procedure, which this build of "
      "tadah does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see "
      "Installation) has it";
  { TadahCLI cli; }
  using tadah::mlip::fit::StrategyRegistry;
  CHECK(StrategyRegistry::notBuiltMessage("NFP") == not_built);
  std::string refused;
  try {
    StrategyRegistry::create("NFP");
  } catch (const std::runtime_error& e) {
    refused = e.what();
  }
  CHECK(refused == not_built);
}
#else
/* Pins: a tadah built with TADAH_ENABLE_SOLVERS registers NFP, the strategy of
 * tadah hpo (solvers::NfpStrategy), and no message of a build without it.
 * Before the fix: does not compile (solvers::NfpStrategy does not exist; the
 * registry held nothing for NFP). */
TEST_CASE("TadahCLI of a tadah built with NFP registers the strategy NFP",
          "[TadahCLI]") {
  { TadahCLI cli; }
  using tadah::mlip::fit::StrategyRegistry;
  CHECK(StrategyRegistry::notBuiltMessage("NFP").empty());
  const auto nfp = StrategyRegistry::create("NFP");
  CHECK(dynamic_cast<tadah::solvers::NfpStrategy*>(nfp.get()) != nullptr);
}
#endif  // TADAH_ENABLE_SOLVERS

/* Pins: the refusal of an MPI library without MPI_THREAD_MULTIPLE, which
 * main() of a TADAH_SOLVERS_MPI build prints after "ERROR: ", says which MPI
 * libraries provide that level, each in a sentence with its verb. A build
 * without MPI has the text too, so it is tested here.
 * Before the fix: the test does not compile (mpi_thread_level_refusal
 * does not exist); main() ended "...; under Cray MPICH,
 * MPICH_MAX_THREAD_SAFETY=multiple gives it, and otherwise an MPI built
 * with full thread support." (1.5.0: ". On Cray MPICH set
 * MPICH_MAX_THREAD_SAFETY=multiple; otherwise use an MPI built with full
 * thread support."). */
TEST_CASE("mpi_thread_level_refusal: the MPI libraries that provide "
          "MPI_THREAD_MULTIPLE", "[TadahCLI][mpi]") {
  CHECK(mpi_thread_level_refusal(2) ==
        "this MPI library provides thread level 2 < MPI_THREAD_MULTIPLE, "
        "which the TADAH_SOLVERS_MPI build requires (concurrent LAMMPS instances "
        "on MPI_COMM_SELF). Cray MPICH provides MPI_THREAD_MULTIPLE when "
        "MPICH_MAX_THREAD_SAFETY=multiple is set; another MPI library "
        "provides it when built with full thread support.");
}

namespace {

/* What `tadah <words> -h` writes to standard output. */
std::string help_of(std::vector<std::string> words) {
  words.insert(words.begin(), "tadah");
  words.push_back("-h");
  std::vector<char *> argv;
  for (auto &w : words) argv.push_back(w.data());
  std::ostringstream captured;
  std::streambuf *old = std::cout.rdbuf(captured.rdbuf());
  try {
    TadahCLI cli;
    cli.run(static_cast<int>(argv.size()), argv.data());
  } catch (...) {
    std::cout.rdbuf(old);
    throw;
  }
  std::cout.rdbuf(old);
  return captured.str();
}

/* The index of the first line of @p text that is @p line, or npos; CLI11
 * ends each word of a paragraph with a blank, which is not compared. */
std::size_t line_index(const std::string &text, const std::string &line) {
  std::istringstream in(text);
  std::size_t i = 0;
  for (std::string l; std::getline(in, l); ++i) {
    l.erase(l.find_last_not_of(' ') + 1);
    if (l == line) return i;
  }
  return std::string::npos;
}

}  // namespace

/* Pins: command_help_sections, what `tadah <command> -h` shows between the
 * command's description and its options, gives each of long_description,
 * input, output and behaviour (COMMAND_FIELDS) that is set, in that order,
 * as its title and a colon on a line of its own, then its text wrapped at
 * the width given, a blank line between two; neither the description nor
 * the examples; and nothing for a field that is not set or is blank, so a
 * command with its description alone has none.
 * Before the fix: does not compile (no command_help_sections, no input,
 * output or behaviour); the long description was the only text there,
 * without a title. */
TEST_CASE("command_help_sections: the help fields of a command between its "
          "description and its options, as sections",
          "[TadahCLI][command_fields]") {
  tadah::core::BlueprintTask task;
  task.taskName = "DEMO";
  task.description = "Does a thing.";
  task.longDescription = "General text of the command.\n";
  task.input = "A dataset, energies in eV.";
  task.output = "A potential file.";
  task.behaviour = "An empty dataset is refused.";
  task.examples = {"tadah demo -a"};
  CHECK(command_help_sections(task, 80) ==
        "LONG DESCRIPTION:\nGeneral text of the command.\n\n"
        "INPUT:\nA dataset, energies in eV.\n\n"
        "OUTPUT:\nA potential file.\n\n"
        "BEHAVIOUR:\nAn empty dataset is refused.");
  CHECK(command_help_sections(task, 12).rfind(
            "LONG DESCRIPTION:\nGeneral text\nof the\ncommand.\n\nINPUT:", 0) ==
        0);
  tadah::core::BlueprintTask one;
  one.taskName = "DEMO";
  one.description = "Does a thing.";
  one.longDescription = " \n";
  one.examples = {"tadah demo -a"};
  CHECK(command_help_sections(one, 80).empty());
}

/* Pins: `tadah data convert -h` and `tadah data -h` show the command's help
 * fields that are set as sections in the order of COMMAND_FIELDS, the
 * options between the last text section and the examples: "DESCRIPTION:"
 * with the description on the next line, then, for tadah data convert,
 * "LONG DESCRIPTION:", "OPTIONS:" (CLI11's) and "EXAMPLES:"; for tadah
 * data, whose help is its description alone, "OPTIONS:" and
 * "SUBCOMMANDS:", and no "LONG DESCRIPTION:" and no "EXAMPLES:" (no field
 * that is not set has a section); the commands of tadah data are listed
 * by their descriptions, without a title. No "Usage:" line.
 * Before the fix: the description stood first without a title, and the
 * long description followed it without one. */
/* Pins: the help of every command of the blueprint, `tadah <command> -h`,
 * prints no reStructuredText role (":ref:`", ":term:`", ":code:`",
 * ":hpo:key:`" and the like): the help fields are printed as written, so
 * a role in one stands in the help as it is.
 * Before the fix: the output field of tadah train held ":ref:`The Balance
 * Table <fit_balance>`", which `tadah train -h` printed so. */
TEST_CASE("tadah <command> -h: no help prints a reStructuredText role",
          "[TadahCLI][command_fields]") {
  const std::regex role(":[a-z]+(:[a-z]+)*:`");
  std::size_t commands = 0;
  for (const auto &[name, task] :
       tadah::core::BlueprintParser::getTasksMapRef()) {
    std::vector<std::string> words;
    std::istringstream parts(name);
    for (std::string w; std::getline(parts, w, '.');) words.push_back(w);
    std::transform(words.front().begin(), words.front().end(),
                   words.front().begin(),
                   [](unsigned char c) { return std::tolower(c); });
    const std::string help = help_of(words);
    INFO(name << ":\n" << help);
    CHECK_FALSE(help.empty());
    CHECK_FALSE(std::regex_search(help, role));
    ++commands;
  }
  CHECK(commands > 20);
}

/* The long options that `tadah <words> -h` lists under its OPTIONS
 * sections: the words that begin with "--" on the lines of an option, which
 * begin with the option at the left of the help, not with the text of an
 * option at its right. */
static std::set<std::string> listed_options(std::vector<std::string> words) {
  const std::string help = help_of(std::move(words));
  std::set<std::string> out;
  std::istringstream in(help);
  bool options = false;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("OPTIONS:", 0) == 0) {
      options = true;
      continue;
    }
    const std::size_t at = line.find_first_not_of(' ');
    if (!options || at == std::string::npos || at > 10 || line[at] != '-')
      continue;
    std::istringstream ws(line);
    for (std::string w; ws >> w;) {
      if (w.back() == ',') w.pop_back();
      if (w.rfind("--", 0) == 0) out.insert(w);
      else if (w[0] != '-') break;
    }
  }
  return out;
}

/* Pins: `tadah train -h` lists the options that tadah train takes, -h, -c,
 * -o, -v and --dry-run, and no retired option: the ten that set a key of
 * the configuration (--force and the others; the file alone states the
 * fit) and those of the retired keys (--uncertainty); a retired option of
 * another command is not listed either (--error of tadah predict).
 * Before the fix: the help listed sixteen options of tadah train, the
 * retired ones among them, and --error of tadah predict. */
TEST_CASE("tadah train -h lists the four options of tadah train, and no "
          "retired option",
          "[TadahCLI][command_fields]") {
  CHECK(listed_options({"train"}) ==
        std::set<std::string>{"--help", "--config", "--outfile", "--verbose",
                              "--dry-run"});
  const std::set<std::string> predict = listed_options({"predict"});
  CHECK(predict.count("--force") == 1);
  CHECK(predict.count("--error") == 0);
}

TEST_CASE("tadah <command> -h: the help fields as sections, in order",
          "[TadahCLI][command_fields]") {
  const auto &tasks = tadah::core::BlueprintParser::getTasksMapRef();
  for (const auto &[words, name] :
       std::vector<std::pair<std::vector<std::string>, std::string>>{
           {{"data", "convert"}, "DATA.convert"}, {{"data"}, "DATA"}}) {
    const std::string help = help_of(words);
    INFO(help);
    const std::size_t description = line_index(help, "DESCRIPTION:");
    const std::size_t long_description = line_index(help, "LONG DESCRIPTION:");
    const std::size_t options = line_index(help, "OPTIONS:");
    const std::size_t examples = line_index(help, "EXAMPLES:");
    CHECK(description == 0);
    if (name == "DATA") {
      CHECK(tasks.at(name).longDescription.empty());
      CHECK(tasks.at(name).examples.empty());
      CHECK(long_description == std::string::npos);
      CHECK(examples == std::string::npos);
      CHECK(description < options);
    } else {
      CHECK(description < long_description);
      CHECK(long_description < options);
      CHECK(options < examples);
      CHECK(examples != std::string::npos);
    }
    std::istringstream in(help);
    std::string first, second;
    std::getline(in, first);
    std::getline(in, second);
    const std::string &text = tasks.at(name).description;
    CHECK(second.rfind(text.substr(0, text.find(' ', 20)), 0) == 0);
    CHECK(help.find("Usage:") == std::string::npos);
    if (name == "DATA") {
      const std::size_t subcommands = line_index(help, "SUBCOMMANDS:");
      CHECK(options < subcommands);
      CHECK(subcommands != std::string::npos);
      CHECK(help.find(tasks.at("DATA.convert").description.substr(0, 20)) !=
            std::string::npos);
    }
  }
}
