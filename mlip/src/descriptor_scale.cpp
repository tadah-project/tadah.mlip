// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/models/descriptor_scale.h>

#include <tadah/core/number_format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <utility>

namespace tadah {
namespace mlip {

namespace {

/* An integer in [0, n), n >= 1, drawn without bias from the raw 64-bit
 * output of @p rng (as the draw of a basis, Basis::draw_below()). */
std::uint64_t draw_below(std::mt19937_64 &rng, std::uint64_t n) {
  const std::uint64_t threshold = (std::uint64_t(0) - n) % n;
  for (;;) {
    const std::uint64_t r = rng();
    if (r >= threshold) return r % n;
  }
}

/* |x - b| or b.x of descriptor @p x and column @p j of @p b. */
double measure_of(models::ScaleMeasure m, const core::aed_type &x,
                  const core::Matrix &b, std::size_t j) {
  double s = 0.0;
  if (m == models::ScaleMeasure::Distance) {
    for (std::size_t k = 0; k < b.rows(); ++k) {
      const double d = x[k] - b(k, j);
      s += d * d;
    }
    return std::sqrt(s);
  }
  for (std::size_t k = 0; k < b.rows(); ++k) s += x[k] * b(k, j);
  return s;
}

/* The value at @p q of the sorted @p v (linear interpolation between its
 * neighbours). */
double quantile(const std::vector<double> &v, double q) {
  const double pos = q * static_cast<double>(v.size() - 1);
  const std::size_t i = static_cast<std::size_t>(pos);
  if (i + 1 >= v.size()) return v.back();
  const double f = pos - static_cast<double>(i);
  return v[i] + f * (v[i + 1] - v[i]);
}

/* @p s with the median and the percentiles of @p values. */
DescriptorScale with_values(DescriptorScale s, std::vector<double> values) {
  s.pairs = values.size();
  if (values.empty()) return s;
  std::sort(values.begin(), values.end());
  s.median = quantile(values, 0.5);
  s.low = quantile(values, 0.05);
  s.high = quantile(values, 0.95);
  return s;
}

std::string sig3(double v) { return core::format_sig(v, 3); }

}  // namespace

DescriptorScale descriptor_scale(models::ScaleMeasure measure,
                                 const std::vector<const core::aed_type *> &x,
                                 const core::Matrix &b, std::size_t first) {
  DescriptorScale s;
  s.measure = measure;
  if (measure == models::ScaleMeasure::None || x.empty() ||
      first >= b.cols())
    return s;
  for (const core::aed_type *xi : x)
    if (xi->size() != b.rows())
      throw std::logic_error(
          "descriptor_scale: a descriptor of " + std::to_string(xi->size()) +
          " components and basis vectors of " + std::to_string(b.rows()));
  const std::size_t nb = b.cols() - first;
  s.all_pairs = x.size() * nb;
  std::vector<double> values;
  if (s.all_pairs <= kDescriptorScalePairs) {
    values.reserve(s.all_pairs);
    for (const core::aed_type *xi : x)
      for (std::size_t j = first; j < b.cols(); ++j)
        values.push_back(measure_of(measure, *xi, b, j));
  } else {
    values.reserve(kDescriptorScalePairs);
    std::mt19937_64 rng(std::mt19937_64::default_seed);
    for (std::size_t p = 0; p < kDescriptorScalePairs; ++p) {
      const std::size_t i = static_cast<std::size_t>(draw_below(rng, x.size()));
      const std::size_t j = first + static_cast<std::size_t>(draw_below(rng, nb));
      values.push_back(measure_of(measure, *x[i], b, j));
    }
  }
  return with_values(s, std::move(values));
}

DescriptorScale descriptor_scale_of_basis(models::ScaleMeasure measure,
                                          const core::Matrix &b,
                                          std::size_t first) {
  DescriptorScale s;
  s.measure = measure;
  s.among_basis = true;
  if (measure == models::ScaleMeasure::None || first + 2 > b.cols()) return s;
  const std::size_t nb = b.cols() - first;
  s.all_pairs = nb * (nb - 1) / 2;
  std::vector<double> values;
  if (s.all_pairs <= kDescriptorScalePairs) {
    values.reserve(s.all_pairs);
    for (std::size_t i = first; i < b.cols(); ++i) {
      const core::aed_type x = b.col(i);
      for (std::size_t j = i + 1; j < b.cols(); ++j)
        values.push_back(measure_of(measure, x, b, j));
    }
  } else {
    values.reserve(kDescriptorScalePairs);
    std::mt19937_64 rng(std::mt19937_64::default_seed);
    for (std::size_t p = 0; p < kDescriptorScalePairs; ++p) {
      const std::size_t i = static_cast<std::size_t>(draw_below(rng, nb));
      std::size_t j = static_cast<std::size_t>(draw_below(rng, nb - 1));
      if (j >= i) ++j;
      values.push_back(measure_of(measure, b.col(first + i), b, first + j));
    }
  }
  return with_values(s, std::move(values));
}

std::string descriptor_scale_line(const DescriptorScale &s,
                                  const std::string &kernel) {
  if (!s.computed()) return "";
  const bool distance = s.measure == models::ScaleMeasure::Distance;
  std::string line = kernel + ": " + (distance ? "|x - b|" : "b.x") +
                     (s.among_basis
                          ? " of two basis vectors x and b"
                          : " of a training descriptor x and a basis vector b");
  line += s.pairs == s.all_pairs
              ? ", over all " + std::to_string(s.pairs) + " pairs"
              : ", over " + std::to_string(s.pairs) + " of " +
                    std::to_string(s.all_pairs) + " pairs (a fixed draw)";
  return line + ": median " + sig3(s.median) + ", 90% of them between " +
         sig3(s.low) + " and " + sig3(s.high);
}

std::string kernel_parameters_text(const models::Function_Base &f,
                                   const core::Context &c) {
  const std::vector<models::MParamSlot> slots = f.mparams();
  if (slots.empty() || !c.has_stored("MPARAMS")) return "";
  std::string text;
  for (std::size_t k = 0; k < slots.size() && k < c.size("MPARAMS"); ++k)
    text += (k ? ", " : "") + slots[k].name + " " +
            core::format_sig(c.get<double>("MPARAMS", k), 6);
  return text;
}

std::string descriptor_scale_note(const DescriptorScale &s,
                                  const std::string &kernel,
                                  const std::string &parameters) {
  if (!s.computed() || parameters.empty()) return "";
  const bool distance = s.measure == models::ScaleMeasure::Distance;
  return "MPARAMS gives " + kernel + " " + parameters +
         ", and the median of " + (distance ? "|x - b|" : "b.x") + " of its " +
         (s.among_basis ? "basis vectors" : "training descriptors and basis "
                                            "vectors") +
         " is " + sig3(s.median) + ".";
}

}  // namespace mlip
}  // namespace tadah
