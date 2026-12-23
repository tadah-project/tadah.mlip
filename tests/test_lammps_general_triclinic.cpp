// SPDX-License-Identifier: LGPL-2.1-or-later
// test_lammps_general_triclinic.cpp
//
// `tadah data write -f lammps` writes each cell as a LAMMPS general
// triclinic box, in the orientation of the dataset. LAMMPS rotates a cell
// that is not in its own orientation (the first vector along +x, the second
// in the xy-plane with a positive y component), with its atoms: the energy
// and the pressure stay, and the positions, forces and pressure tensor that
// it writes are in the rotated frame. A dump writes the positions and
// forces in the frame of the dataset with `dump_modify <ID>
// triclinic/general yes`; the pressure tensor that the thermo output prints
// is in the frame of the dataset with `thermo_modify triclinic/general yes`
// in LAMMPS releases from 30 Sep 2026 on, and stays rotated, also with that
// line, in earlier releases. The help of tadah data write says so, and the
// page LAMMPS (docs/source/lammps.rst, section lammps_compare_predict, and
// the lines of its code block); the LAMMPS case runs the lines of the page,
// as they stand there, on a rotated and sheared cell and compares what
// LAMMPS writes with `tadah predict` on the same dataset, in the frame that
// the page gives for the LAMMPS release it runs.
//
// The LAMMPS case needs pair_style tadah, so a build without
// TADAH_ENABLE_SOLVERS skips it.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#include <tadah.mlip/cli/tadah_cli.h>

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>

#include <atom.h>
#include <domain.h>
#include <force.h>
#include <input.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

/* A scratch working directory for the runs, removed with its files. */
struct ScratchCwd {
  std::filesystem::path dir, old;
  explicit ScratchCwd(const std::string &stem)
      : dir(std::filesystem::temp_directory_path() /
            ("tadah_general_triclinic_" + stem + "_" +
             std::to_string(::getpid()))),
        old(std::filesystem::current_path()) {
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::filesystem::current_path(dir);
  }
  ~ScratchCwd() {
    std::error_code ec;
    std::filesystem::current_path(old, ec);
    std::filesystem::remove_all(dir, ec);
  }
  ScratchCwd(const ScratchCwd &) = delete;
  ScratchCwd &operator=(const ScratchCwd &) = delete;
};

std::string slurp(const std::string &path) {
  std::ifstream in(path);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

/* Redirects file descriptors 1 and 2 to the files <stem>.stdout and
 * <stem>.stderr of the working directory while it lives. */
struct CaptureFds {
  int saved_out = -1, saved_err = -1;
  explicit CaptureFds(const std::string &stem) {
    flush_all();
    saved_out = ::dup(STDOUT_FILENO);
    saved_err = ::dup(STDERR_FILENO);
    const int fo = ::open((stem + ".stdout").c_str(),
                          O_WRONLY | O_CREAT | O_TRUNC, 0644);
    const int fe = ::open((stem + ".stderr").c_str(),
                          O_WRONLY | O_CREAT | O_TRUNC, 0644);
    REQUIRE(saved_out >= 0);
    REQUIRE(saved_err >= 0);
    REQUIRE(fo >= 0);
    REQUIRE(fe >= 0);
    ::dup2(fo, STDOUT_FILENO);
    ::dup2(fe, STDERR_FILENO);
    ::close(fo);
    ::close(fe);
  }
  ~CaptureFds() {
    flush_all();
    ::dup2(saved_out, STDOUT_FILENO);
    ::dup2(saved_err, STDERR_FILENO);
    ::close(saved_out);
    ::close(saved_err);
  }
  static void flush_all() {
    std::cout.flush();
    std::cerr.flush();
    std::fflush(stdout);
    std::fflush(stderr);
  }
  CaptureFds(const CaptureFds &) = delete;
  CaptureFds &operator=(const CaptureFds &) = delete;
};

struct CliRun {
  int status = 0;
  std::string out;   // standard output
  std::string text;  // the escaped exception, standard error and output
};

/* Runs `tadah <args...>` in process, in the working directory. main() maps
 * an escaping exception to status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::string what;
  {
    CaptureFds cap("cli");
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      what = e.what();
    }
  }
  r.out = slurp("cli.stdout");
  r.text = what + "\n" + slurp("cli.stderr") + "\n" + r.out;
  return r;
}

bool has_line(const std::string &text, const std::string &line) {
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) {
    const std::size_t a = l.find_first_not_of(' ');
    if (a != std::string::npos && l.substr(a) == line) return true;
  }
  return false;
}

}  // namespace

/* Pins: `tadah data write -h` gives the LAMMPS line that makes a dump
 * write the positions and forces of a general triclinic cell in the frame
 * of the dataset, on a line of its own: "dump_modify <ID>
 * triclinic/general yes"; and it names no thermo_modify line, which leaves
 * the printed pressure tensor rotated (the LAMMPS case below).
 * Before the fix: fails; the help gave the format ("lammps: LAMMPS data
 * file") and the numbering of the atom types, not the rotation. */
TEST_CASE("tadah data write -h names the LAMMPS line that writes a dump of "
          "a general triclinic cell in the frame of the dataset",
          "[TadahCLI][command_fields][lammps_export]") {
  const ScratchCwd cwd("help");
  const CliRun r = run_tadah({"tadah", "data", "write", "-h"});
  INFO(r.text);
  CHECK(r.status == 0);
  CHECK(has_line(r.out, "dump_modify <ID> triclinic/general yes"));
  CHECK(r.out.find("thermo_modify") == std::string::npos);
}

#ifdef TADAH_ENABLE_SOLVERS
namespace {

const std::string kDocsSourceDir = TADAH_DOCS_SOURCE_DIR;
const std::string kQuickstartDir = TADAH_QUICKSTART_DIR;

/* The numeric version (LAMMPS::num_ver) of the LAMMPS release of 30 Sep
 * 2026, the first that prints the pressure tensor in the frame of the
 * dataset with `thermo_modify triclinic/general yes`; earlier releases
 * print it rotated (the page LAMMPS). */
constexpr int kThermoGeneralFrom = 20260930;

using Vec3 = std::array<double, 3>;
using Mat3 = std::array<Vec3, 3>;  // rows

std::vector<std::string> tokens_of(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string t; in >> t;) out.push_back(t);
  return out;
}

std::string num(double v) {
  std::ostringstream o;
  o << std::setprecision(17) << v;
  return o.str();
}

Vec3 times(const Mat3 &m, const Vec3 &v) {
  Vec3 out{};
  for (int i = 0; i < 3; ++i)
    for (int k = 0; k < 3; ++k) out[i] += m[i][k] * v[k];
  return out;
}

Mat3 times(const Mat3 &a, const Mat3 &b) {
  Mat3 out{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 3; ++k) out[i][j] += a[i][k] * b[k][j];
  return out;
}

Mat3 transpose(const Mat3 &m) {
  Mat3 out{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) out[i][j] = m[j][i];
  return out;
}

/* A rotation by @p angle (radians) about the axis @p axis (0: x, 1: y,
 * 2: z). */
Mat3 rotation(int axis, double angle) {
  const double c = std::cos(angle), s = std::sin(angle);
  const int i = (axis + 1) % 3, j = (axis + 2) % 3;
  Mat3 m{};
  m[axis][axis] = 1.0;
  m[i][i] = c;
  m[i][j] = -s;
  m[j][i] = s;
  m[j][j] = c;
  return m;
}

struct Cell {
  Mat3 rows;                // lattice vectors, Å
  std::vector<Vec3> atoms;  // positions, Å
};

/* Sixteen Ta atoms of a 2x2x2 bcc supercell (a = 3.3 Å), each moved off
 * its site, in a sheared cell turned by rotations about z, y and x: its
 * first vector is far from x and its second from the xy-plane, so LAMMPS
 * rotates it. Every fractional coordinate is in [0.03, 0.82], inside the
 * cell. */
Cell rotated_sheared_cell() {
  const Mat3 sheared = {Vec3{6.60, 0.0, 0.0}, Vec3{0.45, 6.50, 0.0},
                        Vec3{-0.35, 0.40, 6.70}};
  const double deg = std::acos(-1.0) / 180.0;
  const Mat3 turn = times(rotation(2, 25 * deg),
                          times(rotation(1, -40 * deg), rotation(0, 15 * deg)));
  Cell cell;
  for (int i = 0; i < 3; ++i) cell.rows[i] = times(turn, sheared[i]);
  int n = 0;
  for (int x = 0; x < 2; ++x)
    for (int y = 0; y < 2; ++y)
      for (int z = 0; z < 2; ++z)
        for (int b = 0; b < 2; ++b, ++n) {
          const Vec3 site = {(x + 0.5 * b) / 2, (y + 0.5 * b) / 2,
                             (z + 0.5 * b) / 2};
          Vec3 r{};
          for (int k = 0; k < 3; ++k) {
            const double f =
                site[k] + 0.05 + 0.02 * std::sin(1.7 * n + 0.9 * k);
            for (int c = 0; c < 3; ++c) r[c] += f * cell.rows[k][c];
          }
          cell.atoms.push_back(r);
        }
  return cell;
}

/* @p cell as a Tadah! dataset of one structure, every number exact. */
std::string dataset_of(const Cell &cell) {
  std::ostringstream s;
  s << std::setprecision(17) << "rotated_sheared\n1 1 1\n0\n";
  for (const Vec3 &v : cell.rows)
    s << v[0] << " " << v[1] << " " << v[2] << "\n";
  s << "0 0 0\n0 0 0\n0 0 0\n";
  for (const Vec3 &r : cell.atoms)
    s << "Ta " << r[0] << " " << r[1] << " " << r[2] << " 0 0 0\n";
  return s.str() + "\n";
}

/* The predicted values of the prediction file @p file (third column). */
std::vector<double> predicted_values(const std::string &file) {
  std::ifstream in(file);
  std::vector<double> out;
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    double index, truth, pred;
    if (ls >> index >> truth >> pred) out.push_back(pred);
  }
  return out;
}

/* The lines of the code block of the section @p label of the page
 * @p page: the indented lines after the first `.. code-block::` that
 * follows the label, without their indentation. */
std::vector<std::string> page_block(const std::string &page,
                                    const std::string &label) {
  std::ifstream in(page);
  REQUIRE(in.is_open());
  std::vector<std::string> block;
  bool in_section = false, in_block = false;
  for (std::string line; std::getline(in, line);) {
    if (!in_section) {
      in_section = line == ".. _" + label + ":";
      continue;
    }
    if (!in_block) {
      in_block = line.rfind(".. code-block::", 0) == 0;
      continue;
    }
    if (line.find_first_not_of(' ') == std::string::npos) {
      if (!block.empty()) break;
      continue;
    }
    if (line[0] != ' ') break;
    block.push_back(line.substr(line.find_first_not_of(' ')));
  }
  return block;
}

/* What LAMMPS gives for the data file @p data with the potential
 * @p potential and the lines @p lines after `pair_coeff`, then `run 0`
 * (every number written with 17 significant digits): the columns of the
 * thermo line that it prints, by the names of its header (`PotEng`,
 * `Pxx`, ...), and the columns of the atoms of the dump @p dump_id by name
 * (`id fx ...`), by atom ID. */
struct LammpsRun {
  std::string error;
  int version = 0;  // LAMMPS's numeric version, YYYYMMDD (num_ver)
  Mat3 g2r{};  // LAMMPS's rotation from the cell's frame to its own
  double nktv2p = 0;  // LAMMPS's pressure unit, in eV/Å^3
  std::map<std::string, double> printed;
  std::map<std::string, std::vector<double>> dump;  // column: by ID - 1
};

LammpsRun run_lammps(const std::string &data, const std::string &potential,
                     const std::vector<std::string> &lines,
                     const std::string &dump_id,
                     const std::string &dump_file,
                     const std::vector<std::string> &thermo) {
  LammpsRun out;
  LammpsRunner runner;
  const std::string log_file = "log." + dump_file;
  auto lmp = runner.create_instance(
      {"lmp", "-log", log_file, "-screen", "none", "-nocite"});
  REQUIRE(lmp != nullptr);
  std::vector<std::string> script = {
      "units metal", "atom_style atomic", "boundary p p p",
      "read_data " + data, "pair_style tadah",
      "pair_coeff * * \"" + potential + "\" Ta"};
  script.insert(script.end(), lines.begin(), lines.end());
  script.insert(script.end(), thermo.begin(), thermo.end());
  script.push_back("dump_modify " + dump_id + " format float %.17g");
  script.push_back("thermo_modify format float %.17g");
  script.push_back("run 0");
  for (const std::string &line : script) {
    try {
      lmp->input->one(line);
    } catch (const std::exception &e) {
      out.error = "'" + line + "': " + e.what();
      return out;
    }
  }
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) out.g2r[i][j] = lmp->domain->rotate_g2r[i][j];
  out.nktv2p = lmp->force->nktv2p;
  out.version = lmp->num_ver;
  const auto natoms = static_cast<std::size_t>(lmp->atom->natoms);
  lmp.reset();  // closes the dump file and the log

  /* The thermo line of `run 0`: the line after the header, which starts
   * with Step. */
  {
    std::ifstream log(log_file);
    REQUIRE(log.is_open());
    std::vector<std::string> header, values;
    for (std::string line; std::getline(log, line);) {
      const std::vector<std::string> t = tokens_of(line);
      if (t.empty() || t[0] != "Step") continue;
      header = t;
      REQUIRE(std::getline(log, line));
      values = tokens_of(line);
      break;
    }
    REQUIRE(!header.empty());
    REQUIRE(values.size() == header.size());
    for (std::size_t c = 0; c < header.size(); ++c)
      out.printed[header[c]] = std::stod(values[c]);
  }

  std::ifstream in(dump_file);
  REQUIRE(in.is_open());
  std::vector<std::string> columns;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("ITEM: ATOMS", 0) != 0) continue;
    columns = tokens_of(line.substr(11));
    break;
  }
  REQUIRE(!columns.empty());
  for (const std::string &c : columns) out.dump[c].assign(natoms, 0.0);
  for (std::size_t n = 0; n < natoms; ++n) {
    std::string line;
    REQUIRE(std::getline(in, line));
    const std::vector<std::string> t = tokens_of(line);
    REQUIRE(t.size() == columns.size());
    const auto id = std::stoul(t[std::find(columns.begin(), columns.end(),
                                           "id") - columns.begin()]);
    REQUIRE(id >= 1);
    REQUIRE(id <= natoms);
    for (std::size_t c = 0; c < columns.size(); ++c)
      out.dump[columns[c]][id - 1] = std::stod(t[c]);
  }
  return out;
}

}  // namespace
#endif

/* Pins: a rotated and sheared Ta cell of 16 atoms, written by `tadah data
 * write -f lammps` and run (`run 0`) in an in-process LAMMPS with the Quick
 * Start potential, the lines of the page LAMMPS (section
 * lammps_compare_predict: a dump of id, x, y, z, fx, fy, fz and its
 * dump_modify triclinic/general yes) and the thermo lines
 * `thermo_style custom step pe press pxx pyy pzz pxy pxz pyz` and
 * `thermo_modify triclinic/general yes`, compared with what `tadah predict
 * -F -S` gives for the dataset:
 *   - the forces of the dump are the predicted ones to 1e-8 eV/Å (max |F|
 *     above 0.1 eV/Å), its positions those of the dataset to 1e-9 Å;
 *   - the printed energy (PotEng) is the predicted one to 1e-8 eV, the
 *     printed pressure (Press) -1/3 times the trace of the predicted stress
 *     to 1e-9 eV/Å^3 (converted by LAMMPS's nktv2p);
 *   - the printed pressure tensor (Pxx to Pyz) is -1 times the predicted
 *     stress, to 1e-9 eV/Å^3, in the frame that the page gives for the
 *     LAMMPS release (its num_ver): in the frame of the dataset from the
 *     release of 30 Sep 2026 on, rotated by LAMMPS's rotation before it;
 *     it differs from the tensor in the other frame by more than
 *     1e-3 eV/Å^3.
 * LAMMPS rotates this cell (its rotation is at least 0.1 from the identity
 * in some entry). The same run without the two triclinic/general lines
 * prints the same energy and pressure, and the pressure tensor rotated (to
 * the same tolerances, in every release); its dump has the forces and
 * positions rotated by that rotation (to the same tolerances), forces that
 * differ from the predicted ones by more than 0.1 eV/Å.
 * Before the fix: fails; the page LAMMPS has no section
 * lammps_compare_predict, and against the release of 30 Sep 2026 the case
 * expected the rotated tensor in the run with the lines. */
TEST_CASE("lammps: a rotated cell written by tadah data write gives the "
          "forces of tadah predict with the lines of the page LAMMPS, and "
          "its printed pressure tensor is in the frame that the page gives "
          "for the LAMMPS release",
          "[lammps][lammps_export]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  const std::vector<std::string> page =
      page_block(kDocsSourceDir + "/lammps.rst", "lammps_compare_predict");
  std::string page_text;
  for (const std::string &l : page) page_text += l + "\n";
  INFO("the lines of the page:\n" << page_text);
  /* The dump of the page: its ID and its file, and its dump_modify line. */
  std::string dump_id, dump_file;
  bool dump_general = false;
  std::vector<std::string> without;  // the lines without triclinic/general
  for (const std::string &line : page) {
    const std::vector<std::string> t = tokens_of(line);
    REQUIRE(!t.empty());
    if (t[0] == "dump") {
      REQUIRE(t.size() > 5);
      dump_id = t[1];
      dump_file = t[5];
    }
    if (t[0] == "dump_modify" && t.size() == 4 && t[1] == dump_id &&
        t[2] == "triclinic/general" && t[3] == "yes")
      dump_general = true;
    if (line.find("triclinic/general") == std::string::npos)
      without.push_back(line);
  }
  REQUIRE(!dump_id.empty());
  REQUIRE(dump_general);
  REQUIRE(without.size() + 1 == page.size());
  const std::string thermo_style =
      "thermo_style custom step pe press pxx pyy pzz pxy pxz pyz";

  const ScratchCwd cwd("lammps");
  const Cell cell = rotated_sheared_cell();
  const std::size_t natoms = cell.atoms.size();
  {
    std::ofstream db("cell.tadah");
    db << dataset_of(cell);
  }
  const std::string potential = kQuickstartDir + "/pot.tadah";
  const CliRun w = run_tadah({"tadah", "data", "write", "-d", "cell.tadah",
                              "-i", "1", "-o", "cell.data", "-f", "lammps"});
  INFO("tadah data write:\n" << w.text);
  REQUIRE(w.status == 0);
  const CliRun p = run_tadah({"tadah", "predict", "-p", potential, "-d",
                              "cell.tadah", "-F", "-S", "-o", "energy.dat",
                              "force.dat", "stress.dat"});
  INFO("tadah predict:\n" << p.text);
  REQUIRE(p.status == 0);
  const std::vector<double> e_atom = predicted_values("energy.dat");
  const std::vector<double> f = predicted_values("force.dat");
  const std::vector<double> s6 = predicted_values("stress.dat");
  REQUIRE(e_atom.size() == 1);
  REQUIRE(f.size() == 3 * natoms);
  REQUIRE(s6.size() == 6);  // xx, xy, xz, yy, yz, zz
  const Mat3 stress = {Vec3{s6[0], s6[1], s6[2]}, Vec3{s6[1], s6[3], s6[4]},
                       Vec3{s6[2], s6[4], s6[5]}};
  const double energy = e_atom[0] * static_cast<double>(natoms);

  const LammpsRun with =
      run_lammps("cell.data", potential, page, dump_id, dump_file,
                 {thermo_style, "thermo_modify triclinic/general yes"});
  REQUIRE(with.error.empty());
  const LammpsRun plain = run_lammps("cell.data", potential, without,
                                     dump_id, dump_file, {thermo_style});
  REQUIRE(plain.error.empty());
  for (const char *c : {"id", "x", "y", "z", "fx", "fy", "fz"}) {
    INFO("dump column " << c);
    REQUIRE(with.dump.count(c) == 1);
    REQUIRE(plain.dump.count(c) == 1);
  }
  for (const char *c :
       {"PotEng", "Press", "Pxx", "Pyy", "Pzz", "Pxy", "Pxz", "Pyz"}) {
    INFO("thermo column " << c);
    REQUIRE(with.printed.count(c) == 1);
    REQUIRE(plain.printed.count(c) == 1);
  }

  /* LAMMPS rotates the cell. */
  double turn = 0;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      turn = std::max(turn, std::fabs(with.g2r[i][j] - (i == j ? 1.0 : 0.0)));
  CHECK(turn > 0.1);

  /* What `tadah predict` gives and the dataset holds, in the cell's frame
   * (general) and rotated as LAMMPS rotates the cell (restricted). */
  const Mat3 &g2r = with.g2r;
  const double nktv2p = with.nktv2p;
  Mat3 pressure_general{}, pressure_restricted{};
  {
    const Mat3 rotated = times(g2r, times(stress, transpose(g2r)));
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) {
        pressure_general[i][j] = -stress[i][j];
        pressure_restricted[i][j] = -rotated[i][j];
      }
  }
  const double press =
      -(stress[0][0] + stress[1][1] + stress[2][2]) / 3.0;

  /* The frame of the pressure tensor that the run with the lines prints:
   * the page's for the LAMMPS release. */
  INFO("LAMMPS num_ver " << with.version);
  const bool thermo_general = with.version >= kThermoGeneralFrom;

  struct Expected {
    const LammpsRun &run;
    const char *name;
    bool general;         // the dump in the frame of the dataset
    bool tensor_general;  // the printed pressure tensor in that frame
  };
  double fmax = 0, fdiff_plain = 0;
  for (const Expected &x :
       {Expected{with, "with the triclinic/general lines", true,
                 thermo_general},
        Expected{plain, "without triclinic/general", false, false}}) {
    INFO(x.name);
    CHECK(std::fabs(x.run.printed.at("PotEng") - energy) < 1e-8);
    CHECK(std::fabs(x.run.printed.at("Press") / nktv2p - press) < 1e-9);
    const std::array<std::pair<const char *, std::pair<int, int>>, 6> keys = {
        {{"Pxx", {0, 0}}, {"Pyy", {1, 1}}, {"Pzz", {2, 2}},
         {"Pxy", {0, 1}}, {"Pxz", {0, 2}}, {"Pyz", {1, 2}}}};
    double pdiff_other = 0;  // from the tensor in the other frame
    for (const auto &[key, ij] : keys) {
      const double printed = x.run.printed.at(key) / nktv2p;
      const double rotated = pressure_restricted[ij.first][ij.second];
      const double dataset = pressure_general[ij.first][ij.second];
      INFO(key << ": printed " << num(printed) << ", rotated " << num(rotated)
               << ", in the frame of the dataset " << num(dataset));
      const double expected = x.tensor_general ? dataset : rotated;
      const double other = x.tensor_general ? rotated : dataset;
      CHECK(std::fabs(printed - expected) < 1e-9);
      pdiff_other = std::max(pdiff_other, std::fabs(printed - other));
    }
    CHECK(pdiff_other > 1e-3);
    for (std::size_t a = 0; a < natoms; ++a) {
      const Vec3 fp = {f[3 * a], f[3 * a + 1], f[3 * a + 2]};
      const Vec3 fe = x.general ? fp : times(g2r, fp);
      const Vec3 re = x.general ? cell.atoms[a] : times(g2r, cell.atoms[a]);
      const Vec3 fl = {x.run.dump.at("fx")[a], x.run.dump.at("fy")[a],
                       x.run.dump.at("fz")[a]};
      const Vec3 rl = {x.run.dump.at("x")[a], x.run.dump.at("y")[a],
                       x.run.dump.at("z")[a]};
      for (int k = 0; k < 3; ++k) {
        INFO("atom " << a + 1 << ", axis " << k << ": force LAMMPS "
                     << num(fl[k]) << ", expected " << num(fe[k])
                     << "; position LAMMPS " << num(rl[k]) << ", expected "
                     << num(re[k]));
        CHECK(std::fabs(fl[k] - fe[k]) < 1e-8);
        CHECK(std::fabs(rl[k] - re[k]) < 1e-9);
        fmax = std::max(fmax, std::fabs(fp[k]));
        if (!x.general)
          fdiff_plain = std::max(fdiff_plain, std::fabs(fl[k] - fp[k]));
      }
    }
  }
  CHECK(fmax > 0.1);
  CHECK(fdiff_plain > 0.1);
#endif
}
