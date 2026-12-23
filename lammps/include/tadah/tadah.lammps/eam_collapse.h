// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#ifndef TADAH_LAMMPS_EAM_COLLAPSE_H
#define TADAH_LAMMPS_EAM_COLLAPSE_H

/* Table collapse of a linear Tadah model.
 *
 * For a linear model the total energy is E_i = w . aed_i, so the 2b block
 * collapses to a scalar pair function phi(r) = sum_k w_k B_k(r) and an
 * EAM-form MB block to F(rho_bar) with rho_bar_i = sum_j rho(r_ij). The MD
 * hot path then needs phi, phi', rho, rho' per pair and F, F' per atom,
 * each from a table of polynomial segments (value and derivative from the
 * same segment, so energy and force come from the same interpolant).
 *
 * Two orders (TableOrder). Septic Hermite segments, the default, match
 * f, f', f'' and f''' at both nodes of a segment, so a table is C^3 at
 * every node; f and f' are exact, f'' and f''' fourth-order differences of
 * the exact f'. Cubic Hermite segments match f and f' (C^1). The
 * coefficients of a segment are stored together (8 doubles, one 64-byte
 * block, for a septic segment; 4 for a cubic one) and evaluated by Horner's
 * rule. TableLayout gives the node counts of each order.
 *
 * Two collapses are supported, selected by the model's descriptor set:
 *  - build_eam_collapse:    radial D2 + EAM-form DM (e.g. D2_Knot5 + DM_REAM,
 *    or the D2_Blip5 + DM_Embed of `tadah expand`) -> phi, rho and F
 *    tables. phi and rho share one grid up to the longer of their two
 *    cutoffs, with the shorter cutoff on a node (eam_grid()); each segment
 *    of an element pair holds the coefficients of its phi and rho tables
 *    side by side (EamPairTables::seg), those of the shorter function 0
 *    beyond its cutoff, so that a pair needs one segment index and no test
 *    of either cutoff. With two cutoffs far apart (eam_split_cutoffs())
 *    each table keeps a grid of its own and the kernels test both
 *    cutoffs. F is tabulated on [0, rho_top] (DM_Base::eam_embed_top()),
 *    every node exact; outside its certified range, and for an embedding
 *    whose functions have no end, F is the analytic DM_Base::eam_embed()
 *    (with the embedding reference: under ZERO, F(0) = 0 exactly, from the
 *    table too, whose node 0 is F(0)).
 *  - build_pair2b_collapse: pure two-body (INITMB false) -> phi table only.
 *    This is the degenerate F==0, rho==0 case; no capability opt-in is
 *    needed because the phi sampling below is descriptor-agnostic.
 *
 * Elements. The tables cover every element of the potential: phi and rho
 * for each pair of elements (EamPairTables), one F, as the embedding
 * function is the same for every element. A linear model's intercept
 * column (BIAS) is a constant energy per element, which the pair style
 * adds to F of each atom; it is not in the F table, whose tolerance stays
 * relative to F itself. A linear NORM needs nothing: the pair style
 * evaluates a linear model's WEIGHTS on the raw descriptors.
 *
 * The pair tables are built by sampling the descriptors' OWN public calc
 * routines (zeroed-scratch trick for the 2b block), so they are node-exact
 * against the generic compute path for ANY radial D2 descriptor without
 * knowing its basis internals.
 *
 * Certified range. A table only serves arguments where it is known to be
 * accurate. At build time certify_table() compares every segment with the
 * analytic function, top-down from the table's upper edge, and records the
 * smallest node r_lo above which every segment meets a relative tolerance
 * (kCollapseRelTol) for the value AND the derivative, bounding each
 * segment's error from 31 interior check points (check_segment()).
 * collapse_phi() / collapse_rho() / collapse_embed() use the table inside
 * its certified range and the analytic function outside it, so the fast
 * kernels agree with the generic ones everywhere: to the tolerance inside
 * the certified range and exactly outside it. The range is one interval
 * ending at the upper edge: the first segment that fails, scanning down,
 * ends it, even when segments further down would pass. The scheme is
 * unit-free: distances and densities are in the potential's own units and
 * the tolerance is relative to a floor built from the function itself. */

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/finite.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/fixed_baseline.h>
#include <memory>

namespace tadah {

/* The polynomial order of the table segments (pair_style tadah: septic by
 * default, cubic with `table cubic`). */
enum class TableOrder { Cubic = 3, Septic = 7 };

/* The order and node counts of the tables of one potential. */
struct TableLayout {
  TableOrder order = TableOrder::Septic;
  int nr = 2048;         // nodes of the grid(s) of phi and rho (eam_grid())
  int nr_embed = 4096;   // nodes of the F table
};

/* The layouts pair_style tadah builds: septic tables, phi and rho on a grid
 * of 2048 nodes (eam_grid()) and F on 4096 (the default), and cubic tables
 * on 16384 nodes (`table cubic`). */
constexpr TableLayout kSepticLayout{TableOrder::Septic, 2048, 4096};
constexpr TableLayout kCubicLayout{TableOrder::Cubic, 16384, 16384};

inline constexpr TableLayout table_layout(const TableOrder order) {
  return order == TableOrder::Cubic ? kCubicLayout : kSepticLayout;
}

/* Relative tolerance every certified table segment meets, for the value and
 * for the derivative (energy and force). */
constexpr double kCollapseRelTol = 1e-9;

namespace collapse_detail {

/* Allocator of 64-byte aligned storage: a septic segment's 8 coefficients
 * fill one cache line. */
template <class T>
struct CacheLineAllocator {
  using value_type = T;
  static constexpr std::align_val_t kAlign{64};
  CacheLineAllocator() noexcept = default;
  template <class U>
  CacheLineAllocator(const CacheLineAllocator<U> &) noexcept {}
  T *allocate(const std::size_t n) {
    return static_cast<T *>(::operator new(n * sizeof(T), kAlign));
  }
  void deallocate(T *p, std::size_t) noexcept { ::operator delete(p, kAlign); }
  template <class U>
  bool operator==(const CacheLineAllocator<U> &) const noexcept { return true; }
  template <class U>
  bool operator!=(const CacheLineAllocator<U> &) const noexcept { return false; }
};

/* Value and derivative at r of the table of segments `c` of order O (nr
 * nodes, spacing 1 / inv_dr, `stride` doubles from one segment to the
 * next): Horner's rule for the value with the derivative accumulated
 * alongside (synthetic division), 2n - 1 multiply-adds for order n. */
template <TableOrder O>
inline void eval_segments(const double *c, const int stride, const int nr,
                          const double inv_dr, const double r, double &val,
                          double &der) {
  constexpr int n = static_cast<int>(O);
  double t = r * inv_dr;
  int k = static_cast<int>(t);
  if (k >= nr - 1) k = nr - 2;
  t -= k;
  const double *a = c + static_cast<std::size_t>(stride) * k;
  double pv = a[n], pd = a[n];
  pv = pv * t + a[n - 1];
  for (int i = n - 2; i >= 0; --i) {
    pd = pd * t + pv;
    pv = pv * t + a[i];
  }
  val = pv;
  der = pd * inv_dr;
}

/* The same for two tables of one grid (c1 and c2, the same stride), from
 * one segment index. */
template <TableOrder O>
inline void eval_segments2(const double *c1, const double *c2,
                           const int stride, const int nr,
                           const double inv_dr, const double r, double &v1,
                           double &d1, double &v2, double &d2) {
  constexpr int n = static_cast<int>(O);
  double t = r * inv_dr;
  int k = static_cast<int>(t);
  if (k >= nr - 1) k = nr - 2;
  t -= k;
  const std::size_t at = static_cast<std::size_t>(stride) * k;
  const double *a = c1 + at, *b = c2 + at;
  double pv = a[n], pd = a[n], qv = b[n], qd = b[n];
  pv = pv * t + a[n - 1];
  qv = qv * t + b[n - 1];
  for (int i = n - 2; i >= 0; --i) {
    pd = pd * t + pv;
    pv = pv * t + a[i];
    qd = qd * t + qv;
    qv = qv * t + b[i];
  }
  v1 = pv;
  d1 = pd * inv_dr;
  v2 = qv;
  d2 = qd * inv_dr;
}

/* The same for three tables of one grid. */
template <TableOrder O>
inline void eval_segments3(const double *c1, const double *c2,
                           const double *c3, const int stride, const int nr,
                           const double inv_dr, const double r, double &v1,
                           double &d1, double &v2, double &d2, double &v3,
                           double &d3) {
  constexpr int n = static_cast<int>(O);
  double t = r * inv_dr;
  int k = static_cast<int>(t);
  if (k >= nr - 1) k = nr - 2;
  t -= k;
  const std::size_t at = static_cast<std::size_t>(stride) * k;
  const double *a = c1 + at, *b = c2 + at, *e = c3 + at;
  double pv = a[n], pd = a[n], qv = b[n], qd = b[n], sv = e[n], sd = e[n];
  pv = pv * t + a[n - 1];
  qv = qv * t + b[n - 1];
  sv = sv * t + e[n - 1];
  for (int i = n - 2; i >= 0; --i) {
    pd = pd * t + pv;
    pv = pv * t + a[i];
    qd = qd * t + qv;
    qv = qv * t + b[i];
    sd = sd * t + sv;
    sv = sv * t + e[i];
  }
  v1 = pv;
  d1 = pd * inv_dr;
  v2 = qv;
  d2 = qd * inv_dr;
  v3 = sv;
  d3 = sd * inv_dr;
}

} // namespace collapse_detail

/* A table of f on a uniform grid of spacing dr from 0 up to rmax, nr
 * nodes, of segments of polynomials of `order` in t = r / dr - k (segment
 * k: [k dr, (k+1) dr]). The top node is at rmax: on the grid of the table's
 * own function, (nr - 1) dr = rmax; on a grid that the table shares with
 * a function of a longer cutoff (build_eam_collapse()), rmax may fall
 * between two nodes of the grid, and the top segment, [(nr-2) dr, rmax],
 * is then shorter than dr (top_len). v and d hold f and f' at the nodes
 * (the build's input and the certificate's floor); c the coefficients
 * a_0 .. a_n of every segment, n + 1 = int(order) + 1 per segment, the
 * segments one after another. A radial table (phi, rho) extrapolates its
 * head segment [0, dr); an F table samples node 0 too (exact_head). */
struct EamRadialTable {
  TableOrder order = TableOrder::Septic;
  int nr = 0;
  double rmax = 0.0;       // upper edge: the cutoff, or the top density of F
  double dr = 0.0;
  double inv_dr = 0.0;
  double top_len = 0.0;    // length of a top segment shorter than dr, or 0
  bool exact_head = false; // node 0 holds f(0), f'(0) (F), not extrapolated
  std::vector<double> v;   // node values   v_k   = f(k*dr)
  std::vector<double> d;   // node derivs   d_k   = f'(k*dr)
  std::vector<double, collapse_detail::CacheLineAllocator<double>> c;

  /* Value and derivative from the same polynomial segment, so that the
   * interpolated force is exactly minus the gradient of the interpolated
   * energy (matters for minimizer line searches); see
   * collapse_detail::eval_segments(). The kernels call the order they
   * were built for; eval() dispatches at run time. */
  template <TableOrder O>
  inline void eval_as(const double r, double &val, double &der) const {
    collapse_detail::eval_segments<O>(c.data(), static_cast<int>(O) + 1, nr,
                                      inv_dr, r, val, der);
  }
  inline void eval(const double r, double &val, double &der) const {
    if (order == TableOrder::Septic) eval_as<TableOrder::Septic>(r, val, der);
    else eval_as<TableOrder::Cubic>(r, val, der);
  }
  inline double eval_val(const double r) const {
    double val, der;
    eval(r, val, der);
    return val;
  }
  /* The argument at fraction u in [0, 1] of segment s. */
  inline double segment_point(const int s, const double u) const {
    if (top_len > 0.0 && s == nr - 2) return s * dr + u * top_len;
    return (s + u) * dr;
  }
};

/* Where a table may stand in for its analytic function.
 *
 * Every segment of [r_lo, r_hi] meets the relative tolerance `tol` for the
 * value and for the derivative (see certify_table()); outside it the
 * callers evaluate the analytic function. r_lo is a table node; for a
 * radial table it is at least dr, because the head segment [0, dr) is
 * extrapolated, while an F table may be certified from 0. An empty
 * certificate (r_lo == r_hi) means the top segment, just below the upper
 * edge, already fails. max_rel_val / max_rel_der are the largest error
 * bounds over the certified segments, relative to the floor
 * (certify_table()). */
struct TableCertificate {
  double r_lo = 0.0;         // lowest certified argument (a table node)
  double r_hi = 0.0;         // table upper edge (the cutoff, or rho_top)
  double tol = 0.0;          // relative tolerance met on [r_lo, r_hi]
  double max_rel_val = 0.0;  // bound on the floored relative value error
  double max_rel_der = 0.0;  // bound on the floored relative derivative error
  int n = 0;                 // certified segments

  bool empty() const { return !(r_lo < r_hi); }
};

/* Descriptor scratch for phi_analytic(): one aed/fd pair sized to the full
 * descriptor. Callers own it (pair_tadah keeps one per LammpsTadah, sized in
 * setup_eam_fastpath; the fast kernels are serial). */
struct CollapseScratch {
  tadah::core::aed_type aed;
  tadah::core::fd_type fd;

  void resize(const std::size_t ndesc) {
    if (aed.size() != ndesc) aed = tadah::core::aed_type(ndesc);
    if (fd.rows() != ndesc) fd = tadah::core::fd_type(ndesc);
  }
};

/* The tables of one pair of elements, atomic numbers Zi and Zj (Zi first
 * in the potential's ATOM order, or Zi == Zj). */
struct EamPairTables {
  int Zi = 0, Zj = 0;
  EamRadialTable phi;      // pair energy (per pair, total; halves tallied)
  TableCertificate phi_cert;  // phi table vs phi_pair_analytic()
  /* Density at an atom of Zi from a neighbour of Zj (empty without a
   * many-body term), and rho_ji at an atom of Zj from one of Zi: empty for
   * Zi == Zj and for a density symmetric in the pair (the pair weights of
   * DM_Embed and DM_REAM are), where rho is both. Certificates against
   * eam_density(). */
  EamRadialTable rho;
  TableCertificate rho_cert;
  EamRadialTable rho_ji;
  TableCertificate rho_ji_cert;
  /* What the kernels read: the coefficients of the tables above on their
   * one grid (seg_nr nodes, the grid of the longer cutoff), segment after
   * segment, seg_stride doubles each. A segment holds a block of
   * int(order) + 1 coefficients of each table, rho first (a septic block
   * fills one 64-byte line, which the density pass reads alone), then
   * rho_ji if it has a table, then phi, at the offsets off_*. A table's
   * blocks beyond its own cutoff are 0, so that the shorter function is
   * exactly 0 there. Empty when each table has a grid of its own
   * (eam_grid()): the kernels then read the tables themselves. */
  std::vector<double, collapse_detail::CacheLineAllocator<double>> seg;
  int seg_nr = 0;
  int seg_stride = 0;
  int off_rho = 0, off_rho_ji = 0, off_phi = 0;
};

struct EamCollapseTables {
  bool valid = false;
  bool has_mb = true;      // false for the pure-2b (phi-only) collapse
  /* The atomic numbers of the elements, in the potential's ATOM order,
   * and the tables of each pair of elements a <= b (indices of Z) at
   * pair_index(a, b). */
  std::vector<int> Z;
  std::vector<EamPairTables> pairs;
  /* Embedding F(rho_bar) on [0, rho_top], the same for every element:
   * empty (nr 0) without a many-body term or when the embedding functions
   * have no end. With an empty F_cert F is analytic everywhere, and F_why
   * says why. */
  EamRadialTable F;
  TableCertificate F_cert;    // F table vs eam_embed() (empty: F analytic)
  std::string F_why;          // why F has no certified range ("" if it has)
  tadah::core::t_type w;   // full model weight vector (for eam_embed)
  /* The fixed baseline of the potential (CORE lines), part of phi of each
   * pair with a term, in its table and below its certified range; nullptr
   * without one. Set by build_collapse(). */
  std::shared_ptr<const models::FixedBaseline> core;

  /* Index in `pairs` of the elements a and b, in either order: (0,0),
   * (0,1), ..., (0,n-1), (1,1), ... */
  std::size_t pair_index(std::size_t a, std::size_t b) const {
    if (a > b) std::swap(a, b);
    const std::size_t n = Z.size();
    return a * (2 * n - a + 1) / 2 + (b - a);
  }
  const EamPairTables &pair(const std::size_t a, const std::size_t b) const {
    return pairs[pair_index(a, b)];
  }
};

/* What a kernel reads of one table: its blocks in the segments of its
 * pair (EamPairTables::seg) and the lower end of its certified range
 * (copied, so that a kernel can keep them in locals). */
struct EamTableRef {
  const double *c = nullptr;
  int stride = 0;
  int nr = 0;
  double inv_dr = 0.0;
  double r_lo = 0.0;

  EamTableRef() = default;
  /* A table alone, in its own segments (one block each). */
  EamTableRef(const EamRadialTable &t, const TableCertificate &cert)
      : c(t.c.data()), stride(static_cast<int>(t.order) + 1), nr(t.nr),
        inv_dr(t.inv_dr), r_lo(cert.r_lo) {}
  EamTableRef(const EamPairTables &P, const int off,
              const TableCertificate &cert)
      : c(P.seg.data() + off), stride(P.seg_stride), nr(P.seg_nr),
        inv_dr(P.phi.inv_dr), r_lo(cert.r_lo) {}
  /* NB > 0: the segments hold NB blocks (a compile-time stride, which
   * the kernels give when they know the layout); 0: `stride`. */
  template <TableOrder O, int NB = 0>
  inline void eval_as(const double r, double &val, double &der) const {
    collapse_detail::eval_segments<O>(c, seg_stride<O, NB>(), nr, inv_dr, r,
                                      val, der);
  }
  template <TableOrder O, int NB>
  inline int seg_stride() const {
    return NB > 0 ? NB * (static_cast<int>(O) + 1) : stride;
  }
};

/* The tables of a pair of atoms i and j of elements a and b (indices of
 * EamCollapseTables::Z), in that order: phi, the density at i from j
 * (rho_ij) and at j from i (rho_ji), on one grid (or each on its own,
 * eam_grid()); r_lo, the lowest r from which all three are certified (one
 * segment index then serves them all); and the atomic numbers for the
 * analytic functions below the certified ranges. */
struct EamPairRef {
  EamTableRef phi, rho_ij, rho_ji;
  double r_lo = 0.0;
  int Zi = 0, Zj = 0;
  /* The term of the fixed baseline of the pair, added to phi below the
   * certified range; nullptr for none. */
  const models::BaselineTerm *core = nullptr;
};

inline EamPairRef pair_ref(const EamCollapseTables &T, const std::size_t a,
                           const std::size_t b) {
  const EamPairTables &P = T.pair(a, b);
  EamPairRef R;
  R.Zi = T.Z[a];
  R.Zj = T.Z[b];
  R.core = T.core ? T.core->term(R.Zi, R.Zj) : nullptr;
  /* tables on grids of their own (eam_grid()) are not fused */
  const bool fused = !P.seg.empty();
  const auto ref = [&](const EamRadialTable &t, const int off,
                       const TableCertificate &cert) {
    return fused ? EamTableRef(P, off, cert) : EamTableRef(t, cert);
  };
  R.phi = ref(P.phi, P.off_phi, P.phi_cert);
  R.r_lo = R.phi.r_lo;
  if (!T.has_mb) return R;
  const EamTableRef first = ref(P.rho, P.off_rho, P.rho_cert);   // at Zi from Zj
  const EamTableRef second = a == b || P.rho_ji.c.empty()
                                 ? first
                                 : ref(P.rho_ji, P.off_rho_ji, P.rho_ji_cert);
  const bool in_order = a <= b;
  R.rho_ij = in_order ? first : second;
  R.rho_ji = in_order ? second : first;
  R.r_lo = std::max({R.phi.r_lo, R.rho_ij.r_lo, R.rho_ji.r_lo});
  return R;
}

namespace collapse_detail {

/* "%.6g": enough digits to name a node unambiguously (dr / r > 1e-4). */
inline std::string fmt_r(const double x) {
  char b[32];
  std::snprintf(b, sizeof b, "%.6g", x);
  return b;
}

/* One significant digit, exponent without padding: 4e-10, 1e-9, 0. */
inline std::string fmt_e1(const double x) {
  if (x == 0.0) return "0";
  char b[32];
  std::snprintf(b, sizeof b, "%.0e", x);   // e.g. "4e-10", "1e-09"
  const std::string s(b);
  const std::size_t e = s.find('e');
  if (e == std::string::npos) return s;
  std::string digits = s.substr(e + 2);
  digits.erase(0, digits.find_first_not_of('0'));
  if (digits.empty()) return s.substr(0, e);
  return s.substr(0, e) + "e" + (s[e + 1] == '-' ? "-" : "") + digits;
}

/* "phi table certified for r in [3.269, 5.58191]": the certified range of
 * one table as the load-time log line states it (format_collapse_report()
 * and the journal of a nested fit print this text). `arg` names the
 * table's argument: r, or rho for F. */
inline std::string range_clause(const std::string &what,
                                const TableCertificate &c,
                                const char *arg = "r") {
  return what + " certified for " + arg + " in [" + fmt_r(c.r_lo) + ", " +
         fmt_r(c.r_hi) + "]";
}

inline std::string cert_clause(const std::string &what,
                               const TableCertificate &c,
                               const char *val, const char *der,
                               const char *arg = "r") {
  return range_clause(what, c, arg) + " (rel tol " + fmt_e1(c.tol) + ": " +
         val + " " + fmt_e1(c.max_rel_val) + ", " + der + " " +
         fmt_e1(c.max_rel_der) + ")";
}

/* Why a radial table has no certified range: the range is one interval
 * ending at the cutoff, so it is empty exactly when the top segment fails
 * (segments further down may pass). */
inline std::string uncertified(const std::string &what,
                               const TableCertificate &c) {
  return what + " table misses rel tol " + fmt_e1(c.tol) +
         " already in its top segment, just below the cutoff r=" +
         fmt_r(c.r_hi);
}

/* f'' and f''' at x from f' at x + j del, j = -2..2 (d0 = f'(x)): central
 * differences of fourth order. */
template <class F>
inline void central_curvature(F &f, const double x, const double d0,
                              const double del, double &s, double &u) {
  double a, d1p, d1m, d2p, d2m;
  f(x + del, a, d1p);
  f(x - del, a, d1m);
  f(x + 2.0 * del, a, d2p);
  f(x - 2.0 * del, a, d2m);
  s = (8.0 * (d1p - d1m) - (d2p - d2m)) / (12.0 * del);
  u = (-d2p + 16.0 * d1p - 30.0 * d0 + 16.0 * d1m - d2m) / (12.0 * del * del);
}

/* The same from f' at x + sgn i del, i = 0..4 (sgn = +1 or -1), on one side
 * of x only: f'' to fourth order, f''' to third. */
template <class F>
inline void one_sided_curvature(F &f, const double x, const double d0,
                                const double del, const double sgn,
                                double &s, double &u) {
  double q[5], a;
  q[0] = d0;
  for (int i = 1; i < 5; ++i) f(x + sgn * i * del, a, q[i]);
  s = sgn * (-25.0 * q[0] + 48.0 * q[1] - 36.0 * q[2] + 16.0 * q[3] -
             3.0 * q[4]) / (12.0 * del);
  u = (35.0 * q[0] - 104.0 * q[1] + 114.0 * q[2] - 56.0 * q[3] +
       11.0 * q[4]) / (12.0 * del * del);
}

/* The coefficients a_0 .. a_7 of the septic segment of length h (h2 = h^2,
 * h3 = h^3) between two nodes of values p0, p1, derivatives d0, d1, second
 * derivatives s0, s1 and third derivatives u0, u1: p(t) = sum_i a_i t^i on
 * [0, 1], a_0..a_3 matching the lower node and a_4..a_7 solving the four
 * conditions at the upper one. */
inline void septic_segment(const double p0, const double p1, const double d0,
                           const double d1, const double s0, const double s1,
                           const double u0, const double u1, const double h,
                           const double h2, const double h3, double *a) {
  const double m0 = d0 * h, m1 = d1 * h;
  a[0] = p0;
  a[1] = m0;
  a[2] = 0.5 * s0 * h2;
  a[3] = u0 * h3 / 6.0;
  const double A = p1 - (a[0] + a[1] + a[2] + a[3]);
  const double B = m1 - (a[1] + 2.0 * a[2] + 3.0 * a[3]);
  const double C = s1 * h2 - (2.0 * a[2] + 6.0 * a[3]);
  const double E = u1 * h3 - 6.0 * a[3];
  a[4] = 35.0 * A - 15.0 * B + 2.5 * C - E / 6.0;
  a[5] = -84.0 * A + 39.0 * B - 7.0 * C + 0.5 * E;
  a[6] = 70.0 * A - 34.0 * B + 6.5 * C - 0.5 * E;
  a[7] = -20.0 * A + 10.0 * B - 2.0 * C + E / 6.0;
}

/* The coefficients a of segment k of length h (h2 = h^2, h3 = h^3). */
inline void fill_one(const EamRadialTable &tab, const std::vector<double> &s,
                     const std::vector<double> &u, const int k,
                     const double h, const double h2, const double h3,
                     double *a) {
  const double p0 = tab.v[k], p1 = tab.v[k + 1];
  if (tab.order == TableOrder::Cubic) {
    const double m0 = tab.d[k] * h, m1 = tab.d[k + 1] * h;
    a[0] = p0;
    a[1] = m0;
    a[2] = 3.0 * (p1 - p0) - 2.0 * m0 - m1;
    a[3] = 2.0 * (p0 - p1) + m0 + m1;
    return;
  }
  septic_segment(p0, p1, tab.d[k], tab.d[k + 1], s[k], s[k + 1], u[k],
                 u[k + 1], h, h2, h3, a);
}

/* The coefficients of every segment from the node values v, derivatives d
 * and, for a septic table, second and third derivatives s and u. With
 * p(t) = sum_i a_i t^i on [0, 1], a_0..a_3 match the lower node and
 * a_4..a_7 solve the four conditions at the upper one. A top segment
 * shorter than dr (top_len) is solved on its own length and its
 * coefficients rescaled to t = (r - (nr-2) dr) / dr, the variable of the
 * grid. */
inline void fill_segments(EamRadialTable &tab, const std::vector<double> &s,
                          const std::vector<double> &u) {
  const int m = static_cast<int>(tab.order) + 1;
  tab.c.assign(static_cast<std::size_t>(m) * (tab.nr - 1), 0.0);
  for (int k = 0; k < tab.nr - 1; ++k) {
    const bool short_top = tab.top_len > 0.0 && k == tab.nr - 2;
    const double h = short_top ? tab.top_len : tab.dr, h2 = h * h,
                 h3 = h2 * h;
    double *a = tab.c.data() + static_cast<std::size_t>(m) * k;
    fill_one(tab, s, u, k, h, h2, h3, a);
    if (!short_top) continue;
    const double q = tab.dr / h;
    double p = q;
    for (int i = 1; i < m; ++i, p *= q) a[i] *= p;
  }
}

} // namespace collapse_detail

/* Fill the radial table `tab` of f(r, v, d) (value and derivative), of
 * segments of `order`, on the grid of spacing dr (1 / inv_dr in the
 * kernels) from 0 up to rmax, nr nodes: nodes 1..nr-2 at k*dr, below rmax,
 * and the top node at rmax, which holds the limit from below: the table
 * stands in for r < rmax, and a cutoff function may drop to 0 AT rmax
 * (Cut_Dummy does), which would pull the whole top segment towards 0;
 * sampling at nextafter(rmax, 0) also avoids (nr-1)*dr rounding above
 * rmax. When rmax is not a node of the grid, the top segment is shorter
 * than dr (top_len). Node 0 is a linear extrapolation of node 1, so the
 * head segment [0, dr) is defined but never certified. A septic table
 * takes f'' and f''' at node k from f' at k dr +- dr/4 and +- dr/2
 * (central differences); at the top node, and at a node closer than dr/2
 * to it, from f' below it (one-sided); and 0 at node 0. */
template <class F>
inline void sample_table_on(EamRadialTable &tab, const double rmax,
                            const int nr, const double dr,
                            const double inv_dr, F &&f,
                            const TableOrder order) {
  tab.order = order;
  tab.exact_head = false;
  tab.nr = nr;
  tab.rmax = rmax;
  tab.dr = dr;
  tab.inv_dr = inv_dr;
  const double h_top = rmax - (nr - 2) * dr;
  tab.top_len = std::fabs(h_top - dr) <= 1e-9 * dr ? 0.0 : h_top;
  tab.v.assign(nr, 0.0);
  tab.d.assign(nr, 0.0);
  for (int k = 1; k < nr - 1; ++k) f(k * tab.dr, tab.v[k], tab.d[k]);
  const double r_top = std::nextafter(rmax, 0.0);
  f(r_top, tab.v[nr - 1], tab.d[nr - 1]);
  tab.d[0] = tab.d[1];
  tab.v[0] = tab.v[1] - tab.d[1] * tab.dr;

  std::vector<double> s, u;
  if (order == TableOrder::Septic) {
    s.assign(nr, 0.0);
    u.assign(nr, 0.0);
    const double del = 0.25 * tab.dr;
    for (int k = 1; k < nr - 1; ++k) {
      const double x = k * tab.dr;
      if (x + 2.0 * del < r_top)
        collapse_detail::central_curvature(f, x, tab.d[k], del, s[k], u[k]);
      else
        collapse_detail::one_sided_curvature(f, x, tab.d[k], del, -1.0, s[k],
                                             u[k]);
    }
    collapse_detail::one_sided_curvature(f, r_top, tab.d[nr - 1], del, -1.0,
                                         s[nr - 1], u[nr - 1]);
  }
  collapse_detail::fill_segments(tab, s, u);
}

/* The same on the table's own grid, of spacing rmax / (nr - 1): rmax is
 * the top node. */
template <class F>
inline void sample_table(EamRadialTable &tab, const double rmax,
                         const int nr, F &&f, const TableOrder order) {
  const double dr = rmax / (nr - 1);
  sample_table_on(tab, rmax, nr, dr, 1.0 / dr, std::forward<F>(f), order);
}

/* The grid that the phi and rho tables of a potential share
 * (build_eam_collapse()): spacing dr (1 / inv_dr in the kernels) and the
 * nodes of each table. With one cutoff it is the grid of sample_table(),
 * nr nodes. With two, the shorter cutoff rc_s is node m of the grid, m the
 * largest that keeps nr nodes up to the longer cutoff rc_l (rc_l lies in
 * the top segment, which may be shorter than dr), and inv_dr places every
 * r >= rc_s in segment m or above, where the blocks of the shorter
 * function are 0. With two far apart (eam_split_cutoffs()) each table
 * takes the grid of sample_table() up to its own cutoff, nr nodes, and
 * `shared` is false. */
struct EamGrid {
  bool shared = true;
  double dr_phi = 0.0, inv_dr_phi = 0.0;
  double dr_rho = 0.0, inv_dr_rho = 0.0;
  int nr_phi = 0, nr_rho = 0;
};

/* Whether phi and rho, of cutoffs rc_phi and rc_rho, take grids of their
 * own: when the sphere of the shorter cutoff holds less than half the
 * volume of the longer one (the shorter cutoff below 0.7937 of the
 * longer). Most pairs then lie beyond the shorter cutoff, where a test of
 * it mostly goes one way, and on one grid the shorter function would keep
 * only that ratio of the nodes; otherwise one grid lets one index serve
 * both functions with no test (a test taken either way at random costs
 * more than the polynomial of the 0 blocks). */
inline bool eam_split_cutoffs(const double rc_phi, const double rc_rho) {
  const double q = std::min(rc_phi, rc_rho) / std::max(rc_phi, rc_rho);
  return q * q * q < 0.5;
}

inline EamGrid eam_grid(const double rc_phi, const double rc_rho,
                        const int nr) {
  EamGrid g;
  const double rc_l = std::max(rc_phi, rc_rho);
  const double rc_s = std::min(rc_phi, rc_rho);
  const auto own = [nr](const double rc, double &dr, double &inv_dr,
                        int &n) {
    dr = rc / (nr - 1);
    inv_dr = 1.0 / dr;
    n = nr;
  };
  if (!(rc_s < rc_l) || eam_split_cutoffs(rc_phi, rc_rho)) {
    g.shared = !(rc_s < rc_l);
    own(rc_phi, g.dr_phi, g.inv_dr_phi, g.nr_phi);
    own(rc_rho, g.dr_rho, g.inv_dr_rho, g.nr_rho);
    return g;
  }
  const int m = std::max(
      2, static_cast<int>(std::floor(rc_s * (nr - 1) / rc_l)));
  double dr = rc_s / m;
  double inv_dr = 1.0 / dr;
  while (static_cast<int>(rc_s * inv_dr) < m)
    inv_dr = std::nextafter(inv_dr, 2.0 * inv_dr);
  const int nseg_l =
      std::max(m, static_cast<int>(std::ceil(rc_l / dr - 1e-9)));
  g.dr_phi = g.dr_rho = dr;
  g.inv_dr_phi = g.inv_dr_rho = inv_dr;
  (rc_phi < rc_rho ? g.nr_phi : g.nr_rho) = m + 1;
  (rc_phi < rc_rho ? g.nr_rho : g.nr_phi) = nseg_l + 1;
  return g;
}

/* Fill the F table `tab` on [0, top], nr nodes, from f(x, v, d): every
 * node exact, node 0 at x = 0 and the top node at x = top (f is defined on
 * both sides of top). A septic table takes f'' and f''' from f' at
 * x +- dr/4 and +- dr/2, at node 0 from f' above it only (an embedding may
 * be undefined below 0). */
template <class F>
inline void sample_embed_table(EamRadialTable &tab, const double top,
                               const int nr, F &&f, const TableOrder order) {
  tab.order = order;
  tab.exact_head = true;
  tab.nr = nr;
  tab.rmax = top;
  tab.top_len = 0.0;
  tab.dr = top / (nr - 1);
  tab.inv_dr = 1.0 / tab.dr;
  tab.v.assign(nr, 0.0);
  tab.d.assign(nr, 0.0);
  for (int k = 0; k < nr - 1; ++k) f(k * tab.dr, tab.v[k], tab.d[k]);
  f(top, tab.v[nr - 1], tab.d[nr - 1]);

  std::vector<double> s, u;
  if (order == TableOrder::Septic) {
    s.assign(nr, 0.0);
    u.assign(nr, 0.0);
    const double del = 0.25 * tab.dr;
    collapse_detail::one_sided_curvature(f, 0.0, tab.d[0], del, 1.0, s[0],
                                         u[0]);
    for (int k = 1; k < nr; ++k)
      collapse_detail::central_curvature(f, k == nr - 1 ? top : k * tab.dr,
                                         tab.d[k], del, s[k], u[k]);
  }
  collapse_detail::fill_segments(tab, s, u);
}

/* Check intervals per table segment (see check_segment()). */
constexpr int kCollapseCheckIntervals = 32;

/* What check_segment() found on one table segment. */
struct SegmentCheck {
  bool finite = true;   // every node, analytic value and error is finite
  double err_v = 0.0;   // bound on |table - f| over the segment
  double err_d = 0.0;   // bound on |table' - f'| over the segment
  double max_v = 0.0;   // max |f| over the segment's nodes and check points
  double max_d = 0.0;   // max |f'| over the same points
};

namespace collapse_detail {

/* Bound on max |e(t)| over t in [0, 1] from the signed samples
 * e[i] = e(i/n), i = 0..n, of an interpolation error (e[0] = e[n] = 0:
 * the table interpolates its nodes).
 *
 * Between two samples the error may peak where f loses smoothness (a knot
 * of the basis, the junction of a switching cutoff), and the peak can be
 * narrow. On either side of such a point the error is smooth, so its value
 * there is bounded by the linear extrapolation from the two neighbouring
 * samples on that side plus the magnitude of their second difference (a
 * curvature allowance). The bound is the largest sample and the largest
 * such extrapolation, taken from both sides of every sample. It holds when
 * at most one point of lost smoothness lies between adjacent samples; for
 * a smooth error it exceeds the maximum by a few per cent (n = 32). */
inline double interval_error_bound(const double *e, const int n) {
  double b = 0.0;
  for (int i = 1; i < n; ++i) {
    double fwd = std::fabs(2.0 * e[i] - e[i - 1]);   // towards i + 1
    if (i >= 2) fwd += std::fabs(e[i] - 2.0 * e[i - 1] + e[i - 2]);
    double bwd = std::fabs(2.0 * e[i] - e[i + 1]);   // towards i - 1
    if (i <= n - 2) bwd += std::fabs(e[i] - 2.0 * e[i + 1] + e[i + 2]);
    b = std::max({b, std::fabs(e[i]), fwd, bwd});
  }
  return b;
}

} // namespace collapse_detail

/* Compare table segment s ([s dr, (s+1) dr]) with the analytic f(r, v, d)
 * it samples, at the kCollapseCheckIntervals - 1 interior points
 * t = i / kCollapseCheckIntervals, and bound the value and derivative
 * errors over the whole segment (collapse_detail::interval_error_bound).
 * Dense sampling matters: a knot or cutoff junction next to a node puts a
 * narrow error peak between sparse check points (three points per segment
 * underestimated the derivative error by up to 3.5x). */
template <class F>
inline SegmentCheck check_segment(const EamRadialTable &tab, const int s,
                                  F &&f) {
  using tadah::core::is_finite;
  constexpr int n = kCollapseCheckIntervals;
  SegmentCheck c;
  for (int k = s; k <= s + 1; ++k) {
    if (!is_finite(tab.v[k]) || !is_finite(tab.d[k])) {
      c.finite = false;
      return c;
    }
    c.max_v = std::max(c.max_v, std::fabs(tab.v[k]));
    c.max_d = std::max(c.max_d, std::fabs(tab.d[k]));
  }
  double ev[n + 1], ed[n + 1];
  ev[0] = ev[n] = ed[0] = ed[n] = 0.0;
  for (int i = 1; i < n; ++i) {
    const double r = tab.segment_point(s, static_cast<double>(i) / n);
    double av = 0.0, ad = 0.0, tv = 0.0, td = 0.0;
    f(r, av, ad);
    tab.eval(r, tv, td);
    ev[i] = tv - av;
    ed[i] = td - ad;
    if (!is_finite(av) || !is_finite(ad) || !is_finite(ev[i]) ||
        !is_finite(ed[i])) {
      c.finite = false;
      return c;
    }
    c.max_v = std::max(c.max_v, std::fabs(av));
    c.max_d = std::max(c.max_d, std::fabs(ad));
  }
  c.err_v = collapse_detail::interval_error_bound(ev, n);
  c.err_d = collapse_detail::interval_error_bound(ed, n);
  return c;
}

/* Certify `tab` against the analytic f(r, v, d) it samples.
 *
 * Segments are scanned top-down from the upper edge. Segment s passes when
 * its error bounds (check_segment()) are at most tol * M_v(s) for the value
 * and tol * M_d(s) for the derivative, with the unit-free floor
 *   M(s) = max( max|f| on [rc/2, rc], max |f| over segments s' >= s )
 * (separately for f and f'; rc the upper edge). The floor keeps zero
 * crossings and tapered cutoffs, where |f| -> 0, from failing on errors
 * that are small on the function's own scale, while the running maximum
 * keeps the criterion relative where |f| grows (r^-12 walls). An F table
 * (exact_head) has no wall: its floor is max |f| over all its nodes, the
 * scale of the embedding function on its whole table. max_rel_val
 * / max_rel_der are the largest bound / floor ratios over the certified
 * segments.
 *
 * r_lo is the upper node of the highest failing segment: at least dr for a
 * radial table, whose extrapolated head [0, dr) is never certified, and 0
 * for an F table (exact_head) whose every segment passes. A non-finite
 * value or error fails its segment. The certified range is one interval
 * ending at the upper edge, so a single failing segment ends it. When the
 * top segment fails, the certificate is empty (r_lo == r_hi). */
template <class F>
inline TableCertificate certify_table(const EamRadialTable &tab, F &&f,
                                      const double tol = kCollapseRelTol) {
  using tadah::core::is_finite;
  TableCertificate c;
  c.tol = tol;
  c.r_hi = tab.rmax;
  c.r_lo = tab.rmax;
  const int nseg = tab.nr - 1;
  if (nseg < 2) return c;

  double ref_v = 0.0, ref_d = 0.0;   // max |f|, |f'| on [rc/2, rc] (F: all)
  for (int k = tab.exact_head ? 0 : 1; k < tab.nr; ++k) {
    if (!tab.exact_head && k * tab.dr < 0.5 * tab.rmax) continue;
    if (is_finite(tab.v[k])) ref_v = std::max(ref_v, std::fabs(tab.v[k]));
    if (is_finite(tab.d[k])) ref_d = std::max(ref_d, std::fabs(tab.d[k]));
  }

  const int s_min = tab.exact_head ? 0 : 1;   // a radial head is extrapolated
  double run_v = ref_v, run_d = ref_d;
  int s = nseg - 1;
  for (; s >= s_min; --s) {
    const SegmentCheck k = check_segment(tab, s, f);
    if (!k.finite) break;
    run_v = std::max(run_v, k.max_v);
    run_d = std::max(run_d, k.max_d);
    if (k.err_v > tol * run_v || k.err_d > tol * run_d) break;
    if (run_v > 0.0) c.max_rel_val = std::max(c.max_rel_val, k.err_v / run_v);
    if (run_d > 0.0) c.max_rel_der = std::max(c.max_rel_der, k.err_d / run_d);
  }
  c.r_lo = (s == nseg - 1) ? tab.rmax : (s + 1) * tab.dr;
  c.n = nseg - 1 - s;
  if (c.n == 0) c.max_rel_val = c.max_rel_der = 0.0;
  return c;
}

/* The analytic pair term w . aed(r) and its r-derivative w . fd(r), from
 * the 2b descriptor's own calc_all (zeroed scratch). Builds the phi table
 * nodes and is the fast kernels' evaluation below the certified range, so
 * both agree with the generic compute path node for node. `scratch` must be
 * sized to the descriptor (w.size()). */
inline void phi_analytic(const models::DC_Selector &S,
                         const tadah::core::t_type &w,
                         const int Zi, const int Zj, const double r,
                         CollapseScratch &scratch, double &v, double &d) {
  scratch.aed.set_zero();
  scratch.fd.set_zero();
  S.d2b->calc_all(Zi, Zj, r, r * r, scratch.aed, scratch.fd, 1.0);
  double pv = 0.0, pd = 0.0;
  const std::size_t ndesc = w.size();
  for (std::size_t c = 0; c < ndesc; ++c) {
    pv += w(c) * scratch.aed(c);
    pd += w(c) * scratch.fd(c, 0);
  }
  v = pv;
  d = pd;
}

/* The energy of a pair of atoms of Zi and Zj: the mean of the pair terms
 * of both atoms, phi_analytic() of (Zi, Zj) and of (Zj, Zi), as the
 * generic kernel tallies half of each (one call for Zi == Zj). */
inline void phi_pair_analytic(const models::DC_Selector &S,
                              const tadah::core::t_type &w,
                              const int Zi, const int Zj, const double r,
                              CollapseScratch &scratch, double &v, double &d) {
  phi_analytic(S, w, Zi, Zj, r, scratch, v, d);
  if (Zi == Zj) return;
  double v2, d2;
  phi_analytic(S, w, Zj, Zi, r, scratch, v2, d2);
  v = 0.5 * (v + v2);
  d = 0.5 * (d + d2);
}

/* phi_pair_analytic() and the term @p core of the fixed baseline of the
 * pair (nullptr: none): the pair function of a potential with a core. */
inline void phi_core_analytic(const models::DC_Selector &S,
                              const tadah::core::t_type &w,
                              const models::BaselineTerm *core, const int Zi,
                              const int Zj, const double r,
                              CollapseScratch &scratch, double &v,
                              double &d) {
  phi_pair_analytic(S, w, Zi, Zj, r, scratch, v, d);
  if (!core) return;
  double cv = 0.0, cd = 0.0;
  core->eval(r, cv, cd);
  v += cv;
  d += cd;
}

/* phi(r) table of the element pair (Zi, Zj) from phi_pair_analytic(). */
inline void sample_phi_table(const models::DC_Selector &S,
                             const tadah::core::t_type &w,
                             const int Zi, const int Zj, const int nr,
                             EamRadialTable &tab, CollapseScratch &scratch,
                             const TableOrder order) {
  sample_table(tab, S.d2b->get_rcut(), nr,
               [&](const double r, double &v, double &d) {
                 phi_pair_analytic(S, w, Zi, Zj, r, scratch, v, d);
               }, order);
}

/* phi(r), phi'(r) for a pair of atoms of the pair P at r below the longer
 * of the two cutoffs: the table inside its certified range (exactly 0 from
 * the pair cutoff up), phi_pair_analytic() below it. The _as forms
 * evaluate tables of order O (the kernels choose the order once per call)
 * whose segments hold NB blocks (EamTableRef::eval_as; 0: any number). */
template <TableOrder O, int NB = 0>
inline void collapse_phi_as(const EamPairRef &P, const models::DC_Selector &S,
                            const tadah::core::t_type &w, const double r,
                            CollapseScratch &scratch, double &v, double &d) {
  if (r >= P.phi.r_lo) P.phi.eval_as<O, NB>(r, v, d);
  else phi_core_analytic(S, w, P.core, P.Zi, P.Zj, r, scratch, v, d);
}

/* rho(r), rho'(r) at the first atom of the pair P from the second (rho_ij)
 * and at the second from the first (rho_ji), at r below the longer of the
 * two cutoffs: the table inside its certified range (exactly 0 from the
 * density cutoff up), the descriptor's analytic eam_density() below it. */
template <TableOrder O, int NB = 0>
inline void collapse_rho_ij_as(const EamPairRef &P,
                               const models::DC_Selector &S, const double r,
                               double &v, double &d) {
  if (r >= P.rho_ij.r_lo) P.rho_ij.eval_as<O, NB>(r, v, d);
  else S.dmb->eam_density(P.Zi, P.Zj, r, v, d);
}
template <TableOrder O, int NB = 0>
inline void collapse_rho_ji_as(const EamPairRef &P,
                               const models::DC_Selector &S, const double r,
                               double &v, double &d) {
  if (r >= P.rho_ji.r_lo) P.rho_ji.eval_as<O, NB>(r, v, d);
  else S.dmb->eam_density(P.Zj, P.Zi, r, v, d);
}

/* Both densities of the pair P at r: rho_ij (v1, d1) and rho_ji (v2, d2),
 * as collapse_rho_ij_as() and collapse_rho_ji_as() give them. The two
 * tables share their grid: inside both certified ranges one segment index
 * serves both (also when they are one table, for a pair of one element:
 * no branch on it). */
template <TableOrder O, int NB = 0>
inline void collapse_rho_both_as(const EamPairRef &P,
                                 const models::DC_Selector &S, const double r,
                                 double &v1, double &d1, double &v2,
                                 double &d2) {
  if (r >= P.rho_ij.r_lo && r >= P.rho_ji.r_lo) {
    collapse_detail::eval_segments2<O>(P.rho_ij.c, P.rho_ji.c,
                                       P.rho_ij.seg_stride<O, NB>(),
                                       P.rho_ij.nr,
                                       P.rho_ij.inv_dr, r, v1, d1, v2, d2);
  } else {
    collapse_rho_ij_as<O, NB>(P, S, r, v1, d1);
    collapse_rho_ji_as<O, NB>(P, S, r, v2, d2);
  }
}

/* phi (v, d) and rho_ij (rv, rd) of the pair P at r, as collapse_phi_as()
 * and collapse_rho_ij_as() give them: from r_lo up, where both tables are
 * certified, from one segment index, with no test of either cutoff. */
template <TableOrder O, int NB = 0>
inline void collapse_phi_rho_as(const EamPairRef &P,
                                const models::DC_Selector &S,
                                const tadah::core::t_type &w, const double r,
                                CollapseScratch &scratch, double &v,
                                double &d, double &rv, double &rd) {
  if (r >= P.r_lo) {
    collapse_detail::eval_segments2<O>(P.phi.c, P.rho_ij.c,
                                       P.phi.seg_stride<O, NB>(), P.phi.nr,
                                       P.phi.inv_dr, r, v, d, rv, rd);
  } else {
    collapse_phi_as<O, NB>(P, S, w, r, scratch, v, d);
    collapse_rho_ij_as<O, NB>(P, S, r, rv, rd);
  }
}

/* The same with rho_ji (rv2, rd2) too. */
template <TableOrder O, int NB = 0>
inline void collapse_phi_rho_both_as(const EamPairRef &P,
                                     const models::DC_Selector &S,
                                     const tadah::core::t_type &w,
                                     const double r, CollapseScratch &scratch,
                                     double &v, double &d, double &rv,
                                     double &rd, double &rv2, double &rd2) {
  if (r >= P.r_lo) {
    collapse_detail::eval_segments3<O>(P.phi.c, P.rho_ij.c, P.rho_ji.c,
                                       P.phi.seg_stride<O, NB>(), P.phi.nr,
                                       P.phi.inv_dr, r, v, d, rv, rd, rv2,
                                       rd2);
  } else {
    collapse_phi_as<O, NB>(P, S, w, r, scratch, v, d);
    collapse_rho_both_as<O, NB>(P, S, r, rv, rd, rv2, rd2);
  }
}

/* Whether phi and rho of the EAM collapse T lie on grids of their own,
 * each of TableLayout::nr nodes up to its own cutoff (eam_grid(),
 * eam_split_cutoffs()), not on one: the pass of the forces of pair_style
 * tadah then tests both cutoffs. */
inline bool eam_own_grids(const EamCollapseTables &T) {
  return T.has_mb && !T.pairs.empty() && T.pairs.front().seg.empty();
}

/* The same for the elements a and b (indices of T.Z) with the order of
 * T's tables: phi of the pair, and the density at an atom of a from a
 * neighbour of b. */
inline void collapse_phi(const EamCollapseTables &T, const std::size_t a,
                         const std::size_t b, const models::DC_Selector &S,
                         const double r, CollapseScratch &scratch, double &v,
                         double &d) {
  const EamPairRef P = pair_ref(T, a, b);
  if (T.pair(a, b).phi.order == TableOrder::Septic)
    collapse_phi_as<TableOrder::Septic>(P, S, T.w, r, scratch, v, d);
  else collapse_phi_as<TableOrder::Cubic>(P, S, T.w, r, scratch, v, d);
}
inline void collapse_rho(const EamCollapseTables &T, const std::size_t a,
                         const std::size_t b, const models::DC_Selector &S,
                         const double r, double &v, double &d) {
  const EamPairRef P = pair_ref(T, a, b);
  if (T.pair(a, b).rho.order == TableOrder::Septic)
    collapse_rho_ij_as<TableOrder::Septic>(P, S, r, v, d);
  else collapse_rho_ij_as<TableOrder::Cubic>(P, S, r, v, d);
}

/* F(rho_bar), F'(rho_bar) of an atom: the F table on [r_lo, r_hi) of its
 * certificate, the descriptor's analytic eam_embed() outside it, and
 * everywhere when F has no certified range (F_cert empty). */
template <TableOrder O>
inline void collapse_embed_as(const EamCollapseTables &T,
                              const models::DC_Selector &S,
                              const double rho_bar, double &F, double &Fp) {
  if (rho_bar >= T.F_cert.r_lo && rho_bar < T.F_cert.r_hi)
    T.F.eval_as<O>(rho_bar, F, Fp);
  else S.dmb->eam_embed(T.w, rho_bar, F, Fp);
}
inline void collapse_embed(const EamCollapseTables &T,
                           const models::DC_Selector &S,
                           const double rho_bar, double &F, double &Fp) {
  if (rho_bar >= T.F_cert.r_lo && rho_bar < T.F_cert.r_hi)
    T.F.eval(rho_bar, F, Fp);
  else S.dmb->eam_embed(T.w, rho_bar, F, Fp);
}

namespace collapse_detail {

/* "septic tables, C^3" / "cubic table, C^1". */
inline std::string order_clause(const TableOrder order, const bool plural) {
  const bool septic = order == TableOrder::Septic;
  return std::string(septic ? "septic" : "cubic") +
         (plural ? " tables, " : " table, ") + (septic ? "C^3" : "C^1");
}

} // namespace collapse_detail

namespace collapse_detail {

/* "Ta-W": the element pair of P, as a log line names it. */
inline std::string pair_label(const EamPairTables &P) {
  return core::PeriodicTable::find_by_Z(P.Zi).symbol + "-" +
         core::PeriodicTable::find_by_Z(P.Zj).symbol;
}

/* The tables of one element pair as the log line names them: "phi" and
 * "rho" for a potential of one element; "Ta-W phi" and "Ta-W rho" for
 * several, or "Ta-W rho at Ta" and "Ta-W rho at W" (the density at an atom
 * of that element) when the two densities have tables of their own
 * (`two_rho`). */
struct PairNames {
  std::string phi, rho, rho_ji;
};
inline PairNames pair_names(const EamPairTables &P, const bool several,
                            const bool two_rho) {
  if (!several) return {"phi", "rho", ""};
  const std::string pair = pair_label(P);
  if (P.Zi == P.Zj || !two_rho) return {pair + " phi", pair + " rho", ""};
  return {pair + " phi",
          pair + " rho at " + core::PeriodicTable::find_by_Z(P.Zi).symbol,
          pair + " rho at " + core::PeriodicTable::find_by_Z(P.Zj).symbol};
}

} // namespace collapse_detail

/* The load-time log line (without the "Tadah!" prefix): the order and the
 * node counts of the tables, the certified range(s), the tolerance with the
 * errors achieved, and where the fast kernels evaluate analytically. For
 * several elements each table is named by its element pair (pair_names()).
 * Distances and densities are in the potential's units. */
inline std::string format_collapse_report(const EamCollapseTables &T) {
  using collapse_detail::cert_clause;
  using collapse_detail::fmt_r;
  using collapse_detail::order_clause;
  const bool several = T.Z.size() > 1;
  const EamPairTables &P0 = T.pairs.front();
  // nodes of the grid (of each grid, if each table has its own)
  const std::string nr = std::to_string(std::max(P0.phi.nr, P0.rho.nr));
  if (!T.has_mb) {
    std::string s = "pair-collapse fast path ON (2b-only; " +
                    order_clause(P0.phi.order, several) + ", " + nr +
                    " nodes): ";
    if (!several)
      return s + cert_clause("table", P0.phi_cert, "energy", "force") +
             "; analytic below r=" + fmt_r(P0.phi_cert.r_lo);
    for (std::size_t k = 0; k < T.pairs.size(); ++k)
      s += (k ? ", " : "") +
           cert_clause(collapse_detail::pair_names(T.pairs[k], true, false)
                               .phi + " table",
                       T.pairs[k].phi_cert, "energy", "force");
    return s + "; analytic below each certified range";
  }
  const bool f_table = !T.F_cert.empty();
  std::string s = "EAM-collapse fast path ON (" +
                  order_clause(P0.phi.order, true) + "; phi and rho " + nr +
                  " nodes" +
                  (f_table ? ", F " + std::to_string(T.F.nr) : "") + "): ";
  for (std::size_t k = 0; k < T.pairs.size(); ++k) {
    const EamPairTables &P = T.pairs[k];
    const bool two_rho = !P.rho_ji.c.empty();
    const collapse_detail::PairNames names =
        collapse_detail::pair_names(P, several, two_rho);
    s += (k ? ", " : "") +
         cert_clause(names.phi + " table", P.phi_cert, "energy", "force") +
         ", " +
         cert_clause(names.rho + " table", P.rho_cert, "density",
                     "derivative");
    if (two_rho)
      s += ", " + cert_clause(names.rho_ji + " table", P.rho_ji_cert,
                              "density", "derivative");
  }
  if (f_table)
    s += ", " + cert_clause("F table", T.F_cert, "energy", "derivative",
                            "rho");
  if (several)
    s += "; analytic below each certified range, F analytic ";
  else
    s += "; analytic below r=" + fmt_r(P0.phi_cert.r_lo) + " (phi) and r=" +
         fmt_r(P0.rho_cert.r_lo) + " (rho), F analytic ";
  s += f_table ? "for rho outside [" + fmt_r(T.F_cert.r_lo) + ", " +
                     fmt_r(T.F_cert.r_hi) + ")"
               : "everywhere (" + T.F_why + ")";
  return s;
}

namespace collapse_detail {

/* The checks every builder makes: the descriptors the collapse needs, the
 * node counts, the weights, and at least one element. */
inline bool collapse_inputs(const models::DC_Selector &S,
                            const tadah::core::t_type &w,
                            const std::vector<int> &Z, const bool mb,
                            const TableLayout &layout, std::string &why) {
  if (Z.empty()) { why = "no element"; return false; }
  if (!S.d2b || (mb && !S.dmb)) {
    why = mb ? "missing d2b/dmb" : "missing d2b";
    return false;
  }
  if (mb && !S.dmb->eam_form()) {
    why = "DM descriptor " + S.dmb->label() + " is not EAM-form";
    return false;
  }
  if (layout.nr < 3 || (mb && layout.nr_embed < 3)) {
    why = "table needs at least 3 nodes";
    return false;
  }
  const std::size_t ndesc = S.descriptor_size();
  if (w.size() != ndesc) {
    why = "weight count " + std::to_string(w.size()) +
          " != descriptor size " + std::to_string(ndesc);
    return false;
  }
  if (!(S.d2b->get_rcut() > 0.0) || (mb && !(S.dmb->get_rcut() > 0.0))) {
    why = "non-positive cutoff";
    return false;
  }
  return true;
}

/* The phi tables of every element pair of T (T.Z and T.pairs set) on the
 * grid g; false with `why` for the first whose top segment fails. */
inline bool build_phi_tables(const models::DC_Selector &S,
                             const tadah::core::t_type &w,
                             const TableLayout &layout, const EamGrid &g,
                             EamCollapseTables &T, CollapseScratch &scratch,
                             std::string &why) {
  const bool several = T.Z.size() > 1;
  for (EamPairTables &P : T.pairs) {
    const models::BaselineTerm *core =
        T.core ? T.core->term(P.Zi, P.Zj) : nullptr;
    const auto phi_fn = [&](const double r, double &v, double &d) {
      phi_core_analytic(S, w, core, P.Zi, P.Zj, r, scratch, v, d);
    };
    sample_table_on(P.phi, S.d2b->get_rcut(), g.nr_phi, g.dr_phi,
                    g.inv_dr_phi, phi_fn, layout.order);
    P.phi_cert = certify_table(P.phi, phi_fn);
    if (P.phi_cert.empty()) {
      why = uncertified(pair_names(P, several, false).phi, P.phi_cert);
      return false;
    }
  }
  return true;
}

/* The segments the kernels read (EamPairTables::seg) from the tables of
 * every element pair of T: rho, rho_ji (if it has a table of its own) and
 * phi, on the grid of the table with the most nodes; the blocks of a table
 * beyond its last segment are 0. */
inline void fuse_segments(EamCollapseTables &T) {
  for (EamPairTables &P : T.pairs) {
    std::vector<const EamRadialTable *> tabs;
    P.off_rho = P.off_rho_ji = P.off_phi = 0;
    const int m = static_cast<int>(P.phi.order) + 1;
    if (T.has_mb) {
      P.off_rho = m * static_cast<int>(tabs.size());
      tabs.push_back(&P.rho);
      P.off_rho_ji = P.off_rho;
      if (!P.rho_ji.c.empty()) {
        P.off_rho_ji = m * static_cast<int>(tabs.size());
        tabs.push_back(&P.rho_ji);
      }
    }
    P.off_phi = m * static_cast<int>(tabs.size());
    tabs.push_back(&P.phi);
    P.seg_nr = 0;
    for (const EamRadialTable *t : tabs) P.seg_nr = std::max(P.seg_nr, t->nr);
    P.seg_stride = m * static_cast<int>(tabs.size());
    P.seg.assign(static_cast<std::size_t>(P.seg_stride) * (P.seg_nr - 1),
                 0.0);
    for (std::size_t b = 0; b < tabs.size(); ++b)
      for (int k = 0; k < tabs[b]->nr - 1; ++k)
        std::copy_n(tabs[b]->c.data() + static_cast<std::size_t>(m) * k, m,
                    P.seg.data() + static_cast<std::size_t>(P.seg_stride) * k +
                        m * b);
  }
}

/* T.Z, and T.pairs with the element pair of each entry. */
inline void set_elements(const std::vector<int> &Z, EamCollapseTables &T) {
  T.Z = Z;
  T.pairs.assign(Z.size() * (Z.size() + 1) / 2, EamPairTables{});
  for (std::size_t a = 0; a < Z.size(); ++a)
    for (std::size_t b = a; b < Z.size(); ++b) {
      EamPairTables &P = T.pairs[T.pair_index(a, b)];
      P.Zi = Z[a];
      P.Zj = Z[b];
    }
}

} // namespace collapse_detail

/* Build the pure two-body collapse (phi tables only; INITMB false) of
 * `layout` for the elements of atomic numbers Z (the potential's ATOM
 * order). Returns false (with `why` set) when this S/model combination
 * does not collapse, or when a phi table has no certified range (its top
 * segment fails); the caller then keeps the generic compute path. `w` must
 * be the full linear weight vector (intercept columns included: no pair
 * term reads them). */
inline bool build_pair2b_collapse(const models::DC_Selector &S,
                                  const tadah::core::t_type &w,
                                  const std::vector<int> &Z,
                                  const TableLayout &layout,
                                  EamCollapseTables &T, std::string &why) {
  T.valid = false;
  if (!collapse_detail::collapse_inputs(S, w, Z, false, layout, why))
    return false;

  T.w = w;
  T.has_mb = false;
  collapse_detail::set_elements(Z, T);
  T.F = EamRadialTable{};        // no embedding in the pure-2b collapse
  T.F_cert = TableCertificate{};
  T.F_why = "no many-body term";

  CollapseScratch scratch;
  scratch.resize(S.descriptor_size());
  const double rc = S.d2b->get_rcut();
  if (!collapse_detail::build_phi_tables(S, w, layout,
                                         eam_grid(rc, rc, layout.nr), T,
                                         scratch, why))
    return false;
  collapse_detail::fuse_segments(T);

  T.valid = true;
  return true;
}

/* Build the EAM collapse tables (radial D2 + EAM-form DM) of `layout` for
 * the elements of atomic numbers Z (the potential's ATOM order). Returns
 * false (with `why` set) when this S/model combination does not collapse,
 * or when a phi or a rho table has no certified range (its top segment
 * fails); the caller then keeps the generic compute path. An F table
 * without a certified range, or none (an embedding without an end), does
 * not refuse: F is then analytic, and F_why says why. `w` must be the full
 * linear weight vector (intercept columns included: F reads the weights
 * of its own block). */
inline bool build_eam_collapse(const models::DC_Selector &S,
                               const tadah::core::t_type &w,
                               const std::vector<int> &Z,
                               const TableLayout &layout,
                               EamCollapseTables &T, std::string &why) {
  T.valid = false;
  if (!collapse_detail::collapse_inputs(S, w, Z, true, layout, why))
    return false;

  T.w = w;
  T.has_mb = true;
  collapse_detail::set_elements(Z, T);

  /* phi and rho on one grid (eam_grid()): the shorter cutoff on a node;
   * with two cutoffs far apart each on its own */
  const double rcmb = S.dmb->get_rcut();
  const EamGrid g = eam_grid(S.d2b->get_rcut(), rcmb, layout.nr);
  CollapseScratch scratch;
  scratch.resize(S.descriptor_size());
  if (!collapse_detail::build_phi_tables(S, w, layout, g, T, scratch, why))
    return false;

  /* rho(r): exact scalar density from the DM descriptor, at an atom of the
   * first element from one of the second, and for two elements the other
   * way round too; one table serves both when they sample to the same
   * coefficients and each is certified (a density symmetric in the pair) */
  const bool several = Z.size() > 1;
  for (EamPairTables &P : T.pairs) {
    const collapse_detail::PairNames names =
        collapse_detail::pair_names(P, several, true);
    const auto build = [&](const int Za, const int Zb, EamRadialTable &tab,
                           TableCertificate &cert, const std::string &what) {
      const auto rho_fn = [&](const double r, double &v, double &d) {
        S.dmb->eam_density(Za, Zb, r, v, d);
      };
      sample_table_on(tab, rcmb, g.nr_rho, g.dr_rho, g.inv_dr_rho, rho_fn,
                      layout.order);
      cert = certify_table(tab, rho_fn);
      if (!cert.empty()) return true;
      why = collapse_detail::uncertified(what, cert);
      return false;
    };
    if (!build(P.Zi, P.Zj, P.rho, P.rho_cert, names.rho)) return false;
    if (P.Zi != P.Zj) {
      if (!build(P.Zj, P.Zi, P.rho_ji, P.rho_ji_cert, names.rho_ji))
        return false;
      if (P.rho_ji.c == P.rho.c) {
        P.rho_ji = EamRadialTable{};
        P.rho_ji_cert = TableCertificate{};
      }
    }
  }
  if (g.shared) collapse_detail::fuse_segments(T);

  /* F(rho_bar) on [0, rho_top]: the descriptor's analytic embedding */
  T.F = EamRadialTable{};
  T.F_cert = TableCertificate{};
  T.F_why.clear();
  const std::optional<double> top = S.dmb->eam_embed_top();
  if (!top) {
    T.F_why = "its embedding functions have no end";
  } else {
    const auto F_fn = [&](const double x, double &v, double &d) {
      S.dmb->eam_embed(w, x, v, d);
    };
    sample_embed_table(T.F, *top, layout.nr_embed, F_fn, layout.order);
    T.F_cert = certify_table(T.F, F_fn);
    if (T.F_cert.empty())
      T.F_why = "its table misses rel tol " +
                collapse_detail::fmt_e1(T.F_cert.tol) +
                " already in its top segment, just below rho=" +
                collapse_detail::fmt_r(T.F_cert.r_hi);
  }

  T.valid = true;
  return true;
}

/* Why pair_style tadah does not evaluate the potential of context `c`
 * (descriptors `S`) from collapse tables, or "" when it does: it needs
 * EAMFAST true (its default), no DIMER, a linear model (BF_Linear,
 * Kern_Linear), a two-body term and a many-body term, if any, of the EAM
 * form (the pure two-body collapse samples any radial descriptor). BIAS,
 * NORM and any number of elements are accepted. The pair style and the
 * journal of a nested fit both ask this function, so they cannot
 * disagree; the tables may still fail to build (build_collapse()). */
inline std::string collapse_refusal(const tadah::core::Context &c,
                                    const models::DC_Selector &S) {
  /* EAMFAST is a blueprint BOOL with default_value=true: contains()
   * materialises the default on first query, so absent means enabled. The
   * guard keeps drivers with a blueprint-less Context on the (enabled)
   * default rather than throwing. */
  bool want = true;
  try {
    if (c.contains("EAMFAST")) want = c.get<bool>("EAMFAST");
  } catch (const std::exception &) { /* keep default */ }
  if (!want) return "EAMFAST false";

  if (c.get<bool>("DIMER", 0))
    return "DIMER true: the energy of a pair of molecules is not a sum of "
           "pair and embedding energies";
  const std::string function = c.get<std::string>("MODEL", 1);
  if (function != "BF_Linear" && function != "Kern_Linear")
    return "the model " + c.get<std::string>("MODEL", 0) + " " + function +
           " is not linear (BF_Linear or Kern_Linear)";
  if (!c.get<bool>("INIT2B")) return "INIT2B false: no two-body term";
  /* The core is part of the pair tables, which end at the two-body
   * cutoff. */
  if (models::has_fixed_baseline(c) && S.d2b &&
      models::FixedBaseline(c).rmax() > S.d2b->get_rcut())
    return "the core reaches beyond the two-body cutoff, where the pair "
           "tables end";
  /* MB present: only the EAM form collapses. Pure 2b (INITMB false) always
   * collapses -- the phi sampling is descriptor-agnostic. */
  if (c.get<bool>("INITMB") && !(S.dmb && S.dmb->eam_form()))
    return "the many-body term " + (S.dmb ? S.dmb->label() : std::string()) +
           " is not a function of a sum of pair densities (DM_Embed and "
           "DM_REAM are)";
  return "";
}

/* Whether pair_style tadah evaluates the potential from collapse tables
 * (collapse_refusal() is empty). */
inline bool collapse_applies(const tadah::core::Context &c,
                             const models::DC_Selector &S) {
  return collapse_refusal(c, S).empty();
}

/* Build the tables pair_style tadah builds for the potential of context `c`
 * (descriptors `S`, WEIGHTS, every element of ATOM) in `layout` (the
 * default, kSepticLayout, is that of `pair_style tadah`): the EAM collapse
 * with a many-body term, the pure two-body one without. Returns false with
 * `why` set when they do not build (see build_eam_collapse() and
 * build_pair2b_collapse()). Call it for a potential that
 * collapse_applies() accepts. */
inline bool build_collapse(const tadah::core::Context &c,
                           const models::DC_Selector &S,
                           EamCollapseTables &T, std::string &why,
                           const TableLayout &layout = kSepticLayout) {
  T.valid = false;
  if (!c.has_stored("WEIGHTS")) { why = "no WEIGHTS"; return false; }
  if (!c.has_stored("ATOM") || c.size("ATOM") == 0) {
    why = "no ATOM";
    return false;
  }
  std::vector<int> Z;
  for (std::size_t k = 0; k < c.size("ATOM"); ++k)
    Z.push_back(core::PeriodicTable::find_by_symbol(
                    c.get<std::string>("ATOM", k)).Z);
  tadah::core::t_type w;
  w.resize(c.size("WEIGHTS"));
  c.get<tadah::core::t_type>("WEIGHTS", w);
  T.core = models::has_fixed_baseline(c)
               ? std::make_shared<const models::FixedBaseline>(c)
               : nullptr;
  return c.get<bool>("INITMB")
      ? build_eam_collapse(S, w, Z, layout, T, why)
      : build_pair2b_collapse(S, w, Z, layout, T, why);
}

} // namespace tadah
#endif
