// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/mlip/engines/predict_engine.h>
#include <tadah/mlip/stream_format_guard.h>
#include <tadah/mlip/command_options.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/fixed_baseline_terms.h>
#include <tadah/models/fixed_baseline.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/dimer_structure.h>
#include <tadah/mlip/intercepts.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/output/output.h>
#include <tadah/mlip/analytics/analytics.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/structure_readers/structure_reader_selector.h>
#include <tadah/mlip/training_record.h>
#include <tadah/mlip/parallel.h>
#include <tadah/mlip/posterior_record.h>
#include <tadah/mlip/raw_descriptor_weights.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/utils.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace engines {

namespace {

// The standard deviation of the energy per atom, eV, of each structure of
// @p stdb with the posterior @p post of the potential @p pot: from the
// energy row of each structure, the sum of its atoms' rows of the model's
// function @p fb, as a fit builds it. The descriptors are computed again,
// without their force descriptors, so that a prediction without --std
// does none of this.
std::vector<double> energy_deviations(const EnergyPosterior &post,
                                      const core::Context &pot,
                                      const StructureDB &stdb,
                                      models::DC_Selector &DCS,
                                      DM_Function_Base &fb,
                                      M_Tadah_Base &model) {
  core::Context energy_only = pot;
  energy_only.remove("FORCE");
  energy_only.add("FORCE", "false");
  energy_only.remove("STRESS");
  energy_only.add("STRESS", "false");
  DescriptorsCalc<> dc(energy_only, *DCS.d2b, *DCS.dmb, *DCS.c2b, *DCS.cmb);
  // The descriptors as the model's prediction takes them.
  const bool normalise = energy_only.get<bool>("NORM") &&
                         !weights_on_raw_descriptors(energy_only,
                                                     model.function());
  const std::size_t n = post.posterior.n;
  std::vector<double> out(stdb.size(), 0.0);
  parallel_for(stdb.size(), [&](std::size_t i) {
    StDescriptors st_d = dc.calc(stdb(i));
    if (normalise) model.norm.normalise(st_d);
    tadah::core::phi_type row(1, n);
    row.set_zero();
    std::size_t r = 0;
    fb.calc_phi_energy_row(row, r, stdb(i), st_d);
    std::vector<double> x(n);
    for (std::size_t j = 0; j < n; ++j) x[j] = row(0, j);
    const std::size_t natoms = stdb(i).natoms();
    out[i] = std::sqrt(post.energy_variance(x.data(), natoms)) /
             static_cast<double>(natoms);
  });
  return out;
}

}  // namespace

Structure read_structure_to_predict(IStructureReader &reader,
                                    const std::string &source) {
  reader.read(source);
  Structure s = reader.getStructure();
  if (!reader.givesEnergy()) s.eweight = 0.0;
  return s;
}

int PredictEngine::run(mlip::Task &task) {
  const auto &taskContext = task.getContext();
  // The model is the potential's, as it was fitted: a run key that is no
  // option of tadah predict is refused before anything is read.
  require_command_options(taskContext, "PREDICT");
  std::string pot_file= taskContext.get<std::string>("POTENTIAL");
  // A potential of the current format alone, which holds no run setting
  // (core::run_setting_keys(): VERBOSE, NUMERIC, OUTFILE, ...): predict's
  // own -v applies throughout.
  core::Context potContext = core::parse_potential_file(pot_file);
  // EMBF0 and RHOFORM belong to the potential, and the run gives neither:
  // a DM_REAM potential without RHOFORM throws, and either key of a
  // potential without a DM_REAM block gives its notice.
  tadah::models::check_embf0_precedence(potContext, core::Context(), pot_file);
  tadah::models::check_rhoform_precedence(potContext, core::Context(),
                                          pot_file);
  // --std reads the posterior of the potential, refused before anything
  // else is read when the potential has none.
  const bool want_std = taskContext.get<bool>("STD");
  std::optional<EnergyPosterior> posterior;
  if (want_std) posterior = read_energy_posterior(potContext, pot_file);
  // The keys that prepared the training data (EFILTER, FFILTER, the ESHIFT
  // toggles, the weights, ZERO_COM_FORCE) are not the potential's: a
  // potential of an earlier version has them as key lines, and they are
  // ignored. The potential's LSCALE
  // and ESHIFT, the model's length scale and energy reference, stay.
  {
    const std::string ignored =
        ignore_potential_dataset_keys(potContext, pot_file);
    if (!ignored.empty())
      core::Logger::instance().log(core::LogLevel::INFO, ignored);
  }
  // The potential's ESHIFT is applied by element name, so the data
  // predicted may hold any of its elements: a line of values alone, one per
  // element of ATOM, is named here, unless predict's --eshift (values per
  // element of the data predicted) or --no-eshift replaces it.
  const bool run_eshift =
      (taskContext.contains("ESHIFT") && taskContext.size("ESHIFT") > 0) ||
      (taskContext.contains("NO_ESHIFT") && taskContext.get<bool>("NO_ESHIFT"));
  if (!run_eshift) name_potential_eshift(potContext, pot_file);
  // The options of the run over the potential: the data predicted is
  // prepared with the filters predict is given (EFILTER, FFILTER,
  // ZERO_COM_FORCE) and its LSCALE and ESHIFT override the potential's.
  potContext  = tadah::core::Context::merge(potContext, taskContext);
  // The fixed baseline of the potential (its CORE lines), which the
  // prediction adds to the model's; read before the data.
  const models::FixedBaseline core(potContext);
  // A DIMER potential gives the energy alone: -F and -S are refused before
  // anything is read.
  {
    const bool force = potContext.get<bool>("FORCE");
    require_dimer_energy_only(potContext, force, potContext.get<bool>("STRESS"),
                              "tadah predict -F (--force)",
                              std::string(force ? "" : "tadah predict ") +
                                  "-S (--stress)");
  }

  // Honour --no-lscale / --no-eshift cancellation flags by removing the
  // corresponding keys from the merged context BEFORE apply_load_transforms
  // runs. The user is asserting "the dataset I'm passing in is already at the
  // model's scale / baseline".
  if (taskContext.contains("NO_LSCALE") && taskContext.get<bool>("NO_LSCALE")) {
    potContext.remove("LSCALE");
    core::Logger::instance().log(core::LogLevel::INFO,
        "--no-lscale: ignoring LSCALE recorded in pot.tadah.");
  }
  if (taskContext.contains("NO_ESHIFT") && taskContext.get<bool>("NO_ESHIFT")) {
    potContext.remove("ESHIFT");
    core::Logger::instance().log(core::LogLevel::INFO,
        "--no-eshift: ignoring ESHIFT recorded in pot.tadah.");
  }

  // Knot-family potentials: RCUT2B/RCUTMB are derived from the largest knot
  // — correct a stale stated value (warns) before the descriptors and the
  // neighbour list read RCUT*MAX. A joined line keeps the cutoffs it
  // states, with which its coefficients were fitted.
  models::potedit::normalize_potential_knot_rcut(potContext, "tadah predict");

  models::DC_Selector DCS(potContext);
  core::Logger::instance().log(tadah::core::LogLevel::INFO, "Finding nearest neighbours within: " +
      std::to_string(potContext.get<double>("RCUTMAX")) + " cutoff distance...");
  NNFinder nnf;

  // StructureDB stdb(taskContext);

  StructureDB stdb;
  if(taskContext.contains("DBFILE")) {
    stdb.add(taskContext);
  }
  if(taskContext.contains("STRUCTURE")) {
    std::vector<std::string> structures(taskContext.size("STRUCTURE"));
    taskContext.get<>("STRUCTURE", structures);
    for (std::string &struc : structures) {
      auto reader = StructureReaderSelector::getReader(struc);
      stdb.add(read_structure_to_predict(*reader, struc));
    }
    // The STRUCTURE inputs form one dataset, after those of DBFILE if any:
    // the filters walk the datasets of dbidx, and energy.pred separates
    // each dataset from the next by two blank lines.
    if (stdb.dbidx.empty()) stdb.dbidx.push_back(0);
    stdb.dbidx.push_back(stdb.size());
  }

  // Apply load-time transforms using the merged potContext: the
  // potential's LSCALE and ESHIFT (or predict's --lscale / --eshift), so
  // the data predicted is at the model's length scale and energy reference,
  // and the filters predict was given (--efilter, --ffilter,
  // --zero-com-force). No shift is derived from the data predicted: after
  // --no-eshift the reference energies are compared as they are.
  apply_load_transforms(stdb, potContext);

  // The energy, force and stress metrics leave out structures with energy,
  // force or stress priority 0; a dataset made only of such structures is not
  // measured (nan). A run in which no dataset is measured by the force
  // (stress) metrics it asks for (-F, -S) is refused
  // before the prediction; the energy metrics, which every run prints, are
  // nan then (ANALYTICS excludes STRUCTURE, so the datasets are the DBFILE
  // files).
  if (taskContext.get<bool>("ANALYTICS")) {
    std::vector<std::string> files;
    if (taskContext.contains("DBFILE")) files = taskContext("DBFILE");
    for (size_t d = 0; d + 1 < stdb.dbidx.size(); ++d)
      if (stdb.dbidx[d] == stdb.dbidx[d + 1])
        throw std::runtime_error(
            "tadah predict -A: dataset " + std::to_string(d + 1) + " of " +
            std::to_string(stdb.dbidx.size() - 1) +
            (d < files.size() ? " (" + files[d] + ")" : std::string()) +
            " has no structures after loading and filtering (EFILTER, "
            "FFILTER): it has no metrics");
    if (taskContext.get<bool>("FORCE"))
      require_metric_structures(stdb, MetricQuantity::Forces, "tadah predict -A", files);
    if (taskContext.get<bool>("STRESS"))
      require_metric_structures(stdb, MetricQuantity::Stress, "tadah predict -A", files);
  }

  nnf.calc(stdb,potContext);

  DescriptorsCalc<> dc(potContext,*DCS.d2b,*DCS.dmb,
                       *DCS.c2b,*DCS.cmb);
  require_descriptor_layout(DCS, potContext, "tadah predict");
  
  tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO, "Prediction...");
  DM_Function_Base *fb = tadah::core::factory<DM_Function_Base,const core::Context&>(
      potContext.get<std::string>("MODEL",1),potContext);
  M_Tadah_Base *modelp = tadah::core::factory<M_Tadah_Base,DM_Function_Base&,core::Context&>(
      potContext.get<std::string>("MODEL",0),*fb,potContext);
  StructureDB stpred = modelp->predict(potContext,stdb,dc);
  add_baseline(stdb, stpred, core, potContext.get<bool>("FORCE"),
               potContext.get<bool>("STRESS"));
  std::vector<double> energy_std;
  if (posterior)
    energy_std =
        energy_deviations(*posterior, potContext, stdb, DCS, *fb, *modelp);

  core::Logger::instance().log(core::LogLevel::INFO, "Dumping output...");
  Output output(taskContext);
  output.print_predict_all(stdb, stpred, posterior ? &energy_std : nullptr);
  if(taskContext.get<bool>("ANALYTICS")) {
    core::Logger::instance().log(core::LogLevel::INFO, "Calculating analytics...");
    // The column All holds each metric over the structures of every dataset
    // together: the sums of a dataset's value, run over all of them, not the
    // mean of the datasets' values. With several datasets a column per
    // dataset follows.
    Analytics a(stdb, stpred);
    Analytics all(stdb, stpred, Analytics::Grouping::Together);
    // The table formats std::cout its way (std::scientific, precision 6):
    // the next writer of std::cout finds it as it was.
    const StreamFormatGuard keep_format(std::cout);

    const int col_width = 24;  // the longest row name and a blank
    const int val_width = 16;

    // ANALYTICS excludes STRUCTURE: the datasets are the DBFILE files.
    std::vector<std::string> files;
    if (taskContext.contains("DBFILE")) files = taskContext("DBFILE");
    const std::vector<bool> measured_e = measured_datasets(stdb, MetricQuantity::Energy);
    const std::vector<bool> measured_f = measured_datasets(stdb, MetricQuantity::Forces);
    const std::vector<bool> measured_s = measured_datasets(stdb, MetricQuantity::Stress);
    const size_t n_sets = measured_e.size();
    const size_t n_cols = n_sets > 1 ? n_sets : 0;  // the columns Val1, Val2, ...

    // Print header
    std::cout << std::setw(col_width) << std::left << "Metric"
      << std::setw(val_width) << std::right << "All";
    for (size_t i = 0; i < n_cols; ++i) {
      std::cout << std::setw(val_width) << std::right << ("Val" + std::to_string(i + 1));
    }
    std::cout << std::endl;

    // Print separator
    std::cout << std::setw(col_width) << std::setfill('-') << ""
      << std::setw(val_width) << ""
      << std::setfill('-');
    for (size_t i = 0; i < n_cols; ++i) {
      std::cout << std::setw(val_width) << "";
    }
    std::cout << std::setfill(' ') << std::endl;

    // A row: the value of All, then those of the datasets. It names its
    // unit ("Stress RMSE (GPa)"), padded to the column by the characters a
    // terminal shows (the Å of eV/Å is two bytes).
    auto print_metric = [col_width, val_width, n_cols](const std::string& name,
                                                       const tadah::core::t_type& together,
                                                       const tadah::core::t_type& values,
                                                       double scale = 1.0) {
      std::size_t shown = 0;
      for (unsigned char ch : name)
        if ((ch & 0xC0) != 0x80) ++shown;
      std::cout << name
        << std::string(shown < static_cast<std::size_t>(col_width)
                           ? static_cast<std::size_t>(col_width) - shown
                           : 1,
                       ' ')
        << std::setw(val_width) << std::right << std::scientific << std::setprecision(6)
        << scale * together(0);
      for (size_t d = 0; d < n_cols; ++d) {
        std::cout << std::setw(val_width) << std::right << std::scientific << std::setprecision(6) << scale * values(d);
      }
      std::cout << std::endl;
    };

    // An R^2 has no value (NaN, Statistics::r_sq) for a dataset whose
    // reference values are all equal; a note names the dataset. NaN is
    // told by its bits (the build uses -ffast-math).
    struct Undefined { std::size_t dataset; const char *what; const char *metric; };
    std::vector<Undefined> undefined;
    auto note_undefined = [&](const tadah::core::t_type &values, const std::vector<bool> &measured,
                              const char *what, const char *metric) {
      for (std::size_t d = 0; d < measured.size() && d < values.size(); ++d) {
        const double v = values[d];
        std::uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        const bool nan = (bits & 0x7ff0000000000000ull) == 0x7ff0000000000000ull &&
                         (bits & 0x000fffffffffffffull) != 0;
        if (measured[d] && nan) undefined.push_back({d, what, metric});
      }
    };

    // Energy
    print_metric("Energy MAE (meV/atom)", all.calc_e_mae(), a.calc_e_mae(), 1000);
    print_metric("Energy RMSE (meV/atom)", all.calc_e_rmse(), a.calc_e_rmse(), 1000);
    {
      const auto r = a.calc_e_r_sq();
      note_undefined(r, measured_e, "energy per atom", "Energy");
      print_metric("Energy R^2", all.calc_e_r_sq(), r);
    }
    // With --std: of the energies measured, the fractions within one and
    // two standard deviations of the prediction and the mean of
    // (error / standard deviation)^2, of all the datasets together and of
    // each.
    if (posterior) {
      const std::size_t n_d = stdb.dbidx.size() > 1 ? stdb.dbidx.size() - 1 : 0;
      tadah::core::t_type in1(n_d), in2(n_d), z2(n_d);
      tadah::core::t_type in1_all(1), in2_all(1), z2_all(1);
      double c1 = 0, c2 = 0, cz = 0, count = 0;
      for (std::size_t d = 0; d < n_d; ++d) {
        double d1 = 0, d2 = 0, dz = 0, dn = 0;
        for (std::size_t i = stdb.dbidx[d]; i < stdb.dbidx[d + 1]; ++i) {
          if (!counts_in_metric(stdb(i), MetricQuantity::Energy)) continue;
          const double natoms = static_cast<double>(stdb(i).natoms());
          const double z = (stdb(i).energy - stpred(i).energy) / natoms /
                           energy_std[i];
          d1 += std::fabs(z) <= 1.0 ? 1.0 : 0.0;
          d2 += std::fabs(z) <= 2.0 ? 1.0 : 0.0;
          dz += z * z;
          dn += 1.0;
        }
        in1(d) = d1 / dn;
        in2(d) = d2 / dn;
        z2(d) = dz / dn;
        c1 += d1;
        c2 += d2;
        cz += dz;
        count += dn;
      }
      in1_all(0) = c1 / count;
      in2_all(0) = c2 / count;
      z2_all(0) = cz / count;
      print_metric("Energy within 1 std", in1_all, in1);
      print_metric("Energy within 2 std", in2_all, in2);
      print_metric("Energy mean (err/std)^2", z2_all, z2);
    }

    if (taskContext.get<bool>("FORCE")) {
      std::cout << std::endl;
      print_metric("Force MAE (eV/Å)", all.calc_f_mae(), a.calc_f_mae());
      print_metric("Force RMSE (eV/Å)", all.calc_f_rmse(), a.calc_f_rmse());
      const auto r = a.calc_f_r_sq();
      note_undefined(r, measured_f, "force component", "Force");
      print_metric("Force R^2", all.calc_f_r_sq(), r);
    }

    if (taskContext.get<bool>("STRESS")) {
      std::cout << std::endl;
      // the nine entries of each tensor, in GPa
      print_metric("Stress MAE (GPa)", all.calc_s_mae_gpa(), a.calc_s_mae_gpa());
      print_metric("Stress RMSE (GPa)", all.calc_s_rmse_gpa(), a.calc_s_rmse_gpa());
      const auto r = a.calc_s_r_sq();
      note_undefined(r, measured_s, "stress component", "Stress");
      print_metric("Stress R^2", all.calc_s_r_sq(), r);
    }

    // Under the table, the file of each column of a dataset: of All with
    // one dataset.
    std::cout << std::endl;
    if (n_cols == 0) {
      std::cout << "All: " << files.at(0) << std::endl;
    } else {
      std::cout << "All: the " << stdb.size() << " structures of the " << n_sets
                << " datasets together." << std::endl;
      for (size_t d = 0; d < n_cols; ++d)
        std::cout << "Val" << d + 1 << ": " << files.at(d) << std::endl;
    }

    // The datasets a requested metric does not measure, named.
    auto note = [&](const std::vector<bool> &measured, const char *data, const char *weight,
                    const char *metrics) {
      for (size_t d = 0; d < measured.size(); ++d)
        if (!measured[d])
          std::cout << "\nNote: dataset " << d + 1
                    << (d < files.size() ? " (" + files[d] + ")" : std::string())
                    << " has no structure with " << data << " (" << weight
                    << " 0 everywhere): its " << metrics
                    << " metrics are not measured (nan)." << std::endl;
    };
    note(measured_e, "an energy", "energy priority", "energy");
    if (taskContext.get<bool>("FORCE")) note(measured_f, "forces", "force priority", "force");
    if (taskContext.get<bool>("STRESS"))
      note(measured_s, "a stress tensor", "stress priority", "stress");
    // The errors of a potential with a core: those of its model against
    // the data less the core, which the fit fitted.
    if (!core.empty())
      std::cout << "\nNote: the predictions include the core of the "
                   "potential (" << core.text() << "): an MAE or RMSE is that "
                   "of the model against the data less the core." << std::endl;
    for (const auto &u : undefined)
      std::cout << "\nNote: dataset " << u.dataset + 1
                << (u.dataset < files.size() ? " (" + files[u.dataset] + ")" : std::string())
                << ": every reference " << u.what << " has the same value, so its "
                << u.metric << " R^2 has no value (nan)." << std::endl;
  }

  delete modelp;
  delete fb;

  return EXIT_SUCCESS;
}
void PredictEngine::validate(const tadah::mlip::Task &task) {
  const auto &context = task.getContext();
  require_command_options(context, "PREDICT");
  // The command line refuses -d and -s without -p (--dbfile requires
  // --potential): this check serves a Task a C++ program builds.
  if (!context.contains("POTENTIAL")) {
    throw std::runtime_error(
        "tadah predict needs a potential file (--potential)");
  }
  // OUTFILE: the energy file, then the force file with FORCE and the stress
  // file with STRESS, or the three files of the default layout (energy,
  // force, stress), as Output writes them; refused before anything is read.
  const bool force = context.get<bool>("FORCE");
  const bool stress = context.get<bool>("STRESS");
  const std::size_t takes = 1 + (force ? 1 : 0) + (stress ? 1 : 0);
  const std::size_t given = context.size("OUTFILE");
  if (given != takes && given != 3) {
    std::string named;
    for (std::size_t i = 0; i < given; ++i)
      named += (i == 0 ? "" : " ") + context.get<std::string>("OUTFILE", i);
    const std::string writes =
        force && stress ? "the energies, the forces and the stresses "
                          "(--force, --stress)"
        : force         ? "the energies and the forces (--force)"
        : stress        ? "the energies and the stresses (--stress)"
                        : "the energies";
    const std::string files =
        force && stress ? "3, the energy, force and stress files"
        : force ? "2, the energy file and the force file, or 3, the energy, "
                  "force and stress files"
        : stress ? "2, the energy file and the stress file, or 3, the "
                   "energy, force and stress files"
                 : "1, the energy file, or 3, the energy, force and stress "
                   "files";
    const std::string names =
        given == 0 ? std::string("no file")
                   : std::to_string(given) +
                         (given == 1 ? " file, " : " files, ") + named;
    throw std::runtime_error("tadah predict writes " + writes +
                             ": --outfile names " + names + ", and takes " +
                             files);
  }
}


} // namespace engines
} // namespace mlip
} // namespace tadah

