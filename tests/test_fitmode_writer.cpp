// SPDX-License-Identifier: LGPL-2.1-or-later
// The writer (tadah/mlip/fit/writer.h): a configuration of a plain fit of
// today, read by today's parser with today's options of tadah train,
// written in the current form with its FITMODE block.
// - Each shipped configuration of a plain fit (the Quick Start page and
//   examples/CLI), written, holds the block and no key of it outside,
//   passes tadah train --dry-run and gives the potential of today, key line
//   for key line; the text of esigma.train, which includes config.train,
//   is that file with the lines of the block in their places, and the map
//   names the line of today that each line holds.
// - The configurations of examples/CLI (balance_table, blip_embedding and
//   train_predict), of the Quick Start page and the retrain configuration
//   of the training page (quickstart/retrain.train) are shipped with the
//   block: each is, but for its comments, its blank lines and the blanks
//   between the words of a line, the text that the writer writes of its
//   form without the block, kept in fitmode_writer/without_block, and holds
//   the block, passes tadah train --dry-run, gives the potential of that
//   form and has no line above 80 characters, the width of a code line of a
//   page. Before their conversion: the shipped file is the form without the
//   block, and the comparison with the written text fails;
//   quickstart/retrain.train does not exist. The Quick Start's text as the
//   writer writes it has six lines above 80 characters, which the width
//   check refuses.
// - The written text can be shipped as it comes: a line moved into the
//   block keeps its comment at the column of its file when the indented
//   text ends two blanks before it, else two blanks after the text, and so
//   do the comment lines that continue it; a number of an included
//   potential is in the shortest form that reads back as the same number,
//   and a setting of it at its default gives no line (ALPHA and BETA at
//   theirs in a stage of FIT LAMBDA alone, which gives their default), while
//   a line of the configuration keeps its values as written, a default too;
//   the one DATA block has no ID line. The text of the forms without the
//   block of examples/CLI/train_predict, of the Quick Start page and of the
//   retrain configuration of the training page (CONFIG pot.tadah of the
//   Quick Start page) is held word for word. Before the fix of ALPHA and
//   BETA: a retrain with a fixed LAMBDA from a potential with ALPHA 1 and
//   BETA 1 gives a potential without them; a potential's -0 is taken for
//   the default 0.
//   Before that fix: the comment keeps its distance from the key, and the
//   indentation pushes it right; the potential's numbers keep their 18
//   digits, and its defaults their lines; the DATA block has ID train.
// - ALPHA and BETA beside FORM KERNEL, which the kernel fit does not read
//   and tadah train refuses there, give no line at any value, of the
//   configuration and of an included potential alike, but the note of that
//   refusal in its words; the text runs and gives today's potential but for
//   those two lines. Beside M_BLR and M_KRR of implementation 1 the lines
//   stay as written. Before that fix: ALPHA 2 stays, and tadah train
//   refuses the text at its line; ALPHA 1 is left out without a note.
// - An input that today's parser refuses is refused with today's message.
// - A line of a retired weight key stays as it was at the top level, under
//   its note, and tadah train refuses the written text at that line, with
//   the refusal of today.
// - An included potential keeps its CONFIG line, and none of its lines is
//   copied but those that today's retrain reads from it into the block;
//   a configuration file that is itself a potential is included. Such a
//   potential is of an earlier release, which held the settings of its fit
//   as key lines and had no format line (earlier_form()): a potential that
//   tadah train writes holds the keys of its architecture alone. Its
//   CONFIG line names the file that tadah upgrade writes from it, which a
//   run of the text includes (upgrade_included()).
// - The options of tadah train that set a key are the lines of their keys.
// - A HEALTH_LOG line, which no stage of a plain fit reads and tadah train
//   refuses in its block, gives no line, nor does its comment. Before that
//   fix: the line stands directly in FITMODE, and tadah train refuses the
//   text at that line.
// - OALGO, LAMBDA -1, FIXINDEX with FIXWEIGHT and the third value of MODEL
//   are the lines of the block that give the same fit.
// - What today's fit refuses gives no text that fits: an implementation of
//   M_KRR other than 1 and 2, in the configuration or in an included
//   potential, is refused with today's message; FIXINDEX without FIXWEIGHT
//   stays a line that tadah train refuses. The third value of MODEL
//   M_BLR, which no fit reads, gives no FORM line.
// The potential of today's form, and its refusal, are those of the plain
// fit of its context (fit_without_block.h), since tadah train refuses a
// configuration without the block.
// Before the fix: the header tadah/mlip/fit/writer.h does not exist. Before
// the fixes of the third value of MODEL and of FIXINDEX alone: MODEL M_KRR
// Kern_Linear 3 is written as implementation 1, MODEL M_BLR BF_Linear 2
// gets FORM KERNEL, which tadah train refuses, and FIXINDEX alone beside a
// potential is written as FIX WEIGHTS without values, which fits.
#include "catch2/catch.hpp"
#include "earlier_quickstart_potential.h"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/potential_format.h>
#include <tadah/core/retired_keys.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/writer.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif
#ifndef TADAH_QUICKSTART_DIR
#error "TADAH_QUICKSTART_DIR must name docs/source/quickstart of the source tree"
#endif
#ifndef TADAH_CLI_EXAMPLES_DIR
#error "TADAH_CLI_EXAMPLES_DIR must name examples/CLI of the source tree"
#endif
#ifndef TADAH_WITHOUT_BLOCK_DIR
#error "TADAH_WITHOUT_BLOCK_DIR must name tests/fitmode_writer/without_block"
#endif

namespace {

namespace fs = std::filesystem;
using tadah::mlip::fit::WriterInput;
using tadah::mlip::fit::WrittenConfiguration;
using tadah::mlip::fit::WrittenLine;
using tadah::mlip::fit::write_configuration;

/* A scratch directory, the working directory of a case; restored and
 * removed on exit. */
struct Scratch {
  fs::path root, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_fitmode_writer_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

/* The files of the directory @p source, as links in a scratch directory,
 * which is the working directory; with @p inputs, a directory of
 * configurations, its files in place of those of the same name. */
struct Shipped : Scratch {
  explicit Shipped(const fs::path &source, const std::string &name,
                   const fs::path &inputs = fs::path())
      : Scratch(name) {
    for (const auto &e : fs::directory_iterator(source))
      if (e.is_regular_file())
        fs::create_symlink(fs::absolute(e.path()),
                           root / e.path().filename());
    if (!inputs.empty())
      for (const auto &e : fs::directory_iterator(inputs)) {
        fs::remove(root / e.path().filename());
        fs::create_symlink(fs::absolute(e.path()),
                           root / e.path().filename());
      }
    fs::current_path(root);
  }
};

/* The layout of the tutorial: data/ with the datasets of unit 1 and
 * tutorial/unit1/, the working directory, where the configurations name
 * the data as ../../data/. */
struct Unit1 : Scratch {
  explicit Unit1(const std::string &name) : Scratch(name) {
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "unit1");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "tutorial" / "unit1");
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
  std::remove("run.stdout");
  std::remove("run.stderr");
  return r;
}

/* Runs tadah train -c @p config -o @p out -v 0 and requires status 0. A
 * configuration without a FITMODE block, which tadah train refuses, is the
 * plain fit of its context with the options @p keys
 * (fit_without_block.h): the potential of today's form. */
void train(const std::string &config, const std::string &out,
           const tadah_tests::OptionKeys &keys = {}) {
  if (!tadah_tests::has_fitmode_line(config)) {
    tadah_tests::fit_without_block(config, out, keys);
    return;
  }
  REQUIRE(keys.empty());
  const CliRun r =
      run_tadah({"tadah", "train", "-c", config, "-o", out, "-v", "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The refusal of tadah train @p args: what it prints after "ERROR: ", ""
 * when it is not refused. */
std::string refusal(std::vector<std::string> args) {
  args.insert(args.begin(), {"tadah", "train"});
  const CliRun r = run_tadah(args);
  if (r.status == 0)
    return std::string();
  std::string text = r.what.empty() ? r.err : r.what;
  if (text.rfind("ERROR: ", 0) == 0)
    text = text.substr(7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* The key lines of the potential file @p path: its lines that are no
 * comment and not blank, in order. */
std::vector<std::string> key_lines(const std::string &path) {
  std::vector<std::string> out;
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The first word of @p line, empty for none. */
std::string first_word(const std::string &line) {
  std::istringstream words(line);
  std::string w;
  words >> w;
  return w;
}

/* The number, from 1, of the line of @p written that is @p text; 0 for
 * none. */
std::size_t number_of(const WrittenConfiguration &written,
                      const std::string &text) {
  for (std::size_t i = 0; i < written.lines.size(); ++i)
    if (written.lines[i].text == text)
      return i + 1;
  return 0;
}

const WrittenLine &line_at(const WrittenConfiguration &written,
                           const std::string &text) {
  const std::size_t n = number_of(written, text);
  INFO(text);
  REQUIRE(n > 0);
  return written.lines[n - 1];
}

/* The lines of @p written before its FITMODE line. */
std::vector<std::string> top_level(const WrittenConfiguration &written) {
  std::vector<std::string> out;
  for (const WrittenLine &l : written.lines) {
    if (l.text == "FITMODE")
      break;
    out.push_back(l.text);
  }
  return out;
}

/* The text of @p written from its FITMODE line. */
std::string block_of(const WrittenConfiguration &written) {
  std::string out;
  bool in = false;
  for (const WrittenLine &l : written.lines) {
    in = in || l.text == "FITMODE";
    if (in)
      out += l.text + "\n";
  }
  return out;
}

/* The width of the first line of the file @p path whose first word is
 * @p key; 0 for none. */
std::size_t width_of(const std::string &path, const std::string &key) {
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (first_word(line) == key)
      return line.size();
  return 0;
}

/* Requires that @p written has one FITMODE block, at its end, and no line
 * of a key of the block before it. */
void require_block(const WrittenConfiguration &written) {
  REQUIRE(number_of(written, "FITMODE") > 0);
  CHECK(written.lines.back().text == "ENDFITMODE");
  for (const std::string &l : top_level(written)) {
    const std::string key = first_word(l);
    for (const char *moved :
         {"DBFILE", "WDBFILE", "EFILTER", "FFILTER", "ZERO_COM_FORCE",
          "ENERGY", "FORCE", "STRESS", "ESIGMA", "FSIGMA", "SSIGMA", "LAMBDA",
          "OALGO", "FIXINDEX", "FIXWEIGHT", "VERBOSE", "OUTFILE"}) {
      INFO(l);
      CHECK(key != moved);
    }
  }
}

/* Writes, with tadah upgrade, the file that the CONFIG line of the text
 * @p written names for each potential without the format line that it
 * includes (WrittenConfiguration::upgraded), so that a run of the text
 * includes it. */
void upgrade_included(const WrittenConfiguration &written) {
  for (const std::string &old : written.upgraded) {
    const std::string upgraded = tadah::core::upgraded_path(old);
    std::remove(upgraded.c_str());
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", old, "-o",
                                upgraded});
    INFO(u.what + u.err);
    REQUIRE(u.status == 0);
  }
}

/* A shipped configuration @p file: written as written.train, it passes
 * tadah train --dry-run and gives the potential of today. */
WrittenConfiguration require_shipped(const std::string &file) {
  train(file, "today.tadah");
  const WrittenConfiguration written = write_configuration({file, {}});
  require_block(written);
  upgrade_included(written);
  write("written.train", written.text());
  const CliRun dry = run_tadah({"tadah", "train", "-c", "written.train",
                                "--dry-run"});
  INFO(written.text() + dry.what + dry.err);
  CHECK(dry.status == 0);
  CHECK(dry.out.find("tadah train --dry-run: written.train passed the "
                     "checks before a run") != std::string::npos);
  train("written.train", "written.tadah");
  CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
  return written;
}

/* The lines of the text @p text, as a configuration that the writer wrote
 * (no line with its origin). */
WrittenConfiguration lines_of(const std::string &text) {
  WrittenConfiguration c;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line))
    c.lines.push_back({line, {}, {}});
  return c;
}

/* The lines of the text @p text that hold more than a comment, each
 * without its comment and with one blank between its words, after its
 * indentation: the text as a fit reads it, but for the comments, the blank
 * lines and the alignment of values, which a shipped file sets by hand. */
std::vector<std::string> key_text(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    line = line.substr(0, line.find('#'));
    const std::size_t lead = line.find_first_not_of(" \t");
    if (lead == std::string::npos)
      continue;
    std::istringstream words(line.substr(lead));
    std::string w, joined;
    while (words >> w)
      joined += (joined.empty() ? "" : " ") + w;
    out.push_back(line.substr(0, lead) + joined);
  }
  return out;
}

/* The shipped configuration @p file of the directory @p dir, which the
 * working directory holds without its FITMODE block (Shipped with the
 * directory of that example under TADAH_WITHOUT_BLOCK_DIR): the shipped
 * file is the text that the writer writes of that form, but for comments,
 * blank lines and the blanks between words (key_text()), it holds the
 * block and no key of it outside, it passes tadah train --dry-run and
 * gives the potential of that form, and no line of it is above 80
 * characters, the width of a code line of a page that includes it. A
 * potential of an earlier release that the form includes is named in the
 * shipped file by its own name, where the text names the file that tadah
 * upgrade writes from it: the shipped potential is of the current format,
 * and the run of the shipped file includes that upgrade by that name. */
WrittenConfiguration require_converted(const fs::path &dir,
                                       const std::string &file) {
  const WrittenConfiguration written = require_shipped(file);
  const std::string shipped = slurp(dir / file);
  INFO((dir / file).string() + ":\n" + shipped);
  require_block(lines_of(shipped));
  std::string named = written.text();
  for (const std::string &old : written.upgraded) {
    const std::string upgraded = tadah::core::upgraded_path(old);
    for (std::size_t at = named.find(" " + upgraded + "\n");
         at != std::string::npos; at = named.find(" " + upgraded + "\n"))
      named.replace(at + 1, upgraded.size(), old);
    fs::remove(old);
    fs::copy_file(upgraded, old);
  }
  CHECK(key_text(shipped) == key_text(named));
  for (const WrittenLine &l : lines_of(shipped).lines) {
    INFO(l.text);
    CHECK(l.text.size() <= 80);
  }
  write("shipped.train", shipped);
  const CliRun dry = run_tadah({"tadah", "train", "-c", "shipped.train",
                                "--dry-run"});
  INFO(dry.what + dry.err);
  CHECK(dry.status == 0);
  CHECK(dry.out.find("tadah train --dry-run: shipped.train passed the "
                     "checks before a run") != std::string::npos);
  train("shipped.train", "shipped.tadah");
  CHECK(key_lines("shipped.tadah") == key_lines("today.tadah"));
  return written;
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

const char *const kTrain = "DBFILE     ../../data/ta_eos_train.tadahdb\n";

/* unit1/config.train as the tutorial ships it, with the lines @p more. */
std::string unit1(const std::string &more = "") {
  return slurp(fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1" /
               "config.train") +
         more;
}

/* The potential @p path in the form of an earlier release, which held the
 * settings of its fit as key lines and had no format line (a potential
 * that tadah train writes holds the keys of its architecture alone, and the
 * writer converts a configuration that includes an earlier one): its
 * format line is left out, and each line of @p lines replaces the key line
 * of its key, or is added after the last. */
void earlier_form(const std::string &path,
                  const std::vector<std::string> &lines) {
  std::string text = slurp(path);
  const std::size_t format = text.find("POTENTIAL_FORMAT 1\n");
  if (format != std::string::npos)
    text.erase(format, std::string("POTENTIAL_FORMAT 1\n").size());
  for (const std::string &l : lines) {
    std::istringstream words(l);
    std::string key;
    words >> key;
    const std::size_t at = text.find("\n" + key + " ");
    if (at == std::string::npos) {
      if (!text.empty() && text.back() != '\n')
        text += "\n";
      text += l + "\n";
    } else {
      text.replace(at + 1, text.find('\n', at + 1) - at - 1, l);
    }
  }
  write(path, text);
}

/* The key lines of the objective and of OALGO that the potential of a fit
 * of kTrain held in an earlier release, the defaults among them, each
 * number with 18 digits: ESIGMA @p esigma, LAMBDA @p lambda and OALGO
 * @p oalgo, the others at their defaults. */
std::vector<std::string> earlier_fit_lines(const std::string &esigma,
                                           const std::string &lambda,
                                           const std::string &oalgo) {
  return {"ENERGY            true",
          "ENORM             ATOM",
          "ESIGMA            " + esigma,
          "FORCE             false",
          "FSIGMA            0.100000000000000006   0",
          "LAMBDA            " + lambda,
          "SSIGMA            0.5   0",
          "OALGO             " + oalgo};
}

/* Requires that the configuration @p today, written by the writer, gives
 * the potential that it gives today; returns the written text. */
WrittenConfiguration same_potential(const std::string &today) {
  write("today.train", today);
  train("today.train", "today.tadah");
  const WrittenConfiguration written = write_configuration({"today.train", {}});
  require_block(written);
  upgrade_included(written);
  write("written.train", written.text());
  train("written.train", "written.tadah");
  INFO(written.text());
  CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
  return written;
}

}  // namespace

TEST_CASE("the writer: examples/CLI/train_predict ships the configuration "
          "that the writer writes of its form without the FITMODE block, "
          "which gives the potential of that form",
          "[fitmode_writer]") {
  const fs::path example = fs::path(TADAH_CLI_EXAMPLES_DIR) / "train_predict";
  Shipped dir(example, "train_predict",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "train_predict");
  const WrittenConfiguration written =
      require_converted(example, "config.train");
  CHECK(line_at(written, "            LIB TADAH").from.front().first == 12);
  // The comment of LAMBDA at its column, the line as wide as it was; the
  // one DATA block without an ID; OALGO 1, which the file gives, the lines
  // of its algorithm.
  const std::string lambda =
      "            LAMBDA   1e-7      # a small ridge: the fit follows the "
      "data";
  CHECK(line_at(written, lambda).text.size() == width_of("config.train",
                                                         "LAMBDA"));
  const std::string solver = "        SOLVER\n"
                             "            LIB TADAH\n"
                             "            ALGO SVD\n"
                             "        ENDSOLVER\n";
  CHECK(block_of(written) == "FITMODE\n"
                             "    DATA\n"
                             "        DBFILE   tdata.db\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        OBJECTIVE\n" +
                                 lambda + "\n" +
                                 "        ENDOBJECTIVE\n" + solver +
                                 "    ENDSTAGE1\n"
                                 "ENDFITMODE\n");
}

TEST_CASE("the writer: examples/CLI/blip_embedding ships the configuration "
          "that the writer writes of its form without the FITMODE block, "
          "which gives the potential of that form",
          "[fitmode_writer]") {
  const fs::path example =
      fs::path(TADAH_CLI_EXAMPLES_DIR) / "blip_embedding";
  Shipped dir(example, "blip_embedding",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "blip_embedding");
  require_converted(example, "config.train");
}

TEST_CASE("the writer: examples/CLI/balance_table ships the configurations "
          "that the writer writes of their forms without the FITMODE "
          "block, which give the potentials of those forms; esigma.train "
          "holds config.train in place of its CONFIG line",
          "[fitmode_writer]") {
  const fs::path example =
      fs::path(TADAH_CLI_EXAMPLES_DIR) / "balance_table";
  Shipped dir(example, "balance_table",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "balance_table");
  SECTION("config.train") { require_converted(example, "config.train"); }
  SECTION("esigma.train") {
    const WrittenConfiguration written =
        require_converted(example, "esigma.train");
    // The architecture lines as they stand, with their comments, then the
    // block: each line of a key of it with its comments, in the order of
    // the files; OALGO 3 with LAMBDA 0 is ALGO SVD_EVIDENCE.
    const std::string solver = "        SOLVER\n"
                               "            LIB TADAH\n"
                               "            ALGO SVD_EVIDENCE\n"
                               "        ENDSOLVER\n";
    CHECK(written.text() ==
          "# The fit of config.train with energies ten times tighter than "
          "the\n"
          "# default error scale of 1 meV/atom.\n"
          "\n"
          "INIT2B   true\n"
          "TYPE2B   D2_Blip5 8 8 Ta Ta    # 8 radial functions: 8 "
          "coefficients\n"
          "RCTYPE2B Cut_Poly7             # smooth to the 3rd derivative at "
          "RCUT2B\n"
          "RCUT2B   5.3\n"
          "SGRID2B  GEOM 8 0.15 2.25\n"
          "CGRID2B  LIN 8 1.0 5.3\n"
          "\n"
          "MODEL    M_BLR BF_Linear\n"
          "BIAS     true                  # one more coefficient, a constant "
          "energy\n"
          "                               # per atom: only the energies "
          "determine it\n"
          "\n"
          "# ESIGMA (1 meV/atom) and FSIGMA (0.1 eV/A) keep their defaults.\n"
          "\n"
          "FITMODE\n"
          "    DATA\n"
          "        DBFILE   tdata.db\n"
          "    ENDDATA\n"
          "    STAGE1\n"
          "        OBJECTIVE\n"
          "            # Each cell has one energy and 162 force components: "
          "the fit counts\n"
          "            # 100 energies and 16200 force components.\n"
          "            FORCE    true\n"
          "            LAMBDA   0         # no ridge: the prior has no "
          "share\n"
          "            ESIGMA   0.1\n"
          "        ENDOBJECTIVE\n" +
              solver +
              "    ENDSTAGE1\n"
              "ENDFITMODE\n");
    // The map: each line by the line of today that it holds, in its file
    // and with the CONFIG line that includes the file.
    const WrittenLine &dbfile = line_at(written, "        DBFILE   tdata.db");
    REQUIRE(dbfile.from.size() == 1);
    CHECK(dbfile.from[0].file == "config.train");
    CHECK(dbfile.from[0].first == 1);
    REQUIRE(dbfile.from[0].included_by.size() == 1);
    CHECK(dbfile.from[0].included_by[0].file == "esigma.train");
    CHECK(dbfile.from[0].included_by[0].first == 3);
    const WrittenLine &esigma = line_at(written, "            ESIGMA   0.1");
    REQUIRE(esigma.from.size() == 1);
    CHECK(esigma.from[0].file == "esigma.train");
    CHECK(esigma.from[0].first == 4);
    CHECK(esigma.from[0].included_by.empty());
    const WrittenLine &algo = line_at(written, "            ALGO SVD_EVIDENCE");
    REQUIRE(algo.from.size() == 1);
    CHECK(algo.from[0].file == "config.train");
    CHECK(algo.from[0].first == 17);
    CHECK(line_at(written, "MODEL    M_BLR BF_Linear").from[0].first == 14);
    CHECK(line_at(written, "FITMODE").from.empty());
  }
}

TEST_CASE("the writer: the Quick Start page ships the configuration that "
          "the writer writes of its form without the FITMODE block, which "
          "gives the potential of that form",
          "[fitmode_writer]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "quickstart",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  const WrittenConfiguration written =
      require_converted(TADAH_QUICKSTART_DIR, "config.train");
  // Each comment at column 37, as those of the architecture lines, each
  // line as wide as it was.
  const std::string dbfile = "        DBFILE     db.train         # bcc "
                             "Ta MD snapshots at one volume";
  const std::string stress = "            STRESS     true         # fit "
                             "stresses too: they set a0";
  const std::string lambda = "            LAMBDA     1e-7         # a "
                             "small ridge: the fit follows the data";
  CHECK(line_at(written, dbfile).text.size() ==
        width_of("config.train", "DBFILE"));
  CHECK(line_at(written, stress).text.size() ==
        width_of("config.train", "STRESS"));
  CHECK(line_at(written, lambda).text.size() ==
        width_of("config.train", "LAMBDA"));
  CHECK(block_of(written) == "FITMODE\n"
                             "    DATA\n" +
                                 dbfile + "\n" +
                                 "    ENDDATA\n"
                                 "    STAGE1\n"
                                 "        OBJECTIVE\n" +
                                 stress + "\n" + lambda + "\n" +
                                 "        ENDOBJECTIVE\n"
                                 "    ENDSTAGE1\n"
                                 "ENDFITMODE\n");
}

TEST_CASE("the writer: the training page ships the retrain configuration "
          "that the writer writes of its form without the FITMODE block, 15 "
          "lines that include the potential of the Quick Start page and give "
          "the potential of that form",
          "[fitmode_writer]") {
  // Its datasets are those of the Quick Start, by the names of its page.
  Shipped dir(TADAH_QUICKSTART_DIR, "retrain",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  // The form without the block includes the potential of its release, which
  // held the settings of its fit as key lines.
  tadah_tests::write_earlier_quickstart_potential("pot.tadah");
  const WrittenConfiguration written =
      require_converted(TADAH_QUICKSTART_DIR, "retrain.train");
  // The potential's settings of the fit but LAMBDA and STRESS are at their
  // defaults: no line. Its LAMBDA, 9.99999999999999955e-08, in the shortest
  // form that reads back as the same number. The CONFIG line names the file
  // that tadah upgrade writes from the potential, which has no format line;
  // the page names the Quick Start potential, of the current format, whose
  // key lines those of that file are.
  CHECK(written.upgraded == std::vector<std::string>{"pot.tadah"});
  CHECK(key_lines("pot.upgraded.tadah") ==
        key_lines(fs::path(TADAH_QUICKSTART_DIR) / "pot.tadah"));
  CHECK(written.text() == "CONFIG pot.upgraded.tadah\n"
                          "\n"
                          "FITMODE\n"
                          "    DATA\n"
                          "        DBFILE db.train db.predict\n"
                          "        WDBFILE 1 0.5\n"
                          "        EFILTER -9 -2\n"
                          "    ENDDATA\n"
                          "    STAGE1\n"
                          "        OBJECTIVE\n"
                          "            LAMBDA 1e-07\n"
                          "            STRESS true\n"
                          "        ENDOBJECTIVE\n"
                          "    ENDSTAGE1\n"
                          "ENDFITMODE\n");
  CHECK(written.lines.size() == 15);
}

TEST_CASE("the writer: an input that today's parser refuses is refused "
          "with today's message",
          "[fitmode_writer]") {
  Unit1 dir("refused");
  struct Case {
    const char *name;
    std::string config;
    std::vector<std::string> option;  // the option of tadah train
    std::map<std::string, std::vector<std::string>> key;  // its key
  };
  const std::vector<Case> cases{
      {"an unknown key", unit1("FORCES true\n"), {}, {}},
      {"a value that its key does not take", unit1("FORCE maybe\n"), {}, {}},
      {"a CONFIG line of a file that does not open",
       "CONFIG missing.train\n" + std::string(kTrain), {}, {}},
      {"a line of the option --dry-run", unit1("DRY_RUN true\n"), {}, {}},
      {"a key of one value set twice", unit1("ESIGMA 2\nESIGMA 3\n"), {}, {}},
      {"a retired option", unit1(), {"--wdbfile-auto", "0.5"},
       {{"WDBFILE_AUTO", {"0.5"}}}},
  };
  for (const Case &c : cases) {
    INFO(c.name);
    write("bad.train", c.config);
    std::vector<std::string> args{"-c", "bad.train"};
    args.insert(args.end(), c.option.begin(), c.option.end());
    const std::string today = refusal(args);
    REQUIRE_FALSE(today.empty());
    WriterInput input{"bad.train", c.key};
    std::string text;
    try {
      write_configuration(input);
    } catch (const std::runtime_error &e) {
      text = e.what();
    }
    CHECK(text == today);
  }
}

TEST_CASE("the writer: a line of a retired weight key stays as it was, "
          "under its note, and tadah train refuses the written text at that "
          "line, with the refusal of today",
          "[fitmode_writer]") {
  Unit1 dir("retired");
  // Lines 12 and 13 of config.train.
  write("config.train", unit1("EWEIGHT    1.0\n"
                              "FWEIGHT    100   # forces\n"));
  const std::string today =
      tadah_tests::refusal_without_block("config.train", "t.tadah");
  REQUIRE(today.find("EWEIGHT 1.0 (line 12 of config.train)") !=
          std::string::npos);
  const WrittenConfiguration written =
      write_configuration({"config.train", {}});
  require_block(written);
  const std::vector<std::string> top = top_level(written);
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  std::string expected = today;
  for (const std::pair<std::string, std::string> &retired :
       std::vector<std::pair<std::string, std::string>>{
           {"EWEIGHT", "EWEIGHT    1.0"},
           {"FWEIGHT", "FWEIGHT    100   # forces"}}) {
    INFO(retired.second);
    const auto at = std::find(top.begin(), top.end(), retired.second);
    REQUIRE(at != top.end());
    // The note: comment lines of the text of the key, right above it.
    std::string note;
    auto first = at;
    while (first != top.begin() && (first - 1)->rfind("# ", 0) == 0)
      --first;
    for (auto l = first; l != at; ++l)
      note += (note.empty() ? "" : " ") + l->substr(2);
    CHECK(note == tadah::core::retired_key_text(retired.first,
                                                keys.at(retired.first)));
    const std::size_t n = static_cast<std::size_t>(at - top.begin()) + 1;
    CHECK(written.lines[n - 1].from.front().first ==
          (retired.first == "EWEIGHT" ? 12u : 13u));
    const std::string old =
        "(line " + std::string(retired.first == "EWEIGHT" ? "12" : "13") +
        " of config.train";
    const std::size_t p = expected.find(old);
    REQUIRE(p != std::string::npos);
    expected.replace(p, old.size(),
                     "(line " + std::to_string(n) + " of written.train");
  }
  write("written.train", written.text());
  CHECK(refusal({"-c", "written.train", "-o", "w.tadah"}) == expected);
  CHECK(refusal({"-c", "written.train", "--dry-run"}) == expected);
  CHECK_FALSE(fs::exists("w.tadah"));
}

TEST_CASE("the writer: an included potential keeps its CONFIG line, and "
          "today's retrain reads its settings of the fit into the block",
          "[fitmode_writer]") {
  Unit1 dir("potential");
  SECTION("M_BLR with QR, a ridge and an error scale") {
    write("base.train", std::string(kArch) + kTrain +
                            "ESIGMA     2\n"
                            "LAMBDA     1e-6\n"
                            "OALGO      2\n");
    train("base.train", "pot.tadah");
    earlier_form("pot.tadah",
                 earlier_fit_lines("2", "9.99999999999999955e-07", "2"));
    const std::string pot = slurp("pot.tadah");
    write("retrain.train", "CONFIG  pot.tadah\n"
                           "DBFILE  ../../data/ta_eos_val.tadahdb\n");
    train("retrain.train", "today.tadah");
    const WrittenConfiguration written =
        write_configuration({"retrain.train", {}});
    require_block(written);
    CHECK(top_level(written) ==
          std::vector<std::string>{"CONFIG  pot.upgraded.tadah", ""});
    CHECK(written.upgraded == std::vector<std::string>{"pot.tadah"});
    CHECK(written.text().find("WEIGHTS") == std::string::npos);
    // The lines of the potential that the retrain reads: its error scale,
    // its ridge and its solver, with their values.
    const WrittenLine &esigma = line_at(written, "            ESIGMA 2");
    REQUIRE(esigma.from.size() == 1);
    CHECK(esigma.from[0].file == "pot.tadah");
    REQUIRE(esigma.from[0].included_by.size() == 1);
    CHECK(esigma.from[0].included_by[0].file == "retrain.train");
    CHECK(esigma.from[0].included_by[0].first == 1);
    CHECK(number_of(written, "            ALGO QR") > 0);
    // Its LAMBDA, 9.99999999999999955e-07 in the potential.
    CHECK(number_of(written, "            LAMBDA 1e-06") > 0);
    upgrade_included(written);
    write("written.train", written.text());
    train("written.train", "written.tadah");
    CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
    CHECK(slurp("pot.tadah") == pot);
  }
  SECTION("a number of the potential in the shortest form that reads back "
          "as the same number; a setting at its default gives no line") {
    write("base.train", std::string(kArch) + kTrain +
                            "ESIGMA     0.3\n"
                            "LAMBDA     1e-7\n");
    train("base.train", "pot.tadah");
    // The potential of an earlier release held every setting of the
    // objective and OALGO, those at their defaults too, each number with 18
    // digits.
    earlier_form("pot.tadah", earlier_fit_lines("0.299999999999999989",
                                                "9.99999999999999955e-08",
                                                "1"));
    const std::vector<std::string> pot = key_lines("pot.tadah");
    for (const char *setting :
         {"ENERGY            true", "ENORM             ATOM",
          "ESIGMA            0.299999999999999989",
          "FORCE             false",
          "FSIGMA            0.100000000000000006   0",
          "LAMBDA            9.99999999999999955e-08",
          "SSIGMA            0.5   0", "OALGO             1"}) {
      INFO(setting);
      REQUIRE(std::find(pot.begin(), pot.end(), setting) != pot.end());
    }
    write("retrain.train", "CONFIG  pot.tadah\n" + std::string(kTrain));
    train("retrain.train", "today.tadah");
    const WrittenConfiguration written =
        write_configuration({"retrain.train", {}});
    CHECK(written.text() == "CONFIG  pot.upgraded.tadah\n"
                            "\n"
                            "FITMODE\n"
                            "    DATA\n"
                            "        DBFILE     "
                            "../../data/ta_eos_train.tadahdb\n"
                            "    ENDDATA\n"
                            "    STAGE1\n"
                            "        OBJECTIVE\n"
                            "            ESIGMA 0.3\n"
                            "            LAMBDA 1e-07\n"
                            "        ENDOBJECTIVE\n"
                            "    ENDSTAGE1\n"
                            "ENDFITMODE\n");
    upgrade_included(written);
    write("written.train", written.text());
    train("written.train", "written.tadah");
    CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
  }
  SECTION("ALPHA 1 and BETA 1 of the potential: the default of a stage of "
          "FIT LAMBDA alone") {
    const std::string retrain = "CONFIG  pot.tadah\n" + std::string(kTrain);
    // A fixed LAMBDA: a stage without FIT LAMBDA gives ALPHA and BETA no
    // default, and today's retrain keeps the potential's lines.
    write("base.train", std::string(kArch) + kTrain +
                            "ALPHA      1\n"
                            "BETA       1\n"
                            "LAMBDA     1e-3\n");
    train("base.train", "pot.tadah");
    std::vector<std::string> lines =
        earlier_fit_lines("1", "0.00100000000000000002", "1");
    lines.push_back("ALPHA             1");
    lines.push_back("BETA              1");
    earlier_form("pot.tadah", lines);
    WrittenConfiguration w = same_potential(retrain);
    CHECK(number_of(w, "            ALPHA 1") > 0);
    CHECK(number_of(w, "            BETA 1") > 0);
    // LAMBDA -1 with OALGO 3: FIT LAMBDA, whose stage takes them at 1.
    write("base.train", std::string(kArch) + kTrain +
                            "LAMBDA     -1\n"
                            "OALGO      3\n");
    train("base.train", "pot.tadah");
    lines = earlier_fit_lines("1", "-1", "3");
    lines.push_back("ALPHA             1");
    lines.push_back("BETA              1");
    earlier_form("pot.tadah", lines);
    w = same_potential(retrain);
    CHECK(number_of(w, "        FIT LAMBDA") > 0);
    CHECK(w.text().find("ALPHA") == std::string::npos);
    CHECK(w.text().find("BETA") == std::string::npos);
  }
  SECTION("ZERO_COM_FORCE, ESHIFT_ATOM, ESHIFT_DBATOM and VERBOSE of the "
          "potential at their defaults give no line; a value -0 is no "
          "default") {
    write("base.train", std::string(kArch) + kTrain);
    train("base.train", "pot.tadah");
    earlier_form("pot.tadah", earlier_fit_lines("1", "0", "1"));
    std::string pot = slurp("pot.tadah");
    const std::string fsigma = "FSIGMA            0.100000000000000006   0\n";
    REQUIRE(pot.find(fsigma) != std::string::npos);
    pot.replace(pot.find(fsigma), fsigma.size(),
                "FSIGMA            0.100000000000000006   -0\n");
    write("pot.tadah", pot + "ZERO_COM_FORCE    false\n"
                             "ESHIFT_ATOM       false\n"
                             "ESHIFT_DBATOM     false\n"
                             "VERBOSE           1\n");
    const WrittenConfiguration w =
        same_potential("CONFIG  pot.tadah\n" + std::string(kTrain));
    CHECK(block_of(w) == "FITMODE\n"
                         "    DATA\n"
                         "        DBFILE     ../../data/ta_eos_train.tadahdb\n"
                         "    ENDDATA\n"
                         "    STAGE1\n"
                         "        OBJECTIVE\n"
                         "            FSIGMA 0.1 -0\n"
                         "        ENDOBJECTIVE\n"
                         "    ENDSTAGE1\n"
                         "ENDFITMODE\n");
  }
  SECTION("M_KRR implementation 2: FORM KERNEL, and no solver") {
    std::string arch = kArch;
    arch.replace(arch.find("M_BLR BF_Linear\n"), 16,
                 "M_KRR Kern_RBF 2\n"
                 "MPARAMS    1.0\n"
                 "SBASIS     10\n");
    write("base.train", arch + kTrain + "LAMBDA     1e-3\n");
    train("base.train", "pot.tadah");
    std::vector<std::string> lines =
        earlier_fit_lines("1", "0.00100000000000000002", "1");
    lines.push_back("MODEL             M_KRR   Kern_RBF   2");
    earlier_form("pot.tadah", lines);
    write("retrain.train", "CONFIG  pot.tadah\n" + std::string(kTrain));
    train("retrain.train", "today.tadah");
    const WrittenConfiguration written =
        write_configuration({"retrain.train", {}});
    require_block(written);
    CHECK(number_of(written, "            FORM KERNEL") > 0);
    CHECK(number_of(written, "        SOLVER") == 0);
    upgrade_included(written);
    write("written.train", written.text());
    train("written.train", "written.tadah");
    CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
  }
  SECTION("a configuration file that is a copy of a potential with a "
          "DBFILE line") {
    write("base.train", std::string(kArch) + kTrain + "ESIGMA     2\n");
    train("base.train", "pot.tadah");
    earlier_form("pot.tadah", earlier_fit_lines("2", "0", "1"));
    write("copy.train", slurp("pot.tadah") +
                            "DBFILE  ../../data/ta_eos_val.tadahdb\n");
    train("copy.train", "today.tadah");
    const WrittenConfiguration written =
        write_configuration({"copy.train", {}});
    require_block(written);
    CHECK(top_level(written) ==
          std::vector<std::string>{"CONFIG copy.upgraded.train", ""});
    CHECK(written.upgraded == std::vector<std::string>{"copy.train"});
    CHECK(number_of(written,
                    "        DBFILE ../../data/ta_eos_val.tadahdb") > 0);
    upgrade_included(written);
    write("written.train", written.text());
    train("written.train", "written.tadah");
    CHECK(key_lines("written.tadah") == key_lines("today.tadah"));
  }
}

TEST_CASE("the writer: ALPHA and BETA beside FORM KERNEL, which a kernel "
          "fit does not read and tadah train refuses there, give no line at "
          "any value but the note of that refusal; the fit is today's",
          "[fitmode_writer]") {
  Unit1 dir("kernel");
  // The configuration of a fit of M_KRR of the model @p model.
  const auto kernel = [](const std::string &model) {
    std::string arch = kArch;
    arch.replace(arch.find("M_BLR BF_Linear\n"), 16,
                 "M_KRR " + model +
                     "\n"
                     "MPARAMS    1.0\n"
                     "SBASIS     10\n");
    return arch + kTrain + "LAMBDA     1e-3\n";
  };
  // The note of @p key: the words of the refusal of its line beside FORM
  // KERNEL.
  const auto note = [](const std::string &key) {
    return tadah::mlip::fit::wrong_form_text(
        tadah::mlip::fit::every_build_registry(), key, "STAGE1", "KERNEL");
  };
  // Requires that @p w holds no line of ALPHA and BETA, the note of each,
  // passes tadah train --dry-run, and that its fit gives the potential of
  // today, @p today, but for the lines of ALPHA and BETA: the coefficients
  // among them.
  const auto left_out = [&](const WrittenConfiguration &w,
                            const std::string &today) {
    INFO(w.text());
    std::string comments;
    for (const WrittenLine &l : w.lines) {
      const std::string key = first_word(l.text);
      CHECK(key != "ALPHA");
      CHECK(key != "BETA");
      if (key == "#")
        comments += l.text.substr(l.text.find('#') + 2) + " ";
    }
    CHECK(comments.find(note("ALPHA")) != std::string::npos);
    CHECK(comments.find(note("BETA")) != std::string::npos);
    upgrade_included(w);
    write("written.train", w.text());
    CHECK(refusal({"-c", "written.train", "--dry-run"}).empty());
    train("written.train", "written.tadah");
    std::vector<std::string> expected;
    for (const std::string &l : key_lines(today))
      if (first_word(l) != "ALPHA" && first_word(l) != "BETA")
        expected.push_back(l);
    CHECK(key_lines("written.tadah") == expected);
  };
  const std::string retrain = "CONFIG  pot.tadah\n" + std::string(kTrain);
  SECTION("ALPHA 2 and BETA 1 in the configuration: the potential of today "
          "holds neither, settings of the fit") {
    write("kernel.train", kernel("Kern_RBF 2") + "ALPHA      2   # a start\n"
                                                 "BETA       1\n");
    train("kernel.train", "today.tadah");
    // Reversed on purpose when the key lines became the keys of the
    // architecture alone: the potential held "ALPHA 2" and "BETA 1".
    for (const std::string &l : key_lines("today.tadah")) {
      CHECK(first_word(l) != "ALPHA");
      CHECK(first_word(l) != "BETA");
    }
    const WrittenConfiguration w = write_configuration({"kernel.train", {}});
    left_out(w, "today.tadah");
    // The comment of the line stays, alone, below the note.
    CHECK(number_of(w, "            # a start") > 0);
    // The note is the refusal of the line in the block, after the words
    // that name the line.
    std::string text = w.text();
    text.insert(text.find("            FORM KERNEL\n"),
                "            ALPHA 2\n");
    write("refused.train", text);
    const std::string refused = refusal({"-c", "refused.train", "--dry-run"});
    CHECK(refused.find("Key ALPHA on line ") != std::string::npos);
    CHECK(refused.find(" is not accepted here: " + note("ALPHA")) !=
          std::string::npos);
  }
  SECTION("ALPHA 2 and BETA 1 of an included kernel potential") {
    write("kernel.train", kernel("Kern_RBF 2") + "ALPHA      2\n"
                                                 "BETA       1\n");
    train("kernel.train", "pot.tadah");
    std::vector<std::string> lines =
        earlier_fit_lines("1", "0.00100000000000000002", "1");
    for (const char *l : {"MODEL             M_KRR   Kern_RBF   2",
                          "ALPHA             2", "BETA              1"})
      lines.push_back(l);
    earlier_form("pot.tadah", lines);
    write("retrain.train", retrain);
    train("retrain.train", "today.tadah");
    left_out(write_configuration({"retrain.train", {}}), "today.tadah");
  }
  SECTION("ALPHA 1 and BETA 1, the defaults, in the configuration and in an "
          "included kernel potential") {
    write("kernel.train", kernel("Kern_RBF 2") + "ALPHA      1\n"
                                                 "BETA       1\n");
    train("kernel.train", "today.tadah");
    left_out(write_configuration({"kernel.train", {}}), "today.tadah");
    train("kernel.train", "pot.tadah");
    std::vector<std::string> lines =
        earlier_fit_lines("1", "0.00100000000000000002", "1");
    for (const char *l : {"MODEL             M_KRR   Kern_RBF   2",
                          "ALPHA             1", "BETA              1"})
      lines.push_back(l);
    earlier_form("pot.tadah", lines);
    write("retrain.train", retrain);
    train("retrain.train", "today.tadah");
    left_out(write_configuration({"retrain.train", {}}), "today.tadah");
  }
  SECTION("M_BLR and M_KRR of implementation 1, the sum, keep the lines as "
          "written") {
    for (const std::string &config :
         {std::string(kArch) + kTrain + "LAMBDA     1e-3\n",
          kernel("Kern_RBF")}) {
      const WrittenConfiguration w = same_potential(
          config + "ALPHA      2\n"
                   "BETA       1\n");
      CHECK(number_of(w, "            ALPHA      2") > 0);
      CHECK(number_of(w, "            BETA       1") > 0);
      CHECK(w.text().find("# ALPHA") == std::string::npos);
    }
  }
}

TEST_CASE("the writer: an option of tadah train that sets a key is the "
          "line of its key, in place of the line it replaces",
          "[fitmode_writer]") {
  Unit1 dir("options");
  // LSCALE on line 11 of config.train, before MODEL; EFILTER on line 13.
  std::string config = unit1("EFILTER    -20 0   # wide\n");
  config.insert(config.find("MODEL "), "LSCALE     1.0   # the length scale\n");
  write("config.train", config);
  train("config.train", "today.tadah",
        {{"FORCE", {"true"}},
         {"EFILTER", {"-9", "-3"}},
         {"LSCALE", {"1.01"}},
         {"ESHIFT_DBATOM", {"true"}}});
  WriterInput input{"config.train",
                    {{"FORCE", {"true"}},
                     {"EFILTER", {"-9", "-3"}},
                     {"LSCALE", {"1.01"}},
                     {"ESHIFT_DBATOM", {"true"}},
                     {"OUTFILE", {"fit.tadah"}},
                     {"VERBOSE", {"0"}},
                     {"DRY_RUN", {"true"}},
                     {"STRESS", {}}}};
  const WrittenConfiguration written = write_configuration(input);
  require_block(written);
  // The comment two blanks after the text, which passes its column.
  const WrittenLine &efilter =
      line_at(written, "        EFILTER -9 -3  # wide");
  REQUIRE(efilter.from.size() == 1);
  CHECK(efilter.from[0].first == 13);
  CHECK(efilter.options == std::vector<std::string>{"EFILTER"});
  CHECK(line_at(written, "            FORCE true").options ==
        std::vector<std::string>{"FORCE"});
  const WrittenLine &lscale =
      line_at(written, "LSCALE 1.01      # the length scale");
  REQUIRE(lscale.from.size() == 1);
  CHECK(lscale.from[0].first == 11);
  CHECK(lscale.options == std::vector<std::string>{"LSCALE"});
  // In place of the line it replaces.
  CHECK(number_of(written, "MODEL      M_BLR BF_Linear") ==
        number_of(written, "LSCALE 1.01      # the length scale") + 1);
  CHECK(number_of(written, "    OUTFILE fit.tadah") > 0);
  CHECK(number_of(written, "    VERBOSE 0") > 0);
  CHECK(number_of(written, "    ESHIFT_DBATOM true") > 0);
  // No line of --dry-run, nor of an option without values, which the
  // command line leaves out when it is not given.
  CHECK(written.text().find("DRY_RUN") == std::string::npos);
  CHECK(written.text().find("STRESS") == std::string::npos);
  // The text alone states the run: no option is given.
  write("written.train", written.text());
  const CliRun r = run_tadah({"tadah", "train", "-c", "written.train"});
  INFO(written.text() + r.what + r.err);
  REQUIRE(r.status == 0);
  CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
}

TEST_CASE("the writer: a HEALTH_LOG line of a plain fit, which no stage "
          "reads, gives no line",
          "[fitmode_writer]") {
  Unit1 dir("health_log");
  // tadah train refuses the line in the block of a plain fit: the written
  // text runs and gives the potential of today without it.
  const WrittenConfiguration w =
      same_potential(unit1("HEALTH_LOG full   # every warning\n"));
  CHECK(w.text().find("HEALTH_LOG") == std::string::npos);
  CHECK(w.text().find("every warning") == std::string::npos);
}

TEST_CASE("the writer: a line moved into the block keeps its comment at "
          "its column when the indented text ends two blanks before it, "
          "else two blanks after the text, and so do the comment lines that "
          "continue it",
          "[fitmode_writer]") {
  Unit1 dir("column");
  // Lines 12 to 15 of config.train: ESIGMA, its comment at column 41,
  // which its text in OBJECTIVE leaves free, and EFILTER, its comment at
  // column 22, which its text in DATA passes; each comment continues on
  // the line below.
  const std::string esigma =
      "ESIGMA     2" + std::string(28, ' ') + "# the energy error scale,";
  const std::string esigma_more = std::string(40, ' ') + "# at its column";
  const std::string efilter = "EFILTER    -20 0     # wide: two blanks";
  const std::string efilter_more = std::string(21, ' ') + "# after the text";
  const WrittenConfiguration w = same_potential(unit1(
      esigma + "\n" + esigma_more + "\n" + efilter + "\n" + efilter_more +
      "\n"));
  // The line no wider than it was, the line below as it was.
  const std::size_t at =
      number_of(w, std::string(12, ' ') + "ESIGMA     2" +
                       std::string(16, ' ') + "# the energy error scale,");
  REQUIRE(at > 0);
  CHECK(w.lines[at - 1].text.size() == esigma.size());
  REQUIRE(at < w.lines.size());
  CHECK(w.lines[at].text == esigma_more);
  CHECK(w.lines[at].from.front().first == 13);
  // Two blanks after the text, the line below at that column.
  const std::size_t e =
      number_of(w, "        EFILTER    -20 0  # wide: two blanks");
  REQUIRE(e > 0);
  REQUIRE(e < w.lines.size());
  CHECK(w.lines[e].text == std::string(26, ' ') + "# after the text");
  CHECK(w.lines[e].from.front().first == 15);
}

TEST_CASE("the writer: OALGO, LAMBDA -1, FIXINDEX with FIXWEIGHT and the "
          "third value of MODEL are the lines of the block that give the "
          "same fit",
          "[fitmode_writer]") {
  Unit1 dir("conversions");
  SECTION("OALGO 2 is ALGO QR") {
    const WrittenConfiguration w = same_potential(unit1("OALGO 2\n"));
    CHECK(number_of(w, "            ALGO QR") > 0);
  }
  SECTION("the second value of OALGO 1 is RANK_TOL") {
    const WrittenConfiguration w = same_potential(unit1("OALGO 1 1e-6\n"));
    CHECK(number_of(w, "            ALGO SVD") > 0);
    CHECK(number_of(w, "            RANK_TOL 1e-6") > 0);
  }
  SECTION("a line of the configuration at its default stays as it was "
          "written: OALGO 1 the lines of its algorithm") {
    const WrittenConfiguration w = same_potential(
        unit1("ESIGMA     1.0\nFSIGMA     0.1 0\nOALGO      1\n"));
    CHECK(number_of(w, "            ESIGMA     1.0") > 0);
    CHECK(number_of(w, "            FSIGMA     0.1 0") > 0);
    CHECK(number_of(w, "            LIB TADAH") > 0);
    CHECK(number_of(w, "            ALGO SVD") > 0);
  }
  SECTION("OALGO 3 beside LAMBDA 1e-3 is ALGO SVD_EVIDENCE") {
    const WrittenConfiguration w =
        same_potential(unit1("OALGO 3\nLAMBDA 1e-3\n"));
    CHECK(number_of(w, "            ALGO SVD_EVIDENCE") > 0);
    CHECK(number_of(w, "            LAMBDA 1e-3") > 0);
  }
  SECTION("M_KRR Kern_RBF 2 is FORM KERNEL") {
    std::string arch = kArch;
    arch.replace(arch.find("M_BLR BF_Linear\n"), 16,
                 "M_KRR Kern_RBF   2   # the kernel system\n"
                 "MPARAMS    1.0\n"
                 "SBASIS     10\n");
    const WrittenConfiguration w = same_potential(arch + kTrain);
    CHECK(number_of(w, "MODEL      M_KRR Kern_RBF   # the kernel system") >
          0);
    CHECK(number_of(w, "            FORM KERNEL") > 0);
  }
  SECTION("a DESCRIPTOR block stands as it was, a line of it that names a "
          "key of the block among them, and so do the blank lines") {
    const std::string descriptor = "DESCRIPTOR ta DM_Embed\n"
                                   "  PAIRS Ta Ta\n"
                                   "  DENSITY\n"
                                   "    BASIS Blip5\n"
                                   "    FORM NONNEG\n"
                                   "    CENTRES 1.0 2.5 4.0\n"
                                   "    ETA 1.5 1.5 1.5\n"
                                   "    AMPLITUDES 0.4 0.2 0.1\n"
                                   "    CUTOFF\n"
                                   "      TYPE Cut_Poly7\n"
                                   "      RADIUS 6.0\n"
                                   "    ENDCUTOFF\n"
                                   "  ENDDENSITY\n"
                                   "  EMBEDDING\n"
                                   "    BASIS Gaussian\n"
                                   "    CENTRES 0.0 0.5 1.0 1.5\n"
                                   "    WIDTHS 0.5 0.5 0.5 0.5\n"
                                   "  ENDEMBEDDING\n"
                                   "ENDDESCRIPTOR\n";
    // Two blank lines that the configuration holds stand as they are.
    const WrittenConfiguration w = same_potential(
        std::string(kArch) + "\n\n" + descriptor + kTrain + "ESIGMA     2\n");
    CHECK(w.text().find("BF_Linear\n\n\n" + descriptor + "\nFITMODE\n") !=
          std::string::npos);
    CHECK(number_of(w, "            ESIGMA     2") > 0);
    // The one DATA block has no ID.
    CHECK(w.text().find("    DATA\n        DBFILE") != std::string::npos);
    CHECK(w.text().find("\n        ID ") == std::string::npos);
  }
  SECTION("a DESCRIPTOR block of the ID Train: the one DATA block has no "
          "ID") {
    const std::string descriptor = "DESCRIPTOR Train DM_Embed\n"
                                   "  PAIRS Ta Ta\n"
                                   "  DENSITY\n"
                                   "    BASIS Blip5\n"
                                   "    FORM NONNEG\n"
                                   "    CENTRES 1.0 2.5 4.0\n"
                                   "    ETA 1.5 1.5 1.5\n"
                                   "    AMPLITUDES 0.4 0.2 0.1\n"
                                   "    CUTOFF\n"
                                   "      TYPE Cut_Poly7\n"
                                   "      RADIUS 6.0\n"
                                   "    ENDCUTOFF\n"
                                   "  ENDDENSITY\n"
                                   "  EMBEDDING\n"
                                   "    BASIS Gaussian\n"
                                   "    CENTRES 0.0 0.5 1.0 1.5\n"
                                   "    WIDTHS 0.5 0.5 0.5 0.5\n"
                                   "  ENDEMBEDDING\n"
                                   "ENDDESCRIPTOR\n";
    const WrittenConfiguration w =
        same_potential(std::string(kArch) + descriptor + kTrain);
    CHECK(w.text().find("    DATA\n        DBFILE") != std::string::npos);
    CHECK(w.text().find("ID ") == std::string::npos);
  }
  SECTION("LAMBDA -1 with OALGO 3 is FIT LAMBDA, FIXINDEX with FIXWEIGHT "
          "is FIX WEIGHTS; a line that converts to no line keeps its "
          "comment") {
    const WrittenConfiguration w =
        same_potential(unit1("OALGO      3   # the evidence approximation\n"
                             "LAMBDA     -1\n"
                             "FIXINDEX   1 2\n"
                             "FIXWEIGHT  0.5 0.25\n"));
    // The comment above the first line of a file stays at the top: it
    // describes the file.
    const std::string stage = "    STAGE1\n"
                              "        FIT LAMBDA\n";
    CHECK(w.text() ==
          "# Training configuration (--config): bcc Ta, energies only, pair "
          "term.\n"
          "\n"
          "INIT2B     true\n"
          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
          "RCTYPE2B   Cut_PT\n"
          "RCUT2B     5.3            # the first value tried; config.hpo "
          "searches 4.0-6.5\n"
          "CGRID2B    LIN 9 2.0 4.0  # from below the shortest bond to the "
          "lowest cutoff\n"
          "SGRID2B    LIN 9 2.25 2.25 # 2.7 A wide (6/eta); the last blip "
          "ends near 5.3 A\n"
          "\n"
          "MODEL      M_BLR BF_Linear\n"
          "\n"
          "FITMODE\n"
          "    DATA\n"
          "        DBFILE     ../../data/ta_eos_train.tadahdb  # 40 cells, a "
          "from 2.70 to 3.48 A\n"
          "    ENDDATA\n" +
              stage +
              "        FIX WEIGHTS (1,2) 0.5 0.25\n"
              "        SOLVER\n"
              "            # the evidence approximation\n"
              "        ENDSOLVER\n"
              "    ENDSTAGE1\n"
              "ENDFITMODE\n");
    // FIT LAMBDA holds the line of LAMBDA, the comment that of OALGO, and
    // FIX WEIGHTS those of FIXINDEX and FIXWEIGHT.
    CHECK(line_at(w, "        FIT LAMBDA").from.front().first == 13);
    CHECK(line_at(w, "            # the evidence approximation")
              .from.front()
              .first == 12);
    const WrittenLine &fix = line_at(w, "        FIX WEIGHTS (1,2) 0.5 0.25");
    REQUIRE(fix.from.size() == 2);
    CHECK(fix.from[0].first == 14);
    CHECK(fix.from[1].first == 15);
  }
}

TEST_CASE("the writer: the third value of MODEL is the implementation of "
          "M_KRR: one that today's fit refuses is refused with today's "
          "message, and another model gets no FORM line",
          "[fitmode_writer]") {
  Unit1 dir("implementation");
  std::string krr = kArch;
  krr.replace(krr.find("M_BLR BF_Linear\n"), 16, "M_KRR Kern_Linear\n");
  // The message of the writer, empty for a text.
  const auto writer_refusal = [](const std::string &config) {
    try {
      write_configuration({config, {}});
    } catch (const std::runtime_error &e) {
      return std::string(e.what());
    }
    return std::string();
  };
  SECTION("MODEL M_KRR Kern_Linear 3 in the configuration") {
    std::string config = krr;
    config.replace(config.find("Kern_Linear\n"), 12, "Kern_Linear 3\n");
    write("krr3.train", config + kTrain);
    const std::string today = refusal({"-c", "krr3.train", "-o", "t.tadah"});
    REQUIRE(today.find("MODEL M_KRR Kern_Linear 3: the third value of MODEL "
                       "is retired. Replaced by: the line MODEL M_KRR "
                       "Kern_Linear,") != std::string::npos);
    CHECK(writer_refusal("krr3.train") == today);
  }
  SECTION("MODEL M_KRR Kern_Linear 3 in an included potential") {
    write("base.train", krr + kTrain);
    train("base.train", "base.tadah");
    // A potential of an earlier release, whose MODEL line had the third
    // value.
    write("pot.tadah", slurp("base.tadah"));
    earlier_form("pot.tadah", {"MODEL             M_KRR   Kern_Linear   3"});
    write("retrain.train", "CONFIG  pot.tadah\n" + std::string(kTrain));
    const std::string today =
        refusal({"-c", "retrain.train", "-o", "t.tadah"});
    REQUIRE(today.find("MODEL M_KRR Kern_Linear 3: the third value of MODEL "
                       "is retired. Replaced by: the line MODEL M_KRR "
                       "Kern_Linear,") != std::string::npos);
    CHECK(writer_refusal("retrain.train") == today);
  }
  SECTION("MODEL M_BLR BF_Linear 2: no FORM line, the line without its "
          "third value") {
    std::string config = kArch;
    config.replace(config.find("BF_Linear\n"), 10, "BF_Linear 2\n");
    const WrittenConfiguration w = same_potential(config + kTrain);
    CHECK(number_of(w, "MODEL      M_BLR BF_Linear") > 0);
    CHECK(w.text().find("FORM") == std::string::npos);
  }
}

TEST_CASE("the writer: FIXINDEX without FIXWEIGHT, which today's fit "
          "refuses, stays a line of STAGE1 that tadah train refuses",
          "[fitmode_writer]") {
  Unit1 dir("fixindex");
  // Requires that today's fit refuses @p config, and that its written text
  // holds the line FIXINDEX 1 2 in STAGE1 and is refused by a run, which
  // writes no potential.
  const auto refused_both = [](const std::string &config) {
    REQUIRE_FALSE(refusal({"-c", config, "-o", "t.tadah"}).empty());
    const WrittenConfiguration w = write_configuration({config, {}});
    require_block(w);
    INFO(w.text());
    const std::size_t at = number_of(w, "        FIXINDEX 1 2");
    REQUIRE(at > 0);
    CHECK(at > number_of(w, "    STAGE1"));
    CHECK(at < number_of(w, "    ENDSTAGE1"));
    CHECK(w.text().find("FIX WEIGHTS") == std::string::npos);
    write("written.train", w.text());
    CHECK_FALSE(refusal({"-c", "written.train", "-o", "w.tadah"}).empty());
    CHECK_FALSE(fs::exists("w.tadah"));
  };
  SECTION("in the configuration") {
    write("fix.train", unit1("FIXINDEX   1 2\n"));
    refused_both("fix.train");
  }
  SECTION("beside an included potential") {
    write("base.train", std::string(kArch) + kTrain);
    train("base.train", "pot.tadah");
    write("retrain.train", "CONFIG  pot.tadah\n" + std::string(kTrain) +
                               "FIXINDEX   1 2\n");
    refused_both("retrain.train");
  }
}
