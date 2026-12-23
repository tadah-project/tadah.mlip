// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block: the ESHIFT of the run. It is given, by
// a line of the configuration's own files (the file of -c and each file it
// includes that is no potential) or by the ESHIFT line of an included
// potential, or derived once from the training data, every DATA block that
// stage 1 reads as training data together, each after its own filters, by
// a line ESHIFT_ATOM true or ESHIFT_DBATOM true directly in FITMODE.
// Refused: an ESHIFT line of the configuration's own files beside a
// derivation, both derivations, a derivation that the training data do not
// determine, and one that would replace the ESHIFT of an included
// potential while a stage holds linear parameters of that potential. Over
// the ESHIFT of an included potential a derivation wins, with a WARNING
// that names both sets of values. The start report names the blocks of a
// derivation and what it takes of them. A nested fit derives what a plain
// fit of its training data derives. The writer of a configuration of
// today's form leaves out a toggle that today's fit does not act on, so
// that what it writes is not refused.
#include "catch2/catch.hpp"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/number_format.h>
#include <tadah/mlip/fit/writer.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

/* A scratch directory with a working directory case/ in it, which the
 * runs write their output beside. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_eshift_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "case");
    fs::current_path(root / "case");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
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
  /* What a refused run prints after "ERROR: ", without its end of line. */
  std::string refusal() const {
    std::string text = what.empty() ? err : what;
    const std::size_t at = text.find("ERROR: ");
    if (at != std::string::npos)
      text = text.substr(at + 7);
    while (!text.empty() && text.back() == '\n')
      text.pop_back();
    return text;
  }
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
  const int fo = ::open("../run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("../run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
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
  r.out = slurp("../run.stdout");
  r.err = slurp("../run.stderr");
  return r;
}

/* `tadah train -c @p config -o @p out`, its status required 0. */
CliRun train(const std::string &config, const std::string &out) {
  const CliRun r = run_tadah({"tadah", "train", "-c", config, "-o", out});
  INFO(config << ": " << r.what << r.err << "\n" << r.out);
  REQUIRE(r.status == 0);
  return r;
}

/* What `tadah train --dry-run -c @p config` prints, its status required
 * 0. */
std::string dry_run(const std::string &config) {
  const CliRun r = run_tadah({"tadah", "train", "--dry-run", "-c", config});
  INFO(config << ": " << r.what << r.err << "\n" << r.out);
  REQUIRE(r.status == 0);
  return r.out + r.err;
}

/* The refusal of `tadah train -c @p config -o refused.tadah` (without -o
 * for a strategy that writes a file of its own: not @p output), which
 * writes no potential, and of its dry run, which must be the same. */
std::string refusal(const std::string &config, bool output = true) {
  const CliRun r =
      output ? run_tadah({"tadah", "train", "-c", config, "-o",
                          "refused.tadah"})
             : run_tadah({"tadah", "train", "-c", config});
  INFO(config << ": " << r.out);
  CHECK(r.status == 1);
  CHECK_FALSE(fs::exists("refused.tadah"));
  const CliRun d = run_tadah({"tadah", "train", "--dry-run", "-c", config});
  CHECK(d.status == 1);
  CHECK(d.refusal() == r.refusal());
  return r.refusal();
}

/* The configuration that `tadah train -c @p config` prints on standard
 * output as it refuses @p config, which has no FITMODE block, written to
 * @p saved; returns the number of the line of @p key in it. */
std::size_t save_printed(const std::string &config, const std::string &saved,
                         const std::string &key) {
  const CliRun r = run_tadah({"tadah", "train", "-c", config});
  INFO(config << ": " << r.what << r.err);
  REQUIRE(r.status == 1);
  REQUIRE(r.out.find("\nFITMODE\n") != std::string::npos);
  write(saved, r.out);
  std::istringstream in(r.out);
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);) {
    ++n;
    std::istringstream words(line);
    std::string k;
    if (words >> k && k == key)
      return n;
  }
  FAIL("no line of " << key << " in the configuration printed:\n" << r.out);
  return 0;
}

/* The values of the key line @p key of the potential @p path, each number
 * as the shortest text that reads back to it ("Nb -7.6 Ta -8.9"). */
std::string key_values(const std::string &path, const std::string &key) {
  std::istringstream in(slurp(path));
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::string k;
    if (!(words >> k) || k != key)
      continue;
    std::string out;
    for (std::string w; words >> w;) {
      double x = 0.0;
      out += (out.empty() ? "" : " ") +
             (tadah::core::parse_decimal_finite(w, x)
                  ? tadah::core::format_roundtrip(x)
                  : w);
    }
    return out;
  }
  return std::string();
}

/* The rows of the part Transforms of the start report in @p printed, their
 * words one blank apart. */
std::string transforms(const std::string &printed) {
  const std::size_t from = printed.find("Transforms\n");
  const std::size_t to = printed.find("\nParameters\n", from);
  REQUIRE(from != std::string::npos);
  REQUIRE(to != std::string::npos);
  std::istringstream in(printed.substr(from + 11, to - from - 11));
  std::string out;
  for (std::string w; in >> w;)
    out += (out.empty() ? "" : " ") + w;
  return out;
}

/* A cell of four atoms @p el (Nb, Ta, W), of the energy -7.6 eV for each
 * Nb, -8.9 for each Ta and -10.1 for each W, and @p extra; no forces. */
std::string cell(const std::string &label, const std::vector<std::string> &el,
                 double shift, double extra) {
  const double p[4][3] = {{0.0, 0.0, 0.0},
                          {1.65, 1.65, 1.65},
                          {0.0, 0.0, 3.3},
                          {1.65, 1.65, 4.95}};
  double e = extra;
  std::ostringstream atoms;
  for (int a = 0; a < 4; ++a) {
    e += el[a] == "Nb" ? -7.6 : el[a] == "Ta" ? -8.9 : -10.1;
    atoms << el[a] << " " << p[a][0] + shift * (a + 1) << " "
          << p[a][1] - 0.5 * shift * a << " " << p[a][2] + 0.3 * shift
          << " 0 0 0\n";
  }
  std::ostringstream s;
  s << label << "\n1 1 1\n" << e << " 0.0\n3.3 0 0\n0 3.3 0\n0 0 6.6\n"
    << "0 0 0\n0 0 0\n0 0 0\n" << atoms.str() << "\n";
  return s.str();
}

/* A structure of one atom of @p el, of the energy @p e and the energy
 * weight @p eweight, in a cell of 12 A. */
std::string one_atom(const std::string &label, const std::string &el,
                     double e, int eweight = 1) {
  std::ostringstream s;
  s << label << "\n" << eweight << " 1 1\n" << e
    << " 0.0\n12 0 0\n0 12 0\n0 0 12\n0 0 0\n0 0 0\n0 0 0\n"
    << el << " 0 0 0 0 0 0\n\n";
  return s.str();
}

/* Eight cells of the Nb-Ta compositions, @p extra eV apart. */
std::string varied(double extra = 0.0) {
  const std::vector<std::vector<std::string>> el = {
      {"Nb", "Nb", "Nb", "Nb"}, {"Nb", "Nb", "Nb", "Ta"},
      {"Nb", "Ta", "Nb", "Ta"}, {"Nb", "Ta", "Ta", "Ta"},
      {"Ta", "Ta", "Ta", "Ta"}, {"Ta", "Nb", "Ta", "Ta"},
      {"Ta", "Nb", "Nb", "Ta"}, {"Nb", "Ta", "Nb", "Nb"}};
  std::string db;
  for (std::size_t i = 0; i < el.size(); ++i)
    db += cell("S" + std::to_string(i + 1), el[i], 0.02 * double(i + 1),
               0.05 * double(i % 3) + extra);
  return db;
}

/* @p n cells of the one composition Nb2 Ta2. */
std::string one_composition(int n) {
  std::string db;
  for (int i = 0; i < n; ++i)
    db += cell("NbTa" + std::to_string(i), {"Nb", "Ta", "Nb", "Ta"},
               0.02 * double(i + 1), 0.03 * double(i));
  return db;
}

/* The datasets of the cases. */
void write_data() {
  write("varied.db", varied());
  write("val.db", varied(0.4).substr(0, varied(0.4).find("S4\n")));
  write("one.db", one_composition(4));
  write("nb.db", cell("Nb1", {"Nb", "Nb", "Nb", "Nb"}, 0.02, 0.01) +
                     cell("Nb2", {"Nb", "Nb", "Nb", "Nb"}, 0.04, -0.02));
  write("three.db", cell("A", {"Nb", "Ta", "Nb", "Ta"}, 0.02, 0.0) +
                        cell("B", {"Ta", "W", "Ta", "W"}, 0.04, 0.01) +
                        cell("C", {"Nb", "Ta", "Ta", "W"}, 0.06, 0.02));
  write("atoms.db", varied() + one_atom("Nb", "Nb", -1.5) +
                        one_atom("Nb'", "Nb", -1.503) +
                        one_atom("Ta", "Ta", -2.0));
  write("ta_atom.db", varied() + one_atom("Ta", "Ta", -2.0));
  write("nb0_atom.db", varied() + one_atom("Ta", "Ta", -2.0) +
                           one_atom("Nb", "Nb", 0.0, 0));
  write("ta_atom2.db", one_atom("Ta2", "Ta", -2.1));
  // A cell of W, Ta and Nb of eweight 0: it has no energy of its own.
  std::string w0 = cell("W0", {"W", "W", "Ta", "Nb"}, 0.02, 0.0);
  w0.replace(w0.find("\n1 1 1\n"), 7, "\n0 1 1\n");
  write("w0.db", varied() + w0);
  write("w0_one.db", one_composition(4) + w0);
}

/* The architecture: nine lines. */
const std::string kArch = std::string("INIT2B     true\n") +
                          "INITMB     false\n" +
                          "TYPE2B     D2_BP 3 3 * *\n" +
                          "CGRID2B    2.4 3.1 3.9\n" +
                          "SGRID2B    1.0 1.2 0.9\n" + "RCTYPE2B   Cut_PT\n" +
                          "RCUT2B     5.0\n" + "BIAS       false\n" +
                          "MODEL      M_BLR BF_Linear\n";

/* A DATA block of the ID @p id (none: empty) and the datasets @p files,
 * with the lines @p lines. */
std::string block(const std::string &id, const std::string &files,
                  const std::string &lines = "") {
  return std::string("    DATA\n") +
         (id.empty() ? std::string() : "        ID      " + id + "\n") +
         "        DBFILE  " + files + "\n" + lines + "    ENDDATA\n";
}

/* A FITMODE block of the lines @p run directly in it, then @p rest. */
std::string fitmode(const std::string &run, const std::string &rest) {
  return "FITMODE\n" + run + rest + "ENDFITMODE\n";
}

const std::string kDbatom = "    ESHIFT_DBATOM  true\n";
const std::string kAtom = "    ESHIFT_ATOM    true\n";

/* The ESHIFT that a plain fit of the architecture derives by
 * ESHIFT_DBATOM from @p files, one block (ref.train). */
std::string derived_from(const std::string &files) {
  write("ref.train", kArch + fitmode(kDbatom, block("", files)));
  train("ref.train", "ref.tadah");
  return key_values("ref.tadah", "ESHIFT");
}

/* The lines of the file @p from, without its format line, followed by
 * @p more, written as @p to: a potential of the version before the line. */
void write_without_format_line(const std::string &from, const std::string &to,
                               const std::string &more) {
  std::string text = slurp(from);
  const std::size_t at = text.find("POTENTIAL_FORMAT 1\n");
  REQUIRE(at != std::string::npos);
  write(to, text.erase(at, 19) + more);
}

/* The number of lines of the file @p path. */
std::size_t line_count(const std::string &path) {
  std::size_t n = 0;
  for (char c : slurp(path))
    n += c == '\n';
  return n;
}

}  // namespace

/* Pins: an ESHIFT given by a line of the configuration's own files and a
 * line ESHIFT_ATOM or ESHIFT_DBATOM true directly in FITMODE are refused
 * together, naming both lines, in a run and in a dry run, and so are the
 * two derivations (the architecture is lines 1 to 9):
 *   - own.train, ESHIFT on line 10, FITMODE on 11, ESHIFT_DBATOM true on
 *     12: "ESHIFT on line 10 of own.train gives the reference energies, and
 *     ESHIFT_DBATOM true on line 12 asks to derive them; one of the two
 *     lines stays";
 *   - inc.train, CONFIG nbta.arch on line 1 (the architecture with ESHIFT on
 *     its line 10, a file that is no potential: its lines are the
 *     configuration's own), ESHIFT_ATOM true on line 3: "ESHIFT on line 10
 *     of nbta.arch (CONFIG on line 1 of inc.train) gives the reference
 *     energies, and ESHIFT_ATOM true on line 3 of inc.train asks to derive
 *     them; one of the two lines stays";
 *   - both.train, ESHIFT_ATOM true on line 11, ESHIFT_DBATOM true on line
 *     12: "ESHIFT_ATOM true on line 11 of both.train and ESHIFT_DBATOM true
 *     on line 12 both ask to derive the reference energies; one of the two
 *     lines stays".
 * With the ESHIFT line alone, the run takes its values and the start report
 * names them with their line: "ESHIFT Nb -7.6 Ta -8.9 [line 10]".
 * Before the fix: the ESHIFT line won, and ESHIFT_ATOM over ESHIFT_DBATOM,
 * with the WARNING "Multiple ESHIFT sources set": the refusal checks
 * fail. */
TEST_CASE("tadah train: an ESHIFT line of the configuration's own files and "
          "a derivation, and both derivations, are refused, naming both "
          "lines",
          "[TadahCLI][fitmode][eshift]") {
  Scratch s;
  write_data();
  const std::string eshift = "ESHIFT     Nb -7.6 Ta -8.9\n";
  write("given.train", kArch + eshift + fitmode("", block("", "varied.db")));
  CHECK(transforms(dry_run("given.train")) ==
        "LSCALE 1 [default]; ESHIFT Nb -7.6 Ta -8.9 [line 10]");
  write("own.train", kArch + eshift + fitmode(kDbatom, block("", "varied.db")));
  CHECK(refusal("own.train") ==
        "ESHIFT on line 10 of own.train gives the reference energies, and "
        "ESHIFT_DBATOM true on line 12 asks to derive them; one of the two "
        "lines stays");
  write("nbta.arch", kArch + eshift);
  write("inc.train", "CONFIG  nbta.arch\n" +
                         fitmode(kAtom, block("", "atoms.db")));
  CHECK(refusal("inc.train") ==
        "ESHIFT on line 10 of nbta.arch (CONFIG on line 1 of inc.train) gives "
        "the reference energies, and ESHIFT_ATOM true on line 3 of inc.train "
        "asks to derive them; one of the two lines stays");
  write("both.train", kArch + fitmode(kAtom + kDbatom, block("", "atoms.db")));
  CHECK(refusal("both.train") ==
        "ESHIFT_ATOM true on line 11 of both.train and ESHIFT_DBATOM true on "
        "line 12 both ask to derive the reference energies; one of the two "
        "lines stays");
}

/* Pins: a derivation that the training data do not determine is refused,
 * naming its line, in a run and in a dry run (FITMODE on line 10, the
 * derivation on line 11):
 *   - ESHIFT_DBATOM true on one.db, four cells of Nb2 Ta2: "ESHIFT_DBATOM
 *     true on line 11 of one.train: every structure with an energy of the
 *     training data has the composition Nb1 Ta1, so one reference energy
 *     for each element is not determined; ESHIFT with values, or
 *     ESHIFT_ATOM true with one-atom structures in the data, gives them";
 *   - on three.db, cells of Nb2 Ta2, Ta2 W2 and Nb1 Ta2 W1 (the sum of the
 *     other two): "ESHIFT_DBATOM true on line 11 of three.train: the
 *     compositions of the training data, Nb1 Ta1, Ta1 W1 and Nb1 Ta2 W1,
 *     determine 2 combinations of the reference energies of their 3
 *     elements, so one reference energy for each element is not
 *     determined; ...";
 *   - on w0.db, the cells of varied.db and one of W2 Ta1 Nb1 of eweight 0,
 *     W in no structure with an energy: "ESHIFT_DBATOM true on line 11 of
 *     w0.train: the training data hold W only in structures of eweight 0,
 *     so its reference energy is not determined; ESHIFT with values, or
 *     ESHIFT_ATOM true with one-atom structures in the data, gives it"; on
 *     w0_one.db, that cell beside the cells of one.db, the same line and
 *     that of the one composition, one below the other;
 *   - ESHIFT_ATOM true on ta_atom.db, whose one-atom structure is of Ta:
 *     "ESHIFT_ATOM true on line 11 of atom.train: the training data hold no
 *     one-atom structure of Nb; ESHIFT with values, or ESHIFT_DBATOM true,
 *     gives its reference energy"; on varied.db, of none: "... no one-atom
 *     structure of Nb or Ta; ..., gives their reference energies"; on
 *     nb0_atom.db, whose one-atom structure of Nb has eweight 0: "... no
 *     one-atom structure with an energy of Nb; ...".
 * The same data and line in a configuration without the block: tadah
 * train refuses it, and the configuration it prints, saved, is refused at
 * the line of the derivation as above.
 * Before the fix: each run went on, every value 0 under ESHIFT_DBATOM with
 * the WARNING "normal-equations matrix is singular", that of Nb under
 * ESHIFT_ATOM with "using ESHIFT[Nb]=0.0", that of W on w0.db with "no
 * structure with an energy (eweight not 0) contains W": the refusal checks
 * fail. Before tadah train refused a configuration without the block: such
 * a configuration ran, every undetermined value 0, with the WARNING
 * "normal-equations matrix is singular" or "using ESHIFT[Nb]=0.0". */
TEST_CASE("tadah train: a derivation that the training data do not "
          "determine is refused, naming its line",
          "[TadahCLI][fitmode][eshift]") {
  Scratch s;
  write_data();
  write("one.train", kArch + fitmode(kDbatom, block("", "one.db")));
  CHECK(refusal("one.train") ==
        "ESHIFT_DBATOM true on line 11 of one.train: every structure with an "
        "energy of the training data has the composition Nb1 Ta1, so one "
        "reference energy for each element is not determined; ESHIFT with "
        "values, or ESHIFT_ATOM true with one-atom structures in the data, "
        "gives them");
  write("three.train", kArch + fitmode(kDbatom, block("", "three.db")));
  CHECK(refusal("three.train") ==
        "ESHIFT_DBATOM true on line 11 of three.train: the compositions of "
        "the training data, Nb1 Ta1, Ta1 W1 and Nb1 Ta2 W1, determine 2 "
        "combinations of the reference energies of their 3 elements, so one "
        "reference energy for each element is not determined; ESHIFT with "
        "values, or ESHIFT_ATOM true with one-atom structures in the data, "
        "gives them");
  const std::string w0 =
      ": the training data hold W only in structures of eweight 0, so its "
      "reference energy is not determined; ESHIFT with values, or "
      "ESHIFT_ATOM true with one-atom structures in the data, gives it";
  write("w0.train", kArch + fitmode(kDbatom, block("", "w0.db")));
  CHECK(refusal("w0.train") == "ESHIFT_DBATOM true on line 11 of w0.train" + w0);
  write("w0_one.train", kArch + fitmode(kDbatom, block("", "w0_one.db")));
  CHECK(refusal("w0_one.train") ==
        "ESHIFT_DBATOM true on line 11 of w0_one.train" + w0 +
            "\nESHIFT_DBATOM true on line 11 of w0_one.train: every structure "
            "with an energy of the training data has the composition Nb1 Ta1, "
            "so one reference energy for each element is not determined; "
            "ESHIFT with values, or ESHIFT_ATOM true with one-atom structures "
            "in the data, gives them");
  const std::string tail =
      "; ESHIFT with values, or ESHIFT_DBATOM true, gives ";
  write("atom.train", kArch + fitmode(kAtom, block("", "ta_atom.db")));
  CHECK(refusal("atom.train") ==
        "ESHIFT_ATOM true on line 11 of atom.train: the training data hold no "
        "one-atom structure of Nb" + tail + "its reference energy");
  write("none.train", kArch + fitmode(kAtom, block("", "varied.db")));
  CHECK(refusal("none.train") ==
        "ESHIFT_ATOM true on line 11 of none.train: the training data hold no "
        "one-atom structure of Nb or Ta" + tail + "their reference energies");
  write("nb0.train", kArch + fitmode(kAtom, block("", "nb0_atom.db")));
  CHECK(refusal("nb0.train") ==
        "ESHIFT_ATOM true on line 11 of nb0.train: the training data hold no "
        "one-atom structure with an energy of Nb" + tail +
            "its reference energy");
  // Without the block: tadah train refuses the file and prints it with
  // the block, which is refused at the line of the derivation.
  write("today.train", "DBFILE     one.db\n" + kArch + "ESHIFT_DBATOM  true\n");
  const std::size_t dbatom =
      save_printed("today.train", "printed.train", "ESHIFT_DBATOM");
  CHECK(refusal("printed.train") ==
        "ESHIFT_DBATOM true on line " + std::to_string(dbatom) +
            " of printed.train: every structure with an energy of the "
            "training data has the composition Nb1 Ta1, so one reference "
            "energy for each element is not determined; ESHIFT with values, "
            "or ESHIFT_ATOM true with one-atom structures in the data, gives "
            "them");
  write("today_atom.train",
        "DBFILE     ta_atom.db\n" + kArch + "ESHIFT_ATOM  true\n");
  const std::size_t atom =
      save_printed("today_atom.train", "printed_atom.train", "ESHIFT_ATOM");
  CHECK(refusal("printed_atom.train") ==
        "ESHIFT_ATOM true on line " + std::to_string(atom) +
            " of printed_atom.train: the training data hold no one-atom "
            "structure of Nb" + tail + "its reference energy");
}

/* Pins: a derivation reads every DATA block that stage 1 reads as training
 * data together, each after its own filters, and a block of WDBFILE 0
 * counts; the start report names the blocks after the line of the
 * derivation, with what it takes of them:
 *   - two.train, block a of one.db (Nb2 Ta2 alone, which determines no
 *     reference energy of each element) with WDBFILE 0 and block b of nb.db
 *     with "EFILTER -7.6 0", which keeps one of its two cells (-7.5975 and
 *     -7.605 eV/atom): ESHIFT that of a plain fit of one.db and the kept
 *     cell (kept.db), and the report "ESHIFT derived by ESHIFT_DBATOM [line
 *     11] from a, b: 5 structures with an energy; Nb ... Ta ...";
 *   - one block without ID: "... from DATA of line 12: 8 structures with an
 *     energy; ...";
 *   - ESHIFT_ATOM true on blocks a of atoms.db (two one-atom structures of
 *     Nb, -1.5 and -1.503 eV, one of Ta, -2.0) and b of ta_atom2.db (one of
 *     Ta, -2.1): "ESHIFT derived by ESHIFT_ATOM [line 11] from a, b:
 *     one-atom structures Nb 2 in a, Ta 1 in a and 1 in b; Nb -1.5015 Ta
 *     -2.05", the mean of each element; of atoms.db alone "from train:
 *     one-atom structures Nb 2, Ta 1; Nb -1.5015 Ta -2".
 * Before the fix: the report said "ESHIFT derived by ESHIFT_DBATOM [line
 * 11]: Nb ..." without its blocks and counts: the report checks fail. */
TEST_CASE("tadah train: a derivation reads the DATA blocks of the training "
          "data together, each after its filters, and the start report "
          "names them with what it takes",
          "[TadahCLI][fitmode][eshift][start_report]") {
  Scratch s;
  write_data();
  write("kept.db", slurp("one.db") + slurp("nb.db").substr(
                                         0, slurp("nb.db").find("Nb2\n")));
  const std::string expected = derived_from("kept.db");
  write("two.train",
        kArch + fitmode(kDbatom,
                        block("a", "one.db", "        WDBFILE  0\n") +
                            block("b", "nb.db",
                                  "        EFILTER  -7.6 0\n") +
                            "    STAGE1\n" + "        TRAINING  a b\n" +
                            "    ENDSTAGE1\n"));
  CHECK(transforms(dry_run("two.train")) ==
        "LSCALE 1 [default] ESHIFT derived by ESHIFT_DBATOM [line 11] from a, "
        "b: 5 structures with an energy; " + expected);
  train("two.train", "two.tadah");
  CHECK(key_values("two.tadah", "ESHIFT") == expected);

  write("one_block.train", kArch + fitmode(kDbatom, block("", "varied.db")));
  CHECK(transforms(dry_run("one_block.train")) ==
        "LSCALE 1 [default] ESHIFT derived by ESHIFT_DBATOM [line 11] from "
        "DATA of line 12: 8 structures with an energy; " +
            derived_from("varied.db"));

  write("atoms.train",
        kArch + fitmode(kAtom, block("a", "atoms.db") +
                                   block("b", "ta_atom2.db") + "    STAGE1\n" +
                                   "        TRAINING  a b\n" +
                                   "    ENDSTAGE1\n"));
  CHECK(transforms(dry_run("atoms.train")) ==
        "LSCALE 1 [default] ESHIFT derived by ESHIFT_ATOM [line 11] from a, "
        "b: one-atom structures Nb 2 in a, Ta 1 in a and 1 in b; Nb -1.5015 "
        "Ta -2.05");
  train("atoms.train", "atoms.tadah");
  CHECK(key_values("atoms.tadah", "ESHIFT") == "Nb -1.5015 Ta -2.05");
  write("atom.train", kArch + fitmode(kAtom, block("train", "atoms.db")));
  CHECK(transforms(dry_run("atom.train")) ==
        "LSCALE 1 [default] ESHIFT derived by ESHIFT_ATOM [line 11] from "
        "train: one-atom structures Nb 2, Ta 1; Nb -1.5015 Ta -2");
}

/* Pins: the ESHIFT of an included potential (pot.tadah, a fit of
 * varied.db with "ESHIFT Nb -7 Ta -8") without a derivation is the
 * ESHIFT of the run: keep.train writes it, and the start report names it
 * "ESHIFT Nb -7 Ta -8 [pot.tadah]"; with ESHIFT_DBATOM true on line 3
 * (derive.train) the derivation replaces it, as a plain fit of varied.db
 * derives it, with the WARNING "tadah train: ESHIFT_DBATOM true on line 3
 * of derive.train replaces the ESHIFT of pot.tadah, Nb -7 Ta -8, by the
 * values it derives from the training data, Nb ... Ta ...", once, also in
 * a dry run, and nothing says "Multiple ESHIFT sources"; so with a FIX
 * line that gives values. With a stage that holds linear parameters of the
 * potential, FIX LINEAR or FIX WEIGHTS (1-2) without values, the run is
 * refused: "ESHIFT_DBATOM true on line 3 of held.train would replace the
 * ESHIFT of pot.tadah, and stage 1 holds linear parameters of that
 * potential, which belong to its reference; the line ESHIFT_DBATOM is left
 * out, or the stage fits every linear parameter".
 * Before the fix: the potential's ESHIFT won, with "Multiple ESHIFT sources
 * set", and nothing refused the held parameters: the checks of the derived
 * values, the WARNING and the refusal fail. */
TEST_CASE("tadah train: a derivation replaces the ESHIFT of an included "
          "potential, with a WARNING, unless a stage holds linear parameters "
          "of that potential",
          "[TadahCLI][fitmode][eshift][retrain]") {
  Scratch s;
  write_data();
  const std::string derived = derived_from("varied.db");
  write("base.train", kArch + "ESHIFT     Nb -7 Ta -8\n" +
                          fitmode("", block("", "varied.db")));
  train("base.train", "pot.tadah");
  REQUIRE(key_values("pot.tadah", "ESHIFT") == "Nb -7 Ta -8");
  write("keep.train",
        "CONFIG  pot.tadah\n" + fitmode("", block("", "varied.db")));
  CHECK(dry_run("keep.train").find("ESHIFT Nb -7 Ta -8 [pot.tadah]") !=
        std::string::npos);
  train("keep.train", "keep.tadah");
  CHECK(key_values("keep.tadah", "ESHIFT") == "Nb -7 Ta -8");

  const std::string notice =
      "WARNING: tadah train: ESHIFT_DBATOM true on line 3 of derive.train "
      "replaces the ESHIFT of pot.tadah, Nb -7 Ta -8, by the values it "
      "derives from the training data, " + derived + "\n";
  write("derive.train",
        "CONFIG  pot.tadah\n" + fitmode(kDbatom, block("", "varied.db")));
  const std::string dry = dry_run("derive.train");
  CHECK(dry.find("tadah train: ESHIFT_DBATOM true on line 3 of derive.train "
                 "replaces the ESHIFT of pot.tadah") != std::string::npos);
  CHECK(dry.find("passed the checks before a run, with 1 warning.") !=
        std::string::npos);
  const CliRun r = train("derive.train", "derive.tadah");
  const std::string printed = r.out + r.err;
  INFO(printed);
  std::size_t times = 0;
  for (std::size_t at = printed.find(notice); at != std::string::npos;
       at = printed.find(notice, at + 1))
    ++times;
  CHECK(times == 1u);
  CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
  CHECK(key_values("derive.tadah", "ESHIFT") == derived);

  const std::string with_values = std::string("    STAGE1\n") +
                                  "        FIX  WEIGHTS (1-2) 0.1 0.2\n" +
                                  "    ENDSTAGE1\n";
  write("values.train", "CONFIG  pot.tadah\n" +
                            fitmode(kDbatom, block("", "varied.db") +
                                                 with_values));
  train("values.train", "values.tadah");
  CHECK(key_values("values.tadah", "ESHIFT") == derived);

  for (const std::string fix : {"FIX  LINEAR", "FIX  WEIGHTS (1-2)"}) {
    INFO(fix);
    write("held.train", "CONFIG  pot.tadah\n" +
                            fitmode(kDbatom, block("", "varied.db") +
                                                 "    STAGE1\n" + "        " +
                                                 fix + "\n" +
                                                 "    ENDSTAGE1\n"));
    CHECK(refusal("held.train") ==
          "ESHIFT_DBATOM true on line 3 of held.train would replace the "
          "ESHIFT of pot.tadah, and stage 1 holds linear parameters of that "
          "potential, which belong to its reference; the line ESHIFT_DBATOM "
          "is left out, or the stage fits every linear parameter");
  }
}

/* Pins: beside a FITMODE block, a potential that holds ESHIFT_DBATOM true
 * (a line of an earlier version) is refused, and the run that includes the
 * file tadah upgrade writes from it takes its ESHIFT where it took it
 * before:
 *   - line.train, "CONFIG toggle.tadah" (a potential without ESHIFT, with
 *     the line) and "ESHIFT Nb -7.6 Ta -8.9" on line 2: with the format line
 *     the run is refused at the line ("Key ESHIFT_DBATOM on line N of
 *     toggle.tadah (CONFIG on line 1 of line.train) is not accepted here:
 *     ESHIFT_DBATOM is a setting of a fit, ..."), without it naming tadah
 *     upgrade ("toggle.tadah (CONFIG on line 1 of line.train) has WEIGHTS
 *     and no POTENTIAL_FORMAT line. ..."); the run that includes
 *     toggle.upgraded.tadah names no line of it and takes the values of
 *     line 2;
 *   - pot.train, "CONFIG old.tadah" (a potential with "ESHIFT Nb -7 Ta -8"
 *     and the line): refused the same two ways; the run that includes
 *     old.upgraded.tadah takes the potential's values.
 * Before: the runs read the potentials, with the format line or without,
 * and a WARNING named the line ("... is a potential (it has WEIGHTS): its
 * ESHIFT_DBATOM true prepared the training data of the fit that wrote it,
 * not of this run, and is ignored ..."), with where the ESHIFT of the run
 * came from; no potential that a reader takes holds the line now: the
 * refusal checks fail. */
TEST_CASE("tadah train: beside a FITMODE block, a potential's ESHIFT toggle "
          "is refused, and the upgrade of the potential takes the ESHIFT "
          "where the run took it",
          "[TadahCLI][fitmode][eshift][retrain]") {
  Scratch s;
  write_data();
  write("plain.train", kArch + fitmode("", block("", "varied.db")));
  train("plain.train", "plain.tadah");
  // The refusals of @p config, which includes @p potential, @p from with
  // the line ESHIFT_DBATOM true; then the run of @p config with the file
  // that tadah upgrade writes from it, which names no line of it.
  const auto refused_then_upgraded = [](const std::string &from,
                                        const std::string &potential,
                                        const std::string &config,
                                        const std::string &text,
                                        const std::string &out) {
    write(potential, slurp(from) + "ESHIFT_DBATOM true\n");
    write(config, "CONFIG  " + potential + "\n" + text);
    CHECK(refusal(config) ==
          "Key ESHIFT_DBATOM on line " +
              std::to_string(line_count(potential)) + " of " + potential +
              " (CONFIG on line 1 of " + config +
              ") is not accepted here: ESHIFT_DBATOM is a setting of a fit, "
              "and a potential with the line POTENTIAL_FORMAT 1 holds the "
              "keys of its model alone. A potential of an earlier release, a "
              "file without the POTENTIAL_FORMAT line, is written in this "
              "format by tadah upgrade");
    write_without_format_line(from, potential, "ESHIFT_DBATOM true\n");
    const std::string upgraded =
        potential.substr(0, potential.size() - 6) + ".upgraded.tadah";
    CHECK(refusal(config) ==
          potential + " (CONFIG on line 1 of " + config +
              ") has WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade -p " +
              potential + " -o " + upgraded +
              " writes it with the line, and the CONFIG line then names the "
              "new file.");
    const CliRun u =
        run_tadah({"tadah", "upgrade", "-p", potential, "-o", upgraded});
    INFO(u.what << u.err);
    REQUIRE(u.status == 0);
    write(config, "CONFIG  " + upgraded + "\n" + text);
    const CliRun r = train(config, out);
    CHECK((r.out + r.err).find("is a potential") == std::string::npos);
  };
  refused_then_upgraded("plain.tadah", "toggle.tadah", "line.train",
                        "ESHIFT  Nb -7.6 Ta -8.9\n" +
                            fitmode("", block("", "varied.db")),
                        "line.tadah");
  CHECK(key_values("line.tadah", "ESHIFT") == "Nb -7.6 Ta -8.9");

  write("base.train", kArch + "ESHIFT     Nb -7 Ta -8\n" +
                          fitmode("", block("", "varied.db")));
  train("base.train", "base.tadah");
  refused_then_upgraded("base.tadah", "old.tadah", "pot.train",
                        "\n" + fitmode("", block("", "varied.db")),
                        "pot.tadah");
  CHECK(key_values("pot.tadah", "ESHIFT") == "Nb -7 Ta -8");
}

/* Pins: the writer of a configuration of today's form writes no line of a
 * toggle that today's fit does not act on, so that tadah train runs what
 * it writes, and the potential is that of today's run:
 *   - old.train, "ESHIFT Nb -7.6 Ta -8.9" and "ESHIFT_DBATOM true": the text
 *     holds the ESHIFT line and no ESHIFT_DBATOM, and its fit writes ESHIFT
 *     Nb -7.6 Ta -8.9, as today's run of old.train, which takes the line;
 *   - both.train, ESHIFT_ATOM true and ESHIFT_DBATOM true on atoms.db: the
 *     text holds ESHIFT_ATOM true alone, and both fits derive Nb -1.5015 Ta
 *     -2;
 *   - pot.train, "CONFIG pot.tadah" (a potential of "ESHIFT Nb -7 Ta -8"),
 *     a DBFILE line and ESHIFT_DBATOM true: no toggle in the text, and both
 *     fits keep Nb -7 Ta -8.
 * Before the fix: the text held the toggles, and tadah train refused the
 * first two texts and derived another ESHIFT from the third. */
TEST_CASE("the writer: a toggle of ESHIFT that today's fit does not act on "
          "gives no line",
          "[fitmode_writer][eshift]") {
  Scratch s;
  write_data();
  const auto check = [](const std::string &config, const std::string &absent,
                        const std::string &eshift) {
    INFO(config);
    // The fit of today's form, which tadah train refuses
    // (fit_without_block.h).
    tadah_tests::fit_without_block(config, "today.tadah");
    CHECK(key_values("today.tadah", "ESHIFT") == eshift);
    const tadah::mlip::fit::WrittenConfiguration written =
        tadah::mlip::fit::write_configuration(
            tadah::mlip::fit::WriterInput{config, {}, "", ""});
    const std::string text = written.text();
    INFO(text);
    CHECK(text.find("FITMODE") != std::string::npos);
    CHECK(text.find(absent) == std::string::npos);
    write("written.train", text);
    train("written.train", "written.tadah");
    CHECK(key_values("written.tadah", "ESHIFT") == eshift);
    return text;
  };
  write("old.train", "DBFILE     varied.db\n" + kArch +
                         "ESHIFT     Nb -7.6 Ta -8.9\n" +
                         "ESHIFT_DBATOM  true\n");
  CHECK(check("old.train", "ESHIFT_DBATOM", "Nb -7.6 Ta -8.9")
            .find("ESHIFT     Nb -7.6 Ta -8.9") != std::string::npos);
  write("both.train", "DBFILE     atoms.db\n" + kArch +
                          "ESHIFT_ATOM    true\n" + "ESHIFT_DBATOM  true\n");
  CHECK(check("both.train", "ESHIFT_DBATOM", "Nb -1.5015 Ta -2")
            .find("ESHIFT_ATOM") != std::string::npos);
  write("base.train", kArch + "ESHIFT     Nb -7 Ta -8\n" +
                          fitmode("", block("", "varied.db")));
  train("base.train", "pot.tadah");
  write("pot.train", "CONFIG     pot.tadah\n" +
                         std::string("DBFILE     varied.db\n") +
                         "ESHIFT_DBATOM  true\n");
  check("pot.train", "ESHIFT_DBATOM", "Nb -7 Ta -8");
}

#ifdef TADAH_ENABLE_SOLVERS

namespace {

/* A nested fit of the architecture: ESHIFT_DBATOM true on line 12, the
 * DATA blocks train (varied.db) and val (@p val), a grid of two points of
 * the FIT line @p fit (line 26), RCUT2B by default. Its lines are joined
 * from parts, so that no literal of this file reads as a target file. */
std::string nest(const std::string &val,
                 const std::string &fit = "RCUT2B (1) 4.5 5.5") {
  return kArch + "FITMODE\n" + "    STRATEGY  NFP\n" + kDbatom +
         block("train", "varied.db") + block("val", val) + "    STAGE1\n" +
         "        TRAINING  train\n" + "    ENDSTAGE1\n" + "    STAGE2\n" +
         "        VALIDATION  val\n" + "        FIT  " + fit + "\n" +
         "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" +
         "            LIB    TADAH\n" + "            ALGO   GRID\n" +
         "            PARAM  GRID_POINTS 2\n" + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

}  // namespace

/* Pins: a nested fit derives its ESHIFT from its training data alone, as a
 * plain fit of them derives it: pot_nfp.tadah of nest.train (ESHIFT_DBATOM
 * true, training data varied.db, validation data val.db, three cells 0.4
 * eV above their compositions) has the ESHIFT of the plain fit of
 * varied.db, and its start report says "ESHIFT derived by ESHIFT_DBATOM
 * [line 12] from train: 8 structures with an energy; ...". Validation data
 * of an element that the training data lack (val_w.db, a cell of W) are
 * refused, as before: "ESHIFT has no value for W, an element of the data
 * (Nb Ta W): it gives Nb Ta".
 * Before the fix: the report said "ESHIFT derived by ESHIFT_DBATOM [line
 * 12]: ..." without its block and count: that check fails. */
TEST_CASE("tadah train: a nested fit derives the ESHIFT that a plain fit of "
          "its training data derives",
          "[TadahCLI][fitmode][eshift][nfp]") {
  Scratch s;
  write_data();
  const std::string derived = derived_from("varied.db");
  write("nest.train", nest("val.db"));
  CHECK(transforms(dry_run("nest.train")) ==
        "LSCALE 1 [default] ESHIFT derived by ESHIFT_DBATOM [line 12] from "
        "train: 8 structures with an energy; " + derived);
  const CliRun r = run_tadah({"tadah", "train", "-c", "nest.train", "-v", "0"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(key_values("pot_nfp.tadah", "ESHIFT") == derived);

  write("val_w.db", slurp("val.db") +
                        cell("W", {"W", "W", "Ta", "Ta"}, 0.02, 0.0));
  write("nest_w.train", nest("val_w.db"));
  CHECK(refusal("nest_w.train", false) ==
        "ESHIFT has no value for W, an element of the data (Nb Ta W): it "
        "gives Nb Ta");
}

#endif  // TADAH_ENABLE_SOLVERS
