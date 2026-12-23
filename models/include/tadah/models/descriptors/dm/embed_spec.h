// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <map>
#include <string>
#include <tadah/core/context.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <vector>

namespace tadah {
namespace models {

enum class EmbedBasis {
  Blip,
  Blip5,
  Gaussian,
  Knot5,
  WendlandC2,
  WendlandC4,
  Poly4,  ///< density only: the functions of Poly4Basis, ending at RADIUS
  Bessel  ///< density only: the functions of BesselBasis, ending at RADIUS
};
enum class EmbedEnvelope { Off, SinInv, Smoothstep2, Smoothstep4 };
enum class EmbedCoordinates { Eta, Widths };

struct EmbedComponent {
  EmbedBasis basis = EmbedBasis::Blip;
  EmbedCoordinates coordinates = EmbedCoordinates::Eta;
  std::vector<double> centres, scales, amplitudes;
  std::vector<int> degrees;
  /** INNER of a Poly4 or Bessel density: the inner radius of its
   *  functions (Å); 0 for a Bessel density without an inner switch. It has
   *  no centres or scales: its AMPLITUDES give the number of functions. */
  double inner = 0;
  /** PENV of a Bessel density: the exponent of its envelope. */
  int exponent = 6;
};

/** True for a density basis of functions of r alone that end at RADIUS
 *  (Poly4, Bessel): no centres or scales, one function per amplitude. */
bool embed_basis_of_radius(EmbedBasis);

struct EmbedSpec {
  std::string id;
  std::vector<std::string> pairs;
  EmbedComponent density, embedding;
  RhoForm form = RhoForm::Signed;
  EmbF0Mode reference = EmbF0Mode::Zero;
  std::string cutoff = "NONE";
  double radius = 0;
  EmbedEnvelope envelope = EmbedEnvelope::Off;
  double envelope_cutoff = 0;
};

std::vector<EmbedSpec> embed_specs(const core::Context &);
core::ConfigBlock embed_block(const EmbedSpec &);
const char *embed_basis_name(EmbedBasis);
EmbedBasis embed_basis_from_name(const std::string &);
double embed_support(EmbedBasis); // infinity for Gaussian; left knots,
                                   // Poly4 and Bessel (end at RADIUS): zero

/** Orders (cutoffs.h) of a function of @p basis, of knot degree
 * @p degree for Knot5 (3 or 5): C^k at its knots and the edges of its
 * support (WendlandC2 2, at its centre; WendlandC4 4), and the order of the
 * zero at the end of its support (WendlandC2 4, WendlandC4 6; Poly4 and
 * Bessel 3 at an inner switch, a zero of order 4 at RADIUS). Blip, Blip5,
 * Gaussian and Knot5: basis_traits() and knot_order(). A MONOTONE density's
 * integrated bump has one order more of each (smoothness::integrated). */
struct EmbedBasisOrders {
  int order;
  int edge_zero;
};
EmbedBasisOrders embed_basis_orders(EmbedBasis, int degree = 5);
/** Order k of C^k of the envelope at its CUTOFF: OFF smoothness::infinite,
 * SinInv 1, Smoothstep2 2, Smoothstep4 4. */
int embed_envelope_order(EmbedEnvelope);
double embed_eta(const EmbedComponent &, std::size_t);

/** The end of the last support of the density of @p s,
 * max_i(c_i + embed_support/eta_i): the largest knot for Knot5, infinity
 * for a Gaussian density, RADIUS for a Poly4 or Bessel density, whose
 * functions end there. Under CUTOFF TYPE NONE it is the radius of the density in a fit. */
double embed_density_end(const EmbedSpec &s);

/** A RADIUS that derive_embed_radii() set: the block's ID, the RADIUS it
 * stated and the end of the last density support it holds now. */
struct EmbedRadiusChange {
  std::string id;
  double stated = 0, derived = 0;
};

/** Under CUTOFF TYPE NONE the radius of a density in a fit is the end of
 * its last support (embed_density_end): each RADIUS of such a DESCRIPTOR
 * block of @p c that differs is set to it, the blocks keep their sources
 * and lines, and the change is returned (none: @p c is unchanged).
 * write_embed_coordinates() derives it for every candidate. A RADIUS
 * below the end is refused by the parse (embed_specs), as before. */
std::vector<EmbedRadiusChange> derive_embed_radii(core::Context &c);

/** Resolve component grids and radii before constructing consumers. New
 * declarations activate the many-body term; an explicit INITMB false is an
 * error. TYPEMB @id references retain declaration order when absent. */
void resolve_embed_blocks(core::Context &);
std::vector<core::Context> embed_contexts(const core::Context &);

/** A continuous parameter in its declared coordinates. A binding owns no
 * references into a candidate: read/write always address the supplied context.
 */
struct EmbedParameterBinding {
  std::string path, owner, units;
  bool positive = false;
  std::vector<double> values;
  double eta_jacobian(const EmbedComponent &, std::size_t) const;
  void write(core::Context &, std::size_t index, double value) const;
};
std::vector<EmbedParameterBinding> embed_bindings(const core::Context &);
EmbedParameterBinding embed_binding(const core::Context &, const std::string &);
/** Write the coordinates @p updates (path -> values) into the blocks of
 * the context and resolve them; under CUTOFF TYPE NONE the RADIUS of each
 * density is then the end of its last support (embed_density_end), as a
 * fit derives it. */
void write_embed_coordinates(
    core::Context &, const std::map<std::string, std::vector<double>> &);

} // namespace models
} // namespace tadah
