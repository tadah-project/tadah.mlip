// SPDX-License-Identifier: LGPL-2.1-or-later
// What the training data determine of a derived ESHIFT, which a run of a
// configuration with a FITMODE block reads before it derives one
// (fit::load_data()): the one-atom structures with an energy of each
// element, which ESHIFT_ATOM takes, and the rank of the compositions of
// the structures with an energy, which ESHIFT_DBATOM fits to. Without the
// line of a derivation the loader keeps the derivation of a configuration
// without the block: compositions that do not determine the fit give every
// value 0, with a WARNING. A derivation without training data derives
// nothing, shifts no set and prints no summary of an ESHIFT.

#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::mlip;
using Catch::Matchers::Contains;

namespace {

/* A structure of the atoms @p symbols, in a cell of 10 A, with the energy
 * @p energy and the energy weight @p eweight. */
Structure structure(const std::vector<std::string> &symbols, double energy,
                    double eweight = 1.0) {
  Structure st;
  st.label = "s";
  st.energy = energy;
  st.eweight = eweight;
  st.cell.set_zero();
  st.cell(0, 0) = st.cell(1, 1) = st.cell(2, 2) = 10.0;
  st.stress.set_zero();
  double x = 0.0;
  for (const std::string &s : symbols) {
    st.add_atom(Atom(PeriodicTable::find_by_symbol(s), x, 0.0, 0.0));
    x += 2.5;
  }
  return st;
}

StructureDB db(const std::vector<Structure> &structures) {
  StructureDB out;
  for (const Structure &s : structures)
    out.add(s);
  out.dbidx = {0, out.size()};
  return out;
}

int Z(const char *s) {
  PeriodicTable::initialize();
  return PeriodicTable::find_by_symbol(s).Z;
}

/* What @p f prints on standard output at the level WARNING and above
 * (INFO with @p info). */
template <class F> std::string printed(F f, bool info = false) {
  Logger &log = Logger::instance();
  const LogLevel old_level = log.getLogLevel();
  log.setLogLevel(info ? LogLevel::INFO : LogLevel::WARNING);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  try {
    f();
  } catch (...) {
    std::cout.rdbuf(old_buf);
    log.setLogLevel(old_level);
    throw;
  }
  std::cout.rdbuf(old_buf);
  log.setLogLevel(old_level);
  return captured.str();
}

}  // namespace

/* Pins: isolated_atom_counts counts the one-atom structures with an energy
 * of each element over several sets together, an element without one at
 * 0, and leaves out one of eweight 0 (an Nb atom of eweight 0: Nb 0).
 * Before the fix: no such count. */
TEST_CASE("The one-atom structures with an energy of each element of "
          "several sets are counted together",
          "[load_transforms][eshift_derivation]") {
  const StructureDB a = db({structure({"Nb"}, -1.5), structure({"Ta"}, -2.0),
                            structure({"Nb", "Ta"}, -16.5)});
  const StructureDB b = db({structure({"Ta"}, -2.1), structure({"W"}, -3.0),
                            structure({"Nb"}, 0.0, 0.0)});
  const std::map<int, std::size_t> counts = isolated_atom_counts({&a, &b});
  CHECK(counts == std::map<int, std::size_t>{
                      {Z("Nb"), 1}, {Z("Ta"), 2}, {Z("W"), 1}});
  const StructureDB c = db({structure({"Nb"}, 0.0, 0.0),
                            structure({"Ta", "Ta"}, -17.8)});
  CHECK(isolated_atom_counts({&c}) ==
        std::map<int, std::size_t>{{Z("Nb"), 0}, {Z("Ta"), 0}});
}

/* Pins: composition_span gives the rank of the compositions of the
 * structures with an energy of several sets together, each composition
 * divided by the greatest common divisor of its counts and named once in
 * the order of the structures:
 *   - Nb2 Ta2 and Nb1 Ta1 alone: one composition, Nb1 Ta1, rank 1 of 2;
 *   - with Nb4 of another set: rank 2 of 2;
 *   - Nb2 Ta2, Ta2 W2, Nb1 Ta2 W1 (the sum of the two): rank 2 of 3, the
 *     compositions Nb1 Ta1, Ta1 W1, Nb1 Ta2 W1;
 *   - a structure of eweight 0 (W4) takes no part.
 * Before the fix: no such rank. */
TEST_CASE("The rank of the compositions of several sets says whether "
          "ESHIFT_DBATOM determines a reference energy for each element",
          "[load_transforms][eshift_derivation]") {
  const StructureDB one = db({structure({"Nb", "Nb", "Ta", "Ta"}, -33.0),
                              structure({"Nb", "Ta"}, -16.6)});
  CompositionSpan s = composition_span({&one});
  CHECK(s.elements == std::vector<int>{Z("Nb"), Z("Ta")});
  CHECK(s.rank == 1);
  REQUIRE(s.compositions.size() == 1);
  CHECK(s.compositions[0] ==
        std::map<int, std::size_t>{{Z("Nb"), 1}, {Z("Ta"), 1}});

  const StructureDB nb = db({structure({"Nb", "Nb", "Nb", "Nb"}, -30.4)});
  s = composition_span({&one, &nb});
  CHECK(s.rank == 2);
  CHECK(s.compositions.size() == 2);

  const StructureDB three =
      db({structure({"Nb", "Ta", "Nb", "Ta"}, -33.0),
          structure({"Ta", "W", "Ta", "W"}, -40.0),
          structure({"Nb", "Ta", "Ta", "W"}, -36.5),
          structure({"W", "W", "W", "W"}, 0.0, 0.0)});
  s = composition_span({&three});
  CHECK(s.elements == std::vector<int>{Z("Nb"), Z("Ta"), Z("W")});
  CHECK(s.rank == 2);
  REQUIRE(s.compositions.size() == 3);
  CHECK(s.compositions[1] ==
        std::map<int, std::size_t>{{Z("Ta"), 1}, {Z("W"), 1}});
  CHECK(s.compositions[2] ==
        std::map<int, std::size_t>{{Z("Nb"), 1}, {Z("Ta"), 2}, {Z("W"), 1}});
}

/* Pins: without the line of a derivation (a configuration without a
 * FITMODE block), load_data derives ESHIFT_DBATOM on data of one
 * composition, Nb2 Ta2, as today: every value 0, with the WARNING
 * "ESHIFT_DBATOM: normal-equations matrix is singular; dataset
 * compositions may be linearly dependent. Setting all ESHIFT to 0."; with
 * the line "ESHIFT_DBATOM true on line 4 of config.train" the same data are
 * refused: "ESHIFT_DBATOM true on line 4 of config.train: every structure
 * with an energy of the training data has the composition Nb1 Ta1, so one
 * reference energy for each element is not determined; ESHIFT with values,
 * or ESHIFT_ATOM true with one-atom structures in the data, gives them".
 * Before the fix: both derived 0 for each element. */
TEST_CASE("Data of one composition give ESHIFT_DBATOM 0 with a WARNING "
          "without the line of a derivation, and are refused with it",
          "[load_transforms][eshift_derivation]") {
  // Two datasets of one composition, written as files.
  const std::string file = "eshift_derivation_one_composition.tadah";
  {
    std::ostringstream text;
    for (int i = 0; i < 3; ++i)
      text << "S" << i << "\n1 1 1\n" << (-33.0 + 0.01 * i)
           << " 0.0\n6.6 0 0\n0 6.6 0\n0 0 6.6\n0 0 0\n0 0 0\n0 0 0\n"
           << "Nb 0 0 0 0 0 0\nTa 1.65 1.65 1.65 0 0 0\n"
           << "Nb 3.3 0 0 0 0 0\nTa 4.95 1.65 1.65 0 0 0\n\n";
    std::ofstream(file) << text.str();
  }
  PeriodicTable::initialize();
  fit::DataBlock block;
  block.dbfile = {file};
  block.training = true;
  Context run;
  run.add("ESHIFT_DBATOM", "true");
  fit::LoadedData data;
  const std::string warned =
      printed([&] { data = fit::load_data({block}, run); });
  CHECK_THAT(warned, Contains("ESHIFT_DBATOM: normal-equations matrix is "
                              "singular; dataset compositions may be "
                              "linearly dependent. Setting all ESHIFT to "
                              "0."));
  CHECK(data.report.eshift ==
        std::map<int, double>{{Z("Nb"), 0.0}, {Z("Ta"), 0.0}});
  fit::Derivation derivation;
  derivation.line = "ESHIFT_DBATOM true on line 4 of config.train";
  std::string refused;
  try {
    fit::load_data({block}, run, derivation);
  } catch (const std::runtime_error &e) {
    refused = e.what();
  }
  CHECK(refused ==
        "ESHIFT_DBATOM true on line 4 of config.train: every structure with "
        "an energy of the training data has the composition Nb1 Ta1, so one "
        "reference energy for each element is not determined; ESHIFT with "
        "values, or ESHIFT_ATOM true with one-atom structures in the data, "
        "gives them");
  std::remove(file.c_str());
}

/* Pins: a derivation without training data (one set, read as validation
 * data) derives nothing: no set is shifted, the report has no ESHIFT and
 * no source, and no "ESHIFT applied" is printed; a given ESHIFT shifts the
 * set as before ("ESHIFT applied (explicit): Ta=-2.0000").
 * Before the fix: "ESHIFT applied (ESHIFT_ATOM):" was printed with no value,
 * and the report named ESHIFT_ATOM as its source. */
TEST_CASE("A derivation without training data derives no ESHIFT and says "
          "none was applied",
          "[load_transforms][eshift_derivation]") {
  StructureDB val = db({structure({"Ta"}, -2.0), structure({"Ta", "Ta"}, -5.0)});
  LoadTransformReport own;
  Context run;
  run.add("ESHIFT_ATOM", "true");
  LoadTransformReport report;
  const std::string log = printed(
      [&] { report = apply_run_transforms({LoadSet{&val, &own, false}}, run); },
      true);
  INFO(log);
  CHECK(log.find("ESHIFT applied") == std::string::npos);
  CHECK(report.eshift.empty());
  CHECK(report.eshift_source == LoadTransformReport::EshiftSource::None);
  CHECK(own.eshift.empty());
  CHECK(val(0).energy == -2.0);

  Context given;
  given.add("ESHIFT", "Ta");
  given.add("ESHIFT", "-2.0");
  const std::string shifted = printed(
      [&] { report = apply_run_transforms({LoadSet{&val, &own, false}}, given); },
      true);
  CHECK_THAT(shifted, Contains("ESHIFT applied (explicit): Ta=-2.0000"));
  CHECK(val(0).energy == 0.0);
}
