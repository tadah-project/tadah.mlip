// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfptarget_registry_gen.h>
#include <tadah/solvers/optimizer_caps.h>

#include <tadah/mlip/fit/fitmode_registry.h>

#include <tadah/core/utils.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace solvers {

namespace {

namespace R = nfptarget_registry;
namespace fit = mlip::fit;
using R::BlockId;

/* The blocks of the target file whose lines stand in the stage of an
 * iterative solver, under their names in FITMODE: the SOLVER and the
 * OBJECTIVE of a stage, blocks of every build, and inside a SOLVER the
 * blocks of its starting points, its noise, its exploration, its local
 * solver and its restarts, blocks of the module. */
struct Place {
  BlockId id;
  bool module_block;
};
constexpr Place kPlaces[] = {
    {BlockId::SOLVER, false}, {BlockId::OBJECTIVE, false},
    {BlockId::INIT, true},    {BlockId::NOISE, true},
    {BlockId::EXPLORE, true}, {BlockId::INNER, true},
    {BlockId::RESTART, true},
};

/* The keys of a target file that a stage of FITMODE does not take: the
 * workers of a run are WORKERS, directly in FITMODE, and the gradient of a
 * solver is GRADIENT. */
bool not_of_a_stage(std::string_view key) {
  return key == "THREADS" || key == "GRAD_STRATEGY";
}

/* The lines of the objective that give a loss term: a validation metric, a
 * PC_OBSERVABLE line or a PC_LAMMPS line, as the startup check of a loss
 * source counts them (a PC_FAILPROBE line gives none). */
bool gives_loss_term(std::string_view key) {
  for (std::string_view k : {"PC_EMAE", "PC_ERMSE", "PC_ErRMSE", "PC_ERSQ",
                             "PC_SRMSE_GPA", "PC_FRMSE", "PC_OBSERVABLE",
                             "PC_LAMMPS"})
    if (key == k)
      return true;
  return false;
}

/* The defaults of a stage of the loss around a fit (stage 2 of NFP): the
 * algorithm NLOPT:LN_BOBYQA, with 25 evaluations for each fitted value and
 * its first step at 0.25 of the width of each box; and the RMSE of each
 * quantity that the stage inside fits on the validation data, of the weight
 * one over the square of its error scale. Under ENORM SQRT, ESIGMA is a
 * scale of the energy over the square root of the number of atoms, not of
 * the energy per atom of PC_ERMSE. */
mlip::fit::AroundDefaults around_defaults() {
  mlip::fit::AroundDefaults d;
  d.lib = "NLOPT";
  d.algo = "LN_BOBYQA";
  d.solver = {{"MAXEVAL", "25", true}, {"STEP", "0.25", false}};
  d.terms = {{"ENERGY", "ESIGMA", "PC_ERMSE"},
             {"FORCE", "FSIGMA", "PC_FRMSE"},
             {"STRESS", "SSIGMA", "PC_SRMSE_GPA"}};
  d.word_key = "ENORM";
  d.word = "SQRT";
  d.term_key = "PC_ERMSE";
  return d;
}

/* The words of @p words from the @p from-th on, joined by blanks. */
std::string words_from(const std::vector<std::string> &words,
                       std::size_t from) {
  std::string out;
  for (std::size_t i = from; i < words.size(); ++i)
    out += (out.empty() ? "" : " ") + words[i];
  return out;
}

/* The line of @p key with the values of the retired line @p r. */
std::string with_values(const std::string &key, const fit::RetiredLine &r) {
  const std::string values = words_from(r.words, 1);
  return values.empty() ? key : key + " " + values;
}

std::string upper_of(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

/* The block that holds the retired line @p r: SOLVER, EXPLORE, ...;
 * FITMODE directly in it. */
std::string holder_of(const fit::RetiredLine &r) {
  return r.path.empty() ? std::string("FITMODE") : r.path.back();
}

/* Whether the block @p r has a line of @p key, of the first value @p first
 * when one is given. */
bool has_line(const fit::RetiredLine &r, const std::string &key,
              const std::string &first = std::string()) {
  for (const std::vector<std::string> &l : r.lines)
    if (!l.empty() && upper_of(l.front()) == key &&
        (first.empty() || (l.size() > 1 && upper_of(l[1]) == first)))
      return true;
  return false;
}

/* The words of the line PARAM REPLICAS AUTO of the block @p r, as written;
 * empty for no such line. */
std::vector<std::string> replicas_auto(const fit::RetiredLine &r) {
  for (const std::vector<std::string> &l : r.lines)
    if (l.size() == 3 && upper_of(l[0]) == "PARAM" &&
        upper_of(l[1]) == "REPLICAS" && upper_of(l[2]) == "AUTO")
      return l;
  return {};
}

/* The THREADS line @p r of an EXPLORE block: the number of candidates that
 * the exploration proposes together, under the key of its algorithm (as
 * the writer of a configuration converts it). */
std::string explore_threads(const fit::RetiredLine &r) {
  const std::string workers =
      "THREADS is retired: the number of workers of a run is the line "
      "WORKERS directly in FITMODE";
  const std::string algorithm = upper_of(r.lib) + ":" + upper_of(r.algo);
  long n = 0;
  try {
    if (r.words.size() == 2)
      n = std::stol(r.words[1]);
  } catch (const std::exception &) {
    n = 0;
  }
  const std::string value =
      r.words.size() > 1 ? words_from(r.words, 1) : std::string("<n>");
  // The key of the count, the line that gives it, and whether a line of
  // the key is in the block.
  std::string key, line;
  bool given = false;
  if (algorithm == "TADAH:ANNEAL_PT") {
    key = "PARAM REPLICAS";
    line = key + " " + (n > 0 ? std::to_string(std::max(n, 2L)) : value);
    given = has_line(r, "PARAM", "REPLICAS");
  } else if (algorithm == "TADAH:ANNEAL_PA") {
    key = "POPULATION";
    line = key + " " + (n > 0 ? std::to_string(std::max(4 * n, 16L)) : value);
    given = has_line(r, "POPULATION");
  } else if (algorithm == "DLIB:GFS") {
    key = "PARAM EVALS_AT_ONCE";
    line = key + " " + value;
    given = has_line(r, "PARAM", "EVALS_AT_ONCE");
  } else if (algorithm == "ASA:ASA") {
    return workers + ", and ASA:ASA evaluates each block of its points "
                     "(PARAM Gener_Block) on those workers; the line is "
                     "left out";
  } else {
    return workers + "; the line is left out";
  }
  // PARAM REPLICAS AUTO takes the larger of THREADS and 2: the line of
  // that number takes the place of both lines, as the writer of a
  // configuration writes it.
  const std::vector<std::string> automatic =
      algorithm == "TADAH:ANNEAL_PT" && n > 0 ? replicas_auto(r)
                                              : std::vector<std::string>();
  if (!automatic.empty())
    return workers + ", and " + key + " gives the number of candidates "
                     "that " + algorithm + " proposes together, which " +
           automatic[2] + " takes from THREADS. Replaced by: " +
           r.place(r.path, {line}) + ", in place of the line " +
           words_from(automatic, 0);
  if (given)
    return workers + ", and the " + key + " line of this block gives the "
                     "number of candidates that " + algorithm +
           " proposes together; the line is left out";
  return workers + ", and " + key + " gives the number of candidates that " +
         algorithm + " proposes together. Replaced by: " +
         r.place(r.path, {line});
}

/* The FIT line of the OPTIM line @p r: a setting of the stage inside the
 * stage of the line named by its path. */
std::string fit_line(const fit::RetiredLine &r) {
  std::vector<std::string> words(r.words.begin() + 1, r.words.end());
  if (!words.empty()) {
    const std::string what = upper_of(words.front());
    int number = 1;
    if (r.stage.size() > 5)
      number = std::max(1, std::atoi(r.stage.c_str() + 5) - 1);
    const std::string inner = "STAGE" + std::to_string(number);
    if (what == "FIXWEIGHT") {
      words.front() = "WEIGHTS";
    } else if (what == "OALGO") {
      // Its second value is the rank tolerance: each index one less.
      words.front() = inner + ".SOLVER.RANK_TOL";
      if (words.size() > 1 && words[1].size() > 2 && words[1].front() == '(' &&
          words[1].back() == ')') {
        try {
          std::string shifted;
          for (const std::size_t k : core::parse_indices_strict(
                   words[1].substr(1, words[1].size() - 2)))
            shifted += (shifted.empty() ? "" : ",") +
                       std::to_string(k > 0 ? k - 1 : k);
          words[1] = "(" + shifted + ")";
        } catch (const std::exception &) {
        }
      }
    } else if (what == "WDBFILE") {
      words.front() =
          (r.training.empty() ? std::string("ID") : r.training) + ".WDBFILE";
    } else if (const fit::KeyEntry *e =
                   fit::every_build_registry().key(what, "OBJECTIVE")) {
      words.front() = inner + ".OBJECTIVE." + e->name;
    }
  }
  std::string line = "FIT";
  for (const std::string &w : words)
    line += " " + w;
  std::string text = r.place({r.stage}, {line});
  if (!words.empty() && upper_of(r.words[1]) == "WDBFILE" &&
      r.training.empty())
    text += ", ID the ID of the DATA block of the training data";
  return text;
}

/* The names of a target file that FITMODE retires, each with what replaces
 * it there: the lines of its run settings, of its solver and of its
 * objective in their blocks, and the blocks of its optimiser and its
 * strategy by the lines of a SOLVER block. */
std::vector<fit::RetiredEntry> retired_names() {
  std::vector<fit::RetiredEntry> out;
  const auto add = [&out](std::string name, std::vector<std::string> blocks,
                          std::function<std::string(const fit::RetiredLine &)>
                              text,
                          std::vector<std::string> opens_in = {},
                          bool as_solver = false) {
    fit::RetiredEntry e;
    e.name = std::move(name);
    e.blocks = std::move(blocks);
    e.text = std::move(text);
    e.opens_in = std::move(opens_in);
    e.as_solver = as_solver;
    out.push_back(std::move(e));
  };
  add("THREADS", {}, [](const fit::RetiredLine &r) {
    if (holder_of(r) == "EXPLORE")
      return explore_threads(r);
    // Where no stage makes evaluations the line WORKERS is refused too.
    if (!r.evaluations)
      return std::string("THREADS is retired, and no stage of this run "
                         "makes evaluations for workers to run; the line is "
                         "left out");
    return "THREADS is retired: the number of workers of a run is a run "
           "setting. Replaced by: " +
           r.place({}, {with_values("WORKERS", r)});
  });
  add("MAXTIME", {"FITMODE", "STAGE", "OBJECTIVE"},
      [](const fit::RetiredLine &r) {
        return "MAXTIME outside a SOLVER block is retired: the time limit "
               "of each script is PC_SCRIPT_TIMEOUT. Replaced by: " +
               r.place({r.stage, "OBJECTIVE"},
                       {with_values("PC_SCRIPT_TIMEOUT", r)}) +
               "; MAXTIME in a SOLVER block is the time limit of its solver";
      });
  add("OPTIM", {}, [](const fit::RetiredLine &r) {
    return "OPTIM is retired: a FIT line names what a stage fits. Replaced "
           "by: " +
           fit_line(r);
  });
  add("OPTIM_SCALE", {}, [](const fit::RetiredLine &r) {
    return "OPTIM_SCALE is retired. Replaced by: " +
           r.place({r.stage, "SOLVER"}, {with_values("SCALE", r)});
  });
  add("GRAD_STRATEGY", {}, [](const fit::RetiredLine &r) {
    const std::string holder = holder_of(r);
    const std::vector<std::string> path =
        holder == "EXPLORE" || holder == "INNER"
            ? r.path
            : std::vector<std::string>{r.stage, "SOLVER"};
    return "GRAD_STRATEGY is retired. Replaced by: " +
           r.place(path, {with_values("GRADIENT", r)});
  });
  add("LOG_HP", {}, [](const fit::RetiredLine &r) {
    return "LOG_HP is retired. Replaced by: " +
           r.place({r.stage, "SOLVER"}, {with_values("LOG_ABOVE", r)});
  });
  add(
      "OPTIMIZER", {},
      [](const fit::RetiredLine &r) {
        const std::string head =
            std::string("OPTIMIZER is retired: the solver of a stage is its "
                        "SOLVER block") +
            (r.block ? ", which takes the lines of this block" : "") +
            ". Replaced by: ";
        if (r.block && !r.path.empty() && r.path.back() == r.stage)
          return head + "SOLVER on this line and ENDSOLVER on " + r.end;
        return head + r.place({r.stage}, {"SOLVER",
                                          r.block ? "the lines of this block"
                                                  : "the lines of the solver",
                                          "ENDSOLVER"});
      },
      {"FITMODE", "STAGE"}, true);
  add(
      "STRATEGY", {"SOLVER", "OPTIMIZER", "INIT", "RESTART"},
      [](const fit::RetiredLine &r) {
        // A starting point of an INIT or RESTART block.
        const std::string holder = holder_of(r);
        if (!r.block && (holder == "INIT" || holder == "RESTART"))
          return "STRATEGY in " + std::string(holder == "INIT" ? "an " : "a ") +
                 holder + " block is retired. Replaced by: " +
                 r.place(r.path, {with_values("METHOD", r)});
        // A line of the key of FITMODE, of a value, in a SOLVER block.
        if (!r.block)
          return "STRATEGY names the arrangement of the stages, written as " +
                 r.place({}, {with_values("STRATEGY", r)});
        std::string text =
            "a STRATEGY block is retired: STRATEGY names the arrangement of "
            "the stages, directly in FITMODE. Replaced by: the lines of the "
            "block but TYPE, directly in the SOLVER block that holds it";
        if (has_line(r, "TYPE", "MULTISTART"))
          text += "; there N_STARTS with an INIT block runs several starts";
        if (has_line(r, "TYPE", "PRESTAGE"))
          text += "; there an EXPLORE block runs the exploration first, and "
                  "the lines of a REFINE block take the place of those of "
                  "their keys";
        return text;
      },
      {"SOLVER", "OPTIMIZER"});
  add("TYPE", {"SOLVER", "OPTIMIZER"}, [](const fit::RetiredLine &r) {
    const std::string type =
        r.words.size() > 1 ? upper_of(r.words[1]) : std::string();
    const std::string head =
        "TYPE is retired: a SOLVER block runs several starts by N_STARTS "
        "with an INIT block, and an exploration first by an EXPLORE block";
    if (type == "MULTISTART")
      return head + ". Replaced by: the line N_STARTS with the number of "
                    "starts and an INIT block of their starting points, in "
                    "the SOLVER block";
    if (type == "PRESTAGE")
      return head + ". Replaced by: an EXPLORE block of the exploration in "
                    "the SOLVER block";
    return head + "; the line is left out";
  });
  add(
      "REFINE", {"SOLVER", "OPTIMIZER", "STRATEGY"},
      [](const fit::RetiredLine &) {
        return std::string(
            "a REFINE block is retired: after an EXPLORE block, the lines of "
            "the SOLVER block run the refinement. Replaced by: the lines of "
            "the block directly in the SOLVER block that holds it, in place "
            "of those of their keys there");
      },
      {"SOLVER", "OPTIMIZER"});
  return out;
}

/* Whether the retired line @p r gives a flag the value false: FALSE, 0, NO
 * or OFF, in any letter case. */
bool gives_false(const fit::RetiredLine &r) {
  if (r.words.size() != 2)
    return false;
  const std::string v = upper_of(r.words[1]);
  return v == "FALSE" || v == "0" || v == "NO" || v == "OFF";
}

/* The blocks under FITMODE of the block @p block in which the line that
 * replaces the retired line @p r is written: the block of that name that
 * holds @p r, or else one inside the innermost block of @p parents that
 * holds it, or else the OBJECTIVE or SOLVER block of its stage, or one
 * inside that SOLVER block. */
std::vector<std::string> home_of(const fit::RetiredLine &r,
                                 const std::string &block,
                                 const std::vector<std::string> &parents) {
  for (std::size_t k = r.path.size(); k-- > 0;) {
    std::vector<std::string> path(r.path.begin(), r.path.begin() + k + 1);
    if (r.path[k] == block)
      return path;
    if (std::find(parents.begin(), parents.end(), r.path[k]) !=
        parents.end()) {
      path.push_back(block);
      return path;
    }
  }
  if (block == "OBJECTIVE" || block == "SOLVER")
    return {r.stage, block};
  return {r.stage, "SOLVER", block};
}

/* The names that the grammar of a target file has removed (its table of
 * removed names, which today's reader of a target file refuses), each
 * refused inside FITMODE with what replaces it there: the blocks LOCAL and
 * PRESTAGE, which open where a target file opened them and close by
 * ENDLOCAL and ENDPRESTAGE, by an INNER and an EXPLORE block; the lines of
 * its optimiser by the lines of a SOLVER block and of its INIT, NOISE and
 * RESTART blocks; PC_SRMSE by PC_SRMSE_GPA in the OBJECTIVE block. */
std::vector<fit::RetiredEntry> removed_names() {
  std::vector<fit::RetiredEntry> out;
  const auto add = [&out](std::string name,
                          std::function<std::string(const fit::RetiredLine &)>
                              text,
                          std::vector<std::string> opens_in = {},
                          bool end_optional = false) {
    fit::RetiredEntry e;
    e.name = std::move(name);
    e.text = std::move(text);
    e.opens_in = std::move(opens_in);
    e.end_optional = end_optional;
    out.push_back(std::move(e));
  };
  // A name renamed or moved into a block: its line under the key @p key,
  // with its values, in the block @p block.
  const auto moved = [&add](const std::string &name, const std::string &key,
                            const std::string &block,
                            const std::vector<std::string> &parents) {
    add(name, [name, key, block, parents](const fit::RetiredLine &r) {
      return name + " is retired. Replaced by: " +
             r.place(home_of(r, block, parents), {with_values(key, r)});
    });
  };
  add(
      "LOCAL",
      [](const fit::RetiredLine &r) {
        const std::string head =
            std::string("LOCAL is retired: the local solver of an NLopt MLSL "
                        "or AUGLAG algorithm is its INNER block") +
            (r.block ? ", which takes the lines of this block" : "") +
            ". Replaced by: ";
        const std::string holder = holder_of(r);
        if (r.block && (holder == "SOLVER" || holder == "EXPLORE" ||
                        holder == "OPTIMIZER"))
          return head + "INNER on this line and ENDINNER on " + r.end;
        return head + r.place(home_of(r, "SOLVER", {}),
                              {"INNER",
                               r.block ? "the lines of this block"
                                       : "the lines of the local solver",
                               "ENDINNER"});
      },
      {"FITMODE", "STAGE", "SOLVER", "EXPLORE"});
  const std::string explore_first =
      " is retired: a SOLVER block runs an exploration first by an EXPLORE "
      "block";
  add(
      "PRESTAGE",
      [explore_first](const fit::RetiredLine &r) {
        return "PRESTAGE" + explore_first + ". Replaced by: " +
               r.place(home_of(r, "SOLVER", {}),
                       {"EXPLORE", "the lines of the exploration",
                        "ENDEXPLORE"});
      },
      {"FITMODE", "STAGE", "SOLVER"},
      // A PRESTAGE block of the old grammar closed with ENDPRESTAGE; one
      // that stands without it is refused as the retired block it is, not
      // as an END line that does not close it.
      true);
  add("STAGE_GLOBAL", [explore_first](const fit::RetiredLine &r) {
    if (gives_false(r))
      return "STAGE_GLOBAL" + explore_first + "; the line is left out";
    return "STAGE_GLOBAL" + explore_first + ". Replaced by: " +
           r.place(home_of(r, "SOLVER", {}),
                   {"EXPLORE", "the lines of the exploration", "ENDEXPLORE"});
  });
  add("MULTISTART", [](const fit::RetiredLine &r) {
    return "MULTISTART is retired: a SOLVER block runs several starts by "
           "N_STARTS with an INIT block of their starting points. Replaced "
           "by: " +
           r.place(home_of(r, "SOLVER", {}), {with_values("N_STARTS", r)});
  });
  for (const char *name : {"MULTISTART_PARALLEL", "PARALLEL"})
    add(name, [name](const fit::RetiredLine &r) {
      return std::string(name) +
             " is retired: the starts of a SOLVER block run one after "
             "another" +
             (r.evaluations ? ", and the number of workers of a run is the "
                              "line WORKERS directly in FITMODE"
                            : "") +
             "; the line is left out";
    });
  moved("MULTISTART_BUDGET_PER_START", "BUDGET_PER_START", "SOLVER", {});
  moved("RESTART_AFTER_STAGNATION", "AFTER_STAGNATION", "RESTART",
        {"SOLVER"});
  moved("RESTART_MAX", "MAX", "RESTART", {"SOLVER"});
  moved("RESTART_INIT_STRATEGY", "METHOD", "RESTART", {"SOLVER"});
  moved("INIT_STRATEGY", "METHOD", "INIT", {"SOLVER", "EXPLORE"});
  moved("INIT_K", "K_TOTAL", "INIT", {"SOLVER", "EXPLORE"});
  moved("INIT_SEED", "SEED", "INIT", {"SOLVER", "EXPLORE"});
  for (const char *name : {"INIT_INCLUDE_CONFIG", "INCLUDE_CONFIG"})
    add(name, [name](const fit::RetiredLine &r) {
      const std::string head =
          std::string(name) +
          " is retired: the values of the configuration for what a stage "
          "fits are a starting point only by the line METHOD CONFIG of an "
          "INIT block";
      if (gives_false(r))
        return head + "; the line is left out";
      return head + ". Replaced by: " +
             r.place(home_of(r, "INIT", {"SOLVER", "EXPLORE"}),
                     {"METHOD CONFIG"});
    });
  moved("NOISE_AUTO", "AUTO", "NOISE", {"SOLVER"});
  moved("NOISE_CALIBRATION", "CALIBRATION", "NOISE", {"SOLVER"});
  add("PC_SRMSE", [](const fit::RetiredLine &r) {
    return "PC_SRMSE is retired: PC_SRMSE_GPA is the root mean square of the "
           "nine entries of each residual stress tensor in GPa, about 160.2 "
           "times PC_SRMSE. Replaced by: " +
           r.place(home_of(r, "OBJECTIVE", {}), {"PC_SRMSE_GPA"}) +
           ", with a target and a --skip-above cap about 160.2 times those "
           "of PC_SRMSE, and under LOSS L2 a loss-term weight about 25 670 "
           "times smaller";
  });
  return out;
}

const R::Block &block_of(BlockId id) {
  for (const R::Block &b : R::kBlocks)
    if (b.id == id)
      return b;
  throw std::logic_error("fitmode_entries");
}

std::string text(std::string_view s) { return std::string(s); }

}  // namespace

mlip::fit::Registry fitmode_entries() {
  fit::Registry module;
  const fit::Registry &every_build = fit::every_build_registry();

  // The blocks inside a SOLVER, each in the SOLVER and EXPLORE blocks
  // where the target file opens it.
  for (const Place &p : kPlaces) {
    if (!p.module_block)
      continue;
    const R::Block &b = block_of(p.id);
    fit::BlockEntry e;
    e.name = text(b.name);
    for (BlockId parent : {BlockId::SOLVER, BlockId::EXPLORE})
      if (b.parents & R::block_bit(parent))
        e.parents.push_back(text(block_of(parent).name));
    e.repeat = fit::Repeat::Once;
    module.blocks.push_back(std::move(e));
  }

  // The keys of those blocks, whose values the parser of the stage reads
  // (Tokens: any number of words). A key that every build has in the
  // block keeps its entry (LIB, ALGO and RANK_TOL in SOLVER).
  for (const Place &p : kPlaces) {
    const R::Block &b = block_of(p.id);
    const std::string block = text(b.name);
    for (R::KeyId id : b.keys) {
      const R::Key &k = R::kKeys[static_cast<std::size_t>(id)];
      if (not_of_a_stage(k.name) || every_build.key(text(k.name), block))
        continue;
      const bool objective = p.id == BlockId::OBJECTIVE;
      fit::KeyEntry e;
      e.name = text(k.name);
      e.blocks = {block};
      e.kind = objective ? fit::SettingKind::Objective
                         : fit::SettingKind::Solver;
      fit::ValueForm v;
      v.type = fit::ValueType::Tokens;
      v.optional = true;
      e.values = {v};
      // STEP takes a line for each key whose first step it sets, beside
      // its line of a fraction alone, which the parser of the stage reads
      // once.
      e.repeat = k.repeat == R::Repeat::Add || k.name == "STEP"
                     ? fit::Repeat::Add
                     : fit::Repeat::Once;
      if (objective)
        e.forms = {"LOSS"};
      e.loss_term = objective && gives_loss_term(k.name);
      e.module = fit::Module::Solvers;
      e.context = fit::Lowering::None;
      module.keys.push_back(std::move(e));
    }
  }

  // PC_ISOLATION, with the default of this build: an MPI build runs the
  // scripts inside the process, where no worker has a deadline, so that
  // build has no default PC_WORKER_TIMEOUT either (a line of it is refused
  // under THREAD).
  if (const fit::KeyEntry *pc = every_build.key("PC_ISOLATION", "FITMODE")) {
    fit::KeyEntry e = *pc;
#ifdef TADAH_SOLVERS_MPI
    e.default_values = {"THREAD"};
#else
    e.default_values = {"PROCESS"};
#endif
    module.keys.push_back(std::move(e));
  }
#ifdef TADAH_SOLVERS_MPI
  if (const fit::KeyEntry *t = every_build.key("PC_WORKER_TIMEOUT", "FITMODE")) {
    fit::KeyEntry e = *t;
    e.default_values.clear();
    module.keys.push_back(std::move(e));
  }
#endif

  // The algorithms of the module, each a solver of the loss: those it runs
  // and those it refuses, which the parser of the stage refuses with their
  // reason.
  std::vector<std::pair<std::string, std::string>> algorithms;
  for (const OptimizerCaps *c :
       filter_optimizer_caps([](const OptimizerCaps &) { return true; }))
    algorithms.emplace_back(c->lib, c->algo);
  for (const std::string &name : refused_backend_names()) {
    const std::size_t colon = name.find(':');
    if (colon != std::string::npos)
      algorithms.emplace_back(name.substr(0, colon), name.substr(colon + 1));
  }
  std::sort(algorithms.begin(), algorithms.end());
  algorithms.erase(std::unique(algorithms.begin(), algorithms.end()),
                   algorithms.end());
  for (const auto &a : algorithms) {
    if (every_build.algorithm(a.first, a.second))
      continue;
    fit::AlgorithmEntry e;
    e.lib = a.first;
    e.name = a.second;
    e.forms = {"LOSS"};
    module.algorithms.push_back(std::move(e));
  }

  // The algorithms that use several MPI ranks, and what makes a solver run
  // on one: the parser of the stage runs a SOLVER with N_STARTS from
  // several starts and one with an EXPLORE block after an exploration
  // (Parser::solver_type), and a RESTART block restarts after a stagnation
  // that each rank counts alone (nfp_mpi_dispatch_refusal()).
  module.rank_algorithms = rank_backends();
  module.one_rank = {
      text(R::kKeys[static_cast<std::size_t>(R::KeyId::SOLVER_N_STARTS)].name),
      text(block_of(BlockId::EXPLORE).name),
      text(block_of(BlockId::RESTART).name)};
  module.around = around_defaults();
  module.retired = retired_names();

  // The names that the grammar of a target file has removed.
  for (fit::RetiredEntry &e : removed_names())
    module.retired.push_back(std::move(e));
  return module;
}

}  // namespace solvers
}  // namespace tadah
