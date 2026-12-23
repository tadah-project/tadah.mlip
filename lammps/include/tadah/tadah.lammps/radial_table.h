// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#ifndef TADAH_LAMMPS_RADIAL_TABLE_H
#define TADAH_LAMMPS_RADIAL_TABLE_H

/* Septic tables of a set of radial functions, all from one lookup.
 *
 * A RadialTable holds m functions f_0 .. f_{m-1} of r on [0, rc], each
 * with its cutoff folded in, on one uniform grid of nr nodes. Each segment
 * is a septic Hermite polynomial of every function, matching f, f', f''
 * and f''' at both of its nodes (C^3 at every node), built as the EAM
 * tables of eam_collapse.h are: f and f' exact at the nodes, f'' and f'''
 * fourth-order differences of the exact f'. Node 0 holds the limit from
 * above 0 (a function defined for r > 0 only, such as sin(a r)/r, has its
 * limit there; the curvature from above it), and the top node the limit
 * from below rc, so the whole of [0, rc] is one table with no analytic
 * part.
 *
 * Storage. A segment holds its 8 coefficients of every function as 8 rows
 * of mpad doubles (m rounded up to a multiple of kRadialLanes, the padding
 * 0): row i holds a_i of every function, so one lookup evaluates all
 * functions with the same operations, kRadialLanes at a time. Banded
 * storage, for functions of compact support (a blip basis): a segment
 * holds only a band of `band` functions (a multiple of kRadialLanes below
 * mpad), from its function lo[k], when every function outside the band
 * has all 8 coefficients 0 there; a lookup writes 0 for those, which is
 * what the full rows give, so banded and full storage evaluate the same
 * numbers. sample_radial_table() takes the band when it is narrower than
 * mpad; the memory and the work of a lookup then scale with the band, not
 * with m.
 *
 * Certification (certify_radial_table()). Every segment of every function
 * is compared with the analytic functions at 31 interior points and its
 * value and derivative errors bounded as for the EAM tables
 * (collapse_detail::interval_error_bound()), against a relative tolerance
 * (kCollapseRelTol) of the function's own scale: the largest |f| (|f'|
 * for the derivative) over the nodes and check points. build_radial_table()
 * doubles the nodes until every segment of every function meets the
 * tolerance, up to kRadialTableMaxNodes; a set of functions that misses it
 * there, or is not finite somewhere on [0, rc], has no table, and the
 * caller refuses it (the reason in RadialTableCheck::why).
 *
 * Kernels. A portable kernel and, on x86-64, one of AVX2 and FMA
 * instructions compiled for those instructions alone, picked at run time
 * from the CPU (best_radial_kernel()): a portable build uses the AVX2
 * kernel where the CPU has it. Both evaluate Horner's rule in the same
 * order; they differ only by the rounding of the fused multiply-adds. */

#include <tadah/core/finite.h>
#include <tadah/tadah.lammps/eam_collapse.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace tadah {

/* The kernel that evaluates a radial table. */
enum class RadialKernel { Portable, Avx2 };

/* Functions evaluated together by the AVX2 kernel; mpad is a multiple. */
constexpr int kRadialLanes = 4;
/* Nodes of a radial table on its first try, and the most it may take. */
constexpr int kRadialTableNodes = 2048;
constexpr int kRadialTableMaxNodes = 8192;

namespace radial_detail {

/* The values v and derivatives d of the mpad functions of the segment a
 * (8 rows of mpad doubles) at t in [0, 1]; inv_dr scales d to r. */
using EvalAllFn = void (*)(const double *a, int mpad, double t,
                           double inv_dr, double *v, double *d);
/* The values alone. */
using EvalValFn = void (*)(const double *a, int mpad, double t, double *v);

void eval_all_portable(const double *a, int mpad, double t, double inv_dr,
                       double *v, double *d);
void eval_val_portable(const double *a, int mpad, double t, double *v);
/* The AVX2 kernel: the portable one where it is not built. */
void eval_all_avx2(const double *a, int mpad, double t, double inv_dr,
                   double *v, double *d);
void eval_val_avx2(const double *a, int mpad, double t, double *v);

} // namespace radial_detail

/* Whether this build has the AVX2 kernel (x86-64 with GCC or Clang). */
bool radial_avx2_built();
/* Whether the CPU running this process has AVX2 and FMA instructions. */
bool cpu_has_avx2_fma();
/* The AVX2 kernel where it is built and the CPU has the instructions, the
 * portable one otherwise. */
RadialKernel best_radial_kernel();
/* "AVX2" or "portable". */
const char *radial_kernel_name(RadialKernel k);

struct RadialTable {
  int m = 0;          // functions
  int mpad = 0;       // m rounded up to a multiple of kRadialLanes
  int band = 0;       // functions stored per segment: mpad, or fewer (banded)
  int nr = 0;         // nodes, nr - 1 segments
  double rc = 0.0;    // upper edge (the cutoff)
  double dr = 0.0;
  double inv_dr = 0.0;
  /* (nr - 1) segments of 8 rows of band coefficients. */
  std::vector<double, collapse_detail::CacheLineAllocator<double>> c;
  /* Banded storage: the first function of the band of each segment
   * (lo[k] + band <= mpad); empty when band == mpad. */
  std::vector<int> lo;
  RadialKernel kernel = RadialKernel::Portable;
  radial_detail::EvalAllFn eval_all_fn = radial_detail::eval_all_portable;
  radial_detail::EvalValFn eval_val_fn = radial_detail::eval_val_portable;

  /* Evaluate with kernel k (the AVX2 kernel needs the instructions: see
   * best_radial_kernel()). */
  void use_kernel(const RadialKernel k) {
    kernel = k;
    if (k == RadialKernel::Avx2) {
      eval_all_fn = radial_detail::eval_all_avx2;
      eval_val_fn = radial_detail::eval_val_avx2;
    } else {
      eval_all_fn = radial_detail::eval_all_portable;
      eval_val_fn = radial_detail::eval_val_portable;
    }
  }

  std::size_t segment_size() const {
    return 8 * static_cast<std::size_t>(band);
  }
  bool banded() const { return band < mpad; }

  /* The segment of r in [0, rc] and t, the fraction of it at r. */
  inline int segment(const double r, double &t) const {
    t = r * inv_dr;
    int k = static_cast<int>(t);
    if (k >= nr - 1) k = nr - 2;
    t -= k;
    return k;
  }
  inline const double *coefficients(const int k) const {
    return c.data() + segment_size() * static_cast<std::size_t>(k);
  }
  /* Values v and derivatives d (mpad each) of every function at r. */
  inline void eval_all(const double r, double *v, double *d) const {
    double t;
    const int k = segment(r, t);
    if (band == mpad) {
      eval_all_fn(coefficients(k), mpad, t, inv_dr, v, d);
      return;
    }
    std::fill_n(v, mpad, 0.0);
    std::fill_n(d, mpad, 0.0);
    const int o = lo[static_cast<std::size_t>(k)];
    eval_all_fn(coefficients(k), band, t, inv_dr, v + o, d + o);
  }
  /* Values v (mpad) of every function at r. */
  inline void eval_val(const double r, double *v) const {
    double t;
    const int k = segment(r, t);
    if (band == mpad) {
      eval_val_fn(coefficients(k), mpad, t, v);
      return;
    }
    std::fill_n(v, mpad, 0.0);
    eval_val_fn(coefficients(k), band, t, v + lo[static_cast<std::size_t>(k)]);
  }
  /* The q-th derivative in r (q = 0..3) of function f of segment s at the
   * fraction t of it. */
  double derivative(const int s, const int f, const double t,
                    const int q) const {
    const int o = band == mpad ? 0 : lo[static_cast<std::size_t>(s)];
    if (f < o || f >= o + band) return 0.0;
    const double *a = coefficients(s);
    double p = 0.0;
    for (int i = 7; i >= q; --i) {
      double fall = 1.0;
      for (int j = 0; j < q; ++j) fall *= i - j;
      p = p * t + fall * a[static_cast<std::size_t>(i) * band + (f - o)];
    }
    return p * std::pow(inv_dr, q);
  }
  /* Whether two tables hold the same coefficients in the same storage. */
  bool same_as(const RadialTable &o) const {
    return m == o.m && nr == o.nr && band == o.band && rc == o.rc &&
           lo == o.lo && c == o.c;
  }
  /* Bytes of the coefficients. */
  std::size_t bytes() const { return c.size() * sizeof(double); }
};

/* What certify_radial_table() or build_radial_table() found. */
struct RadialTableCheck {
  bool ok = false;
  int nr = 0;                 // nodes of the last table tried
  double tol = 0.0;
  double max_rel_val = 0.0;   // the largest value error bound / scale
  double max_rel_der = 0.0;   // the same for the derivative
  int worst = -1;             // the function of the largest ratio
  double worst_r = 0.0;       // the lower node of its segment
  bool finite = true;         // every node and check point is finite
  std::string why;            // why there is no table ("" when ok)
};

namespace radial_detail {

/* f'' (s) and f''' (u) at x of every function from f' at x + j del:
 * central, j = -2..2, or one-sided, j = 0..4 times sgn (collapse_detail's
 * central_curvature() and one_sided_curvature() for m functions). d0 is
 * f' at x; `w` is scratch. */
template <class F>
inline void curvatures(F &f, const int m, const double x, const double *d0,
                       const double del, const bool central,
                       const double sgn, double *s, double *u,
                       std::vector<double> &w) {
  w.resize(5 * static_cast<std::size_t>(m));
  double *val = w.data(), *q1 = val + m, *q2 = q1 + m, *q3 = q2 + m,
         *q4 = q3 + m;
  if (central) {
    // q1 = f'(x+del), q2 = f'(x-del), q3 = f'(x+2del), q4 = f'(x-2del)
    f(x + del, val, q1);
    f(x - del, val, q2);
    f(x + 2.0 * del, val, q3);
    f(x - 2.0 * del, val, q4);
    for (int j = 0; j < m; ++j) {
      s[j] = (8.0 * (q1[j] - q2[j]) - (q3[j] - q4[j])) / (12.0 * del);
      u[j] = (-q3[j] + 16.0 * q1[j] - 30.0 * d0[j] + 16.0 * q2[j] - q4[j]) /
             (12.0 * del * del);
    }
    return;
  }
  f(x + sgn * del, val, q1);
  f(x + sgn * 2.0 * del, val, q2);
  f(x + sgn * 3.0 * del, val, q3);
  f(x + sgn * 4.0 * del, val, q4);
  for (int j = 0; j < m; ++j) {
    s[j] = sgn * (-25.0 * d0[j] + 48.0 * q1[j] - 36.0 * q2[j] +
                  16.0 * q3[j] - 3.0 * q4[j]) / (12.0 * del);
    u[j] = (35.0 * d0[j] - 104.0 * q1[j] + 114.0 * q2[j] - 56.0 * q3[j] +
            11.0 * q4[j]) / (12.0 * del * del);
  }
}

} // namespace radial_detail

/* Sample the m functions f(r, v, d) (values v and derivatives d of all m
 * at r) on nr nodes of [0, rc] into `tab`, and fill its segments, banded
 * where the band is narrower than mpad and `banded` allows it: nodes
 * k dr, k = 1..nr-2, node 0 at nextafter(0, 1), the limit from above 0,
 * and the top node at nextafter(rc, 0), the limit from below rc (a cutoff
 * function may drop to 0 at rc). f'' and f''' at a node
 * come from f' at +-dr/4 and +-dr/2 around it (central differences), from
 * above it at node 0 and from below it at the top node and at a node
 * closer than dr/2 to it. Returns false when a node value or derivative
 * is not finite (no segments then). */
template <class F>
inline bool sample_radial_table(RadialTable &tab, const int m,
                                const double rc, const int nr, F &&f,
                                const bool banded = true) {
  using tadah::core::is_finite;
  tab.m = m;
  tab.mpad = (m + kRadialLanes - 1) / kRadialLanes * kRadialLanes;
  tab.band = tab.mpad;
  tab.nr = nr;
  tab.rc = rc;
  tab.dr = rc / (nr - 1);
  tab.inv_dr = 1.0 / tab.dr;
  tab.c.clear();
  tab.lo.clear();
  const std::size_t M = static_cast<std::size_t>(m);
  const std::size_t N = static_cast<std::size_t>(nr);
  std::vector<double> V(M * N), D(M * N), S(M * N), U(M * N), w;
  const double r_top = std::nextafter(rc, 0.0);
  const double r_bottom = std::nextafter(0.0, 1.0);
  const auto node = [&](const int k) {
    return k == nr - 1 ? r_top : k == 0 ? r_bottom : k * tab.dr;
  };
  for (int k = 0; k < nr; ++k) f(node(k), &V[M * k], &D[M * k]);
  for (std::size_t i = 0; i < M * N; ++i)
    if (!is_finite(V[i]) || !is_finite(D[i])) return false;
  const double del = 0.25 * tab.dr;
  for (int k = 0; k < nr; ++k) {
    const double x = node(k);
    const bool central = k > 0 && x + 2.0 * del < r_top;
    const double sgn = k == 0 ? 1.0 : -1.0;
    radial_detail::curvatures(f, m, x, &D[M * k], del, central, sgn,
                              &S[M * k], &U[M * k], w);
  }
  const std::size_t mp = static_cast<std::size_t>(tab.mpad);
  const std::size_t seg = 8 * mp;
  std::vector<double> full(seg * (N - 1), 0.0);
  // the first and last function of each segment with a coefficient not 0
  std::vector<int> first(N - 1, 0), last(N - 1, -1);
  int width = 0;
  const double h = tab.dr, h2 = h * h, h3 = h2 * h;
  double a[8];
  for (std::size_t k = 0; k + 1 < N; ++k) {
    double *row = full.data() + seg * k;
    const std::size_t lo = M * k, hi = M * (k + 1);
    for (std::size_t j = 0; j < M; ++j) {
      collapse_detail::septic_segment(V[lo + j], V[hi + j], D[lo + j],
                                      D[hi + j], S[lo + j], S[hi + j],
                                      U[lo + j], U[hi + j], h, h2, h3, a);
      bool zero = true;
      for (std::size_t i = 0; i < 8; ++i) {
        row[i * mp + j] = a[i];
        zero = zero && a[i] == 0.0;
      }
      if (zero) continue;
      if (last[k] < 0) first[k] = static_cast<int>(j);
      last[k] = static_cast<int>(j);
    }
    width = std::max(width, last[k] - first[k] + 1);
  }
  const int band = std::max(kRadialLanes, (width + kRadialLanes - 1) /
                                              kRadialLanes * kRadialLanes);
  if (!banded || band >= tab.mpad) {
    tab.c.assign(full.begin(), full.end());
    return true;
  }
  // banded: the columns lo[k] .. lo[k] + band - 1 of each segment, which
  // hold every coefficient not 0 of it
  tab.band = band;
  const std::size_t b = static_cast<std::size_t>(band);
  tab.lo.assign(N - 1, 0);
  tab.c.assign(8 * b * (N - 1), 0.0);
  for (std::size_t k = 0; k + 1 < N; ++k) {
    const int o = std::min(first[k], tab.mpad - band);
    tab.lo[k] = o;
    const double *row = full.data() + seg * k;
    double *out = tab.c.data() + 8 * b * k;
    for (std::size_t i = 0; i < 8; ++i)
      for (std::size_t j = 0; j < b; ++j)
        out[i * b + j] = row[i * mp + static_cast<std::size_t>(o) + j];
  }
  return true;
}

/* Certify `tab` against the m analytic functions f(r, v, d) it samples:
 * every segment of every function, from 31 interior points, within tol of
 * the function's scale, as described at the top of this file. */
template <class F>
inline RadialTableCheck certify_radial_table(const RadialTable &tab, F &&f,
                                             const double tol =
                                                 kCollapseRelTol) {
  using tadah::core::is_finite;
  constexpr int n = kCollapseCheckIntervals;
  RadialTableCheck out;
  out.nr = tab.nr;
  out.tol = tol;
  const int m = tab.m;
  const std::size_t M = static_cast<std::size_t>(m);
  const std::size_t L = n + 1;   // error samples per segment and function
  const int nseg = tab.nr - 1;
  std::vector<double> av(M), ad(M), tv(tab.mpad), td(tab.mpad);
  // the error samples of one segment, and the error bounds of every
  // segment and function
  std::vector<double> es(M * L), ds(M * L);
  std::vector<double> bv(M * nseg), bd(M * nseg);
  std::vector<double> scale_v(M, 0.0), scale_d(M, 0.0);
  // the scale of each function from the nodes (segment s at t = 0, and
  // the top node) and, below, from the check points
  for (int s = 0; s <= nseg; ++s) {
    const int k = std::min(s, nseg - 1);
    const double t = s == nseg ? 1.0 : 0.0;
    for (int j = 0; j < m; ++j) {
      scale_v[j] = std::max(scale_v[j], std::fabs(tab.derivative(k, j, t, 0)));
      scale_d[j] = std::max(scale_d[j], std::fabs(tab.derivative(k, j, t, 1)));
    }
  }
  for (int s = 0; s < nseg; ++s) {
    for (std::size_t j = 0; j < M; ++j)
      es[j * L] = es[j * L + n] = ds[j * L] = ds[j * L + n] = 0.0;
    for (int i = 1; i < n; ++i) {
      const double r = (s + static_cast<double>(i) / n) * tab.dr;
      f(r, av.data(), ad.data());
      tab.eval_all(r, tv.data(), td.data());
      for (std::size_t j = 0; j < M; ++j) {
        const double e1 = tv[j] - av[j], e2 = td[j] - ad[j];
        if (!is_finite(av[j]) || !is_finite(ad[j]) || !is_finite(e1) ||
            !is_finite(e2)) {
          out.finite = false;
          out.worst = static_cast<int>(j);
          out.worst_r = r;
          out.why = "function " + std::to_string(j + 1) +
                    " is not finite at r=" + collapse_detail::fmt_r(r);
          return out;
        }
        es[j * L + i] = e1;
        ds[j * L + i] = e2;
        scale_v[j] = std::max(scale_v[j], std::fabs(av[j]));
        scale_d[j] = std::max(scale_d[j], std::fabs(ad[j]));
      }
    }
    for (std::size_t j = 0; j < M; ++j) {
      bv[M * s + j] = collapse_detail::interval_error_bound(&es[j * L], n);
      bd[M * s + j] = collapse_detail::interval_error_bound(&ds[j * L], n);
    }
  }
  // the largest error ratio (error bound / scale) of any segment
  double worst = -1.0;
  for (int s = 0; s < nseg; ++s) {
    for (std::size_t j = 0; j < M; ++j) {
      const double ev = bv[M * s + j], ed = bd[M * s + j];
      const double rv = scale_v[j] > 0.0 ? ev / scale_v[j]
                                         : (ev > 0.0 ? HUGE_VAL : 0.0);
      const double rd = scale_d[j] > 0.0 ? ed / scale_d[j]
                                         : (ed > 0.0 ? HUGE_VAL : 0.0);
      out.max_rel_val = std::max(out.max_rel_val, rv);
      out.max_rel_der = std::max(out.max_rel_der, rd);
      if (std::max(rv, rd) > worst) {
        worst = std::max(rv, rd);
        out.worst = static_cast<int>(j);
        out.worst_r = s * tab.dr;
      }
    }
  }
  out.ok = out.max_rel_val <= tol && out.max_rel_der <= tol;
  if (!out.ok)
    out.why = "function " + std::to_string(out.worst + 1) +
              " misses rel tol " + collapse_detail::fmt_e1(tol) +
              " near r=" + collapse_detail::fmt_r(out.worst_r) + " (value " +
              collapse_detail::fmt_e1(out.max_rel_val) + ", derivative " +
              collapse_detail::fmt_e1(out.max_rel_der) + ")";
  return out;
}

/* The table of the m functions f(r, v, d) on [0, rc]: nr0 nodes, doubled
 * (2 nr - 1, so the nodes stay nodes) until certify_radial_table() passes,
 * up to nr_max, banded where it can be and `banded` allows it. `kernel`
 * evaluates the table, in certification too. On
 * failure `tab` is empty and the check says why, at the last number of
 * nodes tried. */
template <class F>
inline RadialTableCheck build_radial_table(
    RadialTable &tab, const int m, const double rc, F &&f,
    const RadialKernel kernel, const int nr0 = kRadialTableNodes,
    const int nr_max = kRadialTableMaxNodes,
    const double tol = kCollapseRelTol, const bool banded = true) {
  RadialTableCheck chk;
  tab.use_kernel(kernel);
  for (int nr = nr0; nr <= nr_max; nr = 2 * nr - 1) {
    if (!sample_radial_table(tab, m, rc, nr, f, banded)) {
      chk = RadialTableCheck{};
      chk.nr = nr;
      chk.tol = tol;
      chk.finite = false;
      chk.why = "a function is not finite on [0, " +
                collapse_detail::fmt_r(rc) + "]";
      break;
    }
    chk = certify_radial_table(tab, f, tol);
    if (chk.ok || !chk.finite) break;
  }
  if (!chk.ok) {
    tab.c.clear();
    tab.lo.clear();
    tab.nr = 0;
  }
  return chk;
}

/* The log line of the tables of one descriptor (pair_coeff): its label,
 * its functions, the tables' nodes, memory and largest errors, and the
 * kernel. */
std::string radial_tables_report(const std::string &label,
                                 std::size_t functions,
                                 const std::vector<RadialTable> &tables,
                                 const std::vector<RadialTableCheck> &checks,
                                 RadialKernel kernel);

} // namespace tadah
#endif
