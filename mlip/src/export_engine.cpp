// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/engines/export_engine.h>

#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/finite.h>
#include <tadah/core/logger.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/command_options.h>
#include <tadah/models/eam/eam_form.h>
#include <tadah/models/eam/eam_lattice.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace engines {

namespace {

namespace ee = models::eam_export;
namespace fs = std::filesystem;

[[noreturn]] void bad(const std::string &what) {
  throw std::runtime_error("tadah export: " + what);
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

int nodes(const core::Context &c, const std::string &key) {
  const auto v = tokens(c, key, {"10000"});
  const std::string takes = "a whole number from 5 to 2147483647";
  const double n = number(key, v, 0, takes);
  if (v.size() != 1 || n != std::floor(n) || n < 5 || n > 2147483647.0)
    bad(key + " " + core::concat(v) + ": " + key + " takes " + takes);
  return static_cast<int>(n);
}

std::string g4(double x) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.4g", x);
  return buf;
}

/* "  phi Ta-W           2.1e-10  r from 1.68 to 6.71 A" */
std::string error_line(const ee::CurveError &e, bool radial) {
  char buf[200];
  std::snprintf(buf, sizeof buf, "  %-18s %8.2e  %s from %s to %s%s",
                e.name.c_str(), e.rel, radial ? "r" : "density",
                g4(e.low).c_str(), g4(e.high).c_str(), radial ? " A" : "");
  std::string s = buf;
  if (!radial) {
    std::snprintf(buf, sizeof buf, "; below %s: %.2e", g4(e.low).c_str(),
                  e.head);
    s += buf;
  }
  return s;
}

}  // namespace

ee::Settings ExportEngine::settings(const core::Context &c) {
  require_command_options(c, "EXPORT",
                          "its keys are POTENTIAL, OUTFILE, STYLE, NR, NRHO, "
                          "RHOMAX, LATTICE and VERBOSE");
  ee::Settings s;
  {
    const auto v = tokens(c, "STYLE", {"alloy"});
    const std::string style = v.size() == 1 ? core::to_lower(v[0]) : "";
    if (style == "alloy")
      s.style = ee::Style::Alloy;
    else if (style == "fs")
      s.style = ee::Style::FS;
    else
      bad("STYLE " + core::concat(v) + ": STYLE takes alloy or fs");
  }
  s.nr = nodes(c, "NR");
  s.nrho = nodes(c, "NRHO");
  if (c.has_stored("RHOMAX")) {
    const auto v = tokens(c, "RHOMAX", {});
    const std::string takes = "a density > 0";
    const double x = number("RHOMAX", v, 0, takes);
    if (v.size() != 1 || !(x > 0.0))
      bad("RHOMAX " + core::concat(v) + ": RHOMAX takes " + takes);
    s.rhomax = x;
  }
  if (c.has_stored("LATTICE")) {
    const auto v = tokens(c, "LATTICE", {});
    const std::string takes =
        "<lattice> <a0>: fcc, bcc or hcp, and the lattice constant in A, > 0";
    const std::string lat = v.empty() ? std::string() : core::to_lower(v[0]);
    const double a0 = number("LATTICE", v, 1, takes);
    if (v.size() != 2 || !models::eam_lattice::supported(lat) || !(a0 > 0.0))
      bad("LATTICE " + core::concat(v) + ": LATTICE takes " + takes);
    s.lattice = lat;
    s.a0 = a0;
  }
  return s;
}

void ExportEngine::validate(const Task &task) {
  const core::Context &c = task.getContext();
  (void)settings(c);
  if (!c.has_stored("POTENTIAL"))
    bad("no potential: POTENTIAL <file> (-p) names the potential to write");
  if (!c.has_stored("OUTFILE"))
    bad("no file to write: OUTFILE <file> (-o) names it");
  const std::string in = c.get<std::string>("POTENTIAL");
  const std::string out = c.get<std::string>("OUTFILE");
  std::error_code ec;
  if (in == out || fs::equivalent(in, out, ec))
    bad("-o " + out + " names the potential that -p reads, which the "
        "command does not write over: -o names another file");
}

int ExportEngine::run(Task &task) {
  const core::Context &c = task.getContext();
  ee::Settings s = settings(c);
  const std::string path = c.get<std::string>("POTENTIAL");
  const std::string out = c.get<std::string>("OUTFILE");
  s.source = fs::path(path).filename().string();

  const core::Context potential = core::parse_potential_file(path);
  std::ostringstream text;
  ee::Report rep;
  std::vector<std::string> elements;
  try {
    const models::EamForm form(potential);
    rep = ee::write_setfl(form, s, text);
    elements = form.elements();
  } catch (const std::runtime_error &e) {
    bad(path + " cannot be written as an EAM file: " + e.what() +
        "; nothing is written");
  }
  {
    std::ofstream os(out);
    os << text.str();
    os.close();
    if (!os) bad("cannot write " + out);
  }

  if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING) {
    std::ostream &os = std::cout;
    os << "tadah export: wrote " << out << " for pair_style "
       << ee::style_name(s.style) << ", elements " << core::concat(elements)
       << "\n";
    os << "Grids: r from 0 to " << g4(rep.rc) << " A, " << rep.nr
       << " nodes; density from 0 to " << g4(rep.rhomax) << ", " << rep.nrho
       << " nodes\n";
    os << "Largest error of a derivative as LAMMPS interpolates it, "
          "relative to the largest derivative:\n";
    for (const auto &e : rep.phi) os << error_line(e, true) << "\n";
    for (const auto &e : rep.rho) os << error_line(e, true) << "\n";
    for (const auto &e : rep.F) os << error_line(e, false) << "\n";
  }
  return EXIT_SUCCESS;
}

}  // namespace engines
}  // namespace mlip
}  // namespace tadah
