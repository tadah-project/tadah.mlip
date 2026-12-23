// SPDX-License-Identifier: LGPL-2.1-or-later
/* The files of a prediction (output/output.h): the two blank lines that
 * separate the rows of one dataset from those of the next. */
#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/element.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/output/output.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;
using tadah::core::Element;
using tadah::mlip::Atom;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;

/* A scratch directory, unique to this process, removed on exit. */
struct ScratchDir {
  fs::path dir;
  ScratchDir()
      : dir(fs::temp_directory_path() /
            ("tadah_predict_output_datasets_" + std::to_string(::getpid()))) {
    fs::remove_all(dir);
    fs::create_directories(dir);
  }
  ~ScratchDir() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  ScratchDir(const ScratchDir &) = delete;
  ScratchDir &operator=(const ScratchDir &) = delete;
  std::string file(const std::string &name) const { return (dir / name).string(); }
};

/* Writes a dataset of @p n structures of two atoms to @p path; an empty
 * file for n = 0. */
void write_dataset(const std::string &path, std::size_t n) {
  StructureDB db;
  for (std::size_t s = 0; s < n; ++s) {
    Structure st;
    st.label = "cell " + std::to_string(s);
    st.cell.load(3.3, 0.0, 0.0, 0.0, 3.3, 0.0, 0.0, 0.0, 3.3);
    st.add_atom(Atom(Element("Ta"), 0.0, 0.0, 0.0, 0.1, -0.2, 0.3));
    st.add_atom(Atom(Element("Ta"), 1.6, 1.7, 1.6, -0.1, 0.2, -0.3));
    st.energy = -23.4 + 0.1 * static_cast<double>(s);
    db.add(st);
  }
  if (n == 0)
    std::ofstream{path};
  else
    db.dump_to_file(path, false);
}

/* The lines of @p path, each as "h" (the heading), "" (blank) or its
 * index. */
std::vector<std::string> line_kinds(const std::string &path) {
  std::ifstream in(path);
  std::vector<std::string> kinds;
  for (std::string line; std::getline(in, line);) {
    const std::size_t b = line.find_first_not_of(' ');
    if (b == std::string::npos)
      kinds.emplace_back();
    else if (line.compare(b, 5, "Index") == 0)
      kinds.emplace_back("h");
    else
      kinds.push_back(line.substr(b, line.find(' ', b) - b));
  }
  return kinds;
}

/* The line_kinds() of a file with @p rows rows per structure and one block
 * for each number of structures of @p blocks. */
std::vector<std::string> expected_kinds(const std::vector<std::size_t> &blocks,
                                        std::size_t rows) {
  std::vector<std::string> kinds{"h"};
  std::size_t index = 0;
  for (std::size_t b = 0; b < blocks.size(); ++b) {
    if (b > 0) kinds.insert(kinds.end(), 2, "");
    for (std::size_t r = 0; r < blocks[b] * rows; ++r)
      kinds.push_back(std::to_string(index++));
  }
  return kinds;
}

}  // namespace

/* Pins: in the energy, force and stress files of a prediction of several
 * datasets, two blank lines stand between the rows of a dataset and those
 * of the next one with structures, and nowhere else, wherever the datasets
 * without structures stand: first, in the middle, twice in a row, last, or
 * all of them (the heading alone).
 * Before the fix: an empty dataset put its two blank lines under the
 * heading when it was first, and no dataset after an empty one was
 * separated from the one before it. */
TEST_CASE("Predict output: two blank lines separate the datasets that have "
          "structures",
          "[predict][output]") {
  tadah::core::PeriodicTable::initialize();
  const ScratchDir scratch;
  using Sizes = std::vector<std::size_t>;
  // The structures of each dataset, and those of each block of rows.
  const std::vector<std::pair<Sizes, Sizes>> cases = {
      {{3, 2, 3}, {3, 2, 3}},
      {{0, 3, 2}, {3, 2}},
      {{3, 0, 2, 3}, {3, 2, 3}},
      {{3, 0, 0, 2, 1}, {3, 2, 1}},
      {{0, 0, 3, 2}, {3, 2}},
      {{3, 2, 0}, {3, 2}},
      {{0, 1, 0, 0, 1, 2, 0, 1, 0}, {1, 1, 2, 1}},
      {{0, 0}, {}},
  };
  for (const std::size_t n : {0, 1, 2, 3})
    write_dataset(scratch.file("d" + std::to_string(n)), n);

  for (const auto &[datasets, blocks] : cases) {
    std::string shown;
    Context context;
    for (const std::size_t n : datasets) {
      shown += " " + std::to_string(n);
      context.add("DBFILE", scratch.file("d" + std::to_string(n)));
    }
    INFO("structures of the datasets:" << shown);
    context.add("FORCE", "true");
    context.add("STRESS", "true");
    context.add("NUMERIC", "5");
    for (const char *name : {"energy", "forces", "stress"})
      context.add("OUTFILE", scratch.file(name));

    StructureDB db;
    db.add(context);
    StructureDB predicted = db;
    tadah::mlip::Output(context).print_predict_all(db, predicted);

    CHECK(line_kinds(scratch.file("energy")) == expected_kinds(blocks, 1));
    CHECK(line_kinds(scratch.file("forces")) == expected_kinds(blocks, 6));
    CHECK(line_kinds(scratch.file("stress")) == expected_kinds(blocks, 6));
  }
}
