// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/nfptarget_optim.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/blueprint_validator.h>
#include <tadah/core/number_format.h>
#include <tadah/core/retired_keys.h>
#include <tadah/core/utils.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/lambda_criterion.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace tadah {
namespace mlip {

namespace {

/* The 0-based position among @p tokens of the ui-th numeric token
 * (core::is_number), tokens.size() when there are fewer: an OPTIM index
 * counts the numeric values of its key. */
std::size_t optim_value_position(const std::vector<std::string>& tokens,
                                 std::size_t ui) {
  std::size_t offset = 0;
  std::size_t count = 0;
  for (const auto& t : tokens) {
    if (core::is_number(t)) count++;
    if (count == ui) return offset;
    offset++;
  }
  return offset;
}

/* How a value fails the low-bound rule @p r, after the value in a
 * message: " is not > 0", " is negative" (a rule >= 0), " is below 3". */
std::string low_bound_failure(const models::OptimLowBoundRule& r) {
  const std::string bound = core::format_roundtrip(r.bound);
  if (r.strict) return " is not > " + bound;
  return r.bound == 0.0 ? std::string(" is negative") : " is below " + bound;
}

/* Whether @p value is finite, by its bits (neither -ffast-math nor a
 * floating-point mode can defeat the test). */
bool value_is_finite(double value) {
  static_assert(sizeof(double) == sizeof(std::uint64_t));
  static_assert(std::numeric_limits<double>::is_iec559);
  std::uint64_t bits;
  std::memcpy(&bits, &value, sizeof(bits));
  return (bits & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
}

}  // namespace

/* Positive-only OPTIM keys: those whose values the registered descriptors
 * declare > 0 (models::declared_low_bound_rule); any other key is
 * sign-free. */
bool optim_key_positive_only(const std::string& key) {
  const auto rule = models::declared_low_bound_rule(key);
  return rule && rule->strict;
}

std::string optim_fitted_key_error(const std::string& key,
                                   const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  const std::string k = core::to_upper(key);
  if (k == "WEIGHTS")
    return "OPTIM WEIGHTS: WEIGHTS holds the coefficients each evaluation "
           "fits, so a searched value would be replaced by the fit; FIXINDEX "
           "and FIXWEIGHT in the training configuration hold coefficients "
           "fixed, and OPTIM FIXWEIGHT (<coefficient>) <low> <high> searches "
           "them";
  if (k == "EMBF0")
    return name.text() + ": EMBF0 (ZERO or FREE) chooses the embedding "
           "reference of a DM_REAM many-body term, a choice and not a number "
           "to " + (name.fit ? "fit" : "search") +
           "; the training configuration sets it";
  return "";
}

std::string optim_structure_key_error(const std::string& key,
                                      const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  static const struct { const char* key; const char* what; } structure[] = {
    {"RHOFORM",  "RHOFORM (SIGNED|NONNEG|MONOTONE) selects the DM_REAM density "
                 "form, a discrete property of the potential (its amplitudes "
                 "were fitted in that form)"},
    {"TYPE2B",   "TYPE2B names the two-body descriptor and its structure "
                 "tokens (basis code, sizes, species)"},
    {"TYPEMB",   "TYPEMB names the many-body descriptor and its structure "
                 "tokens (basis code, sizes, species)"},
    {"RCTYPE2B", "RCTYPE2B names the two-body cutoff function"},
    {"RCTYPEMB", "RCTYPEMB names the many-body cutoff function"},
    {"KDEG2B",   "KDEG2B lists the two-body knot degrees (3|5)"},
    {"KDEGMB",   "KDEGMB lists the density knot degrees (3|5)"},
    {"KDEGEMB",  "KDEGEMB lists the embedding knot degrees (3|5)"},
    {"DIMER",    "DIMER (on/off, the bond length, whether the intramolecular "
                 "distance enters the descriptors) declares the rigid-dimer "
                 "layout of the training data (its bond length is that of "
                 "the data's molecules)"},
    {"FIXINDEX", nullptr},
    {"MODEL",    "MODEL names the model and its basis function or kernel "
                 "(and an integer option)"},
  };
  const std::string k = core::to_upper(key);
  /* FIXINDEX (the entry without a text): the coefficients FIXWEIGHT holds,
   * which OPTIM FIXWEIGHT searches; in a FITMODE block, which takes no
   * FIXINDEX line, the FIX lines of STAGE1 set it and FIT WEIGHTS fits
   * their values. */
  const std::string fixindex =
      "FIXINDEX names the coefficients FIXWEIGHT holds fixed (" +
      std::string(name.fit ? "FIT WEIGHTS" : "OPTIM FIXWEIGHT") +
      " searches their values)";
  for (const auto& e : structure)
    if (k == e.key) {
      if (!e.what && name.block)
        return name.text() + name.refused() +
               "FIXINDEX names the linear parameters that the FIX lines "
               "of STAGE1 hold (FIT WEIGHTS fits their values), structure "
               "data rather than a continuous parameter; the FIX lines of "
               "STAGE1 set it.";
      return name.text() + name.refused() +
             (e.what ? std::string(e.what) : fixindex) +
             ", structure data rather than a continuous parameter; the "
             "training configuration sets it.";
    }
  return "";
}

std::string optim_discrete_index_error(const std::string& key,
                                       std::size_t index,
                                       const OptimLineName& name) {
  /* A FIT line of a FITMODE block names the rank tolerance of stage 1,
   * the second value of OALGO, and never its first. */
  if (name.block) return "";
  if (core::to_upper(key) == "OALGO" && index == 1)
    return name.word() + " OALGO (1)" + name.refused() +
           "the first OALGO value selects the training algorithm (1 GELSD, "
           "2 GELS, 3 SVD, 4 Cholesky), a discrete choice rather than a "
           "continuous parameter; the training configuration sets it. The "
           "second value, the rcond M of options 1 and 3, is continuous: " +
           name.word() + " OALGO (2) <low> <high>.";
  return "";
}

std::string optim_component_key_error(const core::Context& ctx,
                                      const std::string& key,
                                      const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  static const struct { const char* key; bool density; const char* field; }
      legacy[] = {{"CGRIDMB", true, "CENTRES"},   {"SGRIDMB", true, ""},
                  {"AMPGRIDMB", true, "AMPLITUDES"},
                  {"CEMBFUNC", false, "CENTRES"}, {"SEMBFUNC", false, ""},
                  {"RCUTMB", true, "CUTOFF.RADIUS"}};
  const std::string k = core::to_upper(key);
  const auto* row = std::find_if(std::begin(legacy), std::end(legacy),
                                 [&](const auto& r) { return k == r.key; });
  if (row == std::end(legacy) || ctx.has_stored(k)) return "";
  const auto specs = models::embed_specs(ctx);
  if (specs.empty()) return "";
  std::string paths;
  for (const auto& s : specs) {
    const auto& c = row->density ? s.density : s.embedding;
    std::string field = row->field;
    if (field.empty())  // a width: the coordinate the block declares
      field = c.basis == models::EmbedBasis::Knot5
                  ? ""
                  : c.coordinates == models::EmbedCoordinates::Widths ? "WIDTHS"
                                                                      : "ETA";
    const std::string id = core::to_upper(s.id);
    const std::string channel = row->density ? ".DENSITY." : ".EMBEDDING.";
    paths += (paths.empty() ? "" : ", ") +
             (field.empty()
                  ? id + channel + "* (a Knot5 component has no width)"
                  : id + channel + field +
                        (field == "CUTOFF.RADIUS" && s.cutoff == "NONE"
                             ? " (a parameter when the CUTOFF TYPE is not "
                               "NONE)"
                             : ""));
  }
  /* The line names the path: a FIT line of a FITMODE block, and of a
   * file without one, which may have been written for a DM_REAM term. */
  return name.text() + ": the potential has no " + k + " key: its many-body "
         "term is DM_Embed component(s) (DESCRIPTOR blocks), whose " +
         (row->density ? "density" : "embedding") + " parameter is the named "
         "path " + paths + "; " + (name.fit ? "a FIT" : "an OPTIM") +
         " line names the path, " + name.word() + " <path> (indices) <low> "
         "<high>" +
         (name.block ? std::string()
                     : " (a file without a FITMODE block, written for a "
                       "DM_REAM many-body term, names " + k + ")");
}

std::string optim_internal_key_error(const std::string& key,
                                     const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  const std::string k = core::to_upper(key);
  if (core::BlueprintParser::getInternalKeysMapRef().count(k) == 0) return "";
  return name.text() + name.refused() + k +
         " is an internal key, a value tadah computes itself (no "
         "configuration sets it, so no evaluation can take a candidate "
         "value of it).";
}

std::string optim_startup_only_key_error(const std::string& key,
                                         const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  static const char* const once[] = {
      "LSCALE",  "ESHIFT",  "ESHIFT_ATOM",   "ESHIFT_DBATOM",
      "EFILTER", "FFILTER", "ZERO_COM_FORCE"};
  const std::string k = core::to_upper(key);
  for (const char* o : once)
    if (k == o)
      return name.text() + name.refused() + k +
             " prepares the data and is applied once, when the run starts "
             "and reads them, so no evaluation would take a candidate value "
             "of it: its value is the training configuration's.";
  return "";
}

std::optional<OptimFitValueRule> optim_fit_value_rule(
    const std::string& key, std::size_t index) {
  const std::string k = core::to_upper(key);
  if (k == "LAMBDA")
    return OptimFitValueRule{false,
                        "LAMBDA is the ridge penalty, a number >= 0: every "
                        "fit refuses a negative value other than -1, and "
                        "-1, which requests the evidence approximation, is "
                        "no value between bounds"};
  if (k == "ESIGMA")
    return OptimFitValueRule{true,
                        "ESIGMA is the energy error scale, a number > 0 "
                        "(meV/atom, or meV per sqrt(atom) under ENORM "
                        "SQRT), and every fit refuses another"};
  if (k == "WDBFILE")
    return OptimFitValueRule{true,
                        "a fitted WDBFILE value is the priority of a "
                        "dataset in the fit, a number > 0 (WDBFILE 0 in the "
                        "training configuration leaves a dataset out of the "
                        "fit)"};
  if (k == "FSIGMA" || k == "SSIGMA") {
    const bool force = k == "FSIGMA";
    if (index == 1)
      return OptimFitValueRule{
          true, "the absolute part a of " + k + " is the " +
                    (force ? std::string("force") : std::string("stress")) +
                    " error scale of a structure whose " +
                    (force ? "forces are zero, a number > 0 (eV/A)"
                           : "stresses are zero, a number > 0 (GPa)") +
                    ", and every fit refuses another"};
    if (index == 2)
      return OptimFitValueRule{false, "the relative part b of " + k +
                                     " is a number >= 0, and every fit "
                                     "refuses a negative one"};
  }
  return std::nullopt;
}

std::string optim_switch_key_error(const std::string& key,
                                   const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  const std::string k = core::to_upper(key);
  if (k == "ENORM")
    return name.text() + name.refused() + "ENORM (ATOM or SQRT) "
           "chooses how the residual of an energy is normalised, a choice "
           "rather than a continuous parameter; the training configuration "
           "sets it.";
  if (k == "ENERGY")
    return name.text() + name.refused() + "ENERGY (true or "
           "false) says whether the fit has the energies, a switch rather "
           "than a continuous parameter; the training configuration sets it.";
  return "";
}

std::string optim_retired_key_error(const std::string& key,
                                    const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  /* The keys the blueprint marks retired (BlueprintKey::isRetired: the
   * reason, the replacement and the conversion of each are its text); a
   * test holds this list to the blueprint's. */
  static const char* const retired[] = {"EWEIGHT",      "FWEIGHT",
                                        "SWEIGHT",      "WDBFILE_AUTO",
                                        "EWEIGHT_TEMP", "UNCERTAINTY",
                                        "WCOV",         "WNOISE",
                                        "ERROR",        "QUANTITY"};
  const std::string k = core::to_upper(key);
  for (const char* r : retired) {
    if (k != r) continue;
    const auto& info = core::BlueprintParser::getKeysMapRef().at(k);
    if (!info.isRetired())
      throw std::logic_error(name.text() + ": the blueprint does not mark "
                             "the key retired");
    return name.text() + name.refused() + core::retired_key_text(k, info);
  }
  return "";
}


std::string optim_integer_index_error(
    const std::string& key, const std::vector<std::string>& config,
    std::size_t pos, std::size_t index, const OptimLineName& named) {
  const OptimLineName name =
      named.key.empty() ? OptimLineName{false, false, core::to_upper(key)} : named;
  const std::string k = core::to_upper(key);
  const auto& keys = core::BlueprintParser::getKeysMapRef();
  const auto it = keys.find(k);
  if (it == keys.end() || it->second.value_type.empty() || pos >= config.size())
    return "";
  /* The key's tokens as they are match one of its formats, but not with
   * the value at pos replaced by a fraction: no format takes a fraction
   * there. */
  const std::vector<std::string>& formats = it->second.value_type;
  std::vector<std::string> fraction = config;
  fraction[pos] = "0.5";
  if (!core::BlueprintValidator::validateOnce(formats, core::join(config)) ||
      core::BlueprintValidator::validateOnce(formats, core::join(fraction)))
    return "";
  std::string takes;
  for (const std::string& f : formats)
    takes += (takes.empty() ? "" : " or ") + f;
  return name.text() + " (" + core::to_string(index) + ")" +
         name.refused() + "value " + core::to_string(index) +
         " of " + k + " is an integer (" + k + " takes " + takes +
         "), a discrete value rather than a continuous parameter; the "
         "training configuration sets it.";
}


OptimSeed prepare_optim_seed(core::Context& ctx, const std::string& command) {
  OptimSeed seed;
  seed.left_out = models::D_mJoin::expand_grids(ctx);
  /* RHOFORM (the DM_REAM density form) is mandatory and has no default:
   * read it before the OPTIM lines (non-negative AMPGRIDMB boxes) that
   * depend on it. Stored value only. */
  if (models::context_has_ream(ctx))
    seed.rho_form = models::require_rhoform(ctx, command);
  else if (models::embed_specs(ctx).size() == 1)
    seed.rho_form = models::embed_specs(ctx)[0].form;
  return seed;
}

OptimReader::OptimReader(core::Context& ctx, OptimSeed seed)
    : context(ctx), seed_(std::move(seed)) {}

OptimLine OptimReader::read(std::istringstream& iss, std::size_t nline,
                            bool fit, const std::string& written_text,
                            bool block) {
  std::string k;
  if (!(iss >> k)) {
    throw std::runtime_error("Failed to read key from input.");
  }
  /* A FIT line as the configuration writes it: its text after FIT, or that
   * of @p iss when no other is given. */
  std::string written = written_text;
  if (fit && written.empty()) {
    const std::streampos at = iss.tellg();
    written = k + (at == std::streampos(-1)
                       ? std::string()
                       : iss.str().substr(static_cast<std::size_t>(at)));
  }
  /* How the refusals name the line: OPTIM and its key, or FIT and the key
   * or the path as written. */
  OptimLineName nm{fit, block && fit, core::to_upper(k)};
  std::istringstream written_rest(written);
  if (fit) written_rest >> nm.key;
  /* A configuration key, and configuration keys are case-insensitive
   * (core::Context stores them upper-case): the OPTIM key is upper-cased
   * here, so optimap, the labels and every rule and lookup keyed on it
   * (below, startup_validation, the gates, the neighbour-list cutoff) see
   * one spelling whatever the case the line used. */
  k = core::to_upper(k);
  /* A FIT line names WEIGHTS the coefficients FIXINDEX holds fixed, whose
   * values OPTIM FIXWEIGHT searches; the name FIXWEIGHT is retired there. */
  if (fit) {
    if (k == "FIXWEIGHT")
      throw std::runtime_error(
          "FIT FIXWEIGHT: FIXWEIGHT is retired in a FIT line; FIT WEIGHTS "
          "(<coefficient>) <low> <high> fits the coefficients that "
          "FIXINDEX holds fixed");
    if (k == "WEIGHTS") k = "FIXWEIGHT";
  }

  /* WEIGHTS, which each evaluation fits, and EMBF0, a choice; before
   * context.size(k) below, which would materialise the blueprint default
   * EMBF0 ZERO into the run context. */
  if (const std::string e = optim_fitted_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  /* Structure keys, also before context.size(k): RHOFORM has no blueprint
   * default, so size() would log an ERROR and throw a generic message. */
  if (const std::string e = optim_structure_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  /* Internal keys, before context.size(k), which would materialise the
   * blueprint default into the run context. */
  if (const std::string e = optim_internal_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  /* A retired key (the context refuses to read one) and a choice or a
   * switch of the fit, before context.size(k). */
  if (const std::string e = optim_retired_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  if (const std::string e = optim_switch_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  /* A key applied once, when the run starts and reads its data. */
  if (const std::string e = optim_startup_only_key_error(k, nm); !e.empty())
    throw std::runtime_error(e);
  /* A legacy many-body key of a DM_Embed potential, before context.size(k),
   * which refuses an absent key without naming the component path. */
  if (const std::string e = optim_component_key_error(context, k, nm);
      !e.empty())
    throw std::runtime_error(e);

  const bool named=k.find('.')!=std::string::npos;
  /* OPTIM FIXWEIGHT searches the FIXWEIGHT values, the coefficients FIXINDEX
   * names, and neither key has a default: both are in the training
   * configuration, checked before context.size(k), which would log an
   * ERROR line and refuse an absent key without saying what it is for. */
  if (k == "FIXWEIGHT") {
    const bool has_index = context.has_stored("FIXINDEX");
    const bool has_values = context.has_stored("FIXWEIGHT");
    /* A FIT line of a FITMODE block: the FIX lines of STAGE1 give
     * FIXINDEX and FIXWEIGHT. */
    if (nm.block && (!has_index || !has_values))
      throw std::runtime_error(
          nm.text() + ": no FIX line of STAGE1 holds a linear parameter, and "
          "FIT WEIGHTS fits the values of those that the FIX lines hold");
    if (!has_index && !has_values)
      throw std::runtime_error(
          nm.text() + " requires FIXINDEX and FIXWEIGHT in the training "
          "configuration (FIXINDEX names the coefficients the FIXWEIGHT "
          "values hold, and " + nm.text() + (fit ? " fits" : " searches") +
          " those values).");
    if (!has_values)
      throw std::runtime_error(
          nm.text() + " requires FIXWEIGHT in the training configuration "
          "(the FIXWEIGHT values hold the coefficients FIXINDEX names, and " +
          nm.text() + (fit ? " fits" : " searches") + " those values).");
    if (!has_index)
      throw std::runtime_error(
          nm.text() + " requires FIXINDEX in the training configuration "
          "(FIXINDEX names the coefficients the FIXWEIGHT values hold).");
  }
  /* A key of the training configuration, and one the configuration gives
   * (a line or a default), before context.size(k), which logs an ERROR line
   * and refuses either without saying what OPTIM needs. contains() inserts
   * the blueprint default, as size() does. A path of a DM_Embed parameter
   * is checked by embed_binding below. */
  if (!named) {
    const auto& keys = core::BlueprintParser::getKeysMapRef();
    if (keys.find(k) == keys.end()) {
      const std::string closest = core::BlueprintParser::findClosestKey(k, keys);
      throw std::runtime_error(
          nm.text() + ": " + k + " is not a key of the training "
          "configuration" +
          (closest.empty() ? std::string() : " (closest key: " + closest + ")"));
    }
    if (!context.contains(k))
      throw std::runtime_error(
          nm.text() + ": the training configuration has no " + k +
          " line, and " + nm.text() + (fit ? " fits" : " searches") +
          " the values the training configuration gives");
  }

  std::optional<models::EmbedParameterBinding> binding;
  if(named) binding=models::embed_binding(context,k);
  size_t s = named?binding->values.size():context.size(k);
  OptimLine out;
  out.key = k;
  out.named = named;
  out.line = nline;
  out.config.resize(s);   // the key's tokens are read into it below
  /* The line that selects each token of the key (0: none), across the
   * lines of the file. */
  std::vector<std::size_t>& selected = selected_[k];
  if (selected.size() < s) selected.resize(s, 0);

  /* The (indices) and the tokens after them; at least one token (AUTO, or
   * <low> <high>), and an index list of indices from 1. */
  /* A FIT line: its syntax read as written, then the words the parser
   * reads, whose indices may be shifted (STAGE1.SOLVER.RANK_TOL (1) is
   * OALGO (2)): a refusal names an index as written. */
  const OptimSelector written_selector =
      fit ? read_optim_selector(written_rest, k, nm) : OptimSelector{};
  const OptimSelector selector = read_optim_selector(iss, k, nm);
  const long shift =
      fit ? optim_index_shift(selector.indices, written_selector.indices) : 0;
  /* The index @p i of the parser's words as the line writes it. */
  const auto as_written = [&](std::size_t i) {
    return core::to_string(static_cast<long>(i) - shift);
  };
  std::vector<size_t> user_indices = selector.indices;   // FIXWEIGHT: mapped to slots below
  for (const size_t ui : user_indices)
    if (const std::string e = optim_discrete_index_error(k, ui, nm); !e.empty())
      throw std::runtime_error(e);

  /* Two forms after the (indices) group (read_optim_box, nfptarget_syntax.h):
   *   <low> <high> [LIN | LOG | ASINH <c>]                  explicit box
   *   AUTO [RATIO <f> | FRAC <p>] [FLOOR <a>] [GROUP_FLOOR <r>] [LIN | LOG | ASINH <c>]
   *                                                        seed-relative box
   * AUTO derives the box from the CONFIG seed of each selected index:
   *   geometric  [x0/f, x0*f] (mirrored for x0 < 0)   default for positive-only keys (RATIO 2)
   *   linear     x0 +/- max(p*|x0|, a, r*max|x0| over this OPTIM line)   otherwise (FRAC 0.5)
   *   FRAC 0 + FLOOR a  -> every index gets the same absolute half-width a (grid centres)
   * The distance cutoffs (kOptimAutoExcludedKeys: RCUT2B, RCUTMB) are
   * excluded: the neighbour list is sized from explicit high bounds. */

  /* The low-bound rule of the box (models::optim_box_low_bound_rule(k,
   * context)): an explicit box below it is refused, an AUTO box that
   * reaches below it is clamped at OptimLowBoundRule::clamp_low. RHOFORM
   * NONNEG / MONOTONE (rho >= 0 by construction): the AMPGRIDMB boxes are
   * non-negative (models::optim_key_lower_bound: AUTO lo = max(0, x0 -
   * d)), the WATOM boxes positive and the SGRIDMB boxes positive under
   * MONOTONE and, for the Gaussian basis, under NONNEG. Every form: a
   * radial bump width box (SGRID2B of D2_Blip/D2_Blip5, SGRIDMB of a
   * Blip/Blip5 density) is positive. Else the lower limit that the
   * descriptor reading the key declares: > 0 for the widths and RCUTENV,
   * >= 0 for the cutoffs and the centres. */
  const bool named_amp=named && k.size()>=11 && k.compare(k.size()-11,11,".AMPLITUDES")==0;
  const bool nonneg_amp = named ? named_amp && binding->positive :
      models::optim_key_lower_bound(k, seed_.rho_form) == models::OptimLowerBound::NonNegative;
  auto low_rule = named ? std::optional<models::OptimLowBoundRule>{} : models::optim_box_low_bound_rule(k, context);
  if(named && binding->positive)
    low_rule=models::OptimLowBoundRule{!named_amp,named_amp?"nonnegative amplitudes":"a positive scale or radius",k};
  /* What makes the amplitudes of a non-negative amplitude line >= 0: the
   * RHOFORM line of a DM_REAM density, or the FORM of the DENSITY block of
   * the DM_Embed component a path names (each component has its own). */
  auto form_label = [&]() -> std::string {
    if (named) {
      for (const auto& es : models::embed_specs(context))
        if (core::to_upper(es.id) == core::to_upper(binding->owner))
          return std::string("FORM ") + models::rhoform_name(es.form) +
                 " of the DENSITY of DESCRIPTOR " + es.id;
    } else if (seed_.rho_form) {
      return std::string("RHOFORM ") + models::rhoform_name(*seed_.rho_form);
    }
    throw std::logic_error(nm.text() + ": a non-negative amplitude line "
                           "without a density form");
  };

  /* The box as the line writes it: its syntax, which needs no training
   * configuration (the AUTO options, the tag, the explicit bounds). */
  const OptimBoxSyntax box =
      read_optim_box(fit ? written_selector.tokens : selector.tokens, k, nm);
  const bool auto_box = box.auto_box;
  const double low = box.low, high = box.high;
  const std::string& low_tok = box.low_tok;   // the explicit bounds as written
  const std::string& high_tok = box.high_tok;
  const std::string& tag_c_tok = box.c_tok;   // the c of ASINH <c>, as written
  struct AutoRule { bool geometric = false; double factor = 0.0; double floor = 0.0; double group_floor = 0.0; } rule;
  rule.geometric = box.geometric;
  rule.factor = box.factor;
  rule.floor = box.floor;
  rule.group_floor = box.group_floor;
  const std::string& factor_tok = box.factor_tok;   // the RATIO or FRAC value as written
  const std::string& group_floor_tok = box.group_floor_tok;
  const bool floor_set = box.floor_set;   // FLOOR or GROUP_FLOOR given
  const bool mode_set = box.mode_set;     // RATIO or FRAC given
  out.shape = box.shape;
  out.c = box.c;
  out.tagged = box.tagged;
  out.auto_box = auto_box;
  if (auto_box) {
    if (std::find(kOptimAutoExcludedKeys.begin(), kOptimAutoExcludedKeys.end(),
                  k) != kOptimAutoExcludedKeys.end())
      throw std::runtime_error(nm.text() + ": a cutoff key takes explicit "
                               "bounds, " + nm.text() + " (indices) <low> <high>, "
                               "and no AUTO bounds: the neighbour list is sized "
                               "from the explicit high bound");
    if (!mode_set) {
      rule.geometric = named ? binding->positive && !named_amp : optim_key_positive_only(k);
      rule.factor    = rule.geometric ? 2.0 : 0.5;
    }
    /* FLOOR and GROUP_FLOOR bound the half-width of the linear rule; the
     * geometric box [x0/f, x0*f] has none, so they would be ignored. A
     * value the fit takes only > 0 (ESIGMA, FSIGMA (1), SSIGMA (1),
     * WDBFILE: optim_fit_value_rule) has a geometric box by default, the
     * relative part FSIGMA (2) or SSIGMA (2) a linear one: the default is
     * that of each index of the line. */
    std::string geometric_default;  // the key (and index) of such a box
    const std::string key_named = fit ? nm.key : k;
    if (mode_set) {
      if (rule.geometric) geometric_default = key_named;
    } else if (rule.geometric) {
      geometric_default = key_named;
    } else if (!named) {
      for (const std::size_t ui : user_indices) {
        const auto v = optim_fit_value_rule(k, ui);
        if (!v || !v->strict) continue;
        geometric_default =
            (k == "FSIGMA" || k == "SSIGMA")
                ? key_named + " (" + as_written(ui) + ")"
                : key_named;
        break;
      }
    }
    if (!geometric_default.empty() && floor_set)
      throw std::runtime_error(
          nm.word() + " " + geometric_default + ": FLOOR and GROUP_FLOOR set the smallest "
          "half-width of AUTO FRAC bounds; " +
          (mode_set ? "AUTO RATIO " + factor_tok + " makes the geometric "
                      "bounds [seed/" + factor_tok + ", seed*" + factor_tok +
                      "], which they do not change, so they are given with "
                      "FRAC <p> only"
                    : "the AUTO bounds of " + geometric_default + " are geometric by default "
                      "(RATIO 2), which they do not change, so they are "
                      "given with FRAC <p> only"));
    /* Non-negative amplitudes may be exactly 0, so a linear rule without a
     * floor gets the group floor 1e-3 max|x0| of the line and the box
     * [0, d] for a zero seed. */
    if (nonneg_amp && !rule.geometric && !floor_set) rule.group_floor = 1e-3;
  }

  /* The indices as the line wrote them (for FIXWEIGHT, model weights). */
  const std::vector<size_t> typed_indices = user_indices;
  if (k == "FIXWEIGHT") {
    /* OPTIM FIXWEIGHT indices name coefficients (those FIXINDEX lists),
     * not positions in the FIXWEIGHT value list. Map each user index to
     * its FIXWEIGHT slot through FIXINDEX; declaration order defines the
     * pairing. With FIXINDEX 1-K the coefficient index is the slot. (The
     * training
     * configuration has FIXINDEX and FIXWEIGHT: checked above.) */
    /* core::parse_fixindex, as the trainers read FIXINDEX; the weight
     * count is not known here (startup validation checks the bounds). */
    std::vector<std::string> fi_str(context.size("FIXINDEX"));
    context.get("FIXINDEX", fi_str);
    const std::vector<size_t> fixidx =
        core::parse_fixindex(context, std::nullopt);
    for (auto& ui : user_indices) {
      auto it = std::find(fixidx.begin(), fixidx.end(), ui);
      if (it == fixidx.end()) {
        if (nm.block)
          throw std::runtime_error(
              nm.text() + " (" + as_written(ui) + "): no FIX line of "
              "STAGE1 holds linear parameter " + as_written(ui) +
              " (they hold " + core::join(fi_str) + "); the indices of FIT "
              "WEIGHTS name linear parameters that a FIX line holds");
        throw std::runtime_error(
          nm.text() + " (" + as_written(ui) + "): coefficient " +
          as_written(ui) + " is not in FIXINDEX (" + core::join(fi_str) +
          "); the indices of " + nm.text() + " name coefficients, those "
          "FIXINDEX lists, not positions among the FIXWEIGHT values");
      }
      ui = static_cast<size_t>(it - fixidx.begin()) + 1;  // 1-based slot
    }
  }

  if(named) {
    out.config.clear();
    for(double v:binding->values) out.config.push_back(core::format_roundtrip(v));
  } else context.get<std::vector<std::string>>(k, out.config);

  /* LAMBDA -1 requests the evidence approximation, which finds the penalty
   * in each fit: a searched LAMBDA would replace it, and the starting
   * point -1 is no value of a box. */
  if (k == "LAMBDA" && !out.config.empty() &&
      core::is_number(out.config[0]) &&
      core::to_double(out.config[0]) == -1.0) {
    /* A FIT line: the line FIT LAMBDA of stage 1 runs the evidence
     * approximation, or the cross-validation of LAMBDA_CRITERION, which
     * the fit holds as LAMBDA -1. */
    if (nm.block)
      throw std::runtime_error(
          nm.text() + ": stage 1 fits its LAMBDA " +
          models::lambda_method_text(models::lambda_criterion(context)) +
          ", the line FIT LAMBDA, which finds the penalty in each fit, and " + nm.text() + " would replace it with the values "
          "between its bounds. A LAMBDA line of 0 or more in the OBJECTIVE "
          "block of STAGE1, in place of FIT LAMBDA, is the starting point "
          "of a fit of LAMBDA.");
    throw std::runtime_error(
        nm.text() + ": the training configuration has LAMBDA -1, which "
        "requests the evidence approximation: each fit then finds the "
        "penalty itself, and " + nm.text() + " would replace it with the values "
        "between its bounds. LAMBDA >= 0 in the training configuration is the "
        "starting point of a fit of LAMBDA; without " + nm.text() + " the "
        "evidence approximation finds it in every evaluation.");
  }

  /* The checks a box [lo_b, hi_b] of the index @p ui (a FIXWEIGHT slot)
   * meets below, past its AUTO derivation: what the fit takes of the value
   * (optim_fit_value_rule), the rank threshold of OALGO and the low-bound
   * rule of the key. A hint of a message names a box only when the line's
   * own checks take it. */
  /* The low-bound rule of the index @p ui: on a D2_mJoin line, that of the
   * descriptor whose entry it is (a D2_BP's width has none). */
  auto entry_low_rule = [&](std::size_t ui) {
    if (!named && low_rule)
      return models::optim_box_low_bound_rule(k, context, ui - 1);
    return low_rule;
  };
  auto box_passes = [&](double lo_b, double hi_b, std::size_t ui) {
    const std::optional<OptimFitValueRule> vr =
        named ? std::nullopt : optim_fit_value_rule(k, ui);
    if (vr && vr->strict && !(lo_b > 0.0)) return false;
    if (vr && !vr->strict && lo_b < 0.0) return false;
    if (!named && k == "OALGO" && ui == 2 && !(lo_b > 0.0 && hi_b < 1.0))
      return false;
    if (const auto r = entry_low_rule(ui); r && !r->admits(lo_b))
      return false;
    return true;
  };
  /* An AUTO FRAC box of the value: clamped at 0 for a non-negative
   * amplitude and for a value the fit takes >= 0 other than LAMBDA. */
  auto frac_clamped = [&](const std::optional<OptimFitValueRule>& vr) {
    return nonneg_amp || (vr && !vr->strict && k != "LAMBDA");
  };
  /* Whether an AUTO FRAC box with a FLOOR above 0 around the seed x0 of
   * the index passes the line's checks. */
  auto floor_box_passes = [&](double x0, std::size_t ui,
                              const std::optional<OptimFitValueRule>& vr) {
    const double a = 0.5;  // a FLOOR above 0
    double lo_b = x0 - a;
    if (frac_clamped(vr) && lo_b < 0.0) lo_b = 0.0;
    if (const auto r = entry_low_rule(ui); r && !r->admits(lo_b))
      lo_b = r->clamp_low(x0);
    return box_passes(lo_b, x0 + a, ui);
  };
  /* The explicit bounds that give the value of index @p ui (written
   * @p typed) a box the line's checks take: from 0 when a box from 0
   * passes, above 0 otherwise. */
  auto explicit_hint = [&](std::size_t ui, std::size_t typed) {
    const std::string line = nm.text() + " (" + as_written(typed) + ")";
    if (box_passes(0.0, 0.5, ui))
      return "; the explicit bounds `" + line + " 0 <high>` give it bounds";
    return "; the explicit bounds `" + line + " <low> <high>` with <low> > 0 "
           "give it bounds";
  };

  /* An explicit box tagged LOG reaches 0 or below, or one that ASINH <c>
   * maps to an empty or infinite range: refused at the line (SearchSpace
   * keeps both checks as its own invariants). */
  if (!auto_box) {
    if (box.shape == OptimShape::Log && !(low > 0.0)) {
      bool every_index_takes_it = true;
      for (const size_t ui : user_indices)
        every_index_takes_it = every_index_takes_it && box_passes(low, high, ui);
      throw std::runtime_error(
          nm.text() + ": the line is tagged LOG, and <low> " + low_tok +
          " is not > 0, and the bounds of a line tagged LOG lie above 0" +
          (every_index_takes_it
               ? std::string("; a line without a tag, or tagged LIN or "
                             "ASINH <c>, takes these bounds")
               : std::string()));
    }
    if (box.shape == OptimShape::Asinh) {
      const double tlo = std::asinh(low / box.c), thi = std::asinh(high / box.c);
      if (!value_is_finite(tlo) || !value_is_finite(thi) ||
          !(thi > tlo))
        throw std::runtime_error(
            nm.text() + ": under ASINH " + tag_c_tok + " the bounds [" +
            low_tok + ", " + high_tok + "] maps to [" +
            core::format_roundtrip(tlo) + ", " + core::format_roundtrip(thi) +
            "], which has no finite width; a c of the size of the values "
            "between the bounds gives one");
    }
  }

  /* AUTO: the group floor is r * max|x0| over the indices of THIS line. */
  double group_max = 0.0;
  if (auto_box) {
    for (const auto& ui : user_indices) {
      const size_t i = optim_value_position(out.config, ui);
      if (i < s && core::is_number(out.config[i]))
        group_max = std::max(group_max, std::fabs(core::to_double(out.config[i])));
    }
  }
  /* A geometric box cannot reach 0: non-negative amplitudes take RATIO only
   * when every seed of the line is > 0. */
  if (auto_box && nonneg_amp && rule.geometric) {
    for (std::size_t j = 0; j < user_indices.size(); ++j) {
      const size_t i = optim_value_position(out.config, user_indices[j]);
      if (i >= s || !core::is_number(out.config[i])) continue;  // reported below
      if (core::to_double(out.config[i]) > 0.0) continue;
      throw std::runtime_error(
          nm.text() + " (" + as_written(typed_indices[j]) +
          "): AUTO RATIO under " + form_label() + " needs every seed on the "
          "line > 0 (got " + out.config[i] + "); FRAC, the default, gives "
          "bounds clamped at 0");
    }
  }

  /* The numeric values of the key, those its indices count. */
  std::size_t numeric_values = 0;
  for (const auto& t : out.config)
    if (core::is_number(t)) ++numeric_values;

  for (std::size_t j = 0; j < user_indices.size(); ++j) {
    const size_t ui = user_indices[j];
    {
      const size_t i = optim_value_position(out.config, ui);
      if (const std::string e =
              optim_integer_index_error(
                  k, out.config, i,
                  static_cast<std::size_t>(
                      static_cast<long>(typed_indices[j]) - shift),
                  nm);
          !e.empty())
        throw std::runtime_error(e);
    }
    /* A refusal of this entry says why; the catch below names the entry
     * once, "OPTIM <KEY> (<i>): <why>". */
    try {
      size_t i = optim_value_position(out.config, ui);
      if (i>=s) {
        /* Values of a potential its descriptors do not read were left out
         * (D_mJoin::expand_grids): the indices address the values kept. */
        std::string why;
        bool left_out = false;
        for (const auto& lo : seed_.left_out) {
          if (lo.key != k) continue;
          left_out = true;
          std::vector<std::string> out, rest = lo.kept;
          for (const auto& v : lo.given) {
            const auto it = std::find(rest.begin(), rest.end(), v);
            if (it != rest.end()) rest.erase(it);
            else out.push_back(v);
          }
          why = " (of the potential's " + k + " " + core::join(lo.given) +
                ", the descriptors do not read " + core::join(out) +
                (out.size() == 1 ? ", which was" : ", which were") +
                " left out, and " + nm.word() + " indices address the values kept, " +
                core::join(lo.kept);
          if (ui >= 1 && ui <= lo.given.size()) {
            const std::string& v = lo.given[ui - 1];
            const auto it = std::find(lo.kept.begin(), lo.kept.end(), v);
            if (it != lo.kept.end())
              why += "; the potential's value at index " + core::to_string(ui) +
                     ", " + v + ", is index " +
                     core::to_string(static_cast<std::size_t>(
                         it - lo.kept.begin()) + 1);
          }
          why += ")";
        }
        /* FSIGMA and SSIGMA of one value: the relative part b is index 2,
         * which the configuration holds once it gives both values. */
        if (why.empty() && (k == "FSIGMA" || k == "SSIGMA") && ui == 2 &&
            s == 1)
          why = " (its absolute part a; its relative part b, index 2, is "
                "fitted when the training configuration gives both, " + k +
                " <a> <b>)";
        const std::string has =
            numeric_values == 1
                ? "1 value"
                : core::to_string(numeric_values) + " values";
        const std::string range =
            numeric_values == 1
                ? "the index of " + nm.text() + " is 1"
                : "the indices of " + nm.text() + " run from 1 to " +
                      core::to_string(numeric_values);
        /* A FIXWEIGHT slot is an entry of FIXINDEX, which
         * core::parse_fixindex pairs with the FIXWEIGHT values one to
         * one. */
        if (k == "FIXWEIGHT")
          throw std::logic_error(
              "OPTIM FIXWEIGHT: coefficient " +
              as_written(typed_indices[j]) + " is entry " +
              core::to_string(ui) + " of FIXINDEX, past the FIXWEIGHT "
              "values");
        /* A FIT line of a setting of stage 1 whose index the parser's
         * words shift: the rank tolerance of an algorithm without one,
         * the priority of an entry its DATA block does not hold. */
        if (nm.block && k == "OALGO" && numeric_values >= 2)
          throw std::runtime_error("RANK_TOL has 1 value, so the index of " +
                                   nm.text() + " is 1");
        if (nm.block && k == "OALGO")
          throw std::runtime_error(
              "the algorithm of STAGE1 takes no RANK_TOL (TADAH:SVD and "
              "TADAH:SVD_EVIDENCE take it)");
        if (nm.block && shift != 0)
          throw std::runtime_error(nm.key + " has no value " +
                                   as_written(typed_indices[j]));
        if (numeric_values == 0)
          throw std::runtime_error(
              k + " has no numeric value in the training configuration, so "
              "no index of " + nm.text() + " selects one");
        throw std::runtime_error(
            (fit ? nm.key : k) + " has " + has +
            (left_out ? " that the descriptors read"
                      : " in the training configuration") +
            ", so " + range + why);
      }
      /* One OPTIM line per index: a second box for an index would replace
       * the first without a word. Lines of one key that select other
       * indices add to it (in any case, the key being upper-cased). */
      if (selected[i] != 0)
        throw std::runtime_error(
            "the " + named_[selected[i]] + " line on line " +
            core::to_string(selected[i]) + " selects this index as well; "
            "one " + nm.word() + " line selects each index (" + nm.word() +
            " keys match in any case)");
      double lo_i = low, hi_i = high;
      OptimBoxOrigin origin = OptimBoxOrigin::Explicit;
      /* What the fit takes of this value (> 0, >= 0), whose box keeps to
       * it: the AUTO box of a value > 0 is geometric unless RATIO or FRAC
       * says otherwise, that of a value >= 0 linear and clamped at 0. */
      const std::optional<OptimFitValueRule> value_rule =
          named ? std::nullopt : optim_fit_value_rule(k, ui);
      const bool geometric =
          mode_set ? rule.geometric
                   : rule.geometric || (value_rule && value_rule->strict);
      const double factor =
          mode_set ? rule.factor : (geometric ? 2.0 : 0.5);
      const std::string factor_text =
          mode_set ? factor_tok : core::format_roundtrip(factor);
      const std::size_t typed = typed_indices[j];
      if (auto_box) {
        /* A number: ui_offset gives the position of the ui-th number of
         * the key (ui >= 1, index 0 refused by the selector). */
        const double x0 = core::to_double(out.config[i]);
        const std::string& seed = out.config[i];
        if (nonneg_amp && x0 < 0.0)
          throw std::runtime_error("the seed " + seed + " is negative, but " +
                                   form_label() + " requires every AMPGRIDMB "
                                   "amplitude >= 0");
        /* A value every fit takes >= 0 (optim_fit_value_rule) is the seed
         * of its box: a negative one is refused as such, before a FRAC box
         * clamped at 0 would be reversed ([0, x0 + d] with x0 + d < 0) or
         * leave the seed out ([0, x0 + d] with x0 + d > 0). */
        if (value_rule && !value_rule->strict && x0 < 0.0)
          throw std::runtime_error("the seed " + seed + " is negative, but " +
                                   value_rule->why);
        /* A seed the low-bound rule of the entry does not take: no AUTO box
         * around it keeps to the rule. */
        if (const auto r = entry_low_rule(ui); r && !r->admits(x0))
          throw std::runtime_error(
              "the seed " + seed + low_bound_failure(*r) + ", but " + r->by +
              " requires " + r->requirement);
        if (geometric) {
          if (!(x0 != 0.0)) {
            /* The key, with the index for FSIGMA and SSIGMA, whose two
             * values have different defaults. */
            const std::string key_named = fit ? nm.key : k;
            const std::string subject =
                (k == "FSIGMA" || k == "SSIGMA")
                    ? key_named + " (" + as_written(typed) + ")"
                    : key_named;
            const std::string head =
                mode_set
                    ? "AUTO RATIO " + factor_text + " gives the bounds [seed/" +
                          factor_text + ", seed*" + factor_text +
                          "], which needs a seed other than 0, and the seed "
                          "is 0"
                    : "AUTO without RATIO or FRAC gives " + subject +
                          " the bounds [seed/2, seed*2] (RATIO 2), which needs a "
                          "seed other than 0, and the seed is 0";
            throw std::runtime_error(
                head + (floor_box_passes(x0, ui, value_rule)
                            ? std::string("; AUTO FRAC <p> FLOOR <a> gives "
                                          "bounds of half-width a or more "
                                          "around it")
                            : explicit_hint(ui, typed)));
          }
          const double a = x0 / factor, b = x0 * factor;
          lo_i = std::min(a, b); hi_i = std::max(a, b);
          origin = OptimBoxOrigin::AutoGeometric;
          if (!(hi_i > lo_i))
            throw std::runtime_error(
                "the AUTO bounds [" + core::format_roundtrip(lo_i) + ", " +
                core::format_roundtrip(hi_i) + "] around the seed " + seed +
                " have zero width in double precision; a larger RATIO gives "
                "them a width");
        } else {
          const double d = std::max({factor * std::fabs(x0), rule.floor,
                                     rule.group_floor * group_max});
          /* d is 0 only when every seed of the line is 0: the group floor
           * 1e-3 is relative to the largest of them. */
          if (!(d > 0.0) && nonneg_amp && !floor_set)
            throw std::runtime_error(
                "every seed on this line is 0, so the AUTO bounds have zero "
                "width (FRAC and the GROUP_FLOOR 1e-3 that " + form_label() +
                " implies for " + k + " are relative to the seeds); AUTO "
                "FLOOR <a> with a > 0 gives the bounds [0, a], and the explicit "
                "bounds `" + nm.text() + " (" + as_written(typed) +
                ") 0 <high>` the bounds [0, <high>]");
          if (!(d > 0.0)) {
            std::string head;
            std::string hint;
            if (group_max > 0.0) {
              head = "AUTO FRAC gives bounds of zero width (the seed " + seed +
                     " times FRAC " + factor_text + " is 0)";
              hint = "; FLOOR <a> or GROUP_FLOOR <r> above 0 gives it a "
                     "smallest half-width";
            } else {
              head = "every seed on this line is 0, so AUTO FRAC gives "
                     "bounds of zero width";
              if (rule.group_floor > 0.0)
                head += ", and GROUP_FLOOR " + group_floor_tok + ", a "
                        "fraction of the largest seed on the line, adds "
                        "nothing";
              hint = "; FLOOR <a> above 0 gives it the half-width a";
            }
            if (!floor_box_passes(x0, ui, value_rule))
              hint = explicit_hint(ui, typed);
            throw std::runtime_error(head + hint);
          }
          lo_i = x0 - d; hi_i = x0 + d;
          origin = OptimBoxOrigin::AutoLinear;
          /* non-negative amplitudes: lo = max(0, x0 - d), before the LOG
           * check below (a LOG box cannot start at 0) */
          if (frac_clamped(value_rule)) {
            if (lo_i < 0.0) lo_i = 0.0;
            origin = OptimBoxOrigin::AutoLinearNonneg;
          }
          /* The low-bound rule of the entry: a box that reaches below it
           * is clamped at it (half-way to the seed for a value that must be
           * > 0, as the box of a width is clamped), before the
           * LOG check below. */
          if (const auto r = entry_low_rule(ui); r && !r->admits(lo_i)) {
            lo_i = r->clamp_low(x0);
            origin = r->strict ? OptimBoxOrigin::AutoLinearPositive
                               : OptimBoxOrigin::AutoLinearNonneg;
          }
          /* A half-width below the spacing of the doubles at the seed
           * rounds the box to the seed (the seed of a clamped box is >= 0:
           * a negative one is refused above). */
          if (!(hi_i > lo_i))
            throw std::runtime_error(
                "the AUTO bounds around the seed " + seed + " have zero width in "
                "double precision (half-width " + core::format_roundtrip(d) +
                "); a larger FRAC or FLOOR gives them a width");
        }
        /* A box past the largest double (x0*f, x0 + d). */
        if (!value_is_finite(lo_i) || !value_is_finite(hi_i))
          throw std::runtime_error(
              "the AUTO bounds [" + core::format_roundtrip(lo_i) + ", " +
              core::format_roundtrip(hi_i) + "] around the seed " + seed +
              " are not finite; a smaller RATIO or FRAC gives finite bounds");
        if (box.shape == OptimShape::Log && lo_i <= 0.0)
          throw std::runtime_error(
              "the line is tagged LOG, and the AUTO bounds [" +
              core::format_roundtrip(lo_i) + ", " +
              core::format_roundtrip(hi_i) + "] reach 0 or below, and the "
              "bounds of a line tagged LOG lie above 0" +
              (x0 > 0.0 ? std::string("; AUTO RATIO <f> gives bounds above 0 "
                                      "around this seed")
                        : std::string()) +
              (box_passes(lo_i, hi_i, ui)
                   ? std::string("; a line without a tag, or tagged LIN or "
                                 "ASINH <c>, takes these bounds")
                   : std::string()));
      }
      /* A value of the fit a fit refuses at or below 0, or below 0
       * (optim_fit_value_rule): every such candidate would be refused by
       * its evaluation. */
      if (value_rule && value_rule->strict && !(lo_i > 0.0))
        throw std::runtime_error("the low bound " +
                                 core::format_roundtrip(lo_i) +
                                 " is not > 0, but " + value_rule->why +
                                 ", so its low bound is > 0");
      if (value_rule && !value_rule->strict && lo_i < 0.0)
        throw std::runtime_error("the low bound " +
                                 core::format_roundtrip(lo_i) +
                                 " is negative, but " + value_rule->why +
                                 ", so its low bound is >= 0");
      /* OALGO's second value, the rank threshold M of OALGO 1 and 3: only
       * 0 < M < 1 sets a threshold (below 0 OALGO 1 takes the machine
       * precision, at 0 or below OALGO 3 leaves out only a singular value
       * of 0, whatever M), and a fit refuses 1 or more. */
      if (!named && k == "OALGO" && ui == 2 && !(lo_i > 0.0 && hi_i < 1.0)) {
        /* A FIT line of a FITMODE block: RANK_TOL of a SOLVER block of
         * stage 1. */
        if (nm.block)
          throw std::runtime_error(
              "the bounds [" + core::format_roundtrip(lo_i) + ", " +
              core::format_roundtrip(hi_i) + "] are not inside (0, 1), but "
              "RANK_TOL is the rank threshold of TADAH:SVD and "
              "TADAH:SVD_EVIDENCE, which only a value between 0 and 1 sets: "
              "TADAH:SVD takes a RANK_TOL below 0 as the machine precision, "
              "TADAH:SVD_EVIDENCE leaves out only a singular value of 0 at a "
              "RANK_TOL of 0 or below, and a fit refuses a RANK_TOL of 1 or "
              "more, so the bounds of a fitted RANK_TOL are inside (0, 1)");
        throw std::runtime_error(
            "the bounds [" + core::format_roundtrip(lo_i) + ", " +
            core::format_roundtrip(hi_i) +
            "] are not inside (0, 1), but the second value of OALGO is the "
            "rank threshold M of OALGO 1 and 3, which only a value 0 < M < "
            "1 sets: every M below 0 is the machine precision under OALGO "
            "1, every M of 0 or below leaves out only a singular value of 0 "
            "under OALGO 3, and a fit refuses an M of 1 or more, so the "
            "bounds of a fitted M are inside (0, 1)");
      }
      /* The low-bound rule of this entry (entry_low_rule: on a D2_mJoin
       * line, that of the descriptor whose entry it is): an explicit low
       * bound as written is refused below it; an AUTO box was clamped at
       * it above. */
      if (const auto entry_rule = entry_low_rule(ui);
          entry_rule && !entry_rule->admits(lo_i)) {
        if (auto_box)
          throw std::logic_error(
              nm.text() + ": the AUTO bounds [" + core::format_roundtrip(lo_i) +
              ", " + core::format_roundtrip(hi_i) + "] are below the rule of "
              "its key after its clamp");
        const std::string bound = core::format_roundtrip(entry_rule->bound);
        /* The AUTO FRAC box of the key, clamped at the rule (the distance
         * cutoffs take no AUTO box). */
        std::string clamp;
        if (std::find(kOptimAutoExcludedKeys.begin(),
                      kOptimAutoExcludedKeys.end(),
                      k) == kOptimAutoExcludedKeys.end())
          /* a > rule has the bound 0 (OptimLowBoundRule::bound), and
           * clamp_low halves the seed */
          clamp = entry_rule->strict
                      ? std::string(" (AUTO FRAC bounds are clamped at half "
                                    "the seed)")
                      : " (its AUTO FRAC bounds, the default, are clamped at " +
                            bound + ")";
        throw std::runtime_error(
            "the low bound " + low_tok + low_bound_failure(*entry_rule) +
            ", but " + entry_rule->by + " requires " +
            entry_rule->requirement + ", so its low bound is " +
            (entry_rule->strict ? "> " : ">= ") + bound + clamp);
      }
      selected[i] = nline;
      named_[nline] = fit ? nm.text() : "OPTIM " + k;
      out.boxes.push_back({typed, i, lo_i, hi_i, origin});
    } catch (const std::exception& e) {
      throw std::runtime_error(nm.text() + " (" +
                               as_written(typed_indices[j]) + "): " +
                               e.what());
    }
  }
  /* Every box has high > low: an explicit box is checked at its bounds, an
   * AUTO box where it is derived. */
  for (const OptimBox& b : out.boxes)
    if (!(b.hi > b.lo))
      throw std::logic_error(nm.text() + ": bounds with high <= low passed "
                             "the checks of its line");
  return out;
}

std::vector<OptimTargetLine> read_optim_lines(const TargetLines& lines,
                                              core::Context& ctx,
                                              const OptimSeed& seed) {
  OptimReader reader(ctx, seed);
  std::vector<OptimTargetLine> out;
  for (const core::LogicalLine& l : lines.lines) {
    const std::size_t at = l.origin.last;
    if (l.unfinished)
      throw TargetLineError(at, l.text, kTargetUnfinishedLineMsg);
    /* The key in any letter case, as tadah hpo reads it: OPTIM, or FIT,
     * which reads as OPTIM. */
    const std::string key = core::to_upper(l.words.front());
    const bool fit = key == "FIT";
    if (key != "OPTIM" && !fit) continue;
    try {
      if (fit) {
        /* A FIT line: the words a parser reads (those of a FITMODE block
         * lowered to the keys of its stage), and its text as written. */
        std::string words;
        for (std::size_t w = 1; w < l.words.size(); ++w)
          words += (w > 1 ? " " : "") + l.words[w];
        std::istringstream rest(words);
        std::istringstream text(l.text);
        std::string word, written;
        text >> word;
        std::getline(text, written, '\0');
        out.push_back({l, reader.read(rest, at, true, core::trim(written),
                                      lines.fitmode)});
      } else {
        std::istringstream rest(l.text);
        std::string word;
        rest >> word;
        out.push_back({l, reader.read(rest, at, false)});
      }
    } catch (const std::exception& e) {
      throw TargetLineError(at, l.text, e.what());
    }
  }
  return out;
}

std::vector<OptimTargetLine> read_optim_lines(std::istream& in,
                                              core::Context& ctx,
                                              const OptimSeed& seed) {
  return read_optim_lines(read_target_lines(in, ""), ctx, seed);
}

}  // namespace mlip
}  // namespace tadah
