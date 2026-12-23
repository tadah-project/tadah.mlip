// SPDX-License-Identifier: LGPL-2.1-or-later
// test_data_loader.cpp
//
// The loader of the data of a fit (fit::load_data): each block is read and
// filtered by its own EFILTER and FFILTER, the reference energies are
// determined once over the training blocks, LSCALE and the resolved ESHIFT
// apply to every block, and ZERO_COM_FORCE only where a block is read as
// training data. The one block of tadah train (fit::training_block) gives
// what one context gives today: StructureDB(context) and
// apply_load_transforms(). The checks of test_load_transforms.cpp on
// apply_load_transforms hold for loaded blocks.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

using namespace tadah::core;
using namespace tadah::mlip;
using tadah::mlip::fit::DataBlock;
using tadah::mlip::fit::DataRole;
using tadah::mlip::fit::load_data;
using tadah::mlip::fit::LoadedData;
using tadah::mlip::fit::LoadedSet;
using tadah::mlip::fit::training_block;
namespace fs = std::filesystem;

namespace {

Structure make_structure(const char *label, double E,
                         std::vector<std::pair<std::string, Vec3d>> atoms,
                         double a = 5.0) {
  Structure st;
  st.label = label;
  st.energy = E;
  st.cell.set_zero();
  st.cell(0, 0) = a;
  st.cell(1, 1) = a;
  st.cell(2, 2) = a;
  st.stress.set_zero();
  for (const auto &p : atoms) {
    Atom a_obj(PeriodicTable::find_by_symbol(p.first), p.second[0],
               p.second[1], p.second[2]);
    st.add_atom(a_obj);
  }
  return st;
}

// A structure of @p n_ti Ti and @p n_nb Nb atoms of energy @p E.
Structure composition(const char *label, int n_ti, int n_nb, double E) {
  std::vector<std::pair<std::string, Vec3d>> atoms;
  for (int i = 0; i < n_ti; ++i) atoms.emplace_back("Ti", Vec3d(i * 1.0, 0, 0));
  for (int i = 0; i < n_nb; ++i) atoms.emplace_back("Nb", Vec3d(0, i * 1.0, 1));
  return make_structure(label, E, atoms);
}

// A directory of dataset files, removed with its files at the end of the
// case.
struct Datasets {
  fs::path dir;
  Datasets() {
    static int counter = 0;
    dir = fs::temp_directory_path() /
          ("tadah_data_loader_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
  }
  ~Datasets() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  // Writes the structures @p structures as the dataset @p name; its path.
  std::string write(const std::string &name,
                    const std::vector<Structure> &structures) const {
    StructureDB db;
    for (const Structure &st : structures) db.add(st);
    const std::string path = (dir / name).string();
    db.dump_to_file(path, false);
    return path;
  }
};

DataBlock block(const std::string &id, std::vector<std::string> files,
                bool training, bool validation) {
  DataBlock b;
  b.id = id;
  b.dbfile = std::move(files);
  b.training = training;
  b.validation = validation;
  return b;
}

std::vector<std::string> labels(const StructureDB &db) {
  std::vector<std::string> out;
  for (const Structure &st : db) out.push_back(st.label);
  return out;
}

// The bits of @p v: an equality of two doubles to the last bit.
std::uint64_t bits(double v) {
  std::uint64_t u;
  std::memcpy(&u, &v, sizeof u);
  return u;
}

// What @p f throws, "" when it returns.
template <typename F> std::string thrown(F f) {
  try {
    f();
  } catch (const std::exception &e) {
    return e.what();
  }
  return "";
}

const int ti = 22;
const int nb = 41;

}  // namespace

/* Pins: two training blocks of the same three Ti structures (E/N -2, -5 and
 * +3 eV), block a with EFILTER -3 0 and block b with EFILTER -6 0 and
 * FFILTER 50: a keeps the structure of -2 eV (2 dropped by energy), b those
 * of -2 and -5 eV (1 dropped by energy, the one of a force of 100 eV/A by
 * force). One context holds one window for all its datasets
 * (apply_load_transforms); a block has its own. */
TEST_CASE("load_data filters each block by its own window",
          "[data_loader]") {
  PeriodicTable::initialize();
  Datasets data;
  Structure hot_force = make_structure("badF", -2.0, {{"Ti", Vec3d(0, 0, 0)}});
  hot_force.atoms[0].force = Vec3d(100.0, 0.0, 0.0);
  const std::vector<Structure> three = {
      make_structure("minus2", -2.0, {{"Ti", Vec3d(0, 0, 0)}}),
      make_structure("minus5", -5.0, {{"Ti", Vec3d(0, 0, 0)}}),
      make_structure("plus3", 3.0, {{"Ti", Vec3d(0, 0, 0)}})};
  std::vector<Structure> with_force = three;
  with_force.push_back(hot_force);

  DataBlock a = block("a", {data.write("a.db", three)}, true, false);
  a.preparation.emin_per_atom = -3.0;
  a.preparation.emax_per_atom = 0.0;
  DataBlock b = block("b", {data.write("b.db", with_force)}, true, false);
  b.preparation.emin_per_atom = -6.0;
  b.preparation.emax_per_atom = 0.0;
  b.preparation.fmax_per_atom = 50.0;

  const LoadedData loaded = load_data({a, b}, Context());
  REQUIRE(loaded.sets.size() == 2);
  const LoadedSet *sa = loaded.find("a", DataRole::Training);
  const LoadedSet *sb = loaded.find("b", DataRole::Training);
  REQUIRE(sa);
  REQUIRE(sb);
  CHECK(labels(sa->structures) == std::vector<std::string>{"minus2"});
  CHECK(sa->structures.dbidx == std::vector<size_t>{0, 1});
  CHECK(sa->report.n_dropped_energy == 2);
  CHECK(sa->report.n_dropped_force == 0);
  CHECK(labels(sb->structures) == std::vector<std::string>{"minus2", "minus5"});
  CHECK(sb->report.n_dropped_energy == 1);
  CHECK(sb->report.n_dropped_force == 1);
  CHECK(loaded.find("a", DataRole::Validation) == nullptr);
}

/* Pins: the elements of a set are those of its datasets as their files hold
 * them: Ti and Nb where EFILTER -3 0 drops the only structure of Nb (+3 eV),
 * for the training and for the validation set of a block read as both; the
 * set of a block of Ti alone has Ti. */
TEST_CASE("load_data gives the elements of the files, those of a dropped "
          "structure included",
          "[data_loader][elements]") {
  PeriodicTable::initialize();
  Datasets data;
  DataBlock both = block("both",
                         {data.write("ti.db", {composition("t", 1, 0, -2.0)}),
                          data.write("nb.db", {composition("n", 0, 1, 3.0)})},
                         true, true);
  both.preparation.emin_per_atom = -3.0;
  both.preparation.emax_per_atom = 0.0;
  const DataBlock alone =
      block("alone", {data.write("one.db", {composition("o", 2, 0, -4.0)})},
            true, false);

  const LoadedData loaded = load_data({both, alone}, Context());
  const auto symbols = [&loaded](const char *id, DataRole role) {
    const LoadedSet *set = loaded.find(id, role);
    REQUIRE(set);
    std::vector<std::string> out;
    for (const auto &e : set->elements) out.push_back(e.symbol);
    return out;
  };
  for (const DataRole role : {DataRole::Training, DataRole::Validation}) {
    CHECK(labels(loaded.find("both", role)->structures) ==
          std::vector<std::string>{"t"});
    CHECK(symbols("both", role) == std::vector<std::string>{"Ti", "Nb"});
  }
  CHECK(symbols("alone", DataRole::Training) ==
        std::vector<std::string>{"Ti"});
}

/* Pins: ESHIFT_DBATOM over two training blocks, one of Ti-rich and one of
 * Nb-rich structures whose energies are not a sum of per-atom constants,
 * gives the shifts that one context with both datasets gives today
 * (StructureDB(context), apply_load_transforms), to the last bit, and
 * every structure of each block the energy of that context's structure;
 * the derivation over one block alone gives other shifts. */
TEST_CASE("load_data derives ESHIFT_DBATOM over the training blocks "
          "together",
          "[data_loader][eshift]") {
  PeriodicTable::initialize();
  Datasets data;
  const std::string rich_ti = data.write(
      "ti.db", {composition("t1", 1, 0, -3.1), composition("t2", 3, 1, -16.2),
                composition("t3", 2, 1, -13.05), composition("t4", 4, 0, -12.3)});
  const std::string rich_nb = data.write(
      "nb.db", {composition("n1", 0, 1, -7.2), composition("n2", 1, 3, -24.1),
                composition("n3", 1, 2, -17.4), composition("n4", 0, 4, -28.9)});

  Context run;
  run.add("ESHIFT_DBATOM", true);
  const LoadedData loaded = load_data(
      {block("ti", {rich_ti}, true, false), block("nb", {rich_nb}, true, false)},
      run);

  Context one = run;
  one.add("DBFILE", rich_ti);
  one.add("DBFILE", rich_nb);
  StructureDB today(one);
  const LoadTransformReport today_report = apply_load_transforms(today, one);

  REQUIRE(today_report.eshift.size() == 2);
  REQUIRE(loaded.report.eshift.size() == 2);
  CHECK(loaded.report.eshift_source ==
        LoadTransformReport::EshiftSource::DBAtom);
  CHECK(bits(loaded.report.eshift.at(ti)) == bits(today_report.eshift.at(ti)));
  CHECK(bits(loaded.report.eshift.at(nb)) == bits(today_report.eshift.at(nb)));
  REQUIRE(loaded.sets.size() == 2);
  std::size_t i = 0;
  for (const LoadedSet &set : loaded.sets) {
    CHECK(set.report.eshift == loaded.report.eshift);
    for (const Structure &st : set.structures) {
      INFO(st.label);
      CHECK(bits(st.energy) == bits(today(i++).energy));
    }
  }
  CHECK(i == today.size());

  const LoadedData alone = load_data({block("ti", {rich_ti}, true, false)}, run);
  CHECK(alone.report.eshift.at(ti) != Approx(loaded.report.eshift.at(ti)));
}

/* Pins: a block with ZERO_COM_FORCE read as training and as validation data
 * gives two sets of the same structures: the training set's forces have a
 * zero sum (2 and 0 eV/A become 1 and -1), the validation set keeps them
 * (2 and 0); a block read as validation data alone with ZERO_COM_FORCE keeps
 * its forces too. LSCALE 2 and the given ESHIFT Ti -3 apply to every set:
 * the energy -7 of two Ti atoms becomes -1, the forces are halved. */
TEST_CASE("load_data applies ZERO_COM_FORCE to training data alone",
          "[data_loader][zero_com_force]") {
  PeriodicTable::initialize();
  Datasets data;
  Structure pair =
      make_structure("pair", -7.0, {{"Ti", Vec3d(0, 0, 0)}, {"Ti", Vec3d(1, 0, 0)}});
  pair.atoms[0].force = Vec3d(2.0, 0.0, 0.0);
  const std::string file = data.write("pair.db", {pair});

  DataBlock both = block("both", {file}, true, true);
  both.preparation.zero_com_force = true;
  DataBlock val = block("val", {file}, false, true);
  val.preparation.zero_com_force = true;
  Context run;
  run.add("LSCALE", 2.0);
  run.add("ESHIFT", "Ti -3");
  const LoadedData loaded = load_data({both, val}, run);

  REQUIRE(loaded.sets.size() == 3);
  CHECK(loaded.sets[0].block == "both");
  CHECK(loaded.sets[0].role == DataRole::Training);
  CHECK(loaded.sets[1].block == "both");
  CHECK(loaded.sets[1].role == DataRole::Validation);
  CHECK(loaded.sets[2].block == "val");
  CHECK(loaded.sets[2].role == DataRole::Validation);

  const Structure &trained = loaded.sets[0].structures(0);
  CHECK(trained.atoms[0].force[0] == Approx(0.5).epsilon(1e-14));
  CHECK(trained.atoms[1].force[0] == Approx(-0.5).epsilon(1e-14));
  CHECK(loaded.sets[0].report.zero_com_force);
  for (std::size_t s : {std::size_t(1), std::size_t(2)}) {
    INFO("set " << s);
    const Structure &validated = loaded.sets[s].structures(0);
    CHECK(validated.atoms[0].force[0] == Approx(1.0).epsilon(1e-14));
    CHECK(validated.atoms[1].force[0] == 0.0);
    CHECK_FALSE(loaded.sets[s].report.zero_com_force);
  }
  for (const LoadedSet &set : loaded.sets) {
    INFO(set.block);
    CHECK(set.structures(0).energy == Approx(-1.0).epsilon(1e-14));
    CHECK(set.structures(0).cell(0, 0) == Approx(10.0).epsilon(1e-14));
    CHECK(set.report.lscale == 2.0);
    CHECK(set.report.eshift == std::map<int, double>{{ti, -3.0}});
  }
  CHECK(loaded.report.lscale == 2.0);
  CHECK(loaded.report.eshift == std::map<int, double>{{ti, -3.0}});
  CHECK_FALSE(loaded.report.zero_com_force);
}

/* Pins: a validation block takes the reference energies that the training
 * blocks determine by the names of its elements: ESHIFT_ATOM over a
 * training block of Ti and Nb atoms (-3 and -7 eV) shifts a validation
 * structure of one Nb atom (-7.5 eV) to -0.5 eV, and its report holds the
 * Nb value alone; a validation block of an element that the training data
 * lack is refused, with the message of resolve_eshift. */
TEST_CASE("load_data gives a validation block the reference of the "
          "training blocks by element",
          "[data_loader][eshift]") {
  PeriodicTable::initialize();
  Datasets data;
  const std::string train = data.write(
      "train.db", {composition("ti", 1, 0, -3.0), composition("nb", 0, 1, -7.0),
                   composition("tinb", 1, 1, -11.0)});
  const std::string nb_only = data.write("nb.db", {composition("v", 0, 1, -7.5)});
  const std::string ta_only = data.write(
      "ta.db", {make_structure("ta", -9.0, {{"Ta", Vec3d(0, 0, 0)}})});

  Context run;
  run.add("ESHIFT_ATOM", true);
  const LoadedData loaded = load_data(
      {block("train", {train}, true, false), block("val", {nb_only}, false, true)},
      run);
  const LoadedSet *v = loaded.find("val", DataRole::Validation);
  REQUIRE(v);
  CHECK(v->structures(0).energy == Approx(-0.5).epsilon(1e-14));
  CHECK(v->report.eshift == std::map<int, double>{{nb, -7.0}});
  CHECK(v->report.eshift_source == LoadTransformReport::EshiftSource::Atom);
  CHECK(loaded.report.eshift ==
        std::map<int, double>{{ti, -3.0}, {nb, -7.0}});

  CHECK(thrown([&] {
          load_data({block("train", {train}, true, false),
                     block("val", {ta_only}, false, true)},
                    run);
        }) == "ESHIFT has no value for Ta, an element of the data (Ta): it "
              "gives Ti Nb");
}

/* Pins: a run without training data takes a given ESHIFT for the elements
 * of the sets it reads: the pair form "Ti -3 Nb -7" shifts a validation
 * block of one Nb structure (-7.5 eV) and one of a Ti structure (-3.5 eV)
 * each to -0.5 eV, each set's report holds the value of its own element and
 * the run's report both; values alone are one per element of the data, in
 * order of atomic number (Ti -3, Nb -7). Each set names its datasets. A run
 * that reads no block loads nothing: values alone are not refused there.
 * Before the fix the given values took the elements of the training data,
 * none: the pair form shifted nothing, and values alone were refused. */
TEST_CASE("load_data without training data gives a given ESHIFT to the "
          "elements of its sets",
          "[data_loader][eshift]") {
  PeriodicTable::initialize();
  Datasets data;
  const std::string nb_only = data.write("nb.db", {composition("v", 0, 1, -7.5)});
  const std::string ti_only = data.write("ti.db", {composition("w", 1, 0, -3.5)});
  const std::vector<DataBlock> blocks = {block("nb", {nb_only}, false, true),
                                         block("ti", {ti_only}, false, true)};
  const std::map<int, double> both{{ti, -3.0}, {nb, -7.0}};

  Context pairs;
  pairs.add("ESHIFT", "Ti -3 Nb -7");
  Context values;
  values.add("ESHIFT", "-3 -7");
  for (const Context *run : {&pairs, &values}) {
    INFO((run == &pairs ? "the pair form" : "values alone"));
    const LoadedData loaded = load_data(blocks, *run);
    REQUIRE(loaded.sets.size() == 2);
    CHECK(loaded.sets[0].dbfile == std::vector<std::string>{nb_only});
    CHECK(loaded.sets[1].dbfile == std::vector<std::string>{ti_only});
    CHECK(loaded.sets[0].structures(0).energy == Approx(-0.5).epsilon(1e-14));
    CHECK(loaded.sets[1].structures(0).energy == Approx(-0.5).epsilon(1e-14));
    CHECK(loaded.sets[0].report.eshift == std::map<int, double>{{nb, -7.0}});
    CHECK(loaded.sets[1].report.eshift == std::map<int, double>{{ti, -3.0}});
    CHECK(loaded.report.eshift == both);
    CHECK(loaded.report.eshift_source == LoadTransformReport::EshiftSource::User);
  }

  LoadedData none;
  CHECK(thrown([&] { none = load_data({}, values); }).empty());
  CHECK(none.sets.empty());
  CHECK(none.report.eshift.empty());
  CHECK_FALSE(none.report.applied);
}

/* Pins: the one block of tadah train (training_block) is the context's
 * DBFILE lines, two datasets, with its EFILTER, FFILTER and ZERO_COM_FORCE,
 * read as training data; loaded with the context's LSCALE and ESHIFT_ATOM,
 * its set holds the structures (energies, cells, positions, forces, stress,
 * to the last bit, and the segments of the datasets) and the report that
 * StructureDB(context) and apply_load_transforms(context) give today, and
 * the transform report of the run its LSCALE and ESHIFT. */
TEST_CASE("training_block loads as one context does today",
          "[data_loader]") {
  PeriodicTable::initialize();
  Datasets data;
  Structure four = make_structure(
      "Ti4", -11.0,
      {{"Ti", Vec3d(0, 0, 0)}, {"Ti", Vec3d(1, 0, 0)}, {"Ti", Vec3d(0, 1, 0)},
       {"Ti", Vec3d(0, 0, 1)}});
  four.atoms[0].force = Vec3d(0.5, 0.25, 0.0);
  four.stress(0, 0) = 0.7;
  Structure hot = make_structure("hot", 3.0, {{"Ti", Vec3d(0, 0, 0)}});
  Structure hard = four;
  hard.label = "hard";
  hard.atoms[1].force = Vec3d(0.0, 80.0, 0.0);

  Context ctx;
  ctx.add("DBFILE", data.write(
                        "one.db", {make_structure("Ti1", -3.0, {{"Ti", Vec3d(0, 0, 0)}}),
                                   four, hot}));
  ctx.add("DBFILE", data.write("two.db", {hard, four}));
  ctx.add("EFILTER", "-10 0");
  ctx.add("FFILTER", 50.0);
  ctx.add("ZERO_COM_FORCE", true);
  ctx.add("LSCALE", 1.05);
  ctx.add("ESHIFT_ATOM", true);

  const DataBlock b = training_block(ctx);
  CHECK(b.id.empty());
  CHECK(b.dbfile == ctx("DBFILE"));
  CHECK(b.training);
  CHECK_FALSE(b.validation);
  CHECK(b.preparation.emin_per_atom == -10.0);
  CHECK(b.preparation.emax_per_atom == 0.0);
  CHECK(b.preparation.fmax_per_atom == 50.0);
  CHECK(b.preparation.zero_com_force);

  LoadedData loaded = load_data({b}, ctx);
  StructureDB today(ctx);
  const LoadTransformReport r = apply_load_transforms(today, ctx);

  REQUIRE(loaded.sets.size() == 1);
  const StructureDB &db = loaded.sets[0].structures;
  CHECK(db.dbidx == today.dbidx);
  CHECK(db.dbidx == std::vector<size_t>{0, 2, 3});
  REQUIRE(db.size() == today.size());
  for (std::size_t s = 0; s < db.size(); ++s) {
    INFO(today(s).label);
    CHECK(db(s).label == today(s).label);
    CHECK(bits(db(s).energy) == bits(today(s).energy));
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) {
        CHECK(bits(db(s).cell(i, j)) == bits(today(s).cell(i, j)));
        CHECK(bits(db(s).stress(i, j)) == bits(today(s).stress(i, j)));
      }
    REQUIRE(db(s).natoms() == today(s).natoms());
    for (std::size_t a = 0; a < db(s).natoms(); ++a)
      for (int k = 0; k < 3; ++k) {
        CHECK(bits(db(s).atoms[a].position[k]) ==
              bits(today(s).atoms[a].position[k]));
        CHECK(bits(db(s).atoms[a].force[k]) == bits(today(s).atoms[a].force[k]));
      }
  }
  const LoadTransformReport &l = loaded.sets[0].report;
  CHECK(l.applied == r.applied);
  CHECK(l.lscale == r.lscale);
  CHECK(l.eshift == r.eshift);
  CHECK(l.eshift_source == r.eshift_source);
  CHECK(l.n_dropped_energy == r.n_dropped_energy);
  CHECK(l.n_dropped_force == r.n_dropped_force);
  CHECK(r.n_dropped_energy == 1);
  CHECK(r.n_dropped_force == 1);
  CHECK(l.zero_com_force == r.zero_com_force);
  CHECK(r.zero_com_force);
  CHECK(l.eq_label == r.eq_label);
  CHECK(l.eq_volume_per_atom == r.eq_volume_per_atom);
  CHECK(l.eq_energy_per_atom == r.eq_energy_per_atom);

  CHECK(loaded.report.applied);
  CHECK(loaded.report.lscale == r.lscale);
  CHECK(loaded.report.eshift == r.eshift);
  CHECK(loaded.report.eshift_source == r.eshift_source);
}

/* Pins: a block that the run reads in no role is not read: its dataset,
 * which does not exist, is not opened. */
TEST_CASE("load_data reads no block that the run does not read",
          "[data_loader]") {
  PeriodicTable::initialize();
  const LoadedData loaded =
      load_data({block("unread", {"no_such_dataset.db"}, false, false)}, Context());
  CHECK(loaded.sets.empty());
}

/* The checks of apply_load_transforms in test_load_transforms.cpp, on
 * loaded blocks. */

/* Pins: the ESHIFT line "Nb -7 Ta -11" of a potential shifts a loaded Ta
 * structure of 2 atoms (-24 eV) by 2 x -11 eV, to -2 eV, and the reports
 * hold the Ta value alone. */
TEST_CASE("load_data applies ESHIFT pairs to a subset of their elements",
          "[data_loader][eshift]") {
  PeriodicTable::initialize();
  Datasets data;
  const std::string file = data.write(
      "ta2.db", {make_structure("Ta2", -24.0,
                                {{"Ta", Vec3d(0, 0, 0)}, {"Ta", Vec3d(1, 1, 1)}})});
  Context run;
  run.add("ESHIFT", "Nb -7 Ta -11");
  const LoadedData loaded = load_data({block("", {file}, true, false)}, run);
  REQUIRE(loaded.sets.size() == 1);
  CHECK(loaded.sets[0].structures(0).energy == Approx(-2.0).epsilon(1e-14));
  const std::map<int, double> ta{{PeriodicTable::find_by_symbol("Ta").Z, -11.0}};
  CHECK(loaded.sets[0].report.eshift == ta);
  CHECK(loaded.report.eshift == ta);
}

/* Pins: ESHIFT_ATOM then LSCALE 1.05 on a loaded block: energies shifted
 * per atom (-3 and -11 eV become 0 and +1), cell times s, forces divided by
 * s, and the Cauchy stress (eV/A^3) divided by s^3 (0.7 ->
 * 0.604686318972033, by hand). */
TEST_CASE("load_data: round trip ESHIFT_ATOM + LSCALE", "[data_loader]") {
  PeriodicTable::initialize();
  Datasets data;
  Structure four = make_structure(
      "Ti4", -11.0,
      {{"Ti", Vec3d(0, 0, 0)}, {"Ti", Vec3d(1, 0, 0)}, {"Ti", Vec3d(0, 1, 0)},
       {"Ti", Vec3d(0, 0, 1)}});
  four.atoms[0].force = Vec3d(0.5, 0.0, 0.0);
  four.stress(0, 0) = 0.7;
  const std::string file = data.write(
      "ti.db", {make_structure("Ti1", -3.0, {{"Ti", Vec3d(0, 0, 0)}}), four});

  Context run;
  run.add("LSCALE", 1.05);
  run.add("ESHIFT_ATOM", true);
  const LoadedData loaded = load_data({block("", {file}, true, false)}, run);
  REQUIRE(loaded.sets.size() == 1);
  const LoadTransformReport &report = loaded.sets[0].report;
  REQUIRE(report.applied);
  REQUIRE(report.lscale == Approx(1.05));
  REQUIRE(report.eshift_source == LoadTransformReport::EshiftSource::Atom);
  REQUIRE(report.eshift.at(ti) == Approx(-3.0));
  CHECK(loaded.report.eshift == report.eshift);

  const StructureDB &stdb = loaded.sets[0].structures;
  REQUIRE(stdb(0).energy == Approx(0.0));
  REQUIRE(stdb(1).energy == Approx(1.0));
  REQUIRE(stdb(1).cell(0, 0) == Approx(5.0 * 1.05));
  REQUIRE(stdb(1).atoms[0].force[0] == Approx(0.5 / 1.05));
  CHECK(stdb(1).stress(0, 0) == Approx(0.604686318972033).epsilon(1e-13));
  CHECK(stdb(1).stress(1, 1) == 0.0);
}

/* Pins: LSCALE 2 on a loaded block of two datasets: a cube a = 3 A
 * (V = 27 A^3) with sigma = 0.01 I eV/A^3 and sigma_xy = sigma_yx = -0.004
 * becomes a = 6 A (V = 216 A^3) with 0.00125 and -0.0005, V*sigma 0.27 eV;
 * a structure of the second dataset gets the same rule. */
TEST_CASE("load_data: LSCALE divides the stress by s^3",
          "[data_loader][lscale][stress_convention]") {
  PeriodicTable::initialize();
  Datasets data;
  Structure cube = make_structure(
      "cube", -20.0, {{"Ta", Vec3d(0, 0, 0)}, {"Ta", Vec3d(1.5, 1.5, 1.5)}},
      3.0);
  cube.stress(0, 0) = cube.stress(1, 1) = cube.stress(2, 2) = 0.01;
  cube.stress(0, 1) = cube.stress(1, 0) = -0.004;
  cube.atoms[1].force = Vec3d(0.2, -0.6, 0.0);
  Structure other = cube;
  other.label = "cube, second dataset";
  other.stress(2, 2) = -0.08;

  Context run;
  run.add("LSCALE", 2.0);
  const LoadedData loaded =
      load_data({block("", {data.write("one.db", {cube}),
                            data.write("two.db", {other})},
                       true, false)},
                run);
  REQUIRE(loaded.sets.size() == 1);
  REQUIRE(loaded.sets[0].report.applied);
  REQUIRE(loaded.sets[0].report.lscale == 2.0);
  const StructureDB &stdb = loaded.sets[0].structures;
  REQUIRE(stdb.dbidx == std::vector<size_t>{0, 1, 2});

  const Structure &st = stdb(0);
  REQUIRE(st.get_volume() == Approx(216.0).epsilon(1e-14));
  CHECK(st.energy == -20.0);
  CHECK(st.atoms[1].force[0] == Approx(0.1).epsilon(1e-14));
  CHECK(st.atoms[1].force[1] == Approx(-0.3).epsilon(1e-14));
  for (int i = 0; i < 3; ++i) {
    INFO("diagonal " << i);
    CHECK(st.stress(i, i) == Approx(0.00125).epsilon(1e-14));
    CHECK(st.get_volume() * st.stress(i, i) == Approx(0.27).epsilon(1e-13));
  }
  CHECK(st.stress(0, 1) == Approx(-0.0005).epsilon(1e-14));
  CHECK(st.stress(1, 0) == Approx(-0.0005).epsilon(1e-14));
  CHECK(st.stress(0, 2) == 0.0);
  CHECK(st.stress(1, 2) == 0.0);

  CHECK(stdb(1).stress(2, 2) == Approx(-0.01).epsilon(1e-14));
  CHECK(stdb(1).stress(0, 0) == Approx(0.00125).epsilon(1e-14));
}
