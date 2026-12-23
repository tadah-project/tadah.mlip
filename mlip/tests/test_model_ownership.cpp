// SPDX-License-Identifier: LGPL-2.1-or-later
// test_model_ownership.cpp
//
// What a Trainer, a DesignMatrix and the models M_BLR and M_KRR own is
// freed once: none of them is copied, a model that was moved keeps its
// workspace, and a Trainer whose constructor throws frees what it had built.
//
// Data: four rattled Ta cells of 2 atoms, D2_Blip with 3 functions, Cut_Cos
// at 5 A, INITMB false (DSIZE 3), energies only.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/design_matrix/design_matrix.h>
#include <tadah/mlip/design_matrix/functions/basis_functions/dm_bf_linear.h>
#include <tadah/mlip/design_matrix/functions/kernels/dm_kern_linear.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/models/m_blr.h>
#include <tadah/mlip/models/m_krr.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>

#include <cmath>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace {

using tadah::core::Context;
using tadah::core::Element;
using tadah::core::PeriodicTable;
using tadah::core::Registry;
using tadah::mlip::Atom;
using tadah::mlip::DesignMatrix;
using tadah::mlip::DM_BF_Linear;
using tadah::mlip::DM_Function_Base;
using tadah::mlip::DM_Kern_Linear;
using tadah::mlip::M_BLR;
using tadah::mlip::M_KRR;
using tadah::mlip::M_Tadah_Base;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Trainer;
using tadah::mlip::memory::IMLIPWorkspaceManager;
using tadah::mlip::memory::MLIPWorkspaceManager;

template <class T>
constexpr bool copies =
    std::is_copy_constructible<T>::value || std::is_copy_assignable<T>::value;

Context make_context(const std::string &model, const std::string &fn) {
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
  c.add("FORCE", "false");
  c.add("STRESS", "false");
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("VERBOSE", 0);
  c.add("MODEL", model);
  c.add("MODEL", fn);
  c.add("LAMBDA", 0);
  c.add("OALGO", 1);
  return c;
}

StructureDB training_db() {
  StructureDB db;
  for (int s = 0; s < 4; ++s) {
    const double a = 3.2 + 0.1 * s;
    Structure st;
    st.cell.load(a, 0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, a);
    st.add_atom(Atom(Element("Ta"), 0.0, 0.0, 0.0, 0, 0, 0));
    st.add_atom(Atom(Element("Ta"), (0.48 + 0.02 * s) * a, 0.52 * a, 0.5 * a,
                     0, 0, 0));
    st.energy = -16.2 + 0.37 * std::sin(1.3 * s + 0.2);
    db.add(st);
  }
  return db;
}

/* A type registered as @p name for the time of this object. */
template <class Reg, class T>
struct Registered {
  std::string name;
  explicit Registered(const std::string &n) : name(n) {
    typename Reg::template Register<T> add(n);
  }
  ~Registered() { Reg::instance().erase(name); }
};

/* The basis functions and the models of them that are alive. */
int functions_alive = 0;
int models_alive = 0;

struct CountedFunction : DM_BF_Linear {
  explicit CountedFunction(const Context &c) : DM_BF_Linear(c) {
    ++functions_alive;
  }
  ~CountedFunction() override { --functions_alive; }
};

/* An M_BLR that Trainer refuses once it is built: it changes DSIZE, which
 * require_descriptor_layout() compares. */
struct RefusedModel : M_BLR<> {
  RefusedModel(DM_Function_Base &f, Context &c, IMLIPWorkspaceManager &ws)
      : M_BLR<>(f, c, ws) {
    ++models_alive;
    c.remove("DSIZE");
    c.addInternal("DSIZE", 99);
  }
  ~RefusedModel() override { --models_alive; }
};

/* Moves a fitted model and compares what both predict for the data. */
template <class M>
void check_moved(const std::string &model, const std::string &fn) {
  PeriodicTable::initialize();
  Context c = make_context(model, fn);
  MLIPWorkspaceManager ws;
  Trainer tr(c, ws);  // its descriptors
  StructureDB db = training_db();
  tr.nnf.calc(db, tr.context);
  Context mc = tr.context;
  M a(mc);
  a.train(db, tr.dc);
  const StructureDB before = a.predict(db);
  M b(std::move(a));
  const StructureDB after = b.predict(db);
  REQUIRE(after.size() == before.size());
  for (std::size_t s = 0; s < before.size(); ++s)
    CHECK(after(s).energy == before(s).energy);
}

}  // namespace

/* Pins: a Trainer, a DesignMatrix and the models are not copied.
 * Before the fix: fails, each was copied with the pointers to what it owns,
 * which the copy and the original both freed (AddressSanitizer:
 * heap-use-after-free). */
TEST_CASE("A Trainer and its design matrix and model are not copied",
          "[model_ownership]") {
  CHECK_FALSE(copies<Trainer>);
  CHECK_FALSE(copies<DesignMatrix<DM_BF_Linear>>);
  CHECK_FALSE(copies<DesignMatrix<DM_Function_Base &>>);
  CHECK_FALSE(copies<M_BLR<DM_BF_Linear>>);
  CHECK_FALSE(copies<M_BLR<>>);
  CHECK_FALSE(copies<M_KRR<DM_Kern_Linear>>);
  CHECK_FALSE(copies<M_KRR<>>);
  // dc and the model refer to members of the Trainer.
  CHECK_FALSE(std::is_move_constructible<Trainer>::value);
}

/* Pins: a fitted model that was moved, as a function that returns it may
 * do, predicts its training data from the rows of its fit, to the bit.
 * Before the fix: heap-use-after-free, the move was a copy. */
TEST_CASE("A moved model keeps its fit", "[model_ownership]") {
  SECTION("M_BLR") { check_moved<M_BLR<DM_BF_Linear>>("M_BLR", "BF_Linear"); }
  SECTION("M_KRR") {
    check_moved<M_KRR<DM_Kern_Linear>>("M_KRR", "Kern_Linear");
  }
}

/* Pins: a Trainer whose constructor throws has freed the basis function and
 * the model that it had built: for a model with no such name, and for one
 * refused after it was built. Under AddressSanitizer's leak check nothing
 * is lost.
 * Before the fix: fails, functions_alive is 1 after the first and models_alive
 * 1 after the second. */
TEST_CASE("A Trainer that refuses its model frees what it built",
          "[model_ownership]") {
  PeriodicTable::initialize();
  const Registered<Registry<DM_Function_Base, const Context &>,
                   CountedFunction>
      function("BF_Counted");
  const Registered<Registry<M_Tadah_Base, DM_Function_Base &, Context &,
                            IMLIPWorkspaceManager &>,
                   RefusedModel>
      refused("M_Refused");
  MLIPWorkspaceManager ws;
  functions_alive = models_alive = 0;

  SECTION("no such model") {
    Context c = make_context("M_XXX", "BF_Counted");
    REQUIRE_THROWS_AS(Trainer(c, ws), std::runtime_error);
  }
  SECTION("a model refused after it was built") {
    Context c = make_context("M_Refused", "BF_Counted");
    REQUIRE_THROWS_AS(Trainer(c, ws), std::logic_error);
  }
  CHECK(functions_alive == 0);
  CHECK(models_alive == 0);
}
