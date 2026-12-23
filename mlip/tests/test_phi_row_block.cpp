// SPDX-License-Identifier: LGPL-2.1-or-later
// test_phi_row_block.cpp
//
// The design matrix is stored by columns, its leading dimension the row
// count. When that count is a multiple of 512, the entries of one row lie
// a multiple of 4 KiB apart and map to one set of the L1 data cache. The
// force and stress rows used to be assembled by adding each neighbour
// pair's contribution straight into every column of the design matrix, so
// each addition evicted the lines the next one needed: the assembly ran 4
// times slower on an Intel Xeon and about 20 times on AMD Zen 2 at such a
// row count, and one structure more or fewer removed the slowdown.
//
// What prevents it: the rows of one atom (force) or one structure (energy,
// stress) are summed apart from the design matrix, where a row is
// contiguous, and each entry of the design matrix then gets one addition.
// A timing check would be fragile on shared machines; this test holds the
// property instead. It fills the design matrix with a large value C whose
// spacing is coarser than the contributions: one addition per entry gives
// C + (the sum computed from zero), the same sum rounded once, while one
// addition per pair rounds after each pair and gives other values.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/element.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/st_descriptors.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/trainer.h>
#include <tadah/models/functions/kernels/kern_base.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

using tadah::core::Context;
using tadah::core::Element;
using tadah::core::PeriodicTable;
using tadah::core::phi_type;
using tadah::mlip::Atom;
using tadah::mlip::NNFinder;
using tadah::mlip::StDescriptors;
using tadah::mlip::Structure;
using tadah::mlip::Trainer;
using tadah::mlip::memory::MLIPWorkspaceManager;

namespace {

constexpr double kRcut = 5.0;

// Four Ta atoms off their bcc sites in a 3.3 A cubic cell: every atom has
// tens of neighbours within kRcut, with contributions of different sizes.
Structure ta4() {
  const double a = 3.3;
  const double f[4][3] = {{0.02, 0.01, 0.00}, {0.51, 0.47, 0.03},
                          {0.04, 0.49, 0.52}, {0.48, 0.03, 0.55}};
  Structure st;
  st.label = "Ta4";
  st.cell.load(a, 0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, a);
  for (const auto &fi : f)
    st.add_atom(Atom(Element("Ta"), fi[0] * a, fi[1] * a, fi[2] * a,
                     0.0, 0.0, 0.0));
  return st;
}

Context make_context(const std::vector<std::string> &model,
                     const std::vector<std::string> &mparams) {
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
  c.add("RCUT2B", kRcut);
  c.add("RCUTMB", kRcut);
  c.add("DIMER", "false");
  c.add("DIMER", 0);
  c.add("DIMER", "false");
  c.add("FORCE", "true");
  c.add("STRESS", "true");
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("VERBOSE", 0);
  for (const auto &t : model) c.add("MODEL", t);
  for (const auto &t : mparams) c.add("MPARAMS", t);
  c.add("LAMBDA", 0);
  c.add("OALGO", 1);
  return c;
}

enum class Rows { energy, force, stress };

void calc_rows(Trainer &tr, Rows which, phi_type &Phi, const Structure &st,
               const StDescriptors &sd) {
  std::size_t row = 0;
  switch (which) {
    case Rows::energy: tr.fb->calc_phi_energy_row(Phi, row, st, sd); break;
    case Rows::force: tr.fb->calc_phi_force_rows(Phi, row, st, sd); break;
    case Rows::stress: tr.fb->calc_phi_stress_rows(Phi, row, st, sd); break;
  }
  REQUIRE(row == Phi.rows());
}

}  // namespace

TEST_CASE("Design-matrix rows: every entry of an atom's or a structure's "
          "rows gets one addition, whatever the function",
          "[phi_row_block]") {
  PeriodicTable::initialize();
  struct Spec {
    std::vector<std::string> model, mparams;
    bool kernel;
  };
  const std::vector<Spec> specs = {
      {{"M_BLR", "BF_Linear"}, {}, false},
      {{"M_BLR", "BF_Polynomial2"}, {}, false},
      {{"M_BLR", "BF_Expand"}, {"2"}, false},
      {{"M_KRR", "Kern_Linear"}, {}, false},
      {{"M_KRR", "Kern_Quadratic"}, {}, true},  // DM_Kern_Base's rows
  };
  Structure st = ta4();
  NNFinder nnf;
  nnf.calc(st, kRcut);
  REQUIRE(st.nn_size(0) > 10);

  for (const Spec &s : specs) {
    DYNAMIC_SECTION(s.model[0] << " " << s.model[1]) {
      MLIPWorkspaceManager ws;
      Context ctx = make_context(s.model, s.mparams);
      Trainer tr(ctx, ws);
      const StDescriptors sd = tr.dc.calc(st);
      if (s.kernel) {
        // Three basis vectors: the AEDs of atoms 0, 1 and 2.
        const std::size_t dim = sd.get_aed(0).size();
        tadah::core::Matrix basis(dim, 3);
        for (std::size_t b = 0; b < 3; ++b)
          for (std::size_t i = 0; i < dim; ++i)
            basis(i, b) = sd.get_aed(b)(i);
        auto *kern = dynamic_cast<tadah::models::Kern_Base *>(tr.fb);
        REQUIRE(kern != nullptr);
        kern->set_basis(basis);
      }
      const std::size_t ncols =
          s.kernel ? std::size_t(3) : tr.fb->get_phi_cols(tr.context);
      REQUIRE(ncols > 0);

      for (Rows which : {Rows::energy, Rows::force, Rows::stress}) {
        const std::size_t nrows = which == Rows::energy ? 1
                                  : which == Rows::force ? 3 * st.natoms()
                                                         : 6;
        INFO("rows " << (which == Rows::energy  ? "energy"
                         : which == Rows::force ? "force"
                                                : "stress"));
        phi_type zero(nrows, ncols);
        for (std::size_t i = 0; i < nrows * ncols; ++i) zero[i] = 0.0;
        calc_rows(tr, which, zero, st, sd);
        double scale = 0.0;
        for (std::size_t i = 0; i < nrows * ncols; ++i)
          scale = std::max(scale, std::fabs(zero[i]));
        REQUIRE(scale > 0.0);

        // C's spacing is a quarter to a half of the largest entry.
        const double C = std::ldexp(1.0, std::ilogb(scale) + 50);
        phi_type filled(nrows, ncols);
        for (std::size_t i = 0; i < nrows * ncols; ++i) filled[i] = C;
        calc_rows(tr, which, filled, st, sd);
        for (std::size_t j = 0; j < ncols; ++j)
          for (std::size_t i = 0; i < nrows; ++i) {
            INFO("Phi(" << i << "," << j << ")");
            CHECK(filled(i, j) == C + zero(i, j));
          }
      }
    }
  }
}
