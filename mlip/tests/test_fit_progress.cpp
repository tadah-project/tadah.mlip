// SPDX-License-Identifier: LGPL-2.1-or-later
// The progress of the design matrix of a fit (StructureProgress): the plain
// fit of tadah train (fit::SingleStrategy) of an M_KRR model with a
// non-linear kernel prints it at VERBOSE 1 and above, at most one line per
// tenth of the structures, "design matrix: 250 of 500 structures, 2 min
// 10 s". At VERBOSE 0, a linear fit, and the fit of a Trainer (each
// evaluation of a nested fit makes one) print none. Of a loop that compares
// each structure with those before it (ProgressOf::comparisons, as tadah
// data dedup), the tenths are those of the comparisons.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/design_matrix/structure_progress.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/parallel.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/trainer.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace {

using tadah::core::Context;
using tadah::mlip::StructureProgress;
using tadah::mlip::elapsed_text;
namespace fs = std::filesystem;

/* The lines of @p text that start with "design matrix: ". */
std::vector<std::string> progress_lines(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);)
    if (l.rfind("design matrix: ", 0) == 0)
      out.push_back(l);
  return out;
}

/* The structures done of each line of @p lines, each line checked against
 * the form "design matrix: <done> of <total> structures, <time>". */
std::vector<std::size_t> counts_of(const std::vector<std::string> &lines,
                                   std::size_t total) {
  static const std::regex form(
      R"(design matrix: (\d+) of (\d+) structures?, (\d+ h )?(\d+ min )?\d+ s)");
  std::vector<std::size_t> counts;
  for (const std::string &l : lines) {
    INFO(l);
    std::smatch m;
    REQUIRE(std::regex_match(l, m, form));
    CHECK(std::stoul(m[2].str()) == total);
    counts.push_back(std::stoul(m[1].str()));
  }
  return counts;
}

/* Lines that come in the order of their counts, each in a tenth of @p total
 * of its own, the last at @p total. */
void check_tenths(const std::vector<std::size_t> &counts, std::size_t total) {
  REQUIRE_FALSE(counts.empty());
  CHECK(counts.size() <= 10u);
  for (std::size_t i = 1; i < counts.size(); ++i) {
    INFO("line " << i + 1);
    CHECK(10 * counts[i] / total > 10 * counts[i - 1] / total);
  }
  CHECK(counts.back() == total);
}

/* The structures done and the percentage of each line of @p text, each
 * line checked against the form of a progress line of comparisons,
 * "<what>: <done> of <total> structures, <p>% of the comparisons, <time>". */
std::vector<std::pair<std::size_t, std::size_t>>
comparison_lines(const std::string &text, const std::string &what,
                 std::size_t total) {
  const std::regex form(
      what + R"(: (\d+) of (\d+) structures?, (\d+)% of the comparisons, )"
             R"((\d+ h )?(\d+ min )?\d+ s)");
  std::vector<std::pair<std::size_t, std::size_t>> lines;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) {
    INFO(l);
    std::smatch m;
    REQUIRE(std::regex_match(l, m, form));
    CHECK(std::stoul(m[2].str()) == total);
    lines.emplace_back(std::stoul(m[1].str()), std::stoul(m[3].str()));
  }
  return lines;
}

/* The Logger's level restored at the end of a scope (VERBOSE sets it). */
struct KeepLogLevel {
  tadah::core::LogLevel old = tadah::core::Logger::instance().getLogLevel();
  ~KeepLogLevel() { tadah::core::Logger::instance().setLogLevel(old); }
};

/* The working directory of a case: tadah train writes its OUTFILE there. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_fit_progress_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

constexpr std::size_t kStructures = 12;

/* Twelve four-atom bcc Ta cells, each shifted along x and with its own
 * energy, forces and stress, written to @p path. */
void write_ta_dataset(const fs::path &path) {
  std::ofstream os(path);
  for (std::size_t k = 0; k < kStructures; ++k) {
    const double x = 0.013 * static_cast<double>(k) - 0.07;
    const double e = -0.04 + 0.006 * static_cast<double>(k);
    const double f = 0.01 * static_cast<double>(k % 5);
    os << "ta_" << k << "\n1.0 1.0 1.0\n" << e << " 0.0\n"
       << "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
       << f << " 0.0 0.0\n0.0 " << f << " 0.0\n0.0 0.0 " << -f << "\n"
       << "Ta " << x << " 0.0 0.0  " << f << " 0.0 0.0\n"
       << "Ta " << 1.6505 + x << " 1.6505 1.6505  " << -f << " 0.0 0.0\n"
       << "Ta " << x << " 0.0 3.301  0.0 " << f << " 0.0\n"
       << "Ta " << 1.6505 + x << " 1.6505 4.9515  0.0 " << -f << " 0.0\n\n";
  }
}

/* A Ta pair model (D2_BP, two functions), FORCE and STRESS true, of the
 * model @p model (a non-linear kernel: MPARAMS 1.0, SBASIS 4) fitted to
 * @p dbfile at VERBOSE @p verbose. */
Context fit_context(const std::string &model, const fs::path &dbfile,
                    int verbose) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 73);
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_BP 2 2 Ta Ta");
  c.add("CGRID2B", "2.6 3.3");
  c.add("SGRID2B", "1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("LAMBDA", 0);
  c.add("OALGO", 1);
  c.add("FORCE", "true");
  c.add("STRESS", "true");
  c.add("MODEL", model);
  if (model.rfind("M_KRR Kern_RBF", 0) == 0) {
    c.add("MPARAMS", 1.0);
    c.add("SBASIS", 4);
  }
  c.add("DBFILE", dbfile.string());
  c.add("OUTFILE", "pot.tadah");
  c.add("VERBOSE", verbose);
  return c;
}

/* What the plain fit of @p c (TrainEngine::run of a context of no file,
 * the strategy SINGLE) prints on std::cout; a fit that throws fails. */
std::string plain_fit_output(const Context &c) {
  tadah::mlip::Task task("train", c);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  int status = -1;
  try {
    status = tadah::mlip::engines::TrainEngine().run(task);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  INFO("thrown: " << what << "\nprinted:\n" << captured.str());
  REQUIRE(what.empty());
  REQUIRE(status == 0);
  REQUIRE(fs::exists("pot.tadah"));
  return captured.str();
}

}  // namespace

/* Pins: elapsed_text(t) in whole seconds (rounded down): 0 and 0.9 -> "0 s",
 * 35.4 -> "35 s", 59.99 -> "59 s", 60 -> "1 min 0 s", 130 -> "2 min 10 s",
 * 3605 -> "1 h 0 min 5 s", -1 -> "0 s".
 * Before the change: there is no elapsed_text (the file does not compile). */
TEST_CASE("elapsed_text gives the time of a progress line in whole seconds, "
          "minutes and hours",
          "[progress]") {
  CHECK(elapsed_text(0.0) == "0 s");
  CHECK(elapsed_text(0.9) == "0 s");
  CHECK(elapsed_text(35.4) == "35 s");
  CHECK(elapsed_text(59.99) == "59 s");
  CHECK(elapsed_text(60.0) == "1 min 0 s");
  CHECK(elapsed_text(130.0) == "2 min 10 s");
  CHECK(elapsed_text(3605.0) == "1 h 0 min 5 s");
  CHECK(elapsed_text(-1.0) == "0 s");
}

/* Pins: StructureProgress of 12 structures, done() called 12 times in one
 * thread, prints a line at 2, 3, 4, 5, 6, 8, 9, 10, 11 and 12 structures
 * (the counts that reach a further tenth: 1 and 7 reach none), each
 * "design matrix: <k> of 12 structures, <time>", and a 13th call prints
 * nothing; of 500 structures, a line at every 50; of 1 structure, the one
 * line "design matrix: 1 of 1 structure, ..."; without a stream, nothing.
 * Before the change: there is no StructureProgress (the file does not
 * compile). */
TEST_CASE("StructureProgress prints a line each time the structures done "
          "reach a further tenth",
          "[progress]") {
  SECTION("12 structures") {
    std::ostringstream out;
    StructureProgress progress(&out, "design matrix", 12);
    for (int k = 0; k < 12; ++k)
      progress.done();
    const std::string before = out.str();
    progress.done();
    CHECK(out.str() == before);
    const std::vector<std::string> lines = progress_lines(out.str());
    CHECK(lines.size() == 10u);
    CHECK(counts_of(lines, 12) ==
          std::vector<std::size_t>{2, 3, 4, 5, 6, 8, 9, 10, 11, 12});
  }
  SECTION("500 structures") {
    std::ostringstream out;
    StructureProgress progress(&out, "design matrix", 500);
    for (int k = 0; k < 500; ++k)
      progress.done();
    CHECK(counts_of(progress_lines(out.str()), 500) ==
          std::vector<std::size_t>{50, 100, 150, 200, 250, 300, 350, 400,
                                   450, 500});
  }
  SECTION("1 structure") {
    std::ostringstream out;
    StructureProgress progress(&out, "design matrix", 1);
    progress.done();
    const std::vector<std::string> lines = progress_lines(out.str());
    REQUIRE(lines.size() == 1u);
    CHECK(lines[0].rfind("design matrix: 1 of 1 structure, ", 0) == 0);
    CHECK(counts_of(lines, 1) == std::vector<std::size_t>{1});
  }
  SECTION("no stream") {
    StructureProgress progress(nullptr, "design matrix", 3);
    for (int k = 0; k < 3; ++k)
      CHECK_NOTHROW(progress.done());
  }
}

/* Pins: StructureProgress of ProgressOf::comparisons, done() called in one
 * thread, prints a line each time the comparisons of the structures done,
 * k(k-1)/2 of k, reach a further tenth of those of all, giving the tenth
 * reached: of 12 structures (66 comparisons), at 5 (10%), 6 (20%), 7
 * (30%), 8 (40%), 9 (50%), 10 (60%), 11 (80%: 55 comparisons pass over
 * 70%) and 12 (100%), each "dedup: <k> of 12 structures, <p>% of the
 * comparisons, <time>", and a 13th call prints nothing; of 1415, at 448,
 * 634, 776, 896, 1001, 1097, 1184, 1266, 1343 and 1415; of 2, the one line
 * at 2 (100%); of 1, which has no comparison, none.
 * Before the change: there is no ProgressOf (the file does not compile). */
TEST_CASE("StructureProgress of comparisons prints a line each time the "
          "comparisons reach a further tenth",
          "[progress]") {
  SECTION("12 structures") {
    std::ostringstream out;
    StructureProgress progress(&out, "dedup", 12,
                               tadah::mlip::ProgressOf::comparisons);
    for (int k = 0; k < 12; ++k)
      progress.done();
    const std::string before = out.str();
    progress.done();
    CHECK(out.str() == before);
    CHECK(comparison_lines(out.str(), "dedup", 12) ==
          std::vector<std::pair<std::size_t, std::size_t>>{
              {5, 10}, {6, 20}, {7, 30}, {8, 40}, {9, 50}, {10, 60},
              {11, 80}, {12, 100}});
  }
  SECTION("1415 structures") {
    std::ostringstream out;
    StructureProgress progress(&out, "dedup", 1415,
                               tadah::mlip::ProgressOf::comparisons);
    for (int k = 0; k < 1415; ++k)
      progress.done();
    CHECK(comparison_lines(out.str(), "dedup", 1415) ==
          std::vector<std::pair<std::size_t, std::size_t>>{
              {448, 10}, {634, 20}, {776, 30}, {896, 40}, {1001, 50},
              {1097, 60}, {1184, 70}, {1266, 80}, {1343, 90}, {1415, 100}});
  }
  SECTION("2 structures") {
    std::ostringstream out;
    StructureProgress progress(&out, "dedup", 2,
                               tadah::mlip::ProgressOf::comparisons);
    progress.done();
    progress.done();
    CHECK(comparison_lines(out.str(), "dedup", 2) ==
          std::vector<std::pair<std::size_t, std::size_t>>{{2, 100}});
  }
  SECTION("1 structure") {
    std::ostringstream out;
    StructureProgress progress(&out, "dedup", 1,
                               tadah::mlip::ProgressOf::comparisons);
    progress.done();
    CHECK(out.str().empty());
  }
}

/* Pins: StructureProgress of 1000 structures, done() called once for each
 * index of parallel_for on several threads (the CTest entry
 * mlip_parallel_for_threads, OMP_NUM_THREADS=4): at most 10 lines, each of
 * the form of a progress line, their counts in distinct tenths in
 * increasing order, the last one 1000.
 * Before the change: there is no StructureProgress (the file does not
 * compile). */
TEST_CASE("StructureProgress on the threads of parallel_for prints at most "
          "one line per tenth, in order",
          "[.][parallel_for_threads]") {
#ifndef _OPENMP
  FAIL("built without OpenMP: this case needs several threads");
#else
  REQUIRE_FALSE(tadah::mlip::has_parallel_backend());
  const std::size_t n = 1000;
  std::ostringstream out;
  StructureProgress progress(&out, "design matrix", n);
  std::vector<double> sink(n, 0.0);
  std::atomic<int> team{1};
  tadah::mlip::parallel_for(n, [&](std::size_t i) {
    team.store(omp_get_num_threads());
    double v = 0.0;
    for (std::size_t j = 0; j < 2000 + 37 * (i % 11); ++j)
      v += 1.0 / static_cast<double>(j + i + 1);
    sink[i] = v;
    progress.done();
  });
  INFO("team size " << team.load() << "\nprinted:\n" << out.str());
  REQUIRE(team.load() > 1);
  check_tenths(counts_of(progress_lines(out.str()), n), n);
#endif
}

/* Pins: StructureProgress of ProgressOf::comparisons of 1000 structures,
 * done() called once for each index of parallel_for on several threads
 * (the CTest entry mlip_parallel_for_threads, OMP_NUM_THREADS=4): at most
 * 10 lines, each of the form of a progress line of comparisons, their
 * counts and their percentages increasing, the last one 1000 at 100%.
 * Before the change: there is no ProgressOf (the file does not compile). */
TEST_CASE("StructureProgress of comparisons on the threads of parallel_for "
          "prints at most one line per tenth, in order",
          "[.][parallel_for_threads]") {
#ifndef _OPENMP
  FAIL("built without OpenMP: this case needs several threads");
#else
  REQUIRE_FALSE(tadah::mlip::has_parallel_backend());
  const std::size_t n = 1000;
  std::ostringstream out;
  StructureProgress progress(&out, "dedup", n,
                             tadah::mlip::ProgressOf::comparisons);
  std::vector<double> sink(n, 0.0);
  std::atomic<int> team{1};
  tadah::mlip::parallel_for(n, [&](std::size_t i) {
    team.store(omp_get_num_threads());
    double v = 0.0;
    for (std::size_t j = 0; j < 2000 + 37 * (i % 11); ++j)
      v += 1.0 / static_cast<double>(j + i + 1);
    sink[i] = v;
    progress.done();
  });
  INFO("team size " << team.load() << "\nprinted:\n" << out.str());
  REQUIRE(team.load() > 1);
  const auto lines = comparison_lines(out.str(), "dedup", n);
  REQUIRE_FALSE(lines.empty());
  CHECK(lines.size() <= 10u);
  for (std::size_t i = 1; i < lines.size(); ++i) {
    INFO("line " << i + 1);
    CHECK(lines[i].first > lines[i - 1].first);
    CHECK(lines[i].second > lines[i - 1].second);
  }
  CHECK(lines.back() == std::pair<std::size_t, std::size_t>{n, 100});
#endif
}

/* Pins: the plain fit (TrainEngine::run of a context of no file, the
 * strategy SINGLE) of 12 four-atom Ta structures, FORCE and STRESS true:
 *   - M_KRR Kern_RBF (SBASIS 4) at VERBOSE 1 and 2: lines "design matrix:
 *     <k> of 12 structures, <time>", at most 10, in distinct tenths in
 *     increasing order, the last one at 12;
 *   - M_KRR Kern_RBF at VERBOSE 0, M_KRR Kern_Linear and M_BLR BF_Linear
 *     at VERBOSE 1: no such line.
 * Before the change: no fit printed a progress line, and the sections of
 * VERBOSE 1 and 2 of Kern_RBF fail (REQUIRE_FALSE(counts.empty())). */
TEST_CASE("The plain fit of an M_KRR model with a non-linear kernel prints "
          "the progress of its design matrix at VERBOSE 1 and above",
          "[progress][train]") {
  tadah::core::PeriodicTable::initialize();
  KeepLogLevel keep;
  ScratchCwd cwd;
  const fs::path db = cwd.dir / "db.tadah";
  write_ta_dataset(db);
  for (int verbose : {1, 2})
    DYNAMIC_SECTION("M_KRR Kern_RBF, VERBOSE " << verbose) {
      const std::string printed =
          plain_fit_output(fit_context("M_KRR Kern_RBF", db, verbose));
      INFO("printed:\n" << printed);
      check_tenths(counts_of(progress_lines(printed), kStructures),
                   kStructures);
    }
  SECTION("M_KRR Kern_RBF, VERBOSE 0") {
    const std::string printed =
        plain_fit_output(fit_context("M_KRR Kern_RBF", db, 0));
    INFO("printed:\n" << printed);
    CHECK(printed.find("design matrix") == std::string::npos);
  }
  for (const char *model : {"M_KRR Kern_Linear", "M_BLR BF_Linear"})
    DYNAMIC_SECTION(model << ", VERBOSE 1") {
      const std::string printed =
          plain_fit_output(fit_context(model, db, 1));
      INFO("printed:\n" << printed);
      CHECK(printed.find("design matrix") == std::string::npos);
    }
}

/* Pins: the fit of a Trainer of M_KRR Kern_RBF (SBASIS 4) on the 12 Ta
 * structures at VERBOSE 1, as each evaluation of a nested fit makes it,
 * prints no progress line ("design matrix" nowhere on std::cout).
 * Before the change: passes as well (no fit printed a progress line). */
TEST_CASE("The fit of a Trainer, as the evaluations of a nested fit make "
          "it, prints no progress of its design matrix",
          "[progress][train]") {
  tadah::core::PeriodicTable::initialize();
  KeepLogLevel keep;
  ScratchCwd cwd;
  const fs::path db = cwd.dir / "db.tadah";
  write_ta_dataset(db);
  Context c = fit_context("M_KRR Kern_RBF", db, 1);
  tadah::mlip::memory::MLIPWorkspaceManager ws;
  tadah::mlip::Trainer tr(c, ws);
  tadah::mlip::StructureDB stdb;
  stdb.add(db.string());
  REQUIRE(stdb.size() == kStructures);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  try {
    tr.train(stdb);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  INFO("thrown: " << what << "\nprinted:\n" << captured.str());
  REQUIRE(what.empty());
  REQUIRE(tr.model->is_trained());
  CHECK(captured.str().find("design matrix") == std::string::npos);
}
