// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/nested_writer.h>

#include <tadah/core/config_lines.h>
#include <tadah/core/number_format.h>
#include <tadah/core/utils.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfptarget_registry_gen.h>
#include <tadah/solvers/loss_function.h>
#include <tadah/solvers/observables/observable.h>
#include <tadah/solvers/phase_specs.h>
#include <tadah/solvers/startup_validation.h>
#include <tadah/solvers/strategy_rules.h>
#include <tadah/solvers/strict_parse.h>
#include <tadah/mlip/fit/fitmode_registry.h>

#include <cstddef>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace solvers {

namespace {

namespace fit = mlip::fit;
namespace R = nfptarget_registry;
using core::IncludeLine;
using core::LineOrigin;
using core::LogicalLine;

const std::size_t npos = std::string::npos;

std::string upper(const std::string& s) { return core::to_upper(s); }

bool blank(const std::string& text)
{
    return text.find_first_not_of(" \t\r") == npos;
}

/* A physical line of a comment alone: blanks, then the comment. */
bool comment_only(const std::string& text)
{
    const std::size_t at = text.find_first_not_of(" \t\r");
    return at != npos && text[at] == '#';
}

/* The comment of a physical line, from its first '#', without the blanks
 * at its end; empty for none. */
std::string comment_of(const std::string& text)
{
    const std::size_t at = text.find('#');
    return at == npos ? std::string() : core::trim(text.substr(at));
}

/* Prints nothing on std::cout and std::cerr while it lives. */
class Quiet {
public:
    Quiet()
        : out_(std::cout.rdbuf(sink_.rdbuf())),
          err_(std::cerr.rdbuf(sink_.rdbuf()))
    {
    }
    ~Quiet()
    {
        std::cout.rdbuf(out_);
        std::cerr.rdbuf(err_);
    }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;

private:
    std::ostringstream sink_;
    std::streambuf* out_;
    std::streambuf* err_;
};

/* A file as the writer reads it: its physical lines, its logical lines
 * (comments cut, continued lines joined), as today's parsers lex it, and
 * the logical line of each physical line (-1: a blank or comment line). */
struct Text {
    std::string path;
    std::vector<IncludeLine> included_by;
    std::vector<std::string> physical;
    std::vector<LogicalLine> logical;
    std::vector<long> owner;

    LineOrigin origin(std::size_t line) const
    {
        LineOrigin o;
        o.file = path;
        o.first = line;
        o.last = line;
        o.included_by = included_by;
        return o;
    }
};

Text read_text(const std::string& path,
               const std::vector<IncludeLine>& included_by)
{
    Text t;
    t.path = path;
    t.included_by = included_by;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) t.physical.push_back(line);
    t.logical = core::logical_lines(t.physical, path, included_by,
                                    core::Continuation::On);
    t.owner.assign(t.physical.size(), -1);
    for (std::size_t i = 0; i < t.logical.size(); ++i)
        for (std::size_t p = t.logical[i].origin.first;
             p <= t.logical[i].origin.last; ++p)
            t.owner[p - 1] = static_cast<long>(i);
    return t;
}

/* A line of the written text: without the blanks of its place, or as it
 * stands (a physical line that continues the one above), with the lines
 * of today's files it holds. */
struct Line {
    std::string text;
    bool verbatim = false;
    std::vector<LineOrigin> from;
};

/* The changes of the words of a logical line, each word by its number in
 * the line from 0: a word replaced, a text after a word, and a text after
 * the last word. */
struct Edits {
    std::map<std::size_t, std::string> replace;
    std::map<std::size_t, std::string> after;
    std::string append;
};

/* Where each word of the logical line @p l of @p t starts and ends: its
 * physical line, by its index in the file, and its columns. Empty when a
 * word is split between two physical lines. */
struct WordAt {
    std::size_t line, begin, end;
};
std::vector<WordAt> word_places(const Text& t, const LogicalLine& l)
{
    std::vector<WordAt> out;
    for (std::size_t p = l.origin.first - 1; p < l.origin.last; ++p) {
        std::string code = t.physical[p].substr(0, t.physical[p].find('#'));
        const std::size_t end = code.find_last_not_of(" \t\r");
        code = end == npos ? std::string() : code.substr(0, end + 1);
        if (p + 1 < l.origin.last && !code.empty() && code.back() == '\\')
            code.pop_back();
        for (std::size_t at = 0;
             (at = code.find_first_not_of(" \t\r", at)) != npos;) {
            const std::size_t stop = code.find_first_of(" \t\r", at);
            out.push_back({p, at, stop == npos ? code.size() : stop});
            at = stop;
        }
    }
    if (out.size() != l.words.size()) return {};
    for (std::size_t k = 0; k < out.size(); ++k)
        if (t.physical[out[k].line].substr(out[k].begin,
                                           out[k].end - out[k].begin) !=
            l.words[k])
            return {};
    return out;
}

/* The physical lines of the logical line @p l of @p t with the changes
 * @p e: the first without the blanks it starts with, the others as they
 * stand. A first word replaced by a shorter one keeps the column of the
 * word after it. */
std::vector<Line> line_text(const Text& t, const LogicalLine& l,
                            const Edits& e)
{
    std::vector<Line> out;
    const std::vector<WordAt> at = word_places(t, l);
    if (at.empty()) {
        // A word split between two physical lines: the logical line on
        // one line, with the comments of its physical lines.
        std::string text;
        std::string comment;
        for (std::size_t k = 0; k < l.words.size(); ++k) {
            const auto r = e.replace.find(k);
            text += (k ? " " : "") + (r != e.replace.end() ? r->second
                                                           : l.words[k]);
            const auto a = e.after.find(k);
            if (a != e.after.end()) text += a->second;
        }
        text += e.append;
        for (std::size_t p = l.origin.first - 1; p < l.origin.last; ++p) {
            const std::string c = comment_of(t.physical[p]);
            if (!c.empty()) comment += (comment.empty() ? "" : " ") + c;
        }
        Line line;
        line.text = comment.empty() ? text : text + "  " + comment;
        for (std::size_t p = l.origin.first; p <= l.origin.last; ++p)
            line.from.push_back(t.origin(p));
        out.push_back(line);
        return out;
    }
    std::vector<std::string> physical(t.physical.begin() + l.origin.first - 1,
                                      t.physical.begin() + l.origin.last);
    // From the last word back, so that the columns before stay.
    for (std::size_t k = at.size(); k-- > 0;) {
        std::string& text = physical[at[k].line - (l.origin.first - 1)];
        std::string tail;
        if (k + 1 == at.size()) tail += e.append;
        const auto a = e.after.find(k);
        if (a != e.after.end()) tail = a->second + tail;
        if (!tail.empty()) text.insert(at[k].end, tail);
        const auto r = e.replace.find(k);
        if (r == e.replace.end()) continue;
        const std::size_t old = at[k].end - at[k].begin;
        text.replace(at[k].begin, old, r->second);
        const std::size_t next = at[k].begin + r->second.size();
        if (k == 0 && r->second.size() < old && tail.empty() &&
            next < text.size() && (text[next] == ' ' || text[next] == '\t'))
            text.insert(next, std::string(old - r->second.size(), ' '));
    }
    for (std::size_t q = 0; q < physical.size(); ++q) {
        Line line;
        const std::string& text = physical[q];
        if (q == 0) {
            const std::size_t lead = text.find_first_not_of(" \t");
            line.text = lead == npos ? std::string() : text.substr(lead);
        } else {
            line.text = text;
            line.verbatim = true;
        }
        line.from = {t.origin(l.origin.first + q)};
        out.push_back(line);
    }
    return out;
}

/* The line of the comment @p comment alone, of the line @p from. */
Line comment_line(const std::string& comment, const LineOrigin& from)
{
    Line line;
    line.text = comment;
    line.from = {from};
    return line;
}

/* A block of the written text: its lines and the blocks inside it, in
 * order, each block by its index among the blocks of the writer. */
struct Node {
    std::string name;
    std::vector<Line> open;  // the comments above its line, and its line
    std::vector<Line> end;   // the comments above its END line, and that line
    struct Item {
        std::vector<Line> lines;
        std::size_t block = npos;
    };
    std::vector<Item> items;
};

/* The names of the blocks of a target file. */
bool block_name(const std::string& word)
{
    for (const R::Block& b : R::kBlocks)
        if (b.id != R::BlockId::ROOT && b.name == word) return true;
    return false;
}

/* Whether the key @p key of the top level of a target file is a key of an
 * OBJECTIVE block. */
bool objective_key(const std::string& key)
{
    for (const R::Key& k : R::kKeys)
        if (upper(std::string(k.name)) == key &&
            (k.blocks & R::block_bit(R::BlockId::OBJECTIVE)))
            return true;
    return false;
}

/* The text of the loss function @p f, as a LOSS line gives it. */
std::string loss_text(const LossFunction& f)
{
    std::string out = LossFunction::to_string(f.type());
    for (const double p : f.params()) out += " " + core::format_roundtrip(p);
    return out;
}

/* Whether @p word is an option of a line, as the parser of a target file
 * reads it: it starts with - and is no number. */
bool option_word(const std::string& word)
{
    return !word.empty() && word[0] == '-' && !is_number_shaped(word);
}

bool same_loss(const LossFunction& a, const LossFunction& b)
{
    return a.type() == b.type() && a.params() == b.params();
}

/* The writer of the lines of a target file in the current form. */
class StageWriter {
public:
    StageWriter(const Text& t, const NFPTargets& trg,
                const fit::NestedIds& ids)
        : t_(t), trg_(trg), ids_(ids)
    {
        nodes_.emplace_back();  // STAGE2
        nodes_.front().name = "STAGE2";
        // The last line of each key of a setting of the lines after it at
        // the top level, and whether the file holds an OBJECTIVE block.
        std::vector<std::string> open;
        for (std::size_t i = 0; i < t_.logical.size(); ++i) {
            const LogicalLine& l = t_.logical[i];
            const std::string key = upper(l.words.front());
            if (l.words.size() == 1 && block_name(key)) {
                open.push_back(key);
                if (key == "OBJECTIVE") objective_block_ = true;
            } else if (l.words.size() == 1 && key.rfind("END", 0) == 0 &&
                       block_name(key.substr(3))) {
                if (!open.empty()) open.pop_back();
            } else if (open.empty()) {
                const std::string family = family_of(key);
                if (!family.empty()) last_[family] = i;
            }
        }
    }

    /* Reads the lines of the file into their blocks. */
    void run()
    {
        std::vector<std::string> old;     // the blocks of today, open
        std::vector<std::size_t> placed;  // the block each one writes into
        bool first = true;
        for (std::size_t p = 0; p < t_.physical.size(); ++p) {
            if (t_.owner[p] < 0) {
                if (comment_only(t_.physical[p]))
                    pending_.push_back(comment_line(
                        core::trim(t_.physical[p]), t_.origin(p + 1)));
                continue;
            }
            const LogicalLine& l =
                t_.logical[static_cast<std::size_t>(t_.owner[p])];
            if (p + 1 != l.origin.first) continue;
            // The comment lines before the first line describe the file.
            if (first) {
                head_ = std::move(pending_);
                pending_.clear();
                first = false;
            }
            const std::size_t i = static_cast<std::size_t>(t_.owner[p]);
            const std::string key = upper(l.words.front());
            const std::string parent = old.empty() ? "" : old.back();
            const std::size_t into = placed.empty() ? npos : placed.back();
            if (l.words.size() == 1 && block_name(key)) {
                old.push_back(key);
                placed.push_back(open_block(l, key, parent, into));
            } else if (l.words.size() == 1 && key.rfind("END", 0) == 0 &&
                       block_name(key.substr(3))) {
                close_block(l, old.empty() ? "" : old.back(), into);
                if (!old.empty()) old.pop_back();
                if (!placed.empty()) placed.pop_back();
            } else {
                key_line(i, l, key, parent, into);
            }
        }
        tail_ = std::move(pending_);
        pending_.clear();
    }

    /* The lines of STAGE2 and those directly in FITMODE. */
    std::vector<fit::WrittenLine> stage() const
    {
        std::vector<fit::WrittenLine> out;
        const std::size_t depth = 2;
        put(head_, depth, out);
        for (const Node::Item& item : fits_) put(item.lines, depth, out);
        for (const Node::Item& item : nodes_.front().items)
            put(item.lines, depth, out);
        if (objective_ != npos) put_node(objective_, depth, out);
        if (solver_ != npos) put_node(solver_, depth, out);
        put(tail_, depth, out);
        return out;
    }
    std::vector<fit::WrittenLine> run_lines() const
    {
        std::vector<fit::WrittenLine> out;
        for (const Node::Item& item : run_) put(item.lines, 1, out);
        return out;
    }

private:
    const Text& t_;
    const NFPTargets& trg_;
    const fit::NestedIds& ids_;
    std::vector<Node> nodes_;
    std::size_t objective_ = npos, solver_ = npos;
    bool objective_block_ = false;
    std::map<std::string, std::size_t> last_;
    std::vector<Line> pending_, head_, tail_;
    std::vector<Node::Item> fits_, run_;
    /* The settings of the OBJECTIVE block that hold for the whole block,
     * the last line of each of today's keys, first in the block. */
    std::vector<Node::Item> settings_;

    /* LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT, of which MAXTIME at the top
     * level is another name: the key whose line applies to the lines after
     * it; empty for another key. */
    static std::string family_of(const std::string& key)
    {
        if (key == "LOSS" || key == "FAILSCORE" || key == "PC_SCRIPT_TIMEOUT")
            return key;
        if (key == "MAXTIME") return "PC_SCRIPT_TIMEOUT";
        return std::string();
    }

    std::size_t node(const std::string& name)
    {
        nodes_.emplace_back();
        nodes_.back().name = name;
        return nodes_.size() - 1;
    }
    std::size_t solver()
    {
        if (solver_ == npos) solver_ = node("SOLVER");
        return solver_;
    }
    std::size_t objective()
    {
        if (objective_ == npos) objective_ = node("OBJECTIVE");
        return objective_;
    }

    /* The lines of the logical line @p l with the changes @p e, after the
     * comment lines above it. */
    std::vector<Line> lines_of(const LogicalLine& l, const Edits& e)
    {
        std::vector<Line> out = std::move(pending_);
        pending_.clear();
        const std::vector<Line> text = line_text(t_, l, e);
        out.insert(out.end(), text.begin(), text.end());
        return out;
    }

    /* A line that gives no line: its comment stands where it stood. */
    void drop(const LogicalLine& l)
    {
        for (std::size_t p = l.origin.first; p <= l.origin.last; ++p) {
            const std::string c = comment_of(t_.physical[p - 1]);
            if (!c.empty()) pending_.push_back(comment_line(c, t_.origin(p)));
        }
    }

    /* The line @p l with the changes @p e, into the block @p into. */
    void add(std::size_t into, const LogicalLine& l, const Edits& e)
    {
        Node::Item item;
        item.lines = lines_of(l, e);
        nodes_[into].items.push_back(std::move(item));
    }

    /* The line that opens the block @p key of today inside the block
     * @p parent of today, which writes into the block @p into: the block it
     * writes into. */
    std::size_t open_block(const LogicalLine& l, const std::string& key,
                           const std::string& parent, std::size_t into)
    {
        std::size_t b = npos;
        Edits e;
        if (parent.empty() && (key == "OPTIMIZER" || key == "SOLVER")) {
            b = solver();
            e.replace[0] = "SOLVER";
        } else if (parent.empty() && key == "OBJECTIVE") {
            b = objective();
        } else if (key == "STRATEGY" || key == "REFINE") {
            // Their lines stand directly in the block of the solver.
            drop(l);
            return into;
        } else if (into != npos) {
            // A block of the solver: a second one continues the first.
            for (const Node::Item& item : nodes_[into].items)
                if (item.block != npos && nodes_[item.block].name == key)
                    b = item.block;
            if (b != npos) {
                drop(l);
                return b;
            }
            b = node(key);
            Node::Item item;
            item.block = b;
            nodes_[into].items.push_back(item);
        }
        if (b == npos) {
            drop(l);
            return into;
        }
        if (nodes_[b].open.empty()) nodes_[b].open = lines_of(l, e);
        else drop(l);
        return b;
    }

    /* The END line @p l of the block @p key of today, which wrote into the
     * block @p into. */
    void close_block(const LogicalLine& l, const std::string& key,
                     std::size_t into)
    {
        // The comment lines above it stand last in the block.
        if (into != npos && !pending_.empty()) {
            Node::Item item;
            item.lines = std::move(pending_);
            pending_.clear();
            nodes_[into].items.push_back(std::move(item));
        }
        if (into == npos || key == "STRATEGY" || key == "REFINE") {
            drop(l);
            return;
        }
        Edits e;
        e.replace[0] = "END" + nodes_[into].name;
        nodes_[into].end = lines_of(l, e);
    }

    /* The line @p l (logical line @p i) of the key @p key in the block
     * @p parent of today, which writes into the block @p into. */
    void key_line(std::size_t i, const LogicalLine& l, const std::string& key,
                  const std::string& parent, std::size_t into)
    {
        Edits e;
        if (parent.empty()) {
            top_line(i, l, key);
            return;
        }
        const bool optimiser = parent == "OPTIMIZER" || parent == "SOLVER" ||
                               parent == "STRATEGY" || parent == "REFINE";
        if (optimiser && key == "THREADS") {
            // The workers of the run.
            e.replace[0] = "WORKERS";
            Node::Item item;
            item.lines = lines_of(l, e);
            run_.push_back(std::move(item));
            return;
        }
        if (optimiser && key == "TYPE") {
            // N_STARTS and an EXPLORE block say how the solver runs.
            drop(l);
            return;
        }
        if (parent == "EXPLORE" && key == "THREADS") {
            // A line that the algorithm of the exploration does not read
            // stays, as today's run refuses it.
            if (explore_threads(l, e) == Threads::None) drop(l);
            else add(into, l, e);
            return;
        }
        // PARAM REPLICAS AUTO, which takes the count of the THREADS line of
        // its block today: that count.
        if (parent == "EXPLORE" && key == "PARAM" && l.words.size() == 3 &&
            upper(l.words[1]) == "REPLICAS" && auto_replicas() > 0)
            e.replace[2] = std::to_string(auto_replicas());
        if (key == "GRAD_STRATEGY") e.replace[0] = "GRADIENT";
        if (key == "LOG_HP") e.replace[0] = "LOG_ABOVE";
        if ((parent == "INIT" || parent == "RESTART") && key == "STRATEGY")
            e.replace[0] = "METHOD";
        if (into == npos) into = 0;
        add(into, l, e);
    }

    /* A line at the top level of the target file. */
    void top_line(std::size_t i, const LogicalLine& l, const std::string& key)
    {
        Edits e;
        if (key == "OPTIM" || key == "FIT") {
            fit_line(l, e);
            Node::Item item;
            item.lines = lines_of(l, e);
            fits_.push_back(std::move(item));
            return;
        }
        const std::string family = family_of(key);
        if (!family.empty()) {
            // The last line of its key holds for the block; the others
            // give their values to the lines that took them.
            if (last_.at(family) != i) {
                drop(l);
                return;
            }
            if (key == "MAXTIME") e.replace[0] = "PC_SCRIPT_TIMEOUT";
            Node::Item item;
            item.lines = lines_of(l, e);
            settings_.push_back(std::move(item));
            objective();
            return;
        }
        if (key == "OPTIM_SCALE") {
            e.replace[0] = "SCALE";
            add(solver(), l, e);
            return;
        }
        const fit::KeyEntry* run =
            fit::every_build_registry().key(key, "FITMODE");
        if (run && run->kind == fit::SettingKind::Run) {
            Node::Item item;
            item.lines = lines_of(l, e);
            run_.push_back(std::move(item));
            return;
        }
        if (objective_key(key)) {
            if (!objective_block_) options(l, key, e);
            add(objective(), l, e);
            return;
        }
        Node::Item item;
        item.lines = lines_of(l, e);
        fits_.push_back(std::move(item));
    }

    /* An OPTIM or FIT line: a FIT line of the path of the setting of stage 1
     * that it fits (mlip::fit::fit_line_words()). */
    void fit_line(const LogicalLine& l, Edits& e) const
    {
        for (const auto& w : mlip::fit::fit_line_words(l.words, ids_.training))
            e.replace[w.first] = w.second;
    }

    /* The number of replicas of the line PARAM REPLICAS AUTO of the
     * EXPLORE block of TADAH:ANNEAL_PT beside a THREADS line of that block,
     * which AUTO takes today: the larger of THREADS and 2; 0 for no such
     * block. Without the THREADS line AUTO takes 2, today and in the
     * current form. */
    std::size_t auto_replicas() const
    {
        const OptimizerSpec* x = trg_.spec.prestage.get();
        if (!x || x->lib != "TADAH" || x->algo != "ANNEAL_PT" ||
            !x->num_threads)
            return 0;
        const auto raw = x->param_raw.find("REPLICAS");
        if (raw == x->param_raw.end() || upper(raw->second) != "AUTO")
            return 0;
        return std::max<std::size_t>(*x->num_threads, 2);
    }

    /* What the THREADS line @p l of an EXPLORE block gives: the line of the
     * count key of the algorithm of the exploration, of which THREADS sets
     * how many candidates it proposes together today, with the value that
     * THREADS gives it (the changes in @p e); no line, when that count is
     * given (also by PARAM REPLICAS AUTO, whose line holds the count:
     * auto_replicas()), or when the algorithm reads THREADS for how many
     * points run at once alone; the line as it stands for another
     * algorithm, which does not read it. The candidates, and so the
     * evaluations, of a run do not depend on how many run at once. */
    enum class Threads { Count, None, Kept };
    Threads explore_threads(const LogicalLine& l, Edits& e) const
    {
        const OptimizerSpec* x = trg_.spec.prestage.get();
        std::size_t n = 0;
        try {
            if (!x || l.words.size() != 2) return Threads::Kept;
            n = std::stoul(l.words[1]);
        } catch (const std::exception&) {
            return Threads::Kept;
        }
        const auto algo = [&](const char* lib, const char* name) {
            return x->lib == lib && x->algo == name;
        };
        // The key of the line, the name of its parameter ("": none) and
        // the count.
        const auto count = [&](const std::string& key, const std::string& name,
                               std::size_t value) {
            e.replace[0] = key;
            e.replace[1] =
                (name.empty() ? std::string() : name + " ") +
                std::to_string(value);
            return Threads::Count;
        };
        if (algo("TADAH", "ANNEAL_PT")) {
            // REPLICAS, else the larger of THREADS and 2.
            if (auto_replicas() > 0) return Threads::None;
            if (x->param_raw.count("REPLICAS")) return Threads::Kept;
            if (x->param.count("REPLICAS")) return Threads::None;
            return count("PARAM", "REPLICAS", std::max<std::size_t>(n, 2));
        }
        if (algo("TADAH", "ANNEAL_PA")) {
            // POPULATION, else the larger of 4 THREADS and 16.
            if (x->pop) return Threads::None;
            return count("POPULATION", "", std::max<std::size_t>(4 * n, 16));
        }
        if (algo("DLIB", "GFS")) {
            if (x->param.count("EVALS_AT_ONCE")) return Threads::None;
            return count("PARAM", "EVALS_AT_ONCE", n);
        }
        // ASA:ASA runs the points of a block on the workers of the run;
        // Gener_Block is its count.
        if (algo("ASA", "ASA")) return Threads::None;
        return Threads::Kept;
    }

    /* The options that a PC_LAMMPS, PC_FAILPROBE or PC_OBSERVABLE line at
     * the top level of a file without an OBJECTIVE block needs to keep the
     * values it took from the lines above it: those that the block, whose
     * values are the last lines of their keys, does not give it. */
    void options(const LogicalLine& l, const std::string& key, Edits& e) const
    {
        const std::size_t line = l.origin.last;
        if (key == "PC_LAMMPS" || key == "PC_FAILPROBE") {
            for (const LammpsSim& s : trg_.LS) {
                if (s.line != line) continue;
                if (s.reads_default_failscore &&
                    s.failscore != trg_.FAIL_SCORE)
                    e.append += " --failscore " +
                                core::format_roundtrip(s.failscore);
                if (s.reads_default_maxtime && s.maxtime != trg_.MAX_TIME)
                    e.append += " --maxtime " + s.maxtime;
                // Each --varloss term without a loss function of its own.
                std::size_t term = 0;
                for (std::size_t k = 0; k < l.words.size(); ++k) {
                    if (l.words[k] != "--varloss") continue;
                    // A word after the weight that is no option (a word that
                    // starts with - and is no number, as the parser reads
                    // it) names the loss function of the term.
                    const std::size_t weight = k + 3;
                    const bool own = weight + 1 < l.words.size() &&
                                     !option_word(l.words[weight + 1]);
                    if (term < s.lossFn.size() && weight < l.words.size() &&
                        !own && !same_loss(s.lossFn[term], trg_.globalLoss))
                        e.after[weight] = " " + loss_text(s.lossFn[term]);
                    ++term;
                }
            }
            return;
        }
        if (key != "PC_OBSERVABLE") return;
        for (std::size_t k = 0; k < trg_.observable_lines.size() &&
                                k < trg_.observables.size();
             ++k) {
            const Observable& o = *trg_.observables[k];
            if (trg_.observable_lines[k].number == line &&
                o.reads_default_loss() &&
                !same_loss(o.lossfn(), trg_.globalLoss))
                e.append += " --loss " + loss_text(o.lossfn());
        }
    }

    /* The lines @p lines at the depth @p depth of FITMODE, appended to
     * @p out. */
    static void put(const std::vector<Line>& lines, std::size_t depth,
                    std::vector<fit::WrittenLine>& out)
    {
        for (const Line& l : lines) {
            fit::WrittenLine w;
            w.text = l.verbatim ? l.text : std::string(4 * depth, ' ') + l.text;
            w.from = l.from;
            out.push_back(std::move(w));
        }
    }

    void put_node(std::size_t b, std::size_t depth,
                  std::vector<fit::WrittenLine>& out) const
    {
        const Node& n = nodes_[b];
        std::vector<Line> open = n.open;
        if (open.empty()) open.push_back(Line{n.name, false, {}});
        put(open, depth, out);
        if (b == objective_)
            for (const Node::Item& item : settings_)
                put(item.lines, depth + 1, out);
        for (const Node::Item& item : n.items) {
            put(item.lines, depth + 1, out);
            if (item.block != npos) put_node(item.block, depth + 1, out);
        }
        std::vector<Line> end = n.end;
        if (end.empty()) end.push_back(Line{"END" + n.name, false, {}});
        put(end, depth, out);
    }
};

/* The lines of the DATA block of the validation configuration @p t, and
 * of the files that it includes with CONFIG, in their place, appended to
 * @p out. */
void validation_lines(const Text& t, std::vector<fit::WrittenLine>& out)
{
    const std::string indent(8, ' ');
    std::vector<Line> pending;
    for (std::size_t p = 0; p < t.physical.size(); ++p) {
        if (t.owner[p] < 0) {
            if (comment_only(t.physical[p]))
                pending.push_back(
                    comment_line(core::trim(t.physical[p]), t.origin(p + 1)));
            continue;
        }
        const LogicalLine& l = t.logical[static_cast<std::size_t>(t.owner[p])];
        if (p + 1 != l.origin.first) continue;
        std::vector<Line> lines = std::move(pending);
        pending.clear();
        if (upper(l.words.front()) == "CONFIG") {
            for (std::size_t q = l.origin.first; q <= l.origin.last; ++q) {
                const std::string c = comment_of(t.physical[q - 1]);
                if (!c.empty()) lines.push_back(comment_line(c, t.origin(q)));
            }
            for (const Line& c : lines)
                out.push_back(fit::WrittenLine{indent + c.text, c.from, {}});
            std::vector<IncludeLine> chain = t.included_by;
            chain.push_back(IncludeLine{"CONFIG", t.path, l.origin.first,
                                        l.origin.last});
            validation_lines(
                read_text(core::removeFirstWord(core::trim(l.text),
                                                l.words.front()),
                          chain),
                out);
            continue;
        }
        const std::vector<Line> text = line_text(t, l, Edits{});
        lines.insert(lines.end(), text.begin(), text.end());
        for (const Line& c : lines)
            out.push_back(fit::WrittenLine{
                c.verbatim ? c.text : indent + c.text, c.from, {}});
    }
    for (const Line& c : pending)
        out.push_back(fit::WrittenLine{indent + c.text, c.from, {}});
}

}  // namespace

mlip::fit::NestedLines nested_lines(const mlip::fit::WriterInput& input,
                                    const core::Context& context,
                                    const mlip::KeyProvenance* provenance,
                                    const mlip::fit::NestedIds& ids)
{
    // The files of the run as tadah hpo takes them from its context (an
    // option or a line of the training configuration), and today's parse
    // of the target file and of the validation configuration, with their
    // refusals, in the order of a run.
    mlip::fit::RunInput run = nfp_run_input(context, provenance);
    const std::string file = run.stage_file ? *run.stage_file : input.target;
    std::unique_ptr<NFPTargets> trg;
    std::string validation;
    {
        const Quiet quiet;
        trg = std::make_unique<NFPTargets>(
            run.context, StageInput::target_file(file), provenance,
            TargetsPurpose::Check);
        // TYPE PRESTAGE without an EXPLORE block, which the start of a run
        // refuses today, and no line of the SOLVER block can say.
        if (trg->spec.strategy_type == StrategyType::PRESTAGE &&
            !trg->spec.prestage) {
            try {
                require_prestage_explore(trg->spec);
            } catch (const std::exception& e) {
                throw std::runtime_error(with_block_line(trg->spec, e.what()));
            }
        }
        validation = validation_config_file(run.validation);
        if (!validation.empty()) validation_block(validation, *trg);
    }
    mlip::fit::NestedLines out;
    const Text target = read_text(file, {});
    StageWriter writer(target, *trg, ids);
    writer.run();
    out.run = writer.run_lines();
    out.stage = writer.stage();
    if (!validation.empty())
        validation_lines(read_text(validation, {}), out.validation);
    return out;
}

}  // namespace solvers
}  // namespace tadah
