// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/radial_table.h>

#include <algorithm>
#include <cstdio>

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#define TADAH_RADIAL_AVX2 1
#include <immintrin.h>
#endif

namespace tadah {
namespace radial_detail {

/* Horner's rule for the value with the derivative accumulated alongside,
 * in the order of collapse_detail::eval_segments(), for every function. */
void eval_all_portable(const double *a, const int mpad, const double t,
                       const double inv_dr, double *v, double *d) {
  const std::size_t n = static_cast<std::size_t>(mpad);
  for (std::size_t f = 0; f < n; ++f) {
    double pv = a[7 * n + f], pd = pv;
    pv = pv * t + a[6 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[5 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[4 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[3 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[2 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[1 * n + f];
    pd = pd * t + pv;
    pv = pv * t + a[f];
    v[f] = pv;
    d[f] = pd * inv_dr;
  }
}

void eval_val_portable(const double *a, const int mpad, const double t,
                       double *v) {
  const std::size_t n = static_cast<std::size_t>(mpad);
  for (std::size_t f = 0; f < n; ++f) {
    double pv = a[7 * n + f];
    pv = pv * t + a[6 * n + f];
    pv = pv * t + a[5 * n + f];
    pv = pv * t + a[4 * n + f];
    pv = pv * t + a[3 * n + f];
    pv = pv * t + a[2 * n + f];
    pv = pv * t + a[1 * n + f];
    pv = pv * t + a[f];
    v[f] = pv;
  }
}

#ifdef TADAH_RADIAL_AVX2

/* The same, four functions at a time with fused multiply-adds. Compiled
 * for AVX2 and FMA alone, whatever the flags of the build: called only
 * when the CPU has them (best_radial_kernel()). */
__attribute__((target("avx2,fma"))) void
eval_all_avx2(const double *a, const int mpad, const double t,
              const double inv_dr, double *v, double *d) {
  const std::size_t n = static_cast<std::size_t>(mpad);
  const __m256d T = _mm256_set1_pd(t);
  const __m256d S = _mm256_set1_pd(inv_dr);
  for (std::size_t f = 0; f < n; f += 4) {
    __m256d pv = _mm256_loadu_pd(a + 7 * n + f), pd = pv;
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 6 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 5 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 4 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 3 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 2 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 1 * n + f));
    pd = _mm256_fmadd_pd(pd, T, pv);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + f));
    _mm256_storeu_pd(v + f, pv);
    _mm256_storeu_pd(d + f, _mm256_mul_pd(pd, S));
  }
}

__attribute__((target("avx2,fma"))) void
eval_val_avx2(const double *a, const int mpad, const double t, double *v) {
  const std::size_t n = static_cast<std::size_t>(mpad);
  const __m256d T = _mm256_set1_pd(t);
  for (std::size_t f = 0; f < n; f += 4) {
    __m256d pv = _mm256_loadu_pd(a + 7 * n + f);
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 6 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 5 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 4 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 3 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 2 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + 1 * n + f));
    pv = _mm256_fmadd_pd(pv, T, _mm256_loadu_pd(a + f));
    _mm256_storeu_pd(v + f, pv);
  }
}

#else

void eval_all_avx2(const double *a, const int mpad, const double t,
                   const double inv_dr, double *v, double *d) {
  eval_all_portable(a, mpad, t, inv_dr, v, d);
}

void eval_val_avx2(const double *a, const int mpad, const double t,
                   double *v) {
  eval_val_portable(a, mpad, t, v);
}

#endif

} // namespace radial_detail

bool radial_avx2_built() {
#ifdef TADAH_RADIAL_AVX2
  return true;
#else
  return false;
#endif
}

bool cpu_has_avx2_fma() {
#ifdef TADAH_RADIAL_AVX2
  __builtin_cpu_init();
  return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
#else
  return false;
#endif
}

RadialKernel best_radial_kernel() {
  return radial_avx2_built() && cpu_has_avx2_fma() ? RadialKernel::Avx2
                                                   : RadialKernel::Portable;
}

const char *radial_kernel_name(const RadialKernel k) {
  return k == RadialKernel::Avx2 ? "AVX2" : "portable";
}

std::string radial_tables_report(const std::string &label,
                                 const std::size_t functions,
                                 const std::vector<RadialTable> &tables,
                                 const std::vector<RadialTableCheck> &checks,
                                 const RadialKernel kernel) {
  int nr_lo = 0, nr_hi = 0;
  double val = 0.0, der = 0.0, tol = 0.0;
  std::size_t bytes = 0;
  for (std::size_t k = 0; k < tables.size(); ++k) {
    const int nr = tables[k].nr;
    nr_lo = k == 0 ? nr : std::min(nr_lo, nr);
    nr_hi = std::max(nr_hi, nr);
    bytes += tables[k].bytes();
    val = std::max(val, checks[k].max_rel_val);
    der = std::max(der, checks[k].max_rel_der);
    tol = std::max(tol, checks[k].tol);
  }
  char mb[32];
  std::snprintf(mb, sizeof mb, "%.1f", static_cast<double>(bytes) / 1048576.0);
  const std::string nodes = nr_lo == nr_hi
                                ? std::to_string(nr_hi)
                                : std::to_string(nr_lo) + " to " +
                                      std::to_string(nr_hi);
  return "radial tables of " + label + " ON (septic, " +
         std::to_string(functions) + " functions): " +
         std::to_string(tables.size()) + " table" +
         (tables.size() == 1 ? "" : "s") + " of " + nodes + " nodes, " + mb +
         " MB, rel tol " + collapse_detail::fmt_e1(tol) + ": value " +
         collapse_detail::fmt_e1(val) + ", derivative " +
         collapse_detail::fmt_e1(der) + "; " + radial_kernel_name(kernel) +
         " kernel";
}

} // namespace tadah
