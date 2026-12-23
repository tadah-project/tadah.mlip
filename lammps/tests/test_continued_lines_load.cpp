// SPDX-License-Identifier: LGPL-2.1-or-later
// pair_style tadah (tadah::LammpsTadah, the object pair_coeff builds from
// the potential file) and a potential whose key lines continue: a line that
// ends with a backslash continues on the next line, in a potential as in
// every file the configuration parser reads.
//
// tests_data/pots/ta_quickstart_blip_env.tadah is the Quick Start potential:
// its CEMBFUNC, CGRID2B, SEMBFUNC, SGRID2B, TYPE2B, TYPEMB and WEIGHTS lines
// hold more than four words.

#include "catch2/catch.hpp"

#include <tadah/core/periodic_table.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <cstddef>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

const char *const kPotential = "tests_data/pots/ta_quickstart_blip_env.tadah";

/* pair_coeff * * <file> Ta: LammpsTadah from the file, then the type map. */
std::unique_ptr<tadah::LammpsTadah> load(const std::string &path) {
  std::vector<std::string> args = {"*", "*", path, "Ta"};
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  std::unique_ptr<tadah::LammpsTadah> lt(
      new tadah::LammpsTadah(static_cast<int>(argv.size()), argv.data()));
  lt->initialize(static_cast<int>(argv.size()), argv.data());
  return lt;
}

/* The text of @p from with each key line of more than four words written
 * on lines of four words, each but the last ending with a blank and a
 * backslash, the next indented, to a file unique to this process, removed
 * with the object; @c lines counts the key lines so written. Comment lines
 * are copied as they are. */
struct Continued {
  std::string path;
  std::size_t lines = 0;
  explicit Continued(const std::string &from)
      : path("continued_lines_" + std::to_string(::getpid()) + ".tadah") {
    std::ifstream in(from);
    std::ofstream out(path);
    for (std::string line; std::getline(in, line);) {
      std::istringstream ls(line);
      std::vector<std::string> words;
      for (std::string w; ls >> w;) words.push_back(w);
      if (words.size() <= 4 || words[0][0] == '#') {
        out << line << "\n";
        continue;
      }
      ++lines;
      for (std::size_t i = 0; i < words.size(); ++i) {
        if (i > 0) out << (i % 4 == 0 ? " \\\n    " : " ");
        out << words[i];
      }
      out << "\n";
    }
  }
  ~Continued() { std::remove(path.c_str()); }
};

}  // namespace

/* Pins: pair_coeff loads a potential whose key lines continue (each line of
 * more than four words, seven of the Quick Start potential, on lines of
 * four words that end with a backslash) to the same context, key by key,
 * as the potential as written.
 * Before the fix: the load was refused at the first continued line, its
 * backslash read as a value ("Invalid value for key CEMBFUNC on line 12 of
 * <file>: '0.5 0.75 1 \'"). */
TEST_CASE("pair_style tadah reads a potential whose lines continue",
          "[lammps_tadah][continuation]") {
  tadah::core::PeriodicTable::initialize();
  const Continued file(kPotential);
  REQUIRE(file.lines == 7u);
  const std::unique_ptr<tadah::LammpsTadah> written = load(kPotential);
  const std::unique_ptr<tadah::LammpsTadah> continued = load(file.path);
  REQUIRE(written != nullptr);
  REQUIRE(continued != nullptr);
  CHECK(continued->c.storage_snapshot() == written->c.storage_snapshot());
}
