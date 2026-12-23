// SPDX-License-Identifier: LGPL-2.1-or-later
// The scale of the descriptors of a kernel fit and the warning of a fit
// worse than the mean of its data: the plain fit of tadah train
// (fit::SingleStrategy) of M_KRR with Kern_RBF, Kern_Polynomial or
// Kern_Sigmoid prints, at VERBOSE 1 and above and before its design matrix,
// the median and the middle 90% of the distances |x - b| (Kern_RBF) or the
// products b.x of its training descriptors x, as the fit uses them, and its
// basis vectors b; after the balance table, a WARNING when the training RMSE
// of a quantity exceeds the standard deviation of its reference values, with
// the kernel's parameters and the median.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/models/descriptor_scale.h>
#include <tadah/mlip/task.h>
#include <tadah/models/functions/kernels/kern_all.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using tadah::core::Context;
namespace fs = std::filesystem;

/* The Logger's level restored at the end of a scope (VERBOSE sets it). */
struct KeepLogLevel {
  tadah::core::LogLevel old = tadah::core::Logger::instance().getLogLevel();
  ~KeepLogLevel() { tadah::core::Logger::instance().setLogLevel(old); }
};

/* The working directory of a case: tadah train writes its OUTFILE there. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_descriptor_scale_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

constexpr std::size_t kCells = 12;

/* The lattice parameter of cell @p k and its energy per atom (eV/atom),
 * which grows with it: a linear model of the descriptors fits it far
 * better than the mean. */
double lattice(std::size_t k) { return 3.20 + 0.02 * static_cast<double>(k); }
double energy_per_atom(std::size_t k) {
  return -11.8 + 0.8 * (lattice(k) - 3.20);
}

/* Twelve two-atom cubic bcc Ta cells of lattice parameters 3.20 to 3.42 Å,
 * each with its energy (both atoms have one descriptor), written to
 * @p path. */
void write_bcc_dataset(const fs::path &path) {
  std::ofstream os(path);
  os.precision(12);
  for (std::size_t k = 0; k < kCells; ++k) {
    const double a = lattice(k), h = 0.5 * a;
    os << "bcc_" << k << "\n1.0 1.0 1.0\n" << 2.0 * energy_per_atom(k)
       << " 0.0\n"
       << a << " 0.0 0.0\n0.0 " << a << " 0.0\n0.0 0.0 " << a << "\n"
       << "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
       << "Ta 0.0 0.0 0.0  0.0 0.0 0.0\n"
       << "Ta " << h << " " << h << " " << h << "  0.0 0.0 0.0\n\n";
  }
}

/* The standard deviation of the reference energies per atom of the
 * dataset, in meV/atom, about their mean (the RMSE of their mean). */
double energy_spread_mev() {
  double mean = 0.0;
  for (std::size_t k = 0; k < kCells; ++k) mean += energy_per_atom(k);
  mean /= kCells;
  double s2 = 0.0;
  for (std::size_t k = 0; k < kCells; ++k)
    s2 += std::pow(energy_per_atom(k) - mean, 2);
  return 1000.0 * std::sqrt(s2 / kCells);
}

/* A number as the balance table prints it, 4 significant digits with the
 * trailing zeros (for values from 0.001 to 9999). */
std::string table_number(double v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%#.4g", v);
  std::string t = buf;
  if (t.back() == '.') t.pop_back();
  return t;
}

/* A Ta pair model (D2_BP, two functions) with BIAS and NORM true, of the
 * energies alone (and the forces with @p force), of @p model (MODEL's
 * values) with @p mparams (none when empty; SBASIS 4 with them) fitted to
 * @p dbfile at VERBOSE @p verbose. */
Context fit_context(const std::string &model, const std::string &mparams,
                    const fs::path &dbfile, int verbose, bool force = false) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 73);
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_BP 2 2 Ta Ta");
  c.add("CGRID2B", "2.6 3.3");
  c.add("SGRID2B", "1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("BIAS", "true");
  c.add("NORM", "true");
  c.add("LAMBDA", 0);
  c.add("FORCE", force ? "true" : "false");
  c.add("STRESS", "false");
  c.add("MODEL", model);
  if (!mparams.empty()) {
    c.add("MPARAMS", mparams);
    c.add("SBASIS", 4);
  }
  c.add("DBFILE", dbfile.string());
  c.add("OUTFILE", "pot.tadah");
  c.add("VERBOSE", verbose);
  return c;
}

/* What the plain fit of @p c (TrainEngine::run of a context of no file,
 * the strategy SINGLE) prints on std::cout; a fit that throws fails. */
std::string plain_fit_output(const Context &c) {
  tadah::mlip::Task task("train", c);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  int status = -1;
  try {
    status = tadah::mlip::engines::TrainEngine().run(task);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  INFO("thrown: " << what << "\nprinted:\n" << captured.str());
  REQUIRE(what.empty());
  REQUIRE(status == 0);
  REQUIRE(fs::exists("pot.tadah"));
  return captured.str();
}

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) out.push_back(l);
  return out;
}

/* The index of the first line of @p lines that starts with @p head, or
 * lines.size(). */
std::size_t first_starting(const std::vector<std::string> &lines,
                           const std::string &head) {
  for (std::size_t i = 0; i < lines.size(); ++i)
    if (lines[i].rfind(head, 0) == 0) return i;
  return lines.size();
}

/* The index of the first line of @p lines that holds @p part, or
 * lines.size(). */
std::size_t first_holding(const std::vector<std::string> &lines,
                          const std::string &part) {
  for (std::size_t i = 0; i < lines.size(); ++i)
    if (lines[i].find(part) != std::string::npos) return i;
  return lines.size();
}

const char *const kWorse = "the fit predicts its training data worse than "
                           "their mean";

}  // namespace

/* Pins: the plain fit of the twelve bcc Ta cells, NORM true, BIAS true,
 * energies alone, at VERBOSE 1:
 *   - M_KRR Kern_RBF, sigma 0.01 (SBASIS 4: the intercept vector and three
 *     drawn descriptors): before the first line of its design matrix, the
 *     line "Kern_RBF: |x - b| of a training descriptor x and a basis vector
 *     b, over all 72 pairs: median <m>, 90% of them between <l> and <h>"
 *     (24 descriptors and 3 basis vectors, l <= m <= h); after the balance
 *     table, the WARNING "the fit predicts its training data worse than
 *     their mean: the energy RMSE, <the table's RMSE> meV/atom, exceeds the
 *     standard deviation of the reference energies per atom, <s>
 *     meV/atom." with s that of the dataset by hand (4 significant digits),
 *     and "MPARAMS gives Kern_RBF sigma 0.01, and the median of |x - b| of
 *     its training descriptors and basis vectors is <m>.";
 *   - M_BLR BF_Linear of the same data: neither line, with FORCE true
 *     too (every force is 0 by symmetry: a spread of 0, no warning).
 * Before the change: no fit printed either line, and the section of
 * Kern_RBF fails; the section of FORCE true failed while a spread of 0
 * gave a warning. */
TEST_CASE("A Kern_RBF fit prints the scale of its descriptors and warns of "
          "a fit worse than the mean; a linear fit does neither",
          "[descriptor_scale][train]") {
  tadah::core::PeriodicTable::initialize();
  KeepLogLevel keep;
  ScratchCwd cwd;
  const fs::path db = cwd.dir / "db.tadah";
  write_bcc_dataset(db);

  SECTION("M_KRR Kern_RBF, sigma 0.01") {
    const std::string printed =
        plain_fit_output(fit_context("M_KRR Kern_RBF", "0.01", db, 1));
    INFO("printed:\n" << printed);
    const std::vector<std::string> lines = lines_of(printed);
    const std::size_t at = first_starting(lines, "Kern_RBF: ");
    REQUIRE(at < lines.size());
    static const std::regex form(
        R"(Kern_RBF: \|x - b\| of a training descriptor x and a basis )"
        R"(vector b, over all 72 pairs: median (\S+), 90% of them between )"
        R"((\S+) and (\S+))");
    std::smatch m;
    REQUIRE(std::regex_match(lines[at], m, form));
    const std::string median = m[1].str();
    CHECK(std::stod(m[2].str()) <= std::stod(median));
    CHECK(std::stod(median) <= std::stod(m[3].str()));
    CHECK(at < first_starting(lines, "design matrix: "));

    const std::size_t row = first_starting(lines, "  energy    all");
    REQUIRE(row < lines.size());
    std::istringstream cells(lines[row]);
    std::string quantity, dataset, n, rmse;
    cells >> quantity >> dataset >> n >> rmse;
    const std::size_t warning = first_holding(lines, kWorse);
    REQUIRE(warning < lines.size());
    CHECK(warning > row);
    const std::string &w = lines[warning];
    CHECK(w.find("WARNING: ") != std::string::npos);
    CHECK(w.find(std::string(kWorse) + ": the energy RMSE, " + rmse +
                 " meV/atom, exceeds the standard deviation of the "
                 "reference energies per atom, " +
                 table_number(energy_spread_mev()) + " meV/atom.") !=
          std::string::npos);
    CHECK(w.find("MPARAMS gives Kern_RBF sigma 0.01, and the median of "
                 "|x - b| of its training descriptors and basis vectors is " +
                 median + ".") != std::string::npos);
  }
  SECTION("M_BLR BF_Linear") {
    const std::string printed =
        plain_fit_output(fit_context("M_BLR BF_Linear", "", db, 1));
    INFO("printed:\n" << printed);
    REQUIRE(printed.find("  energy    all") != std::string::npos);
    CHECK(printed.find("|x - b|") == std::string::npos);
    CHECK(printed.find(kWorse) == std::string::npos);
  }
  SECTION("M_BLR BF_Linear with FORCE true: forces zero by symmetry") {
    // Every reference force is 0: their standard deviation is 0, a scale
    // that no residual is compared with, rounding or not.
    const std::string printed =
        plain_fit_output(fit_context("M_BLR BF_Linear", "", db, 1, true));
    INFO("printed:\n" << printed);
    REQUIRE(printed.find("  energy    all") != std::string::npos);
    REQUIRE(printed.find("  force     all") != std::string::npos);
    CHECK(printed.find(kWorse) == std::string::npos);
  }
}

/* Pins: at VERBOSE 1, of the twelve bcc Ta cells (SBASIS 4):
 *   - M_KRR Kern_Polynomial (2 0.5 1.0) and Kern_Sigmoid (0.5 1.0): before
 *     the first line of the design matrix, "<kernel>: b.x of a training
 *     descriptor x and a basis vector b, over all 72 pairs: median <m>, 90%
 *     of them between <l> and <h>";
 *   - M_KRR Kern_RBF with FORM KERNEL (MODEL M_KRR Kern_RBF 2, sigma 0.01):
 *     "Kern_RBF: |x - b| of two basis vectors x and b, over all 3 pairs:
 *     ..." (three drawn basis vectors), and no warning (the fit has no
 *     balance table);
 *   - M_KRR Kern_RBF at VERBOSE 0 and M_KRR Kern_Linear: no line of a
 *     scale.
 * Before the change: no fit printed a line of a scale, and the sections of
 * Kern_Polynomial, Kern_Sigmoid and FORM KERNEL fail. */
TEST_CASE("The fits of Kern_Polynomial and Kern_Sigmoid print the scale of "
          "b.x, one of FORM KERNEL that of its basis vectors",
          "[descriptor_scale][train]") {
  tadah::core::PeriodicTable::initialize();
  KeepLogLevel keep;
  ScratchCwd cwd;
  const fs::path db = cwd.dir / "db.tadah";
  write_bcc_dataset(db);
  struct Product {
    const char *kernel, *mparams;
  };
  for (const Product &k : {Product{"Kern_Polynomial", "2 0.5 1.0"},
                           Product{"Kern_Sigmoid", "0.5 1.0"}})
    DYNAMIC_SECTION("M_KRR " << k.kernel) {
      const std::string printed = plain_fit_output(fit_context(
          std::string("M_KRR ") + k.kernel, k.mparams, db, 1));
      INFO("printed:\n" << printed);
      const std::vector<std::string> lines = lines_of(printed);
      const std::size_t at = first_starting(lines, std::string(k.kernel) + ": ");
      REQUIRE(at < lines.size());
      const std::regex form(
          std::string(k.kernel) +
          R"(: b\.x of a training descriptor x and a basis vector b, over )"
          R"(all 72 pairs: median (\S+), 90% of them between (\S+) and (\S+))");
      std::smatch m;
      REQUIRE(std::regex_match(lines[at], m, form));
      CHECK(std::stod(m[2].str()) <= std::stod(m[1].str()));
      CHECK(std::stod(m[1].str()) <= std::stod(m[3].str()));
      CHECK(at < first_starting(lines, "design matrix: "));
    }
  SECTION("M_KRR Kern_RBF with FORM KERNEL") {
    const std::string printed =
        plain_fit_output(fit_context("M_KRR Kern_RBF 2", "0.01", db, 1));
    INFO("printed:\n" << printed);
    const std::vector<std::string> lines = lines_of(printed);
    const std::size_t at = first_starting(lines, "Kern_RBF: ");
    REQUIRE(at < lines.size());
    static const std::regex form(
        R"(Kern_RBF: \|x - b\| of two basis vectors x and b, over all 3 )"
        R"(pairs: median (\S+), 90% of them between (\S+) and (\S+))");
    CHECK(std::regex_match(lines[at], form));
    CHECK(printed.find(kWorse) == std::string::npos);
  }
  SECTION("M_KRR Kern_RBF, VERBOSE 0") {
    const std::string printed =
        plain_fit_output(fit_context("M_KRR Kern_RBF", "0.01", db, 0));
    INFO("printed:\n" << printed);
    CHECK(printed.find("|x - b|") == std::string::npos);
  }
  SECTION("M_KRR Kern_Linear") {
    const std::string printed =
        plain_fit_output(fit_context("M_KRR Kern_Linear", "", db, 1));
    INFO("printed:\n" << printed);
    CHECK(printed.find("|x - b|") == std::string::npos);
    CHECK(printed.find("b.x") == std::string::npos);
  }
}

namespace {

using tadah::core::aed_type;
using tadah::core::Matrix;
using tadah::mlip::DescriptorScale;
using tadah::models::ScaleMeasure;

/* The matrix whose columns are @p cols. */
Matrix columns(const std::vector<std::vector<double>> &cols) {
  Matrix b(cols.front().size(), cols.size());
  for (std::size_t j = 0; j < cols.size(); ++j)
    for (std::size_t k = 0; k < cols[j].size(); ++k) b(k, j) = cols[j][k];
  return b;
}

/* Descriptors of the values @p v. */
std::vector<aed_type> descriptors(const std::vector<std::vector<double>> &v) {
  std::vector<aed_type> out;
  for (const std::vector<double> &x : v) {
    aed_type a(x.size());
    for (std::size_t k = 0; k < x.size(); ++k) a(k) = x[k];
    out.push_back(a);
  }
  return out;
}

std::vector<const aed_type *> pointers(const std::vector<aed_type> &v) {
  std::vector<const aed_type *> p;
  for (const aed_type &a : v) p.push_back(&a);
  return p;
}

/* The value at @p q of @p v sorted, by linear interpolation. */
double quantile_of(std::vector<double> v, double q) {
  std::sort(v.begin(), v.end());
  const double pos = q * static_cast<double>(v.size() - 1);
  const std::size_t i = static_cast<std::size_t>(pos);
  if (i + 1 >= v.size()) return v.back();
  return v[i] + (pos - static_cast<double>(i)) * (v[i + 1] - v[i]);
}

}  // namespace

/* Pins: the descriptors (0, 0), (3, 4) and (6, 8) and the basis vectors
 * (0, 0) and (3, 4) after the intercept vector (1, 0) (first column 1):
 * the six distances 0, 5, 5, 0, 10, 5 give the median 5, the 5th
 * percentile 0 and the 95th 8.75 (linear interpolation between the sorted
 * values), over all 6 pairs; the six products 0, 0, 0, 25, 0, 50 the median
 * 0, 0 and 43.75. No scale of ScaleMeasure::None, of no descriptor and of
 * no basis vector after the intercept vectors; a descriptor of another
 * length is refused.
 * Before the change: there is no descriptor_scale (the file does not
 * compile). */
TEST_CASE("descriptor_scale: the distances and products of the pairs of a "
          "descriptor and a basis vector",
          "[descriptor_scale]") {
  const std::vector<aed_type> x = descriptors({{0, 0}, {3, 4}, {6, 8}});
  const Matrix b = columns({{1, 0}, {0, 0}, {3, 4}});
  const DescriptorScale d =
      tadah::mlip::descriptor_scale(ScaleMeasure::Distance, pointers(x), b, 1);
  REQUIRE(d.computed());
  CHECK_FALSE(d.among_basis);
  CHECK(d.pairs == 6u);
  CHECK(d.all_pairs == 6u);
  CHECK(d.median == Approx(5.0));
  CHECK(d.low == Approx(0.0).margin(1e-12));
  CHECK(d.high == Approx(8.75));
  const DescriptorScale p =
      tadah::mlip::descriptor_scale(ScaleMeasure::Product, pointers(x), b, 1);
  REQUIRE(p.computed());
  CHECK(p.pairs == 6u);
  CHECK(p.median == Approx(0.0).margin(1e-12));
  CHECK(p.low == Approx(0.0).margin(1e-12));
  CHECK(p.high == Approx(43.75));

  CHECK_FALSE(tadah::mlip::descriptor_scale(ScaleMeasure::None, pointers(x),
                                            b, 1)
                  .computed());
  CHECK_FALSE(tadah::mlip::descriptor_scale(ScaleMeasure::Distance, {}, b, 1)
                  .computed());
  CHECK_FALSE(tadah::mlip::descriptor_scale(ScaleMeasure::Distance,
                                            pointers(x), b, 3)
                  .computed());
  const std::vector<aed_type> longer = descriptors({{0, 0, 1}});
  CHECK_THROWS_AS(tadah::mlip::descriptor_scale(ScaleMeasure::Distance,
                                                pointers(longer), b, 1),
                  std::logic_error);
}

/* Pins: 1000 descriptors (i/1000, 0) and 200 basis vectors (0, j/200)
 * after an intercept vector make 200000 pairs: the scale is computed over
 * 100000 of them, the same on every call (the fixed draw), its median and
 * percentiles within 2% of those of every pair (by hand).
 * Before the change: there is no descriptor_scale (the file does not
 * compile). */
TEST_CASE("descriptor_scale: of more than 100000 pairs, a fixed draw of "
          "100000",
          "[descriptor_scale]") {
  std::vector<std::vector<double>> xv, bv{{1, 0}};
  for (int i = 0; i < 1000; ++i) xv.push_back({i / 1000.0, 0.0});
  for (int j = 0; j < 200; ++j) bv.push_back({0.0, j / 200.0});
  const std::vector<aed_type> x = descriptors(xv);
  const Matrix b = columns(bv);
  const DescriptorScale s =
      tadah::mlip::descriptor_scale(ScaleMeasure::Distance, pointers(x), b, 1);
  REQUIRE(s.computed());
  CHECK(tadah::mlip::kDescriptorScalePairs == 100000u);
  CHECK(s.pairs == 100000u);
  CHECK(s.all_pairs == 200000u);
  const DescriptorScale again =
      tadah::mlip::descriptor_scale(ScaleMeasure::Distance, pointers(x), b, 1);
  CHECK(again.median == s.median);
  CHECK(again.low == s.low);
  CHECK(again.high == s.high);
  std::vector<double> all;
  for (const std::vector<double> &xi : xv)
    for (std::size_t j = 1; j < bv.size(); ++j)
      all.push_back(std::hypot(xi[0] - bv[j][0], xi[1] - bv[j][1]));
  CHECK(s.median == Approx(quantile_of(all, 0.5)).epsilon(0.02));
  CHECK(s.low == Approx(quantile_of(all, 0.05)).epsilon(0.02));
  CHECK(s.high == Approx(quantile_of(all, 0.95)).epsilon(0.02));
}

/* Pins: the basis vectors (0, 0), (3, 4) and (6, 8) after the intercept
 * vector (1, 0): the 3 pairs of two of them, distances 5, 10 and 5, give
 * the median 5, the 5th percentile 5 and the 95th 9.5; one basis vector
 * after the intercept vectors gives none; 600 give 179700 pairs, of which
 * 100000 are drawn, the same on every call.
 * Before the change: there is no descriptor_scale_of_basis (the file does
 * not compile). */
TEST_CASE("descriptor_scale_of_basis: the pairs of two basis vectors",
          "[descriptor_scale]") {
  const DescriptorScale s = tadah::mlip::descriptor_scale_of_basis(
      ScaleMeasure::Distance, columns({{1, 0}, {0, 0}, {3, 4}, {6, 8}}), 1);
  REQUIRE(s.computed());
  CHECK(s.among_basis);
  CHECK(s.pairs == 3u);
  CHECK(s.all_pairs == 3u);
  CHECK(s.median == Approx(5.0));
  CHECK(s.low == Approx(5.0));
  CHECK(s.high == Approx(9.5));
  CHECK_FALSE(tadah::mlip::descriptor_scale_of_basis(
                  ScaleMeasure::Distance, columns({{1, 0}, {0, 0}}), 1)
                  .computed());
  std::vector<std::vector<double>> bv{{1, 0}};
  for (int j = 0; j < 600; ++j) bv.push_back({j / 600.0, (j % 7) / 7.0});
  const Matrix b = columns(bv);
  const DescriptorScale big =
      tadah::mlip::descriptor_scale_of_basis(ScaleMeasure::Product, b, 1);
  CHECK(big.pairs == 100000u);
  CHECK(big.all_pairs == 179700u);
  const DescriptorScale again =
      tadah::mlip::descriptor_scale_of_basis(ScaleMeasure::Product, b, 1);
  CHECK(again.median == big.median);
  CHECK(again.low == big.low);
  CHECK(again.high == big.high);
}

/* Pins: the line of a scale, its numbers to 3 significant digits: "Kern_RBF:
 * |x - b| of a training descriptor x and a basis vector b, over all 2400
 * pairs: median 12.7, 90% of them between 9.12 and 16.2"; of a draw "over
 * 100000 of 14050000 pairs (a fixed draw)"; of the pairs of basis vectors
 * of a product "Kern_Sigmoid: b.x of two basis vectors x and b"; none of a
 * scale not computed. The sentence of the warning: "MPARAMS gives Kern_RBF
 * sigma 0.01, and the median of |x - b| of its training descriptors and
 * basis vectors is 12.7.", "... b.x of its basis vectors is -0.5."; none
 * without parameters. The parameters of a kernel: "sigma 0.01" (Kern_RBF),
 * "d 2, gamma 0.5, c 1" (Kern_Polynomial), "gamma 0.5, c 1"
 * (Kern_Sigmoid), none of Kern_Linear; the measure of each kernel.
 * Before the change: there are no such functions (the file does not
 * compile). */
TEST_CASE("descriptor_scale_line and descriptor_scale_note: the texts",
          "[descriptor_scale]") {
  DescriptorScale s;
  s.measure = ScaleMeasure::Distance;
  s.pairs = s.all_pairs = 2400;
  s.median = 12.71;
  s.low = 9.123;
  s.high = 16.24;
  CHECK(tadah::mlip::descriptor_scale_line(s, "Kern_RBF") ==
        "Kern_RBF: |x - b| of a training descriptor x and a basis vector b, "
        "over all 2400 pairs: median 12.7, 90% of them between 9.12 and 16.2");
  CHECK(tadah::mlip::descriptor_scale_note(s, "Kern_RBF", "sigma 0.01") ==
        "MPARAMS gives Kern_RBF sigma 0.01, and the median of |x - b| of its "
        "training descriptors and basis vectors is 12.7.");
  CHECK(tadah::mlip::descriptor_scale_note(s, "Kern_RBF", "").empty());
  DescriptorScale drawn = s;
  drawn.pairs = 100000;
  drawn.all_pairs = 14050000;
  CHECK(tadah::mlip::descriptor_scale_line(drawn, "Kern_RBF") ==
        "Kern_RBF: |x - b| of a training descriptor x and a basis vector b, "
        "over 100000 of 14050000 pairs (a fixed draw): median 12.7, 90% of "
        "them between 9.12 and 16.2");
  DescriptorScale among;
  among.measure = ScaleMeasure::Product;
  among.among_basis = true;
  among.pairs = among.all_pairs = 3;
  among.median = -0.5;
  among.low = -1.2;
  among.high = 3.4;
  CHECK(tadah::mlip::descriptor_scale_line(among, "Kern_Sigmoid") ==
        "Kern_Sigmoid: b.x of two basis vectors x and b, over all 3 pairs: "
        "median -0.5, 90% of them between -1.2 and 3.4");
  CHECK(tadah::mlip::descriptor_scale_note(among, "Kern_Sigmoid",
                                           "gamma 0.5, c 1") ==
        "MPARAMS gives Kern_Sigmoid gamma 0.5, c 1, and the median of b.x of "
        "its basis vectors is -0.5.");
  const DescriptorScale none;
  CHECK(tadah::mlip::descriptor_scale_line(none, "Kern_RBF").empty());
  CHECK(tadah::mlip::descriptor_scale_note(none, "Kern_RBF", "sigma 1")
            .empty());

  Context c;
  c.add("VERBOSE", 0);
  c.add("MPARAMS", "0.01");
  const tadah::models::Kern_RBF rbf(c);
  CHECK(tadah::mlip::kernel_parameters_text(rbf, c) == "sigma 0.01");
  CHECK(rbf.scale_measure() == ScaleMeasure::Distance);
  c.remove("MPARAMS");
  c.add("MPARAMS", "2 0.5 1.0");
  const tadah::models::Kern_Polynomial poly(c);
  CHECK(tadah::mlip::kernel_parameters_text(poly, c) == "d 2, gamma 0.5, c 1");
  CHECK(poly.scale_measure() == ScaleMeasure::Product);
  c.remove("MPARAMS");
  c.add("MPARAMS", "0.5 1.0");
  const tadah::models::Kern_Sigmoid sigmoid(c);
  CHECK(tadah::mlip::kernel_parameters_text(sigmoid, c) == "gamma 0.5, c 1");
  CHECK(sigmoid.scale_measure() == ScaleMeasure::Product);
  const tadah::models::Kern_Linear linear(c);
  CHECK(tadah::mlip::kernel_parameters_text(linear, c).empty());
  CHECK(linear.scale_measure() == ScaleMeasure::None);
  CHECK(tadah::models::Kern_Quadratic(c).scale_measure() == ScaleMeasure::None);
  CHECK(tadah::models::Kern_LQ(c).scale_measure() == ScaleMeasure::None);
}
