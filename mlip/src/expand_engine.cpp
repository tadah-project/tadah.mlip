// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/engines/expand_engine.h>

#include <tadah/core/finite.h>
#include <tadah/core/logger.h>
#include <tadah/core/number_format.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/command_options.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/training_record.h>
#include <tadah/models/eam/eam_lattice.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

namespace tadah {
namespace mlip {
namespace engines {

namespace {

namespace ex = models::eam_expand;
using core::format_roundtrip;

[[noreturn]] void bad(const std::string &what) {
  throw std::runtime_error("tadah expand: " + what);
}

/* The values of @p key as the run gives them, or @p defaults. */
std::vector<std::string> tokens(const core::Context &c, const std::string &key,
                                const std::vector<std::string> &defaults) {
  if (!c.has_stored(key)) return defaults;
  std::vector<std::string> out;
  for (std::size_t i = 0; i < c.size(key); ++i)
    out.push_back(*c.stored_value(key, i));
  return out;
}

double number(const std::string &key, const std::vector<std::string> &v,
              std::size_t i, const std::string &takes) {
  double x = 0.0;
  if (i >= v.size() || !core::parse_decimal_finite(v[i], x))
    bad(key + " " + core::concat(v) + ": " + key + " takes " + takes);
  return x;
}

std::string g3(double x) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.3g", x);
  return buf;
}

/* "phi    96   8.3e-06  1.7e-05  0.49   2.2e-04  8.3e-05  2.6" */
std::string curve_line(const ex::CurveFit &f) {
  char buf[160];
  std::snprintf(buf, sizeof buf,
                "  %-4s %5d   %9.3g %9.3g %6.3g   %9.3g %9.3g %6.3g",
                ex::curve_name(f.curve), f.n, f.value_error, f.value_target,
                f.value_error / f.value_target, f.derivative_error,
                f.derivative_target, f.derivative_error / f.derivative_target);
  return buf;
}

/* "    derivative error over its target at r from 2.15 to 2.31 A": where
 * the @p which error of @p f exceeds its target, from @p low to @p high
 * (F: densities). */
std::string over_line(const ex::CurveFit &f, const char *which, double low,
                      double high) {
  const bool radial = f.curve != ex::Curve::F;
  const std::string lo = g3(low), hi = g3(high);
  const std::string where =
      lo == hi ? (radial ? "r = " + lo + " A" : "density " + lo)
      : radial ? "r from " + lo + " to " + hi + " A"
               : "densities from " + lo + " to " + hi;
  return std::string("    ") + which + " error over its target at " + where +
         "\n";
}

}  // namespace

ex::Settings ExpandEngine::settings(const core::Context &c) {
  require_command_options(c, "EXPAND",
                          "its keys are EAM, OUTFILE, SCAN, MAXBASIS, "
                          "TOLERANCE, LATTICE and VERBOSE");
  if (!c.has_stored("EAM"))
    bad("no table: EAM <file> (--eam) names the setfl table to expand");
  ex::Settings s;
  {
    const auto v = tokens(c, "SCAN", {"0.75", "1.10"});
    const std::string takes = "<min> <max> with 0.1 <= min < max";
    s.scan_min = number("SCAN", v, 0, takes);
    s.scan_max = number("SCAN", v, 1, takes);
    if (v.size() != 2 || !(s.scan_min >= 0.1) || !(s.scan_min < s.scan_max))
      bad("SCAN " + core::concat(v) + ": SCAN takes " + takes);
  }
  {
    const auto v = tokens(c, "MAXBASIS", {"512"});
    const std::string takes = "a whole number from 8 to 4096";
    const double n = number("MAXBASIS", v, 0, takes);
    if (v.size() != 1 || n != std::floor(n) || n < ex::kMinBasis ||
        n > ex::kMaxBasis)
      bad("MAXBASIS " + core::concat(v) + ": MAXBASIS takes " + takes);
    s.maxbasis = static_cast<int>(n);
  }
  {
    const auto v = tokens(c, "TOLERANCE", {"1e-4", "1e-3"});
    const std::string takes =
        "<energy> <force>, an energy in eV/atom and a force in eV/A, each > 0";
    s.energy_tolerance = number("TOLERANCE", v, 0, takes);
    s.force_tolerance = number("TOLERANCE", v, 1, takes);
    if (v.size() != 2 || !(s.energy_tolerance > 0.0) ||
        !(s.force_tolerance > 0.0))
      bad("TOLERANCE " + core::concat(v) + ": TOLERANCE takes " + takes);
  }
  if (c.has_stored("LATTICE")) {
    const auto v = tokens(c, "LATTICE", {});
    const std::string takes =
        "<lattice> <a0>: fcc, bcc or hcp, and the lattice constant in A, > 0";
    std::string lat = v.empty() ? std::string() : core::to_lower(v[0]);
    const double a0 = number("LATTICE", v, 1, takes);
    if (v.size() != 2 || !models::eam_lattice::supported(lat) || !(a0 > 0.0))
      bad("LATTICE " + core::concat(v) + ": LATTICE takes " + takes);
    s.lattice = lat;
    s.a0 = a0;
  }
  return s;
}

void ExpandEngine::validate(const Task &task) {
  (void)settings(task.getContext());
}

int ExpandEngine::run(Task &task) {
  const core::Context &c = task.getContext();
  ex::Settings s = settings(c);
  const TrainingRecord record =
      training_record(task.getContext(), task.getKeyProvenance());
  const std::string path = c.get<std::string>("EAM");
  const std::string out = c.has_stored("OUTFILE")
                              ? c.get<std::string>("OUTFILE")
                              : std::string("pot.tadah");

  models::EAMSetflIO table;
  table.read_setfl(path, "EAM");
  table.build_splines();

  // The crystal: the header's, or LATTICE when the header gives none.
  const bool header = models::eam_lattice::supported(table.lattice()) &&
                      table.lattice_param() > 0.0;
  const std::string given = "'" + table.lattice_raw() + "' " +
                            format_roundtrip(table.lattice_param());
  if (!s.lattice.empty() && header)
    bad("the header of '" + path + "' gives the crystal " + given +
        ": LATTICE is read only for a table whose header gives none");
  if (s.lattice.empty()) {
    if (!header)
      bad("the header of '" + path + "' gives no crystal of fcc, bcc or hcp "
          "with a positive lattice constant (it gives " + given + "): "
          "LATTICE <fcc|bcc|hcp> <a0> gives the crystal of the scan");
    s.lattice = table.lattice();
    s.a0 = table.lattice_param();
  }

  const ex::Expansion expansion(table, s);
  const ex::Result res = expansion.run();
  const ex::Region &g = res.region;

  std::string element = table.element();
  TrainEngine::dumpPotFile(out, ex::potential(res, element), record);

  auto &log = core::Logger::instance();
  // The potential against TOLERANCE in its own terms: the energy per atom
  // over the scan, and the force on a displaced atom of the scan.
  std::string missed;
  if (res.scan_energy_error > s.energy_tolerance)
    missed += "its energy error per atom exceeds " +
              g3(1000.0 * s.energy_tolerance) + " meV/atom at " +
              (res.scan_energy_over_low == res.scan_energy_over_high
                   ? "a/a0 = " + g3(res.scan_energy_over_low)
                   : "a/a0 from " + g3(res.scan_energy_over_low) + " to " +
                         g3(res.scan_energy_over_high)) +
              " of the scan, whose bounds SCAN gives (largest " +
              g3(1000.0 * res.scan_energy_error) + " meV/atom)";
  if (res.scan_force_error > s.force_tolerance)
    missed += std::string(missed.empty() ? "" : ", and ") +
              "its largest force error on the scan, " +
              g3(1000.0 * res.scan_force_error) + " meV/A, exceeds " +
              g3(1000.0 * s.force_tolerance) + " meV/A";
  if (!missed.empty()) {
    // The targets of a function that no size up to MAXBASIS meets.
    std::string never;
    for (ex::Curve cv : {ex::Curve::Phi, ex::Curve::Rho, ex::Curve::F}) {
      const ex::CurveFit &f = res.curve(cv);
      const char *which =
          !f.value_met_by_some && !f.derivative_met_by_some
              ? "value and derivative targets"
          : !f.derivative_met_by_some ? "derivative target"
          : !f.value_met_by_some      ? "value target"
                                      : nullptr;
      if (which)
        never += std::string(never.empty() ? "" : ", ") + "the " + which +
                 " of " + ex::curve_name(cv);
    }
    log.log(core::LogLevel::WARNING,
            "tadah expand: the potential misses TOLERANCE: " + missed +
                " (MAXBASIS = " + std::to_string(s.maxbasis) +
                (never.empty() ? std::string()
                               : "; no size meets " + never) +
                "; a larger MAXBASIS can lower the errors)");
  }
  for (const ex::Check &k : res.checks)
    if (!k.held)
      log.log(core::LogLevel::WARNING,
              "tadah expand: a check of the shape fails: " + k.what);

  if (log.getLogLevel() >= core::LogLevel::WARNING) {
    std::ostream &os = std::cout;
    os << "tadah expand: " << path << ": " << element << ", " << g.lattice
       << " a0 = " << g3(g.a0) << " A, cutoff " << g3(g.rcut) << " A\n";
    os << "Errors on: phi and rho from r_min = " << g3(g.r_min)
       << " A to the cutoff; F from " << g3(g.rho_low) << " to "
       << g3(g.rho_check) << " (scan a/a0 " << g3(s.scan_min) << " to "
       << g3(s.scan_max) << ")\n";
    os << "  func     n       value    target  ratio  derivative"
          "    target  ratio\n";
    for (ex::Curve cv : {ex::Curve::Phi, ex::Curve::Rho, ex::Curve::F}) {
      const ex::CurveFit &f = res.curve(cv);
      os << curve_line(f) << "\n";
      if (f.value_error > f.value_target)
        os << over_line(f, "value", f.value_over_low, f.value_over_high);
      if (f.derivative_error > f.derivative_target)
        os << over_line(f, "derivative", f.derivative_over_low,
                        f.derivative_over_high);
    }
    os << "Scan: largest energy error " << g3(1000.0 * res.scan_energy_error)
       << " meV/atom, force error " << g3(1000.0 * res.scan_force_error)
       << " meV/A (one atom displaced), pressure error "
       << g3(res.scan_pressure_error) << " GPa\n";
    os << "Checks of the shape:\n";
    for (const ex::Check &k : res.checks)
      os << "  " << (k.held ? "held  " : "FAILED") << "  " << k.what << "\n";
    os << "Wrote " << out << "\n";
  }
  return EXIT_SUCCESS;
}

}  // namespace engines
}  // namespace mlip
}  // namespace tadah
