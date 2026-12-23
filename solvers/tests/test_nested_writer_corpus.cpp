// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nested_writer_corpus.cpp
//
// The writer of a configuration for a nested fit
// (tadah::mlip::fit::write_configuration with a target file, which reads it
// with the reader of this module, tadah::solvers::nested_lines) on the frozen
// corpus of target files, tests/data/nfptarget_corpus/ (test_nfptarget_
// corpus.cpp describes it): each input, its training configuration and its
// target file, written by the writer as one configuration with a FITMODE
// block, is read by the parser of STAGE2 of `tadah train` (mlip::fit::
// fitmode_input, then NFPTargets on its stage), and gives the description
// of the parse (tadah::solvers::testing::describe_parse) that the corpus holds
// for the input; an input that the parser of `tadah hpo` refuses is refused
// by the writer with the message that the corpus holds. The inputs are
// read from corpus.toml, by the files each reads and the file of its
// result; their ids only name them in a failure.
//
// The two descriptions are compared in the words of today's target file:
//  - each line number of the new description (a field `line`, `number` or
//    `<X>_line`) is the line of the target file that the written line came
//    from, by the map of the writer (WrittenLine::from);
//  - each text of a line (a field `text`, `line_text` or `<X>_text`) is the
//    text of the line that its line number names, in its file, and is
//    compared as such;
//  - the file of the stage is the target file;
//  - the names that the current form gives: a key of the solver stands in
//    the SOLVER block (key_lines[...].block), a starting point of an INIT
//    or RESTART block is a METHOD line, and the top level holds no MAXTIME
//    line (MAXTIME_line 0); where a script limit, a failure score or a loss
//    function of a line came from (maxtime_source, reads_default_*,
//    lossfn_given) is left out: the line, or the block, gives each value as
//    the line took it today;
//  - the context of stage 1 and the training configuration hold each key
//    with the same values, a DESCRIPTOR block by its lines and without its
//    place, FIXINDEX by its indices, a number by its value; a key that one of the two holds at the
//    default of the blueprint and the other does not hold is the same fit
//    (the context of stage 1 holds the defaults of the settings of its
//    stage and of the run; it holds no OALGO under FORM KERNEL, which reads
//    none); HPOTARGET, VALIDATION and CHECK, the files and the check that
//    a run takes from its input, are left out, and so is OUTFILE, the
//    potential of tadah train (pot_nfp.tadah), which tadah hpo does not
//    read: it writes best_pot.tadah;
// What the parse prints is not compared: its lines name the blocks and the
// lines of the written file.
//
// A nested fit of today without training datasets, whose FIXINDEX and
// FIXWEIGHT hold every linear parameter, is written with the line TRAINING
// NONE in STAGE1 (two inputs of the corpus have no dataset at all, and are
// written without a DATA block).
//
// The other cases pin the rules of the writer on target files of their
// own: the settings that apply to the lines after them, the blocks of the
// solver, the paths of the settings of the fit and the validation
// configuration.
//
// Each input is read with the environment that the corpus gives it, and
// none of the environment overrides of the registry that it does not set.
// Tag [nested_writer]. The corpus directory is TADAH_NFPTARGET_CORPUS_DIR.
// Before the fix: fails, the input of the writer has no target file.

#include "catch2/catch.hpp"
#include "luksan_tests.h"

#include "tools/nfptarget_cases.h"

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/config_lines.h>
#include <tadah/core/utils.h>
#include <tadah/core/context.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/engines/all_engines.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/solvers/nfptarget_registry_gen.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <toml.hpp>

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef TADAH_NFPTARGET_CORPUS_DIR
#error "TADAH_NFPTARGET_CORPUS_DIR names tests/data/nfptarget_corpus (tests/CMakeLists.txt)"
#endif

namespace {

namespace fs = std::filesystem;
using nfptarget_cases::Case;

const fs::path& corpus_dir()
{
    static const fs::path d = TADAH_NFPTARGET_CORPUS_DIR;
    return d;
}

std::string slurp(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("no file " + p.string());
    std::ostringstream os;
    os << in.rdbuf();
    return os.str();
}

std::vector<std::string> lines_of(const std::string& text)
{
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string l; std::getline(in, l);) out.push_back(l);
    return out;
}

struct Input {
    std::string expected;  // the corpus file of the result
    Case c;
};

/* The inputs of corpus.toml: what each reads and the file of its result. */
std::vector<Input> read_corpus()
{
    const toml::value doc =
        toml::parse((corpus_dir() / "corpus.toml").string());
    std::vector<Input> out;
    for (const auto& t : doc.at("input").as_array()) {
        const auto field = [&](const char* k) {
            return nfptarget_cases::str(t, k);
        };
        Input in;
        Case& c = in.c;
        c.id = field("id");
        in.expected = field("expected");
        if (!field("target").empty())
            c.file = slurp(corpus_dir() / field("target"));
        if (!field("config").empty())
            c.config = slurp(corpus_dir() / field("config"));
        c.target_file = field("target_file");
        c.config_file = field("config_file");
        if (!field("tree").empty())
            c.tree = (corpus_dir() / field("tree")).string();
        c.cwd = field("cwd");
        if (t.contains("config_drop"))
            for (const auto& k : t.at("config_drop").as_array())
                c.config_drop.push_back(k.as_string().str);
        if (t.contains("config_add"))
            for (const auto& [k, vs] : t.at("config_add").as_table())
                for (const auto& v : vs.as_array())
                    c.config_add[k].push_back(v.as_string().str);
        if (t.contains("env"))
            for (const auto& [k, v] : t.at("env").as_table())
                c.env[k] = v.as_string().str;
        if (t.contains("copies"))
            for (const auto& f : t.at("copies").as_array())
                c.copies.push_back({nfptarget_cases::str(f, "from"),
                                    nfptarget_cases::str(f, "to")});
        out.push_back(std::move(in));
    }
    return out;
}

/* The environment overrides of the registry that the input does not set,
 * unset while it lives. */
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

/* The words of a key line of a configuration, cut at its comment. */
std::vector<std::string> words(const std::string& line)
{
    std::istringstream in(line.substr(0, line.find('#')));
    std::vector<std::string> out;
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

/* The training configuration of the input, in the working directory: its
 * file, or a file of its text, with the keys that the input drops and
 * adds (config_drop, config_add). */
std::string training_configuration(const Case& c)
{
    if (!c.config_file.empty() && c.config_drop.empty() &&
        c.config_add.empty())
        return c.config_file;
    const std::string text =
        c.config_file.empty() ? c.config : slurp(c.config_file);
    std::string out;
    for (const std::string& l : lines_of(text)) {
        const std::vector<std::string> w = words(l);
        bool dropped = false;
        for (const std::string& k : c.config_drop)
            dropped = dropped || (!w.empty() && w.front() == k);
        if (!dropped) out += l + "\n";
    }
    for (const auto& [k, vs] : c.config_add) {
        out += k;
        for (const std::string& v : vs) out += " " + v;
        out += "\n";
    }
    const std::string name = "nested_writer_input.train";
    std::ofstream(name) << out;
    return name;
}

class TrainInput : public tadah::mlip::ITaskInput {
public:
    explicit TrainInput(const std::string& config) { data_["CONFIG"] = {config}; }
    std::string getTaskName() const override { return "TRAIN"; }
    std::unordered_map<std::string, std::vector<std::string>>
    getKeyValueData() const override
    {
        return data_;
    }

private:
    std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* A description: its fields, `<path> = <value>`, in order. */
using Fields = std::vector<std::pair<std::string, std::string>>;

Fields fields_of(const std::string& dump)
{
    Fields out;
    for (const std::string& l : lines_of(dump)) {
        const std::size_t at = l.find(" = ");
        if (at == std::string::npos) out.emplace_back(l, "");
        else out.emplace_back(l.substr(0, at), l.substr(at + 3));
    }
    return out;
}

std::string last_part(const std::string& path)
{
    const std::size_t dot = path.rfind('.');
    return dot == std::string::npos ? path : path.substr(dot + 1);
}

bool line_field(const std::string& path)
{
    const std::string p = last_part(path);
    return p == "line" || p == "number" ||
           (p.size() > 5 && p.compare(p.size() - 5, 5, "_line") == 0);
}

/* The line field of the text field @p path: X.text and X.line_text of
 * X.line or X.number, X_text of X_line, X_line_text of X_line. */
std::vector<std::string> line_of_text(const std::string& path)
{
    const std::string p = last_part(path);
    const std::string head = path.substr(0, path.size() - p.size());
    if (p == "text") return {head + "line", head + "number"};
    if (p == "line_text") return {head + "line"};
    if (p.size() > 5 && p.compare(p.size() - 5, 5, "_text") == 0) {
        const std::string stem = p.substr(0, p.size() - 5);
        const bool line = stem.size() > 5 &&
                          stem.compare(stem.size() - 5, 5, "_line") == 0;
        return {head + stem + (line ? "" : "_line")};
    }
    return {};
}

/* The text of a quoted value of a description. */
std::string unquoted(const std::string& v)
{
    std::string out;
    for (std::size_t i = 1; i + 1 < v.size(); ++i) {
        if (v[i] != '\\' || i + 2 >= v.size()) {
            out += v[i];
            continue;
        }
        const char c = v[++i];
        if (c == 'n') out += '\n';
        else if (c == 't') out += '\t';
        else if (c == 'r') out += '\r';
        else if (c == 'u' && i + 4 < v.size()) {
            out += static_cast<char>(std::stoi(v.substr(i + 1, 4), nullptr, 16));
            i += 4;
        } else out += c;
    }
    return out;
}

/* @p text with its comment cut and each run of blanks one blank, without
 * blanks at its ends. */
std::string squeezed(const std::string& text)
{
    std::string out;
    for (const std::string& w : words(text))
        out += (out.empty() ? "" : " ") + w;
    return out;
}

/* A file as a description names its lines: the logical lines that end on
 * each physical line, and each physical line, without comments. */
struct FileLines {
    std::vector<std::string> physical;
    std::map<std::size_t, std::string> logical;  // by its last line

    explicit FileLines(const std::string& text)
    {
        physical = lines_of(text);
        for (const auto& l : tadah::core::logical_lines(
                 physical, "", {}, tadah::core::Continuation::On))
            logical[l.origin.last] = l.text;
    }
    /* Whether @p text is the text of line @p n, as a whole logical line or
     * as the physical line. */
    bool holds(std::size_t n, const std::string& text) const
    {
        const std::string t = squeezed(text);
        if (n == 0 || n > physical.size()) return t.empty();
        const auto l = logical.find(n);
        return t == squeezed(physical[n - 1]) ||
               (l != logical.end() && t == squeezed(l->second));
    }
};

/* The description @p dump in the words of today's target file: its line
 * numbers mapped by @p line (the line of the target file of a line of the
 * file the description names; "" for none), each text of a line checked
 * against @p file, its lines, and replaced by a mark; the file of the
 * stage @p from named @p to. */
template <class LineMap>
std::string in_old_words(const std::string& dump, const FileLines& file,
                         const LineMap& line, const std::string& from,
                         const std::string& to)
{
    const Fields f = fields_of(dump);
    std::map<std::string, std::string> value;
    for (const auto& [k, v] : f) value[k] = v;
    std::string out;
    for (auto [k, v] : f) {
        if (line_field(k) && !v.empty() &&
            std::isdigit(static_cast<unsigned char>(v.front()))) {
            v = line(static_cast<std::size_t>(std::stoul(v)));
        } else if (!line_of_text(k).empty() && v.size() >= 2 &&
                   v.front() == '"') {
            for (const std::string& n : line_of_text(k)) {
                const auto at = value.find(n);
                if (at == value.end()) continue;
                const std::size_t number = std::stoul(at->second);
                if (file.holds(number, unquoted(v)))
                    v = "<the text of its line>";
            }
        } else if (v == "\"" + from + "\"") {
            v = "\"" + to + "\"";
        }
        const std::string p = last_part(k);
        // Where a value of a line came from: the line or the block gives
        // each value as the line took it today.
        if (p == "maxtime_source" || p == "lossfn_given" ||
            p.rfind("reads_default_", 0) == 0)
            continue;
        out += k + " = " + v + "\n";
    }
    return out;
}

/* The names of the current form in the description @p dump of today's
 * target file, already in the old words: a key of the solver stands in
 * the SOLVER block, a starting point is a METHOD line, the top level holds
 * no MAXTIME line. */
std::string in_current_names(const std::string& dump)
{
    std::string out;
    for (auto [k, v] : fields_of(dump)) {
        const std::string p = last_part(k);
        if (k.find(".key_lines[") != std::string::npos && p == "block" &&
            (v == "\"OPTIMIZER\"" || v == "\"STRATEGY\"" || v == "\"REFINE\""))
            v = "\"SOLVER\"";
        if (k.find(".chain[") != std::string::npos && p == "key" &&
            v == "\"STRATEGY\"")
            v = "\"METHOD\"";
        if (k == "MAXTIME_line") v = "0";
        out += k + " = " + v + "\n";
    }
    return out;
}

/* The value of the context key @p key, @p value, as the two contexts are
 * compared: a DESCRIPTOR block by its name and its lines, without its
 * place in its file (@BLOCKS holds name:file:line:text, each in hex); the
 * values of FIXINDEX by the indices they list; a number by its value. */
std::string context_value(const std::string& key, const std::string& value)
{
    std::vector<std::string> items;
    for (std::size_t at = 0; (at = value.find('"', at)) != std::string::npos;) {
        const std::size_t end = value.find('"', at + 1);
        items.push_back(value.substr(at + 1, end - at - 1));
        at = end + 1;
    }
    std::vector<std::string> out;
    for (const std::string& item : items) {
        if (key == "context[@BLOCKS]") {
            std::vector<std::string> part;
            std::istringstream in(item);
            for (std::string p; std::getline(in, p, ':');) part.push_back(p);
            out.push_back(part.size() == 4 ? part[0] + ":" + part[3] : item);
        } else if (key == "context[FIXINDEX]") {
            try {
                for (const std::size_t n : tadah::core::parse_indices_strict(item))
                    out.push_back(std::to_string(n));
            } catch (const std::exception&) {
                out.push_back(item);
            }
        } else {
            // A number by its value: the writer writes a number of a
            // potential in its shortest form.
            double x = 0.0;
            out.push_back(tadah::core::parse_decimal_finite(item, x)
                              ? tadah::core::format_roundtrip(x)
                              : item);
        }
    }
    std::string text = "[";
    for (std::size_t k = 0; k < out.size(); ++k)
        text += (k ? ", \"" : "\"") + out[k] + "\"";
    return text + "]";
}

/* Whether the context key @p key holds @p value (as context_value() gives
 * it), the default of its key in the blueprint. */
bool at_default(const std::string& key, const std::string& value)
{
    const std::string name = key.substr(8, key.size() - 9);
    const auto& keys = tadah::core::BlueprintParser::getKeysMapRef();
    const auto at = keys.find(name);
    if (at == keys.end() || at->second.default_value.empty()) return false;
    std::string text = "[";
    for (std::size_t k = 0; k < at->second.default_value.size(); ++k)
        text += (k ? ", \"" : "\"") + at->second.default_value[k] + "\"";
    return value == context_value(key, text + "]");
}

/* The contexts of the two descriptions @p want and @p got, compared: the
 * values of each key, as context_value() gives them; a key that one of the
 * two holds at its default and the other does not hold is left out of
 * both (a fit takes the default without the key: the context of stage 1
 * holds the defaults of the settings of the stage and of the run). */
void compare_contexts(std::string& want, std::string& got)
{
    std::map<std::string, std::string> a, b;
    const auto split = [](const std::string& dump,
                          std::map<std::string, std::string>& context) {
        std::string rest;
        for (const auto& [k, v] : fields_of(dump)) {
            // The files of the run and its check, which the run takes from
            // its input, not from the context (nfp_run_input); the potential
            // of tadah train, which tadah hpo does not read.
            if (k == "context.size" || k == "context[HPOTARGET]" ||
                k == "context[VALIDATION]" || k == "context[CHECK]" ||
                k == "context[OUTFILE]")
                continue;
            if (k.rfind("context[", 0) == 0) context[k] = context_value(k, v);
            else rest += k + " = " + v + "\n";
        }
        return rest;
    };
    want = split(want, a);
    got = split(got, b);
    for (auto* side : {&a, &b}) {
        const auto& other = side == &a ? b : a;
        for (auto it = side->begin(); it != side->end();)
            if (!other.count(it->first) && at_default(it->first, it->second))
                it = side->erase(it);
            else
                ++it;
    }
    const auto join = [](const std::map<std::string, std::string>& context) {
        std::string out = "context.size = " + std::to_string(context.size()) +
                          "\n";
        for (const auto& [k, v] : context) out += k + " = " + v + "\n";
        return out;
    };
    want += join(a);
    got += join(b);
}

bool ends_with(const std::string& s, const std::string& end)
{
    return s.size() >= end.size() &&
           s.compare(s.size() - end.size(), end.size(), end) == 0;
}

/* What the writer and the parser of STAGE2 give for an input, and what
 * the parser of `tadah hpo` gives for it, each in the old words with the
 * names of the current form. */
struct Result {
    std::string kind;  // ".dump", ".error", or ".new-error": STAGE2 refused
    std::string text;
    std::string want;
    std::string written;  // the configuration the writer wrote
};

/* What the parser of `tadah hpo` gives for the input @p c, in its
 * directory, with the validation configuration @p validation ("": none):
 * the description of the parse, or the refusal. */
std::string today(const Case& c, const std::string& target,
                  const std::string& validation, std::string& kind)
{
    using namespace tadah;
    const nfptarget_cases::Printed printed;
    try {
        core::Context ctx = nfptarget_cases::case_config(c);
        solvers::NFPTargets t(ctx, target);
        if (!validation.empty()) solvers::validation_block(validation, t);
        kind = ".dump";
        return solvers::testing::describe_parse(t);
    } catch (const std::exception& e) {
        kind = ".error";
        return e.what();
    }
}

/* The input @p c, with the validation configuration @p validation (its
 * text; "": none), written by the writer and read by the parser of STAGE2;
 * @p want, the result of the parser of `tadah hpo`, of the corpus (its
 * file), or "" for that of the parse of the input. */
Result write_and_read(const Case& c, const std::string& want,
                      const std::string& validation = "")
{
    using namespace tadah;
    core::PeriodicTable::initialize();
    solvers::engines::registerAllSolversEngines();
    const OverridesUnset unset(c);
    const nfptarget_cases::CaseDir dir(c);
    Result r;
    const std::string config = training_configuration(c);
    const std::string val = validation.empty() ? "" : "nested_writer_input.val";
    if (!val.empty()) std::ofstream(val) << validation;
    std::string want_kind = want.empty() ? "" : want;
    r.want = want.empty() ? today(c, dir.target(), val, want_kind)
                          : slurp(corpus_dir() / want);
    const std::string written = "nested_writer_output.train";
    mlip::fit::WrittenConfiguration w;
    {
        const nfptarget_cases::Printed printed;
        try {
            mlip::fit::WriterInput input;
            input.configuration = config;
            input.target = dir.target();
            input.validation = val;
            w = mlip::fit::write_configuration(input);
        } catch (const std::exception& e) {
            r.kind = ".error";
            r.text = e.what();
            return r;
        }
    }
    r.written = w.text();
    std::ofstream(written) << r.written;
    // The parser of STAGE2 of tadah train.
    {
        const nfptarget_cases::Printed printed;
        try {
            const std::vector<mlip::Task> tasks =
                mlip::TaskFactory().createTasksFromInput(TrainInput(written));
            const mlip::Task& task = tasks.front();
            mlip::fit::FitModeRun run = mlip::fit::fitmode_input(
                task.getTrees(), task.getContext(), task.getKeyProvenance(),
                mlip::fit::program_registry());
            if (!run.input.stage)
                throw std::runtime_error("the configuration has no STAGE2");
            core::Context ctx = run.input.context;
            const solvers::NFPTargets t(ctx, solvers::StageInput(*run.input.stage));
            r.kind = ".dump";
            r.text = solvers::testing::describe_parse(t);
        } catch (const std::exception& e) {
            r.kind = ".new-error";
            r.text = e.what();
        }
    }
    if (r.kind != ".dump" || !ends_with(want_kind, ".dump")) return r;
    // The map of the writer: the line of the target file of each written
    // line.
    const FileLines old_file(c.file.empty() ? slurp(dir.target()) : c.file);
    const FileLines new_file(r.written);
    const auto map_new = [&](std::size_t n) -> std::string {
        if (n == 0) return "0";
        if (n > w.lines.size()) return "none";
        for (const core::LineOrigin& o : w.lines[n - 1].from)
            if (o.file == dir.target()) return std::to_string(o.last);
        return "line " + std::to_string(n) + " of the written file";
    };
    r.text = in_old_words(r.text, new_file, map_new, written, dir.target());
    const auto same = [](std::size_t n) { return std::to_string(n); };
    r.want = in_current_names(in_old_words(r.want, old_file, same, "", ""));
    compare_contexts(r.want, r.text);
    return r;
}

/* The first line where @p want and @p got differ, both shown. */
std::string first_difference(const std::string& want, const std::string& got)
{
    const std::vector<std::string> a = lines_of(want), b = lines_of(got);
    for (std::size_t n = 0; n < a.size() || n < b.size(); ++n)
        if (n >= a.size() || n >= b.size() || a[n] != b[n])
            return "line " + std::to_string(n + 1) + ": tadah hpo gives " +
                   (n < a.size() ? "'" + a[n] + "'" : "nothing") +
                   ", the written file gives " +
                   (n < b.size() ? "'" + b[n] + "'" : "nothing");
    return "they differ in their last newline";
}

/* The text of the training configuration of the corpus @p name, with the
 * lines @p more at its end. */
std::string corpus_config(const std::string& name, const std::string& more)
{
    return slurp(corpus_dir() / "configs" / name) + more;
}

/* An input of a target file @p target, its lines, with the training
 * configuration @p config, in a directory with the fixture files of the
 * corpus. */
Case case_of(const std::string& config, const std::string& target)
{
    Case c;
    c.id = "case";
    c.config = config;
    c.file = target;
    c.tree = (corpus_dir() / "fixtures").string();
    return c;
}

/* Requires that the input @p c, with the validation configuration
 * @p validation, gives under the parser of STAGE2 what it gives today;
 * the written configuration. */
std::string same_as_today(const Case& c, const std::string& validation = "")
{
    const Result r = write_and_read(c, "", validation);
    INFO(r.text + "\n" + r.written);
    REQUIRE(r.kind == ".dump");
    INFO(first_difference(r.want, r.text));
    CHECK(r.text == r.want);
    return r.written;
}

/* The line @p line without the blanks at its ends, each run of blanks
 * inside it one blank. */
std::string blanks_squeezed(const std::string& line)
{
    std::istringstream in(line);
    std::string out;
    for (std::string w; in >> w;) out += (out.empty() ? "" : " ") + w;
    return out;
}

/* Whether the text @p text has a line that is @p line, but for its
 * blanks. */
bool has_line(const std::string& text, const std::string& line)
{
    for (const std::string& l : lines_of(text))
        if (blanks_squeezed(l) == blanks_squeezed(line)) return true;
    return false;
}

/* The lines of a target file, joined: no literal of this file reads as a
 * target file. */
std::string joined(std::initializer_list<const char*> lines)
{
    std::string out;
    for (const char* l : lines) out += std::string(l) + "\n";
    return out;
}

}  // namespace

TEST_CASE("nested writer: every input of the frozen corpus of target files, "
          "written with its training configuration as one configuration, "
          "gives under the parser of STAGE2 the description that the corpus "
          "holds",
          "[nested_writer]")
{
    REQUIRE(fs::exists(corpus_dir() / "corpus.toml"));
    const std::vector<Input> inputs = read_corpus();
    REQUIRE(!inputs.empty());
    std::size_t dumps = 0, errors = 0;
    std::vector<std::string> wrong;
    for (const Input& in : inputs) {
        Result r;
        try {
            r = write_and_read(in.c, in.expected);
        } catch (const std::exception& e) {
            wrong.push_back(in.c.id + ": " + e.what());
            continue;
        }
        if (luksan_refused_here(in.c.file, r.kind == ".error" ? r.text : "",
                                "")) {
            ++errors;
            continue;
        }
        (ends_with(in.expected, ".dump") ? dumps : errors) += 1;
        if (!ends_with(in.expected, r.kind))
            wrong.push_back(in.c.id + ": the corpus holds " + in.expected +
                            ", the writer and the parser of STAGE2 give " +
                            r.kind + " " + r.text + "\n" + r.written);
        else if (r.text != r.want)
            wrong.push_back(in.c.id + ": " + in.expected + ", " +
                            first_difference(r.want, r.text) + "\n" +
                            r.written);
    }
    INFO(inputs.size() << " inputs, " << dumps << " read, " << errors
                       << " refused");
    const std::size_t shown = 10;
    for (std::size_t i = 0; i < wrong.size() && i < shown; ++i)
        UNSCOPED_INFO(wrong[i]);
    if (wrong.size() > shown)
        UNSCOPED_INFO("... and " << wrong.size() - shown << " more inputs");
    CHECK(wrong.empty());
    CHECK(dumps > 0);
    CHECK(errors > 0);
}

/* Pins: LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT (MAXTIME) at the top level
 * apply to the lines after them; the last line of each holds for the
 * OBJECTIVE block, and a line that took another value keeps it as its own
 * option: the first PC_LAMMPS line --failscore 100 and --maxtime 30, its
 * term without a loss function L1; a term with a loss function of its own
 * keeps it. */
TEST_CASE("nested writer: a line that took a LOSS, FAILSCORE or script "
          "timeout from a line above it keeps the value as its own option",
          "[nested_writer]")
{
    const std::string written = same_as_today(case_of(
        corpus_config("default.tadah", ""),
        joined({"FAILSCORE 100", "PC_SCRIPT_TIMEOUT 30", "LOSS L1",
                "PC_LAMMPS --script lines_pc.in --varloss E 1 1 "
                "--varloss S 0 1 HUBER 3",
                "FAILSCORE 200", "MAXTIME 60", "LOSS L2",
                "PC_LAMMPS --script lines_pc.in --varloss E 1 1",
                "PC_ERMSE 0 1", "OPTIM CGRID2B (1) 0.5 1.5", "OPTIMIZER",
                "LIB NLOPT", "ALGO LN_SBPLX", "MAXEVAL 10",
                "ENDOPTIMIZER"})));
    for (const char* line :
         {"LOSS L2", "FAILSCORE 200", "PC_SCRIPT_TIMEOUT 60",
          "PC_LAMMPS --script lines_pc.in --varloss E 1 1 L1 --varloss S 0 1 "
          "HUBER 3 --failscore 100 --maxtime 30",
          "PC_LAMMPS --script lines_pc.in --varloss E 1 1"}) {
        INFO(line);
        CHECK(has_line(written, line));
    }
    CHECK_FALSE(has_line(written, "LOSS L1"));
    CHECK_FALSE(has_line(written, "MAXTIME 60"));
}

/* Pins: the OPTIMIZER block is the SOLVER block of STAGE2: the STRATEGY
 * and REFINE blocks give it their lines and TYPE gives none; the INIT
 * blocks of OPTIMIZER and STRATEGY are one INIT block; LOG_HP is
 * LOG_ABOVE, OPTIM_SCALE SCALE; THREADS is the run setting WORKERS; a
 * STRATEGY line in INIT is METHOD. */
TEST_CASE("nested writer: the blocks of an OPTIMIZER block are the SOLVER "
          "block of STAGE2, and THREADS is WORKERS",
          "[nested_writer]")
{
    const std::string written = same_as_today(case_of(
        corpus_config("default.tadah", ""),
        joined({"# the search", "", "OPTIM CGRID2B (1) 0.5 1.5",
                "OPTIM_SCALE NONE", "PC_ERMSE 0 1", "OPTIMIZER", "INIT",
                "STRATEGY CONFIG", "ENDINIT", "THREADS 2", "STRATEGY",
                "TYPE PRESTAGE   # explore, then refine", "LOG_HP 10",
                "INIT", "METHOD LHS 3", "SEED 4", "ENDINIT", "EXPLORE",
                "LIB TADAH", "ALGO RANDOM", "MAXEVAL 5", "SEED 1",
                "ENDEXPLORE", "REFINE", "LIB NLOPT", "ALGO LN_BOBYQA",
                "MAXEVAL 8", "ENDREFINE", "TOPK 2", "ENDSTRATEGY",
                "ENDOPTIMIZER"})));
    // The lines of STAGE2 and after it, and those directly in FITMODE.
    const std::vector<std::string> lines = lines_of(written);
    const auto at = [&](const std::string& line) {
        bool stage2 = false;
        for (std::size_t k = 0; k < lines.size(); ++k) {
            stage2 = stage2 || blanks_squeezed(lines[k]) == "STAGE2";
            if (blanks_squeezed(lines[k]) == line &&
                (stage2 || line == "WORKERS 2"))
                return k;
        }
        return lines.size();
    };
    for (const char* line :
         {"WORKERS 2", "SOLVER", "LOG_ABOVE 10", "SCALE NONE", "TOPK 2",
          "METHOD CONFIG", "METHOD LHS 3", "# explore, then refine",
          "# the search", "ENDSOLVER"}) {
        INFO(line);
        CHECK(at(line) < lines.size());
    }
    for (const char* line : {"OPTIMIZER", "STRATEGY", "REFINE", "THREADS 2"}) {
        INFO(line);
        CHECK(at(line) == lines.size());
    }
    // One INIT block, with the chain in the order of the file, in SOLVER.
    std::size_t inits = 0;
    for (const std::string& l : lines) inits += blanks_squeezed(l) == "INIT";
    CHECK(inits == 1);
    CHECK(at("METHOD CONFIG") < at("METHOD LHS 3"));
    CHECK(at("SOLVER") < at("INIT"));
    CHECK(at("ENDINIT") < at("ENDSOLVER"));
    CHECK(at("WORKERS 2") < at("STAGE2"));
    CHECK(at("# the search") < at("FIT CGRID2B (1) 0.5 1.5"));
}

/* Pins: an OPTIM line of a setting of the fit is a FIT line of its path:
 * LAMBDA of STAGE1.OBJECTIVE, the priority WDBFILE of the DATA block of the
 * training data, the second value of OALGO as the RANK_TOL of STAGE1, and
 * FIXWEIGHT as WEIGHTS. */
TEST_CASE("nested writer: an OPTIM line of a setting of the fit is a FIT "
          "line of its path",
          "[nested_writer]")
{
    std::string config;
    for (const std::string& l :
         lines_of(corpus_config("default.tadah", "")))
        if (words(l).empty() || (words(l).front() != "OALGO"))
            config += l + "\n";
    config += joined({"OALGO 1 1e-8", "FIXINDEX 1", "FIXWEIGHT 0.5",
                      "WDBFILE 1"});
    const std::string written = same_as_today(case_of(
        config,
        joined({"OPTIM LAMBDA (1) 1e-4 1e-2 LOG", "OPTIM WDBFILE (1) 0.5 2",
                "OPTIM OALGO (2) 1e-10 1e-6 LOG", "OPTIM FIXWEIGHT (1) 0 1",
                "PC_ERMSE 0 1", "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX",
                "MAXEVAL 10", "ENDOPTIMIZER"})));
    for (const char* line :
         {"FIT STAGE1.OBJECTIVE.LAMBDA (1) 1e-4 1e-2 LOG",
          "FIT train.WDBFILE (1) 0.5 2",
          "FIT STAGE1.SOLVER.RANK_TOL (1) 1e-10 1e-6 LOG",
          "FIT WEIGHTS (1) 0 1", "FIX WEIGHTS (1) 0.5", "RANK_TOL 1e-8"}) {
        INFO(line);
        CHECK(has_line(written, line));
    }
}

/* Pins: the datasets of the validation configuration, with their filters
 * and comments, are the DATA block val, which STAGE2 names on its
 * VALIDATION line, and STAGE1 names the block of the training data. */
TEST_CASE("nested writer: the validation configuration is the DATA block "
          "that STAGE2 reads as validation data",
          "[nested_writer]")
{
    const std::string written = same_as_today(
        case_of(corpus_config("default.tadah", ""),
                joined({"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                        "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX",
                        "MAXEVAL 10", "ENDOPTIMIZER"})),
        joined({"# the validation data", "DBFILE val.db   # one dataset",
                "EFILTER -10 10"}));
    const std::vector<std::string> lines = lines_of(written);
    const std::string expected[] = {
        "    DATA", "        ID val", "        # the validation data",
        "        DBFILE val.db   # one dataset", "        EFILTER -10 10",
        "    ENDDATA"};
    const auto first = std::find(lines.begin(), lines.end(), expected[0] +
                                 std::string());
    REQUIRE(first != lines.end());
    const auto val = std::search(lines.begin(), lines.end(),
                                 std::begin(expected), std::end(expected));
    CHECK(val != lines.end());
    CHECK(has_line(written, "TRAINING train"));
    CHECK(has_line(written, "VALIDATION val"));
}

/* Pins: a validation configuration that tadah hpo refuses is refused with
 * its message, and nothing is written. */
TEST_CASE("nested writer: a validation configuration that tadah hpo "
          "refuses is refused with its message",
          "[nested_writer]")
{
    const Case c = case_of(corpus_config("default.tadah", ""),
                           joined({"OPTIM CGRID2B (1) 0.5 1.5",
                                   "PC_ERMSE 0 1", "OPTIMIZER", "LIB NLOPT",
                                   "ALGO LN_SBPLX", "MAXEVAL 10",
                                   "ENDOPTIMIZER"}));
    const Result r = write_and_read(c, "", joined({"DBFILE val.db",
                                                   "FORCE true"}));
    CHECK(r.kind == ".error");
    CHECK(r.text == r.want);
    CHECK(r.text.find("FORCE") != std::string::npos);
}

/* Pins: a PC_OBSERVABLE line that took a LOSS above it, not the last LOSS
 * of the file, keeps it as its option --loss. */
TEST_CASE("nested writer: a PC_OBSERVABLE line that took a LOSS above it "
          "keeps it as its option --loss",
          "[nested_writer]")
{
    const std::string written = same_as_today(case_of(
        corpus_config("default.tadah", ""),
        joined({"LOSS L1",
                "PC_OBSERVABLE cohesive_energy --species H --target 2.0 "
                "--weight 1 --hotvar a0 1.5 2.5",
                "LOSS L2", "PC_ERMSE 0 1", "OPTIM CGRID2B (1) 0.5 1.5",
                "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX", "MAXEVAL 10",
                "ENDOPTIMIZER"})));
    CHECK(has_line(written, "LOSS L2"));
    CHECK(has_line(written, "PC_OBSERVABLE cohesive_energy --species H "
                            "--target 2.0 --weight 1 --hotvar a0 1.5 2.5 "
                            "--loss L1"));
}

/* Pins: a --varloss term that a LAMMPS option follows (a word that starts
 * with - and is no number) has no loss function of its own: it took the
 * LOSS above its line, and keeps it, before the option. */
TEST_CASE("nested writer: a --varloss term followed by an option of the "
          "LAMMPS command line keeps the LOSS above its line",
          "[nested_writer]")
{
    const std::string written = same_as_today(case_of(
        corpus_config("default.tadah", ""),
        joined({"LOSS L1",
                "PC_LAMMPS --script lines_pc.in --varloss E 5 1 -echo none",
                "LOSS HUBER 2", "PC_ERMSE 0 1", "OPTIM CGRID2B (1) 0.5 1.5",
                "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX", "MAXEVAL 10",
                "ENDOPTIMIZER"})));
    CHECK(has_line(written, "LOSS HUBER 2"));
    CHECK(has_line(written, "PC_LAMMPS --script lines_pc.in --varloss E 5 1 "
                            "L1 -echo none"));
}

/* What the start of a run of tadah hpo gives for the input @p c (its
 * check of the setup, validate_nfp_setup, with training data and without
 * validation data): its refusal, "" for none. */
std::string start_today(const Case& c)
{
    using namespace tadah;
    core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(c);
    const nfptarget_cases::Printed printed;
    try {
        core::Context ctx = nfptarget_cases::case_config(c);
        const solvers::NFPTargets t(ctx, dir.target());
        solvers::validate_nfp_setup(ctx, t, true, false);
    } catch (const std::exception& e) {
        return e.what();
    }
    return std::string();
}

/* Pins: TYPE PRESTAGE without an EXPLORE block, which today's parser
 * reads and the start of a run refuses, and which no line of a SOLVER
 * block can say, is refused by the writer with that refusal. */
TEST_CASE("nested writer: TYPE PRESTAGE without an EXPLORE block is "
          "refused as the start of tadah hpo refuses it",
          "[nested_writer]")
{
    const Case c = case_of(
        corpus_config("default.tadah", ""),
        joined({"OPTIM CGRID2B (1) 0.5 1.5",
                "PC_LAMMPS --script lines_pc.in --varloss E 1 1", "OPTIMIZER",
                "STRATEGY", "TYPE PRESTAGE", "LIB NLOPT", "ALGO LN_SBPLX",
                "MAXEVAL 10", "ENDSTRATEGY", "ENDOPTIMIZER"}));
    const std::string today = start_today(c);
    INFO(today);
    REQUIRE(today.find("STRATEGY TYPE PRESTAGE requires an EXPLORE") !=
            std::string::npos);
    const Result r = write_and_read(c, "");
    CHECK(r.kind == ".error");
    CHECK(r.text == today);
}

/* Pins: the THREADS of an EXPLORE block, which sets how many candidates
 * its algorithm proposes together, is the count key of the algorithm with
 * the value it gives today: PARAM REPLICAS for TADAH:ANNEAL_PT, the larger
 * of THREADS and 2; POPULATION for TADAH:ANNEAL_PA, the larger of 4 THREADS
 * and 16; PARAM EVALS_AT_ONCE for DLIB:GFS. Under the parser of STAGE2 the
 * description of the exploration holds that count, and no THREADS, and is
 * today's in all else. */
TEST_CASE("nested writer: the THREADS of an EXPLORE block is the count key "
          "of the algorithm of the exploration",
          "[nested_writer]")
{
    struct Algo {
        const char *lib, *algo, *line, *field;
    };
    for (const Algo& a :
         {Algo{"TADAH", "ANNEAL_PT", "PARAM REPLICAS 3",
               "spec.prestage.param[REPLICAS] = 3"},
          Algo{"TADAH", "ANNEAL_PA", "POPULATION 16",
               "spec.prestage.pop = 16"},
          Algo{"DLIB", "GFS", "PARAM EVALS_AT_ONCE 3",
               "spec.prestage.param[EVALS_AT_ONCE] = 3"}}) {
        INFO(a.algo);
        const Case c = case_of(
            corpus_config("default.tadah", ""),
            joined({"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1", "OPTIMIZER",
                    "STRATEGY", "TYPE PRESTAGE", "LIB NLOPT",
                    "ALGO LN_BOBYQA", "MAXEVAL 8", "EXPLORE",
                    (std::string("LIB ") + a.lib).c_str(),
                    (std::string("ALGO ") + a.algo).c_str(), "MAXEVAL 6",
                    "SEED 1", "THREADS 3", "ENDEXPLORE", "ENDSTRATEGY",
                    "ENDOPTIMIZER"}));
        const Result r = write_and_read(c, "");
        INFO(r.text + "\n" + r.written);
        REQUIRE(r.kind == ".dump");
        CHECK(has_line(r.written, a.line));
        CHECK_FALSE(has_line(r.written, "THREADS 3"));
        // The count in place of THREADS; every other field today's.
        const auto without = [&](const std::string& dump) {
            std::string out;
            for (const std::string& l : lines_of(dump))
                if (l.rfind("spec.prestage.num_threads", 0) != 0 &&
                    l.rfind("spec.prestage.param.size", 0) != 0 &&
                    l != a.field && l.rfind("spec.prestage.pop", 0) != 0)
                    out += l + "\n";
            return out;
        };
        CHECK(has_line(r.want, "spec.prestage.num_threads = 3"));
        CHECK(has_line(r.text, "spec.prestage.num_threads = none"));
        CHECK(has_line(r.text, a.field));
        INFO(first_difference(without(r.want), without(r.text)));
        CHECK(without(r.want) == without(r.text));
    }
}

/* Pins: PARAM REPLICAS AUTO of an EXPLORE block of TADAH:ANNEAL_PT beside
 * its THREADS line, whose AUTO takes the larger of THREADS and 2 today, is
 * PARAM REPLICAS with that number, and THREADS gives no line: under the
 * parser of STAGE2 the description holds that number of replicas, and no
 * THREADS, and is today's in all else. Without THREADS, AUTO takes 2 today
 * and in the current form, and its line stays.
 * Before the fix: the THREADS line stayed, which tadah train refuses. */
TEST_CASE("nested writer: PARAM REPLICAS AUTO beside THREADS in an EXPLORE "
          "block is PARAM REPLICAS with the number that AUTO takes",
          "[nested_writer]")
{
    for (const char* threads : {"THREADS 3", "THREADS 1", ""}) {
        INFO(threads);
        const Case c = case_of(
            corpus_config("default.tadah", ""),
            joined({"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1", "OPTIMIZER",
                    "STRATEGY", "TYPE PRESTAGE", "LIB NLOPT",
                    "ALGO LN_BOBYQA", "MAXEVAL 8", "EXPLORE", "LIB TADAH",
                    "ALGO ANNEAL_PT", "MAXEVAL 6", "SEED 1",
                    "PARAM REPLICAS AUTO", threads, "ENDEXPLORE",
                    "ENDSTRATEGY", "ENDOPTIMIZER"}));
        const Result r = write_and_read(c, "");
        INFO(r.text + "\n" + r.written);
        REQUIRE(r.kind == ".dump");
        CHECK_FALSE(has_line(r.written, "THREADS 3"));
        CHECK_FALSE(has_line(r.written, "THREADS 1"));
        const std::string line = *threads == '\0' ? "PARAM REPLICAS AUTO"
                                 : threads[8] == '3' ? "PARAM REPLICAS 3"
                                                     : "PARAM REPLICAS 2";
        CHECK(has_line(r.written, line));
        if (*threads == '\0') {
            INFO(first_difference(r.want, r.text));
            CHECK(r.text == r.want);
            continue;
        }
        // The number of replicas in place of AUTO and THREADS; every other
        // field today's.
        const auto without = [&](const std::string& dump) {
            std::string out;
            for (const std::string& l : lines_of(dump))
                if (l.rfind("spec.prestage.num_threads", 0) != 0 &&
                    l.rfind("spec.prestage.param", 0) != 0)
                    out += l + "\n";
            return out;
        };
        CHECK(has_line(r.want, "spec.prestage.param_raw[REPLICAS] = \"AUTO\""));
        CHECK(has_line(r.text, "spec.prestage.num_threads = none"));
        CHECK(has_line(r.text, "spec.prestage.param[REPLICAS] = " +
                                   line.substr(line.size() - 1)));
        INFO(first_difference(without(r.want), without(r.text)));
        CHECK(without(r.want) == without(r.text));
    }
}

/* Pins: the VALIDATION and CHECK lines of a training configuration, which
 * tadah hpo reads as it reads --validation and --check, give no line: the
 * validation configuration of the line is the DATA block val of STAGE2. */
TEST_CASE("nested writer: a VALIDATION line of the training configuration "
          "names the validation data of STAGE2, and CHECK gives no line",
          "[nested_writer]")
{
    Case c = case_of(corpus_config("default.tadah",
                                   joined({"VALIDATION val.train",
                                           "CHECK true"})),
                     joined({"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                             "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX",
                             "MAXEVAL 10", "ENDOPTIMIZER"}));
    c.fixtures.push_back({"val.train", "DBFILE val.db\n"});
    const std::string written = same_as_today(c);
    CHECK_FALSE(has_line(written, "VALIDATION val.train"));
    CHECK_FALSE(has_line(written, "CHECK true"));
    CHECK(has_line(written, "ID val"));
    CHECK(has_line(written, "DBFILE val.db"));
    CHECK(has_line(written, "VALIDATION val"));
}

/* Pins: OPTIM ALPHA, a setting of the objective of stage 1 that no stage
 * fits in the current form, is the FIT line of its path, which tadah train
 * refuses so: no other form fits it. */
TEST_CASE("nested writer: OPTIM ALPHA is the FIT line of its path, which "
          "tadah train refuses: no stage fits ALPHA",
          "[nested_writer]")
{
    const Result r = write_and_read(
        case_of(corpus_config("default.tadah", ""),
                joined({"OPTIM ALPHA (1) 0.5 2", "PC_ERMSE 0 1", "OPTIMIZER",
                        "LIB NLOPT", "ALGO LN_SBPLX", "MAXEVAL 10",
                        "ENDOPTIMIZER"})),
        "");
    INFO(r.text + "\n" + r.written);
    CHECK(r.want.rfind("target_file = ", 0) == 0);  // today's parse reads it
    CHECK(has_line(r.written, "FIT STAGE1.OBJECTIVE.ALPHA (1) 0.5 2"));
    CHECK(r.kind == ".new-error");
    CHECK(r.text.find("that no stage fits") != std::string::npos);
}

/* Pins: a nest of today without training data, whose FIXINDEX and
 * FIXWEIGHT hold every linear parameter, and with a validation
 * configuration, is written with the line TRAINING NONE in STAGE1 and the
 * DATA block of the validation data alone, which STAGE2 reads: the
 * validation data are no training data of stage 1. */
TEST_CASE("nested writer: a nest without training data is TRAINING NONE in "
          "STAGE1, and its validation data are read by STAGE2 alone",
          "[nested_writer]")
{
    std::string config;
    for (const std::string& l : lines_of(corpus_config("default.tadah", "")))
        if (words(l).empty() || words(l).front() != "DBFILE") config += l + "\n";
    config += joined({"FIXINDEX 1-2", "FIXWEIGHT 0.5 0.25"});
    const std::string written = same_as_today(
        case_of(config, joined({"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                                "OPTIMIZER", "LIB NLOPT", "ALGO LN_SBPLX",
                                "MAXEVAL 10", "ENDOPTIMIZER"})),
        joined({"DBFILE val.db"}));
    CHECK(has_line(written, "TRAINING NONE"));
    CHECK(has_line(written, "ID val"));
    CHECK(has_line(written, "VALIDATION val"));
    CHECK_FALSE(has_line(written, "ID train"));
}
