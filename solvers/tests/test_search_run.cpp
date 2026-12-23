// SPDX-License-Identifier: LGPL-2.1-or-later
/* The helper of the library tests that gives a context its target file and
 * runs the search (search_run.h): set_target_file() gives the file whose
 * search run_search() runs, a second call replaces the first file, and
 * run_search() returns and throws what run_nfp() does, with the key
 * provenance it is given. run_search() gives the run the stage input of the
 * file in place of the key HPOTARGET, its lines read as `tadah train` reads
 * the lines of a STAGE2 block, and run_nfp() runs the stage input of a text
 * that no file holds. The target files are written in the grammar of a
 * stage.
 *
 * The fixture is the no-LAMMPS D2_BP Ta setup of test_nfp_check.cpp (a
 * four-atom training structure, one validation dataset, PC_ERMSE), so an
 * evaluation costs milliseconds. */

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#include "scratch_tmpdir.h"
#include "search_run.h"

#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/runners.h>
#include <tadah/mlip/nfptarget_syntax.h>
#include <tadah/mlip/key_provenance.h>

#include <dlib/matrix.h>

#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using ParamVec = dlib::matrix<double, 0, 1>;
using Host     = tadah::solvers::NFP_Host<ParamVec, ::LammpsRunner>;

/* A scratch working directory: a run writes every output file into the
 * current directory. */
struct ScratchDir {
    fs::path dir;
    fs::path original_cwd;
    ScratchDir()
    {
        dir = solvers_test::unique_temp_path("tadah_search_run_");
        fs::create_directories(dir);
        original_cwd = fs::current_path();
        fs::current_path(dir);
    }
    ~ScratchDir()
    {
        std::error_code ec;
        fs::current_path(original_cwd, ec);
        fs::remove_all(dir, ec);
    }
};

/* Standard output into a string while it lives. */
struct CaptureCout {
    std::ostringstream text;
    std::streambuf* old;
    CaptureCout() : old(std::cout.rdbuf(text.rdbuf())) {}
    ~CaptureCout() { std::cout.rdbuf(old); }
    CaptureCout(const CaptureCout&) = delete;
    CaptureCout& operator=(const CaptureCout&) = delete;
};

/* Four-atom BCC Ta structure (test_nfp_host_e2e.cpp's fixture). */
void write_ta_db(const fs::path& path, double offset_x, double energy)
{
    std::ofstream os(path);
    os << "test_bcc_ta\n"
       << "1.0 1.0 1.0\n"
       << energy << " 0.0\n"
       << "3.301 0.0 0.0\n"
       << "0.0 3.301 0.0\n"
       << "0.0 0.0 6.602\n"
       << "0.0 0.0 0.0\n"
       << "0.0 0.0 0.0\n"
       << "0.0 0.0 0.0\n"
       << "Ta " << (0.0 + offset_x) << " 0.0 0.0  0.0 0.0 0.0\n"
       << "Ta " << (1.6505 + offset_x) << " 1.6505 1.6505  0.0 0.0 0.0\n"
       << "Ta " << (0.0 + offset_x) << " 0.0 3.301  0.0 0.0 0.0\n"
       << "Ta " << (1.6505 + offset_x) << " 1.6505 4.9515  0.0 0.0 0.0\n"
       << "\n";
}

/* The training configuration of test_nfp_check.cpp, without a target
 * file. */
tadah::core::Context make_ta_context()
{
    tadah::core::Context c;
    c.add("DBFILE",   "train.db");
    c.add("ATOM",     "Ta");
    c.add("WATOM",    1);
    c.add("INIT2B",   "true");
    c.add("INITMB",   "false");
    c.add("TYPE2B",   "D2_BP");
    c.add("TYPE2B",   static_cast<int>(2));
    c.add("TYPE2B",   static_cast<int>(2));
    c.add("TYPE2B",   "Ta");
    c.add("TYPE2B",   "Ta");
    c.add("CGRID2B",  "0.5 1.4");
    c.add("SGRID2B",  "3.0 5.0");
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCUT2B",   5.0);
    c.add("TYPEMB",   "DM_Dummy");
    c.add("TYPEMB",   "Ta");
    c.add("TYPEMB",   "Ta");
    c.add("RCTYPEMB", "Cut_Cos");
    c.add("RCUTMB",   5.0);
    c.add("DIMER",    "false");
    c.add("DIMER",    0);
    c.add("DIMER",    "false");
    c.add("FORCE",    "false");
    c.add("STRESS",   "false");
    c.add("ESIGMA", 1.0);
    c.add("FSIGMA", 0.1);
    c.add("FSIGMA", 0.0);
    c.add("SSIGMA", 0.5);
    c.add("SSIGMA", 0.0);
    c.add("BIAS",     "false");
    c.add("NORM",     "false");
    c.add("VERBOSE",  0);
    c.add("MODEL",    "M_BLR");
    c.add("MODEL",    "BF_Linear");
    c.add("LAMBDA",   1e-3);
    c.add("OALGO",    4);
    c.add("VALIDATION", "config.val");
    return c;
}

/* A target file of a random search of @p maxeval evaluations, in the
 * grammar of a stage. */
std::string target_text(int maxeval)
{
    return "FIT CGRID2B (1) 0.1 0.9\n"
           "FIT CGRID2B (2) 1.0 2.0\n"
           "FIT SGRID2B (2) 4.0 6.0\n"
           "OBJECTIVE\n"
           "    LOSS L2\n"
           "    FAILSCORE 1e9\n"
           "    PC_ERMSE 0 1\n"
           "ENDOBJECTIVE\n"
           "SOLVER\n"
           "    LIB TADAH\n"
           "    ALGO RANDOM\n"
           "    MAXEVAL " + std::to_string(maxeval) + "\n"
           "ENDSOLVER\n";
}

/* The data, the validation configuration and two target files, one.hpo of
 * one evaluation and two.hpo of two, in the current directory. */
void write_inputs()
{
    write_ta_db("train.db", 0.0, -0.001);
    write_ta_db("val.db", 0.07, -0.04);
    std::ofstream("config.val") << "DBFILE val.db\n";
    std::ofstream("one.hpo") << target_text(1);
    std::ofstream("two.hpo") << target_text(2);
}

/* Starts the process-wide NFPLog and NFP_Host state as a new process
 * would. */
void fresh_process_state()
{
    tadah::core::PeriodicTable::initialize();
    tadah::solvers::NFPLog::instance().reset_for_test();
    Host::reset_globals_for_test();
}

/* The number of evaluations a search of @p ctx makes; it must return 0. */
std::size_t evaluations_of_search(tadah::core::Context& ctx)
{
    const std::size_t before = Host::g_iter_value();
    int status = -1;
    {
        CaptureCout quiet;
        status = solvers_test::run_search(ctx);
    }
    CHECK(status == 0);
    CHECK(fs::exists("best_pot.tadah"));
    return Host::g_iter_value() - before;
}

/* The lines of the file @p path that hold @p text. */
std::vector<std::string> lines_with(const fs::path& path,
                                    const std::string& text)
{
    std::vector<std::string> found;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);)
        if (line.find(text) != std::string::npos) found.push_back(line);
    return found;
}

/* The stage input of the text @p text, which no file holds: its lines,
 * each numbered from 1 in the text, as the lexer of the configuration reads
 * a target file. */
tadah::solvers::StageInput stage_of_text(const std::string& text)
{
    std::vector<std::string> physical;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) physical.push_back(line);
    return tadah::mlip::TargetLines{
        "", {},
        tadah::core::logical_lines(physical, "", {},
                                   tadah::core::Continuation::On)};
}

}  // namespace

/* Pins: run_search() runs the search of the target file set_target_file()
 * gave the context, and a second set_target_file() replaces the first
 * file: a context given one.hpo makes one evaluation, one given one.hpo
 * and then two.hpo makes two. */
TEST_CASE("search_run: run_search runs the search of the target file "
          "set_target_file gave, the last one given",
          "[solvers][search_run]")
{
    SECTION("one target file") {
        fresh_process_state();
        ScratchDir sd;
        write_inputs();
        tadah::core::Context ctx = make_ta_context();
        solvers_test::set_target_file(ctx, "one.hpo");
        CHECK(evaluations_of_search(ctx) == 1);
    }
    SECTION("a second target file replaces the first") {
        fresh_process_state();
        ScratchDir sd;
        write_inputs();
        tadah::core::Context ctx = make_ta_context();
        solvers_test::set_target_file(ctx, "one.hpo");
        solvers_test::set_target_file(ctx, "two.hpo");
        CHECK(evaluations_of_search(ctx) == 2);
    }
}

/* Pins: run_search() throws what run_nfp() throws, with the key provenance
 * it is given. A context without a target file is refused; with the
 * provenance of a configuration that included a potential whose target
 * file line was not read, the refusal names that line. This test is about
 * the call run_nfp() itself: it compares the helper with it. */
TEST_CASE("search_run: run_search throws what run_nfp throws, with the key "
          "provenance given",
          "[solvers][search_run]")
{
    using tadah::mlip::KeyProvenance;
    const tadah::core::SkippedKeyLine old_line{"old.tadah", 12, "HPOTARGET",
                                               {"config.hpo"}};
    for (const bool with_provenance : {false, true}) {
        INFO("with provenance: " << with_provenance);
        fresh_process_state();
        ScratchDir sd;
        write_inputs();
        tadah::core::Context ctx = make_ta_context();
        const KeyProvenance provenance(tadah::core::Context(), ctx,
                                       "old.tadah", {}, {old_line});
        const KeyProvenance* given = with_provenance ? &provenance : nullptr;

        auto error_of = [](auto&& run) {
            CaptureCout quiet;
            try {
                run();
            } catch (const std::exception& e) {
                return std::string(e.what());
            }
            return std::string();
        };
        tadah::core::Context helper_ctx = ctx;
        const std::string helper = error_of([&] {
            return with_provenance ? solvers_test::run_search(helper_ctx, given)
                                   : solvers_test::run_search(helper_ctx);
        });
        fresh_process_state();
        tadah::core::Context direct_ctx = ctx;
        const std::string direct = error_of([&] {
            return with_provenance ? tadah::solvers::run_nfp(direct_ctx, given)
                                   : tadah::solvers::run_nfp(direct_ctx);
        });
        CHECK_FALSE(helper.empty());
        CHECK(helper == direct);
        CHECK((helper.find("old.tadah is a potential") != std::string::npos) ==
              with_provenance);
    }
}

/* Pins: run_search() gives the run the stage input of the text of the
 * target file in place of the key HPOTARGET: the run's context holds no
 * HPOTARGET, so the training record of best_pot.tadah has no HPOTARGET
 * line, and the journal names the target file (the file of the stage, a
 * SOLVER block's, as "Configuration"); the
 * context holds HPOTARGET one.hpo again after the run, so a second
 * run_search() of the context runs one.hpo again.
 * Before the change: run_search() ran run_nfp() on the context with the
 * key, and the record of best_pot.tadah has the line HPOTARGET one.hpo. */
TEST_CASE("search_run: run_search gives the run the stage input of the "
          "target file, not the key HPOTARGET",
          "[solvers][search_run]")
{
    fresh_process_state();
    ScratchDir sd;
    write_inputs();
    tadah::core::Context ctx = make_ta_context();
    solvers_test::set_target_file(ctx, "one.hpo");
    CHECK(evaluations_of_search(ctx) == 1);
    CHECK(lines_with("best_pot.tadah", "HPOTARGET").empty());
    const std::vector<std::string> named =
        lines_with("train.log", "Configuration");
    REQUIRE(named.size() == 1);
    CHECK(named.front().find("one.hpo") != std::string::npos);
    REQUIRE(ctx.has_stored("HPOTARGET"));
    CHECK(ctx.get<std::string>("HPOTARGET") == "one.hpo");

    fresh_process_state();
    CHECK(evaluations_of_search(ctx) == 1);
}

/* Pins: run_nfp() runs the stage input of a text that no file holds, on a
 * context without HPOTARGET (one evaluation of the random search of
 * target_text(1)); a line of such a stage is refused at its number in the
 * text, without a file: an unknown key on line 14.
 * Before the change: run_nfp() takes no stage input, and the file does not
 * compile. */
TEST_CASE("search_run: run_nfp runs the stage input of a text that no file "
          "holds",
          "[solvers][search_run]")
{
    fresh_process_state();
    ScratchDir sd;
    write_inputs();
    tadah::core::Context ctx = make_ta_context();
    REQUIRE_FALSE(ctx.has_stored("HPOTARGET"));
    const std::size_t before = Host::g_iter_value();
    int status = -1;
    {
        CaptureCout quiet;
        status = tadah::solvers::run_nfp(ctx, nullptr, stage_of_text(target_text(1)));
    }
    CHECK(status == 0);
    CHECK(Host::g_iter_value() - before == 1);

    fresh_process_state();
    tadah::core::Context wrong = make_ta_context();
    std::string what;
    try {
        CaptureCout quiet;
        (void)tadah::solvers::run_nfp(
            wrong, nullptr, stage_of_text(target_text(1) + "NOSUCHKEY 1\n"));
    } catch (const std::exception& e) {
        what = e.what();
    }
    CHECK(what == "line 14: unknown key 'NOSUCHKEY'\nLine: NOSUCHKEY 1");
}

namespace {

/* The refusal of the search of target_text(1) with the lines @p solver in
 * place of its SOLVER block, run by run_search() from the target file
 * one.hpo ("" when the search runs). */
std::string refusal_of_search(const std::string& solver)
{
    fresh_process_state();
    ScratchDir sd;
    write_inputs();
    const std::string text = target_text(1);
    std::ofstream("one.hpo") << text.substr(0, text.find("SOLVER\n"))
                             << solver;
    tadah::core::Context ctx = make_ta_context();
    solvers_test::set_target_file(ctx, "one.hpo");
    CaptureCout quiet;
    try {
        (void)solvers_test::run_search(ctx);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

}  // namespace

/* Pins: run_search() reads the target file as `tadah train` reads the lines
 * of a STAGE2 block, the reader of the configuration with the block names
 * of tadah train, each line at its number in the file: a SOLVER line with
 * values is refused as that reader refuses it (it opens a block), at line 9
 * of one.hpo; a RESTART block that the END line of its SOLVER closes is
 * refused there (line 14); and the RESTART line of a grid search, written
 * indented, is quoted as the parser of the stage reads a block, by its
 * name (Line: RESTART), at line 12.
 * Before the change: run_search() read the lines of the file as a flat list
 * (mlip::read_target_lines), whose blocks the parser of the stage read
 * itself, with refusals of its own ("line 9 of one.hpo: SOLVER opens a
 * block and takes no value (unexpected 'LIB'); each key stands on its own
 * line inside the block", "line 14 of one.hpo: ENDSOLVER does not close the
 * innermost open block, the RESTART block opened on line 12 (ENDRESTART
 * closes it)"), and the RESTART line quoted as written
 * ("Line:     RESTART"). */
TEST_CASE("search_run: run_search reads the target file as tadah train "
          "reads a STAGE2 block",
          "[solvers][search_run]")
{
    CHECK(refusal_of_search("SOLVER LIB TADAH\n"
                            "    ALGO RANDOM\n"
                            "    MAXEVAL 1\n"
                            "ENDSOLVER\n") ==
          "Key SOLVER on line 9 of one.hpo is not accepted here: SOLVER "
          "opens a block and takes no value (unexpected 'LIB TADAH')");
    CHECK(refusal_of_search("SOLVER\n"
                            "    LIB TADAH\n"
                            "    ALGO RANDOM\n"
                            "    RESTART\n"
                            "        MAX 2\n"
                            "ENDSOLVER\n") ==
          "Mismatched ENDSOLVER on line 14 of one.hpo; expected ENDRESTART");
    CHECK(refusal_of_search("SOLVER\n"
                            "    LIB TADAH\n"
                            "    ALGO GRID\n"
                            "    RESTART\n"
                            "        AFTER_STAGNATION 2\n"
                            "        MAX 2\n"
                            "        METHOD RANDOM 1\n"
                            "        SEED 13\n"
                            "    ENDRESTART\n"
                            "ENDSOLVER\n") ==
          "line 12 of one.hpo: a RESTART round would run the grid of the "
          "solver (TADAH:GRID) again from its first node: TADAH:GRID "
          "evaluates its starting point and then the nodes of its grid in "
          "one fixed order, so each round would evaluate again the nodes the "
          "rounds before it evaluated and never reach the rest of the grid; "
          "TADAH:GRID takes no RESTART block (MAXEVAL bounds it)\nLine: "
          "RESTART");
}
