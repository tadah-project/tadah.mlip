// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_MODELS_DESCRIPTOR_SCALE_H
#define TADAH_MLIP_MODELS_DESCRIPTOR_SCALE_H

// The scale of the descriptors that a kernel with parameters meets in a fit
// of M_KRR (models::Kern_Base::scale_measure()): the distances |x - b|
// (Kern_RBF) or the products b.x (Kern_Polynomial, Kern_Sigmoid) of the
// pairs of a training descriptor x and a basis vector b, as the fit computes
// its kernel of them: standardised with NORM true, and without the intercept
// vectors that the basis starts with (Basis). Implementation 2, whose kernel
// matrix pairs its basis vectors, has the pairs of two of them. Over more
// than kDescriptorScalePairs pairs, a fixed draw of that many: the same
// descriptors and basis give the same pairs on every run and platform.
//
// A fit that prints its progress (M_Tadah_Base::report_progress()) prints
// the line of the scale before its design matrix (descriptor_scale_line()),
// and the warning of a fit that predicts its training data worse than their
// mean (fit_balance_warning()) adds the kernel's parameters and the median
// (descriptor_scale_note()).

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/functions/function_base.h>
#include <tadah/models/functions/kernels/kern_base.h>

#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/** The most pairs a scale is computed over: of more, a fixed draw of this
 *  many. */
constexpr std::size_t kDescriptorScalePairs = 100000;

/** The scale of the descriptors of a fit, in the measure of its kernel. */
struct DescriptorScale {
  /** |x - b| or b.x; ScaleMeasure::None: no scale. */
  models::ScaleMeasure measure = models::ScaleMeasure::None;
  /** Whether the pairs are of two basis vectors (implementation 2), not of
   *  a training descriptor and a basis vector. */
  bool among_basis = false;
  std::size_t pairs = 0;      ///< the pairs it was computed over
  std::size_t all_pairs = 0;  ///< the pairs there are
  /** The median, and the 5th and the 95th percentile (linear interpolation
   *  between the sorted values); NaN without a pair. */
  double median = std::numeric_limits<double>::quiet_NaN();
  double low = std::numeric_limits<double>::quiet_NaN();
  double high = std::numeric_limits<double>::quiet_NaN();

  /** Whether it has a value (a measure and a pair). */
  bool computed() const {
    return measure != models::ScaleMeasure::None && pairs > 0;
  }
};

/** The scale, in @p measure, of the pairs of a training descriptor of @p x
 *  and a basis vector of the columns @p first and after of @p b: every
 *  pair, or, of more than kDescriptorScalePairs, that many drawn with
 *  replacement by a std::mt19937_64 of its default seed. None for
 *  ScaleMeasure::None, an empty @p x or no such column.
 *  @throws std::logic_error for a descriptor of another length than the
 *  columns of @p b. */
DescriptorScale descriptor_scale(models::ScaleMeasure measure,
                                 const std::vector<const core::aed_type *> &x,
                                 const core::Matrix &b, std::size_t first);

/** The scale, in @p measure, of the pairs of two different columns, from
 *  @p first on, of @p b (implementation 2): every pair, or, of more than
 *  kDescriptorScalePairs, that many drawn as descriptor_scale() draws them.
 *  None for ScaleMeasure::None or fewer than two such columns. */
DescriptorScale descriptor_scale_of_basis(models::ScaleMeasure measure,
                                          const core::Matrix &b,
                                          std::size_t first);

/** The line a fit prints before its design matrix, for @p kernel, its label:
 *  "Kern_RBF: |x - b| of a training descriptor x and a basis vector b,
 *  over all 2400 pairs: median 1.41, 90% of them between 0 and 2.83"; over
 *  a draw "over 100000 of 14050000 pairs (a fixed draw)"; of
 *  implementation 2 "of two basis vectors x and b"; Kern_Polynomial and
 *  Kern_Sigmoid "b.x" in place of "|x - b|". The numbers to 3 significant
 *  digits. "" for a scale not computed. */
std::string descriptor_scale_line(const DescriptorScale &s,
                                  const std::string &kernel);

/** The kernel's parameters, as the warning of a fit worse than the mean
 *  gives them: the names of @p f's MPARAMS values (Function_Base::mparams())
 *  with the values of MPARAMS in @p c, to 6 significant digits, "sigma
 *  0.01", "d 2, gamma 0.5, c 1"; "" for a function without parameters or a
 *  context without MPARAMS. */
std::string kernel_parameters_text(const models::Function_Base &f,
                                   const core::Context &c);

/** The sentence that the warning of a fit worse than the mean of its data
 *  adds for a kernel (fit_balance_warning()): "MPARAMS gives Kern_RBF sigma
 *  0.01, and the median of |x - b| of its training descriptors and basis
 *  vectors is 1.41." ("of its basis vectors" for implementation 2, "b.x"
 *  for a product); "" for a scale not computed or without @p parameters
 *  (kernel_parameters_text()). */
std::string descriptor_scale_note(const DescriptorScale &s,
                                  const std::string &kernel,
                                  const std::string &parameters);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_MODELS_DESCRIPTOR_SCALE_H
