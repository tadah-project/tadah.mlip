// SPDX-License-Identifier: LGPL-2.1-or-later
// The output of tadah train. Without -o a plain fit writes pot_single.tadah,
// over an older file of that name, and the record of the block names it; a
// configuration without a FITMODE block is refused before its output is
// looked at, and leaves the file as it was (the plain fit of such a
// configuration, which a program runs, refuses the output as below). A run
// whose output is a file that it reads
// -- the configuration, a file that a CONFIG line includes, a file that an
// included file includes, a dataset, a SETFL file -- is refused before a
// stage runs, naming the line that names the file and -o (and the line
// OUTFILE where the run reads it), and leaves the file byte for byte as it
// was, whatever path names it (./, absolute, a symbolic link). A dataset of
// a DATA block that no stage reads is left so too: the block is refused,
// whatever the output. An output file in a directory that does not exist is
// refused before a stage runs, by tadah train and by the plain fit of a
// configuration without a FITMODE block that a program runs, and nothing is
// written. The examples of tadah -h, a fit and the prediction of its
// potential, run as printed. Before the change: tadah
// train wrote pot.tadah, and wrote over the file it read (CONFIG pot.tadah
// with the default output); a fit into a directory that does not exist ran,
// then could not open the file.
#include "catch2/catch.hpp"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/training_record.h>

#include <cmath>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif

namespace {

namespace fs = std::filesystem;

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of unit 1, and tutorial/unit1/, the working directory of a case,
 * where the configurations name the data as ../../data/. Restored and
 * removed on exit. */
struct Unit1 {
  fs::path root, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_output_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "unit1");
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" / f,
                    root / "data" / f);
    fs::current_path(root / "tutorial" / "unit1");
  }
  ~Unit1() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files. main() maps an escaping exception to
 * status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fe, STDERR_FILENO);
  ::close(fo);
  ::close(fe);
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      r.what = e.what();
    }
  }
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  ::dup2(saved_out, STDOUT_FILENO);
  ::dup2(saved_err, STDERR_FILENO);
  ::close(saved_out);
  ::close(saved_err);
  r.out = slurp("run.stdout");
  r.err = slurp("run.stderr");
  return r;
}

/* The key line of @p key of the potential @p path; empty for none. */
std::string key_line(const std::string &path, const std::string &key) {
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (line.compare(0, key.size() + 1, key + " ") == 0)
      return line;
  return std::string();
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The FITMODE block of one DATA block of the training data of unit 1, with
 * the lines @p run directly in FITMODE: its DBFILE line is the third line
 * of the block. */
std::string fitmode(const std::string &run = "") {
  return "FITMODE\n" + run +
         "    DATA\n"
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
         "    ENDDATA\n"
         "ENDFITMODE\n";
}

/* unit1/config.train as the tutorial ships it: its DBFILE line is line 2. */
std::string unit1() {
  return slurp(fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1" /
               "config.train");
}

/* Runs tadah train with @p options and requires status 0. */
void train(std::vector<std::string> options) {
  std::vector<std::string> args{"tadah", "train", "-v", "0"};
  args.insert(args.end(), options.begin(), options.end());
  const CliRun r = run_tadah(args);
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The refusal of tadah train with @p options: what it prints after
 * "ERROR: ". Requires status 1, @p read byte for byte as it was, and no
 * pot_single.tadah written (when it is not @p read). */
std::string refusal(std::vector<std::string> options,
                    const std::string &read) {
  std::vector<std::string> args{"tadah", "train"};
  args.insert(args.end(), options.begin(), options.end());
  const std::string before = slurp(read);
  REQUIRE_FALSE(before.empty());
  const bool own = fs::exists("pot_single.tadah") &&
                   fs::equivalent("pot_single.tadah", read);
  if (!own)
    std::remove("pot_single.tadah");
  const CliRun r = run_tadah(args);
  CHECK(r.status == 1);
  CHECK(slurp(read) == before);
  if (!own)
    CHECK_FALSE(fs::exists("pot_single.tadah"));
  std::string text = r.what.empty() ? r.err : r.what;
  if (text.rfind("ERROR: ", 0) == 0)
    text = text.substr(7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* The text of the refusal of the output @p output, read as @p named_by. */
std::string refused(const std::string &output, const std::string &named_by,
                    bool fitmode) {
  return "tadah train: the output file " + output +
         " is also read by this run (" + named_by +
         "). A run does not write over a file it reads: -o names another "
         "file, or the line OUTFILE " +
         (fitmode ? "in FITMODE." : "of the configuration.");
}

/* A single-element (Ta) setfl file with analytic tables and the cutoff
 * 4.5 A: F(rho) = -sqrt(rho), rho(r) = (4.5 - r)^2 and phi(r) =
 * 0.5 (4.5 - r)^3 below the cutoff, 0 beyond. */
std::string ta_setfl() {
  const int n = 501;
  const double rc = 4.5;
  std::ostringstream os;
  os.precision(17);
  os << "Ta setfl of the output test\nanalytic tables\n\n1 Ta\n"
     << n << " 0.1 " << n << " 0.01 4.5\n73 180.95 3.304 bcc\n";
  for (int i = 0; i < n; ++i)
    os << -std::sqrt(i * 0.1) << "\n";
  for (int i = 0; i < n; ++i) {
    const double r = i * 0.01;
    os << (r < rc ? (rc - r) * (rc - r) : 0.0) << "\n";
  }
  for (int i = 0; i < n; ++i) {
    const double r = i * 0.01;
    os << (r < rc ? r * 0.5 * (rc - r) * (rc - r) * (rc - r) : 0.0) << "\n";
  }
  return os.str();
}

/* A DM_EAM model of the setfl file ta.eam.alloy as a potential, ta_eam.tadah:
 * its SETFL line is line 8. A fit takes DM_EAM, below C^3, from the lines
 * of a potential alone. */
const char *const kEamPot = "POTENTIAL_FORMAT 1\n"
                             "ATOM       Ta\n"
                             "WATOM      1\n"
                             "INIT2B     false\n"
                             "INITMB     true\n"
                             "TYPEMB     DM_EAM 0 Ta Ta\n"
                             "RCTYPEMB   Cut_Dummy\n"
                             "SETFL      ta.eam.alloy\n"
                             "RCUTMB     4.5\n"
                             "BIAS       false\n"
                             "NORM       false\n"
                             "MODEL      M_BLR BF_Linear\n"
                             "WEIGHTS    1\n";

/* The architecture of a configuration that fits the DM_EAM model of
 * kEamPot: its CONFIG line. */
const char *const kEamArch = "CONFIG     ta_eam.tadah\n";

}  // namespace

TEST_CASE("tadah train: without -o a plain fit writes pot_single.tadah, "
          "over an older file of that name",
          "[TadahCLI][train][output]") {
  Unit1 dir;
  write("pot_single.tadah", "an older file of that name\n");
  SECTION("a configuration without a FITMODE block is refused, and the "
          "older file is left as it was") {
    write("config.train", unit1());
    CHECK(refusal({"-c", "config.train"}, "pot_single.tadah")
              .rfind("tadah train: config.train has no FITMODE block, and ",
                     0) == 0);
    CHECK(slurp("pot_single.tadah") == "an older file of that name\n");
  }
  SECTION("a configuration with a FITMODE block, whose record names the "
          "output") {
    write("fit.train", kArch + fitmode());
    train({"-c", "fit.train"});
    const std::vector<std::string> record =
        tadah::mlip::read_training_record("pot_single.tadah").lines;
    REQUIRE(record.size() > 4);
    CHECK(record[4] == "    OUTFILE pot_single.tadah");
    CHECK(slurp("pot_single.tadah") != "an older file of that name\n");
    CHECK_FALSE(key_line("pot_single.tadah", "WEIGHTS").empty());
  }
  CHECK_FALSE(fs::exists("pot.tadah"));
}

TEST_CASE("tadah train: a run whose output is a file that it reads is "
          "refused, and the file is left as it was",
          "[TadahCLI][train][output]") {
  Unit1 dir;
  write("start.train", kArch + fitmode());
  train({"-c", "start.train", "-o", "start.tadah"});
  // A configuration without a FITMODE block is refused before its output
  // is looked at, and the file is left as it was.
  const std::string without = "tadah train: config.train has no FITMODE "
                              "block, and ";

  SECTION("CONFIG pot_single.tadah with the default output") {
    fs::copy_file("start.tadah", "pot_single.tadah");
    SECTION("with a FITMODE block") {
      write("refit.train", "CONFIG  pot_single.tadah\n" + fitmode());
      CHECK(refusal({"-c", "refit.train"}, "pot_single.tadah") ==
            refused("pot_single.tadah", "CONFIG on line 1 of refit.train",
                    true));
      train({"-c", "refit.train", "-o", "refit.tadah"});
    }
    SECTION("without a FITMODE block") {
      write("refit.train", "CONFIG  pot_single.tadah\n"
                           "DBFILE  ../../data/ta_eos_train.tadahdb\n");
      CHECK(refusal({"-c", "refit.train"}, "pot_single.tadah")
                .rfind("tadah train: refit.train has no FITMODE block, and ",
                       0) == 0);
      // The plain fit of the configuration, which a program runs.
      CHECK(tadah_tests::refusal_without_block("refit.train",
                                               "pot_single.tadah") ==
            refused("pot_single.tadah", "CONFIG on line 1 of refit.train",
                    false));
    }
  }
  SECTION("a file that an included file includes, and the included file") {
    write("mid.train", "# the potential to start from\nCONFIG  start.tadah\n");
    write("refit.train", "CONFIG  mid.train\n" + fitmode());
    CHECK(refusal({"-c", "refit.train", "-o", "start.tadah"},
                  "start.tadah") ==
          refused("start.tadah",
                  "CONFIG on line 2 of mid.train, which CONFIG on line 1 "
                  "of refit.train includes",
                  true));
    CHECK(refusal({"-c", "refit.train", "-o", "mid.train"}, "mid.train") ==
          refused("mid.train", "CONFIG on line 1 of refit.train", true));
    train({"-c", "refit.train", "-o", "refit.tadah"});
  }
  SECTION("the configuration, by any path that names it") {
    write("fit.train", kArch + fitmode());
    fs::create_symlink("fit.train", "link.train");
    for (const std::string &output :
         {std::string("fit.train"), std::string("./fit.train"),
          fs::absolute("fit.train").string(), std::string("link.train")}) {
      INFO(output);
      CHECK(refusal({"-c", "fit.train", "-o", output}, "fit.train") ==
            refused(output, "the option -c", true));
    }
    CHECK(refusal({"-c", "link.train", "-o", "fit.train"}, "fit.train") ==
          refused("fit.train", "the option -c", true));
  }
  SECTION("a dataset") {
    const std::string data = "../../data/ta_eos_train.tadahdb";
    SECTION("of a DATA block, by -o and by the line OUTFILE") {
      write("fit.train", kArch + fitmode());
      CHECK(refusal({"-c", "fit.train", "-o", data}, data) ==
            refused(data, "DBFILE on line 10 of fit.train", true));
      write("out.train", kArch + fitmode("    OUTFILE  " + data + "\n"));
      CHECK(refusal({"-c", "out.train"}, data) ==
            refused(data, "DBFILE on line 11 of out.train", true));
    }
    SECTION("of a DBFILE line without a FITMODE block, by -o and by the "
            "line OUTFILE") {
      write("config.train", unit1());
      CHECK(refusal({"-c", "config.train", "-o", data}, data).rfind(without,
                                                                    0) == 0);
      CHECK(tadah_tests::refusal_without_block("config.train", data) ==
            refused(data, "DBFILE on line 2 of config.train", false));
      write("out.train", unit1() + "OUTFILE  " + data + "\n");
      CHECK(refusal({"-c", "out.train"}, data)
                .rfind("tadah train: out.train has no FITMODE block, and ",
                       0) == 0);
      // The configuration that the refusal prints, whose OUTFILE line
      // stands in FITMODE, is refused at the dataset as above.
      const CliRun printed = run_tadah({"tadah", "train", "-c", "out.train"});
      REQUIRE(printed.status == 1);
      write("out.fit", printed.out);
      std::size_t db = 0;
      {
        std::istringstream in(printed.out);
        std::size_t n = 0;
        for (std::string line; std::getline(in, line);) {
          ++n;
          std::istringstream words(line);
          std::string key;
          if (db == 0 && words >> key && key == "DBFILE")
            db = n;
        }
      }
      REQUIRE(db > 0);
      CHECK(refusal({"-c", "out.fit"}, data) ==
            refused(data, "DBFILE on line " + std::to_string(db) +
                              " of out.fit",
                    true));
    }
  }
  SECTION("a SETFL file") {
    write("ta.eam.alloy", ta_setfl());
    write("ta_eam.tadah", kEamPot);
    SECTION("with a FITMODE block") {
      write("eam.train", kEamArch + fitmode());
      CHECK(refusal({"-c", "eam.train", "-o", "ta.eam.alloy"},
                    "ta.eam.alloy") ==
            refused("ta.eam.alloy",
                    "SETFL on line 8 of ta_eam.tadah (CONFIG on line 1 of "
                    "eam.train)",
                    true));
      train({"-c", "eam.train", "-o", "eam.tadah"});
    }
    SECTION("without a FITMODE block") {
      write("eam.train", std::string(kEamArch) +
                             "DBFILE     ../../data/ta_eos_train.tadahdb\n");
      CHECK(refusal({"-c", "eam.train", "-o", "ta.eam.alloy"},
                    "ta.eam.alloy")
                .rfind("tadah train: eam.train has no FITMODE block, and ",
                       0) == 0);
      CHECK(tadah_tests::refusal_without_block("eam.train", "ta.eam.alloy") ==
            refused("ta.eam.alloy",
                    "SETFL on line 8 of ta_eam.tadah (CONFIG on line 1 of "
                    "eam.train)",
                    false));
    }
  }
  SECTION("a potential with a DBFILE line as the configuration, whose "
          "OUTFILE line is not read") {
    // A potential with the format line holds the keys of its model alone:
    // its copy with a DBFILE line is refused at that line, and is left as
    // it was.
    const std::string dbfile = "DBFILE  ../../data/ta_eos_train.tadahdb\n";
    write("pot.train", slurp("start.tadah") + dbfile);
    CHECK(refusal({"-c", "pot.train", "-o", "pot.train"}, "pot.train")
              .rfind("Key DBFILE on line ", 0) == 0);
    // The copy with DBFILE lines that a retrain of an earlier release used
    // is a potential of that release: its key lines, without the format
    // line. Its refusal prints the configuration of the fit, which includes
    // the file that tadah upgrade writes from it.
    std::string earlier;
    {
      std::istringstream in(slurp("start.tadah"));
      std::string line;
      while (std::getline(in, line))
        if (!line.empty() && line[0] != '#' && line != "POTENTIAL_FORMAT 1")
          earlier += line + "\n";
    }
    write("pot.train", earlier + dbfile);
    CHECK(refusal({"-c", "pot.train", "-o", "pot.train"}, "pot.train")
              .rfind("tadah train: pot.train has no FITMODE block, and ",
                     0) == 0);
    // An OUTFILE line of the potential sets nothing: the configuration that
    // tadah train prints of it, which includes its upgrade with CONFIG,
    // writes the default output.
    write("pot.train", slurp("pot.train") + "OUTFILE  pot.train\n");
    const std::string before = slurp("pot.train");
    const CliRun printed = run_tadah({"tadah", "train", "-c", "pot.train"});
    INFO(printed.what + printed.err + printed.out);
    REQUIRE(printed.status == 1);
    REQUIRE(printed.out.find("CONFIG pot.upgraded.train\n") !=
            std::string::npos);
    const CliRun upgraded = run_tadah(
        {"tadah", "upgrade", "-p", "pot.train", "-o", "pot.upgraded.train"});
    INFO(upgraded.what + upgraded.err);
    REQUIRE(upgraded.status == 0);
    write("refit.train", printed.out);
    train({"-c", "refit.train"});
    CHECK(slurp("pot.train") == before);
    CHECK_FALSE(key_line("pot_single.tadah", "WEIGHTS").empty());
  }
  SECTION("a dataset of a DATA block that no stage reads") {
    write("spare.train", std::string(kArch) +
                             "FITMODE\n"
                             "    DATA\n"
                             "        ID      eos\n"
                             "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                             "    ENDDATA\n"
                             "    DATA\n"
                             "        ID      spare\n"
                             "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        TRAINING  eos\n"
                             "    ENDSTAGE1\n"
                             "ENDFITMODE\n");
    // The block is refused, as the output or not: its dataset, given as
    // the output, is left as it was, and another output is not written.
    const std::string spare = "../../data/ta_eos_val.tadahdb";
    const std::string unread =
        "DATA on line 13 of spare.train (ID spare) is read by no stage; a "
        "TRAINING or VALIDATION line of a stage names it, or the block is "
        "left out";
    CHECK(refusal({"-c", "spare.train", "-o", spare}, spare) == unread);
    CHECK(refusal({"-c", "spare.train", "-o", "spare.tadah"}, spare) ==
          unread);
    CHECK_FALSE(fs::exists("spare.tadah"));
  }
}

TEST_CASE("tadah train: an output file in a directory that does not exist "
          "is refused before a stage runs, and nothing is written",
          "[TadahCLI][train][output]") {
  Unit1 dir;
  const std::string text = "tadah train: the output file nodir/pot.tadah "
                           "cannot be created: the directory 'nodir' does "
                           "not exist";
  SECTION("with a FITMODE block") {
    write("fit.train", kArch + fitmode());
    CHECK(refusal({"-c", "fit.train", "-o", "nodir/pot.tadah"},
                  "fit.train") == text);
  }
  SECTION("the plain fit of a configuration without a FITMODE block, which "
          "a program runs") {
    write("config.train", unit1());
    CHECK(tadah_tests::refusal_without_block("config.train",
                                             "nodir/pot.tadah") == text);
  }
  CHECK_FALSE(fs::exists("nodir"));
}

TEST_CASE("tadah -h: its examples of a fit and of a prediction run as "
          "printed, the prediction of the potential that the fit writes",
          "[TadahCLI][train][output]") {
  Unit1 dir;
  // The configuration of the fit: the architecture of unit 1 and a
  // FITMODE block, which tadah train requires.
  write("config.tadah", kArch + fitmode());
  write("crystal.cif", "data_Ta_bcc\n"
                       "_cell_length_a 3.304\n"
                       "_cell_length_b 3.304\n"
                       "_cell_length_c 3.304\n"
                       "_cell_angle_alpha 90\n"
                       "_cell_angle_beta 90\n"
                       "_cell_angle_gamma 90\n"
                       "_symmetry_space_group_name_H-M 'I m -3 m'\n"
                       "loop_\n"
                       "_atom_site_label\n"
                       "_atom_site_type_symbol\n"
                       "_atom_site_fract_x\n"
                       "_atom_site_fract_y\n"
                       "_atom_site_fract_z\n"
                       "Ta1 Ta 0 0 0\n");
  const CliRun h = run_tadah({"tadah", "-h"});
  REQUIRE(h.status == 0);
  // The command lines after "EXAMPLES:", each as its words (the help
  // indents them with no-break spaces).
  std::vector<std::vector<std::string>> fit, prediction;
  std::istringstream in(h.out);
  bool examples = false;
  for (std::string line; std::getline(in, line);) {
    examples = examples || line.rfind("EXAMPLES:", 0) == 0;
    for (std::size_t at; (at = line.find("\xC2\xA0")) != std::string::npos;)
      line.replace(at, 2, " ");
    std::istringstream ws(line);
    std::vector<std::string> words;
    for (std::string w; ws >> w;)
      words.push_back(w);
    if (!examples || words.size() < 2 || words[0] != "tadah")
      continue;
    if (words[1] == "train")
      fit.push_back(words);
    if (words[1] == "predict")
      prediction.push_back(words);
  }
  INFO(h.out);
  REQUIRE(fit.size() == 1u);
  REQUIRE(prediction.size() == 1u);
  {
    const CliRun r = run_tadah(fit.front());
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
  }
  const CliRun r = run_tadah(prediction.front());
  INFO(r.what + r.err);
  CHECK(r.status == 0);
  CHECK(fs::exists("energy.pred"));
}
