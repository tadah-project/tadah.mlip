// SPDX-License-Identifier: LGPL-2.1-or-later
// test_fd_storage.cpp
//
// The force descriptors of a structure (StDescriptors::fd) are views of one
// buffer (StDescriptors::fd_storage), taken from a pool of the thread and
// given back to it, so a loop that computes the descriptors of one
// structure after another, as the design matrix of every evaluation of a
// nested fit does, allocates nothing per pair and, after its first pass,
// nothing at all. Before the change each fd_type allocated its own values,
// one allocation per pair of every structure in every evaluation.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/element.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/detail/fd_storage.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/st_descriptors.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace {

using tadah::core::Context;
using tadah::core::Element;
using tadah::core::PeriodicTable;
using tadah::mlip::Atom;
using tadah::mlip::StDescriptors;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Trainer;
using tadah::mlip::detail::FdStorage;
using tadah::mlip::memory::MLIPWorkspaceManager;

std::uint64_t bits(double v) {
  std::uint64_t u;
  std::memcpy(&u, &v, sizeof u);
  return u;
}

/* A sheared cell of edge @p a with Ta atoms at the fractional coordinates
 * @p frac; its energy, forces and stress smooth numbers. */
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

/* Cells of 1 to 4 atoms, the largest (in pairs) not the first. */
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
  return db;
}

/* D2_Blip of 3 functions and DM_EAD on Ta, Cut_Cos at 5 A, FORCE and
 * STRESS, the MODEL @p model. */
Context make_context(const std::vector<std::string> &model) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.add("INIT2B", "true");
  c.add("INITMB", "true");
  c.add("TYPE2B", "D2_Blip 3 3 Ta Ta");
  c.add("CGRID2B", "2.8 3.5 4.2");
  c.add("SGRID2B", "2.0 2.0 2.0");
  c.add("TYPEMB", "DM_EAD 0 2 2 Ta Ta");
  c.add("CGRIDMB", "2.5 3.5");
  c.add("SGRIDMB", "1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("RCUTMB", 4.5);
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

/* Every force descriptor value of @p d, atom by atom and pair by pair. */
std::vector<double> fd_values(const StDescriptors &d) {
  std::vector<double> out;
  for (const auto &atom : d.fd)
    for (const auto &f : atom)
      for (std::size_t k = 0; k < 3; ++k)
        for (std::size_t r = 0; r < f.rows(); ++r) out.push_back(f(r, k));
  return out;
}

/* The force and stress rows of every structure of @p db, then the fitted
 * weights and the predicted forces and stresses of a fit of @p db, as
 * @p tr computes them now. */
std::vector<double> fit_values(Trainer &tr, StructureDB &db) {
  std::vector<double> out;
  const std::size_t cols = tr.fb->get_phi_cols(tr.context);
  for (std::size_t s = 0; s < db.size(); ++s) {
    const Structure &st = db(s);
    const StDescriptors d = tr.dc.calc(st);
    tadah::core::phi_type phi(3 * st.natoms() + 6, cols);
    std::size_t row = 0;
    tr.fb->calc_phi_force_rows(phi, row, st, d);
    tr.fb->calc_phi_stress_rows(phi, row, st, d);
    for (std::size_t r = 0; r < phi.rows(); ++r)
      for (std::size_t q = 0; q < phi.cols(); ++q) out.push_back(phi(r, q));
  }
  tr.model->train(db, tr.dc);
  const auto &w = tr.model->get_weights();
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

bool same_bits(const std::vector<double> &a, const std::vector<double> &b) {
  if (a.size() != b.size()) return false;
  for (std::size_t q = 0; q < a.size(); ++q)
    if (bits(a[q]) != bits(b[q])) return false;
  return true;
}

}  // namespace

/* The force descriptors of a structure are views of its storage, one
 * after another, and the storage of each structure computed in a loop is
 * the thread's pooled buffer: after the first pass over the structures,
 * further passes and two fits allocate no buffer.
 * Before the change: there was no pooled storage (this did not compile);
 * each force descriptor allocated its own values. */
TEST_CASE("Force descriptors take no allocation per pair after the first "
          "evaluation",
          "[fd_storage]") {
  PeriodicTable::initialize();
  Context c = make_context({"M_BLR", "BF_Linear"});
  StructureDB db = training_db();
  MLIPWorkspaceManager ws;
  Trainer tr(c, ws);
  tr.nnf.calc(db, tr.context);
  const std::size_t dsize = tr.context.get<std::size_t>("DSIZE");
  REQUIRE(dsize > 0);

  auto pass = [&]() {
    for (std::size_t s = 0; s < db.size(); ++s) {
      INFO("structure " << s);
      const StDescriptors d = tr.dc.calc(db(s));
      const double *begin = d.fd_storage.data();
      std::size_t pairs = 0;
      for (std::size_t i = 0; i < db(s).natoms(); ++i) {
        REQUIRE(d.fd[i].size() == db(s).nn_size(i));
        for (std::size_t k = 0; k < d.fd[i].size(); ++k) {
          // pair after pair, each 3 DSIZE values
          REQUIRE(d.fd[i][k].ptr() == begin + 3 * dsize * pairs);
          ++pairs;
        }
      }
      REQUIRE(pairs > 0);
      REQUIRE(d.fd_storage.capacity() >= 3 * dsize * pairs);
    }
  };
  pass();
  const std::size_t after_first = FdStorage::allocations();
  CHECK(after_first > 0);
  pass();
  pass();
  CHECK(FdStorage::allocations() == after_first);
  // Two fits, each of a trainer of its own, as two evaluations.
  tr.model->train(db, tr.dc);
  tr.model->predict(db);
  const std::size_t after_fit = FdStorage::allocations();
  Context c2 = make_context({"M_BLR", "BF_Linear"});
  Trainer tr2(c2, ws);
  tr2.model->train(db, tr2.dc);
  tr2.model->predict(db);
  CHECK(FdStorage::allocations() == after_fit);
}

/* A reused buffer holds the values of an earlier structure: the force
 * descriptors of the next structure start from 0 all the same. */
TEST_CASE("A reused buffer of force descriptors starts from 0",
          "[fd_storage]") {
  PeriodicTable::initialize();
  Context c = make_context({"M_BLR", "BF_Linear"});
  StructureDB db = training_db();
  MLIPWorkspaceManager ws;
  Trainer tr(c, ws);
  tr.nnf.calc(db, tr.context);
  const std::vector<double> fresh = fd_values(StDescriptors(db(1), tr.context));
  {
    FdStorage dirty(1 << 16);
    for (std::size_t q = 0; q < dirty.capacity(); ++q)
      dirty.data()[q] = std::numeric_limits<double>::quiet_NaN();
  }  // back to the pool
  const std::size_t before = FdStorage::allocations();
  const StDescriptors d(db(1), tr.context);
  CHECK(FdStorage::allocations() == before);  // the dirty buffer, reused
  const std::vector<double> zeroed = fd_values(d);
  REQUIRE(zeroed.size() == fresh.size());
  REQUIRE(zeroed.size() > 0);
  for (std::size_t q = 0; q < zeroed.size(); ++q) {
    INFO("value " << q);
    CHECK(bits(zeroed[q]) == bits(0.0));
    CHECK(bits(fresh[q]) == bits(0.0));
  }
}

/* A copy of a StDescriptors owns its force descriptors: the same values,
 * not views of the original's buffer, and they outlive it. */
TEST_CASE("A copy of the descriptors of a structure owns its force "
          "descriptors",
          "[fd_storage]") {
  PeriodicTable::initialize();
  Context c = make_context({"M_BLR", "BF_Linear"});
  StructureDB db = training_db();
  MLIPWorkspaceManager ws;
  Trainer tr(c, ws);
  tr.nnf.calc(db, tr.context);
  StDescriptors copy;
  std::vector<double> values;
  {
    const StDescriptors d = tr.dc.calc(db(2));
    values = fd_values(d);
    copy = d;
    CHECK(copy.fd_storage.capacity() == 0);
    CHECK(copy.fd[0][0].ptr() != d.fd[0][0].ptr());
  }
  {
    // The original's buffer is reused and overwritten.
    const StDescriptors other = tr.dc.calc(db(4));
    REQUIRE(other.fd.size() > 0);
  }
  CHECK(same_bits(fd_values(copy), values));
}

/* The force and stress rows, the fitted weights and the predicted forces
 * and stresses are the same, bit for bit, on one thread, again with the
 * pool a fit left behind, again after its buffer was filled with NaN,
 * and (a build with OpenMP) on four threads at once that each compute them
 * three times; a descriptor set made on one thread and destroyed on
 * another gives its buffer to the other's pool, which reuses it.
 * BF_Linear, BF_Polynomial2, Kern_Linear and Kern_RBF. */
TEST_CASE("Fits are the same, bit for bit, with reused and dirty pools and "
          "on several threads",
          "[fd_storage][fit]") {
  PeriodicTable::initialize();
  const std::vector<std::vector<std::string>> models = {
      {"M_BLR", "BF_Linear"},
      {"M_BLR", "BF_Polynomial2"},
      {"M_KRR", "Kern_Linear", "1"},
      {"M_KRR", "Kern_RBF", "1"}};
  for (const auto &model : models) {
    DYNAMIC_SECTION(model[0] << " " << model[1]) {
      auto run = [&model]() {
        Context c = make_context(model);
        StructureDB db = training_db();
        MLIPWorkspaceManager ws;
        Trainer tr(c, ws);
        tr.nnf.calc(db, tr.context);
        return fit_values(tr, db);
      };
      const std::vector<double> first = run();
      REQUIRE(first.size() > 0);
      CHECK(same_bits(run(), first));
      {
        FdStorage dirty(1 << 16);
        for (std::size_t q = 0; q < dirty.capacity(); ++q)
          dirty.data()[q] = std::numeric_limits<double>::quiet_NaN();
      }
      CHECK(same_bits(run(), first));
#ifdef _OPENMP
      std::vector<int> same(4, 0);
      int team = 0;
#pragma omp parallel num_threads(4)
      {
#pragma omp single
        team = omp_get_num_threads();
        int ok = 1;
        for (int r = 0; r < 3; ++r) ok &= same_bits(run(), first) ? 1 : 0;
        same[omp_get_thread_num()] = ok;
      }
      REQUIRE(team == 4);
      for (int t = 0; t < 4; ++t) {
        INFO("thread " << t);
        CHECK(same[t] == 1);
      }
#endif
    }
  }

#ifdef _OPENMP
  SECTION("made on one thread, destroyed on another") {
    Context c = make_context({"M_BLR", "BF_Linear"});
    StructureDB db = training_db();
    MLIPWorkspaceManager ws;
    Trainer tr(c, ws);
    tr.nnf.calc(db, tr.context);
    StDescriptors made;
    std::vector<double> values, again;
    std::size_t before = 0, after = 1;
    int team = 0;
#pragma omp parallel num_threads(2)
    {
      if (omp_get_thread_num() == 0) {
        team = omp_get_num_threads();
        made = tr.dc.calc(db(4));
        values = fd_values(made);
      }
#pragma omp barrier
      if (omp_get_thread_num() == 1) {
        { StDescriptors gone = std::move(made); }  // into this thread's pool
        before = FdStorage::allocations();
        const StDescriptors d = tr.dc.calc(db(4));
        after = FdStorage::allocations();
        again = fd_values(d);
      }
    }
    REQUIRE(team == 2);
    CHECK(after == before);  // the buffer given back, reused
    CHECK(same_bits(again, values));
  }
#endif
}
