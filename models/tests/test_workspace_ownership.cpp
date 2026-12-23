// SPDX-License-Identifier: LGPL-2.1-or-later
// test_workspace_ownership.cpp
//
// Who frees the workspace manager of OLS and of the training models: the
// object that made it, once; the caller, a manager that the caller gives.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/functions/basis_functions/bf_linear.h>
#include <tadah/models/functions/kernels/kern_linear.h>
#include <tadah/models/m_blr_train.h>
#include <tadah/models/m_krr_train.h>
#include <tadah/models/memory/models_workspace_manager.h>
#include <tadah/models/ols.h>

#include <type_traits>
#include <utility>

namespace {

using tadah::core::Context;
using tadah::core::Matrix;
using tadah::core::t_type;
using tadah::models::BF_Linear;
using tadah::models::Kern_Linear;
using tadah::models::M_BLR_Train;
using tadah::models::M_KRR_Train;
using tadah::models::OLS;
using tadah::models::memory::ModelsWorkspaceManager;

template <class T>
constexpr bool copies =
    std::is_copy_constructible<T>::value || std::is_copy_assignable<T>::value;

/* y = 2 + 3 x at x = 0, 1, 2, solved by @p ols. */
void check_line(OLS &ols) {
  Matrix A(3, 2);
  t_type b(3), w(2);
  for (int i = 0; i < 3; ++i) {
    A(i, 0) = 1.0;
    A(i, 1) = i;
    b(i) = 2.0 + 3.0 * i;
  }
  ols.solve(A, b, w);
  CHECK(w(0) == Approx(2.0).epsilon(1e-12));
  CHECK(w(1) == Approx(3.0).epsilon(1e-12));
}

}  // namespace

/* Pins: OLS, M_BLR_Train and M_KRR_Train are not copied.
 * Before the fix: fails, each was copied with the pointer to the workspace
 * manager that it had made, which both then freed. */
TEST_CASE("OLS and the training models are not copied",
          "[workspace_ownership]") {
  CHECK_FALSE(copies<OLS>);
  CHECK_FALSE(copies<M_BLR_Train<BF_Linear>>);
  CHECK_FALSE(copies<M_KRR_Train<Kern_Linear>>);
}

/* Pins: an OLS that was moved, with a manager of its own or the caller's,
 * solves as it did, and a function may return one.
 * Before the fix: heap-use-after-free, the move was a copy. */
TEST_CASE("A moved OLS keeps its workspace manager", "[workspace_ownership]") {
  CHECK(std::is_move_constructible<OLS>::value);
  SECTION("its own") {
    OLS a;
    check_line(a);
    OLS b(std::move(a));
    check_line(b);
  }
  SECTION("the caller's") {
    ModelsWorkspaceManager ws;
    {
      OLS a(ws);
      check_line(a);
      OLS b(std::move(a));
      check_line(b);
    }
    OLS c(ws);
    check_line(c);
  }
}

/* Pins: a model that is given a manager of the caller after it made one of
 * its own frees its own alone.
 * Before the fix: the model freed the caller's manager, here an object on
 * the stack (free(): invalid pointer). */
TEST_CASE("setWorkspaceManager leaves the manager to the caller",
          "[workspace_ownership]") {
  Context c;
  c.add("VERBOSE", 0);
  ModelsWorkspaceManager ws;
  {
    M_BLR_Train<BF_Linear> m(c);
    m.setWorkspaceManager(&ws);
  }
  OLS ols(ws);
  check_line(ols);
}
