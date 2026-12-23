// SPDX-License-Identifier: LGPL-2.1-or-later
// The potential of tadah expand (models::eam_expand::potential) as
// pair_style tadah loads it (pair_coeff): of the synthetic bcc table of
// models/tests/synthetic_setfl.h.
#include "catch2/catch.hpp"

#include "../../models/tests/synthetic_setfl.h"

#include <tadah/core/periodic_table.h>
#include <tadah/models/eam/eam_expand.h>
#include <tadah/models/eam/eam_setfl_io.h>
#include <tadah/tadah.lammps/eam_collapse.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace ex = tadah::models::eam_expand;

/* Pins: pair_style tadah loads the potential of tadah expand as pair_coeff
 * does; its pair function, density and embedding function are those of
 * the expansion (to 1e-9 of their scale) and of the table on the fitted
 * range (within the targets), and the EAM fast path builds its tables.
 * Before the change: there is no expansion. */
TEST_CASE("pair_style tadah loads the potential of tadah expand",
          "[expand][eam_collapse]") {
  tadah::core::PeriodicTable::initialize();
  const std::string tag = std::to_string(::getpid());
  const std::string table_path = "expand_" + tag + ".eam.alloy";
  const std::string pot_path = "expand_" + tag + ".tadah";
  synthetic_setfl::write(table_path);
  tadah::models::EAMSetflIO table;
  table.read_setfl(table_path, "EAM");
  table.build_splines();
  std::remove(table_path.c_str());

  ex::Settings s;
  s.lattice = "bcc";
  s.a0 = 3.3;
  const ex::Expansion e(table, s);
  const ex::Result res = e.run();
  {
    std::ofstream os(pot_path);
    ex::potential(res, "Ta").write_potential(os, 17);
  }

  std::vector<std::string> args = {"*", "*", pot_path, "Ta"};
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  auto lt = std::make_unique<tadah::LammpsTadah>(4, argv.data());
  lt->initialize(4, argv.data());
  std::remove(pot_path.c_str());

  tadah::core::t_type w(lt->c.size("WEIGHTS"));
  lt->c.get<tadah::core::t_type>("WEIGHTS", w);
  const int Z = lt->Z[0];
  REQUIRE(Z == 73);
  tadah::CollapseScratch scratch;
  scratch.resize(lt->S.descriptor_size());
  const ex::Region &g = res.region;

  for (int i = 0; i <= 400; ++i) {
    const double r = g.r_min + (0.999 * g.rcut - g.r_min) * i / 400.0;
    double pv, pd, fv, fd, tv, td;
    tadah::phi_analytic(lt->S, w, Z, Z, r, scratch, pv, pd);
    res.phi.eval(r, fv, fd);
    e.table(ex::Curve::Phi, r, tv, td);
    INFO("phi at r = " << r);
    REQUIRE(std::fabs(pv - fv) <= 1e-9 * std::max(1.0, std::fabs(fv)));
    REQUIRE(std::fabs(pd - fd) <= 1e-9 * std::max(1.0, std::fabs(fd)));
    REQUIRE(std::fabs(pv - tv) <= res.phi.value_target);

    lt->S.dmb->eam_density(Z, Z, r, pv, pd);
    res.rho.eval(r, fv, fd);
    e.table(ex::Curve::Rho, r, tv, td);
    INFO("rho at r = " << r);
    REQUIRE(std::fabs(pv - fv) <= 1e-9 * std::max(1.0, std::fabs(fv)));
    REQUIRE(std::fabs(pd - fd) <= 1e-9 * std::max(1.0, std::fabs(fd)));
    REQUIRE(std::fabs(pv - tv) <= res.rho.value_target);
  }
  for (int i = 0; i <= 400; ++i) {
    const double q = g.rho_low + (g.rho_check - g.rho_low) * i / 400.0;
    double pv, pd, fv, fd, tv, td;
    lt->S.dmb->eam_embed(w, q, pv, pd);
    res.F.eval(q, fv, fd);
    e.table(ex::Curve::F, q, tv, td);
    INFO("F at rho = " << q);
    REQUIRE(std::fabs(pv - fv) <= 1e-9 * std::max(1.0, std::fabs(fv)));
    REQUIRE(std::fabs(pd - fd) <= 1e-9 * std::max(1.0, std::fabs(fd)));
    REQUIRE(std::fabs(pv - tv) <= res.F.value_target);
  }

  tadah::EamCollapseTables tables;
  std::string why;
  CHECK(tadah::build_eam_collapse(lt->S, w, {Z}, tadah::kSepticLayout, tables,
                                  why));
  INFO(why);
  CHECK(tables.valid);
  CHECK(tables.has_mb);
}
