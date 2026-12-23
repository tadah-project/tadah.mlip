// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nested_fit_corpus.cpp
//
// The frozen corpus of nested fits, tests/data/nested_fit_corpus/: each
// input of the corpus of the writer (tests/data/nfptarget_corpus/,
// test_nfptarget_corpus.cpp) but those of the pages and those that the
// parser of `tadah hpo` refuses, written by the writer of a configuration as
// one configuration with a FITMODE block, and what the parser of STAGE2 of
// `tadah train` gives for it: the description of the parse
// (tadah::solvers::testing::describe_parse, nfp_targets_testing.h) and what the
// read printed, rewritten from what the corpus of the writer holds for the
// input by tests/nested_fit_corpus.py (its docstring gives the rules: the
// writer's map of the lines, the name of the file, the names of the current
// grammar and the context of stage 1). No expected output comes from a parse.
//
// Pins: each input of corpus.toml, its configuration written in a fresh
// directory as the corpus describes it and read as `tadah train -c` reads
// its STAGE2 (tools/stage_cases.h, read_stage), gives exactly what the
// corpus holds for it, byte for byte: the description, and what the read
// prints on std::cout and on std::cerr (nothing when the corpus names no
// file for the stream), each seed it drew for the run written <seed drawn
// for the run>; an environment override of the registry
// (nfptarget_registry_gen.h, kEnvs) set where the test runs does not reach
// an input that does not set it. The same check fails on the corpus of the
// writer: its inputs, each training configuration read as the configuration,
// and the new inputs with its outputs, give none of the results it holds.
//
// Each [[input]] of corpus.toml:
//   id, origin     the input of the corpus of the writer it was written from
//   name           the name of its files: configurations/<name>.train, the
//                  configuration, and expected/<name>.dump, the description
//   written_as     optional: the file the configuration is written as in the
//                  working directory (default: target.train)
//   tree           optional: a directory of the corpus copied into the
//                  case's directory first (the files the configuration
//                  reads)
//   cwd, copies, env
//                  as the cases of nfptarget_case_runner
//                  (tools/nfptarget_case_runner.cpp)
//   stdout, stderr optional, true: expected/<name>.stdout and .stderr hold
//                  what the read printed on the stream; without it, it
//                  printed nothing there
//
// Tag [nested_fit_corpus]. The directories are TADAH_NESTED_FIT_CORPUS_DIR
// and TADAH_NFPTARGET_CORPUS_DIR (tests/CMakeLists.txt).
// Before the fix: fails, the corpus has no corpus.toml.

#include "catch2/catch.hpp"
#include "luksan_tests.h"

#include "tools/nfptarget_cases.h"
#include "tools/stage_cases.h"

#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfptarget_registry_gen.h>

#include <toml.hpp>

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifndef TADAH_NESTED_FIT_CORPUS_DIR
#error "TADAH_NESTED_FIT_CORPUS_DIR names tests/data/nested_fit_corpus (tests/CMakeLists.txt)"
#endif
#ifndef TADAH_NFPTARGET_CORPUS_DIR
#error "TADAH_NFPTARGET_CORPUS_DIR names tests/data/nfptarget_corpus (tests/CMakeLists.txt)"
#endif

namespace {

namespace fs = std::filesystem;
using nfptarget_cases::Case;

std::string slurp(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("no file " + p.string());
    std::ostringstream os;
    os << in.rdbuf();
    return os.str();
}

std::string field(const toml::value& t, const std::string& k)
{
    return nfptarget_cases::str(t, k);
}

struct Input {
    std::string origin;
    std::string expected;  // the text of each result, "" for none
    std::string out, err;
    bool has_out = false, has_err = false;
    std::string configuration;  // its file in the working directory
    Case c;
};

/* The settings of an input that both corpora share. */
void read_settings(const toml::value& t, const fs::path& dir, Case& c)
{
    c.id = field(t, "id");
    const std::string tree = field(t, "tree");
    if (!tree.empty()) {
        if (!fs::is_directory(dir / tree))
            throw std::runtime_error("input " + c.id + ": the corpus has no "
                                     "directory " + tree);
        c.tree = (dir / tree).string();
    }
    c.cwd = field(t, "cwd");
    if (t.contains("env"))
        for (const auto& [k, v] : t.at("env").as_table())
            c.env[k] = v.as_string().str;
    if (t.contains("copies"))
        for (const auto& f : t.at("copies").as_array())
            c.copies.push_back({nfptarget_cases::str(f, "from"),
                                nfptarget_cases::str(f, "to")});
}

/* The inputs of the corpus of nested fits in @p dir. */
std::vector<Input> read_corpus(const fs::path& dir)
{
    const toml::value doc = toml::parse((dir / "corpus.toml").string());
    std::vector<Input> out;
    if (!doc.contains("input")) return out;
    for (const auto& t : doc.at("input").as_array()) {
        Input in;
        Case& c = in.c;
        read_settings(t, dir, c);
        in.origin = field(t, "origin");
        const std::string name = field(t, "name");
        if (name.empty())
            throw std::runtime_error("input " + c.id + " names no files");
        in.configuration = nfptarget_cases::str(t, "written_as",
                                                "target.train");
        c.fixtures.push_back({in.configuration,
                              slurp(dir / "configurations" /
                                    (name + ".train"))});
        c.target_file = in.configuration;
        in.expected = slurp(dir / "expected" / (name + ".dump"));
        for (const char* stream : {"stdout", "stderr"}) {
            if (!nfptarget_cases::flag(t, stream, false)) continue;
            const fs::path file = dir / "expected" / (name + "." + stream);
            (stream[3] == 'o' ? in.out : in.err) = slurp(file);
            (stream[3] == 'o' ? in.has_out : in.has_err) = true;
        }
        out.push_back(std::move(in));
    }
    return out;
}

/* The environment overrides of the registry that @p c does not set, unset
 * while it lives (and restored after). */
class OverridesUnset {
public:
    explicit OverridesUnset(const Case& c)
    {
        for (const auto& e : tadah::solvers::nfptarget_registry::kEnvs) {
            const std::string name(e.name);
            if (c.env.count(name)) continue;
            const char* old = std::getenv(name.c_str());
            if (!old) continue;
            saved_.emplace_back(name, old);
            ::unsetenv(name.c_str());
        }
    }
    ~OverridesUnset()
    {
        for (const auto& [k, v] : saved_) ::setenv(k.c_str(), v.c_str(), 1);
    }
    OverridesUnset(const OverridesUnset&) = delete;
    OverridesUnset& operator=(const OverridesUnset&) = delete;

private:
    std::vector<std::pair<std::string, std::string>> saved_;
};

/* The variable @p name set to @p value while it lives (and restored). */
class EnvSet {
public:
    EnvSet(std::string name, const std::string& value) : name_(std::move(name))
    {
        if (const char* old = std::getenv(name_.c_str())) old_ = old;
        ::setenv(name_.c_str(), value.c_str(), 1);
    }
    ~EnvSet()
    {
        if (old_) ::setenv(name_.c_str(), old_->c_str(), 1);
        else      ::unsetenv(name_.c_str());
    }
    EnvSet(const EnvSet&) = delete;
    EnvSet& operator=(const EnvSet&) = delete;

private:
    std::string name_;
    std::optional<std::string> old_;
};

/* The configuration @p configuration of the case @p c, in its directory,
 * read by the parser of STAGE2. */
stage_cases::Read read_input(const Case& c, const std::string& configuration)
{
    tadah::core::PeriodicTable::initialize();
    const OverridesUnset unset(c);
    const nfptarget_cases::CaseDir dir(c);
    return stage_cases::read_stage(configuration);
}

/* The first line where @p want and @p got differ, both shown. */
std::string first_difference(const std::string& want, const std::string& got)
{
    std::istringstream a(want), b(got);
    std::string la, lb;
    for (std::size_t n = 1;; ++n) {
        const bool ha = static_cast<bool>(std::getline(a, la));
        const bool hb = static_cast<bool>(std::getline(b, lb));
        if (!ha && !hb) return "they differ in their last newline";
        if (!ha || !hb || la != lb)
            return "line " + std::to_string(n) + ": the corpus holds " +
                   (ha ? "'" + la + "'" : "nothing") + ", the parser gives " +
                   (hb ? "'" + lb + "'" : "nothing");
    }
}

/* What differs between what @p in holds and what @p r gives: "" for
 * nothing. */
std::string difference(const Input& in, const stage_cases::Read& r)
{
    if (r.kind != ".dump")
        return "the parser of STAGE2 refuses the configuration: " + r.text;
    if (r.text != in.expected)
        return "the description, " + first_difference(in.expected, r.text);
    if (r.out != in.out)
        return std::string("stdout") +
               (in.has_out ? "" : " (the corpus holds nothing)") + ", " +
               first_difference(in.out, r.out);
    if (r.err != in.err)
        return std::string("stderr") +
               (in.has_err ? "" : " (the corpus holds nothing)") + ", " +
               first_difference(in.err, r.err);
    return std::string();
}

/* Every input of the corpus read and compared with what it holds. */
void check_corpus()
{
    const fs::path dir = TADAH_NESTED_FIT_CORPUS_DIR;
    if (!fs::exists(dir / "corpus.toml"))
        FAIL("the frozen corpus " << dir.string() << " has no corpus.toml: "
             "tests/nested_fit_corpus.py write writes it");
    const std::vector<Input> inputs = read_corpus(dir);
    REQUIRE(!inputs.empty());
    std::size_t read = 0, refused_here = 0;
    std::vector<std::string> wrong;
    for (const Input& in : inputs) {
        const stage_cases::Read r = read_input(in.c, in.configuration);
        /* The corpus holds what a build with NLopt's Luksan solvers gives.
         * A build without them refuses the input that names one: that
         * refusal is its result (luksan_tests.h). */
        if (luksan_refused_here(in.c.fixtures.front().text,
                                r.kind == ".error" ? r.text : "", "")) {
            ++refused_here;
            continue;
        }
        const std::string d = difference(in, r);
        if (d.empty()) ++read;
        else wrong.push_back(in.c.id + " (" + in.origin + "): " + d);
    }
    INFO(inputs.size() << " inputs, " << read << " read as the corpus holds, "
                       << refused_here << " refused in a build without the "
                                          "Luksan solvers");
    const std::size_t shown = 25;
    for (std::size_t i = 0; i < wrong.size() && i < shown; ++i)
        UNSCOPED_INFO(wrong[i]);
    if (wrong.size() > shown)
        UNSCOPED_INFO("... and " << wrong.size() - shown << " more inputs");
    CHECK(wrong.empty());
    CHECK(read > 0);
}

}  // namespace

TEST_CASE("nested fit corpus: every input of the frozen corpus reads under "
          "the parser of STAGE2 as the corpus holds",
          "[nested_fit_corpus]")
{
    check_corpus();
}

/* Pins: TADAH_OPTIM_SCALE=NONE (an environment override the constructor of
 * the targets reads) set where the test runs changes no result: the inputs
 * that do not set it read without it.
 * Before the fix: fails, every input without the override reads with
 * OPTIM_SCALE NONE (scale_policy.normalise = false). */
TEST_CASE("nested fit corpus: an environment override set outside the "
          "corpus does not reach its inputs",
          "[nested_fit_corpus]")
{
    const EnvSet scale("TADAH_OPTIM_SCALE", "NONE");
    check_corpus();
}

/* Pins: the check fails on what the corpus of the writer holds. Its inputs,
 * each training configuration read as the configuration of the check in
 * the directory of the input, beside its target file, give none of its
 * descriptions; and the inputs of the corpus of nested fits, each with the
 * outputs that the corpus of the writer holds for it, are none of them read
 * as it holds: the outputs are rewritten for the configurations. */
TEST_CASE("nested fit corpus: the check fails on the inputs and on the "
          "outputs of the corpus of the writer",
          "[nested_fit_corpus]")
{
    const fs::path old_dir = TADAH_NFPTARGET_CORPUS_DIR;
    const fs::path new_dir = TADAH_NESTED_FIT_CORPUS_DIR;
    REQUIRE(fs::exists(old_dir / "corpus.toml"));
    REQUIRE(fs::exists(new_dir / "corpus.toml"));
    const toml::value doc = toml::parse((old_dir / "corpus.toml").string());
    std::size_t old_inputs = 0, old_read = 0;
    for (const auto& t : doc.at("input").as_array()) {
        Input in;
        read_settings(t, old_dir, in.c);
        const std::string expected = field(t, "expected");
        if (expected.size() < 5 ||
            expected.compare(expected.size() - 5, 5, ".dump") != 0)
            continue;
        in.expected = slurp(old_dir / expected);
        if (!field(t, "target").empty())
            in.c.fixtures.push_back({"target.hpo",
                                     slurp(old_dir / field(t, "target"))});
        in.configuration = field(t, "config_file");
        if (in.configuration.empty()) {
            in.configuration = "training.train";
            in.c.fixtures.push_back({in.configuration,
                                     slurp(old_dir / field(t, "config"))});
        }
        in.c.target_file = field(t, "target_file").empty()
                               ? std::string("target.hpo")
                               : field(t, "target_file");
        ++old_inputs;
        if (difference(in, read_input(in.c, in.configuration)).empty())
            ++old_read;
    }
    INFO(old_inputs << " inputs of the corpus of the writer");
    CHECK(old_inputs > 0);
    CHECK(old_read == 0);

    // The configurations with the outputs of the corpus of the writer.
    std::map<std::string, std::string> old_expected;
    for (const auto& t : doc.at("input").as_array())
        old_expected[field(t, "id")] = field(t, "expected");
    std::size_t new_inputs = 0, with_old_outputs = 0;
    for (Input in : read_corpus(new_dir)) {
        const auto at = old_expected.find(in.c.id);
        REQUIRE(at != old_expected.end());
        in.expected = slurp(old_dir / at->second);
        ++new_inputs;
        const stage_cases::Read r = read_input(in.c, in.configuration);
        if (r.kind == ".dump" && r.text == in.expected) ++with_old_outputs;
    }
    INFO(new_inputs << " inputs of the corpus of nested fits");
    CHECK(new_inputs > 0);
    CHECK(with_old_outputs == 0);
}
