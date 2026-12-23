// SPDX-License-Identifier: LGPL-2.1-or-later
// The radial grids CGRID2B, SGRID2B, CGRIDMB and SGRIDMB hold finite decimal
// numbers and the generators LIN and GEOM. `tadah predict` and `pair_style
// tadah` (in a build with the module of nested fitting) refuse a potential,
// and `tadah train` a configuration, whose grid line gives nan, inf or a
// hexadecimal number, naming the key, the line and the file, also where
// that word begins a line of four values, the place of a generator's name.
//
// Before the fix: such a line was taken as a generator with its three
// values. `SGRID2B nan 1 1 1` predicted an energy of nan with exit status 0,
// inf a wrong energy, 0x1p0 the energy of 1; tadah train refused nan and
// inf without the line and took 0x1p0.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/tadah.lammps/lammps_tadah.h>
#endif

#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

namespace {

namespace fs = std::filesystem;
using Catch::Matchers::Contains;

/* A scratch directory with a small Ta dataset, the working directory while
 * it lives; removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_grid_values_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data/ta_eos_val.tadahdb",
                  root / "ta.tadahdb");
    fs::current_path(root);
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name, std::ios::binary) << text;
}

struct CliRun {
  int status = 0;
  std::string text;  // the exception that main() prints, then both streams
};

/* Runs `tadah <args...>` in process. main() maps an escaping exception to
 * status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int to = ::open("run.txt", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND,
                        0644);
  ::dup2(to, STDOUT_FILENO);
  ::dup2(to, STDERR_FILENO);
  ::close(to);
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      r.text = std::string(e.what()) + "\n";
    }
  }
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  ::dup2(saved_out, STDOUT_FILENO);
  ::dup2(saved_err, STDERR_FILENO);
  ::close(saved_out);
  ::close(saved_err);
  r.text += slurp("run.txt");
  return r;
}

/* A Ta pair potential of four functions, its line 2 the SGRID2B line of
 * the values @p widths. */
std::string potential(const std::string &widths) {
  return "POTENTIAL_FORMAT 1\n"
         "SGRID2B " + widths + "\n"
         "ATOM Ta\n"
         "WATOM 73\n"
         "BIAS false\n"
         "NORM false\n"
         "INIT2B true\n"
         "INITMB false\n"
         "TYPE2B D2_Blip5 4 4 Ta Ta\n"
         "CGRID2B 2.4 3.0 3.6 4.2\n"
         "RCTYPE2B Cut_PT\n"
         "RCUT2B 5.3\n"
         "MODEL M_BLR BF_Linear\n"
         "WEIGHTS 0.25 -0.5 0.125 -0.25\n";
}

/* A plain fit of the same form, its line 1 the line @p grid; the other
 * grid is @p other. */
std::string configuration(const std::string &grid, const std::string &other) {
  return grid + "\n" + other + "\n" +
         "INIT2B true\n"
         "TYPE2B D2_Blip5 4 4 Ta Ta\n"
         "RCTYPE2B Cut_PT\n"
         "RCUT2B 5.3\n"
         "MODEL M_BLR BF_Linear\n"
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE ta.tadahdb\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        FIT LAMBDA\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

const std::vector<std::string> kRefused = {
    "nan 1 1 1", "inf 1 1 1", "-inf 1 1 1", "0x1p0 1 1 1", "1 nan 1 1"};

}  // namespace

TEST_CASE("tadah predict refuses a potential whose grid gives nan, inf or a "
          "hexadecimal number at its line", "[grid_values]") {
  const Scratch scratch;
  const std::vector<std::string> predict = {"tadah", "predict", "-p",
                                            "pot.tadah", "-d", "ta.tadahdb"};
  for (const std::string &widths : kRefused) {
    INFO("SGRID2B " << widths);
    write("pot.tadah", potential(widths));
    const CliRun r = run_tadah(predict);
    CHECK(r.status == 1);
    CHECK_THAT(r.text, Contains("Invalid value for key SGRID2B on line 2 of "
                                "pot.tadah: '" + widths + "'"));
  }
  for (const std::string widths :
       {"1 1 1 1", "LIN 4 1 1", "lin 4 1 1", "GEOM 4 1 1"}) {
    INFO("SGRID2B " << widths);
    write("pot.tadah", potential(widths));
    const CliRun r = run_tadah(predict);
    INFO(r.text);
    CHECK(r.status == 0);
  }
}

TEST_CASE("tadah train refuses a configuration whose grid gives nan, inf or "
          "a hexadecimal number at its line", "[grid_values]") {
  const Scratch scratch;
  const std::vector<std::string> train = {"tadah", "train", "-c",
                                          "config.train"};
  const std::string centres = "CGRID2B LIN 4 2.4 4.2";
  const std::string one = "SGRID2B GEOM 4 1 1";
  for (const std::string &values : kRefused)
    for (const std::string key : {"SGRID2B", "CGRID2B"}) {
      INFO(key << " " << values);
      write("config.train", configuration(key + " " + values,
                                          key == "SGRID2B" ? centres : one));
      const CliRun r = run_tadah(train);
      CHECK(r.status == 1);
      CHECK_THAT(r.text, Contains("Invalid value for key " + key +
                                  " on line 1 of config.train: '" + values +
                                  "'"));
    }
  write("config.train", configuration(centres, one));
  const CliRun r = run_tadah(train);
  INFO(r.text);
  CHECK(r.status == 0);
}

#ifdef TADAH_ENABLE_SOLVERS
TEST_CASE("pair_style tadah refuses a potential whose grid gives nan, inf or "
          "a hexadecimal number at its line", "[grid_values]") {
  tadah::core::PeriodicTable::initialize();
  const Scratch scratch;
  // pair_coeff * * pot.tadah Ta
  const auto load = [] {
    std::vector<std::string> args = {"*", "*", "pot.tadah", "Ta"};
    std::vector<char *> argv;
    for (auto &a : args) argv.push_back(&a[0]);
    tadah::LammpsTadah lt(static_cast<int>(argv.size()), argv.data());
    lt.initialize(static_cast<int>(argv.size()), argv.data());
  };
  for (const std::string &widths : kRefused) {
    INFO("SGRID2B " << widths);
    write("pot.tadah", potential(widths));
    CHECK_THROWS_WITH(load(), Contains("Invalid value for key SGRID2B on "
                                       "line 2 of pot.tadah: '" + widths +
                                       "'"));
  }
  write("pot.tadah", potential("LIN 4 1 1"));
  CHECK_NOTHROW(load());
}
#endif
