// SPDX-License-Identifier: LGPL-2.1-or-later
// DM_mEAD<F>::calc_dXijdri_dtheta, the derivative of the force descriptor in
// a parameter, with more channels (CGRIDMB values) than the 64 that its
// scratch buffers hold on the stack.

#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/dm/dm_func.h>
#include <tadah/models/descriptors/dm/dm_mEAD.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

// F_SQRT (every SEMBFUNC value 1) with its second derivative, so that the
// kernel gives the derivatives in CGRIDMB, SGRIDMB, RCUTMB and WATOM. No
// registered function of one output per channel has one.
class SqrtWithSecond : public F_SQRT {
public:
  using F_SQRT::F_SQRT;
  bool calc_d2F(double rho, size_t, double &out) const override {
    out = -0.25 * std::pow(std::abs(rho) + 1e-10, -1.5);
    return true;
  }
};

struct Parameters {
  std::vector<double> cgrid, sgrid;
  double rcut = 5.0, watom = 1.3;

  explicit Parameters(std::size_t n) {
    for (std::size_t c = 0; c < n; ++c) {
      const double t = static_cast<double>(c) / static_cast<double>(n);
      cgrid.push_back(1.0 + 3.0 * t);
      sgrid.push_back(0.4 + 0.2 * t);
    }
  }

  double &value(const std::string &key, std::size_t k) {
    if (key == "CGRIDMB") return cgrid[k];
    if (key == "SGRIDMB") return sgrid[k];
    return key == "RCUTMB" ? rcut : watom;
  }

  Context context(const std::string &type) const {
    PeriodicTable::initialize();
    const std::string n = std::to_string(cgrid.size());
    std::ostringstream o;
    o.precision(17);
    o << "VERBOSE 0\nBIAS false\nMODEL M_BLR BF_Linear\nATOM Ta\nWATOM "
      << watom << "\nINIT2B false\nINITMB true\nRCTYPEMB Cut_Poly7\nRCUTMB "
      << rcut << "\nTYPEMB " << type << " 1 " << n << ' ' << n << ' '
      << (type == "DM_mRLR" ? n : "0") << ' ' << n << " Ta Ta\nCGRIDMB";
    for (double v : cgrid) o << ' ' << v;
    o << "\nSGRIDMB";
    for (double v : sgrid) o << ' ' << v;
    if (type == "DM_mRLR") {
      o << "\nCEMBFUNC";
      for (std::size_t c = 0; c < cgrid.size(); ++c) o << " 1";
    }
    o << "\nSEMBFUNC";
    for (std::size_t c = 0; c < cgrid.size(); ++c) o << " 1";
    o << '\n';
    std::istringstream in(o.str());
    return CoreUserConfigParser().parse(in);
  }
};

// The neighbours of one atom, all within the cutoff. Every coordinate is
// positive, so no density of L = 0 or L = 1 is near 0, where the square
// root has no derivative.
const std::vector<Vec3d> kNeighbours{
    Vec3d(1.3, 0.4, 0.6), Vec3d(0.5, 1.9, 0.7), Vec3d(0.9, 0.8, 2.2)};

// The force descriptor of the first pair.
template <typename F>
fd_type force(const Parameters &p, const std::string &type) {
  DM_mEAD<F> d(p.context(type));
  Cut_Poly7 cut(p.rcut);
  d.set_fcut(&cut, false);
  rho_type rho;
  d.init_rhoi(rho);
  rho.set_zero();
  for (const auto &v : kNeighbours)
    d.calc_rho(73, 73, std::sqrt(v * v), v * v, v, rho);
  aed_type aed(d.size());
  aed.set_zero();
  d.calc_aed(rho, aed);
  fd_type fd(d.size());
  fd.set_zero();
  const Vec3d &v = kNeighbours[0];
  d.calc_dXijdri(73, 73, std::sqrt(v * v), v * v, v, rho, fd);
  return fd;
}

// Its derivative in value `pos` (from 1) of `key`; `owned` is what the
// kernel returns.
template <typename F>
fd_type force_dtheta(const Parameters &p, const std::string &type,
                     const std::string &key, int pos, bool &owned) {
  DM_mEAD<F> d(p.context(type));
  Cut_Poly7 cut(p.rcut);
  d.set_fcut(&cut, false);
  rho_type rho, drho;
  d.init_rhoi(rho);
  d.init_rhoi(drho);
  rho.set_zero();
  drho.set_zero();
  for (const auto &v : kNeighbours) {
    d.calc_rho(73, 73, std::sqrt(v * v), v * v, v, rho);
    d.calc_drhoi_dtheta(key, pos, 73, 73, std::sqrt(v * v), v * v, v, drho);
  }
  aed_type aed(d.size());
  aed.set_zero();
  d.calc_aed(rho, aed);
  fd_type dfd(d.size());
  dfd.set_zero();
  const Vec3d &v = kNeighbours[0];
  owned = d.calc_dXijdri_dtheta(key, pos, 73, 73, std::sqrt(v * v), v * v, v,
                                rho, drho, dfd);
  return dfd;
}

const std::vector<std::string> kKeys{"RCUTMB", "CGRIDMB", "SGRIDMB", "WATOM"};

// The value of `key` to differentiate in: the last of a grid of n values,
// the only one of a scalar.
int last_position(const std::string &key, std::size_t n) {
  return key == "CGRIDMB" || key == "SGRIDMB" ? static_cast<int>(n) : 1;
}

} // namespace

/* Pins: the kernel of DM_mRLR and DM_mSQRT takes 65 and 200 channels as it
 * takes 64: it writes nothing outside its buffers and reports each
 * derivative as not its own (the functions have no second derivative), with
 * the output left at 0.
 * Before the fix: from 65 channels it wrote past two arrays of 64 values: a
 * stack-buffer-overflow with AddressSanitizer and an abort with
 * _GLIBCXX_ASSERTIONS at 65 channels, a crash of a Debug build (GCC 13) at
 * 200; a Release build passed, its compiler having removed the writes. */
TEMPLATE_TEST_CASE("The force derivative kernel of DM_mRLR and DM_mSQRT takes "
                   "more than 64 channels",
                   "[MODELS][dm_mead][dtheta][force]", F_RLR, F_SQRT) {
  const std::string type = DM_mEAD_name<TestType>::value;
  for (std::size_t n : {64, 65, 200}) {
    const Parameters p(n);
    for (const auto &key : kKeys) {
      CAPTURE(type, n, key);
      bool owned = true;
      const fd_type dfd = force_dtheta<TestType>(
          p, type, key, last_position(key, n), owned);
      CHECK_FALSE(owned);
      for (std::size_t i = 0; i < 2 * n; ++i)
        for (std::size_t k = 0; k < 3; ++k) REQUIRE(dfd(i, k) == 0.0);
    }
  }
}

/* Pins: with a function of one output per channel that has a second
 * derivative, the kernel's derivative of every channel agrees with the
 * central difference of the force descriptor for 64, 65 and 200 channels.
 * Before the fix: it fails in a Release build too, with a wrong derivative in
 * RCUTMB at 65 channels. */
TEST_CASE("The force derivative of every channel past the 64th agrees with "
          "the central difference",
          "[MODELS][dm_mead][dtheta][force][parity]") {
  const double h = 1e-5;
  for (std::size_t n : {64, 65, 200}) {
    const Parameters p(n);
    for (const auto &key : kKeys) {
      const int pos = last_position(key, n);
      bool owned = false;
      const fd_type dfd =
          force_dtheta<SqrtWithSecond>(p, "DM_mSQRT", key, pos, owned);
      CAPTURE(n, key);
      REQUIRE(owned);
      Parameters plus = p, minus = p;
      plus.value(key, pos - 1) += h;
      minus.value(key, pos - 1) -= h;
      const fd_type fp = force<SqrtWithSecond>(plus, "DM_mSQRT");
      const fd_type fm = force<SqrtWithSecond>(minus, "DM_mSQRT");
      double largest = 0;
      for (std::size_t i = 0; i < 2 * n; ++i)
        for (std::size_t k = 0; k < 3; ++k) {
          const double fd = (fp(i, k) - fm(i, k)) / (2 * h);
          CAPTURE(i, k);
          REQUIRE(dfd(i, k) == Approx(fd).epsilon(1e-6).margin(1e-7));
          largest = std::max(largest, std::abs(dfd(i, k)));
        }
      REQUIRE(largest > 1e-3);
    }
  }
}
