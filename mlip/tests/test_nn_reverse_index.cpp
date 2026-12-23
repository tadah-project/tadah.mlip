// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nn_reverse_index.cpp
//
// The force and stress rows of a design matrix, and the force and stress
// predictions, need for neighbour k = (j, s) of atom i the position of the
// reverse entry (i, -s) in atom j's list (Structure::get_nn_iindex). NNFinder
// builds that index with the list (NNTable::rev); get_nn_iindex returns it,
// and searches atom j's list only for a table built otherwise.
//
// The cells here are smaller than twice the cutoff, so a pair of atoms is
// listed several times with different shifts and only the shift tells the
// entries apart.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/element.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/nn_table.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::core::Element;
using tadah::core::PeriodicTable;
using tadah::mlip::Atom;
using tadah::mlip::NNFinder;
using tadah::mlip::NNTable;
using tadah::mlip::StDescriptors;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Trainer;
using tadah::mlip::memory::MLIPWorkspaceManager;

std::uint64_t bits(double v) {
  std::uint64_t u;
  std::memcpy(&u, &v, sizeof u);
  return u;
}

/* A cell with rows (a, 0, 0), (shear a, a, 0), (-shear a / 2, shear a, a)
 * and Ta atoms at the fractional coordinates @p frac; its energy, forces
 * and stress smooth numbers. */
Structure make_cell(double a, double shear,
                    const std::vector<std::array<double, 3>> &frac,
                    std::size_t s) {
  Structure st;
  st.label = "cell " + std::to_string(s);
  st.cell.load(a, 0.0, 0.0, shear * a, a, 0.0, -0.5 * shear * a, shear * a, a);
  for (const auto &f : frac) {
    double r[3];
    for (int k = 0; k < 3; ++k)
      r[k] = f[0] * st.cell(0, k) + f[1] * st.cell(1, k) + f[2] * st.cell(2, k);
    st.add_atom(Atom(Element("Ta"), r[0], r[1], r[2], 0, 0, 0));
  }
  const double ds = static_cast<double>(s);
  st.energy = -8.1 * static_cast<double>(st.natoms()) + 0.3 * std::sin(ds);
  for (std::size_t i = 0; i < st.natoms(); ++i)
    for (int k = 0; k < 3; ++k)
      st.atoms[i].force[k] = 0.2 * std::sin(0.7 * i + 1.1 * k + 0.3 * ds);
  for (int x = 0; x < 3; ++x)
    for (int y = x; y < 3; ++y) {
      st.stress(x, y) = 0.02 * std::cos(0.9 * x + 1.7 * y + 0.5 * ds);
      st.stress(y, x) = st.stress(x, y);
    }
  return st;
}

/* Cells of 1 to 4 atoms with edges of 2.9 to 3.6 A: below twice the
 * cutoff of 5 A, so every pair repeats. */
StructureDB training_db() {
  StructureDB db;
  db.add(make_cell(2.90, 0.08, {{0.10, 0.20, 0.30}}, 0));
  db.add(make_cell(3.30, 0.05,
                   {{0.00, 0.01, 0.02}, {0.48, 0.52, 0.05}, {0.27, 0.55, 0.51}},
                   1));
  db.add(make_cell(3.45, -0.04,
                   {{0.01, -0.02, 0.00}, {0.52, 0.47, 0.03},
                    {0.49, 0.02, 0.53}, {-0.03, 0.51, 0.48}},
                   2));
  db.add(make_cell(3.15, 0.07,
                   {{0.02, -0.01, 0.00}, {0.33, 0.31, 0.36}, {0.68, 0.64, 0.70}},
                   3));
  db.add(make_cell(3.60, 0.02,
                   {{0.00, 0.00, 0.03}, {0.46, 0.50, 0.01},
                    {0.53, 0.04, 0.47}, {0.02, 0.55, 0.52}},
                   4));
  db.add(make_cell(3.22, -0.06,
                   {{0.01, 0.03, -0.02}, {0.51, 0.43, 0.10}, {0.22, 0.61, 0.57}},
                   5));
  return db;
}

/* The position of (i, -s) in atom j's list for neighbour k = (j, s) of
 * atom i, by a search of the whole list; the list's size if absent. */
std::size_t search_reverse(const NNTable &t, std::size_t i, std::size_t k) {
  const std::size_t j = t.idx[i][k];
  const tadah::core::Vec3d s = t.shift[i][k];
  for (std::size_t x = 0; x < t.idx[j].size(); ++x)
    if (t.idx[j][x] == i && t.shift[j][x][0] == -s[0] &&
        t.shift[j][x][1] == -s[1] && t.shift[j][x][2] == -s[2])
      return x;
  return t.idx[j].size();
}

/* @p st with a copy of its table without the reverse index. */
void drop_reverse_index(Structure &st) {
  auto t = std::make_shared<NNTable>(*st.nn);
  t->rev.clear();
  st.nn = t;
}

/* D2_Blip of 3 functions on Ta, Cut_Cos at 5 A, FORCE and STRESS, the
 * MODEL @p model. */
Context make_context(const std::vector<std::string> &model) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_Blip 3 3 Ta Ta");
  c.add("CGRID2B", "2.8 3.5 4.2");
  c.add("SGRID2B", "2.0 2.0 2.0");
  c.add("TYPEMB", "DM_Dummy Ta Ta");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("RCUTMB", 5.0);
  c.add("DIMER", "false 0 false");
  c.add("FORCE", "true");
  c.add("STRESS", "true");
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("VERBOSE", 0);
  for (const std::string &m : model) c.add("MODEL", m);
  if (model[1] == "Kern_RBF") c.add("MPARAMS", 1.0);
  c.add("SBASIS", 5);
  c.add("LAMBDA", 0);
  c.add("OALGO", 1);
  return c;
}

/* The force and stress rows of every structure of @p db, the fitted
 * weights and the predicted forces and stresses of a fit of @p db in
 * @p c, with the tables NNFinder builds, or (@p search) with copies of
 * them without the reverse index. */
std::vector<double> fit_values(const std::vector<std::string> &model,
                               bool search) {
  Context c = make_context(model);
  StructureDB db = training_db();
  MLIPWorkspaceManager ws;
  Trainer tr(c, ws);
  tr.nnf.calc(db, tr.context);
  for (std::size_t s = 0; s < db.size(); ++s) {
    REQUIRE(db(s).nn->rev.size() == db(s).natoms());
    if (search) drop_reverse_index(db(s));
  }

  std::vector<double> out;
  const std::size_t cols = tr.fb->get_phi_cols(tr.context);
  for (std::size_t s = 0; s < db.size(); ++s) {
    const Structure &st = db(s);
    const StDescriptors d = tr.dc.calc(st);
    tadah::core::phi_type phi(3 * st.natoms() + 6, cols);
    std::size_t row = 0;
    tr.fb->calc_phi_force_rows(phi, row, st, d);
    tr.fb->calc_phi_stress_rows(phi, row, st, d);
    REQUIRE(row == 3 * st.natoms() + 6);
    for (std::size_t r = 0; r < phi.rows(); ++r)
      for (std::size_t q = 0; q < phi.cols(); ++q) out.push_back(phi(r, q));
  }

  tr.model->train(db, tr.dc);
  const auto &w = tr.model->get_weights();
  REQUIRE(w.size() > 0);
  for (std::size_t q = 0; q < w.size(); ++q) out.push_back(w[q]);

  const StructureDB predicted = tr.model->predict(db);
  for (std::size_t s = 0; s < predicted.size(); ++s) {
    for (const Atom &a : predicted(s).atoms)
      for (int k = 0; k < 3; ++k) out.push_back(a.force[k]);
    for (int x = 0; x < 3; ++x)
      for (int y = 0; y < 3; ++y) out.push_back(predicted(s).stress(x, y));
  }
  return out;
}

}  // namespace

/* NNFinder fills NNTable::rev for every entry, and each entry is the one
 * a search of atom j's list finds; get_nn_iindex returns it. Before the
 * change: NNTable had no reverse index (this file did not compile). */
TEST_CASE("NNFinder builds the reverse-neighbour index with the list",
          "[nn][nn_reverse_index]") {
  PeriodicTable::initialize();
  const double cutoff = 5.0;
  const StructureDB db = training_db();
  for (std::size_t s = 0; s < db.size(); ++s) {
    INFO("structure " << s);
    Structure st = db(s);
    NNFinder().calc(st, cutoff);
    const NNTable &t = *st.nn;
    REQUIRE(t.rev.size() == st.natoms());
    std::size_t repeated = 0;
    for (std::size_t i = 0; i < st.natoms(); ++i) {
      INFO("atom " << i);
      REQUIRE(t.rev[i].size() == t.idx[i].size());
      REQUIRE(t.idx[i].size() > 0);
      for (std::size_t k = 0; k < t.idx[i].size(); ++k) {
        INFO("entry " << k);
        if (k > 0 && t.idx[i][k] == t.idx[i][k - 1]) ++repeated;
        const std::size_t x = search_reverse(t, i, k);
        REQUIRE(x < t.idx[t.idx[i][k]].size());
        CHECK(t.rev[i][k] == x);
        CHECK(st.get_nn_iindex(i, t.idx[i][k], k) == x);
      }
    }
    CHECK(repeated > 0);  // pairs repeat with different shifts
  }
}

/* A table without the index (built otherwise) is searched: the same
 * answer for every entry. */
TEST_CASE("get_nn_iindex searches a table without the reverse index",
          "[nn][nn_reverse_index]") {
  PeriodicTable::initialize();
  Structure st = training_db()(2);
  NNFinder().calc(st, 5.0);
  const std::shared_ptr<const NNTable> built = st.nn;
  drop_reverse_index(st);
  REQUIRE(st.nn->rev.empty());
  for (std::size_t i = 0; i < st.natoms(); ++i)
    for (std::size_t k = 0; k < built->idx[i].size(); ++k)
      CHECK(st.get_nn_iindex(i, built->idx[i][k], k) == built->rev[i][k]);
}

/* The force and stress rows of the design matrix, the fitted weights and
 * the predicted forces and stresses are the same, bit for bit, with the
 * index and with the search, for each kind of row: BF_Linear,
 * BF_Polynomial2, Kern_Linear and a kernel of a basis (Kern_RBF). */
TEST_CASE("The design matrix, the fitted weights and the predictions are "
          "the same with the reverse index and with the search",
          "[nn][nn_reverse_index][fit]") {
  PeriodicTable::initialize();
  const std::vector<std::vector<std::string>> models = {
      {"M_BLR", "BF_Linear"},
      {"M_BLR", "BF_Polynomial2"},
      {"M_KRR", "Kern_Linear", "1"},
      {"M_KRR", "Kern_RBF", "1"}};
  for (const auto &model : models) {
    DYNAMIC_SECTION(model[0] << " " << model[1]) {
      const std::vector<double> indexed = fit_values(model, false);
      const std::vector<double> searched = fit_values(model, true);
      REQUIRE(indexed.size() == searched.size());
      std::size_t nonzero = 0;
      for (std::size_t q = 0; q < indexed.size(); ++q) {
        INFO("value " << q);
        CHECK(bits(indexed[q]) == bits(searched[q]));
        if (indexed[q] != 0.0) ++nonzero;
      }
      CHECK(nonzero > indexed.size() / 2);
    }
  }
}

/* A copy of a built table filtered to a smaller cutoff (entries removed
 * from both lists of a pair, so it stays symmetric) clears the index, as
 * NNTable::rev says: get_nn_iindex then searches the filtered lists and
 * finds the reverse entry of every remaining pair. The built table's index
 * no longer fits the filtered lists, which is why it is cleared. */
TEST_CASE("get_nn_iindex searches a filtered copy of a built table",
          "[nn][nn_reverse_index]") {
  PeriodicTable::initialize();
  Structure st = training_db()(2);
  NNFinder().calc(st, 5.0);
  const std::shared_ptr<const NNTable> built = st.nn;
  const double kept = 4.0;
  auto t = std::make_shared<NNTable>();
  t->cutoff = kept;
  t->idx.resize(st.natoms());
  t->shift.resize(st.natoms());
  t->disp.resize(st.natoms());
  std::size_t removed = 0;
  for (std::size_t i = 0; i < st.natoms(); ++i)
    for (std::size_t k = 0; k < built->idx[i].size(); ++k) {
      const std::size_t j = built->idx[i][k];
      double r2 = 0.0;
      for (int c = 0; c < 3; ++c) {
        const double d = st.atoms[j].position[c] + built->disp[i][k][c] -
                         st.atoms[i].position[c];
        r2 += d * d;
      }
      if (r2 >= kept * kept) {
        ++removed;
        continue;
      }
      t->idx[i].push_back(j);
      t->shift[i].push_back(built->shift[i][k]);
      t->disp[i].push_back(built->disp[i][k]);
    }
  REQUIRE(removed > 0);
  REQUIRE(t->rev.empty());
  st.nn = t;
  std::size_t moved = 0;
  for (std::size_t i = 0; i < st.natoms(); ++i)
    for (std::size_t k = 0; k < t->idx[i].size(); ++k) {
      INFO("atom " << i << " entry " << k);
      const std::size_t x = search_reverse(*t, i, k);
      REQUIRE(x < t->idx[t->idx[i][k]].size());
      CHECK(st.get_nn_iindex(i, t->idx[i][k], k) == x);
    }
  // The built table's index would point elsewhere for some entry.
  for (std::size_t i = 0; i < st.natoms(); ++i)
    for (std::size_t k = 0; k < t->idx[i].size() && k < built->rev[i].size(); ++k)
      if (built->rev[i][k] != search_reverse(*t, i, k)) ++moved;
  CHECK(moved > 0);
}
