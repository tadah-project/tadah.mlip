// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfp_collapse_journal.cpp
//
// The tables of pair_style tadah in the journal of a nested fit
// (collapse_report.h):
//   - NFPLog in isolation: the POTENTIAL SETUP row of the -c potential, the
//     RESULT row of the best, the WARNING of a best whose tables begin at a
//     larger distance than the -c potential's or that has none, no WARNING
//     for a best with the same ranges, out-of-order best records, nothing
//     when not armed;
//   - summarise_collapse: the ranges of the tables pair_style tadah builds,
//     none for a potential it would not tabulate (EAMFAST false, a
//     non-linear model, two elements), the reason when they do not build;
//   - NFP_Host end to end ([collapse_e2e], hidden like the other host e2e
//     groups): a nested fit whose best has a narrower rho range than its
//     start warns; its POTENTIAL SETUP and RESULT rows give the ranges of
//     the LAMMPS log line of the same potential; EAMFAST false gives no row
//     and no WARNING.

#include "catch2/catch.hpp"
#include "rhoform_test_support.h"
#include "search_run.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/solvers/collapse_report.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/runners.h>
#include <tadah/solvers/startup_validation.h>
#include <tadah/tadah.lammps/eam_collapse.h>

#include <dlib/matrix.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;
using tadah::solvers::NFPLog;
using tadah::solvers::NFPTargets;
using tadah::solvers::detail::CollapseSummary;
using rhoform_test::Journal;
using rhoform_test::ScratchDir;
using rhoform_test::make_ream_ctx;
using rhoform_test::write_ta_db;
using ParamVec = dlib::matrix<double, 0, 1>;
using Host     = tadah::solvers::NFP_Host<ParamVec, ::LammpsRunner>;

CollapseSummary tables(double phi_lo, double rho_lo, bool cubic = false) {
  CollapseSummary s;
  s.built = true;
  s.cubic = cubic;
  s.has_mb = true;
  s.phi_r_lo = phi_lo;
  s.rho_r_lo = rho_lo;
  s.phi_range = "phi table certified for r in [" +
                tadah::collapse_detail::fmt_r(phi_lo) + ", 5.5]";
  s.rho_range = "rho table certified for r in [" +
                tadah::collapse_detail::fmt_r(rho_lo) + ", 5.5]";
  return s;
}

void log_best(std::size_t eval, double loss) {
  NFPLog::instance().log_new_best(eval, loss, 0.0, false, 0.0, false,
                                  0.0, false, 0.0, false, 0.0, false, 1.0);
}

std::size_t count_of(const std::string& text, const std::string& what) {
  std::size_t n = 0;
  for (auto p = text.find(what); p != std::string::npos;
       p = text.find(what, p + what.size()))
    ++n;
  return n;
}

/* make_ream_ctx with the -c potential's WEIGHTS: its pinned values. */
Context ream_potential(const char* amps = "0.5 0.3 0.1") {
  Context c = make_ream_ctx("SIGNED", amps);
  for (double w : {0.8, -0.3, 0.1, -0.05, -2.0, 1.5, -0.7, 0.4, 0.2})
    c.add("WEIGHTS", w);
  return c;
}

}  // namespace

TEST_CASE("Tables journal: POTENTIAL SETUP, RESULT and the WARNING",
          "[nfp_log][collapse]") {
  auto& log = NFPLog::instance();

  SECTION("a best with a narrower rho range warns at the end of the run") {
    Journal j;
    log.write_collapse_start(tables(0.000671, 0.000671));
    CHECK(log.collapse_armed());
    log_best(3, 0.5);
    log.record_collapse_best(3, 0.5, tables(0.000671, 3.52183));
    const std::string txt = j.finish();
    CHECK_THAT(txt, Catch::Contains(
        "  LAMMPS tables, -c pot : septic tables: phi table certified for r "
        "in [0.000671, 5.5], rho table certified for r in [0.000671, 5.5] "
        "(A); pair_style tadah evaluates closer pairs analytically\n"));
    CHECK_THAT(txt, Catch::Contains(
        "  LAMMPS tables           : best (eval 3) septic tables: phi table "
        "certified for r in [0.000671, 5.5], rho table certified for r in "
        "[3.52183, 5.5] (A)\n"));
    CHECK_THAT(txt, Catch::Contains(
        "WARNING   the tables of pair_style tadah are certified for the best "
        "potential (eval 3) from larger distances than for the -c "
        "potential: rho table from r = 3.52183 A (-c potential: 0.000671 "
        "A); pair_style tadah evaluates closer pairs analytically, which is "
        "slower\n"));
    /* said once, before DIAGNOSTICS */
    CHECK(count_of(txt, "WARNING ") == 1);
    CHECK(txt.find("WARNING   the tables") < txt.find("-- DIAGNOSTICS"));
  }
  SECTION("cubic tables are named in both rows") {
    Journal j;
    log.write_collapse_start(tables(0.000671, 0.000671, true));
    log_best(3, 0.5);
    log.record_collapse_best(3, 0.5, tables(0.000671, 0.000671, true));
    const std::string txt = j.finish();
    CHECK_THAT(txt, Catch::Contains(
        "  LAMMPS tables, -c pot : cubic tables: phi table certified for r "
        "in [0.000671, 5.5], "));
    CHECK_THAT(txt, Catch::Contains(
        "  LAMMPS tables           : best (eval 3) cubic tables: phi table "
        "certified for r in [0.000671, 5.5], "));
  }
  SECTION("both ranges narrower: both named") {
    Journal j;
    log.write_collapse_start(tables(0.000671, 0.000671));
    log_best(2, 0.5);
    log.record_collapse_best(2, 0.5, tables(3.269, 3.52183));
    CHECK_THAT(j.finish(), Catch::Contains(
        "potential: phi table from r = 3.269 A (-c potential: 0.000671 A), "
        "rho table from r = 3.52183 A (-c potential: 0.000671 A); "));
  }
  SECTION("the same or wider ranges: no WARNING") {
    Journal j;
    log.write_collapse_start(tables(1.2, 1.5));
    log_best(4, 0.5);
    log.record_collapse_best(4, 0.5, tables(1.2, 0.9));
    const std::string txt = j.finish();
    CHECK_THAT(txt, Catch::Contains("  LAMMPS tables           : best (eval 4) "));
    CHECK(txt.find("WARNING") == std::string::npos);
  }
  SECTION("a best without tables warns; a -c configuration without "
          "WEIGHTS arms nothing") {
    CollapseSummary none;
    none.why = "phi table misses rel tol 1e-9 already in its top segment, "
               "just below the cutoff r=5.5";
    {
      Journal j;
      log.write_collapse_start(tables(0.000671, 0.000671));
      log_best(5, 0.5);
      log.record_collapse_best(5, 0.5, none);
      const std::string txt = j.finish();
      CHECK_THAT(txt, Catch::Contains(
          "  LAMMPS tables           : best (eval 5) none (phi table misses "
          "rel tol 1e-9 already in its top segment, just below the cutoff "
          "r=5.5)\n"));
      CHECK_THAT(txt, Catch::Contains(
          "WARNING   pair_style tadah builds no tables for the best potential "
          "(eval 5) (phi table misses rel tol 1e-9 already in its top "
          "segment, just below the cutoff r=5.5) and evaluates it without "
          "them, which is slower than the -c potential, whose tables it "
          "builds\n"));
    }
    {
      Journal j;
      CollapseSummary no_weights;
      no_weights.weights = false;
      no_weights.why = "no WEIGHTS";
      log.write_collapse_start(no_weights);
      CHECK_FALSE(log.collapse_armed());
      log_best(1, 0.5);
      log.record_collapse_best(1, 0.5, tables(3.0, 3.0));
      const std::string txt = j.finish();
      CHECK(txt.find("LAMMPS tables") == std::string::npos);
      CHECK(txt.find("WARNING") == std::string::npos);
    }
  }
  SECTION("out-of-order records keep the lowest loss; a best without a "
          "record is n/a") {
    {
      Journal j;
      log.write_collapse_start(tables(0.000671, 0.000671));
      log_best(7, 0.5);
      log.record_collapse_best(7, 0.5, tables(0.000671, 0.000671));
      log_best(5, 0.7);
      log.record_collapse_best(5, 0.7, tables(0.000671, 4.0));
      const std::string txt = j.finish();
      CHECK_THAT(txt, Catch::Contains("  LAMMPS tables           : best (eval 7) "));
      CHECK(txt.find("WARNING") == std::string::npos);
    }
    {
      Journal j;
      log.write_collapse_start(tables(0.000671, 0.000671));
      log.record_collapse_best(3, 0.4, tables(0.000671, 4.0));
      log_best(3, 0.4);
      log_best(9, 0.1);   // no record of eval 9
      const std::string txt = j.finish();
      CHECK_THAT(txt, Catch::Contains("  LAMMPS tables           : n/a\n"));
      CHECK(txt.find("WARNING") == std::string::npos);
    }
  }
  SECTION("not armed: no row, no WARNING") {
    Journal j;
    CHECK_FALSE(log.collapse_armed());
    log_best(1, 0.5);
    log.record_collapse_best(1, 0.5, tables(0.000671, 4.0));
    const std::string txt = j.finish();
    CHECK(txt.find("LAMMPS tables") == std::string::npos);
    CHECK(txt.find("WARNING") == std::string::npos);
  }
}

TEST_CASE("summarise_collapse: the tables pair_style tadah builds, none for "
          "a potential it does not tabulate", "[collapse]") {
  tadah::core::PeriodicTable::initialize();

  SECTION("D2_Blip5 + DM_REAM: the ranges of build_collapse") {
    Context pot = ream_potential();
    const auto s = tadah::solvers::detail::summarise_collapse(pot);
    REQUIRE(s.has_value());
    REQUIRE(s->built);
    REQUIRE(s->has_mb);
    Context c = pot;
    const tadah::models::DC_Selector S(c);
    tadah::EamCollapseTables T;
    std::string why;
    REQUIRE(tadah::build_collapse(c, S, T, why));
    CHECK(s->phi_r_lo == T.pairs[0].phi_cert.r_lo);
    CHECK(s->rho_r_lo == T.pairs[0].rho_cert.r_lo);
    CHECK(s->phi_range ==
          tadah::collapse_detail::range_clause("phi table",
                                               T.pairs[0].phi_cert));
    CHECK(s->rho_range ==
          tadah::collapse_detail::range_clause("rho table",
                                               T.pairs[0].rho_cert));
    CHECK_FALSE(s->cubic);
    CHECK(tadah::solvers::detail::format_collapse_summary(*s) ==
          "septic tables: " + s->phi_range + ", " + s->rho_range);
  }
  SECTION("cubic: the ranges of build_collapse in the cubic layout") {
    Context pot = ream_potential();
    const auto s = tadah::solvers::detail::summarise_collapse(pot, true);
    REQUIRE(s.has_value());
    REQUIRE(s->built);
    CHECK(s->cubic);
    Context c = pot;
    const tadah::models::DC_Selector S(c);
    tadah::EamCollapseTables T;
    std::string why;
    REQUIRE(tadah::build_collapse(c, S, T, why, tadah::kCubicLayout));
    CHECK(T.pairs[0].phi.order == tadah::TableOrder::Cubic);
    CHECK(s->phi_range ==
          tadah::collapse_detail::range_clause("phi table",
                                               T.pairs[0].phi_cert));
    CHECK(s->rho_range ==
          tadah::collapse_detail::range_clause("rho table",
                                               T.pairs[0].rho_cert));
    CHECK(tadah::solvers::detail::format_collapse_summary(*s) ==
          "cubic tables: " + s->phi_range + ", " + s->rho_range);
  }
  SECTION("EAMFAST false, a non-linear model, two elements: none") {
    Context off = ream_potential();
    off.add("EAMFAST", "false");
    CHECK_FALSE(tadah::solvers::detail::summarise_collapse(off).has_value());

    Context nonlinear = ream_potential();
    nonlinear.remove("MODEL");
    nonlinear.add("MODEL", "M_BLR");
    nonlinear.add("MODEL", "BF_Polynomial2");
    CHECK_FALSE(tadah::solvers::detail::summarise_collapse(nonlinear).has_value());

    Context two = ream_potential();
    two.remove("ATOM");
    two.add("ATOM", "Ta");
    two.add("ATOM", "Nb");
    CHECK_FALSE(tadah::solvers::detail::summarise_collapse(two).has_value());
  }
  SECTION("no WEIGHTS: the reason") {
    const auto s =
        tadah::solvers::detail::summarise_collapse(make_ream_ctx("SIGNED"));
    REQUIRE(s.has_value());
    CHECK_FALSE(s->built);
    CHECK_FALSE(s->weights);
  }
}

TEST_CASE("scripts_select_cubic_tables: the pair_style tadah lines of the "
          "scripts", "[collapse]") {
  using tadah::solvers::LammpsSim;
  const auto sim = [](const std::vector<std::string>& lines) {
    LammpsSim s;
    s.script_lines = lines;
    return s;
  };
  const auto cubic = [&](const std::vector<LammpsSim>& v) {
    return tadah::solvers::detail::scripts_select_cubic_tables(v);
  };
  const LammpsSim c = sim({"units metal\n", "pair_style tadah table cubic\n",
                           "pair_coeff * * EXTERN Ta\n"});
  const LammpsSim d = sim({"pair_style   tadah\n", "run 0\n"});
  CHECK(cubic({c}));
  CHECK(cubic({c, c}));
  CHECK_FALSE(cubic({d}));
  CHECK_FALSE(cubic({}));
  /* septic where the scripts differ or hold no pair_style tadah line */
  CHECK_FALSE(cubic({c, d}));
  CHECK(cubic({c, sim({"units metal\n", "pair_style eam\n"})}));
  CHECK_FALSE(cubic({sim({"pair_style eam\n"})}));
  /* the last pair_style tadah line of a script is the one in force */
  CHECK_FALSE(cubic({sim({"pair_style tadah table cubic\n",
                          "pair_style tadah\n"})}));
  CHECK(cubic({sim({"pair_style tadah\n", "pair_style tadah table cubic\n"})}));
  /* arguments LAMMPS refuses do not select cubic tables */
  CHECK_FALSE(cubic({sim({"pair_style tadah table septic\n"})}));
}

/* ------------------------------------------------------------------------
 * NFP_Host end to end (thread-local trainer cache, process-wide journal):
 * ./test_solvers "[collapse_e2e]"
 * ------------------------------------------------------------------------ */
namespace {

std::string read_text(const fs::path& path) {
  std::ifstream is(path);
  std::ostringstream oss;
  oss << is.rdbuf();
  return oss.str();
}

/* The value of the row `key` of a journal ("" when there is none): the
 * text after "  <key><padding>: ". */
std::string journal_row(const std::string& txt, const std::string& key) {
  std::istringstream in(txt);
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("  " + key, 0) != 0) continue;
    const std::string rest = line.substr(2 + key.size());
    const auto colon = rest.find_first_not_of(' ');
    if (colon == std::string::npos || rest.compare(colon, 2, ": ") != 0)
      continue;
    return rest.substr(colon + 2);
  }
  return "";
}

/* The script of a bcc Ta cell that runs the potential of the nested fit
 * (EXTERN) with the pair style @p style. */
std::string e2e_script(const std::string& style) {
  return "units metal\nboundary p p p\natom_style atomic\n"
         "lattice bcc 3.304\nregion box block 0 4 0 4 0 4 units lattice\n"
         "create_box 1 box\ncreate_atoms 1 region box\nmass 1 180.95\n" +
         style + "\npair_coeff * * EXTERN Ta\n"
         "variable E equal pe\nrun 0 post no\n";
}

/* The one "Tadah! ... fast path ON ..." line of the LAMMPS log of a bcc Ta
 * cell that loads the potential file @p pot with the pair style @p style. */
std::string lammps_collapse_line(const fs::path& pot,
                                 const std::string& style = "pair_style tadah") {
  ::LammpsRunner runner;
  const fs::path log = fs::current_path() / "collapse_lammps.log";
  {
    auto lmp = runner.create_instance(
        {"lmp", "-log", log.string(), "-screen", "none"});
    REQUIRE(lmp != nullptr);
    const std::vector<std::string> script = {
        "units metal",
        "boundary p p p",
        "atom_style atomic",
        "lattice bcc 3.304",
        "region box block 0 4 0 4 0 4 units lattice",
        "create_box 1 box",
        "create_atoms 1 region box",
        "mass 1 180.95",
        style,
        "pair_coeff * * " + pot.string() + " Ta",
        "run 0 post no",
    };
    REQUIRE(runner.run_script(lmp, script, Context()));
  }
  std::istringstream in(read_text(log));
  std::string line, found;
  int n = 0;
  while (std::getline(in, line))
    if (line.find("Tadah!") != std::string::npos &&
        line.find("fast path") != std::string::npos) {
      found = line;
      ++n;
    }
  REQUIRE(n == 1);
  return found;
}

/* SGRIDMB (3) of the candidate of the first case and its bounds: the
 * third density bump is ten times narrower than in the -c potential (3.0),
 * too narrow for the rho table at its knots, which moves the start of the
 * certified range of the rho table out past the bump (r = 4.4). */
constexpr double kNarrow = 30.0;
constexpr double kNarrowLow = 2.0;
constexpr double kNarrowHigh = 40.0;

/* The validation data of the e2e cases: one bcc Ta cell. */
struct E2E {
  ScratchDir sd{"tadah_collapse_e2e_"};
  fs::path val_cfg;
  E2E() {
    const fs::path val_db = sd.dir / "val.db";
    write_ta_db(val_db);
    val_cfg = sd.dir / "config.val";
    std::ofstream os(val_cfg);
    os << "DBFILE " << val_db.string() << "\n";
  }
};

}  // namespace

TEST_CASE("NFP_Host: a best whose rho table is certified from a larger "
          "distance than the -c potential's is warned about",
          "[collapse_e2e][.]") {
  tadah::core::PeriodicTable::initialize();
  E2E e;
  Journal j;
  Host::reset_globals_for_test();
  const fs::path cfg = e.sd.dir / "config.hpo";
  std::ofstream(cfg) << "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 1\n"
                        "ENDOPTIMIZER\nLOSS L2\nPC_EMAE 0 1\nFAILSCORE 1e9\n"
                     << "OPTIM SGRIDMB (3) " << kNarrowLow << " "
                     << kNarrowHigh << "\n";
  Context ctx = ream_potential();
  solvers_test::set_target_file(ctx, cfg.string());
  NFPTargets trg(ctx, cfg.string());
  REQUIRE_NOTHROW(tadah::solvers::validate_nfp_setup(ctx, trg, false, true));
  const auto start = tadah::solvers::detail::summarise_collapse(ctx);
  REQUIRE(start.has_value());
  REQUIRE(start->built);
  NFPLog::instance().write_collapse_start(*start);
  std::optional<CollapseSummary> best;
  {
    auto host_data = tadah::solvers::load_nfp_data(ctx, trg, e.val_cfg.string());
    Host host(ctx, trg, std::move(host_data));
    ParamVec p(1);
    p(0) = kNarrow;
    CHECK(tadah::solvers::loss_is_feasible(host(p), 1e9));
    best = tadah::solvers::detail::summarise_collapse(
        const_cast<tadah::mlip::Trainer*>(Host::tls_trainer_for_test())
            ->get_param_file());
    host.flush_remaining();
  }
  REQUIRE(best.has_value());
  REQUIRE(best->built);
  CAPTURE(start->rho_range, best->rho_range);
  /* the candidate's density bump is narrower: its rho table is certified
   * from further out; phi (the pinned weights) is the -c potential's */
  REQUIRE(best->rho_r_lo > start->rho_r_lo);
  REQUIRE(best->phi_r_lo == start->phi_r_lo);
  const std::string txt = j.finish();
  using tadah::collapse_detail::fmt_r;
  CHECK_THAT(txt, Catch::Contains(
      "  LAMMPS tables           : best (eval 1) septic tables: " +
      best->phi_range + ", " + best->rho_range + " (A)\n"));
  CHECK_THAT(txt, Catch::Contains(
      "WARNING   the tables of pair_style tadah are certified for the best "
      "potential (eval 1) from larger distances than for the -c potential: "
      "rho table from r = " + fmt_r(best->rho_r_lo) + " A (-c potential: " +
      fmt_r(start->rho_r_lo) + " A); pair_style tadah evaluates closer pairs "
      "analytically, which is slower\n"));
  Host::reset_globals_for_test();
}

TEST_CASE("Nested fit: the rows of the tables give the ranges of the LAMMPS "
          "log line, septic or cubic as the PC_LAMMPS script selects; "
          "EAMFAST false and a configuration without WEIGHTS give none",
          "[collapse_e2e][.]") {
  tadah::core::PeriodicTable::initialize();
  struct Case {
    const char* variant;
    const char* style;   /* the pair_style line of the script; "" no script */
    const char* order;   /* the order the rows name */
  };
  for (const Case& cs :
       {Case{"tables", "", "septic"},
        Case{"septic script", "pair_style tadah", "septic"},
        Case{"cubic script", "pair_style tadah table cubic", "cubic"},
        Case{"EAMFAST false", "", ""}, Case{"no WEIGHTS", "", ""}}) {
    CAPTURE(cs.variant, cs.style);
    const std::string v = cs.variant;
    const std::string style = cs.style;
    NFPLog::instance().reset_for_test();
    Host::reset_globals_for_test();
    E2E e;
    const fs::path target = e.sd.dir / "config.hpo";
    std::ofstream(e.sd.dir / "e.in") << e2e_script(style);
    std::ofstream(target)
        << "FIT AMPGRIDMB (3) 0.0 0.5\n"
        << "PC_ISOLATION THREAD\n"
        << "OBJECTIVE\n    LOSS L2\n    PC_EMAE 0 1\n"
        << (style.empty() ? ""
                          : "    PC_LAMMPS --script " +
                                (e.sd.dir / "e.in").string() +
                                " --varloss E 0 1\n")
        << "ENDOBJECTIVE\n"
        << "SOLVER\n    LIB TADAH\n    ALGO RANDOM\n    MAXEVAL 1\n"
        << "    SEED 1\nENDSOLVER\n";
    Context ctx = v == "no WEIGHTS" ? make_ream_ctx("SIGNED") : ream_potential();
    if (v == "EAMFAST false") ctx.add("EAMFAST", "false");
    solvers_test::set_target_file(ctx, target.string());
    ctx.add("VALIDATION", e.val_cfg.string());
    REQUIRE(solvers_test::run_search(ctx) == 0);
    const std::string txt = read_text("train.log");
    INFO(txt);
    if (std::string(cs.order).empty()) {
      CHECK(txt.find("LAMMPS tables") == std::string::npos);
      CHECK(txt.find("WARNING   the tables") == std::string::npos);
      continue;
    }
    const std::string start = journal_row(txt, "LAMMPS tables, -c pot");
    const std::string result = journal_row(txt, "LAMMPS tables");
    REQUIRE_THAT(start, Catch::EndsWith(
        " (A); pair_style tadah evaluates closer pairs analytically"));
    REQUIRE_THAT(result, Catch::StartsWith("best (eval 1) "));
    REQUIRE_THAT(result, Catch::EndsWith(" (A)"));
    /* the rows name the order, then give the ranges of that order */
    const std::string named = std::string(cs.order) + " tables: ";
    const std::string at = "best (eval 1) ";
    REQUIRE_THAT(start, Catch::StartsWith(named));
    REQUIRE_THAT(result.substr(at.size()), Catch::StartsWith(named));
    /* the one evaluation is the -c potential: the same ranges */
    const std::string ranges = result.substr(
        at.size() + named.size(),
        result.size() - at.size() - named.size() - 4);
    CHECK(start.rfind(named + ranges + " (A)", 0) == 0);
    CHECK(txt.find("WARNING   the tables") == std::string::npos);
    /* each range is that of the LAMMPS log line of the best potential, and
     * of the run of the script that selects the order */
    const std::string line = lammps_collapse_line(
        fs::current_path() / NFPTargets::kBestPotFile,
        style.empty() ? "pair_style tadah" : style);
    INFO(line);
    CHECK_THAT(line, Catch::Contains(std::string(cs.order) + " table"));
    const auto comma = ranges.find(", rho table");
    REQUIRE(comma != std::string::npos);
    CHECK_THAT(line, Catch::Contains(ranges.substr(0, comma) + " (rel tol"));
    CHECK_THAT(line, Catch::Contains(ranges.substr(comma + 2) + " (rel tol"));
    if (std::string(cs.order) == "cubic")
      CHECK_THAT(line, Catch::Contains("phi and rho 16384 nodes"));
  }
  NFPLog::instance().reset_for_test();
  Host::reset_globals_for_test();
}
