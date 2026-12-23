// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/fixed_baseline_terms.h>
#include <tadah/models/fixed_baseline.h>

#include <tadah/core/logger.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/fit/fitmode.h>

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

std::string symbol(int z) { return core::PeriodicTable::find_by_Z(z).symbol; }

/* "Nb", "Nb or Ta", "Nb, Ta or W" (@p last: "or", "and"). */
std::string listing(const std::vector<std::string> &items,
                    const std::string &last) {
  std::string out;
  for (std::size_t k = 0; k < items.size(); ++k)
    out += (k == 0 ? "" : k + 1 == items.size() ? " " + last + " " : ", ") +
           items[k];
  return out;
}

/* "Nb1 Ta1": the counts of a composition, by atomic number. */
std::string composition_text(const std::map<int, std::size_t> &c) {
  std::string out;
  for (const auto &p : c)
    out += (out.empty() ? "" : " ") + symbol(p.first) + std::to_string(p.second);
  return out;
}

/* The refusal of a derivation of the line @p line that the training data
 * @p training do not determine (load_data()); "" when they determine it.
 * @p atom: ESHIFT_ATOM, else ESHIFT_DBATOM, which is refused for an element
 * that stands only in structures of eweight 0 and for compositions of the
 * structures with an energy of a lower rank than their elements, each case
 * on a line of its own. */
std::string undetermined(const std::string &line, bool atom,
                         const std::vector<const StructureDB *> &training) {
  if (atom) {
    std::vector<std::string> missing;
    bool weight0 = false;  // a missing element has one of eweight 0
    for (const auto &e : isolated_atom_counts(training)) {
      if (e.second > 0)
        continue;
      missing.push_back(symbol(e.first));
      for (const StructureDB *stdb : training)
        for (const auto &st : *stdb)
          if (st.natoms() == 1 && st.atoms[0].Z == e.first)
            weight0 = true;
    }
    if (missing.empty())
      return std::string();
    return line + ": the training data hold no one-atom structure" +
           (weight0 ? " with an energy" : "") + " of " +
           listing(missing, "or") +
           "; ESHIFT with values, or ESHIFT_DBATOM true, gives " +
           (missing.size() == 1 ? "its reference energy"
                                : "their reference energies");
  }
  // An element that stands only in structures of eweight 0, which have no
  // energy of their own: no energy determines its reference energy.
  const CompositionSpan span = composition_span(training);
  std::vector<std::string> refused;
  {
    std::vector<std::string> weight0;
    for (const auto &e : isolated_atom_counts(training))
      if (std::find(span.elements.begin(), span.elements.end(), e.first) ==
          span.elements.end())
        weight0.push_back(symbol(e.first));
    const bool one = weight0.size() == 1;
    if (!weight0.empty())
      refused.push_back(
          line + ": the training data hold " + listing(weight0, "and") +
          " only in structures of eweight 0, so " +
          (one ? "its reference energy is" : "their reference energies are") +
          " not determined; ESHIFT with values, or ESHIFT_ATOM true with "
          "one-atom structures in the data, gives " + (one ? "it" : "them"));
  }
  if (span.rank >= span.elements.size()) {
    std::string out;
    for (const std::string &r : refused)
      out += (out.empty() ? "" : "\n") + r;
    return out;
  }
  std::string what;
  if (span.compositions.size() == 1) {
    what = "every structure with an energy of the training data has the "
           "composition " +
           composition_text(span.compositions.front());
  } else {
    // At most five compositions by their counts, then how many more.
    const std::size_t named = std::min<std::size_t>(span.compositions.size(), 5);
    std::vector<std::string> texts;
    for (std::size_t k = 0; k < named; ++k)
      texts.push_back(composition_text(span.compositions[k]));
    if (span.compositions.size() > named)
      texts.push_back(std::to_string(span.compositions.size() - named) +
                      " more");
    what = "the compositions of the training data, " +
           listing(texts, "and") + ", determine " + std::to_string(span.rank) +
           " combinations of the reference energies of their " +
           std::to_string(span.elements.size()) + " elements";
  }
  refused.push_back(
      line + ": " + what +
      ", so one reference energy for each element is not determined; "
      "ESHIFT with values, or ESHIFT_ATOM true with one-atom structures in "
      "the data, gives them");
  std::string out;
  for (const std::string &r : refused)
    out += (out.empty() ? "" : "\n") + r;
  return out;
}

}  // namespace

DataBlock training_block(const core::Context &context) {
  DataBlock block;
  block.dbfile = context("DBFILE");
  block.preparation = set_preparation(context);
  block.training = true;
  // The keys and their values, of a context of no file.
  const auto line = [&context](const char *key) {
    std::string text = key;
    for (const std::string &v : context(key)) text += " " + v;
    return text;
  };
  if (block.preparation.emin_per_atom) block.efilter_line = line("EFILTER");
  if (block.preparation.fmax_per_atom) block.ffilter_line = line("FFILTER");
  return block;
}

DataBlock data_block(const FitMode &fitmode, std::size_t d, bool training) {
  const DataView &data = fitmode.data[d];
  const CompletedBlock &lines = fitmode.completed.blocks[data.block];
  core::Context own;
  for (const char *key : {"EFILTER", "FFILTER", "ZERO_COM_FORCE"})
    if (const SettingLine *line = lines.line(key))
      if (training || std::string(key) != "ZERO_COM_FORCE")
        for (const std::string &v : line->values)
          own.add<std::string>(key, v);
  // A filter line, its key and values as written, and where it is.
  const auto line_text = [&lines](const char *key) {
    const SettingLine *line = lines.line(key);
    if (!line) return std::string();
    std::string text = line->key;
    for (const std::string &v : line->values) text += " " + v;
    return text + " on " + line->origin.text();
  };
  DataBlock block;
  block.id = data.id;
  block.dbfile = data.files;
  block.preparation = set_preparation(own);
  block.efilter_line = line_text("EFILTER");
  block.ffilter_line = line_text("FFILTER");
  block.training = training;
  block.validation = !training;
  return block;
}

std::vector<DataBlock> training_blocks(const FitMode &fitmode) {
  std::vector<DataBlock> blocks;
  std::set<std::size_t> taken;
  for (const auto &stage : fitmode.stages)
    for (std::size_t d : stage.second.training)
      if (taken.insert(d).second) blocks.push_back(data_block(fitmode, d, true));
  return blocks;
}

LoadedSet *LoadedData::find(const std::string &block, DataRole role) {
  for (LoadedSet &set : sets)
    if (set.block == block && set.role == role) return &set;
  return nullptr;
}

const LoadedSet *LoadedData::find(const std::string &block,
                                  DataRole role) const {
  for (const LoadedSet &set : sets)
    if (set.block == block && set.role == role) return &set;
  return nullptr;
}

LoadedData load_data(const std::vector<DataBlock> &blocks,
                     const core::Context &run, const Derivation &derivation) {
  LoadedData data;
  // ZERO_COM_FORCE of the block of each set.
  std::vector<bool> zero_com_force;
  for (const DataBlock &block : blocks) {
    if (!block.training && !block.validation) continue;
    // Read as StructureDB::add(context) reads DBFILE, and filtered once.
    LoadedSet set;
    set.block = block.id;
    set.dbfile = block.dbfile;
    for (const std::string &file : block.dbfile) {
      set.structures.dbidx.push_back(set.structures.size());
      set.structures.add(file);
    }
    set.structures.dbidx.push_back(set.structures.size());
    set.elements = set.structures.get_unique_elements();
    apply_outlier_window(set.structures, block.preparation, set.report);
    if (block.training && block.validation) {
      data.sets.push_back(set);
      zero_com_force.push_back(block.preparation.zero_com_force);
      set.role = DataRole::Validation;
    } else {
      set.role = block.training ? DataRole::Training : DataRole::Validation;
    }
    data.sets.push_back(std::move(set));
    zero_com_force.push_back(block.preparation.zero_com_force);
  }
  // No data: nothing to prepare, and nothing that a potential records.
  if (data.sets.empty()) return data;
  std::vector<LoadSet> sets;
  for (std::size_t i = 0; i < data.sets.size(); ++i) {
    LoadedSet &set = data.sets[i];
    sets.push_back(LoadSet{&set.structures, &set.report,
                           set.role == DataRole::Training,
                           zero_com_force[i]});
  }
  // A derivation that the training data do not determine, refused before
  // anything is derived. A run without training data derives none: a
  // configuration with a FITMODE block refuses its line (resolve()).
  if (!derivation.line.empty()) {
    std::vector<const StructureDB *> training;
    for (const LoadSet &set : sets)
      if (set.training)
        training.push_back(set.structures);
    const bool atom = run.contains("ESHIFT_ATOM") && run.get<bool>("ESHIFT_ATOM");
    const std::string refusal =
        training.empty() ? std::string()
                         : undetermined(derivation.line, atom, training);
    if (!refusal.empty())
      throw std::runtime_error(refusal);
  }
  data.report = apply_run_transforms(sets, run);
  // The data less the fixed baseline (CORE lines), which the model is
  // fitted to: of every set, after its LSCALE and ESHIFT.
  {
    const models::FixedBaseline core(run);
    for (LoadedSet &set : data.sets) subtract_baseline(set.structures, core);
  }
  // The derivation replaced the ESHIFT of an included potential.
  if (!derivation.potential.empty() && !data.report.eshift.empty()) {
    std::string derived;
    for (const auto &e : data.report.eshift)
      derived += (derived.empty() ? "" : " ") + symbol(e.first) + " " +
                 core::format_roundtrip(e.second);
    // Its values as the shortest text that reads back to each.
    std::string replaced;
    for (const std::string &v : derivation.replaced) {
      double x = 0.0;
      replaced += (replaced.empty() ? "" : " ") +
                  (core::parse_decimal_finite(v, x) ? core::format_roundtrip(x)
                                                    : v);
    }
    core::Logger::instance().log(
        core::LogLevel::WARNING,
        "tadah train: " + derivation.line + " replaces the ESHIFT of " +
            derivation.potential + ", " + replaced +
            ", by the values it derives from the training data, " + derived);
  }
  return data;
}

std::string empty_training_refusal(const std::vector<DataBlock> &blocks,
                                   const LoadedData &data) {
  std::vector<std::string> why;
  for (const DataBlock &block : blocks) {
    if (!block.training) continue;
    const LoadedSet *set = data.find(block.id, DataRole::Training);
    if (!set) continue;
    if (set->structures.size() > 0) return std::string();
    const std::string files = listing(block.dbfile, "and");
    // Each structure the filters dropped is counted once, by the filter
    // that dropped it.
    const std::size_t by_energy = set->report.n_dropped_energy;
    const std::size_t by_force = set->report.n_dropped_force;
    const std::size_t read = by_energy + by_force;
    if (read == 0) {
      why.push_back(files + (block.dbfile.size() == 1 ? " holds" : " hold") +
                    " no structure");
      continue;
    }
    std::vector<std::string> dropped;
    if (by_energy > 0)
      dropped.push_back(block.efilter_line + " drops " +
                        std::to_string(by_energy));
    if (by_force > 0)
      dropped.push_back(block.ffilter_line + " drops " +
                        std::to_string(by_force));
    why.push_back("of the " + std::to_string(read) +
                  (read == 1 ? " structure" : " structures") + " of " + files +
                  ", " + listing(dropped, "and"));
  }
  if (why.empty()) return std::string();
  std::string out = "tadah train: the training data hold no structure after "
                    "loading and filtering: ";
  for (std::size_t k = 0; k < why.size(); ++k)
    out += (k == 0 ? "" : "; ") + why[k];
  return out;
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
