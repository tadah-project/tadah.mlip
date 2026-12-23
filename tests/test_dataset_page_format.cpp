// SPDX-License-Identifier: LGPL-2.1-or-later
// The energy line of the dataset format on the page Datasets
// (docs/source/datasets.rst, the code block of its section "The format")
// against the line that `tadah data convert` writes. The page names the
// fields of the line after the priorities line; each structure that the
// command writes of the four steps of a CASTEP MD run
// (mlip/tests/tests_data/valid_castep_castep/md_stress.castep) has as many
// values there, and each value is the one its name on the page says: the
// potential energy of the step (eV) for `energy`, its temperature (K) for
// `T`. A dataset whose energy line holds a third value is refused, naming
// the file and the structure, with the priorities line and without it.
// Before the fix: the page gave the line as `ENERGY`, one field, and the
// command wrote two, the energy and the temperature.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/structure_db.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

const std::string kDocsSourceDir = TADAH_DOCS_SOURCE_DIR;
const std::string kMlipTestsDataDir = TADAH_MLIP_TESTS_DATA_DIR;

/* A scratch directory, the working directory while it lives; w/ holds the
 * files of a case and the standard output and error of its runs stand
 * beside it. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_dataset_page_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "w");
    fs::current_path(root / "w");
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

std::vector<std::string> read_lines(const fs::path &p) {
  std::ifstream in(p);
  REQUIRE(in.is_open());
  std::vector<std::string> lines;
  for (std::string line; std::getline(in, line);) lines.push_back(line);
  return lines;
}

std::vector<std::string> tokens_of(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string t; in >> t;) out.push_back(t);
  return out;
}

bool blank(const std::string &line) {
  return line.find_first_not_of(" \t\r") == std::string::npos;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files beside it. main() maps an escaping
 * exception to status 1, and so does this. */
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
  const int fo = ::open("../run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("../run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fe, STDERR_FILENO);
  ::close(fo);
  ::close(fe);
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      r.what = e.what();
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
  r.out = slurp("../run.stdout");
  r.err = slurp("../run.stderr");
  return r;
}

/* The lines of the code block of the section "The format" of the page
 * Datasets, without blank lines and indentation. */
std::vector<std::string> page_format_block() {
  const std::vector<std::string> page =
      read_lines(fs::path(kDocsSourceDir) / "datasets.rst");
  std::size_t i = 0;
  while (i + 1 < page.size() &&
         !(page[i] == "The format" && page[i + 1].rfind("---", 0) == 0))
    ++i;
  REQUIRE(i + 1 < page.size());
  while (i < page.size() && page[i] != ".. code-block:: text") ++i;
  REQUIRE(i < page.size());
  std::vector<std::string> block;
  for (++i; i < page.size(); ++i) {
    if (blank(page[i])) continue;
    if (page[i][0] != ' ') break;  // the end of the block
    block.push_back(page[i].substr(page[i].find_first_not_of(' ')));
  }
  return block;
}

}  // namespace

TEST_CASE("Datasets page: the energy line of the format has the fields "
          "that tadah data convert writes",
          "[dataset][docs]") {
  const std::vector<std::string> block = page_format_block();
  std::string shown;
  for (const auto &l : block) shown += l + "\n";
  INFO("the format on the page:\n" << shown);
  REQUIRE(block.size() >= 3);
  REQUIRE(block[0] == "Comment line");
  REQUIRE(tokens_of(block[1]) ==
          std::vector<std::string>{"eweight", "fweight", "sweight"});
  const std::vector<std::string> names = tokens_of(block[2]);
  REQUIRE_FALSE(names.empty());

  Scratch scratch("convert");
  const std::string castep =
      kMlipTestsDataDir + "/valid_castep_castep/md_stress.castep";
  const CliRun r = run_tadah(
      {"tadah", "data", "convert", "--dft-file", castep, "-o", "md.tadah"});
  INFO("status " << r.status << "\n" << r.what << r.out << r.err);
  REQUIRE(r.status == 0);

  // The "Potential Energy" and "Temperature" of each MD step of the file.
  const std::vector<std::map<std::string, double>> steps = {
      {{"energy", -2385.695732}, {"T", 300.0}},
      {{"energy", -2389.318378}, {"T", 722.905626}},
      {{"energy", -2394.329415}, {"T", 1300.605846}},
      {{"energy", -2397.023600}, {"T", 1556.946417}},
  };
  // The third line of each structure (blank lines separate them).
  std::vector<std::string> energy_lines;
  std::size_t in_structure = 0;
  for (const std::string &line : read_lines("md.tadah")) {
    if (blank(line)) {
      in_structure = 0;
      continue;
    }
    if (++in_structure == 3) energy_lines.push_back(line);
  }
  REQUIRE(energy_lines.size() == steps.size());

  for (std::size_t s = 0; s < steps.size(); ++s) {
    const std::vector<std::string> values = tokens_of(energy_lines[s]);
    INFO("structure " << s + 1 << ", energy line '" << energy_lines[s]
                      << "', on the page '" << block[2] << "'");
    CHECK(values.size() == names.size());
    for (std::size_t k = 0; k < names.size() && k < values.size(); ++k) {
      INFO("field " << k + 1 << ", '" << names[k] << "'");
      REQUIRE(steps[s].count(names[k]) == 1);
      CHECK(std::stod(values[k]) ==
            Approx(steps[s].at(names[k])).epsilon(1e-12));
    }
  }
}

TEST_CASE("Datasets page: an energy line of three values is refused, naming "
          "the file and the structure",
          "[dataset][docs]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch("third_value");
  const std::string tail =
      "3.3 0 0\n0 3.3 0\n0 0 3.3\n"
      "0 0 0\n0 0 0\n0 0 0\n"
      "Ta 0 0 0 0 0 0\n";
  const std::string first = "label_a\n1 1 1\n-11.8 0\n" + tail + "\n";
  for (const std::string &head :
       {std::string("1 1 1\n-11.8 300 1\n"), std::string("-11.8 300 1\n")}) {
    INFO("the second structure starts 'label_b\\n" << head << "'");
    std::ofstream("three.tadah", std::ios::trunc)
        << first << "label_b\n" << head << tail;
    tadah::mlip::StructureDB db;
    try {
      db.add(std::string("three.tadah"));
      FAIL("no exception");
    } catch (const std::runtime_error &e) {
      INFO("error: " << e.what());
      CHECK_THAT(e.what(), Catch::Contains("three.tadah"));
      CHECK_THAT(e.what(), Catch::Contains("label_b"));
    }
  }
}
