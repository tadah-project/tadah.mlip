// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* nfptarget_parser.h -- the registry-driven parser of the target file.
 *
 * It reads a stage (StageInput: a tree of nodes whose lines carry their
 * origin, as the lexer of the configuration gives them: comments cut,
 * continued lines joined), or a target file read into the stage of its
 * lines, into a ParsedTarget (NFPTargets reads its target with it), driven by the generated tables of the registry (blueprint/README.md, "The generated tables"):
 *   - the frame of a refusal and the refusal of an unfinished last line
 *     ([lexing]), at the line's number in its file, with the CONFIG lines
 *     that include the file;
 *   - the key of each line, the first word, read in any letter case
 *     ([lexing] key_case): a word that names a key, a block, an END line
 *     or a removed keyword in another case is read as the registry writes
 *     it (canonical_key());
 *   - each line tried in structure::check_order: the block lines (a line
 *     that opens a block in structure::open_order, an END line in
 *     close_order, with the checks of Block::close_steps), the removed
 *     keywords, the refusals of INNER, SOLVER and OBJECTIVE, the keys of
 *     the optimiser group, the keys of INIT and RESTART, of NOISE, LOG_HP
 *     and LOG_ABOVE, the keys of STRATEGY and SOLVER, the keys of
 *     OBJECTIVE (read as the top-level keys are), the unknown-key refusal
 *     of a block and the top-level keys;
 *   - the lines of an OBJECTIVE block whose key holds for the whole block
 *     (LOSS, FAILSCORE, PC_SCRIPT_TIMEOUT) before its other lines, so
 *     that each line of the block takes them wherever it stands;
 *   - the line of a key in the steps of its place (structure::line_steps_*,
 *     Key::steps): its repeat rule (Key::repeat), its value and its options
 *     (the key's handler, nfptarget_handlers.cpp) and the leftover check of
 *     the group;
 *   - the checks at the end of the file in structure::eof_order.
 * Private to HPO: the tests reach it through NFPTargets, whose constructor
 * calls parse_target_file() or parse_stage(). */

#include "nfptarget_reads.h"

#include <tadah/solvers/nfp_targets.h>

#include <cstddef>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace solvers {
namespace nfptarget {

namespace R = nfptarget_registry;

/* Reads the stage `stage`, the node of a StageInput, into `target`
 * (whose OPTIM reader is prepared: ParsedTarget::prepare_optim_reader): its
 * lines and blocks in the order of their first physical lines, a block as
 * the line of its name, its lines and blocks and the line of END and its
 * name. Throws std::runtime_error with the refusal of the first line or
 * check that refuses the stage. The refusal of the line being read names
 * it where it is: its number in its file (LineOrigin::last of a logical
 * line), its file and the CONFIG lines that include it
 * (config_line_error); a refusal of a line read before names it by its
 * number and the file of the stage (stage.origin), and a message that
 * names another line names it by its number in its file. */
void parse_stage(ParsedTarget& target, const core::ConfigNode& stage);

/* Reads the target file `fn` into `target`: the stage of its lines, the
 * first as line 1 of `fn` (mlip::read_target_lines), read by
 * parse_stage(). */
void parse_target_file(ParsedTarget& target, const std::string& fn);

/* The key `word` as the registry writes it: the name of a key, a block,
 * an END line, a removed keyword or a word a block reads as a key that
 * equals `word` in any letter case, when [lexing] reads keys in any case;
 * `word` itself otherwise. */
std::string canonical_key(const std::string& word);

/* A refusal of a line before the one being read (a STRATEGY key found at
 * the end of its block to have no effect): framed at that line. */
struct EarlierLineError : std::runtime_error {
    std::size_t line;
    std::string text;
    EarlierLineError(std::size_t l, std::string t, const std::string& what)
        : std::runtime_error(what), line(l), text(std::move(t)) {}
};

/* The state of the parse of one stage, which the handlers read and set. */
class Parser {
public:
    Parser(ParsedTarget& target, const core::ConfigNode& stage);
    /* Reads the stage. */
    void run();

    ParsedTarget& t;
    /* The stage, its lines with their origin, and the text of the CONFIG
     * lines that include the file of the stage (stage.origin;
     * core::included_by_text; empty for a file of its own): the refusals of
     * a line read before name both (config_line_error), and the settings
     * that keep a line for the checks after the parse keep the file. */
    const core::ConfigNode& stage;
    const std::string included_by;
    /* The line being read: its number in its file (the last physical line
     * of a continued one, LineOrigin::last) and its text (the joined
     * line). */
    std::size_t nline = 0;
    std::string line;
    /* The line being read, whose words a FIT line of a FITMODE block reads
     * (the setting of a stage lowered to its key) where its text is as
     * written. */
    const core::LogicalLine* logical = nullptr;

    /* The open blocks, outermost first, each with the line that opens it
     * and its text. */
    struct OpenBlock {
        R::BlockId id;
        std::size_t line;
        std::string text;
    };
    std::vector<OpenBlock> open_blocks;
    /* The innermost open block (ROOT when none), and the one around it. */
    R::BlockId block() const;
    R::BlockId parent() const;
    static const R::Block& block_entry(R::BlockId id);
    static std::string block_name(R::BlockId id);

    /* The optimiser the keys of the group set (none outside the blocks of
     * the group), the starting points the keys of INIT and RESTART set,
     * and the optimiser around an INIT, INNER or RESTART block. */
    OptimizerSpec* active_opt = nullptr;
    InitStrategySpec* active_init = nullptr;
    OptimizerSpec* inner_parent = nullptr;
    /* The line of the INNER block of each optimiser: one block each. */
    std::map<const OptimizerSpec*, std::size_t> inner_lines;
    /* The block an INNER block sits in: SOLVER, STRATEGY, EXPLORE or
     * REFINE. */
    std::string inner_enclosing() const;

    /* The STRATEGY keys of one TYPE, checked when the STRATEGY block ends;
     * the TYPE line and whether the block has N_STARTS; the last
     * ENDRESTART line. */
    struct TypeKeySeen {
        std::string key;
        std::size_t line;
        std::string text;
    };
    std::vector<TypeKeySeen> type_keys;
    bool strategy_type_given = false;
    std::size_t type_line = 0;
    std::string type_text;
    bool n_starts_given = false;
    std::size_t endrestart_line = 0;
    std::string endrestart_text;
    /* The K_TOTAL line of each set of starting points. */
    std::map<const InitStrategySpec*, std::pair<std::size_t, std::string>>
        k_total_lines;
    /* The lines of the OPTIMIZER and STRATEGY blocks (0 before one); the
     * line of a SOLVER block is optimizer_line, and optimizer_block says
     * which of the two blocks the file holds (ROOT before either). */
    std::size_t optimizer_line = 0;
    std::size_t strategy_line = 0;
    R::BlockId optimizer_block = R::BlockId::ROOT;
    /* Whether the file holds a SOLVER block. */
    bool solver() const { return optimizer_block == R::BlockId::SOLVER; }
    /* The lines of a SOLVER block that choose how it runs, checked when
     * it ends (0 before one): N_STARTS, BUDGET_PER_START, TOPK and the
     * first EXPLORE block directly inside it. */
    struct SolverLine {
        std::size_t line = 0;
        std::string text;
    };
    SolverLine solver_n_starts, solver_budget, solver_topk, solver_explore;
    /* The line of each PC_EMAE, PC_ErRMSE and PC_ERSQ line. */
    std::map<std::string, std::pair<std::size_t, std::string>> metric_lines;
    /* The first line of each top-level key set once. */
    std::map<R::KeyId, std::size_t> root_lines;

    /* Where each key was set, per thing it configures (set_once), and
     * the name the line gives it: a setting of two names (Key::alias_of)
     * is one attribute. */
    struct AttrSet {
        std::size_t line;
        R::BlockId block;
        R::BlockId parent;
        std::string shown;
    };
    std::map<std::pair<const void*, std::string>, AttrSet> attr_set;
    /* Records that `attr` of `target` is set at this line, or refuses the
     * line when an earlier one set it. `entry` is the registry entry of the
     * line (a key, or GROUP.<group> for a key of a group): the refusal of a
     * line in a block of another type takes the {what} that
     * RULE.set_once_for_optimiser gives it, and a logic_error when the
     * rule gives it none. `shown` is the name the refusal gives the line
     * (`attr` but for a key of two names, Key::alias_of); an earlier line
     * of the other name is refused by RULE.one_line_for_two_names. */
    void set_once(const void* target, const std::string& attr,
                  std::string_view entry, const std::string& shown);
    /* The same for a top-level key of two names (WORKERS, OPTIM_SCALE),
     * whose own repeat rule refuses a second line of its name: the line
     * is refused when a line of the other name set `attr` of `target`,
     * and recorded otherwise. */
    void set_once_of_two_names(const void* target, const std::string& attr,
                               const std::string& shown);

    /* The line of the OBJECTIVE block (0 before one), and the first line
     * of an objective setting read outside it before it opens (0: none):
     * a file with the block holds its objective settings inside it
     * (RULE.objective_settings_in_the_block). */
    std::size_t objective_line = 0;
    struct OutsideLine {
        std::size_t line = 0;
        std::string text;
        std::string key;
    } objective_outside;
    /* Whether `key` names a key the OBJECTIVE block takes; an objective
     * setting: such a key, or one the block refuses under that name
     * (MAXTIME, the top-level name of PC_SCRIPT_TIMEOUT). */
    static bool objective_key(const std::string& key);
    static bool objective_setting(const std::string& key);
    /* The refusal of the line of the objective setting `key` outside the
     * OBJECTIVE block opened on line `block_line`. */
    static std::string outside_objective(const std::string& key,
                                         std::size_t block_line);

    /* FAILSCORE, LOSS and PC_SCRIPT_TIMEOUT (MAXTIME): the last line of
     * each, its spelling and whether a line after it has read it; inside
     * an OBJECTIVE block, the line of each, read before the other lines
     * of the block. */
    struct LineSetting {
        std::size_t line;
        std::string text;
        std::string spelling;
        bool read;
    };
    std::map<std::string, LineSetting> line_settings;
    /* The line read now uses the setting `name` when `uses`. */
    void line_reads_setting(const char* name, bool uses);
    /* Where the script limit of a PC_LAMMPS or PC_FAILPROBE line comes
     * from. */
    std::string maxtime_source(const LammpsSim& sim) const;
    /* The line of the last LOSS line (0: none). */
    std::size_t loss_line = 0;

    /* The density gate lines, for the arming check at the end of the
     * file. */
    struct GateLine {
        std::string key;
        std::size_t line;
        std::string text;
    };
    std::vector<GateLine> gate_lines;
    /* What a gate line reads between its value and its options. */
    std::vector<std::string> gate_tokens;
    std::optional<RhoGateSpec> rhogate;
    std::optional<RhoBarGateSpec> rhobargate;
    /* What a metric line reads between its values and its options. */
    struct MetricLine {
        std::vector<std::size_t> indices;
        double target = 0.0;
        double weight = 0.0;
    } metric;

    /* A key the innermost open block does not take: a top-level key is
     * named as such, with the block that is still open; another key is
     * unknown there. */
    std::runtime_error refuse_in_block(const std::string& key) const;

private:
    /* Reads the lines and blocks of `node`, and `block` with its two
     * lines; the line `l`. */
    void read_node(const core::ConfigNode& node);
    void read_block(const core::ConfigNode& block);
    void read(const core::LogicalLine& l);
    /* After the line that opens an OBJECTIVE block: the lines from
     * `first` to its END line (or `last`) whose key holds for the whole
     * block, each read now and passed over in its turn (read_ahead). */
    void read_block_settings(std::vector<core::LogicalLine>::const_iterator first,
                             std::vector<core::LogicalLine>::const_iterator last);
    std::set<const core::LogicalLine*> read_ahead;
    /* An OBJECTIVE line was read, and the settings of its block are not. */
    bool objective_opened = false;
    void read_line();
    bool block_lines(const std::string& key, std::istringstream& iss);
    void end_line(const R::Block& b, const std::string& key,
                  std::istringstream& iss);
    bool open_line(const R::Block& b, const std::string& key,
                   std::istringstream& iss);
    void close_step(R::BlockCloseStep step);
    /* At ENDSOLVER: the STRATEGY TYPE a SOLVER block runs as, from its
     * N_STARTS line and its EXPLORE block, and the refusals of the keys
     * of a TYPE it does not run. */
    void solver_type();
    void refresh_active_opt();

    /* The place of a key's line, which gives its steps. */
    enum class Place { Root, Group, Block };
    void key_line(const R::Key& k, const std::string& word,
                  std::istringstream& iss, Place place);
    void repeat_step(R::KeyRead& r, Place place, const std::string& attr);
    void group_after_value(R::KeyRead& r, std::string& attr);

    void end_of_file();
    void eof_step(R::EofStep step);
};

}  // namespace nfptarget
}  // namespace solvers
}  // namespace tadah
