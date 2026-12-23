// SPDX-License-Identifier: LGPL-2.1-or-later
// test_dimer_energy_only.cpp
//
// Outside LAMMPS a DIMER potential gives the energy alone: its evaluation
// computes no force descriptor. `tadah predict -F` and `-S`, and a fit or
// a nested fit with FORCE true or STRESS true, are refused with a message
// that names DIMER and the request; pair_style tadah gives the forces and
// stresses.

#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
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
            ("tadah_dimer_energy_" + stem + "_" + std::to_string(::getpid()))),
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
  r.text = what + "\n" + slurp("cli.stderr") + "\n" + slurp("cli.stdout");
  return r;
}

bool contains(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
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

/* Two N2 molecules at the bond length of Tadah!N2, 1.1014 A, in a 30 A
 * cell: no periodic image within its cutoff less the bond length. */
const char *const kN2Cif =
    "data_n2\n"
    "_cell_length_a 30.0\n_cell_length_b 30.0\n_cell_length_c 30.0\n"
    "_cell_angle_alpha 90\n_cell_angle_beta 90\n_cell_angle_gamma 90\n"
    "_symmetry_space_group_name_H-M P1\n"
    "loop_\n_atom_site_type_symbol\n_atom_site_label\n"
    "_atom_site_fract_x\n_atom_site_fract_y\n_atom_site_fract_z\n"
    "N N1 0.32273510700000 0.32273510700000 0.32273510700000\n"
    "N N2 0.34393155966667 0.34393155966667 0.34393155966667\n"
    "N N3 0.45084320366667 0.35582346300000 0.32167061466667\n"
    "N N4 0.47582346300000 0.33084320366667 0.33166271866667\n";

/* The refusal of the forces or stresses of a DIMER potential that
 * @p request asks for. */
std::string refusal(const std::string &request) {
  return request + ": outside LAMMPS a DIMER potential gives the energy "
         "alone. In LAMMPS, pair_style tadah gives its forces and stresses.";
}

/* A dataset entry of two N2 molecules along z, molecule 2 @p sep A from
 * molecule 1 along x, in a 40 A cell; reference forces of 0.1 eV/A along
 * x and a stress tensor. */
std::string n2_entry(const std::string &label, double sep, double energy) {
  std::ostringstream s;
  s << label << "\n1 1 1\n" << energy
    << "\n40 0 0\n0 40 0\n0 0 40\n"
       "0.001 0 0\n0 0.001 0\n0 0 0.001\n";
  for (int a = 0; a < 4; ++a)
    s << "N " << 10.0 + sep * (a / 2) << " 10 "
      << (a % 2 ? 10.5507 : 9.4493) << " " << (a < 2 ? 0.1 : -0.1)
      << " 0 0\n";
  return s.str() + "\n";
}

/* A DIMER configuration of two-body descriptors, with the lines
 * @p objective in the OBJECTIVE block of STAGE1 and @p run directly in
 * FITMODE. */
std::string dimer_config(const std::string &objective,
                         const std::string &run = "") {
  return std::string(
             "ATOM N\nBIAS false\nINIT2B true\nINITMB false\n"
             "TYPE2B D2_Blip5 2 2 * *\nCGRID2B 2.0 3.5\nSGRID2B 0.8 0.5\n"
             "RCTYPE2B Cut_PT\nRCUT2B 8.0\nDIMER true 1.1014 false\n"
             "NORM false\nMODEL M_BLR BF_Linear\n"
             "FITMODE\n") +
         run +
         "    DATA\n"
         "        ID      train\n"
         "        DBFILE  train.tadah\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        TRAINING  train\n"
         "        OBJECTIVE\n" +
         objective +
         "            LAMBDA  0\n"
         "        ENDOBJECTIVE\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* Pins: `tadah predict` with the published Tadah!N2 on one pair of
 * molecules refuses -F, -S and both, before it writes a file, with a
 * message that names DIMER and the options; without them it writes the
 * energy, -2.2695e-3 eV/atom, as pair_style tadah gives it.
 * Before the fix: -F -S exited 0 and wrote 12 force rows and 6 stress
 * rows of 0, where pair_style tadah gives forces of about 1.5 eV/A. */
TEST_CASE("Subcommand: predict with a DIMER potential refuses -F and -S",
          "[TadahCLI][exit-status][predict][dimer]") {
  ScratchCwd cwd("predict");
  std::filesystem::copy_file(std::string(TADAH_PUBLISHED_MLIPS_DIR) +
                                 "/tadah.n2", "tadah.n2");
  std::ofstream("n2.cif") << kN2Cif;
  const std::vector<std::string> base{"tadah", "predict", "-p", "tadah.n2",
                                      "-s", "n2.cif", "-o", "e.pred",
                                      "f.pred", "s.pred"};
  struct Case {
    std::vector<std::string> options;
    std::string request;
  };
  const std::vector<Case> cases = {
      {{"-F", "-S"}, "tadah predict -F (--force) and -S (--stress)"},
      {{"-F"}, "tadah predict -F (--force)"},
      {{"--stress"}, "tadah predict -S (--stress)"}};
  for (const Case &c : cases) {
    INFO(c.request);
    std::vector<std::string> args = base;
    args.insert(args.end(), c.options.begin(), c.options.end());
    const CliRun r = run_tadah(args);
    INFO("status " << r.status << "\n" << r.text);
    CHECK(r.status == 1);
    CHECK(contains(r.text, refusal(c.request)));
    for (const char *file : {"e.pred", "f.pred", "s.pred"})
      CHECK_FALSE(std::filesystem::exists(file));
  }

  const CliRun e = run_tadah(base);
  INFO("energy alone: status " << e.status << "\n" << e.text);
  REQUIRE(e.status == 0);
  const std::vector<double> energy = predicted_values("e.pred");
  REQUIRE(energy.size() == 1u);
  CHECK(energy[0] == Approx(-2.2695e-3).epsilon(1e-4));
}

/* Pins: `tadah analysis descriptor` with the published Tadah!N2 on one
 * pair of molecules refuses -F, before it writes a file, with a message
 * that names DIMER and the option; without it it writes the descriptors.
 * Before the fix: -F exited 0 and wrote force descriptors of 0. */
TEST_CASE("Subcommand: analysis descriptor with a DIMER potential refuses -F",
          "[TadahCLI][exit-status][analysis][dimer]") {
  ScratchCwd cwd("descriptor");
  std::filesystem::copy_file(std::string(TADAH_PUBLISHED_MLIPS_DIR) +
                                 "/tadah.n2", "tadah.n2");
  std::ofstream("n2.cif") << kN2Cif;
  const std::vector<std::string> base{"tadah", "analysis", "descriptor",
                                      "-p", "tadah.n2", "-s", "n2.cif",
                                      "-o", "d.txt"};
  std::vector<std::string> args = base;
  args.push_back("-F");
  const CliRun r = run_tadah(args);
  INFO("-F: status " << r.status << "\n" << r.text);
  CHECK(r.status == 1);
  CHECK(contains(r.text, refusal("tadah analysis descriptor -F (--force)")));
  CHECK_FALSE(std::filesystem::exists("d.txt"));

  const CliRun e = run_tadah(base);
  INFO("without -F: status " << e.status << "\n" << e.text);
  CHECK(e.status == 0);
  CHECK(std::filesystem::exists("d.txt"));
}

/* Pins: `tadah train` of a DIMER configuration with FORCE true, STRESS true
 * or both in the OBJECTIVE block of STAGE1, and its dry run, are refused
 * before the fit with a message that names DIMER and the keys, and write no
 * potential; with FORCE false and STRESS false the same data are fitted.
 * Before the fix: the fit with FORCE true exited 0, and its balance table
 * counted no force row (n 0), with an RMSE equal to the reference forces. */
TEST_CASE("Subcommand: train of a DIMER configuration refuses FORCE true and "
          "STRESS true before the fit",
          "[TadahCLI][exit-status][train][dimer]") {
  ScratchCwd cwd("train");
  std::ofstream("train.tadah") << n2_entry("pair a", 3.5, -0.0074)
                               << n2_entry("pair b", 4.0, -0.0062)
                               << n2_entry("pair c", 4.5, -0.0050);
  struct Case {
    std::string objective, request;
  };
  const std::vector<Case> cases = {
      {"            FORCE   true\n", "FORCE true"},
      {"            STRESS  true\n", "STRESS true"},
      {"            FORCE   true\n            STRESS  true\n",
       "FORCE true and STRESS true"}};
  for (const Case &c : cases) {
    INFO(c.request);
    std::ofstream("config.train") << dimer_config(c.objective);
    for (const bool dry : {false, true}) {
      INFO("dry run: " << dry);
      std::vector<std::string> args{"tadah", "train", "-c", "config.train",
                                    "-o", "pot.tadah"};
      if (dry) args.push_back("--dry-run");
      const CliRun r = run_tadah(args);
      INFO("status " << r.status << "\n" << r.text);
      CHECK(r.status == 1);
      CHECK(contains(r.text, refusal(c.request)));
      CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    }
  }

  std::ofstream("config.train") << dimer_config(
      "            FORCE   false\n            STRESS  false\n");
  const CliRun r = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                              "pot.tadah"});
  INFO("energies alone: status " << r.status << "\n" << r.text);
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("pot.tadah"));
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: a nested fit of a DIMER configuration with FORCE true in STAGE1,
 * or with PC_FRMSE or PC_SRMSE_GPA, by which its validation predicts the
 * forces or the stresses, and its dry run, are refused before the first
 * evaluation, with a message that names DIMER and the request, and write
 * no potential; with neither the same nested fit runs.
 * Before the fix: each evaluation fitted the energies alone, its force
 * rows counted as zero, and validation compared forces and stresses of 0
 * with the reference ones; every run exited 0. */
TEST_CASE("Subcommand: a nested fit of a DIMER configuration refuses forces "
          "and stresses before the first evaluation",
          "[TadahCLI][exit-status][train][nfp][dimer]") {
  ScratchCwd cwd("nested");
  std::ofstream("train.tadah") << n2_entry("pair a", 3.5, -0.0074)
                               << n2_entry("pair b", 4.0, -0.0062)
                               << n2_entry("pair c", 4.5, -0.0050);
  std::ofstream("val.tadah") << n2_entry("pair d", 3.8, -0.0068)
                             << n2_entry("pair e", 4.2, -0.0058);
  /* The nested fit with @p objective1 in the OBJECTIVE block of STAGE1 and
   * @p objective2 in that of STAGE2. */
  auto nested = [](const std::string &objective1,
                   const std::string &objective2) {
    std::string config = dimer_config(objective1,
                                      "    STRATEGY  NFP\n"
                                      "    DATA\n"
                                      "        ID      val\n"
                                      "        DBFILE  val.tadah\n"
                                      "    ENDDATA\n");
    config.insert(config.find("ENDFITMODE\n"),
                  "    STAGE2\n"
                  "        VALIDATION  val\n"
                  "        FIT  RCUT2B (1) 7.0 8.0\n"
                  "        OBJECTIVE\n"
                  "            PC_ERMSE  0 1\n" +
                      objective2 +
                      "        ENDOBJECTIVE\n"
                      "        SOLVER\n"
                      "            LIB    TADAH\n"
                      "            ALGO   GRID\n"
                      "            PARAM  GRID_POINTS 2\n"
                      "        ENDSOLVER\n"
                      "    ENDSTAGE2\n");
    return config;
  };
  struct Case {
    std::string objective1, objective2, request;
  };
  const std::vector<Case> cases = {
      {"            FORCE   true\n", "", "FORCE true"},
      {"", "            PC_FRMSE  0 1\n", "PC_FRMSE"},
      {"", "            PC_SRMSE_GPA  0 1\n", "PC_SRMSE_GPA"},
      // Two lines joined from parts: no literal of this file reads as a
      // target file.
      {"",
       std::string("            PC_FRMSE  0 1\n") +
           "            PC_SRMSE_GPA  0 1\n",
       "PC_FRMSE and PC_SRMSE_GPA"}};
  for (const Case &c : cases) {
    INFO(c.request);
    std::ofstream("nested.train") << nested(c.objective1, c.objective2);
    for (const bool dry : {false, true}) {
      INFO("dry run: " << dry);
      std::vector<std::string> args{"tadah", "train", "-c", "nested.train",
                                    "-o", "pot.tadah"};
      if (dry) args.push_back("--dry-run");
      const CliRun r = run_tadah(args);
      INFO("status " << r.status << "\n" << r.text);
      CHECK(r.status == 1);
      CHECK(contains(r.text, refusal(c.request)));
      CHECK_FALSE(std::filesystem::exists("pot.tadah"));
    }
  }

  std::ofstream("nested.train") << nested("", "");
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train", "-o",
                              "pot.tadah"});
  INFO("energies alone: status " << r.status << "\n" << r.text);
  CHECK(r.status == 0);
  CHECK(std::filesystem::exists("pot.tadah"));
}
#endif
