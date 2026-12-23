// SPDX-License-Identifier: LGPL-2.1-or-later
// eam_ladder: the size that each function of `tadah expand` takes at each
// MAXBASIS given, with the measure M that picks it, for the acceptance
// check of the EAM expansion (acceptance.py, which runs it).
//
//   eam_ladder TABLE SMIN SMAX MAXBASIS...
//
// expands the single-element setfl TABLE with the default settings of
// tadah expand, the scan a/a0 from SMIN to SMAX and the crystal of its
// header (models::eam_expand), and prints for each MAXBASIS and each
// function, with 17 significant digits:
//   ladder <MAXBASIS> <phi|rho|F> <n> <value error> <value target>
//          <derivative error> <derivative target> <value met by some size>
//          <derivative met by some size> <M>
// (the two flags 0 or 1). A table that the expansion refuses, or a header
// without a crystal, exits with status 2 and the reason.

#include <tadah/models/eam/eam_expand.h>
#include <tadah/models/eam/eam_lattice.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <cstdio>
#include <exception>
#include <string>

namespace ex = tadah::models::eam_expand;

namespace {

int run(int argc, char **argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: eam_ladder TABLE SMIN SMAX MAXBASIS...\n");
    return 2;
  }
  tadah::models::EAMSetflIO table;
  table.read_setfl(argv[1], "setfl");
  table.build_splines();
  if (!tadah::models::eam_lattice::supported(table.lattice()) ||
      !(table.lattice_param() > 0.0)) {
    std::fprintf(stderr,
                 "eam_ladder: the header of %s gives no crystal of fcc, bcc "
                 "or hcp with a positive lattice constant\n",
                 argv[1]);
    return 2;
  }
  for (int i = 4; i < argc; ++i) {
    ex::Settings s;
    s.lattice = table.lattice();
    s.a0 = table.lattice_param();
    s.scan_min = std::stod(argv[2]);
    s.scan_max = std::stod(argv[3]);
    s.maxbasis = std::stoi(argv[i]);
    const ex::Expansion e(table, s);
    for (ex::Curve c : {ex::Curve::Phi, ex::Curve::Rho, ex::Curve::F}) {
      const ex::CurveFit f = e.ladder(c);
      std::printf("ladder %d %s %d %.17g %.17g %.17g %.17g %d %d %.17g\n",
                  s.maxbasis, ex::curve_name(c), f.n, f.value_error,
                  f.value_target, f.derivative_error, f.derivative_target,
                  f.value_met_by_some ? 1 : 0,
                  f.derivative_met_by_some ? 1 : 0, f.measure());
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "eam_ladder: %s\n", e.what());
    return 2;
  }
}
