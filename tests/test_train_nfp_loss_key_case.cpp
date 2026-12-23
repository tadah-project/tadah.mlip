// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with STRATEGY NFP: a loss line of stage 2 whose key is a loss
// term that the registry names in mixed case (PC_ErRMSE), written as the
// registry names it. The start report shows the line and that it replaces
// the default terms, the record of the potential holds it, and the record
// read back as a configuration runs the same loss.
// Before the fix: the line is left out of the completed block of STAGE2;
// the report shows neither it nor the default terms, the record lacks it,
// and the record read back runs the default loss, PC_ERMSE 0 1.
// The line written in the registry's spelling, in upper case and in lower
// case: the report and the record show the key by the registry's name
// (PC_ErRMSE 0 1), and every key that the registry names in mixed case is
// such a term. Before that fix: they show it in upper case (PC_ERRMSE).
// A FIT line of stage 2 and a FIX line of stage 1 that name such a term
// are refused as the same lines that name PC_ERMSE are, with the term's
// name. Before that fix: the FIT line is not refused as a setting that no
// stage fits, and the FIX line is refused as neither LINEAR nor WEIGHTS.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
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

#ifdef TADAH_ENABLE_SOLVERS

namespace {

namespace fs = std::filesystem;
using tadah::core::to_lower;
using tadah::core::to_upper;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and the
 * working directories of a case beside each other under tutorial/, where
 * the configurations name the data as ../../data/. Restored and removed on
 * exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_train_nfp_loss_case_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
  }
  ~Tutorial() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  /* Makes tutorial/@p name the working directory. */
  void in(const std::string &name) const {
    fs::create_directories(root / "tutorial" / name);
    fs::current_path(root / "tutorial" / name);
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

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The nested fit of unit 1 as one configuration: CONFIG ta.arch and a
 * FITMODE block of two DATA blocks, train and val, a STAGE1 of the
 * training data, and a STAGE2 of the validation data with the FIT line on
 * line 17 and the one loss line @p loss in its OBJECTIVE, on line 19, and
 * a SOLVER of NLOPT:LN_BOBYQA of 5 evaluations. Its lines are joined from
 * parts, so that no literal of this file reads as a target file. */
std::string nested(const std::string &loss) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + "    DATA\n" + "        ID      train\n" +
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + "    ENDSTAGE1\n" +
         "    STAGE2\n" + "        VALIDATION  val\n" +
         "        FIT  RCUT2B (1) 4.0 6.5\n" + "        OBJECTIVE\n" +
         "            " + loss + "\n" + "        ENDOBJECTIVE\n" +
         "        SOLVER\n" + "            LIB      NLOPT\n" +
         "            ALGO     LN_BOBYQA\n" + "            MAXEVAL  5\n" +
         "            STEP     0.25\n" + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Writes ta.arch and @p file, the text @p config, into tutorial/@p name and
 * runs tadah train -c @p file there, with @p options. */
CliRun train(const Tutorial &t, const std::string &name,
             const std::string &file, const std::string &config,
             const std::vector<std::string> &options) {
  t.in(name);
  write("ta.arch", kArch);
  write(file, config);
  std::vector<std::string> args{"tadah", "train", "-c", file};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(args);
}

/* The lines of @p text from its line "Stage 2" to the line before "Run". */
std::vector<std::string> stage2_rows(const std::string &text) {
  const std::size_t from = text.find("Stage 2\n");
  const std::size_t to = text.find("Run\n", from);
  std::vector<std::string> out;
  if (from == std::string::npos || to == std::string::npos)
    return out;
  std::istringstream in(text.substr(from, to - from));
  for (std::string line; std::getline(in, line);)
    out.push_back(line);
  return out;
}

/* The row of @p rows whose words begin with those of @p line, in their
 * letter case, and whose source holds @p origin; empty for none. */
std::string row_of(const std::vector<std::string> &rows,
                   const std::string &line, const std::string &origin) {
  const std::string want = line + " ";
  for (const std::string &r : rows) {
    const std::size_t at = r.find_first_not_of(' ');
    if (at == std::string::npos)
      continue;
    const std::string words = r.substr(at);
    const std::size_t source = r.rfind('[');
    if (words.compare(0, want.size(), want) == 0 &&
        source != std::string::npos &&
        r.find(origin, source) != std::string::npos)
      return r;
  }
  return std::string();
}

bool has_text(const std::vector<std::string> &rows, const std::string &text) {
  return std::any_of(rows.begin(), rows.end(), [&](const std::string &r) {
    return r.find(text) != std::string::npos;
  });
}

/* The lines of the record of the potential @p path from @p first to the
 * line @p last, both included; empty when it has none of them. */
std::vector<std::string> record_part(const fs::path &path,
                                     const std::string &first,
                                     const std::string &last) {
  const std::vector<std::string> record =
      tadah::mlip::read_training_record(path.string()).lines;
  const auto from = std::find(record.begin(), record.end(), first);
  const auto to = std::find(from, record.end(), last);
  if (from == record.end() || to == record.end())
    return {};
  return std::vector<std::string>(from, to + 1);
}

/* The rows of the table @p path, each as its words one blank apart,
 * without the column IT-TIME/ms (the time of each evaluation, which no two
 * runs share) and with the number of each evaluation counted from the
 * first of its run: the runs of one process number their evaluations on
 * from those of the runs before. */
std::vector<std::string> table_rows(const fs::path &path) {
  std::istringstream in(slurp(path));
  std::vector<std::string> out;
  std::size_t drop = std::string::npos, number = std::string::npos;
  long first = -1;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;)
      w.push_back(x);
    if (out.empty()) {
      const auto at = std::find(w.begin(), w.end(), "IT-TIME/ms");
      drop = at == w.end() ? w.size() : static_cast<std::size_t>(at - w.begin());
      if (!w.empty() && w.front() == "#ITERATION")
        number = 0;
    } else if (number < w.size() && w.front()[0] != '#') {
      const long n = std::stol(w[number]);
      if (first < 0)
        first = n;
      w[number] = std::to_string(n - first);
    }
    std::string row;
    for (std::size_t k = 0; k < w.size(); ++k)
      if (k != drop)
        row += (row.empty() ? "" : " ") + w[k];
    out.push_back(row);
  }
  return out;
}

/* @p text with the line @p line after its first @p after; empty when it
 * has no @p after. */
std::string with_line(std::string text, const std::string &after,
                      const std::string &line) {
  const std::size_t at = text.find(after);
  return at == std::string::npos ? std::string()
                                 : text.insert(at + after.size(), line);
}

/* @p text with each @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos;
       at += to.size())
    text.replace(at, from.size(), to);
  return text;
}

/* The loss terms of the objective of a stage that the registry of this
 * program names in mixed case; with @p terms_only false, every key it
 * names so. */
std::vector<std::string> mixed_case_terms(bool terms_only = true) {
  tadah::mlip::cli::TadahCLI cli;  // adds the entries of the modules
  std::vector<std::string> out;
  for (const auto &e : tadah::mlip::fit::program_registry().keys)
    if ((e.loss_term || !terms_only) && e.name != to_upper(e.name) &&
        std::find(out.begin(), out.end(), e.name) == out.end())
      out.push_back(e.name);
  return out;
}

}  // namespace

TEST_CASE("tadah train: a loss line of stage 2 whose key the registry names "
          "in mixed case is in the start report and in the record, and the "
          "record read back runs the same loss",
          "[TadahCLI][fitmode][nfp]") {
  const std::vector<std::string> terms = mixed_case_terms();
  CHECK_FALSE(terms.empty());
  // Every key that the registry names in mixed case is such a term, so that
  // the runs below show each.
  CHECK(mixed_case_terms(false) == terms);
  for (const std::string &term : terms)
    // The line in the registry's spelling, in upper case and in lower case:
    // the report and the record show the registry's name.
    for (const std::string &written :
         {term, to_upper(term), to_lower(term)}) {
      INFO(term + " written as " + written);
      Tutorial t;
      const std::string loss = written + "  0 1";
      const std::string config = nested(loss);

      // The start report: the written line, and the default terms replaced.
      const CliRun dry =
          train(t, "dry", "nested.train", config, {"--dry-run"});
      INFO(dry.what + dry.err + dry.out);
      REQUIRE(dry.status == 0);
      const std::vector<std::string> rows = stage2_rows(dry.out);
      CHECK(row_of(rows, term + " 0 1", "[line 19]") != "");
      CHECK(has_text(rows, "(the default terms are replaced by the line of "
                           "the block)"));
      CHECK_FALSE(has_text(rows, "[default: weight"));

      // The record of the potential holds the line.
      const CliRun run = train(t, "run", "nested.train", config, {"-v", "0"});
      INFO(run.what + run.err);
      REQUIRE(run.status == 0);
      const fs::path pot = t.root / "tutorial" / "run" / "pot_nfp.tadah";
      const std::vector<std::string> stage2 =
          record_part(pot, "    STAGE2", "    ENDSTAGE2");
      REQUIRE_FALSE(stage2.empty());
      std::string stage2_text;
      for (const std::string &l : stage2)
        stage2_text += l + "\n";
      INFO(stage2_text);
      const std::string line = "            " + term + " 0 1";
      CHECK(std::find(stage2.begin(), stage2.end(), line) != stage2.end());

      // The record read back as a configuration: the same report of the
      // loss and the same run.
      const std::vector<std::string> block =
          record_part(pot, "FITMODE", "ENDFITMODE");
      REQUIRE_FALSE(block.empty());
      std::string text = "CONFIG  ta.arch\n";
      for (const std::string &l : block)
        text += l + "\n";
      INFO(text);
      const CliRun again_dry =
          train(t, "record", "record.train", text, {"--dry-run"});
      INFO(again_dry.what + again_dry.err + again_dry.out);
      REQUIRE(again_dry.status == 0);
      const std::vector<std::string> again_rows = stage2_rows(again_dry.out);
      CHECK(row_of(again_rows, term + " 0 1", "[line ") != "");
      CHECK(has_text(again_rows, "(the default terms are replaced by the "
                                 "line of the block)"));
      CHECK_FALSE(has_text(again_rows, "[default: weight"));
      const CliRun again =
          train(t, "record", "record.train", text, {"-v", "0"});
      INFO(again.what + again.err);
      REQUIRE(again.status == 0);
      const fs::path a = t.root / "tutorial" / "run" / "stage2_loss.tadah";
      const fs::path b = t.root / "tutorial" / "record" / "stage2_loss.tadah";
      REQUIRE(fs::exists(a));
      REQUIRE(fs::exists(b));
      CHECK(table_rows(a) == table_rows(b));
    }
}

TEST_CASE("tadah train: a FIT line and a FIX line that name a loss term "
          "that the registry names in mixed case are refused as the lines "
          "that name PC_ERMSE are, with the term's name",
          "[TadahCLI][fitmode][nfp]") {
  const std::vector<std::string> terms = mixed_case_terms();
  CHECK_FALSE(terms.empty());
  // A FIT line with bounds in stage 2, after its FIT line, and a FIX line
  // in stage 1, after its TRAINING line, each in a run of its own; {} is
  // the name of the term.
  const std::vector<std::pair<std::string, std::string>> lines = {
      {"RCUT2B (1) 4.0 6.5\n", "FIT  {} 0 1"},
      {"TRAINING  train\n", "FIX  {}"}};
  for (const std::string &term : terms)
    for (const auto &l : lines) {
      INFO(term + ": " + l.second);
      // The refusal of the dry run of the nested fit of unit 1 with the
      // loss line of @p name and the line that names it.
      const auto refusal = [&](const std::string &name) {
        Tutorial t;
        const std::string config =
            with_line(nested(name + "  0 1"), l.first,
                      "        " + replaced(l.second, "{}", name) + "\n");
        const CliRun dry =
            train(t, "dry", "nested.train", config, {"--dry-run"});
        INFO(config + dry.out);
        CHECK(dry.status != 0);
        return dry.what + dry.err;
      };
      const std::string given = refusal("PC_ERMSE");
      const std::string got = refusal(term);
      INFO("PC_ERMSE:\n" + given + "\n" + term + ":\n" + got);
      // The term's name as the line writes it, or in upper case, as the
      // refusal prints every name of a FIX line.
      CHECK((got == replaced(given, "PC_ERMSE", term) ||
             got == replaced(given, "PC_ERMSE", to_upper(term))));
    }
}

#endif  // TADAH_ENABLE_SOLVERS
