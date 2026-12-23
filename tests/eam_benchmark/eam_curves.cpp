// SPDX-License-Identifier: LGPL-2.1-or-later
// eam_curves: the three functions of an EAM-form Tadah! potential, as
// pair_style tadah evaluates them, for the EAM benchmark
// (eam_benchmark.py, which runs it).
//
//   eam_curves POT ELEMENT R_LO R_HI NR RHO_LO RHO_HI NRHO
//
// loads POT as pair_coeff does (LammpsTadah, element ELEMENT) and prints
//   rcut <pair cutoff> <density cutoff>
//   r <r> <phi> <phi'> <rho> <rho'>       NR lines, r from R_LO to R_HI
//   F <rho> <F> <F'>                      NRHO lines, rho from RHO_LO to RHO_HI
// with 17 significant digits. phi is the pair term of the 2b descriptor's
// own calc_all (tadah::phi_analytic, the function the collapse tables of the
// pair style are sampled from), rho the descriptor's eam_density() and F its
// eam_embed() with the potential's weights: the analytic functions, as the
// pair style uses them below its certified table range and within its
// tolerance above it. phi is 0 at and beyond the pair cutoff, rho beyond the
// density cutoff, as in the pair style's EAM kernel.
//
// A potential that is not a linear model without bias, NORM or DIMER whose
// many-body descriptor is EAM-form (D2 + DM_Embed or DM_REAM) is refused
// with exit status 2.

#include <tadah/core/periodic_table.h>
#include <tadah/tadah.lammps/eam_collapse.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

std::vector<double> grid(const double lo, const double hi, const int n) {
  std::vector<double> x(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i)
    x[static_cast<std::size_t>(i)] =
        n == 1 ? lo : lo + (hi - lo) * static_cast<double>(i) / (n - 1);
  return x;
}

int run(int argc, char **argv) {
  if (argc != 9) {
    std::fprintf(stderr,
                 "usage: eam_curves POT ELEMENT R_LO R_HI NR RHO_LO RHO_HI NRHO\n");
    return 2;
  }
  const std::string pot = argv[1];
  const std::string element = argv[2];
  const double r_lo = std::stod(argv[3]);
  const double r_hi = std::stod(argv[4]);
  const int nr = std::stoi(argv[5]);
  const double rho_lo = std::stod(argv[6]);
  const double rho_hi = std::stod(argv[7]);
  const int nrho = std::stoi(argv[8]);
  if (nr < 1 || nrho < 1) {
    std::fprintf(stderr, "eam_curves: NR and NRHO must be at least 1\n");
    return 2;
  }

  tadah::core::PeriodicTable::initialize();
  std::vector<std::string> args = {"*", "*", pot, element};
  std::vector<char *> argp;
  for (auto &a : args) argp.push_back(&a[0]);
  auto lt = std::make_unique<tadah::LammpsTadah>(4, argp.data());
  lt->initialize(4, argp.data());

  const auto &S = lt->S;
  if (!(lt->linear && !lt->norm && lt->bias == 0 && !lt->dimer &&
        lt->init2b && lt->initmb && S.d2b && S.dmb && S.dmb->eam_form())) {
    std::fprintf(stderr,
                 "eam_curves: %s is not an EAM-form potential: a linear model "
                 "without BIAS, NORM or DIMER, with a pair descriptor and an "
                 "EAM-form many-body descriptor (DM_Embed, DM_REAM)\n",
                 pot.c_str());
    return 2;
  }

  tadah::core::t_type w(lt->c.size("WEIGHTS"));
  lt->c.get<tadah::core::t_type>("WEIGHTS", w);
  const int Z = lt->Z[0];
  tadah::CollapseScratch scratch;
  scratch.resize(S.descriptor_size());
  const double rc_phi = S.d2b->get_rcut();
  const double rc_rho = S.dmb->get_rcut();

  std::printf("rcut %.17g %.17g\n", rc_phi, rc_rho);
  for (const double r : grid(r_lo, r_hi, nr)) {
    double phi = 0.0, dphi = 0.0, rho = 0.0, drho = 0.0;
    if (r < rc_phi) tadah::phi_analytic(S, w, Z, Z, r, scratch, phi, dphi);
    if (r < rc_rho) S.dmb->eam_density(Z, Z, r, rho, drho);
    std::printf("r %.17g %.17g %.17g %.17g %.17g\n", r, phi, dphi, rho, drho);
  }
  for (const double q : grid(rho_lo, rho_hi, nrho)) {
    double F = 0.0, dF = 0.0;
    S.dmb->eam_embed(w, q, F, dF);
    std::printf("F %.17g %.17g %.17g\n", q, F, dF);
  }
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "eam_curves: %s\n", e.what());
    return 2;
  }
}
