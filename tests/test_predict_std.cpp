// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah predict --std: the standard deviation of each predicted energy, from
// the posterior that a fit with POSTERIOR true writes into its potential
// (POSTERIOR_SVD).
//
// A plain fit of a pair potential to the equation of state of the tutorial
// of Nested Fitting under FIT LAMBDA, with POSTERIOR true, an energy error
// scale of 2 meV/atom and two datasets of different priorities, writes the
// line; tadah predict --std then writes beside each energy per atom the
// standard deviation of the direct formula,
//
//     sigma^2(E) = x^T Sigma x + (e N)^2 / beta,
//     Sigma = (alpha I + beta A^T A)^-1,
//
// x the energy row of the structure (the sum of its atoms' descriptors), A
// the energy rows of the training data each times sqrt(p) / (e N), p its
// priority, e the error scale in eV, computed here with dense algebra. A
// potential fitted without POSTERIOR true has no such line, predicts as
// before, and tadah predict --std refuses it, naming what it lacks.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/models/dc_selector.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;

/* The datasets of the equation of state in a scratch directory, the
 * working directory. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_predict_std_" + std::to_string(::getpid()))),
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
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, with its standard output and error in
 * files of the working directory. */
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

/* A plain fit of a pair potential of six blips to both datasets, the
 * second of priority 4, under FIT LAMBDA, with an energy error scale of
 * 2 meV/atom; @p solver_lines go into the SOLVER block of the stage. */
std::string configuration(const std::string &solver_lines) {
  return "INIT2B     true\n"
         "TYPE2B     D2_Blip5 6 6 Ta Ta\n"
         "RCTYPE2B   Cut_PT\n"
         "RCUT2B     5.3\n"
         "CGRID2B    LIN 6 2.4 4.4\n"
         "SGRID2B    LIN 6 1.2 1.2\n"
         "MODEL      M_BLR BF_Linear\n"
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE  ta_eos_train.tadahdb ta_eos_val.tadahdb\n"
         "        WDBFILE 1 4\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        FIT LAMBDA\n"
         "        OBJECTIVE\n"
         "            ESIGMA 2\n"
         "        ENDOBJECTIVE\n" +
         (solver_lines.empty()
              ? std::string()
              : "        SOLVER\n" + solver_lines + "        ENDSOLVER\n") +
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

/* The values of the line of @p key of the potential file @p path. */
std::vector<double> line_values(const std::string &path,
                                const std::string &key) {
  std::ifstream in(path);
  std::vector<double> out;
  for (std::string l; std::getline(in, l);) {
    std::istringstream words(l);
    std::string first;
    if (!(words >> first) || first != key) continue;
    for (std::string w; words >> w;) out.push_back(std::strtod(w.c_str(), nullptr));
  }
  return out;
}

/* The rows of an energy file: its numbers, row by row, without the header
 * and the blank lines between datasets. */
std::vector<std::vector<double>> energy_rows(const std::string &path) {
  std::ifstream in(path);
  std::vector<std::vector<double>> rows;
  std::string l;
  std::getline(in, l);  // the header
  while (std::getline(in, l)) {
    std::istringstream words(l);
    std::vector<double> row;
    for (double v; words >> v;) row.push_back(v);
    if (!row.empty()) rows.push_back(row);
  }
  return rows;
}

/* The energy row of each structure of the dataset @p file under the
 * potential @p potfile: the sum of its atoms' descriptors (a model M_BLR
 * BF_Linear), with the atoms and the dataset priority of each. */
struct Rows {
  std::vector<std::vector<double>> x;
  std::vector<double> natoms;
  std::vector<double> eweight;
};

Rows energy_rows_of(const std::string &potfile, const std::string &file) {
  Context pot = tadah::core::parse_potential_file(potfile);
  tadah::models::DC_Selector dcs(pot);
  tadah::mlip::DescriptorsCalc<> dc(pot, *dcs.d2b, *dcs.dmb, *dcs.c2b,
                                    *dcs.cmb);
  tadah::mlip::StructureDB stdb;
  stdb.add(file);
  tadah::mlip::NNFinder().calc(stdb, pot);
  Rows rows;
  for (std::size_t s = 0; s < stdb.size(); ++s) {
    const tadah::mlip::StDescriptors d = dc.calc(stdb(s));
    std::vector<double> x(d.dim(), 0.0);
    for (std::size_t a = 0; a < d.naed(); ++a)
      for (std::size_t j = 0; j < d.dim(); ++j) x[j] += d.get_aed(a)(j);
    rows.x.push_back(x);
    rows.natoms.push_back(static_cast<double>(stdb(s).natoms()));
    rows.eweight.push_back(stdb(s).eweight);
  }
  return rows;
}

/* The summed descriptors of the structure @p st (its energy row under a
 * model M_BLR BF_Linear), its neighbours found anew. */
std::vector<double> summed_row(tadah::mlip::Structure st, const Context &pot,
                               tadah::mlip::DescriptorsCalc<> &dc) {
  tadah::mlip::NNFinder().calc(st, pot);
  const tadah::mlip::StDescriptors d = dc.calc(st);
  std::vector<double> x(d.dim(), 0.0);
  for (std::size_t a = 0; a < d.naed(); ++a)
    for (std::size_t j = 0; j < d.dim(); ++j) x[j] += d.get_aed(a)(j);
  return x;
}

/* The force rows of each structure of the dataset @p file under the
 * potential @p potfile, minus the derivatives of its energy row by the
 * position of each atom in x, y and z, by central differences of step
 * 1e-4 A, each with the fweight of its structure. */
struct ForceRows {
  std::vector<std::vector<double>> x;
  std::vector<double> fweight;
};

ForceRows force_rows_of(const std::string &potfile, const std::string &file) {
  Context pot = tadah::core::parse_potential_file(potfile);
  tadah::models::DC_Selector dcs(pot);
  tadah::mlip::DescriptorsCalc<> dc(pot, *dcs.d2b, *dcs.dmb, *dcs.c2b,
                                    *dcs.cmb);
  tadah::mlip::StructureDB stdb;
  stdb.add(file);
  const double h = 1e-4;
  ForceRows rows;
  for (std::size_t s = 0; s < stdb.size(); ++s) {
    for (std::size_t a = 0; a < stdb(s).natoms(); ++a)
      for (int c = 0; c < 3; ++c) {
        tadah::mlip::Structure plus = stdb(s), minus = stdb(s);
        plus.atoms[a].position(c) += h;
        minus.atoms[a].position(c) -= h;
        const std::vector<double> xp = summed_row(plus, pot, dc);
        const std::vector<double> xm = summed_row(minus, pot, dc);
        std::vector<double> f(xp.size());
        for (std::size_t j = 0; j < f.size(); ++j)
          f[j] = -(xp[j] - xm[j]) / (2 * h);
        rows.x.push_back(f);
        rows.fweight.push_back(stdb(s).fweight);
      }
  }
  return rows;
}

/* The inverse of a symmetric positive definite n x n matrix (row-major),
 * by Gauss-Jordan elimination with partial pivoting. */
std::vector<std::vector<double>> inverse(std::vector<std::vector<double>> a) {
  const std::size_t n = a.size();
  std::vector<std::vector<double>> inv(n, std::vector<double>(n, 0.0));
  for (std::size_t i = 0; i < n; ++i) inv[i][i] = 1.0;
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t p = c;
    for (std::size_t r = c + 1; r < n; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    std::swap(a[c], a[p]);
    std::swap(inv[c], inv[p]);
    const double d = a[c][c];
    for (std::size_t j = 0; j < n; ++j) {
      a[c][j] /= d;
      inv[c][j] /= d;
    }
    for (std::size_t r = 0; r < n; ++r) {
      if (r == c) continue;
      const double f = a[r][c];
      for (std::size_t j = 0; j < n; ++j) {
        a[r][j] -= f * a[c][j];
        inv[r][j] -= f * inv[c][j];
      }
    }
  }
  return inv;
}

}  // namespace

/* Pins: a plain fit under FIT LAMBDA with POSTERIOR true writes the line
 * POSTERIOR_SVD, whose energy error scale is ESIGMA in eV and whose
 * exponent of the atoms is 1 (ENORM ATOM); tadah predict -A --std writes
 * beside each energy per atom of a dataset its standard deviation, equal to
 * that of the direct formula, sigma^2(E) = x^T Sigma x + (e N)^2 / beta,
 * Sigma = (alpha I + beta A^T A)^-1 over the weighted energy rows of the
 * two training datasets (priorities 1 and 4), computed with dense algebra
 * from the alpha and beta of the line, to 1e-8; and the table of -A gives
 * the fractions within one and two standard deviations and the mean of
 * (error / standard deviation)^2.
 * Before the fix: the configuration is refused (POSTERIOR is no key of a
 * SOLVER block) and tadah predict refuses --std. */
TEST_CASE("tadah predict --std gives the standard deviations of the direct "
          "formula",
          "[predict][posterior]") {
  Scratch scratch;
  std::ofstream("fit.train") << configuration("            POSTERIOR true\n");
  const CliRun fit =
      run_tadah({"tadah", "train", "-c", "fit.train", "-o", "pot.tadah"});
  INFO(fit.what << fit.err);
  REQUIRE(fit.status == 0);

  const std::vector<double> line = line_values("pot.tadah", "POSTERIOR_SVD");
  REQUIRE(line.size() >= 5);
  const double alpha = line[0], beta = line[1], e = line[2], q = line[3];
  CHECK(e == Approx(2e-3).epsilon(1e-15));
  CHECK(q == 1.0);
  const std::size_t n = line_values("pot.tadah", "WEIGHTS").size();
  REQUIRE(n == 6);
  const std::size_t k = static_cast<std::size_t>(line[4]);
  CHECK(k == n);
  CHECK(line.size() == 5 + k + k * n);

  // Sigma of the weighted energy rows of the training data.
  const Rows train = energy_rows_of("pot.tadah", "ta_eos_train.tadahdb");
  const Rows val = energy_rows_of("pot.tadah", "ta_eos_val.tadahdb");
  std::vector<std::vector<double>> h(n, std::vector<double>(n, 0.0));
  auto add_rows = [&](const Rows &r, double wdb) {
    for (std::size_t s = 0; s < r.x.size(); ++s) {
      const double f2 = r.eweight[s] * wdb / std::pow(e * r.natoms[s], 2);
      for (std::size_t a = 0; a < n; ++a)
        for (std::size_t b = 0; b < n; ++b)
          h[a][b] += beta * f2 * r.x[s][a] * r.x[s][b];
    }
  };
  add_rows(train, 1.0);
  add_rows(val, 4.0);
  for (std::size_t a = 0; a < n; ++a) h[a][a] += alpha;
  const std::vector<std::vector<double>> sigma = inverse(h);

  const CliRun pred =
      run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                 "ta_eos_val.tadahdb", "-A", "--std", "--numeric", "15"});
  INFO(pred.what << pred.err);
  REQUIRE(pred.status == 0);
  const std::vector<std::vector<double>> rows = energy_rows("energy.pred");
  REQUIRE(rows.size() == val.x.size());
  for (std::size_t s = 0; s < rows.size(); ++s) {
    REQUIRE(rows[s].size() == 4);
    double quad = 0.0;
    for (std::size_t a = 0; a < n; ++a)
      for (std::size_t b = 0; b < n; ++b)
        quad += val.x[s][a] * sigma[a][b] * val.x[s][b];
    const double noise = e * val.natoms[s];
    const double direct =
        std::sqrt(quad + noise * noise / beta) / val.natoms[s];
    INFO("structure " << s << ": " << rows[s][3] << " against " << direct);
    CHECK(rows[s][3] == Approx(direct).epsilon(1e-8));
  }
  CHECK(slurp("energy.pred").find("Std Energy") != std::string::npos);
  for (const char *row :
       {"Energy within 1 std", "Energy within 2 std",
        "Energy mean (err/std)^2"})
    CHECK(pred.out.find(row) != std::string::npos);
}

/* Pins: a fit to energies and forces under ENORM SQRT (FSIGMA 0.1 eV/A,
 * ESIGMA 2 meV per sqrt(atom), one dataset) writes the exponent 0.5 into
 * POSTERIOR_SVD, and tadah predict --std gives the standard deviations of
 * the direct formula sigma^2(E) = x^T Sigma x + (e sqrt(N))^2 / beta, with
 * Sigma = (alpha I + beta A^T A)^-1 over the energy rows, each times
 * sqrt(eweight) / (e sqrt(N)), and the force rows, minus the derivatives
 * of the energy row by central differences, each times sqrt(fweight) /
 * 0.1, to 1e-6 (the differences).
 * Before the fix: the configuration is refused (POSTERIOR is no key of a
 * SOLVER block) and tadah predict refuses --std. */
TEST_CASE("tadah predict --std of a fit with forces and ENORM SQRT gives "
          "the standard deviations of the direct formula",
          "[predict][posterior]") {
  Scratch scratch;
  std::string config = configuration("            POSTERIOR true\n");
  const auto replace_line = [&](const std::string &from,
                                const std::string &to) {
    const std::size_t at = config.find(from);
    REQUIRE(at != std::string::npos);
    config.replace(at, from.size(), to);
  };
  replace_line("        DBFILE  ta_eos_train.tadahdb ta_eos_val.tadahdb\n"
       "        WDBFILE 1 4\n",
       "        DBFILE  ta_eos_train.tadahdb\n");
  replace_line("            ESIGMA 2\n",
       "            ESIGMA 2\n"
       "            ENORM  SQRT\n"
       "            FORCE  true\n"
       "            FSIGMA 0.1\n");
  std::ofstream("fit.train") << config;
  const CliRun fit =
      run_tadah({"tadah", "train", "-c", "fit.train", "-o", "pot.tadah"});
  INFO(fit.what << fit.err);
  REQUIRE(fit.status == 0);

  const std::vector<double> line = line_values("pot.tadah", "POSTERIOR_SVD");
  REQUIRE(line.size() >= 5);
  const double alpha = line[0], beta = line[1], e = line[2], q = line[3];
  CHECK(e == Approx(2e-3).epsilon(1e-15));
  CHECK(q == 0.5);
  const std::size_t n = line_values("pot.tadah", "WEIGHTS").size();
  REQUIRE(n == 6);
  REQUIRE(static_cast<std::size_t>(line[4]) == n);

  const Rows energy = energy_rows_of("pot.tadah", "ta_eos_train.tadahdb");
  const ForceRows force = force_rows_of("pot.tadah", "ta_eos_train.tadahdb");
  REQUIRE(force.x.size() > energy.x.size());
  std::vector<std::vector<double>> hm(n, std::vector<double>(n, 0.0));
  const auto add = [&](const std::vector<double> &x, double w) {
    for (std::size_t a = 0; a < n; ++a)
      for (std::size_t b = 0; b < n; ++b) hm[a][b] += beta * w * x[a] * x[b];
  };
  for (std::size_t s = 0; s < energy.x.size(); ++s)
    add(energy.x[s], energy.eweight[s] / (e * e * energy.natoms[s]));
  for (std::size_t r = 0; r < force.x.size(); ++r)
    add(force.x[r], force.fweight[r] / (0.1 * 0.1));
  for (std::size_t a = 0; a < n; ++a) hm[a][a] += alpha;
  const std::vector<std::vector<double>> sigma = inverse(hm);

  const CliRun pred =
      run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                 "ta_eos_val.tadahdb", "--std", "--numeric", "15"});
  INFO(pred.what << pred.err);
  REQUIRE(pred.status == 0);
  const Rows val = energy_rows_of("pot.tadah", "ta_eos_val.tadahdb");
  const std::vector<std::vector<double>> rows = energy_rows("energy.pred");
  REQUIRE(rows.size() == val.x.size());
  for (std::size_t s = 0; s < rows.size(); ++s) {
    REQUIRE(rows[s].size() == 4);
    double quad = 0.0;
    for (std::size_t a = 0; a < n; ++a)
      for (std::size_t b = 0; b < n; ++b)
        quad += val.x[s][a] * sigma[a][b] * val.x[s][b];
    const double direct =
        std::sqrt(quad + e * e * val.natoms[s] / beta) / val.natoms[s];
    INFO("structure " << s << ": " << rows[s][3] << " against " << direct);
    CHECK(rows[s][3] == Approx(direct).epsilon(1e-6));
  }
}

/* Pins: a potential fitted without POSTERIOR true has no POSTERIOR_SVD line
 * and predicts as before, three columns in the energy file and no row of
 * the standard deviations under -A; tadah predict --std refuses it, naming
 * the line it lacks and what writes it, before anything is written.
 * Before the fix: tadah predict refuses --std as an unknown option. */
TEST_CASE("tadah predict --std refuses a potential without a posterior",
          "[predict][posterior]") {
  Scratch scratch;
  std::ofstream("fit.train") << configuration("");
  const CliRun fit =
      run_tadah({"tadah", "train", "-c", "fit.train", "-o", "pot.tadah"});
  INFO(fit.what << fit.err);
  REQUIRE(fit.status == 0);
  CHECK(line_values("pot.tadah", "POSTERIOR_SVD").empty());

  const CliRun plain = run_tadah(
      {"tadah", "predict", "-p", "pot.tadah", "-d", "ta_eos_val.tadahdb", "-A"});
  INFO(plain.what << plain.err);
  REQUIRE(plain.status == 0);
  const std::vector<std::vector<double>> rows = energy_rows("energy.pred");
  REQUIRE_FALSE(rows.empty());
  CHECK(rows.front().size() == 3);
  CHECK(plain.out.find("std") == std::string::npos);

  fs::remove("energy.pred");
  const CliRun refused =
      run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d",
                 "ta_eos_val.tadahdb", "--std"});
  CHECK(refused.status != 0);
  const std::string message = refused.what + refused.err;
  INFO(message);
  CHECK(message.find("pot.tadah has no POSTERIOR_SVD line") !=
        std::string::npos);
  CHECK(message.find("POSTERIOR true in the SOLVER block") !=
        std::string::npos);
  CHECK_FALSE(fs::exists("energy.pred"));
}

/* Pins: POSTERIOR true is refused by a dry run of a stage with a fixed
 * LAMBDA, naming FIT LAMBDA, in the SOLVER block of an algorithm other
 * than TADAH:SVD_EVIDENCE, and in a stage that fits forces without
 * energies (ENERGY false), naming ENERGY false.
 * Before the fix: both are refused as a line of an unknown key. */
TEST_CASE("POSTERIOR true is refused without the evidence approximation",
          "[predict][posterior]") {
  Scratch scratch;
  std::string fixed = configuration("            LIB TADAH\n"
                                    "            ALGO SVD_EVIDENCE\n"
                                    "            POSTERIOR true\n");
  fixed.replace(fixed.find("        FIT LAMBDA\n"),
                std::string("        FIT LAMBDA\n").size(), "");
  fixed.replace(fixed.find("            ESIGMA 2\n"),
                std::string("            ESIGMA 2\n").size(),
                "            ESIGMA 2\n            LAMBDA 0.01\n");
  std::ofstream("fixed.train") << fixed;
  const CliRun f =
      run_tadah({"tadah", "train", "-c", "fixed.train", "--dry-run"});
  CHECK(f.status != 0);
  INFO(f.what << f.err);
  CHECK((f.what + f.err).find("fixed LAMBDA 0.01") != std::string::npos);

  std::string qr = configuration("            LIB TADAH\n"
                                 "            ALGO QR\n"
                                 "            POSTERIOR true\n");
  qr.replace(qr.find("        FIT LAMBDA\n"),
             std::string("        FIT LAMBDA\n").size(), "");
  std::ofstream("qr.train") << qr;
  const CliRun g = run_tadah({"tadah", "train", "-c", "qr.train", "--dry-run"});
  CHECK(g.status != 0);
  INFO(g.what << g.err);
  CHECK((g.what + g.err).find("POSTERIOR") != std::string::npos);

  std::string forces = configuration("            POSTERIOR true\n");
  forces.replace(forces.find("            ESIGMA 2\n"),
                 std::string("            ESIGMA 2\n").size(),
                 "            ENERGY false\n            FORCE  true\n");
  std::ofstream("forces.train") << forces;
  const CliRun h =
      run_tadah({"tadah", "train", "-c", "forces.train", "--dry-run"});
  CHECK(h.status != 0);
  INFO(h.what << h.err);
  CHECK((h.what + h.err).find("ENERGY false") != std::string::npos);
  CHECK((h.what + h.err).find("POSTERIOR true") != std::string::npos);
}
