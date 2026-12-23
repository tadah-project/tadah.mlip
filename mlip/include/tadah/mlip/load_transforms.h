// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_LOAD_TRANSFORMS_H
#define TADAH_MLIP_LOAD_TRANSFORMS_H

// Load-time transforms applied to a freshly loaded StructureDB.
//
// Train ↔ predict ↔ HPO are a closed loop: LSCALE / ESHIFT applied at training
// are stamped into pot.tadah and re-applied at predict time so a raw DFT
// dataset round-trips. Train → LAMMPS is one-way: the LAMMPS plugin does NOT
// re-apply LSCALE/ESHIFT to its input positions or output energies. The user
// is expected to provide LAMMPS with positions at the trained scale (typically
// the experimental scale, when LSCALE was set), and the model produces forces
// and energies in that same scale. pot.tadah carries LSCALE/ESHIFT for
// documentation and so `tadah predict` can round-trip them; LammpsTadah's
// build_sub_objects() does not reference these keys.

#include <tadah/mlip/structure_db.h>
#include <tadah/core/context.h>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/**
 * Report of which load-time transforms were applied to a StructureDB.
 *
 * Filled in by apply_load_transforms() (by apply_outlier_window() and
 * apply_run_transforms() for each set of a run) and used by callers to:
 *   - log a "LOAD TRANSFORMS" section in pot.tadah / train.log
 *   - stamp LSCALE / ESHIFT into the pot.tadah Context for round-trip prediction
 */
struct LoadTransformReport {
  /** Whether anything was actually applied (false => the report is informational only). */
  bool   applied = false;

  /** Length rescale factor s. 1.0 = identity. */
  double lscale  = 1.0;

  /** Per-element reference energies (Z -> energy/atom in eV) that were SUBTRACTED. */
  std::map<int, double> eshift;

  /** Where ESHIFT came from. */
  enum class EshiftSource { None, User, Atom, DBAtom } eshift_source = EshiftSource::None;

  /** True iff the user supplied ESHIFT and the dataset also contained isolated-atom configs. */
  bool   single_atom_warning = false;

  /** Number of configurations dropped by EFILTER (per-atom energy threshold). */
  std::size_t n_dropped_energy = 0;

  /** Number of configurations dropped by FFILTER (per-atom force threshold). */
  std::size_t n_dropped_force = 0;

  /** True iff per-config COM-force zeroing was applied. */
  bool   zero_com_force = false;

  /** Equilibrium-volume diagnostic: the configuration with minimum E/N after all transforms. */
  std::string eq_label;
  double      eq_volume_per_atom   = 0.0;
  double      eq_energy_per_atom   = 0.0;
};

/* --------------------------------------------------------------------------
 * Top-level entry point
 * -------------------------------------------------------------------------- */

/**
 * Apply all configured load-time transforms to @p stdb in place.
 *
 * Reads keys from @p context (LSCALE, ESHIFT, ESHIFT_ATOM, ESHIFT_DBATOM,
 * EFILTER, FFILTER, ZERO_COM_FORCE) and emits a report describing what was
 * actually done. No transform changes a priority of the data (eweight,
 * fweight, sweight): WDBFILE, the priority of each dataset, applies in the
 * fit (RowWeights, row_weights.h), so a dataset of WDBFILE 0 is left out of
 * the fit only.
 *
 * Order of operations (matters because some transforms feed others):
 *  1. Outlier filter (EFILTER, FFILTER) - drop configs first.
 *  2. Length rescale (LSCALE).
 *  3. ESHIFT determination (precedence: explicit > ATOM > DBATOM, WARN if multiple set).
 *  4. ESHIFT application: E -= sum_Z N_Z * eshift[Z].
 *  5. COM force zeroing (ZERO_COM_FORCE).
 *  6. Equilibrium-volume diagnostic.
 *
 * A structure with eweight 0 has no energy of its own (its energy line,
 * which the dataset format needs, holds a placeholder): steps 1, 3 and 6
 * leave its energy out (it is not filtered by energy). One with fweight 0
 * has no forces: FFILTER leaves it out.
 */
LoadTransformReport
apply_load_transforms(StructureDB &stdb, const tadah::core::Context &context);

/* --------------------------------------------------------------------------
 * The steps of a run that reads several sets of structures
 * (fit::load_data, fit/data_loader.h)
 * -------------------------------------------------------------------------- */

/**
 * What of the preparation of a set of structures is its own, not the run's:
 * its outlier window, which selects its structures, and whether its forces
 * get ZERO_COM_FORCE. An empty bound does not filter.
 */
struct SetPreparation {
  /** EFILTER: the lowest and the highest energy per atom (eV). */
  std::optional<double> emin_per_atom, emax_per_atom;
  /** FFILTER: the largest force on an atom (eV/Å). */
  std::optional<double> fmax_per_atom;
  /** ZERO_COM_FORCE; applied only to a set read as training data. */
  bool zero_com_force = false;
};

/**
 * The preparation that the keys of @p context give a set: EFILTER (when it
 * has two values), FFILTER and ZERO_COM_FORCE, read as
 * apply_load_transforms() reads them (a default of the blueprint is
 * inserted into @p context).
 */
SetPreparation set_preparation(const tadah::core::Context &context);

/**
 * Step 1 of apply_load_transforms(): drops the structures of @p stdb outside
 * the window of @p own (apply_outlier_filter), with its message, and writes
 * the counts into @p report (applied when one is dropped).
 */
void apply_outlier_window(StructureDB &stdb, const SetPreparation &own,
                          LoadTransformReport &report);

/**
 * A set of structures of a run, for apply_run_transforms(); it points to
 * the structures and to their report, which the caller keeps.
 */
struct LoadSet {
  StructureDB *structures = nullptr;
  LoadTransformReport *report = nullptr;
  /** Whether the run reads the set as training data. */
  bool training = true;
  /** ZERO_COM_FORCE of the set (SetPreparation::zero_com_force). */
  bool zero_com_force = false;
};

/**
 * Steps 2 to 6 of apply_load_transforms() over the sets of one run, each set
 * already filtered (apply_outlier_window()), in this order:
 *  2. LSCALE of @p run, applied to every set;
 *  3. ESHIFT of @p run: given, or derived once by ESHIFT_ATOM or
 *     ESHIFT_DBATOM, with the precedence of apply_load_transforms(); the
 *     given values and the derivation take the training data, the sets read
 *     as training data together (without such a set, the given values take
 *     the elements of every set, and a derivation derives none: no set is
 *     shifted, and no ESHIFT summary is printed);
 *  4. that ESHIFT applied to every set: to a training set all of it, to any
 *     other set the values of its elements, taken by name (an element
 *     without one is refused, as resolve_eshift() refuses it);
 *  5. ZERO_COM_FORCE, to each training set whose own preparation asks for it
 *     and to no other set;
 *  6. the reference-state diagnostic, of each set.
 * The messages are those of apply_load_transforms(): a step that acts on a
 * set prints its message for that set, and the ESHIFT summary is printed
 * once. Each set's report receives what was applied to it; @p run is read
 * for LSCALE, ESHIFT, ESHIFT_ATOM and ESHIFT_DBATOM alone.
 *
 * @return the transforms of the run: `lscale`, `eshift` and `eshift_source`,
 *         which a potential records (stamp_into_param_file()), and `applied`
 *         when either is applied; the counts of the filters, ZERO_COM_FORCE
 *         and the reference state are each set's.
 */
LoadTransformReport apply_run_transforms(const std::vector<LoadSet> &sets,
                                         const tadah::core::Context &run);

/* --------------------------------------------------------------------------
 * Building blocks (also reused by DataBalanceEngine)
 * -------------------------------------------------------------------------- */

/**
 * Apply per-element energy shifts: for every structure,
 *     E -= sum_Z N_Z * eshift_per_Z[Z].
 *
 * This is the unified Tadah! convention: eshift[Z] is the per-atom reference
 * energy of species Z to be subtracted (so that, e.g., feeding the isolated-atom
 * energy as eshift removes that baseline from cohesive-energy reference data).
 *
 * Species in the structure that are not present in @p eshift_per_Z contribute
 * zero (i.e. their energy is not shifted).
 */
void apply_eshift(StructureDB &stdb,
                  const std::map<int, double> &eshift_per_Z);

/** Whether the ESHIFT line of @p ctx is in the pair form (its first value
 *  is not a number). */
bool eshift_names_elements(const tadah::core::Context &ctx);

/**
 * The shifts of the ESHIFT line of @p ctx for @p elements, the elements of
 * the data shifted (Z -> shift). The line takes either form:
 *  - '<element> <value>' pairs, the form a potential is written in: each
 *    element of @p elements takes the value of its name, so the data may
 *    hold any of the elements the line names, in any order; an element the
 *    line does not name is refused, as are an element named twice, an
 *    unknown one and a line that is not made of pairs;
 *  - values alone: one per element of @p elements, in order of atomic
 *    number (a line of another number of values is refused).
 * Elements the line names beyond @p elements are not in the result.
 */
std::map<int, double>
resolve_eshift(const tadah::core::Context &ctx,
               const std::set<tadah::core::Element> &elements);

/**
 * Rewrites an ESHIFT line of values alone of the potential @p pot, one per
 * element of its ATOM line in order of atomic number (what the writer of
 * an earlier release put there), in the pair form, so the data it is
 * applied to may hold any subset of those elements. A line in the pair
 * form, or a potential without ESHIFT or ATOM, is left as it is; a number
 * of values other than that of ATOM is refused, naming @p where.
 */
void name_potential_eshift(tadah::core::Context &pot, const std::string &where);

/**
 * Derive ESHIFT[Z] from isolated-atom configurations (natoms == 1).
 *
 * - Group all single-atom configs with an energy (eweight != 0) by Z;
 *   eshift[Z] = mean energy.
 * - If multiple configs with the same Z disagree by more than
 *   @p spread_warn_threshold_eV, log INFO with the spread.
 * - Species in @p stdb that have no such isolated-atom config get
 *   eshift[Z] = 0 and a WARNING is logged.
 *
 * Used to implement the ESHIFT_ATOM key.
 */
std::map<int, double>
derive_eshift_from_isolated_atoms(const StructureDB &stdb,
                                  double spread_warn_threshold_eV = 1e-3);

/**
 * Derive ESHIFT[Z] by least-squares atomic-energy fit over the database.
 *
 * Solves min ||y - M beta||^2 where y[i] = total energy of config i and
 * M[i, k] = count of species k in config i, over the configs with an energy
 * (eweight != 0). Returns eshift[Z(k)] = beta_k. A species that only
 * configs of eweight 0 contain has no energy to fit: its shift is 0, with
 * a WARNING naming it, and beta runs over the other species. When the
 * compositions of the configs with an energy do not determine beta (a
 * singular normal matrix), every shift is 0, with a WARNING.
 *
 * Used to implement the ESHIFT_DBATOM key.
 */
std::map<int, double>
derive_eshift_by_lsq_fit(const StructureDB &stdb);

/**
 * The one-atom structures with an energy (eweight != 0) of each element of
 * the structures of @p sets together, by atomic number: those that
 * derive_eshift_from_isolated_atoms() takes. Every element of the sets has
 * an entry, 0 for an element without one.
 */
std::map<int, std::size_t>
isolated_atom_counts(const std::vector<const StructureDB *> &sets);

/**
 * What the compositions of the structures with an energy (eweight != 0) of
 * @p sets together determine of the reference energies that
 * derive_eshift_by_lsq_fit() fits to them.
 */
struct CompositionSpan {
  /** The elements of those structures, by atomic number. */
  std::vector<int> elements;
  /** The rank of their compositions: how many independent combinations of
   *  the reference energies of the elements they determine; each energy is
   *  determined when it equals the number of elements. */
  std::size_t rank = 0;
  /** Their compositions, each divided by the greatest common divisor of
   *  its counts (Z -> count), every one once, in the order of the
   *  structures. */
  std::vector<std::map<int, std::size_t>> compositions;
};
CompositionSpan composition_span(const std::vector<const StructureDB *> &sets);

/**
 * Drop configurations whose per-atom energy or peak per-atom force violates
 * the supplied thresholds. Returns {n_dropped_energy, n_dropped_force}.
 * The energy of a config with eweight 0 and the forces of one with fweight
 * 0 are placeholders: the energy (force) thresholds do not read them.
 *
 * Pass std::nullopt for any threshold to disable that filter.
 */
struct OutlierCounts { std::size_t energy = 0; std::size_t force = 0; };
OutlierCounts apply_outlier_filter(StructureDB &stdb,
                                   std::optional<double> emin_per_atom,
                                   std::optional<double> emax_per_atom,
                                   std::optional<double> fmax_per_atom);

/**
 * For each configuration, subtract the mean per-atom force so that the sum of
 * forces over the configuration is exactly zero.
 */
void apply_com_force_zero(StructureDB &stdb);

/**
 * Stamp the resolved LSCALE / ESHIFT from @p report into a Context that will be
 * written into pot.tadah, so prediction can round-trip them: the model's
 * length scale and energy reference, key lines of the potential. The other
 * keys of the training data (EFILTER, FFILTER, WDBFILE, ZERO_COM_FORCE, and
 * the ESHIFT_ATOM / ESHIFT_DBATOM toggles) prepared or weighted the
 * training data: the potential's writer puts them into its training record
 * (dataset_preparation_keys, training_record.h), and tadah predict ignores
 * them in a potential, applying to the data it predicts only the EFILTER,
 * FFILTER and ZERO_COM_FORCE predict is given (PredictEngine::run).
 */
void stamp_into_param_file(tadah::core::Context &param_file,
                           const LoadTransformReport &report);

} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_LOAD_TRANSFORMS_H
