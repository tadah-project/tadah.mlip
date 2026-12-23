// SPDX-License-Identifier: LGPL-2.1-or-later
// test_design_matrix_size.cpp
//
// The design matrix that the start report of tadah train gives is the one
// that the fit then allocates: the size that a model gives before its fit
// (M_Tadah_Base::design_matrix_size() with model_weight_count() columns,
// plus the rows of the training structures, DesignMatrixSize::add()) is,
// for M_BLR with BF_Linear and BF_Polynomial2 and for M_KRR with
// Kern_Linear and Kern_RBF (SBASIS columns, of a basis drawn only as the
// fit starts), each with FORCE and STRESS true and false, row for row and
// column for column the size that the fit asks of the workspace manager it
// is given, and its matrices are those that the workspace holds: the design
// matrix and its copy, 8 bytes for each number. M_KRR implementation 2
// gives none (0 matrices) and keeps no rows to predict from. The start
// report of tadah train checks the rows and columns of a run of each
// against the size that its fit logs.
// Before the change: no model gives the size of its design matrix before
// its fit.
//
// The fits that follow one another on one workspace manager, as the
// evaluations of a nested fit do, use the memory of the first, and none of
// its values. Two trainers that live at once on one manager each keep the
// rows of their own fit.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/element.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/design_matrix/design_matrix.h>
#include <tadah/mlip/design_matrix/design_matrix_size.h>
#include <tadah/mlip/fit_balance.h>
#include <tadah/mlip/memory/design_matrix_workspace.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/models/m_blr.h>
#include <tadah/mlip/models/m_krr.h>
#include <tadah/mlip/normaliser.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/weight_provisioning.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::core::Element;
using tadah::mlip::Atom;
using tadah::mlip::DesignMatrixSize;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Trainer;
using tadah::mlip::memory::DesignMatrixWorkspace;
using tadah::mlip::memory::MLIPWorkspaceManager;

/* A workspace manager that records each workspace that a fit asks for,
 * counts those it lets go, and keeps how many held the last one, itself
 * among them, as the next was asked for. */
struct Recording : MLIPWorkspaceManager {
  struct Ask {
    std::size_t m, n;
    bool wcopy;
  };
  std::vector<Ask> asked;
  std::weak_ptr<DesignMatrixWorkspace> last;
  std::size_t let_go = 0;
  long holders = 0;
  std::shared_ptr<DesignMatrixWorkspace>
  getDesignMatrixWorkspace(std::size_t m, std::size_t n,
                           bool wcopy) override {
    asked.push_back({m, n, wcopy});
    holders = last.use_count();
    const auto w = MLIPWorkspaceManager::getDesignMatrixWorkspace(m, n, wcopy);
    last = w;
    return w;
  }
  void releaseDesignMatrixWorkspace(DesignMatrixWorkspace *w) override {
    if (w) ++let_go;
    MLIPWorkspaceManager::releaseDesignMatrixWorkspace(w);
  }
};

/* D2_Blip of 3 functions on Ta (DSIZE 3), Cut_Cos at 5 A, the MODEL
 * @p model, FORCE @p force and STRESS @p stress. */
Context make_context(const std::vector<std::string> &model, bool force,
                     bool stress) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_Blip");
  c.add("TYPE2B", 3);
  c.add("TYPE2B", 3);
  c.add("TYPE2B", "Ta");
  c.add("TYPE2B", "Ta");
  c.add("CGRID2B", "2.8 3.5 4.2");
  c.add("SGRID2B", "2.0 2.0 2.0");
  c.add("TYPEMB", "DM_Dummy");
  c.add("TYPEMB", "Ta");
  c.add("TYPEMB", "Ta");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("RCUTMB", 5.0);
  c.add("DIMER", "false");
  c.add("DIMER", 0);
  c.add("DIMER", "false");
  c.add("FORCE", force ? "true" : "false");
  c.add("STRESS", stress ? "true" : "false");
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("VERBOSE", 0);
  for (const std::string &m : model) c.add("MODEL", m);
  if (model[1] == "Kern_RBF") c.add("MPARAMS", 1.0);
  c.add("LAMBDA", 0);
  c.add("SBASIS", 5);
  return c;
}

/* A sheared cell of edge @p a with Ta atoms at the fractional
 * coordinates @p frac, its energy, forces and stress smooth numbers. */
Structure make_cell(double a, double shear,
                    const std::vector<std::array<double, 3>> &frac,
                    std::size_t s) {
  Structure st;
  st.cell.load(a, 0.0, 0.0, shear * a, a, 0.0, 0.0, shear * a, a);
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

/* Five cells of 3 and 4 atoms (17 atoms): every atomic descriptor differs,
 * so that a kernel draws its basis. */
StructureDB training_db() {
  StructureDB db;
  db.add(make_cell(3.30, 0.05,
                   {{0.00, 0.01, 0.02}, {0.48, 0.52, 0.05}, {0.27, 0.55, 0.51}},
                   0));
  db.add(make_cell(3.45, -0.04,
                   {{0.01, -0.02, 0.00}, {0.52, 0.47, 0.03},
                    {0.49, 0.02, 0.53}, {-0.03, 0.51, 0.48}},
                   1));
  db.add(make_cell(3.15, 0.07,
                   {{0.02, -0.01, 0.00}, {0.33, 0.31, 0.36}, {0.68, 0.64, 0.70}},
                   2));
  db.add(make_cell(3.60, 0.02,
                   {{0.00, 0.00, 0.03}, {0.46, 0.50, 0.01},
                    {0.53, 0.04, 0.47}, {0.02, 0.55, 0.52}},
                   3));
  db.add(make_cell(3.22, -0.06,
                   {{0.01, 0.03, -0.02}, {0.51, 0.43, 0.10}, {0.22, 0.61, 0.57}},
                   4));
  return db;
}

/* A Trainer of @p c with the workspaces of @p ws; @p size: the size that
 * its model gives before its fit of @p db, which follows; @p predicted:
 * the structures that the fit predicts from the rows it keeps, or the
 * refusal of a fit that keeps none. */
struct Fitted {
  Context c;
  Trainer tr;
  DesignMatrixSize size;
  StructureDB predicted;
  std::string refusal;
  Fitted(Context context, const StructureDB &db, Recording &ws)
      : c(std::move(context)), tr(c, ws) {
    const std::size_t cols =
        tadah::mlip::model_weight_count(*tr.fb, tr.context);
    size = tr.model->design_matrix_size(cols);
    size.add(db);
    StructureDB data = db;
    tr.train(data);
    predict_again(data);
  }
  /* Sets predicted, or refusal, from the rows that the model keeps now. */
  void predict_again(StructureDB data) {
    predicted = StructureDB();
    refusal.clear();
    try {
      predicted = tr.model->predict(data);
    } catch (const std::runtime_error &e) {
      refusal = e.what();
    }
  }
};

/* training_db() with the cells in the reverse order and other energies: as
 * many rows, each of other values. */
StructureDB other_db() {
  const StructureDB db = training_db();
  StructureDB out;
  for (std::size_t s = db.size(); s-- > 0;) {
    out.add(db(s));
    out(out.size() - 1).energy += 0.4 * std::cos(static_cast<double>(s));
  }
  return out;
}

/* Checks that the fits @p a and @p b have the same weights, predictions of
 * their structures and balance table, to rounding: the last bits of a solve
 * may follow the alignment of its memory. */
void check_same_fit(const Fitted &a, const Fitted &b) {
  const auto same = [](double x) {
    return Approx(x).epsilon(1e-8).margin(1e-10);
  };
  const auto &wa = a.tr.model->get_weights();
  const auto &wb = b.tr.model->get_weights();
  REQUIRE(wa.size() == wb.size());
  for (std::size_t i = 0; i < wa.size(); ++i) CHECK(wa(i) == same(wb(i)));
  CHECK(a.refusal.empty());
  CHECK(b.refusal.empty());
  REQUIRE(a.predicted.size() == b.predicted.size());
  for (std::size_t s = 0; s < a.predicted.size(); ++s) {
    const Structure &p = a.predicted(s), &q = b.predicted(s);
    CHECK(p.energy == same(q.energy));
    REQUIRE(p.natoms() == q.natoms());
    for (std::size_t i = 0; i < p.natoms(); ++i)
      for (int k = 0; k < 3; ++k)
        CHECK(p.atoms[i].force[k] == same(q.atoms[i].force[k]));
    for (int x = 0; x < 3; ++x)
      for (int y = 0; y < 3; ++y)
        CHECK(p.stress(x, y) == same(q.stress(x, y)));
  }
  const auto ta = a.tr.model->fit_balance(), tb = b.tr.model->fit_balance();
  CHECK(ta.none.empty());
  REQUIRE(ta.rows.size() == tb.rows.size());
  for (std::size_t r = 0; r < ta.rows.size(); ++r) {
    CHECK(ta.rows[r].n == tb.rows[r].n);
    CHECK(ta.rows[r].rmse == same(tb.rows[r].rmse));
  }
}

}  // namespace

TEST_CASE("The design matrix that a model gives before its fit is the one "
          "that its fit allocates",
          "[DesignMatrixSize]") {
  const StructureDB db = training_db();
  REQUIRE(db.size() == 5);
  REQUIRE(db.calc_natoms() == 17);
  const struct {
    std::vector<std::string> model;
    std::size_t cols;
  } models[] = {{{"M_BLR", "BF_Linear"}, 3},
                {{"M_BLR", "BF_Polynomial2"}, 6},  // 3 x 4 / 2 products
                {{"M_KRR", "Kern_Linear"}, 3},
                {{"M_KRR", "Kern_RBF"}, 5}};       // SBASIS
  for (const auto &m : models)
    for (const bool force : {true, false})
      for (const bool stress : {true, false}) {
        DYNAMIC_SECTION(m.model[0] << " " << m.model[1] << ", FORCE " << force
                                   << ", STRESS " << stress) {
          Recording ws;
          const Fitted f(make_context(m.model, force, stress), db, ws);
          const DesignMatrixSize &size = f.size;
          // 1 row for each structure, 3 for each atom with FORCE, 6 for
          // each structure with STRESS, then 1 for each column.
          CHECK(size.cols == m.cols);
          CHECK(size.energies == 5);
          CHECK(size.forces == (force ? 3 * 17 : 0));
          CHECK(size.stresses == (stress ? 6 * 5 : 0));
          CHECK(size.rows() == size.data_rows() + m.cols);
          CHECK(size.matrices == 2);
          CHECK(size.bytes() == size.rows() * m.cols * 8);
          // The fit solves for that many weights, and predicts the
          // structures of the fit from the rows that it keeps.
          CHECK(f.tr.model->get_weights().size() == size.cols);
          CHECK(f.refusal.empty());
          CHECK(f.predicted.size() == db.size());
          // The fit asks for that size once, with the copy, and the
          // workspace holds the two matrices of it.
          REQUIRE(ws.asked.size() == 1);
          CHECK(ws.asked[0].m == size.rows());
          CHECK(ws.asked[0].n == size.cols);
          CHECK(ws.asked[0].wcopy);
          const auto held = ws.last.lock();
          REQUIRE(held != nullptr);
          CHECK(held->Phi.rows() == size.rows());
          CHECK(held->Phi.cols() == size.cols);
          CHECK(held->Phi_cpy.rows() == size.rows());
          CHECK(held->Phi_cpy.cols() == size.cols);
          CHECK(size.matrices * size.bytes() ==
                (held->Phi.size() + held->Phi_cpy.size()) *
                    sizeof(double));
        }
      }
}

/* Pins: of three fits on one workspace manager, each by a Trainer that is
 * destroyed before the next one, the second, of as many rows of other
 * values, uses the workspace of the first; the third,
 * of fewer rows, gets a new one. The weights, the predictions and the
 * balance table of each are those of the same fit on a manager of its own.
 * Before the fix: fails for M_KRR, which asked nothing of the manager it
 * was given and allocated its design matrix anew in every fit. */
TEST_CASE("Fits that follow one another on one workspace manager use one "
          "workspace",
          "[DesignMatrixSize]") {
  const StructureDB first = training_db(), second = other_db();
  StructureDB third;
  for (std::size_t s = 0; s < 4; ++s) third.add(second(s));
  const std::vector<std::vector<std::string>> models = {
      {"M_BLR", "BF_Linear"}, {"M_KRR", "Kern_Linear"}, {"M_KRR", "Kern_RBF"}};
  for (const auto &model : models) {
    DYNAMIC_SECTION(model[0] << " " << model[1]) {
      const Context c = make_context(model, true, true);
      auto fit = [&c](const StructureDB &db, Recording &ws) {
        const Fitted f(c, db, ws);
        Recording own;
        check_same_fit(f, Fitted(c, db, own));
      };
      Recording ws;
      fit(first, ws);
      REQUIRE(ws.asked.size() == 1);
      const DesignMatrixWorkspace *const workspace = ws.last.lock().get();
      fit(second, ws);
      REQUIRE(ws.asked.size() == 2);
      CHECK(ws.let_go == 0);
      CHECK(ws.last.lock().get() == workspace);
      fit(third, ws);
      REQUIRE(ws.asked.size() == 3);
      CHECK(ws.let_go == 1);
    }
  }
}

/* Pins: a design matrix built again lets its rows go before it asks for a
 * workspace: a build of as many rows uses the same one, and one of fewer rows
 * finds that no one but the manager holds the last, which is freed before
 * the next is allocated. So one design matrix never holds two workspaces. */
TEST_CASE("A design matrix built again uses its workspace again",
          "[DesignMatrixSize]") {
  StructureDB first = training_db(), second = other_db(), fewer;
  for (std::size_t s = 0; s < 4; ++s) fewer.add(second(s));
  Context c = make_context({"M_BLR", "BF_Linear"}, true, true);
  Recording ws;
  Trainer tr(c, ws);
  for (StructureDB *db : {&first, &second, &fewer}) tr.nnf.calc(*db, tr.context);
  tadah::mlip::Normaliser norm(tr.context);
  tadah::mlip::DesignMatrix<tadah::mlip::DM_Function_Base &> dm(
      *tr.fb, tr.context, ws);
  dm.build(first, norm, tr.dc, true);
  const DesignMatrixWorkspace *const workspace = dm.ws.get();
  dm.build(second, norm, tr.dc, true);
  REQUIRE(ws.asked.size() == 2);
  CHECK(ws.holders == 1);
  CHECK(ws.let_go == 0);
  CHECK(dm.ws.get() == workspace);
  dm.build(fewer, norm, tr.dc, true);
  REQUIRE(ws.asked.size() == 3);
  CHECK(ws.holders == 1);
  CHECK(ws.let_go == 1);
}

/* Pins: with two trainers on one workspace manager, the first predicts its
 * structures (predict(StructureDB&)) and gives its balance table after the
 * fit of the second as before it, and the second gives those of the same fit
 * on a manager of its own: for a second fit of as many rows of other values,
 * of more rows (its stresses too) and of fewer (a structure less).
 * Before the fix: the second fit replaced the rows of the first (as many
 * rows: other predictions without a message, no table) or freed them (more
 * or fewer: a read of freed memory). */
TEST_CASE("Two trainers on one workspace manager keep the rows of their fits",
          "[DesignMatrixSize]") {
  const StructureDB first = training_db(), second = other_db();
  StructureDB fewer;
  for (std::size_t s = 0; s < 4; ++s) fewer.add(second(s));
  const struct {
    const char *name;
    const StructureDB &db;
    bool stress;
  } others[] = {{"as many rows", second, false},
                {"more rows", second, true},
                {"fewer rows", fewer, false}};
  const std::vector<std::vector<std::string>> models = {
      {"M_BLR", "BF_Linear"}, {"M_KRR", "Kern_Linear"}, {"M_KRR", "Kern_RBF"}};
  for (const auto &model : models)
    for (const auto &other : others) {
      DYNAMIC_SECTION(model[0] << " " << model[1] << ", " << other.name) {
        const Context ca = make_context(model, true, false);
        const Context cb = make_context(model, true, other.stress);
        Recording ws, own_a, own_b;
        const Fitted ref_a(ca, first, own_a), ref_b(cb, other.db, own_b);
        Fitted a(ca, first, ws);
        Fitted b(cb, other.db, ws);
        a.predict_again(first);
        check_same_fit(a, ref_a);
        check_same_fit(b, ref_b);
      }
    }
}

TEST_CASE("M_KRR implementation 2 builds no design matrix and gives none",
          "[DesignMatrixSize]") {
  const StructureDB db = training_db();
  for (const char *kernel : {"Kern_Linear", "Kern_RBF"}) {
    DYNAMIC_SECTION(kernel) {
      Recording ws;
      const Fitted f(make_context({"M_KRR", kernel, "2"}, false, false), db,
                     ws);
      CHECK(f.size.matrices == 0);
      CHECK(ws.asked.empty());
      CHECK(f.refusal.find("builds no design matrix") != std::string::npos);
    }
  }
}
