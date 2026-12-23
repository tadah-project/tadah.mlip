// SPDX-License-Identifier: LGPL-2.1-or-later
// test_fixed_core.cpp
//
// The core of a potential (CORE lines): the screened nuclear repulsion of
// Ziegler, Biersack and Littmark between r1 and r2, switched off by the
// septic step, which the fit subtracts from the data and every consumer of
// the potential adds to the model. Written out here from its published
// constants (zbl(), core()):
//
//  - tadah predict of a potential whose model gives 0 (the D2_LJ potential
//    of the LAMMPS tests with its WEIGHTS 0) and a core gives the core's
//    energy, force and stress of a dimer below r1, in the switch and 0
//    above r2; -A says that the errors are those of the data less the core;
//  - the native relaxation of a nested fit (PC_OBSERVABLE cohesive_energy)
//    evaluates the core;
//  - the nested fit of a training configuration and a validation
//    configuration subtracts the core of the training configuration from
//    the validation data as from the training data;
//  - the validation errors of a nested fit with the core, on validation
//    data of a DATA block that a VALIDATION line names and on those of a
//    validation configuration, are those of tadah predict with its
//    potential; the host of a nested fit subtracts the core once from data
//    given to it as measured, and leaves data the loaders prepared as they
//    are;
//  - a fit with the core gives the coefficients of a fit without it on the
//    data less the core;
//  - a fit through the C++ API (mlip::Trainer) subtracts the core once and
//    gives the coefficients of tadah train;
//  - every route to a fit (each train() of M_BLR and M_KRR, mlip::Trainer)
//    refuses data whose core is not that of the potential, and data less
//    a core are not saved as a dataset;
//  - tadah properties pairwise adds the core to the total and the two-body
//    curves, not to the many-body one;
//  - tadah export writes the core into the pair function of the EAM file;
//  - pair_style tadah gives the core's energy and force of the dimer, from
//    the EAM tables and from the generic kernel, and agrees with tadah
//    predict on a distorted bcc cell with the core for a linear model with
//    and without the EAM tables, a linear many-body model, BF_Polynomial2
//    (with and without RADTABLES) and a Kern_RBF model, newton on and off
//    where the model takes both (a non-linear model takes newton on alone).

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/fixed_baseline_terms.h>
#include <tadah/mlip/design_matrix/functions/basis_functions/dm_bf_linear.h>
#include <tadah/mlip/design_matrix/functions/kernels/dm_kern_linear.h>
#include <tadah/mlip/models/m_blr.h>
#include <tadah/mlip/models/m_krr.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/native_relaxer.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/models/cut_all.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/d2/d2_blip5.h>
#include <tadah/models/descriptors/dm/dm_dummy.h>
#include <tadah/models/fixed_baseline.h>

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include "nested_without_command.h"

#include <dlib/matrix.h>
#include <atom.h>
#include <domain.h>
#include <force.h>
#include <input.h>
#include <pair.h>
#include <pair_tadah.h>
#endif

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_LAMMPS_POTS_DIR
#error "TADAH_LAMMPS_POTS_DIR must name lammps/tests/tests_data/pots"
#endif

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;

/* ---- the core, written out --------------------------------------------- */

/* E(r) of ZBL and dE/dr for Zi, Zj: 14.399645 Zi Zj / r phi(r / a). */
void zbl(int Zi, int Zj, double r, double &e, double &de) {
  const double a = 0.46850 / (std::pow(Zi, 0.23) + std::pow(Zj, 0.23));
  const double c[4] = {0.18175, 0.50986, 0.28022, 0.02817};
  const double d[4] = {3.19980, 0.94229, 0.40290, 0.20162};
  double phi = 0.0, dphi = 0.0;
  for (int k = 0; k < 4; ++k) {
    phi += c[k] * std::exp(-d[k] * r / a);
    dphi -= c[k] * d[k] / a * std::exp(-d[k] * r / a);
  }
  const double k = 14.399645 * Zi * Zj;
  e = k * phi / r;
  de = k * (dphi / r - phi / (r * r));
}

/* The switched core V(r), dV/dr: S(t) = 1 - 35 t^4 + 84 t^5 - 70 t^6 +
 * 20 t^7 on t = (r - r1) / (r2 - r1). */
void core(int Zi, int Zj, double r1, double r2, double r, double &v,
          double &dv) {
  double e = 0.0, de = 0.0;
  zbl(Zi, Zj, r, e, de);
  const double t = (r - r1) / (r2 - r1);
  double s = 1.0, ds = 0.0;
  if (t >= 1.0) {
    s = 0.0;
  } else if (t > 0.0) {
    s = 1 - 35 * std::pow(t, 4) + 84 * std::pow(t, 5) - 70 * std::pow(t, 6) +
        20 * std::pow(t, 7);
    ds = (-140 * std::pow(t, 3) + 420 * std::pow(t, 4) - 420 * std::pow(t, 5) +
          140 * std::pow(t, 6)) /
         (r2 - r1);
  }
  v = s * e;
  dv = ds * e + s * de;
}

/* ---- files and runs ------------------------------------------------------ */

/* A scratch directory, the working directory, with the equations of state of
 * the tutorial of Nested Fitting, its training and its validation data.
 * Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_fixed_core_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / f);
    fs::current_path(root);
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

struct CliRun {
  int status = 0;
  std::string what, out, err;
};

/* Runs `tadah <args...>` in process, its standard output and error in files
 * of the working directory. */
CliRun run_tadah(std::vector<std::string> args) {
  args.insert(args.begin(), "tadah");
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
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
  r.out = slurp("run.stdout");
  r.err = slurp("run.stderr");
  return r;
}

void require_ok(const CliRun &r) {
  INFO("status " << r.status << "\n" << r.what << "\n" << r.out << "\n"
                 << r.err);
  REQUIRE(r.status == 0);
}

/* The predicted values of a file of tadah predict (energy.pred, force.pred,
 * stress.pred): the third column of each row after the header. */
std::vector<double> predicted(const std::string &path) {
  std::ifstream in(path);
  std::vector<double> out;
  std::string l;
  std::getline(in, l);
  while (std::getline(in, l)) {
    std::istringstream words(l);
    double i = 0, t = 0, p = 0;
    if (words >> i >> t >> p) out.push_back(p);
  }
  return out;
}

/* A structure of a dataset: an orthogonal cell and Ta atoms. */
struct Cell {
  double L[3] = {20.0, 20.0, 20.0};
  std::vector<std::array<double, 3>> x;
};

void write_dataset(const std::string &path, const std::vector<Cell> &cells) {
  std::ofstream os(path);
  os << std::setprecision(17);
  for (std::size_t s = 0; s < cells.size(); ++s) {
    const Cell &c = cells[s];
    os << "structure " << s + 1 << "\n1 1 1\n0\n";
    os << c.L[0] << " 0 0\n0 " << c.L[1] << " 0\n0 0 " << c.L[2] << "\n";
    os << "0 0 0\n0 0 0\n0 0 0\n";
    for (const auto &a : c.x)
      os << "Ta " << a[0] << " " << a[1] << " " << a[2] << " 0 0 0\n";
    os << "\n";
  }
}

/* A potential file: the lines of the potential @p name of the LAMMPS tests
 * and @p extra. */
std::string write_pot(const std::string &name, const std::string &extra,
                      const std::string &out) {
  std::ofstream(out) << slurp(fs::path(TADAH_LAMMPS_POTS_DIR) / name) << extra;
  return out;
}

/* The D2_LJ potential of the LAMMPS tests with its coefficients 0: its
 * model gives 0 everywhere. */
const char *const kZeroLJ =
    "POTENTIAL_FORMAT 1\n"
    "ATOM              Ta\n"
    "BIAS              false\n"
    "DIMER             false   0   false\n"
    "INIT2B            true\n"
    "INITMB            false\n"
    "MODEL             M_KRR   Kern_Linear\n"
    "NORM              false\n"
    "RCTYPE2B          Cut_Cos\n"
    "RCUT2B            6.5\n"
    "TYPE2B            D2_LJ   Ta   Ta\n"
    "WATOM             73\n"
    "WEIGHTS           0   0\n";

constexpr double kR1 = 1.2, kR2 = 1.6;
const char *const kDimerCore = "CORE              ZBL   Ta   Ta   1.2   1.6\n";

/* Dimers of Ta along x at these distances: below r1, in the switch, above
 * r2. */
const double kDimerR[] = {0.9, 1.1, 1.4, 1.8};

}  // namespace

TEST_CASE("tadah predict adds the core of a potential to its model",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  std::ofstream("core.tadah") << kZeroLJ << kDimerCore;
  std::ofstream("nocore.tadah") << kZeroLJ;
  std::vector<Cell> dimers;
  for (double r : kDimerR) {
    Cell c;
    c.x = {{5.0, 5.0, 5.0}, {5.0 + r, 5.0, 5.0}};
    dimers.push_back(c);
  }
  write_dataset("dimers.tadahdb", dimers);

  require_ok(run_tadah({"predict", "-p", "core.tadah", "-d", "dimers.tadahdb",
                        "-F", "-S", "-A"}));
  const std::vector<double> e = predicted("energy.pred");
  const std::vector<double> f = predicted("forces.pred");
  const std::vector<double> s = predicted("stress.pred");
  REQUIRE(e.size() == 4);
  REQUIRE(f.size() == 4 * 6);
  REQUIRE(s.size() == 4 * 6);
  for (std::size_t k = 0; k < 4; ++k) {
    const double r = kDimerR[k];
    double v = 0.0, dv = 0.0;
    core(73, 73, kR1, kR2, r, v, dv);
    INFO("r = " << r << ": V = " << v << ", dV/dr = " << dv);
    if (r >= kR2) {
      CHECK(v == 0.0);
    } else {
      CHECK(v > 0.0);
    }
    // The energy per atom, the force on each atom along x (minus the
    // gradient of the energy), and the stress xx, (1/V) dV/dr r.
    CHECK(e[k] == Approx(0.5 * v).epsilon(1e-9).margin(1e-12));
    CHECK(f[6 * k + 0] == Approx(dv).epsilon(1e-9).margin(1e-12));
    CHECK(f[6 * k + 3] == Approx(-dv).epsilon(1e-9).margin(1e-12));
    CHECK(f[6 * k + 1] == 0.0);
    CHECK(s[6 * k + 0] ==
          Approx(dv * r / 8000.0).epsilon(1e-9).margin(1e-15));
  }
  const CliRun a = run_tadah({"predict", "-p", "core.tadah", "-d",
                              "dimers.tadahdb", "-A"});
  require_ok(a);
  CHECK(a.out.find("the predictions include the core of the potential "
                   "(CORE ZBL Ta Ta 1.2 1.6): an MAE or RMSE is that of the "
                   "model against the data less the core") !=
        std::string::npos);

  // Without the core: the model alone, 0.
  require_ok(run_tadah({"predict", "-p", "nocore.tadah", "-d",
                        "dimers.tadahdb"}));
  for (double v : predicted("energy.pred")) CHECK(v == 0.0);
}

TEST_CASE("The native relaxation of a nested fit evaluates the core",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Context pot = tadah::core::CoreUserConfigParser().parse(
      std::vector<std::string>{"ATOM Ta", "BIAS false", "INIT2B true",
                               "INITMB false", "MODEL M_KRR Kern_Linear",
                               "NORM false", "RCTYPE2B Cut_Cos", "RCUT2B 6.5",
                               "TYPE2B D2_LJ Ta Ta", "WATOM 73",
                               "WEIGHTS 0 0", "FORCE true",
                               "CORE ZBL Ta Ta 1.2 1.6"});
  tadah::models::DC_Selector dcs(pot);
  tadah::mlip::DescriptorsCalc<> dc(pot, *dcs.d2b, *dcs.dmb, *dcs.c2b,
                                    *dcs.cmb);
  std::unique_ptr<tadah::mlip::DM_Function_Base> fb(
      tadah::core::factory<tadah::mlip::DM_Function_Base,
                           const tadah::core::Context &>("Kern_Linear", pot));
  std::unique_ptr<tadah::mlip::M_Tadah_Base> model(
      tadah::core::factory<tadah::mlip::M_Tadah_Base,
                           tadah::mlip::DM_Function_Base &,
                           tadah::core::Context &>("M_KRR", *fb, pot));
  tadah::mlip::Structure st;
  st.cell.set_zero();
  st.cell(0, 0) = st.cell(1, 1) = st.cell(2, 2) = 20.0;
  st.add_atom(tadah::mlip::Atom(tadah::core::Element("Ta"), 5, 5, 5, 0, 0, 0));
  st.add_atom(
      tadah::mlip::Atom(tadah::core::Element("Ta"), 6.1, 5, 5, 0, 0, 0));
  tadah::mlip::NativeRelaxer::Options opts;
  opts.box_mode = tadah::mlip::NativeRelaxer::Options::Fixed;
  opts.maxiter = 0;
  const auto res =
      tadah::mlip::NativeRelaxer().relax(st, *model, dc, pot, opts);
  double v = 0.0, dv = 0.0;
  core(73, 73, kR1, kR2, 1.1, v, dv);
  CHECK(res.final_energy == Approx(v).epsilon(1e-12));
  CHECK(res.final_fmax_atoms == Approx(std::fabs(dv)).epsilon(1e-12));
}

TEST_CASE("A fit with the core fits the model to the data less the core",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  // The pairs of the equation of state closer than 2.6 A take the core.
  const std::string core_line = "CORE       ZBL Ta Ta 2.2 2.6\n";
  const auto configuration = [](const std::string &data,
                                const std::string &extra) {
    return "INIT2B     true\n"
           "TYPE2B     D2_Blip5 6 6 Ta Ta\n"
           "RCTYPE2B   Cut_PT\n"
           "RCUT2B     5.3\n"
           "CGRID2B    LIN 6 2.4 4.4\n"
           "SGRID2B    LIN 6 1.2 1.2\n"
           "MODEL      M_BLR BF_Linear\n" +
           extra +
           "FITMODE\n"
           "    DATA\n"
           "        DBFILE  " + data + "\n"
           "    ENDDATA\n"
           "    STAGE1\n"
           "        FIT LAMBDA\n"
           "        OBJECTIVE\n"
           "            FORCE   true\n"
           "            STRESS  true\n"
           "        ENDOBJECTIVE\n"
           "    ENDSTAGE1\n"
           "ENDFITMODE\n";
  };
  // The data less the core, written as a dataset.
  {
    tadah::mlip::StructureDB stdb;
    stdb.add(std::string("ta_eos_train.tadahdb"));
    Context c = tadah::core::CoreUserConfigParser().parse(
        std::vector<std::string>{"ATOM Ta", "RCUT2B 5.3",
                                 "CORE ZBL Ta Ta 2.2 2.6"});
    const tadah::models::FixedBaseline b(c);
    double moved = 0.0;
    for (std::size_t i = 0; i < stdb.size(); ++i)
      moved += std::fabs(
          tadah::mlip::baseline_values(stdb(i), b, false, false).energy);
    REQUIRE(moved > 1.0);  // eV over the dataset: the core matters
    tadah::mlip::subtract_baseline(stdb, b);
    std::ofstream os("less_core.tadahdb");
    // A dataset holds the data as measured: data less a core are not
    // saved as they are (read back, the record of the core would be lost
    // and a fit with it would subtract it again).
    REQUIRE_THROWS_WITH(stdb(0).save(os),
                        Catch::Contains("holds its data less the core "
                                        "CORE ZBL Ta Ta 2.2 2.6") &&
                            Catch::Contains("it is not saved"));
    for (std::size_t i = 0; i < stdb.size(); ++i) {
      stdb(i).baseline.clear();  // here the data of a fit without CORE
      stdb(i).save(os);
      os << "\n";
    }
  }
  std::ofstream("with.train") << configuration("ta_eos_train.tadahdb",
                                               core_line);
  std::ofstream("without.train") << configuration("less_core.tadahdb", "");
  const CliRun with = run_tadah({"train", "-c", "with.train", "-o",
                                 "with.tadah"});
  require_ok(with);
  CHECK(with.out.find("The residuals are those of the model against the data "
                      "less the core: CORE ZBL Ta Ta 2.2 2.6.") !=
        std::string::npos);
  require_ok(run_tadah({"train", "-c", "without.train", "-o",
                        "without.tadah"}));
  const Context a = tadah::core::parse_potential_file("with.tadah");
  const Context b = tadah::core::parse_potential_file("without.tadah");
  REQUIRE(a.size("WEIGHTS") == b.size("WEIGHTS"));
  for (std::size_t k = 0; k < a.size("WEIGHTS"); ++k) {
    INFO("coefficient " << k);
    CHECK(a.get<double>("WEIGHTS", k) ==
          Approx(b.get<double>("WEIGHTS", k)).epsilon(1e-8));
  }
  // The potential records the core, and predicts the data with it: the
  // prediction of the fit without the core plus the core.
  REQUIRE(a.size("CORE") == 5);
  CHECK(slurp("with.tadah").find("CORE") != std::string::npos);
  require_ok(run_tadah({"predict", "-p", "with.tadah", "-d",
                        "ta_eos_train.tadahdb", "-o", "with.pred"}));
  const std::vector<double> ea = predicted("with.pred");
  require_ok(run_tadah({"predict", "-p", "without.tadah", "-d",
                        "ta_eos_train.tadahdb", "-o", "without.pred"}));
  const std::vector<double> eb = predicted("without.pred");
  tadah::mlip::StructureDB stdb;
  stdb.add(std::string("ta_eos_train.tadahdb"));
  const tadah::models::FixedBaseline core_of_a(a);
  REQUIRE(ea.size() == stdb.size());
  REQUIRE(eb.size() == stdb.size());
  for (std::size_t i = 0; i < stdb.size(); ++i) {
    const double c =
        tadah::mlip::baseline_values(stdb(i), core_of_a, false, false).energy /
        static_cast<double>(stdb(i).natoms());
    CHECK(ea[i] == Approx(eb[i] + c).epsilon(1e-8).margin(1e-9));
  }
}

TEST_CASE("A fit through the C++ API subtracts the core once, as tadah "
          "train does",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  // A plain fit of fixed LAMBDA with the core, by tadah train.
  std::ofstream("fixed.train")
      << "INIT2B     true\n"
         "TYPE2B     D2_Blip5 6 6 Ta Ta\n"
         "RCTYPE2B   Cut_PT\n"
         "RCUT2B     5.3\n"
         "CGRID2B    LIN 6 2.4 4.4\n"
         "SGRID2B    LIN 6 1.2 1.2\n"
         "MODEL      M_BLR BF_Linear\n"
         "CORE       ZBL Ta Ta 2.2 2.6\n"
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE  ta_eos_train.tadahdb\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        OBJECTIVE\n"
         "            FORCE   true\n"
         "            STRESS  true\n"
         "            LAMBDA  1e-6\n"
         "        ENDOBJECTIVE\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
  require_ok(run_tadah({"train", "-c", "fixed.train", "-o", "fixed.tadah"}));
  const Context cli = tadah::core::parse_potential_file("fixed.tadah");
  REQUIRE(cli.size("CORE") == 5);

  // The same fit by mlip::Trainer: the potential's key lines (its CORE
  // line among them; the Trainer leaves out its WEIGHTS) and the settings
  // of the stage.
  std::vector<std::string> lines;
  {
    std::ifstream in("fixed.tadah");
    for (std::string l; std::getline(in, l);)
      if (!l.empty() && l[0] != '#') lines.push_back(l);
  }
  for (const char *l : {"FORCE true", "STRESS true", "LAMBDA 1e-6"})
    lines.push_back(l);
  const auto weights_of = [](const Context &c) {
    std::vector<double> w;
    for (std::size_t k = 0; k < c.size("WEIGHTS"); ++k)
      w.push_back(c.get<double>("WEIGHTS", k));
    return w;
  };
  const auto api_fit = [&](bool constant) {
    Context c = tadah::core::CoreUserConfigParser().parse(lines);
    tadah::mlip::memory::MLIPWorkspaceManager ws;
    tadah::mlip::Trainer tr(c, ws);
    tadah::mlip::StructureDB stdb;
    stdb.add(std::string("ta_eos_train.tadahdb"));
    if (constant) {
      tadah::mlip::NNFinder().calc(stdb, tr.context);
      tr.train(static_cast<const tadah::mlip::StructureDB &>(stdb));
      // The data given are left as they are.
      CHECK(stdb(0).baseline.empty());
    } else {
      tr.train(stdb);
      CHECK(stdb(0).baseline == tr.core.text());
      CHECK(!stdb(0).baseline.empty());
      // A second fit of the same data, which hold the data less the core
      // now, subtracts nothing more.
      const std::vector<double> first = weights_of(tr.get_param_file());
      Context c2 = tadah::core::CoreUserConfigParser().parse(lines);
      tadah::mlip::Trainer tr2(c2, ws);
      tr2.train(stdb);
      const std::vector<double> second = weights_of(tr2.get_param_file());
      REQUIRE(first.size() == second.size());
      for (std::size_t k = 0; k < first.size(); ++k)
        CHECK(second[k] == Approx(first[k]).epsilon(1e-12));
    }
    return weights_of(tr.get_param_file());
  };
  const std::vector<double> expected = weights_of(cli);
  for (const bool constant : {false, true}) {
    const std::vector<double> api = api_fit(constant);
    REQUIRE(api.size() == expected.size());
    for (std::size_t k = 0; k < api.size(); ++k) {
      INFO((constant ? "const data" : "data") << ", coefficient " << k);
      CHECK(api[k] == Approx(expected[k]).epsilon(1e-8));
    }
  }
}

TEST_CASE("Every route to a fit refuses data whose core is not that of "
          "the potential",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  // The configuration of the API example (examples/API/ex_1): a model
  // built and trained through its own train(), here with and without a
  // core.
  const std::vector<std::string> base = {
      "ATOM Ta",          "INIT2B true",
      "TYPE2B D2_Blip5 4 4 Ta Ta", "RCTYPE2B Cut_Poly7",
      "RCUT2B 5.0",       "SGRID2B GEOM 4 0.15 1.5",
      "CGRID2B LIN 4 1.0 5.0",     "FORCE false",
      "STRESS true",      "LAMBDA 1e-8",
      "BIAS true",        "NORM false"};
  const auto context = [&](const std::string &model, const char *core) {
    std::vector<std::string> lines = base;
    lines.push_back("MODEL " + model);
    if (core) lines.push_back(std::string("CORE ") + core);
    return tadah::core::CoreUserConfigParser().parse(lines);
  };
  using DC = tadah::mlip::DescriptorsCalc<tadah::models::D2_Blip5,
                                          tadah::models::DM_Dummy,
                                          tadah::models::Cut_Poly7,
                                          tadah::models::Cut_Dummy>;
  using BLR = tadah::mlip::M_BLR<tadah::mlip::DM_BF_Linear>;
  using KRR = tadah::mlip::M_KRR<tadah::mlip::DM_Kern_Linear>;
  const auto data = [&]() {
    tadah::mlip::StructureDB stdb;
    stdb.add(std::string("ta_eos_train.tadahdb"));
    Context c = context("M_BLR BF_Linear", nullptr);
    tadah::mlip::NNFinder().calc(stdb, c);
    return stdb;
  };
  // The fit of a context through each train() of M_BLR and M_KRR: "" when
  // it fits, its message when it refuses.
  const auto fits = [&](const char *core, const tadah::mlip::StructureDB &stdb) {
    std::vector<std::string> said;
    for (const char *m : {"M_BLR BF_Linear", "M_KRR Kern_Linear"})
      for (const bool from_descriptors : {false, true}) {
        Context c = context(m, core);
        DC dc(c);
        try {
          const bool blr = std::string(m).rfind("M_BLR", 0) == 0;
          std::unique_ptr<tadah::mlip::M_Tadah_Base> model;
          if (blr) model = std::make_unique<BLR>(c);
          else model = std::make_unique<KRR>(c);
          if (from_descriptors) {
            tadah::mlip::StDescriptorsDB st = dc.calc(stdb);
            model->train(st, stdb);
          } else {
            model->train(stdb, dc);
          }
          said.push_back("");
        } catch (const std::exception &e) {
          said.push_back(e.what());
        }
      }
    return said;
  };
  const char *core = "ZBL Ta Ta 2.2 2.6";
  const tadah::mlip::StructureDB measured = data();
  tadah::mlip::StructureDB less = data();
  {
    Context c = context("M_BLR BF_Linear", core);
    tadah::mlip::subtract_baseline(less, tadah::models::FixedBaseline(c));
  }
  REQUIRE(less(0).baseline == "CORE ZBL Ta Ta 2.2 2.6");
  // Saved to a file of its own, data less the core are refused before
  // the file is written.
  CHECK_THROWS_WITH(less(0).save(std::string("less.tadahdb")),
                    Catch::Contains("it is not saved"));
  CHECK(!fs::exists("less.tadahdb"));

  // Without CORE the data as measured fit, as in the API example.
  for (const std::string &s : fits(nullptr, measured)) CHECK(s.empty());
  // With CORE the data less the core fit; the data as measured are
  // refused, naming the route that subtracts the core.
  for (const std::string &s : fits(core, less)) CHECK(s.empty());
  for (const std::string &s : fits(core, measured)) {
    CHECK_THAT(s, Catch::Contains("::train: structure '") &&
                      Catch::Contains("holds the data as measured") &&
                      Catch::Contains("mlip::Trainer::train subtracts it"));
  }
  // Data less one core are refused by a fit without CORE and by a fit with
  // another core.
  for (const std::string &s : fits(nullptr, less))
    CHECK_THAT(s, Catch::Contains("holds its data less the core CORE ZBL Ta "
                                  "Ta 2.2 2.6") &&
                      Catch::Contains("without CORE lines"));
  const std::string other =
      tadah::models::FixedBaseline(context("M_BLR BF_Linear",
                                           "ZBL Ta Ta 2.0 2.6"))
          .text();
  for (const std::string &s : fits("ZBL Ta Ta 2.0 2.6", less))
    CHECK_THAT(s, Catch::Contains("holds its data less the core CORE ZBL Ta "
                                  "Ta 2.2 2.6, not less " + other));

  // mlip::Trainer, which subtracts the core of its potential, refuses
  // without CORE the data less a core, given or constant.
  {
    Context c = context("M_BLR BF_Linear", nullptr);
    tadah::mlip::memory::MLIPWorkspaceManager ws;
    tadah::mlip::Trainer tr(c, ws);
    CHECK(!tadah::mlip::holds_data_less(less, tr.core));
    CHECK(tadah::mlip::holds_data_less(measured, tr.core));
    tadah::mlip::StructureDB given = less;
    CHECK_THROWS_WITH(tr.train(given),
                      Catch::Contains("without CORE lines"));
    CHECK_THROWS_WITH(tr.train(less), Catch::Contains("without CORE lines"));
  }
}

TEST_CASE("tadah properties pairwise adds the core to the total and the "
          "two-body curves",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  const double r1 = 1.6, r2 = 2.4;
  write_pot("ta_quickstart_blip_env.tadah",
            "CORE              ZBL   Ta   Ta   1.6   2.4\n", "core.tadah");
  write_pot("ta_quickstart_blip_env.tadah", "", "nocore.tadah");
  // The blocks of the output: per block (Total, Two-body, Many-body) the
  // rows r, energy of the pair, force on the second atom along r.
  const auto blocks = [](const std::string &file) {
    std::vector<std::vector<std::array<double, 3>>> out;
    std::ifstream in(file);
    for (std::string l; std::getline(in, l);) {
      if (l.rfind("# ", 0) == 0 && l.find("potential") != std::string::npos) {
        out.emplace_back();
        continue;
      }
      std::istringstream words(l);
      std::array<double, 3> row{};
      if (!out.empty() && words >> row[0] >> row[1] >> row[2])
        out.back().push_back(row);
    }
    return out;
  };
  for (const char *p : {"core", "nocore"})
    require_ok(run_tadah({"properties", "pairwise", "--potential",
                          std::string(p) + ".tadah", "--range", "1.0", "2.6",
                          "17", "--atompair", "Ta", "Ta", "--bondenergy",
                          "--force", "--numeric", "15", "--outfile",
                          std::string(p) + ".dat"}));
  const auto with = blocks("core.dat");
  const auto without = blocks("nocore.dat");
  REQUIRE(with.size() == 3);
  REQUIRE(without.size() == 3);
  int inside = 0;
  for (std::size_t b = 0; b < 3; ++b) {
    REQUIRE(with[b].size() == 17);
    REQUIRE(without[b].size() == 17);
    for (std::size_t k = 0; k < 17; ++k) {
      const double r = with[b][k][0];
      double v = 0.0, dv = 0.0;
      // The many-body curve (block 2) holds no pair term.
      if (b < 2) core(73, 73, r1, r2, r, v, dv);
      INFO("block " << b << ", r = " << r);
      CHECK(with[b][k][1] - without[b][k][1] ==
            Approx(v).epsilon(1e-9).margin(1e-9));
      CHECK(with[b][k][2] - without[b][k][2] ==
            Approx(-dv).epsilon(1e-9).margin(1e-9));
      inside += v > 0.0;
    }
  }
  CHECK(inside > 10);
}

TEST_CASE("tadah export writes the core into the pair function",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  const std::string core_line = "CORE              ZBL   Ta   Ta   1.2   1.6\n";
  write_pot("ta_lj_cutcos.tadah", core_line, "core.tadah");
  write_pot("ta_lj_cutcos.tadah", "", "nocore.tadah");
  for (const char *p : {"core", "nocore"})
    require_ok(run_tadah({"export", "-p", std::string(p) + ".tadah", "-o",
                          std::string(p) + ".eam", "--nr", "2001", "--nrho",
                          "5", "--rhomax", "1", "--lattice", "bcc", "3.3"}));
  // The numbers of a setfl file of one element after its fifth line: the
  // line of the element (4 values), F (Nrho), rho (Nr), then r phi (Nr).
  const auto z2r = [](const std::string &file, double &dr) {
    std::ifstream in(file);
    std::string l;
    for (int k = 0; k < 4; ++k) std::getline(in, l);
    int nrho = 0, nr = 0;
    double drho = 0.0, rc = 0.0;
    in >> nrho >> drho >> nr >> dr >> rc;
    std::string w;
    for (int k = 0; k < 4; ++k) in >> w;
    std::vector<double> v;
    for (double x; in >> x;) v.push_back(x);
    REQUIRE(v.size() == static_cast<std::size_t>(nrho + 2 * nr));
    return std::vector<double>(v.begin() + nrho + nr, v.end());
  };
  double dr = 0.0, dr0 = 0.0;
  const std::vector<double> with = z2r("core.eam", dr);
  const std::vector<double> without = z2r("nocore.eam", dr0);
  REQUIRE(dr == dr0);
  int inside = 0;
  for (std::size_t k = 1; k + 1 < with.size(); ++k) {
    const double r = k * dr;
    double v = 0.0, dv = 0.0;
    core(73, 73, kR1, kR2, r, v, dv);
    INFO("r = " << r);
    CHECK(with[k] - without[k] ==
          Approx(r * v).epsilon(1e-9).margin(1e-9 * std::fabs(with[k])));
    inside += v > 0.0;
  }
  CHECK(inside > 100);
}

TEST_CASE("A DIMER potential takes no core",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Context c = tadah::core::CoreUserConfigParser().parse(
      std::vector<std::string>{"ATOM Ta", "RCUT2B 5", "DIMER true 1.1 true",
                               "CORE ZBL Ta Ta 0.5 0.8"});
  std::string what;
  try {
    tadah::models::FixedBaseline b(c);
  } catch (const std::runtime_error &e) {
    what = e.what();
  }
  CHECK(what.find("DIMER true") != std::string::npos);
}

#ifdef TADAH_ENABLE_SOLVERS
namespace {

using LMPPtr = LammpsRunner::LMPPtr;

void ok(const LMPPtr &lmp, const std::string &line) {
  std::string what;
  try {
    lmp->input->one(line);
  } catch (const std::exception &e) {
    what = e.what();
  }
  INFO("LAMMPS: '" << line << "'");
  REQUIRE(what == "");
}

LMPPtr lammps(bool newton) {
  LMPPtr lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"});
  REQUIRE(lmp != nullptr);
  ok(lmp, newton ? "newton on" : "newton off");
  ok(lmp, "units metal");
  ok(lmp, "atom_style atomic");
  ok(lmp, "atom_modify map array sort 0 0.0");
  ok(lmp, "boundary p p p");
  return lmp;
}

/* `run 0` with the energy and the virial computed. */
void run0(const LMPPtr &lmp) {
  ok(lmp, "compute p all pressure NULL virial");
  ok(lmp, "thermo_style custom step pe c_p[1]");
  ok(lmp, "run 0");
}

tadah::LammpsTadah *potential_of(const LMPPtr &lmp) {
  auto *pt = dynamic_cast<LAMMPS_NS::PairTadah *>(lmp->force->pair);
  REQUIRE(pt != nullptr);
  REQUIRE(pt->lammps_tadah() != nullptr);
  return pt->lammps_tadah();
}

}  // namespace

TEST_CASE("pair_style tadah adds the core to the model, from the EAM tables "
          "and from the generic kernel",
          "[fixed_core][lammps]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  for (const bool eamfast : {true, false}) {
    std::ofstream("core.tadah")
        << kZeroLJ << kDimerCore << (eamfast ? "" : "EAMFAST false\n");
    for (double r : kDimerR) {
      LMPPtr lmp = lammps(true);
      ok(lmp, "region box block 0 20 0 20 0 20");
      ok(lmp, "create_box 1 box");
      ok(lmp, "create_atoms 1 single 5 5 5 units box");
      std::ostringstream at;
      at << std::setprecision(17) << "create_atoms 1 single " << 5.0 + r
         << " 5 5 units box";
      ok(lmp, at.str());
      ok(lmp, "mass 1 180.94788");
      ok(lmp, "pair_style tadah");
      ok(lmp, "pair_coeff * * core.tadah Ta");
      CHECK(potential_of(lmp)->eam_fast == eamfast);
      run0(lmp);
      double v = 0.0, dv = 0.0;
      core(73, 73, kR1, kR2, r, v, dv);
      INFO("EAMFAST " << eamfast << ", r = " << r);
      CHECK(lmp->force->pair->eng_vdwl == Approx(v).epsilon(1e-9).margin(1e-12));
      const int i2 = lmp->atom->map(2);
      CHECK(lmp->atom->f[i2][0] == Approx(-dv).epsilon(1e-9).margin(1e-12));
    }
  }
}

TEST_CASE("pair_style tadah and tadah predict agree on a potential with a "
          "core",
          "[fixed_core][lammps]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  // Nearest neighbours of bcc Ta at 3.30 A, 2.86 A apart, and second ones,
  // 3.30 A apart, each moved by up to 0.05 A, straddle r1 and r2.
  const std::string core_line = "CORE              ZBL   Ta   Ta   2.9   3.3\n";
  // A potential of the LAMMPS tests with the core and the lines extra, or
  // one written here (a file of the scratch directory).
  struct Case {
    std::string name, file, extra;
    bool eamfast, linear;
  };
  const std::string krr =
      "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_Blip 3 3 Ta Ta\nCGRID2B 2.8 3.5 4.2\nSGRID2B 2.0 2.0 2.0\n"
      "RCTYPE2B Cut_Cos\nRCUT2B 5.0\nBIAS false\nNORM false\n"
      "MODEL M_KRR Kern_RBF\nMPARAMS 1.0\nSBASIS 2\n"
      "BASIS 1 0 0 0.75 1.06 0.49\nWEIGHTS 0.5 -0.25\n";
  std::ofstream("krr.tadah") << krr << core_line;
  // BF_Polynomial2 on D2_Blip5 17, whose radial functions the tables of
  // RADTABLES certify, with smooth weights of either sign.
  std::ostringstream radtables;
  radtables.precision(17);
  radtables << "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1\nBIAS false\n"
               "INIT2B true\nINITMB false\nNORM false\nRCTYPE2B Cut_Poly\n"
               "RCUT2B 6.70800157986389678\nTYPE2B D2_Blip5 17 17 Ta Ta\n"
               "CGRID2B 2 2.25 2.5 2.75 3 3.25 3.5 3.75 4 4.25 4.5 4.75 5 "
               "5.25 5.5 5.75 6\n"
               "SGRID2B 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3\n"
               "MODEL M_BLR BF_Polynomial2\nRADTABLES true\nWEIGHTS";
  for (int b = 0; b < 17 * 18 / 2; ++b)
    radtables << " " << 0.004 * std::sin(0.7 * b + 0.3);
  std::ofstream("radtables.tadah") << radtables.str() << "\n" << core_line;
  const std::vector<Case> cases = {
      {"linear two-body, EAM tables", "ta_lj_cutcos.tadah", "", true, true},
      {"linear two-body, generic kernel", "ta_lj_cutcos.tadah",
       "EAMFAST false\n", false, true},
      {"linear EAM form, EAM tables", "ta_ream_blip5.tadah", "", true, true},
      {"linear many-body, generic kernel", "ta_quickstart_blip_env.tadah", "",
       false, true},
      {"BF_Polynomial2", "ta_poly2_blip_env.tadah", "", false, false},
      {"BF_Polynomial2, RADTABLES", "radtables.tadah", "", false, false},
      {"Kern_RBF", "krr.tadah", "", false, false},
  };
  for (const Case &c : cases) {
    const std::string pot =
        fs::exists(c.file)
            ? c.file
            : write_pot(c.file, core_line + c.extra, "pot.tadah");
    for (const bool newton : {true, false}) {
      if (!newton && !c.linear) continue;  // newton on alone
      INFO(c.name << ", newton " << (newton ? "on" : "off"));
      LMPPtr lmp = lammps(newton);
      ok(lmp, "lattice bcc 3.30");
      ok(lmp, "region box block 0 3 0 3 0 3");
      ok(lmp, "create_box 1 box");
      ok(lmp, "create_atoms 1 box");
      ok(lmp, "displace_atoms all random 0.05 0.05 0.05 4711 units box");
      ok(lmp, "mass 1 180.94788");
      ok(lmp, "pair_style tadah");
      ok(lmp, "pair_coeff * * " + pot + " Ta");
      REQUIRE(potential_of(lmp)->eam_fast == c.eamfast);
      run0(lmp);
      // The cell as a dataset, the atoms in the order of their IDs.
      const int n = lmp->atom->natoms;
      Cell cell;
      cell.L[0] = lmp->domain->xprd;
      cell.L[1] = lmp->domain->yprd;
      cell.L[2] = lmp->domain->zprd;
      for (int id = 1; id <= n; ++id) {
        const int i = lmp->atom->map(id);
        cell.x.push_back({lmp->atom->x[i][0], lmp->atom->x[i][1],
                          lmp->atom->x[i][2]});
      }
      write_dataset("cell.tadahdb", {cell});
      require_ok(run_tadah({"predict", "-p", pot, "-d", "cell.tadahdb", "-F",
                            "-S", "--numeric", "17"}));
      const std::vector<double> e = predicted("energy.pred");
      const std::vector<double> f = predicted("forces.pred");
      const std::vector<double> s = predicted("stress.pred");
      REQUIRE(e.size() == 1);
      REQUIRE(f.size() == static_cast<std::size_t>(3 * n));
      REQUIRE(s.size() == 6);
      const double pe = lmp->force->pair->eng_vdwl;
      CHECK(e[0] * n == Approx(pe).epsilon(1e-9));
      double fscale = 0.0;
      for (double x : f) fscale = std::max(fscale, std::fabs(x));
      for (int id = 1; id <= n; ++id) {
        const int i = lmp->atom->map(id);
        for (int k = 0; k < 3; ++k)
          CHECK(lmp->atom->f[i][k] ==
                Approx(f[3 * (id - 1) + k]).margin(1e-8 * fscale));
      }
      // The stress xx, yy, zz, xy, xz, yz of tadah predict (rows xx, xy,
      // xz, yy, yz, zz) is minus the virial of LAMMPS over the volume.
      const double V = cell.L[0] * cell.L[1] * cell.L[2];
      const double *w = lmp->force->pair->virial;
      const double stress[6] = {s[0], s[3], s[5], s[1], s[2], s[4]};
      double sscale = 0.0;
      for (double x : stress) sscale = std::max(sscale, std::fabs(x));
      for (int k = 0; k < 6; ++k)
        CHECK(-w[k] / V == Approx(stress[k]).margin(1e-8 * sscale));
    }
  }
}

TEST_CASE("The nested fit of a training and a validation configuration "
          "subtracts the core from the validation data too",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  // The validation data are the training data: less the core, both sets
  // hold the same energies, forces and stresses.
  std::ofstream("config.val") << "DBFILE ta_eos_train.tadahdb\n";
  std::ofstream("config.hpo") << "OPTIMIZER\nLIB DLIB\nALGO BFGS\n"
                                 "MAXEVAL 1\nENDOPTIMIZER\nLOSS L2\n"
                                 "FAILSCORE 1e16\nPC_ERMSE 0 1\n"
                                 "OPTIM RCUT2B (1) 5.0 5.5\n";
  Context ctx = tadah::core::CoreUserConfigParser().parse(
      std::vector<std::string>{
          "DBFILE ta_eos_train.tadahdb", "ATOM Ta", "WATOM 73",
          "MODEL M_BLR BF_Linear", "BIAS false", "NORM false", "LAMBDA 1e-3",
          "FORCE true", "STRESS true", "INIT2B true",
          "TYPE2B D2_Blip5 6 6 Ta Ta", "RCTYPE2B Cut_PT", "RCUT2B 5.3",
          "CGRID2B LIN 6 2.4 4.4", "SGRID2B LIN 6 1.2 1.2",
          "CORE ZBL Ta Ta 2.2 2.6", "HPOTARGET config.hpo",
          "VALIDATION config.val"});
  tadah::solvers::NFPTargets trg(ctx, "config.hpo");
  const tadah::mlip::fit::LoadedData data =
      tadah::solvers::load_nfp_data(ctx, trg, "config.val");
  const tadah::mlip::StructureDB *train = nullptr, *val = nullptr;
  for (const tadah::mlip::fit::LoadedSet &set : data.sets)
    (set.role == tadah::mlip::fit::DataRole::Validation ? val : train) =
        &set.structures;
  REQUIRE(train != nullptr);
  REQUIRE(val != nullptr);
  REQUIRE(val->size() == train->size());
  // The pairs of the equation of state closer than 2.6 A take the core.
  tadah::mlip::StructureDB raw;
  raw.add(std::string("ta_eos_train.tadahdb"));
  REQUIRE(raw.size() == val->size());
  double moved = 0.0;
  for (std::size_t i = 0; i < val->size(); ++i) {
    INFO("structure " << i);
    const tadah::mlip::Structure &v = (*val)(i), &t = (*train)(i);
    CHECK(v.baseline == t.baseline);
    CHECK(v.energy == Approx(t.energy).epsilon(1e-12).margin(1e-12));
    for (std::size_t a = 0; a < v.natoms(); ++a)
      for (int k = 0; k < 3; ++k)
        CHECK(v.atoms[a].force(k) ==
              Approx(t.atoms[a].force(k)).epsilon(1e-12).margin(1e-12));
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c)
        CHECK(v.stress(r, c) ==
              Approx(t.stress(r, c)).epsilon(1e-12).margin(1e-12));
    moved += std::fabs(v.energy - raw(i).energy);
  }
  CHECK(moved > 1.0);  // eV over the dataset: the core was subtracted
}


namespace {

/* The model of the nested fits below, on the equations of state of the
 * tutorial: a pair term and the core of Ta below 2.6 A, which the pairs of
 * the compressed cells of the training and the validation data reach. */
const char *const kNestedModel =
    "ATOM Ta\nWATOM 73\nINIT2B true\nTYPE2B D2_Blip5 6 6 Ta Ta\n"
    "RCTYPE2B Cut_PT\nRCUT2B 5.3\nCGRID2B LIN 6 2.4 4.4\n"
    "SGRID2B LIN 6 1.2 1.2\nBIAS false\nNORM false\n"
    "CORE ZBL Ta Ta 2.2 2.6\nMODEL M_BLR BF_Linear\n";

/* The values of the last row of the table @p path of a nested fit, by the
 * title of their column. */
std::map<std::string, double> last_row(const std::string &path) {
  std::ifstream in(path);
  std::string head, l, last;
  std::getline(in, head);
  while (std::getline(in, l))
    if (!l.empty() && l[0] != '#') last = l;
  std::istringstream titles(head), values(last);
  std::map<std::string, double> row;
  std::string title;
  double v = 0.0;
  while (titles >> title && values >> v) row[title] = v;
  return row;
}

/* The column All of the RMSE rows of the output @p out of tadah predict
 * -A, by the words before RMSE (Energy, Force, Stress). */
std::map<std::string, double> predict_rmse(const std::string &out) {
  std::map<std::string, double> rmse;
  std::istringstream in(out);
  std::string l;
  while (std::getline(in, l)) {
    const std::size_t at = l.find(" RMSE (");
    if (at == std::string::npos) continue;
    const std::size_t unit = l.find(')', at);
    double v = 0.0;
    if (unit != std::string::npos &&
        std::istringstream(l.substr(unit + 1)) >> v)
      rmse[l.substr(0, at)] = v;
  }
  return rmse;
}

}  // namespace

/* The validation errors that a nested fit with a core gives its best
 * candidate (ERMSE[1], FRMSE[1] and SRMSE_GPA[1] of stage2_best_stats.tadah)
 * are those of tadah predict with the potential of that candidate on the
 * validation data, which adds the core to the model: on validation data of a DATA
 * block that a VALIDATION line names, and on those of a validation
 * configuration of the three files. The errors of the model alone against
 * the data as measured, the core counted as an error, differ. */
TEST_CASE("The validation errors of a nested fit with the core are those of "
          "tadah predict with its potential",
          "[fixed_core]") {
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  std::string pot;
  SECTION("validation data of a DATA block that a VALIDATION line names") {
    std::ofstream("model.arch") << kNestedModel;
    std::ofstream("nested.train")
        << "CONFIG model.arch\nFITMODE\n    STRATEGY NFP\n    WORKERS 1\n"
           "    DATA\n        ID train\n"
           "        DBFILE ta_eos_train.tadahdb\n    ENDDATA\n"
           "    DATA\n        ID val\n"
           "        DBFILE ta_eos_val.tadahdb\n    ENDDATA\n"
           "    STAGE1\n        TRAINING train\n        OBJECTIVE\n"
           "            LAMBDA 1e-3\n            FORCE true\n"
           "            STRESS true\n        ENDOBJECTIVE\n    ENDSTAGE1\n"
           "    STAGE2\n        VALIDATION val\n"
           "        FIT RCUT2B (1) 5.0 5.5\n        OBJECTIVE\n"
           "            PC_ERMSE 0 1\n            PC_FRMSE 0 1\n"
           "            PC_SRMSE_GPA 0 1\n        ENDOBJECTIVE\n"
           "        SOLVER\n            LIB TADAH\n            ALGO GRID\n"
           "            PARAM GRID_POINTS 2\n        ENDSOLVER\n"
           "    ENDSTAGE2\nENDFITMODE\n";
    require_ok(run_tadah({"train", "-c", "nested.train", "-v", "0"}));
    pot = "pot_nfp.tadah";
  }
  SECTION("validation data of a validation configuration") {
    std::ofstream("config.train")
        << "DBFILE ta_eos_train.tadahdb\n" << kNestedModel
        << "LAMBDA 1e-3\nFORCE true\nSTRESS true\n";
    std::ofstream("config.val") << "DBFILE ta_eos_val.tadahdb\n";
    std::ofstream("config.hpo")
        << "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 1\nENDOPTIMIZER\n"
           "LOSS L2\nFAILSCORE 1e16\nPC_ERMSE 0 1\nPC_FRMSE 0 1\n"
           "PC_SRMSE_GPA 0 1\nOPTIM RCUT2B (1) 5.0 5.5\n";
    tadah_tests::fit_three_files("config.train", "config.hpo", "config.val",
                                 {{"VERBOSE", {"0"}}});
    pot = "best_pot.tadah";
  }
  const std::map<std::string, double> fit = last_row("stage2_best_stats.tadah");
  INFO(slurp("stage2_best_stats.tadah"));
  REQUIRE(fit.count("ERMSE[1]") == 1);
  REQUIRE(fit.count("FRMSE[1]") == 1);
  REQUIRE(fit.count("SRMSE_GPA[1]") == 1);

  const CliRun p = run_tadah({"predict", "-p", pot, "-d",
                              "ta_eos_val.tadahdb", "-F", "-S", "-A"});
  require_ok(p);
  const std::map<std::string, double> predict = predict_rmse(p.out);
  INFO(p.out);
  REQUIRE(predict.size() == 3);
  CHECK(fit.at("ERMSE[1]") == Approx(predict.at("Energy")).epsilon(1e-5));
  CHECK(fit.at("FRMSE[1]") == Approx(predict.at("Force")).epsilon(1e-5));
  CHECK(fit.at("SRMSE_GPA[1]") == Approx(predict.at("Stress")).epsilon(1e-5));

  // The model alone, its potential without the core, against the data as
  // measured: each error counts the core.
  {
    std::istringstream in(slurp(pot));
    std::ofstream out("model_only.tadah");
    std::string l;
    while (std::getline(in, l))
      if (l.rfind("CORE", 0) != 0) out << l << "\n";
  }
  const CliRun m = run_tadah({"predict", "-p", "model_only.tadah", "-d",
                              "ta_eos_val.tadahdb", "-F", "-S", "-A"});
  require_ok(m);
  const std::map<std::string, double> model = predict_rmse(m.out);
  INFO(m.out);
  REQUIRE(model.size() == 3);
  CHECK(model.at("Energy") > 2.0 * predict.at("Energy"));
  CHECK(model.at("Stress") > 2.0 * predict.at("Stress"));
}

/* The host of a nested fit (solvers::NFP_Host) holds its training and
 * validation data less the core of its configuration: data given to it as
 * measured have the core subtracted, as the loaders subtract it
 * (load_nfp_data), and data the loaders prepared are left as they are,
 * the core subtracted once. Before the fix: the host kept validation data
 * given as measured as they were, and each evaluation compared its model
 * alone with them, the core counted as an error. */
TEST_CASE("The host of a nested fit subtracts the core once from data given "
          "to it as measured",
          "[fixed_core]") {
  using Host = tadah::solvers::NFP_Host<dlib::matrix<double, 0, 1>,
                                        ::LammpsRunner>;
  tadah::core::PeriodicTable::initialize();
  Scratch scratch;
  std::ofstream("config.val") << "DBFILE ta_eos_val.tadahdb\n";
  std::ofstream("config.hpo") << "OPTIMIZER\nLIB DLIB\nALGO BFGS\n"
                                 "MAXEVAL 1\nENDOPTIMIZER\nLOSS L2\n"
                                 "FAILSCORE 1e16\nPC_ERMSE 0 1\n"
                                 "OPTIM RCUT2B (1) 5.0 5.5\n";
  std::vector<std::string> lines{"DBFILE ta_eos_train.tadahdb",
                                 "HPOTARGET config.hpo",
                                 "VALIDATION config.val", "LAMBDA 1e-3",
                                 "FORCE true", "STRESS true"};
  {
    std::istringstream model(kNestedModel);
    std::string l;
    while (std::getline(model, l)) lines.push_back(l);
  }
  const Context ctx = tadah::core::CoreUserConfigParser().parse(lines);
  const tadah::models::FixedBaseline core(ctx);
  REQUIRE(!core.empty());

  // The data as the loader prepares them, less the core.
  Context load_ctx = ctx;
  tadah::solvers::NFPTargets load_trg(load_ctx, "config.hpo");
  const tadah::mlip::fit::LoadedData loaded =
      tadah::solvers::load_nfp_data(load_ctx, load_trg, "config.val");
  // The same data as measured: each set read from its datasets.
  tadah::mlip::fit::LoadedData measured = loaded;
  for (tadah::mlip::fit::LoadedSet &set : measured.sets) {
    tadah::mlip::StructureDB db;
    for (const std::string &file : set.dbfile) {
      db.dbidx.push_back(db.size());
      db.add(file);
    }
    db.dbidx.push_back(db.size());
    REQUIRE(db.size() == set.structures.size());
    set.structures = db;
  }
  // The core moves the energies of the compressed cells of each set.
  for (std::size_t s = 0; s < loaded.sets.size(); ++s) {
    double moved = 0.0;
    for (std::size_t i = 0; i < loaded.sets[s].structures.size(); ++i)
      moved += std::fabs(measured.sets[s].structures(i).energy -
                         loaded.sets[s].structures(i).energy);
    CHECK(moved > 1.0);  // eV over the set
  }

  /* The data of a host built on @p data against those of the loader: the
   * same values, each structure marked with the core. */
  auto check_host = [&](const tadah::mlip::fit::LoadedData &data) {
    Context host_ctx = ctx;
    tadah::solvers::NFPTargets trg(host_ctx, "config.hpo");
    Host host(host_ctx, trg, data, tadah::solvers::HostPurpose::Check);
    for (const tadah::mlip::fit::LoadedSet &set : loaded.sets) {
      const bool val = set.role == tadah::mlip::fit::DataRole::Validation;
      const tadah::mlip::StructureDB &held =
          val ? host.val_stdb() : host.train_stdb();
      REQUIRE(held.size() == set.structures.size());
      for (std::size_t i = 0; i < held.size(); ++i) {
        INFO((val ? "validation" : "training") << " structure " << i);
        const tadah::mlip::Structure &h = held(i), &l = set.structures(i);
        CHECK(h.baseline == core.text());
        CHECK(h.energy == Approx(l.energy).epsilon(1e-12).margin(1e-12));
        for (std::size_t a = 0; a < h.natoms(); ++a)
          for (int k = 0; k < 3; ++k)
            CHECK(h.atoms[a].force(k) ==
                  Approx(l.atoms[a].force(k)).epsilon(1e-12).margin(1e-12));
        for (int r = 0; r < 3; ++r)
          for (int c = 0; c < 3; ++c)
            CHECK(h.stress(r, c) ==
                  Approx(l.stress(r, c)).epsilon(1e-12).margin(1e-12));
      }
    }
  };
  SECTION("data given as measured") { check_host(measured); }
  SECTION("data the loader prepared") { check_host(loaded); }
}

#endif
