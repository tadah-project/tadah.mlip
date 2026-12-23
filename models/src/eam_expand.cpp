// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/eam/eam_expand.h>

#include <tadah/core/finite.h>
#include <tadah/core/number_format.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/eam/eam_lattice.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace tadah {
namespace models {
namespace eam_expand {

namespace {

constexpr int kPerInterval = 16;        // samples per knot interval
constexpr double kOutsideWeight = 0.1;  // weight of the continuations
constexpr int kScanPoints = 36;         // points of the lattice scan
constexpr int kErrorPoints = 4000;      // intervals of the error grids
constexpr double kEvA3ToGPa = 160.21766208;

/* The value rounded to 6 significant digits: the region is a closed
 * formula of rounded inputs, so a last-bit difference of a lattice sum
 * does not move a grid. */
double round6(double x) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.6g", x);
  return std::strtod(buf, nullptr);
}

/* The peak-normalised quintic B-spline B5(x) (support |x| < 3) and its
 * first and second derivatives, as D2_Blip5 and DM_Embed evaluate it. */
void b5(double x, double &v, double &d, double &d2) {
  const double a = std::fabs(x);
  v = d = d2 = 0.0;
  if (a >= 3.0) return;
  const auto term = [&](double t, double coef) {
    const double t2 = t * t, t3 = t2 * t, t4 = t2 * t2;
    v += coef * t4 * t;
    d -= 5.0 * coef * t4;
    d2 += 20.0 * coef * t3;
  };
  term(3.0 - a, 1.0);
  if (a < 2.0) term(2.0 - a, -6.0);
  if (a < 1.0) term(1.0 - a, 15.0);
  v /= 66.0;
  d *= (x < 0.0 ? -1.0 : 1.0) / 66.0;
  d2 /= 66.0;
}

double b5v(double x) {
  double v, d, d2;
  b5(x, v, d, d2);
  return v;
}

/* Givens QR of a least-squares problem, row by row in a fixed order. The
 * columns are nint banded ones (a row's nonzeros among them lie in W + 1
 * consecutive columns) followed by m border columns that any row may hold.
 * R is stored as its band and its border part. */
class BandedQR {
public:
  static constexpr int W = 5;
  BandedQR(int nint, int m)
      : nint_(nint), m_(m), n_(nint + m),
        band_(static_cast<std::size_t>(nint) * (W + 1), 0.0),
        border_(static_cast<std::size_t>(nint + m) * m, 0.0),
        qtb_(nint + m, 0.0), row_(nint, 0.0), rowb_(m, 0.0) {}

  /* Adds the row whose banded entries are vals[0 .. cnt) at the columns
   * j0 .. j0 + cnt - 1 (cnt <= W + 1), whose border entries are bvals[0 ..
   * m) (nullptr: none) and whose right-hand side is b. */
  void add(int j0, const double *vals, int cnt, const double *bvals,
           double b) {
    for (int t = 0; t < cnt; ++t) row_[j0 + t] = vals[t];
    for (int t = 0; t < m_; ++t) rowb_[t] = bvals ? bvals[t] : 0.0;
    int hi = j0 + cnt - 1;
    for (int j = j0; j <= hi; ++j) {
      const double bj = row_[j];
      if (bj == 0.0) continue;
      double *Rj = &band_[static_cast<std::size_t>(j) * (W + 1)];
      double c, s;
      rotation(Rj[0], bj, c, s);
      row_[j] = 0.0;
      const int kmax = std::min(W, nint_ - 1 - j);
      for (int k = 1; k <= kmax; ++k) {
        const double rk = Rj[k], wk = row_[j + k];
        Rj[k] = c * rk + s * wk;
        row_[j + k] = -s * rk + c * wk;
      }
      hi = std::max(hi, j + kmax);
      double *Bj = &border_[static_cast<std::size_t>(j) * m_];
      for (int t = 0; t < m_; ++t) {
        const double rk = Bj[t], wk = rowb_[t];
        Bj[t] = c * rk + s * wk;
        rowb_[t] = -s * rk + c * wk;
      }
      const double q = qtb_[j];
      qtb_[j] = c * q + s * b;
      b = -s * q + c * b;
    }
    for (int t = 0; t < m_; ++t) {
      const double bj = rowb_[t];
      if (bj == 0.0) continue;
      const int j = nint_ + t;
      double *Bj = &border_[static_cast<std::size_t>(j) * m_];
      double c, s;
      rotation(Bj[t], bj, c, s);
      rowb_[t] = 0.0;
      for (int u = t + 1; u < m_; ++u) {
        const double rk = Bj[u], wk = rowb_[u];
        Bj[u] = c * rk + s * wk;
        rowb_[u] = -s * rk + c * wk;
      }
      const double q = qtb_[j];
      qtb_[j] = c * q + s * b;
      b = -s * q + c * b;
    }
  }

  /* The solution by back-substitution, in the order of the columns. */
  std::vector<double> solve() const {
    std::vector<double> x(n_, 0.0);
    for (int t = m_ - 1; t >= 0; --t) {
      const int j = nint_ + t;
      const double *Bj = &border_[static_cast<std::size_t>(j) * m_];
      double s = qtb_[j];
      for (int u = t + 1; u < m_; ++u) s -= Bj[u] * x[nint_ + u];
      x[j] = s / diagonal(Bj[t]);
    }
    for (int j = nint_ - 1; j >= 0; --j) {
      const double *Rj = &band_[static_cast<std::size_t>(j) * (W + 1)];
      const double *Bj = &border_[static_cast<std::size_t>(j) * m_];
      double s = qtb_[j];
      const int kmax = std::min(W, nint_ - 1 - j);
      for (int k = 1; k <= kmax; ++k) s -= Rj[k] * x[j + k];
      for (int t = 0; t < m_; ++t) s -= Bj[t] * x[nint_ + t];
      x[j] = s / diagonal(Rj[0]);
    }
    return x;
  }

private:
  static void rotation(double &a, double b, double &c, double &s) {
    const double r = std::sqrt(a * a + b * b);
    c = a / r;
    s = b / r;
    a = r;
  }
  static double diagonal(double d) {
    if (d == 0.0)
      throw std::runtime_error(
          "tadah expand: a basis function of the expansion has no sample "
          "(a singular least-squares problem)");
    return d;
  }
  int nint_, m_, n_;
  std::vector<double> band_, border_, qtb_, row_, rowb_;
};

/* The volume per atom of the crystal of lattice constant a. */
double volume_per_atom(const std::string &lattice, double a) {
  if (lattice == "fcc") return a * a * a / 4.0;
  if (lattice == "bcc") return a * a * a / 2.0;
  return a * a * a / std::sqrt(2.0);  // ideal hcp
}

/* The lattice vectors of the crystal of lattice constant a (fcc, bcc or
 * ideal hcp, as eam_lattice::neighbour_distances builds it) shorter than
 * rmax, the origin left out. */
std::vector<std::array<double, 3>> lattice_vectors(const std::string &lattice,
                                                   double a, double rmax) {
  double A[3][3] = {{a, 0, 0}, {0, a, 0}, {0, 0, a}};
  std::vector<std::array<double, 3>> basis;
  if (lattice == "fcc") {
    basis = {{0, 0, 0}, {0.5, 0.5, 0}, {0.5, 0, 0.5}, {0, 0.5, 0.5}};
  } else if (lattice == "hcp") {
    A[1][0] = -0.5 * a;
    A[1][1] = a * std::sqrt(3.0) / 2.0;
    A[2][2] = a * std::sqrt(8.0 / 3.0);
    basis = {{0, 0, 0}, {1.0 / 3.0, 2.0 / 3.0, 0.5}};
  } else {
    basis = {{0, 0, 0}, {0.5, 0.5, 0.5}};
  }
  const int N = static_cast<int>(std::ceil(rmax / a)) + 1;
  std::vector<std::array<double, 3>> out;
  for (int i = -N; i <= N; ++i)
    for (int j = -N; j <= N; ++j)
      for (int k = -N; k <= N; ++k)
        for (const auto &b : basis) {
          const double f[3] = {i + b[0], j + b[1], k + b[2]};
          std::array<double, 3> x{};
          for (int c = 0; c < 3; ++c)
            x[c] = f[0] * A[0][c] + f[1] * A[1][c] + f[2] * A[2][c];
          const double d = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
          if (d > 1e-9 && d < rmax) out.push_back(x);
        }
  return out;
}

/* The force (eV/A) on one atom of the crystal of the lattice vectors @p R,
 * displaced by @p u, the others in place, with the functions phi, rho and
 * F (each (x, value, derivative)) that vanish at and beyond @p rcut. */
template <class Phi, class Rho, class Emb>
std::array<double, 3> displaced_force(
    const std::vector<std::array<double, 3>> &R, const double u[3],
    double rcut, Phi phi, Rho rho, Emb F) {
  // Host densities: of the displaced atom, and of each other atom, whose
  // bulk density loses rho(|R|) and gains rho(|R - u|).
  double bulk = 0.0, v, d;
  for (const auto &x : R) {
    const double r = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (r < rcut) {
      rho(r, v, d);
      bulk += v;
    }
  }
  std::vector<double> dist(R.size());
  double rho0 = 0.0;
  for (std::size_t j = 0; j < R.size(); ++j) {
    const double dx = u[0] - R[j][0], dy = u[1] - R[j][1], dz = u[2] - R[j][2];
    dist[j] = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist[j] < rcut) {
      rho(dist[j], v, d);
      rho0 += v;
    }
  }
  double F0, Fp0;
  F(rho0, F0, Fp0);
  std::array<double, 3> force{0.0, 0.0, 0.0};
  for (std::size_t j = 0; j < R.size(); ++j) {
    const double r = dist[j];
    if (!(r < rcut)) continue;
    const double r0 = std::sqrt(R[j][0] * R[j][0] + R[j][1] * R[j][1] +
                                R[j][2] * R[j][2]);
    double rj = bulk, pv, pd, rv, rd;
    if (r0 < rcut) {
      rho(r0, v, d);
      rj -= v;
    }
    rho(r, rv, rd);
    rj += rv;
    double Fj, Fpj;
    F(rj, Fj, Fpj);
    phi(r, pv, pd);
    const double dEdr = pd + (Fp0 + Fpj) * rd;
    force[0] -= dEdr * (u[0] - R[j][0]) / r;
    force[1] -= dEdr * (u[1] - R[j][1]) / r;
    force[2] -= dEdr * (u[2] - R[j][2]) / r;
  }
  return force;
}

/* The sign of @p x, 0 when |x| <= tol. */
int sign_of(double x, double tol) { return x > tol ? 1 : x < -tol ? -1 : 0; }

}  // namespace

const char *curve_name(Curve c) {
  switch (c) {
    case Curve::Phi: return "phi";
    case Curve::Rho: return "rho";
    case Curve::F: return "F";
  }
  return "?";
}

bool CurveFit::met() const {
  return value_error <= value_target && derivative_error <= derivative_target;
}

double CurveFit::score() const {
  return value_error / value_target + derivative_error / derivative_target;
}

void CurveFit::eval(double x, double &v, double &d) const {
  double d2;
  eval(x, v, d, d2);
}

void CurveFit::eval(double x, double &v, double &d, double &d2) const {
  v = d = d2 = 0.0;
  const double u = x / h + 2.0;
  const int k0 = std::max(0, static_cast<int>(std::floor(u)) - 2);
  const int k1 = std::min(n - 1, static_cast<int>(std::floor(u)) + 3);
  for (int k = k0; k <= k1; ++k) {
    double bv, bd, bd2;
    b5((x - centre(k)) / h, bv, bd, bd2);
    v += c[k] * bv;
    d += c[k] * bd / h;
    d2 += c[k] * bd2 / (h * h);
  }
  if (curve == Curve::F)
    for (int k = 0; k < std::min(n, 5); ++k) v -= c[k] * b5v(-centre(k) / h);
}

const CurveFit &Result::curve(Curve c) const {
  return c == Curve::Phi ? phi : c == Curve::Rho ? rho : F;
}

std::vector<int> ladder_sizes(int maxbasis) {
  std::vector<int> out;
  for (int a = 8; a <= maxbasis; a *= 2) {
    out.push_back(a);
    if (a / 2 * 3 <= maxbasis) out.push_back(a / 2 * 3);
  }
  return out;
}

void Expansion::table2(Curve curve, double x, double &v, double &d,
                       double &d2, bool left) const {
  const bool radial = curve != Curve::F;
  const auto &spline = curve == Curve::Phi   ? table_.z2r_spline()
                       : curve == Curve::Rho ? table_.rhor_spline()
                                             : table_.frho_spline();
  const int npts = radial ? table_.nr() : table_.nrho();
  const double rd = radial ? table_.rdr() : table_.rdrho();
  if (radial && x >= table_.rcut()) {
    v = d = d2 = 0.0;
    return;
  }
  // The LAMMPS evaluation (pair_eam.cpp): segment m of p = x / dx + 1,
  // at most npts - 1, and at least 1; p - m at most 1. From the left, a
  // node is the end of the segment below it.
  double p = x * rd + 1.0;
  int m = std::min(static_cast<int>(p), npts - 1);
  if (left && m > 1 && p == static_cast<double>(m)) --m;
  m = std::max(1, m);
  p -= m;
  p = std::min(p, 1.0);
  const std::vector<double> &a = spline[m];
  v = ((a[3] * p + a[4]) * p + a[5]) * p + a[6];
  d = (a[0] * p + a[1]) * p + a[2];
  d2 = (2.0 * a[0] * p + a[1]) * rd;
  if (curve == Curve::Phi) {
    // phi = z2r / r
    const double ir = 1.0 / x;
    const double z = v, zp = d, zpp = d2;
    v = z * ir;
    d = zp * ir - z * ir * ir;
    d2 = zpp * ir - 2.0 * zp * ir * ir + 2.0 * z * ir * ir * ir;
  } else if (curve == Curve::F) {
    // LAMMPS continues F linearly beyond the table's last density.
    if (x > table_.rhomax()) {
      v += d * (x - table_.rhomax());
      d2 = 0.0;
    }
    v -= region_.F0;
  }
}

void Expansion::table(Curve curve, double x, double &v, double &d) const {
  double d2;
  table2(curve, x, v, d, d2, false);
}

Expansion::Expansion(const EAMSetflIO &table, const Settings &settings)
    : table_(table), settings_(settings) {
  using core::format_roundtrip;
  Region &g = region_;
  g.lattice = settings.lattice;
  g.a0 = settings.a0;
  g.rcut = table.rcut();
  g.table_rho_end = table.rhomax();
  {
    double v, d, d2;
    table2(Curve::F, 0.0, v, d, d2, false);  // F0 is 0 here
    g.F0 = v;
  }
  const double smin = settings.scan_min, smax = settings.scan_max;
  g.r_min = round6(eam_lattice::nn_distance(g.lattice, smin * g.a0));
  if (!(g.r_min < g.rcut))
    throw std::runtime_error(
        "tadah expand: the nearest neighbours of the " + g.lattice +
        " crystal at a/a0 = " + format_roundtrip(smin) + " (SCAN) lie " +
        format_roundtrip(g.r_min) + " A apart, at or beyond the table's "
        "cutoff, " + format_roundtrip(g.rcut) + " A: the lattice constant, " +
        format_roundtrip(g.a0) + ", is in Angstrom");
  g.r_join = round6(0.9 * g.r_min);

  // The host densities of the scan.
  const auto host = [&](double s) {
    double sum = 0.0, v, d, d2;
    for (double r :
         eam_lattice::neighbour_distances(g.lattice, s * g.a0, g.rcut)) {
      table2(Curve::Rho, r, v, d, d2, false);
      sum += v;
    }
    return sum;
  };
  double rho_max = 0.0;
  for (int i = 0; i < kScanPoints; ++i)
    rho_max = std::max(rho_max,
                       host(smin + (smax - smin) * i / (kScanPoints - 1)));
  g.rho_max = round6(rho_max);
  g.rho_low = round6(0.5 * host(smax));
  if (!(g.rho_max > 0.0) || !(g.rho_low > 0.0))
    throw std::runtime_error(
        "tadah expand: the host density of the " + g.lattice +
        " crystal is not positive on the scan a/a0 from " +
        format_roundtrip(smin) + " to " + format_roundtrip(smax) +
        " (SCAN)");
  g.rho_end = round6(1.5 * g.rho_max);
  // F is the table's as LAMMPS evaluates it, its linear continuation past
  // the table's last density included, up to 1.25 rho_max.
  g.rho_join = round6(1.25 * g.rho_max);
  g.rho_check = g.rho_max;

  // The targets, through lattice sums.
  for (const auto &sh : eam_lattice::shells(g.lattice, g.rcut / g.a0))
    g.shell = std::max(g.shell, sh.m);
  if (g.shell == 0) g.shell = 1;
  double F1 = 0.0, F2 = 0.0, R1 = 0.0;
  for (int i = 0; i <= 2000; ++i) {
    double v, d, d2;
    const double q = g.rho_low + (g.rho_max - g.rho_low) * i / 2000.0;
    table2(Curve::F, q, v, d, d2, false);
    F1 = std::max(F1, std::fabs(d));
    F2 = std::max(F2, std::fabs(d2));
    const double r = g.r_min + (g.rcut - g.r_min) * i / 2000.0;
    table2(Curve::Rho, r, v, d, d2, false);
    R1 = std::max(R1, std::fabs(d));
  }
  const double tiny = std::numeric_limits<double>::min();
  F1 = std::max(F1, tiny);
  F2 = std::max(F2, tiny);
  R1 = std::max(R1, tiny);
  const double eE = settings.energy_tolerance, eF = settings.force_tolerance;
  const double Z = g.shell;
  g.value_target[0] = 2.0 * eE / Z;
  g.derivative_target[0] = eF / Z;
  g.value_target[1] = std::min(eE / (Z * F1), eF / (F2 * Z * Z * R1));
  g.derivative_target[1] = eF / (2.0 * Z * F1);
  g.value_target[2] = eE;
  g.derivative_target[2] = eF / (2.0 * Z * R1);
}

void Expansion::errors(CurveFit &f) const {
  const Region &g = region_;
  const bool radial = f.curve != Curve::F;
  // phi and rho: [r_min, rcut); F: [rho_low, rho_check].
  const double lo = radial ? g.r_min : g.rho_low;
  const double hi = radial ? g.rcut : g.rho_check;
  const int last = radial ? kErrorPoints - 1 : kErrorPoints;
  f.value_error = f.derivative_error = 0.0;
  f.value_over_low = f.value_over_high = 0.0;
  f.derivative_over_low = f.derivative_over_high = 0.0;
  // lo > 0, so 0 marks a range not yet begun.
  for (int j = 0; j <= last; ++j) {
    const double x = lo + (hi - lo) * j / kErrorPoints;
    double tv, td, fv, fd;
    table(f.curve, x, tv, td);
    f.eval(x, fv, fd);
    const double ev = std::fabs(fv - tv), ed = std::fabs(fd - td);
    f.value_error = std::max(f.value_error, ev);
    f.derivative_error = std::max(f.derivative_error, ed);
    if (ev > f.value_target) {
      if (f.value_over_low == 0.0) f.value_over_low = x;
      f.value_over_high = x;
    }
    if (ed > f.derivative_target) {
      if (f.derivative_over_low == 0.0) f.derivative_over_low = x;
      f.derivative_over_high = x;
    }
  }
}

CurveFit Expansion::fit(Curve curve, int n) const {
  if (n < kMinBasis)
    throw std::invalid_argument(
        "tadah expand: an expansion has at least 8 functions");
  const Region &g = region_;
  const int ci = static_cast<int>(curve);
  CurveFit f;
  f.curve = curve;
  f.n = n;
  f.value_target = g.value_target[ci];
  f.derivative_target = g.derivative_target[ci];
  const bool isF = curve == Curve::F;
  f.h = (isF ? g.rho_end : g.rcut) / n;
  const double h = f.h;
  // The rows are scaled by the value target: a value row has weight w, a
  // derivative row w times the ratio of the targets.
  const double ratio = f.value_target / f.derivative_target;

  // F: bumps 0..4 overlap F(0) = 0, so their zero-referenced columns enter
  // every row; they are the border columns, after the banded ones.
  const int m = isF ? 5 : 0;
  const int nint = n - m;
  double ref[5] = {0, 0, 0, 0, 0};
  if (isF)
    for (int k = 0; k < 5; ++k) ref[k] = b5v(-f.centre(k) / h);
  BandedQR qr(nint, m);
  const auto column = [&](int k) { return k >= m ? k - m : nint + k; };

  const auto add_rows = [&](double x, double v, double d, double w,
                            bool value_only) {
    const double u = x / h + 2.0;
    const int k0 = std::max(0, static_cast<int>(std::floor(u)) - 2);
    const int k1 = std::min(n - 1, static_cast<int>(std::floor(u)) + 3);
    double vals[6], ders[6], bv[5], bd[5];
    int j0 = -1, cnt = 0;
    for (int t = 0; t < m; ++t) {
      bv[t] = -ref[t] * w;
      bd[t] = 0.0;
    }
    for (int k = k0; k <= k1; ++k) {
      double b, db, d2b;
      b5((x - f.centre(k)) / h, b, db, d2b);
      if (k < m) {
        bv[k] += b * w;
        bd[k] = db / h * w * ratio;
      } else {
        if (j0 < 0) j0 = column(k);
        vals[cnt] = b * w;
        ders[cnt] = db / h * w * ratio;
        ++cnt;
      }
    }
    if (j0 < 0) j0 = 0;
    qr.add(j0, vals, cnt, m ? bv : nullptr, v * w);
    if (!value_only) qr.add(j0, ders, cnt, m ? bd : nullptr, d * w * ratio);
  };

  const int samples = kPerInterval * n;
  if (!isF) {
    // The Taylor continuation below r_join, from the fitted side.
    double a, a1, a2;
    table2(curve, g.r_join, a, a1, a2, false);
    if (curve == Curve::Rho && a1 - a2 * g.r_join >= 0.0)
      a2 = 0.0;  // the quadratic would turn over above r = 0
    for (int i = 0; i < samples; ++i) {
      const double r = (i + 0.5) * h / kPerInterval;
      if (r >= g.r_join) {
        double v, d;
        table(curve, r, v, d);
        add_rows(r, v, d, 1.0, false);
      } else {
        const double x = r - g.r_join;
        add_rows(r, a + a1 * x + 0.5 * a2 * x * x, a1 + a2 * x,
                 kOutsideWeight, false);
      }
    }
  } else {
    // Below rho_low: the quadratic through F(0) = 0 that meets the table's
    // value and slope at rho_low (from the fitted side).
    double fv, fv1, fv2;
    table2(Curve::F, g.rho_low, fv, fv1, fv2, false);
    const double rl = g.rho_low;
    const double qb = (fv1 * rl - fv) / (rl * rl);
    const double qa = (2.0 * fv - fv1 * rl) / rl;
    // Beyond rho_join: the slope falls linearly to 0 at rho_end.
    double fb, fb1, fb2;
    table2(Curve::F, g.rho_join, fb, fb1, fb2, true);
    const double L = g.rho_end - g.rho_join;
    for (int i = 0; i < samples; ++i) {
      const double q = (i + 0.5) * h / kPerInterval;
      if (q < rl) {
        add_rows(q, qa * q + qb * q * q, qa + 2.0 * qb * q, kOutsideWeight,
                 false);
      } else if (q <= g.rho_join) {
        double v, d;
        table(Curve::F, q, v, d);
        add_rows(q, v, d, 1.0, false);
      } else {
        const double x = q - g.rho_join;
        add_rows(q, fb + fb1 * (x - 0.5 * x * x / L), fb1 * (1.0 - x / L),
                 kOutsideWeight, false);
      }
    }
    // The plateau, at full weight.
    add_rows(g.rho_end, fb + fb1 * 0.5 * L, 0.0, 1.0, true);
  }

  const std::vector<double> x = qr.solve();
  f.c.assign(n, 0.0);
  for (int k = 0; k < n; ++k) {
    f.c[k] = x[column(k)];
    if (!core::is_finite(f.c[k]))
      throw std::runtime_error(std::string("tadah expand: the expansion of ") +
                               curve_name(curve) +
                               " has a coefficient that is not finite");
  }
  errors(f);
  return f;
}

double CurveFit::measure() const {
  const double v = value_error / value_target;
  const double d = derivative_error / derivative_target;
  if (!value_met_by_some && !derivative_met_by_some) return v;
  return std::max(value_met_by_some ? v : 0.0,
                  derivative_met_by_some ? d : 0.0);
}

CurveFit Expansion::ladder(Curve curve) const {
  // Every size up to MAXBASIS; a ratio that no size meets is left out of
  // the measure M, the largest of the ratios counted. The smallest size
  // with M <= 1 is taken, else the size of the smallest M (the smaller of
  // equal ones).
  std::vector<CurveFit> fits;
  bool value = false, derivative = false;
  for (int n : ladder_sizes(settings_.maxbasis)) {
    CurveFit f = fit(curve, n);
    value = value || f.value_error <= f.value_target;
    derivative = derivative || f.derivative_error <= f.derivative_target;
    fits.push_back(std::move(f));
  }
  if (fits.empty())
    throw std::invalid_argument(
        "tadah expand: an expansion has at least 8 functions");
  for (CurveFit &f : fits) {
    f.value_met_by_some = value;
    f.derivative_met_by_some = derivative;
  }
  for (const CurveFit &f : fits)
    if (f.measure() <= 1.0) return f;
  std::size_t best = 0;
  for (std::size_t i = 1; i < fits.size(); ++i)
    if (fits[i].measure() < fits[best].measure()) best = i;
  return fits[best];
}

void Expansion::scan_point(double s, double &energy, double &pressure) const {
  const Region &g = region_;
  const double a = s * g.a0;
  const auto dist = eam_lattice::neighbour_distances(g.lattice, a, g.rcut);
  double pair = 0.0, rho = 0.0;
  for (double r : dist) {
    double v, d;
    table(Curve::Phi, r, v, d);
    pair += 0.5 * v;
    table(Curve::Rho, r, v, d);
    rho += v;
  }
  double Fv, Fd;
  table(Curve::F, rho, Fv, Fd);
  double w = 0.0;
  for (double r : dist) {
    double pv, pd, rv, rd;
    table(Curve::Phi, r, pv, pd);
    table(Curve::Rho, r, rv, rd);
    w += (0.5 * pd + Fd * rd) * r;
  }
  energy = pair + Fv;
  pressure = -w / (3.0 * volume_per_atom(g.lattice, a)) * kEvA3ToGPa;
}

void Expansion::scan_point(const Result &fit, double s, double &energy,
                           double &pressure) const {
  const Region &g = region_;
  const double a = s * g.a0;
  const auto dist = eam_lattice::neighbour_distances(g.lattice, a, g.rcut);
  double pair = 0.0, rho = 0.0;
  for (double r : dist) {
    if (r >= g.rcut) continue;
    double v, d;
    fit.phi.eval(r, v, d);
    pair += 0.5 * v;
    fit.rho.eval(r, v, d);
    rho += v;
  }
  double Fv, Fd;
  fit.F.eval(rho, Fv, Fd);
  double w = 0.0;
  for (double r : dist) {
    if (r >= g.rcut) continue;
    double pv, pd, rv, rd;
    fit.phi.eval(r, pv, pd);
    fit.rho.eval(r, rv, rd);
    w += (0.5 * pd + Fd * rd) * r;
  }
  energy = pair + Fv;
  pressure = -w / (3.0 * volume_per_atom(g.lattice, a)) * kEvA3ToGPa;
}

Result Expansion::run() const {
  Result res;
  res.region = region_;
  res.phi = ladder(Curve::Phi);
  res.rho = ladder(Curve::Rho);
  res.F = ladder(Curve::F);
  const Region &g = region_;

  const double smin = settings_.scan_min, smax = settings_.scan_max;
  for (int i = 0; i < kScanPoints; ++i) {
    const double s = smin + (smax - smin) * i / (kScanPoints - 1);
    double e0, p0, e1, p1;
    scan_point(s, e0, p0);
    scan_point(res, s, e1, p1);
    res.scan_energy_error = std::max(res.scan_energy_error, std::fabs(e1 - e0));
    if (std::fabs(e1 - e0) > settings_.energy_tolerance) {
      if (res.scan_energy_over_low == 0.0) res.scan_energy_over_low = s;
      res.scan_energy_over_high = s;
    }
    res.scan_pressure_error =
        std::max(res.scan_pressure_error, std::fabs(p1 - p0));

    // The force on one atom displaced by 0.02 a, of the table and of the
    // expansion.
    const double a = s * g.a0;
    const double len = 0.02 * a / std::sqrt(14.0);
    const double u[3] = {len, 2.0 * len, 3.0 * len};
    const auto R = lattice_vectors(g.lattice, a, g.rcut + 0.1 * a);
    const auto tab = [this](Curve c) {
      return [this, c](double x, double &v, double &d) { table(c, x, v, d); };
    };
    const auto f0 = displaced_force(R, u, g.rcut, tab(Curve::Phi),
                                    tab(Curve::Rho), tab(Curve::F));
    const auto f1 = displaced_force(
        R, u, g.rcut,
        [&](double x, double &v, double &d) { res.phi.eval(x, v, d); },
        [&](double x, double &v, double &d) { res.rho.eval(x, v, d); },
        [&](double x, double &v, double &d) { res.F.eval(x, v, d); });
    for (int c = 0; c < 3; ++c)
      res.scan_force_error =
          std::max(res.scan_force_error, std::fabs(f1[c] - f0[c]));
  }

  // Inside the fitted range, with the value target as the tolerance.
  {
    bool held = true;
    for (int j = 0; j < kErrorPoints; ++j) {
      const double r = g.r_min + (g.rcut - g.r_min) * j / kErrorPoints;
      double v, d;
      res.rho.eval(r, v, d);
      if (!(v >= -res.rho.value_target)) held = false;
    }
    res.checks.push_back(
        {"rho >= 0 from r_min to rcut, within its value target", held});
  }
  // Outside, without a tolerance.
  {
    bool phi_ok = true, rho_ok = true;
    int rho_sign = 0;
    for (int j = 0; j <= 2000; ++j) {
      const double r = g.r_min * j / 2000.0;
      double v, d, d2;
      res.phi.eval(r, v, d, d2);
      if (!(d < 0.0) || !(d2 > 0.0)) phi_ok = false;
      res.rho.eval(r, v, d, d2);
      if (!(v >= 0.0)) rho_ok = false;
      const int s = sign_of(d, 0.0);
      if (s != 0) {
        if (rho_sign != 0 && s != rho_sign) rho_ok = false;
        rho_sign = s;
      }
    }
    res.checks.push_back({"phi falls and is convex below r_min", phi_ok});
    res.checks.push_back({"rho >= 0 and monotone below r_min", rho_ok});
  }
  {
    // F' is 0 beyond the grid; a slope below 1e-9 of the table's largest
    // on the fitted range counts as 0.
    double scale = 0.0;
    for (int j = 0; j <= kErrorPoints; ++j) {
      const double q =
          g.rho_low + (g.rho_check - g.rho_low) * j / kErrorPoints;
      double v, d;
      table(Curve::F, q, v, d);
      scale = std::max(scale, std::fabs(d));
    }
    bool ok = true;
    int sign = 0;
    for (int j = 0; j <= kErrorPoints; ++j) {
      const double q = g.rho_max * (1.0 + 2.0 * j / kErrorPoints);
      double v, d;
      res.F.eval(q, v, d);
      if (!core::is_finite(v) || !core::is_finite(d)) ok = false;
      const int s = sign_of(d, 1e-9 * scale);
      if (s != 0) {
        if (sign != 0 && s != sign) ok = false;
        sign = s;
      }
    }
    res.checks.push_back(
        {"F finite, with a slope of one sign, above rho_max", ok});
  }
  return res;
}

core::Context potential(const Result &res, const std::string &element) {
  core::Context c;
  const std::string &el = element;
  const double rcut = res.region.rcut;
  c.add("MODEL", "M_BLR");
  c.add("MODEL", "BF_Linear");
  c.add("ATOM", el);
  c.add("WATOM", 1.0);
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("LAMBDA", 0);
  c.add("INIT2B", "true");
  c.add("TYPE2B", "D2_Blip5");
  c.add("TYPE2B", res.phi.n);
  c.add("TYPE2B", res.phi.n);
  c.add("TYPE2B", el);
  c.add("TYPE2B", el);
  for (int k = 0; k < res.phi.n; ++k) c.add("CGRID2B", res.phi.centre(k));
  for (int k = 0; k < res.phi.n; ++k) c.add("SGRID2B", 1.0 / res.phi.h);
  c.add("RCUT2B", rcut);
  c.add("RCTYPE2B", "Cut_Dummy");

  EmbedSpec spec;
  spec.id = "eam";
  spec.pairs = {el, el};
  spec.density.basis = EmbedBasis::Blip5;
  spec.embedding.basis = EmbedBasis::Blip5;
  for (int k = 0; k < res.rho.n; ++k) {
    spec.density.centres.push_back(res.rho.centre(k));
    spec.density.scales.push_back(1.0 / res.rho.h);
  }
  spec.density.amplitudes = res.rho.c;
  for (int k = 0; k < res.F.n; ++k) {
    spec.embedding.centres.push_back(res.F.centre(k));
    spec.embedding.scales.push_back(1.0 / res.F.h);
  }
  spec.form = RhoForm::Signed;
  spec.reference = EmbF0Mode::Zero;
  spec.cutoff = "NONE";
  spec.radius = rcut;
  c.append_block(embed_block(spec));
  resolve_embed_blocks(c);

  for (double w : res.phi.c) c.add("WEIGHTS", w);
  for (double w : res.F.c) c.add("WEIGHTS", w);
  return c;
}

}  // namespace eam_expand
}  // namespace models
}  // namespace tadah
