// SPDX-License-Identifier: LGPL-2.1-or-later
// The registry of the FITMODE block (fit/fitmode_registry.h, from
// mlip/blueprint/fitmode.toml) and its resolver (fit/resolve.h): the
// completed tree of five fits (the plain fit of tutorial unit 1; its nested
// fit; a nested fit with several loss terms, an exploration, held
// coefficients and the evidence approximation; one that fits settings from
// several starts; a fit that starts from a potential), the context of each
// stage under the keys of a fit of a training configuration, and the values
// each key takes: those that the key of a training configuration or of a
// target file takes. Before the fix: none of these compiles (no registry,
// no resolver). A line of a key that the registry names in mixed case
// (PC_ErRMSE) holds that name, and a block finds a line by its key in any
// letter case; before that fix the line holds its key in upper case, and a
// block finds a line only by its key in the same letter case. The loss in a
// stage that no stage of training data is inside is an issue at its FORM
// line; before that fix a plain fit of the loss with an iterative algorithm
// has no issue, and one without an algorithm the issue of a stage that
// names none.
#include "catch2/catch.hpp"

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/logger.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/resolve.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <vector>

using namespace tadah::mlip::fit;
using tadah::core::BlockNames;
using tadah::core::ConfigNode;
using tadah::core::Context;
using tadah::core::CoreUserConfigParser;

namespace {
namespace fs = std::filesystem;
using Words = std::vector<std::string>;

/* A scratch directory unique to this process and case, removed with its
 * files when the object goes out of scope. */
struct Scratch {
  fs::path dir;
  Scratch() {
    dir = fs::temp_directory_path() /
          ("tadah_fitmode_" + std::to_string(::getpid()) + "_" +
           std::to_string(
               std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir / "run");
  }
  ~Scratch() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  /* Writes @p text to <dir>/<name>; returns the path. */
  std::string write(const std::string &name, const std::string &text) const {
    const fs::path p = dir / name;
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
    return p.string();
  }
};

/* A stage context stores VERBOSE, which sets the global log level: put it
 * back afterwards. */
struct LogLevelGuard {
  tadah::core::LogLevel saved = tadah::core::Logger::instance().getLogLevel();
  ~LogLevelGuard() { tadah::core::Logger::instance().setLogLevel(saved); }
};

/* The lines of the architecture of tutorial unit 1 (ta.arch: the seven
 * architecture lines of unit1/config.train). */
const char *const kTaArch = "INIT2B     true\n"
                            "TYPE2B     D2_Blip 9 9 Ta Ta\n"
                            "RCTYPE2B   Cut_Cos\n"
                            "RCUT2B     5.3\n"
                            "CGRID2B    LIN 9 2.0 4.0\n"
                            "SGRID2B    LIN 9 1.5 1.5\n"
                            "MODEL      M_BLR BF_Linear\n";

/* The lines of the architecture of tutorial unit 2 (ta2.arch: its
 * unit2/config.train without DBFILE, FORCE, STRESS, ESIGMA, FSIGMA, SSIGMA,
 * OALGO and LAMBDA); 28 coefficients. */
const char *const kTa2Arch = "INIT2B     true\n"
                             "TYPE2B     D2_Blip 17 17 Ta Ta\n"
                             "RCTYPE2B   Cut_Cos\n"
                             "RCUT2B     6.5\n"
                             "CGRID2B    LIN 17 2.0 6.0\n"
                             "SGRID2B    LIN 17 2.0 2.0\n"
                             "INITMB     true\n"
                             "TYPEMB     DM_mBlipEnv 0 1 1 11 11 Ta Ta\n"
                             "RCTYPEMB   Cut_Cos\n"
                             "RCUTMB     5.0\n"
                             "CGRIDMB    0.0\n"
                             "SGRIDMB    0.2\n"
                             "WATOM      3.0\n"
                             "CEMBFUNC   0 1 2 3 4 5 6 7 8 9 10\n"
                             "SEMBFUNC   1 1 1 1 1 1 1 1 1 1 1\n"
                             "RCUTENV    1.0\n"
                             "MODEL      M_BLR BF_Linear\n";

/* The reason the test gives for a line of a block name with values. */
BlockNames::ValueReason no_value(const std::string &name) {
  return [name](const Words &) { return name + " takes no value"; };
}

/* The entries of a stand-in for the optional module's registry, for the
 * lines of the fits above that the module reads: its loss lines, its solver
 * keys and blocks, and three iterative algorithms. */
Registry with_module() {
  Registry module;
  const auto block = [&](const std::string &name, const Words &parents) {
    BlockEntry e;
    e.name = name;
    e.parents = parents;
    module.blocks.push_back(e);
  };
  block("EXPLORE", {"SOLVER"});
  block("INIT", {"SOLVER", "EXPLORE"});
  for (const char *algo : {"LN_BOBYQA", "GN_DIRECT_L"}) {
    AlgorithmEntry a;
    a.lib = "NLOPT";
    a.name = algo;
    a.forms = {"LOSS"};
    module.algorithms.push_back(a);
  }
  AlgorithmEntry grid;
  grid.lib = "TADAH";
  grid.name = "GRID";
  grid.forms = {"LOSS"};
  module.algorithms.push_back(grid);
  const auto key = [&](const std::string &name, const Words &blocks,
                       SettingKind kind, Repeat repeat) {
    KeyEntry e;
    e.name = name;
    e.blocks = blocks;
    e.kind = kind;
    ValueForm v;
    v.type = ValueType::Tokens;
    e.values = {v};
    e.repeat = repeat;
    e.module = Module::Solvers;
    if (kind == SettingKind::Objective)
      e.forms = {"LOSS"};
    module.keys.push_back(e);
  };
  for (const char *k : {"PC_ERMSE", "PC_FRMSE", "PC_SRMSE_GPA", "PC_LAMMPS"})
    key(k, {"OBJECTIVE"}, SettingKind::Objective, Repeat::Add);
  key("PC_SCRIPT_TIMEOUT", {"OBJECTIVE"}, SettingKind::Objective, Repeat::Once);
  for (const char *k : {"MAXEVAL", "STEP", "TOPK", "N_STARTS"})
    key(k, {"SOLVER"}, SettingKind::Solver, Repeat::Once);
  key("PARAM", {"SOLVER"}, SettingKind::Solver, Repeat::Add);
  for (const char *k : {"LIB", "ALGO", "MAXEVAL"})
    key(k, {"EXPLORE"}, SettingKind::Solver, Repeat::Once);
  key("METHOD", {"INIT"}, SettingKind::Solver, Repeat::Add);
  key("SEED", {"INIT"}, SettingKind::Solver, Repeat::Once);
  Registry r = every_build_registry();
  r.add(module);
  return r;
}

/* The parse of @p file with the block names of @p reg, and the resolved
 * FITMODE block of its trees. */
struct Resolved {
  Context architecture;
  FitMode fm;
};
/* Runs in the directory of a file, whose CONFIG lines name files beside
 * it, and returns to the directory it started in. */
struct InDirectoryOf {
  fs::path saved = fs::current_path();
  explicit InDirectoryOf(const std::string &file) {
    fs::current_path(fs::path(file).parent_path());
  }
  ~InDirectoryOf() {
    std::error_code ec;
    fs::current_path(saved, ec);
  }
};
Resolved resolve_file(const std::string &file,
                      const Registry &reg = every_build_registry()) {
  InDirectoryOf here(file);
  std::vector<ConfigNode> trees;
  Resolved r;
  r.architecture =
      CoreUserConfigParser().parse(file, block_names(reg, no_value), trees);
  r.fm = resolve(trees, r.architecture, reg);
  return r;
}

std::string source_text(const SettingLine &l) {
  switch (l.source) {
  case Source::Line:
    return "line " + std::to_string(l.origin.first);
  case Source::Default:
    return "default";
  case Source::Implied:
    return "implied by line " + std::to_string(l.origin.first);
  case Source::Option:
    return "option";
  case Source::Fitted:
    return "fitted";
  }
  return "";
}

/* The completed tree as text: a line for each block and each line, two
 * blanks deeper for each block it is in, with its source in brackets. */
void render(const CompletedBlock &b, std::ostringstream &os,
            const std::string &indent) {
  os << indent << b.name << " ["
     << (b.source == Source::Line ? "line " + std::to_string(b.origin.first)
                                  : "default")
     << "]\n";
  for (const SettingLine &l : b.lines) {
    os << indent << "  " << l.key;
    for (const std::string &v : l.values)
      os << ' ' << v;
    os << " [" << source_text(l) << "]\n";
  }
  for (const CompletedBlock &c : b.blocks)
    render(c, os, indent + "  ");
}
std::string render(const FitMode &fm) {
  std::ostringstream os;
  render(fm.completed, os, "");
  return os.str();
}

/* The issues of @p fm, one a line: kind, the line, key, block and value. */
std::string issues_text(const FitMode &fm) {
  static const char *const names[] = {
      "NoFitMode",        "RepeatedBlock", "StageNotInStrategy",
      "UnknownKey",       "RepeatedKey",   "ValueCount",
      "InvalidValue",     "MissingKey",    "NoData",
      "MissingId",        "RepeatedId",    "UnknownId",
      "TrainingNotNamed", "NotRead",       "WrongForm",
      "UnknownAlgorithm", "NoAlgorithm",   "KeyOfAlgorithm",
      "Conflict",         "NotServed",     "NoValuesToHold",
      "ReservedId",       "FixNotLinear",  "FixUnderNorm",
      "FixUnderKernel",   "BasisNotKept",  "FormOfModel",
      "UnknownPath",      "NotFittable",   "PathNeeded",
      "NotTrainingData",  "NoEvaluations", "NoneBesideId",
      "NoneInLastStage",  "NoneFitsLinear", "NeedsTrainingData",
      "ValidationDataOnly", "DataNotRead", "TrainingAsValidation",
      "NoValidationData", "ScaleOfAnotherUnit", "NothingFitted",
      "NoStageInside"};
  // A name for each code: a code past the table would be read past it.
  static_assert(sizeof(names) / sizeof(names[0]) ==
                    static_cast<std::size_t>(Issue::Code::NoStageInside) + 1,
                "a name for each Issue::Code");
  std::ostringstream os;
  for (const Issue &i : fm.issues) {
    os << names[static_cast<int>(i.code)] << " line " << i.origin.first << ' '
       << i.key << ' ' << i.block << ' ' << i.value;
    if (i.other.first)
      os << " other " << i.other.first;
    os << '\n';
  }
  return os.str();
}

/* The objective and solver blocks of a stage 1 of the sum with the
 * defaults, at the depth of a stage's blocks. */
const char *const kDefaultSum = "    OBJECTIVE [default]\n"
                                "      FORM SUM [default]\n"
                                "      ENERGY true [default]\n"
                                "      FORCE false [default]\n"
                                "      STRESS false [default]\n"
                                "      ESIGMA 1 [default]\n"
                                "      FSIGMA 0.1 0 [default]\n"
                                "      SSIGMA 0.5 0 [default]\n"
                                "      ENORM ATOM [default]\n"
                                "      LAMBDA 0 [default]\n"
                                "      ALPHA 1.0 [default]\n"
                                "      BETA 1.0 [default]\n"
                                "    SOLVER [default]\n"
                                "      LIB TADAH [default]\n"
                                "      ALGO SVD [default]\n"
                                "      RANK_TOL 1e-8 [default]\n";

/* The plain fit: the architecture of unit 1 and a FITMODE block of one
 * DATA block. */
std::string plain_fit() {
  return std::string(kTaArch) +
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
         "    ENDDATA\n"
         "ENDFITMODE\n";
}

/* The nested fit of unit 1, nested.train: two DATA blocks, one FIT line
 * and a grid. */
const char *const kNestedFit =
    "CONFIG  ta.arch\n"
    "FITMODE\n"
    "    STRATEGY  NFP\n"
    "    DATA\n"
    "        ID      train\n"
    "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
    "    ENDDATA\n"
    "    DATA\n"
    "        ID      val\n"
    "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
    "    ENDDATA\n"
    "    STAGE1\n"
    "        TRAINING  train\n"
    "    ENDSTAGE1\n"
    "    STAGE2\n"
    "        VALIDATION  val\n"
    "        FIT  RCUT2B (1) 4.0 6.5\n"
    "        OBJECTIVE\n"
    "            PC_ERMSE  0 1\n"
    "        ENDOBJECTIVE\n"
    "        SOLVER\n"
    "            LIB    TADAH\n"
    "            ALGO   GRID\n"
    "            PARAM  GRID_POINTS 11\n"
    "        ENDSOLVER\n"
    "    ENDSTAGE2\n"
    "ENDFITMODE\n";

/* A nested fit with the loss terms of the tutorial units, a LAMMPS
 * property, an exploration first, coefficients held at values of which one
 * is fitted, and the evidence approximation. The PC_LAMMPS line is one line
 * here: a configuration continues no line. */
const char *const kLossTermsFit =
    "CONFIG  ta2.arch\n"
    "FITMODE\n"
    "    STRATEGY  NFP\n"
    "    WORKERS   1\n"
    "    DATA\n"
    "        ID      train\n"
    "        DBFILE  ../../data/ta_md_train.tadahdb\n"
    "    ENDDATA\n"
    "    DATA\n"
    "        ID      val\n"
    "        DBFILE  ../../data/ta_md_val.tadahdb\n"
    "    ENDDATA\n"
    "    STAGE1\n"
    "        TRAINING  train\n"
    "        FIT  LAMBDA\n"
    "        FIX  WEIGHTS (26-28) 8.4 10.2 12.0\n"
    "        OBJECTIVE\n"
    "            FORCE   true\n"
    "            STRESS  true\n"
    "            ESIGMA  2\n"
    "            FSIGMA  0.1\n"
    "            SSIGMA  0.5\n"
    "        ENDOBJECTIVE\n"
    "    ENDSTAGE1\n"
    "    STAGE2\n"
    "        VALIDATION  val\n"
    "        FIT  RCUT2B  (1) 6.0 8.0\n"
    "        FIT  RCUTMB  (1) 3.3 8.0\n"
    "        FIT  SGRIDMB (1) 0.01 1.0 LOG\n"
    "        FIT  WEIGHTS (26) 0 20\n"
    "        OBJECTIVE\n"
    "            PC_ERMSE      0 0.25\n"
    "            PC_FRMSE      0 100\n"
    "            PC_SRMSE_GPA  0 4\n"
    "            PC_SCRIPT_TIMEOUT  60\n"
    "            PC_LAMMPS  --script ecoh_a0.in --hotvar a0 3.1 3.5 3.32011 "
    "--varloss Ecoh 8.11398 100 --varloss a0 3.32011 1e4\n"
    "        ENDOBJECTIVE\n"
    "        SOLVER\n"
    "            LIB      NLOPT\n"
    "            ALGO     LN_BOBYQA\n"
    "            MAXEVAL  120\n"
    "            STEP     0.05\n"
    "            TOPK     3\n"
    "            EXPLORE\n"
    "                LIB      NLOPT\n"
    "                ALGO     GN_DIRECT_L\n"
    "                MAXEVAL  120\n"
    "            ENDEXPLORE\n"
    "        ENDSOLVER\n"
    "    ENDSTAGE2\n"
    "ENDFITMODE\n";

/* A nested fit that fits an error scale, LAMBDA and a priority, from
 * several starts, with a loss term for each validation dataset. */
const char *const kSettingsFit =
    "CONFIG  ta2.arch\n"
    "FITMODE\n"
    "    STRATEGY  NFP\n"
    "    DATA\n"
    "        ID       solid\n"
    "        DBFILE   ../../data/ta_md_train.tadahdb\n"
    "    ENDDATA\n"
    "    DATA\n"
    "        ID       ext\n"
    "        DBFILE   ../../data/ta_md_ext_train.tadahdb\n"
    "        WDBFILE  0.01\n"
    "    ENDDATA\n"
    "    DATA\n"
    "        ID       val\n"
    "        DBFILE   ../../data/ta_md_val.tadahdb\n"
    "        DBFILE   ../../data/ta_md_ext_val.tadahdb\n"
    "    ENDDATA\n"
    "    STAGE1\n"
    "        TRAINING  solid ext\n"
    "        OBJECTIVE\n"
    "            FORCE   true\n"
    "            STRESS  true\n"
    "            ESIGMA  2\n"
    "            FSIGMA  0.1\n"
    "            SSIGMA  0.5\n"
    "            LAMBDA  1e-5\n"
    "        ENDOBJECTIVE\n"
    "    ENDSTAGE1\n"
    "    STAGE2\n"
    "        VALIDATION  val\n"
    "        FIT  RCUT2B (1) 6.0 7.5\n"
    "        FIT  STAGE1.OBJECTIVE.FSIGMA (1) 0.02 0.5 LOG\n"
    "        FIT  STAGE1.OBJECTIVE.LAMBDA (1) 1e-8 1e-2 LOG\n"
    "        FIT  ext.WDBFILE (1) 0.001 1 LOG\n"
    "        OBJECTIVE\n"
    "            PC_ERMSE      (1) 0 0.25\n"
    "            PC_ERMSE      (2) 0 0.0025\n"
    "            PC_FRMSE      (1) 0 100\n"
    "            PC_FRMSE      (2) 0 1\n"
    "            PC_SRMSE_GPA  (1) 0 4\n"
    "            PC_SRMSE_GPA  (2) 0 0.04\n"
    "        ENDOBJECTIVE\n"
    "        SOLVER\n"
    "            LIB       NLOPT\n"
    "            ALGO      LN_BOBYQA\n"
    "            MAXEVAL   200\n"
    "            N_STARTS  4\n"
    "            INIT\n"
    "                METHOD  CONFIG\n"
    "                METHOD  LHS 3\n"
    "                SEED    1\n"
    "            ENDINIT\n"
    "        ENDSOLVER\n"
    "    ENDSTAGE2\n"
    "ENDFITMODE\n";

/* A potential that the nested fit wrote, as a refit includes it: the
 * architecture of unit 1 at the RCUT2B it found, its coefficients, and the
 * lines of the fit that wrote it, which reach no stage. */
std::string potential_nfp() {
  std::string arch = kTaArch;
  arch.replace(arch.find("5.3"), 3, "5.0");
  return arch + "WEIGHTS    0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9\n"
                "LSCALE     1\n"
                "DBFILE     ../../data/ta_eos_train.tadahdb\n"
                "FORCE      true\n"
                "ESIGMA     2\n"
                "LAMBDA     -1\n"
                "OALGO      3\n"
                "FIXINDEX   1 2\n"
                "FIXWEIGHT  0.1 0.2\n";
}

/* A plain fit that starts from that potential, refit.train. */
const char *const kRefit = "CONFIG  pot_nfp.tadah\n"
                           "FITMODE\n"
                           "    DATA\n"
                           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                           "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                           "    ENDDATA\n"
                           "ENDFITMODE\n";

/* The values a reader of @p ctx gets for @p key: those stored, or the
 * blueprint default; "absent" for a key with neither. */
std::string read_values(const Context &ctx, const std::string &key) {
  if (!ctx.contains(key))
    return "absent";
  std::string out;
  for (const std::string &v : ctx(key))
    out += (out.empty() ? "" : " ") + v;
  return out;
}

}  // namespace

TEST_CASE("fitmode registry: the blocks and keys that every build reads",
          "[fitmode]") {
  const Registry &reg = every_build_registry();
  for (const char *b : {"FITMODE", "DATA", "STAGE", "OBJECTIVE", "SOLVER"})
    REQUIRE(reg.block(b));
  CHECK(reg.block("FITMODE")->parents == Words{"ROOT"});
  CHECK(reg.block("STAGE2")->name == "STAGE");
  CHECK(reg.block("STAGE")->numbered);
  CHECK(reg.block("DATA")->repeat == Repeat::Add);
  CHECK(reg.block("OBJECTIVE")->parents == Words{"STAGE"});
  CHECK(reg.block("SOLVER")->parents == Words{"STAGE"});

  REQUIRE(reg.strategy("SINGLE"));
  CHECK(reg.strategy("SINGLE")->forms == Words{"SUM"});
  REQUIRE(reg.strategy("NFP"));
  CHECK(reg.strategy("NFP")->forms == Words{"SUM", "LOSS"});
  CHECK(reg.max_stages() == 2);

  // The closed-form algorithms, by the OALGO of today.
  const std::map<std::string, int> oalgo{
      {"SVD", 1}, {"QR", 2}, {"SVD_EVIDENCE", 3}, {"CHOLESKY", 4}};
  for (const auto &a : oalgo) {
    INFO(a.first);
    REQUIRE(reg.algorithm("TADAH", a.first));
    CHECK(reg.algorithm("TADAH", a.first)->oalgo == a.second);
  }
  CHECK(reg.algorithm("TADAH", "SVD")->keys == Words{"RANK_TOL"});
  CHECK(reg.algorithm("TADAH", "SVD_EVIDENCE")->implied_by == "LAMBDA");
  CHECK(reg.form("KERNEL")->algo == "CHOLESKY");
  CHECK(reg.form("KERNEL")->model == 2);
  CHECK(reg.form("LOSS")->lib.empty());

  // Each key in its place, with its default.
  const std::map<std::string, std::pair<std::string, Words>> keys{
      {"STRATEGY", {"FITMODE", {"SINGLE"}}},
      {"WORKERS", {"FITMODE", {"1"}}},
      {"VERBOSE", {"FITMODE", {"1"}}},
      {"NUMERIC", {"FITMODE", {"18"}}},
      {"OUTFILE", {"FITMODE", {"pot_{strategy}.tadah"}}},
      {"AUDIT", {"FITMODE", {"off"}}},
      {"AUDIT_SAMPLE", {"FITMODE", {"256"}}},
      {"HEALTH_LOG", {"FITMODE", {"summary"}}},
      {"PC_ISOLATION", {"FITMODE", {}}},
      {"PC_WORKER_TIMEOUT", {"FITMODE", {"0"}}},
      {"ESHIFT_ATOM", {"FITMODE", {"false"}}},
      {"ESHIFT_DBATOM", {"FITMODE", {"false"}}},
      {"OUTPUT", {"STAGE", {"1"}}},
      {"BOUTPUT", {"STAGE", {"1"}}},
      {"QFLUSH", {"STAGE", {"10"}}},
      {"DIGITS", {"STAGE", {"6"}}},
      {"DUMP", {"STAGE", {}}},
      {"BDUMP", {"STAGE", {}}},
      {"ID", {"DATA", {}}},
      {"DBFILE", {"DATA", {}}},
      {"WDBFILE", {"DATA", {"1"}}},
      {"EFILTER", {"DATA", {}}},
      {"FFILTER", {"DATA", {}}},
      {"ZERO_COM_FORCE", {"DATA", {"false"}}},
      {"FIT", {"STAGE1", {}}},
      {"FIX", {"STAGE2", {}}},
      {"TRAINING", {"STAGE", {}}},
      {"VALIDATION", {"STAGE", {}}},
      {"FORM", {"OBJECTIVE", {}}},
      {"ENERGY", {"OBJECTIVE", {"true"}}},
      {"FORCE", {"OBJECTIVE", {"false"}}},
      {"STRESS", {"OBJECTIVE", {"false"}}},
      {"ESIGMA", {"OBJECTIVE", {"1"}}},
      {"FSIGMA", {"OBJECTIVE", {"0.1", "0"}}},
      {"SSIGMA", {"OBJECTIVE", {"0.5", "0"}}},
      {"ENORM", {"OBJECTIVE", {"ATOM"}}},
      {"LAMBDA", {"OBJECTIVE", {"0"}}},
      {"ALPHA", {"OBJECTIVE", {"1.0"}}},
      {"BETA", {"OBJECTIVE", {"1.0"}}},
      {"LIB", {"SOLVER", {}}},
      {"ALGO", {"SOLVER", {}}},
      {"RANK_TOL", {"SOLVER", {"1e-8"}}}};
  for (const auto &k : keys) {
    INFO(k.first);
    const KeyEntry *e = reg.key(k.first, k.second.first);
    REQUIRE(e);
    CHECK(e->default_values == k.second.second);
  }
  CHECK(reg.key("OUTPUT", "FITMODE")->restate);
  CHECK_FALSE(reg.key("WORKERS", "STAGE1"));
  CHECK(reg.key("WORKERS", "FITMODE")->module == Module::Solvers);
  for (const char *fit : {"LAMBDA", "ESIGMA", "FSIGMA", "SSIGMA"})
    CHECK(reg.key(fit, "OBJECTIVE")->fit);
  CHECK(reg.key("RANK_TOL", "SOLVER")->fit);
  CHECK(reg.key("WDBFILE", "DATA")->fit);
  CHECK_FALSE(reg.key("ENORM", "OBJECTIVE")->fit);
  CHECK(reg.key("ALPHA", "OBJECTIVE")->forms == Words{"SUM"});
}

TEST_CASE("fitmode registry: a key a fit reads under its own name has the "
          "blueprint's default, and the architecture is keys of the blueprint",
          "[fitmode]") {
  const auto &blueprint = tadah::core::BlueprintParser::getKeysMapRef();
  const auto known = [&](const std::string &key) {
    for (const auto &entry : blueprint)
      if (tadah::core::to_upper(entry.first) == key)
        return true;
    return false;
  };
  const Registry &reg = every_build_registry();
  std::set<std::string> lowered;
  for (const KeyEntry &e : reg.keys) {
    if (e.context != Lowering::Copy)
      continue;
    INFO(e.name);
    lowered.insert(e.name);
    REQUIRE(known(e.name));
    Context ctx;
    if (e.default_values.empty()) {
      CHECK_FALSE(ctx.contains(e.name));
      continue;
    }
    // A default that holds the strategy's name (pot_single.tadah) is the
    // block's own, which no key of a training configuration has.
    if (e.default_values.front().find('{') != std::string::npos)
      continue;
    REQUIRE(ctx.contains(e.name));
    CHECK(ctx(e.name) == e.default_values);
  }
  for (const std::string &key : reg.architecture) {
    INFO(key);
    CHECK(known(key));
    CHECK_FALSE(lowered.count(key));
  }
}

// Pins: the keys of the architecture of the registry are the keys of the
// key lines of a potential with the format line
// (tadah::core::potential_keys()), which every reader of a potential and
// Context::write_potential() take: a key that the registry adds to the
// architecture is a key of a potential, in the same order. Before the
// change: core had no such list, and the readers passed over the other
// lines of a potential.
TEST_CASE("fitmode registry: the architecture is the keys of a potential",
          "[fitmode][potential_format]") {
  CHECK(every_build_registry().architecture ==
        tadah::core::potential_keys());
}

TEST_CASE("fitmode resolve: the completed tree of the plain fit", "[fitmode]") {
  Scratch s;
  const Resolved r = resolve_file(s.write("run/config.train", plain_fit()));
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  CHECK(r.fm.strategy == "SINGLE");
  CHECK(render(r.fm) ==
        std::string("FITMODE [line 8]\n"
                    "  STRATEGY SINGLE [default]\n"
                    "  VERBOSE 1 [default]\n"
                    "  NUMERIC 18 [default]\n"
                    "  OUTFILE pot_single.tadah [default]\n"
                    "  AUDIT off [default]\n"
                    "  AUDIT_SAMPLE 256 [default]\n"
                    "  ESHIFT_ATOM false [default]\n"
                    "  ESHIFT_DBATOM false [default]\n"
                    "  DATA [line 9]\n"
                    "    DBFILE ../../data/ta_eos_train.tadahdb [line 10]\n"
                    "    WDBFILE 1 [default]\n"
                    "    ZERO_COM_FORCE false [default]\n"
                    "  STAGE1 [default]\n"
                    "    FIT LINEAR [default]\n") +
            kDefaultSum);
  REQUIRE(r.fm.data.size() == 1);
  CHECK(r.fm.data[0].files == Words{"../../data/ta_eos_train.tadahdb"});
  CHECK(r.fm.data[0].training_of == std::vector<int>{1});
  REQUIRE(r.fm.stages.size() == 1);
  const StageView &stage = r.fm.stages.at(1);
  CHECK(stage.form == "SUM");
  CHECK(stage.lib == "TADAH");
  CHECK(stage.algo == "SVD");
  CHECK(stage.training == std::vector<std::size_t>{0});
}

TEST_CASE("fitmode resolve: the completed tree of the nested fit of unit 1",
          "[fitmode]") {
  Scratch s;
  s.write("run/ta.arch", kTaArch);
  const Resolved r =
      resolve_file(s.write("run/nested.train", kNestedFit), with_module());
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  CHECK(render(r.fm) ==
        std::string("FITMODE [line 2]\n"
                    "  STRATEGY NFP [line 3]\n"
                    "  WORKERS 1 [default]\n"
                    "  VERBOSE 1 [default]\n"
                    "  NUMERIC 18 [default]\n"
                    "  OUTFILE pot_nfp.tadah [default]\n"
                    "  AUDIT off [default]\n"
                    "  AUDIT_SAMPLE 256 [default]\n"
                    "  HEALTH_LOG summary [default]\n"
                    "  PC_WORKER_TIMEOUT 0 [default]\n"
                    "  ESHIFT_ATOM false [default]\n"
                    "  ESHIFT_DBATOM false [default]\n"
                    "  OUTPUT 1 [default]\n"
                    "  BOUTPUT 1 [default]\n"
                    "  QFLUSH 10 [default]\n"
                    "  DIGITS 6 [default]\n"
                    "  DATA [line 4]\n"
                    "    ID train [line 5]\n"
                    "    DBFILE ../../data/ta_eos_train.tadahdb [line 6]\n"
                    "    WDBFILE 1 [default]\n"
                    "    ZERO_COM_FORCE false [default]\n"
                    "  DATA [line 8]\n"
                    "    ID val [line 9]\n"
                    "    DBFILE ../../data/ta_eos_val.tadahdb [line 10]\n"
                    "  STAGE1 [line 12]\n"
                    "    FIT LINEAR [default]\n"
                    "    TRAINING train [line 13]\n") +
            kDefaultSum +
            "  STAGE2 [line 15]\n"
            "    FIT RCUT2B (1) 4.0 6.5 [line 17]\n"
            "    VALIDATION val [line 16]\n"
            "    OBJECTIVE [line 18]\n"
            "      FORM LOSS [default]\n"
            "      PC_ERMSE 0 1 [line 19]\n"
            "    SOLVER [line 21]\n"
            "      LIB TADAH [line 22]\n"
            "      ALGO GRID [line 23]\n"
            "      PARAM GRID_POINTS 11 [line 24]\n");
  CHECK(r.fm.data[0].training_of == std::vector<int>{1});
  CHECK(r.fm.data[1].validation_of == std::vector<int>{2});
  CHECK(r.fm.stages.at(2).validation == std::vector<std::size_t>{1});
}

TEST_CASE("fitmode resolve: the completed tree of a nested fit with loss "
          "terms, the evidence and held coefficients",
          "[fitmode]") {
  Scratch s;
  s.write("run/ta2.arch", kTa2Arch);
  const Resolved r =
      resolve_file(s.write("run/c.train", kLossTermsFit), with_module());
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  const std::string tree = render(r.fm);
  const std::string stage1 = "  STAGE1 [line 13]\n"
                             "    FIT LINEAR [default]\n"
                             "    FIT LAMBDA [line 15]\n"
                             "    FIX WEIGHTS (26-28) 8.4 10.2 12.0 [line 16]\n"
                             "    TRAINING train [line 14]\n"
                             "    OBJECTIVE [line 17]\n"
                             "      FORM SUM [default]\n"
                             "      ENERGY true [default]\n"
                             "      FORCE true [line 18]\n"
                             "      STRESS true [line 19]\n"
                             "      ESIGMA 2 [line 20]\n"
                             "      FSIGMA 0.1 0 [line 21]\n"
                             "      SSIGMA 0.5 0 [line 22]\n"
                             "      ENORM ATOM [default]\n"
                             "      ALPHA 1.0 [default]\n"
                             "      BETA 1.0 [default]\n"
                             "    SOLVER [default]\n"
                             "      LIB TADAH [implied by line 15]\n"
                             "      ALGO SVD_EVIDENCE [implied by line 15]\n"
                             "      RANK_TOL 1e-8 [default]\n";
  const std::string stage2 =
      "  STAGE2 [line 25]\n"
      "    FIT RCUT2B (1) 6.0 8.0 [line 27]\n"
      "    FIT RCUTMB (1) 3.3 8.0 [line 28]\n"
      "    FIT SGRIDMB (1) 0.01 1.0 LOG [line 29]\n"
      "    FIT WEIGHTS (26) 0 20 [line 30]\n"
      "    VALIDATION val [line 26]\n"
      "    OBJECTIVE [line 31]\n"
      "      FORM LOSS [default]\n"
      "      PC_ERMSE 0 0.25 [line 32]\n"
      "      PC_FRMSE 0 100 [line 33]\n"
      "      PC_SRMSE_GPA 0 4 [line 34]\n"
      "      PC_LAMMPS --script ecoh_a0.in --hotvar a0 3.1 3.5 3.32011 "
      "--varloss Ecoh 8.11398 100 --varloss a0 3.32011 1e4 [line 36]\n"
      "      PC_SCRIPT_TIMEOUT 60 [line 35]\n"
      "    SOLVER [line 38]\n"
      "      LIB NLOPT [line 39]\n"
      "      ALGO LN_BOBYQA [line 40]\n"
      "      MAXEVAL 120 [line 41]\n"
      "      STEP 0.05 [line 42]\n"
      "      TOPK 3 [line 43]\n"
      "      EXPLORE [line 44]\n"
      "        LIB NLOPT [line 45]\n"
      "        ALGO GN_DIRECT_L [line 46]\n"
      "        MAXEVAL 120 [line 47]\n";
  CHECK(tree.find("  WORKERS 1 [line 4]\n") != std::string::npos);
  CHECK(tree.find(stage1 + stage2) != std::string::npos);
  INFO(tree);
}

TEST_CASE("fitmode resolve: a line of a key that the registry names in "
          "mixed case holds that name in any letter case it is written in, "
          "and a block finds a line by its key in any letter case",
          "[fitmode]") {
  // The stand-in registry with a loss term named in mixed case, as the
  // module names PC_ErRMSE.
  Registry reg = with_module();
  KeyEntry term = *reg.key("PC_ERMSE", "OBJECTIVE");
  term.name = "PC_ErRMSE";
  reg.keys.push_back(term);
  Scratch s;
  s.write("run/ta.arch", kTaArch);
  const auto objective_of = [](const Resolved &r) {
    const CompletedBlock *stage = r.fm.completed.block("STAGE2");
    return stage ? stage->block("OBJECTIVE") : nullptr;
  };
  // The loss line of the nested fit of unit 1 written with that key.
  for (const char *written : {"PC_ErRMSE", "PC_ERRMSE", "pc_errmse"}) {
    INFO(written);
    std::string text = kNestedFit;
    text.replace(text.find("PC_ERMSE"), 8, written);
    const Resolved r = resolve_file(s.write("run/nested.train", text), reg);
    INFO(issues_text(r.fm));
    REQUIRE(r.fm.issues.empty());
    INFO(render(r.fm));
    CHECK(render(r.fm).find("      PC_ErRMSE 0 1 [line 19]\n") !=
          std::string::npos);
    const CompletedBlock *objective = objective_of(r);
    REQUIRE(objective != nullptr);
    const SettingLine *line = objective->line("PC_ErRMSE");
    REQUIRE(line != nullptr);
    CHECK(line->source == Source::Line);
    CHECK(objective->line("PC_ERRMSE") == line);
    CHECK(objective->line("pc_errmse") == line);
  }
  // A default line of such a key, when the registry gives one.
  reg.keys.back().default_values = {"0", "1"};
  const Resolved r = resolve_file(s.write("run/nested.train", kNestedFit), reg);
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  const CompletedBlock *objective = objective_of(r);
  REQUIRE(objective != nullptr);
  const SettingLine *line = objective->line("PC_ErRMSE");
  REQUIRE(line != nullptr);
  CHECK(line->source == Source::Default);
  CHECK(objective->line("PC_ERRMSE") == line);
  CHECK(objective->line("pc_errmse") == line);
}

TEST_CASE("fitmode resolve: the completed tree of a nested fit of "
          "settings from several starts",
          "[fitmode]") {
  Scratch s;
  s.write("run/ta2.arch", kTa2Arch);
  const Resolved r =
      resolve_file(s.write("run/d.train", kSettingsFit), with_module());
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  const std::string tree = render(r.fm);
  INFO(tree);
  CHECK(
      tree.find("  DATA [line 4]\n"
                "    ID solid [line 5]\n"
                "    DBFILE ../../data/ta_md_train.tadahdb [line 6]\n"
                "    WDBFILE 1 [default]\n"
                "    ZERO_COM_FORCE false [default]\n"
                "  DATA [line 8]\n"
                "    ID ext [line 9]\n"
                "    DBFILE ../../data/ta_md_ext_train.tadahdb [line 10]\n"
                "    WDBFILE 0.01 [line 11]\n"
                "    ZERO_COM_FORCE false [default]\n"
                "  DATA [line 13]\n"
                "    ID val [line 14]\n"
                "    DBFILE ../../data/ta_md_val.tadahdb [line 15]\n"
                "    DBFILE ../../data/ta_md_ext_val.tadahdb [line 16]\n"
                "  STAGE1 [line 18]\n"
                "    FIT LINEAR [default]\n"
                "    TRAINING solid ext [line 19]\n"
                "    OBJECTIVE [line 20]\n"
                "      FORM SUM [default]\n"
                "      ENERGY true [default]\n"
                "      FORCE true [line 21]\n"
                "      STRESS true [line 22]\n"
                "      ESIGMA 2 [line 23]\n"
                "      FSIGMA 0.1 0 [line 24]\n"
                "      SSIGMA 0.5 0 [line 25]\n"
                "      ENORM ATOM [default]\n"
                "      LAMBDA 1e-5 [line 26]\n"
                "      ALPHA 1.0 [default]\n"
                "      BETA 1.0 [default]\n"
                "    SOLVER [default]\n"
                "      LIB TADAH [default]\n"
                "      ALGO SVD [default]\n"
                "      RANK_TOL 1e-8 [default]\n"
                "  STAGE2 [line 29]\n"
                "    FIT RCUT2B (1) 6.0 7.5 [line 31]\n"
                "    FIT STAGE1.OBJECTIVE.FSIGMA (1) 0.02 0.5 LOG [line 32]\n"
                "    FIT STAGE1.OBJECTIVE.LAMBDA (1) 1e-8 1e-2 LOG [line 33]\n"
                "    FIT ext.WDBFILE (1) 0.001 1 LOG [line 34]\n"
                "    VALIDATION val [line 30]\n"
                "    OBJECTIVE [line 35]\n"
                "      FORM LOSS [default]\n"
                "      PC_ERMSE (1) 0 0.25 [line 36]\n"
                "      PC_ERMSE (2) 0 0.0025 [line 37]\n"
                "      PC_FRMSE (1) 0 100 [line 38]\n"
                "      PC_FRMSE (2) 0 1 [line 39]\n"
                "      PC_SRMSE_GPA (1) 0 4 [line 40]\n"
                "      PC_SRMSE_GPA (2) 0 0.04 [line 41]\n"
                "    SOLVER [line 43]\n"
                "      LIB NLOPT [line 44]\n"
                "      ALGO LN_BOBYQA [line 45]\n"
                "      MAXEVAL 200 [line 46]\n"
                "      N_STARTS 4 [line 47]\n"
                "      INIT [line 48]\n"
                "        METHOD CONFIG [line 49]\n"
                "        METHOD LHS 3 [line 50]\n"
                "        SEED 1 [line 51]\n") != std::string::npos);
  CHECK(r.fm.stages.at(1).training == std::vector<std::size_t>{0, 1});
  CHECK(r.fm.data[2].files.size() == 2);
}

TEST_CASE("fitmode resolve: the completed tree of a fit that starts from "
          "a potential",
          "[fitmode]") {
  Scratch s;
  s.write("run/pot_nfp.tadah", potential_nfp());
  const Resolved r = resolve_file(s.write("run/refit.train", kRefit));
  INFO(issues_text(r.fm));
  REQUIRE(r.fm.issues.empty());
  CHECK(render(r.fm) ==
        std::string("FITMODE [line 2]\n"
                    "  STRATEGY SINGLE [default]\n"
                    "  VERBOSE 1 [default]\n"
                    "  NUMERIC 18 [default]\n"
                    "  OUTFILE pot_single.tadah [default]\n"
                    "  AUDIT off [default]\n"
                    "  AUDIT_SAMPLE 256 [default]\n"
                    "  ESHIFT_ATOM false [default]\n"
                    "  ESHIFT_DBATOM false [default]\n"
                    "  DATA [line 3]\n"
                    "    DBFILE ../../data/ta_eos_train.tadahdb [line 4]\n"
                    "    DBFILE ../../data/ta_eos_val.tadahdb [line 5]\n"
                    "    WDBFILE 1 1 [default]\n"
                    "    ZERO_COM_FORCE false [default]\n"
                    "  STAGE1 [default]\n"
                    "    FIT LINEAR [default]\n") +
            kDefaultSum);
}

TEST_CASE("fitmode stage_context: the plain fit gives the "
          "context that unit1/config.train gives today",
          "[fitmode]") {
  LogLevelGuard guard;
  Scratch s;
  const Resolved r = resolve_file(s.write("run/config.train", plain_fit()));
  REQUIRE(r.fm.issues.empty());
  const Context stage = stage_context(r.fm, 1);

  // Today: tadah train -c config.train, the training configuration of
  // tutorial unit 1 (docs/source/nfp/files/tutorial/unit1/config.train).
  const std::string today_file = s.write(
      "run/unit1.train",
      "DBFILE     ../../data/ta_eos_train.tadahdb\n" + std::string(kTaArch));
  struct Input : tadah::mlip::ITaskInput {
    std::string file;
    std::string getTaskName() const override { return "TRAIN"; }
    std::unordered_map<std::string, Words> getKeyValueData() const override {
      return {{"config", {file}}};
    }
  } input;
  input.file = today_file;
  const Context today = tadah::mlip::TaskFactory()
                            .createTasksFromInput(input)
                            .front()
                            .getContext();

  std::set<std::string> keys;
  for (const auto &k : stage.storage_snapshot())
    keys.insert(k.first);
  for (const auto &k : today.storage_snapshot())
    keys.insert(k.first);
  for (const std::string &key : keys) {
    INFO(key);
    CHECK(read_values(stage, key) == read_values(today, key));
  }
  // The default output of a plain fit, with the block and without it.
  CHECK(read_values(today, "OUTFILE") == "pot_single.tadah");
  CHECK(read_values(stage, "OUTFILE") == "pot_single.tadah");
  // Written from the block, not left to the defaults of a reader.
  for (const char *key :
       {"DBFILE", "ENERGY", "ESIGMA", "LAMBDA", "OALGO", "VERBOSE"})
    CHECK(stage.has_stored(key));
  CHECK(read_values(stage, "OALGO") == "1");
}

TEST_CASE("fitmode stage_context: a stage holds no key of an included "
          "potential but those of the architecture",
          "[fitmode]") {
  LogLevelGuard guard;
  Scratch s;
  s.write("run/pot_nfp.tadah", potential_nfp());
  const Resolved r = resolve_file(s.write("run/refit.train", kRefit));
  REQUIRE(r.fm.issues.empty());
  // The parse holds the potential's lines of its fit.
  for (const char *key :
       {"LAMBDA", "OALGO", "FIXINDEX", "FIXWEIGHT", "ESIGMA", "FORCE"})
    REQUIRE(r.architecture.has_stored(key));
  const Context stage = stage_context(r.fm, 1);
  CHECK(read_values(stage, "WEIGHTS") == "0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9");
  CHECK(read_values(stage, "RCUT2B") == "5.0");
  CHECK(read_values(stage, "LSCALE") == "1");
  CHECK(read_values(stage, "MODEL") == "M_BLR BF_Linear");
  CHECK(read_values(stage, "DBFILE") ==
        "../../data/ta_eos_train.tadahdb ../../data/ta_eos_val.tadahdb");
  CHECK(read_values(stage, "LAMBDA") == "0");
  CHECK(read_values(stage, "OALGO") == "1");
  CHECK(read_values(stage, "ESIGMA") == "1");
  CHECK(read_values(stage, "FORCE") == "false");
  CHECK_FALSE(stage.has_stored("FIXINDEX"));
  CHECK_FALSE(stage.has_stored("FIXWEIGHT"));
  // Every key it stores is of the architecture or one the block gives.
  const Registry &reg = every_build_registry();
  std::set<std::string> allowed(reg.architecture.begin(),
                                reg.architecture.end());
  for (const char *key :
       {"DBFILE", "WDBFILE", "OALGO", "FIXINDEX", "FIXWEIGHT"})
    allowed.insert(key);
  for (const KeyEntry &e : reg.keys)
    if (e.context == Lowering::Copy)
      allowed.insert(e.name);
  const auto &internal = tadah::core::BlueprintParser::getInternalKeysMapRef();
  for (const auto &k : stage.storage_snapshot()) {
    INFO(k.first);
    bool is_internal = false;
    for (const auto &entry : internal)
      if (tadah::core::to_upper(entry.first) == k.first)
        is_internal = true;
    CHECK((allowed.count(k.first) || is_internal));
  }
}

TEST_CASE("fitmode stage_context: the evidence, held coefficients, the "
          "training data of several blocks and the kernel system",
          "[fitmode]") {
  LogLevelGuard guard;
  Scratch s;
  s.write("run/ta2.arch", kTa2Arch);
  SECTION("the fit with loss terms, stage 1: FIT LAMBDA and FIX WEIGHTS") {
    const Resolved r =
        resolve_file(s.write("run/c.train", kLossTermsFit), with_module());
    REQUIRE(r.fm.issues.empty());
    const Context stage = stage_context(r.fm, 1, with_module());
    CHECK(read_values(stage, "LAMBDA") == "-1");
    CHECK(read_values(stage, "OALGO") == "3");
    CHECK(read_values(stage, "FIXINDEX") == "26 27 28");
    CHECK(read_values(stage, "FIXWEIGHT") == "8.4 10.2 12.0");
    CHECK(read_values(stage, "FORCE") == "true");
    CHECK(read_values(stage, "STRESS") == "true");
    CHECK(read_values(stage, "ESIGMA") == "2");
    // The values that the line FSIGMA 0.1 gives, as a training
    // configuration gives them.
    CHECK(read_values(stage, "FSIGMA") == "0.1");
    CHECK(read_values(stage, "DBFILE") == "../../data/ta_md_train.tadahdb");
    CHECK_FALSE(stage.has_stored("WDBFILE"));
    // Stage 2 minimises the loss: no key of the sum, no training data.
    const Context outer = stage_context(r.fm, 2, with_module());
    for (const char *key : {"DBFILE", "ESIGMA", "OALGO", "LAMBDA"})
      CHECK_FALSE(outer.has_stored(key));
    CHECK(read_values(outer, "OUTFILE") == "pot_nfp.tadah");
    CHECK(read_values(outer, "HEALTH_LOG") == "summary");
  }
  SECTION("the fit of settings, stage 1: two training blocks, one with "
          "priorities") {
    const Resolved r =
        resolve_file(s.write("run/d.train", kSettingsFit), with_module());
    REQUIRE(r.fm.issues.empty());
    const Context stage = stage_context(r.fm, 1, with_module());
    CHECK(read_values(stage, "DBFILE") ==
          "../../data/ta_md_train.tadahdb ../../data/ta_md_ext_train.tadahdb");
    CHECK(read_values(stage, "WDBFILE") == "1 0.01");
    CHECK(read_values(stage, "LAMBDA") == "1e-5");
    CHECK(read_values(stage, "OALGO") == "1");
  }
  SECTION("a written RANK_TOL is the second value of OALGO") {
    const Resolved r = resolve_file(s.write(
        "run/t.train",
        std::string(kTa2Arch) +
            "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n  SOLVER\n"
            "   LIB TADAH\n   ALGO SVD\n   RANK_TOL 1e-10\n  ENDSOLVER\n "
            "ENDSTAGE1\n"
            "ENDFITMODE\n"));
    REQUIRE(r.fm.issues.empty());
    CHECK(read_values(stage_context(r.fm, 1), "OALGO") == "1 1e-10");
  }
  SECTION("ALGO QR is OALGO 2 and takes no RANK_TOL") {
    const Resolved r = resolve_file(s.write(
        "run/q.train",
        std::string(kTa2Arch) +
            "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n  SOLVER\n"
            "   LIB TADAH\n   ALGO QR\n  ENDSOLVER\n ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(r.fm.issues.empty());
    CHECK(render(r.fm).find("RANK_TOL") == std::string::npos);
    CHECK(read_values(stage_context(r.fm, 1), "OALGO") == "2");
  }
  SECTION("FORM KERNEL: CHOLESKY, the third value of MODEL and no OALGO") {
    std::string arch = kTaArch;
    arch.replace(arch.find("M_BLR BF_Linear"), 15, "M_KRR Kern_Linear 1");
    const Resolved r = resolve_file(s.write(
        "run/k.train",
        arch + "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n  OBJECTIVE\n"
               "   FORM KERNEL\n  ENDOBJECTIVE\n ENDSTAGE1\nENDFITMODE\n"));
    INFO(issues_text(r.fm));
    REQUIRE(r.fm.issues.empty());
    const std::string tree = render(r.fm);
    CHECK(tree.find("      ALGO CHOLESKY [implied by line 14]\n") !=
          std::string::npos);
    CHECK(tree.find("ALPHA") == std::string::npos);
    const Context stage = stage_context(r.fm, 1);
    CHECK(read_values(stage, "MODEL") == "M_KRR Kern_Linear 2");
    CHECK_FALSE(stage.has_stored("OALGO"));
  }
  SECTION("FIX LINEAR and FIX WEIGHTS without values hold the potential's") {
    s.write("run/pot.tadah", potential_nfp());
    const Resolved r = resolve_file(s.write(
        "run/h.train",
        "CONFIG pot.tadah\nFITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
        "  FIX WEIGHTS (2,4-5)\n ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(r.fm.issues.empty());
    const Context stage = stage_context(r.fm, 1);
    CHECK(read_values(stage, "FIXINDEX") == "2 4 5");
    CHECK(read_values(stage, "FIXWEIGHT") == "0.2 0.4 0.5");
    const Resolved all = resolve_file(s.write(
        "run/l.train",
        "CONFIG pot.tadah\nFITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
        "  FIX LINEAR\n ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(all.fm.issues.empty());
    CHECK(render(all.fm).find("FIT LINEAR") == std::string::npos);
    const Context held = stage_context(all.fm, 1);
    CHECK(read_values(held, "FIXINDEX") == "1 2 3 4 5 6 7 8 9");
    CHECK(read_values(held, "FIXWEIGHT") ==
          "0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9");
  }
  SECTION("a stage of a FitMode with issues has no context") {
    const Resolved r = resolve_file(s.write(
        "run/x.train",
        "FITMODE\n MAXEVL 3\n DATA\n  DBFILE a.db\n ENDDATA\nENDFITMODE\n"));
    REQUIRE_FALSE(r.fm.issues.empty());
    CHECK_THROWS_AS(stage_context(r.fm, 1), std::invalid_argument);
  }
}

TEST_CASE("fitmode resolve: what the grammar of FITMODE refuses is an issue "
          "at its line",
          "[fitmode]") {
  Scratch s;
  s.write("run/pot.tadah", potential_nfp());
  const std::string data = " DATA\n  DBFILE a.db\n ENDDATA\n";
  // FITMODE is line 1 of each file; the lines of a case follow it.
  const std::vector<std::pair<std::string, std::string>> cases{
      {" MAXEVL 3\n" + data, "UnknownKey line 2 MAXEVL FITMODE 0\n"},
      {" VERBOSE 1\n VERBOSE 2\n" + data,
       "RepeatedKey line 3 VERBOSE FITMODE 0 other 2\n"},
      {" WORKERS\n" + data, "ValueCount line 2 WORKERS FITMODE 0\n"},
      {" WORKERS 0\n" + data, "InvalidValue line 2 WORKERS FITMODE 0\n"},
      {" STRATEGY nested\n" + data, "InvalidValue line 2 STRATEGY FITMODE 0\n"},
      {" AUDIT WARN\n" + data, ""},
      {" ESHIFT_ATOM yes\n" + data,
       "InvalidValue line 2 ESHIFT_ATOM FITMODE 0\n"},
      {"", "NoData line 1  FITMODE 0\n"},
      {" DATA\n  ID a\n ENDDATA\n", "MissingKey line 2 DBFILE DATA 0\n"},
      {" DATA\n  DBFILE a.db b.db\n  WDBFILE 1\n ENDDATA\n",
       "ValueCount line 4 WDBFILE DATA 0\n"},
      {data + " DATA\n  DBFILE b.db\n ENDDATA\n",
       "MissingId line 2 ID DATA 0\nMissingId line 5 ID DATA 0\n"
       "TrainingNotNamed line 0 TRAINING STAGE1 0\n"},
      {" DATA\n  ID a\n  DBFILE a.db\n ENDDATA\n DATA\n  ID A\n  DBFILE b.db\n "
       "ENDDATA\n"
       " STAGE1\n  TRAINING a\n ENDSTAGE1\n",
       "RepeatedId line 7 ID DATA 0 other 3\n"},
      {" DATA\n  ID a\n  DBFILE a.db\n ENDDATA\n STAGE1\n  TRAINING a b\n "
       "ENDSTAGE1\n",
       "UnknownId line 7 TRAINING STAGE1 1\n"},
      {data + " STAGE1\n  VALIDATION x\n ENDSTAGE1\n",
       "NotRead line 6 VALIDATION STAGE1 0\n"},
      {data + " STAGE2\n ENDSTAGE2\n", "StageNotInStrategy line 5  STAGE2 0\n"},
      {data + " STAGE1\n ENDSTAGE1\n STAGE1\n ENDSTAGE1\n",
       "RepeatedBlock line 7  STAGE1 0 other 5\n"},
      {data + " STAGE1\n  OBJECTIVE\n   PC_ERMSE 0 1\n  ENDOBJECTIVE\n "
              "ENDSTAGE1\n",
       "UnknownKey line 7 PC_ERMSE OBJECTIVE 0\n"},
      {data + " STAGE1\n  SOLVER\n   LIB NLOPT\n   ALGO LN_BOBYQA\n  "
              "ENDSOLVER\n ENDSTAGE1\n",
       "UnknownAlgorithm line 8 ALGO SOLVER 0\n"},
      {data + " STAGE1\n  SOLVER\n   ALGO QR\n  ENDSOLVER\n ENDSTAGE1\n",
       "MissingKey line 7 LIB SOLVER 0\n"},
      {data + " STAGE1\n  SOLVER\n   LIB TADAH\n   ALGO QR\n   RANK_TOL 1e-9\n"
              "  ENDSOLVER\n ENDSTAGE1\n",
       "KeyOfAlgorithm line 9 RANK_TOL SOLVER 0\n"},
      {data + " STAGE1\n  FIT LAMBDA\n  SOLVER\n   LIB TADAH\n   ALGO QR\n"
              "  ENDSOLVER\n ENDSTAGE1\n",
       "Conflict line 9 ALGO SOLVER 0 other 6\n"},
      {data + " STAGE1\n  FIT LAMBDA\n  OBJECTIVE\n   FORM KERNEL\n  "
              "ENDOBJECTIVE\n"
              " ENDSTAGE1\n",
       "NotServed line 6 FIT STAGE1 0\n"},
      {data + " STAGE1\n  FIT RCUT2B (1) 4.0 6.5\n ENDSTAGE1\n",
       "NotServed line 6 FIT STAGE1 0\n"},
      {data +
           " STAGE1\n  OBJECTIVE\n   FORM KERNEL\n   ALPHA 2\n  ENDOBJECTIVE\n"
           " ENDSTAGE1\n",
       "WrongForm line 8 ALPHA OBJECTIVE 0\n"},
      // The loss has no fit of a stage inside its own to score: refused at
      // its line, and not as a stage that names no algorithm.
      {data +
           " STAGE1\n  OBJECTIVE\n   FORM LOSS\n  ENDOBJECTIVE\n ENDSTAGE1\n",
       "NoStageInside line 7 FORM OBJECTIVE 0\n"},
      {data + " STAGE1\n  FIX WEIGHTS (1-2)\n ENDSTAGE1\n",
       "NoValuesToHold line 6 FIX STAGE1 0\n"},
      {data + " STAGE1\n  FIX WEIGHTS (1-2) 0.5\n ENDSTAGE1\n",
       "ValueCount line 6 FIX STAGE1 0\n"},
      {data + " STAGE1\n  FIX WEIGHTS 1-2 0.5 0.6\n ENDSTAGE1\n",
       "InvalidValue line 6 FIX STAGE1 1\n"},
      {data + " STAGE1\n  FIX COEFFICIENTS (1) 0.5\n ENDSTAGE1\n",
       "InvalidValue line 6 FIX STAGE1 0\n"},
      {data + " STAGE1\n  FIX RCUT2B (1) 5.0\n  FIX esigma\n ENDSTAGE1\n",
       "FixNotLinear line 6 FIX STAGE1 0\nFixNotLinear line 7 FIX STAGE1 0\n"},
      {data + " STAGE1\n  FIX WEIGHTS (1) 0.5\n  OBJECTIVE\n   FORM KERNEL\n"
              "  ENDOBJECTIVE\n ENDSTAGE1\n",
       "FixUnderKernel line 6 FIX STAGE1 0\n"},
      {data + " STAGE1\n  FIT LAMBDA\n  OBJECTIVE\n   LAMBDA 5\n  "
              "ENDOBJECTIVE\n ENDSTAGE1\n",
       "Conflict line 8 LAMBDA OBJECTIVE 0 other 6\n"},
      {data + " STAGE1\n  FIT LAMBDA\n  OBJECTIVE\n   FORM KERNEL\n  "
              "ENDOBJECTIVE\n  SOLVER\n   LIB TADAH\n   ALGO CHOLESKY\n"
              "  ENDSOLVER\n ENDSTAGE1\n",
       "NotServed line 6 FIT STAGE1 0\n"},
      {data + " STAGE1\n  FIX WEIGHTS (1-2) 0.5 0.6\n  FIX WEIGHTS (3) 0.7\n"
              "  FIX WEIGHTS (3-4) 0.8 0.9\n ENDSTAGE1\n",
       "Conflict line 8 FIX STAGE1 0 other 7\n"}};
  for (const auto &c : cases) {
    const std::string text = "FITMODE\n" + c.first + "ENDFITMODE\n";
    INFO(text);
    const Resolved r = resolve_file(s.write("run/i.train", text));
    CHECK(issues_text(r.fm) == c.second);
  }
  SECTION("no FITMODE block; a second one") {
    const Resolved none = resolve_file(s.write("run/n.train", kTaArch));
    CHECK(issues_text(none.fm) == "NoFitMode line 0   0\n");
    const Resolved two = resolve_file(
        s.write("run/t.train", "FITMODE\n" + data + "ENDFITMODE\nFITMODE\n" +
                                   data + "ENDFITMODE\n"));
    CHECK(issues_text(two.fm) == "RepeatedBlock line 6  FITMODE 0 other 1\n");
  }
  SECTION("a FIX line of a potential's coefficient past its last") {
    const Resolved r = resolve_file(
        s.write("run/p.train", "CONFIG pot.tadah\nFITMODE\n" + data +
                                   " STAGE1\n  FIX WEIGHTS (10)\n"
                                   " ENDSTAGE1\nENDFITMODE\n"));
    CHECK(issues_text(r.fm) == "InvalidValue line 7 FIX STAGE1 1\n");
  }
  SECTION("a FIX or FORM line that the architecture refuses") {
    std::string krr = potential_nfp();
    krr.replace(krr.find("M_BLR BF_Linear"), 15, "M_KRR Kern_RBF");
    s.write("run/krr.tadah", krr);
    const Resolved norm = resolve_file(
        s.write("run/n.train", "NORM true\nFITMODE\n" + data +
                                   " STAGE1\n  FIX WEIGHTS (1) 0.5\n"
                                   " ENDSTAGE1\nENDFITMODE\n"));
    CHECK(issues_text(norm.fm) == "FixUnderNorm line 7 FIX STAGE1 0\n");
    // The stage of a refused FORM line is resolved under the sum, which
    // holds the line FIX WEIGHTS.
    const Resolved form = resolve_file(
        s.write("run/f.train", "MODEL M_BLR BF_Linear\nFITMODE\n" + data +
                                   " STAGE1\n  FIX WEIGHTS (1) 0.5\n"
                                   "  OBJECTIVE\n   FORM KERNEL\n"
                                   "  ENDOBJECTIVE\n ENDSTAGE1\nENDFITMODE\n"));
    CHECK(issues_text(form.fm) == "FormOfModel line 9 FORM OBJECTIVE 0\n");
    const Resolved basis = resolve_file(
        s.write("run/b.train", "CONFIG krr.tadah\nFITMODE\n" + data +
                                   " STAGE1\n  FIX LINEAR\n  FIX WEIGHTS (1)\n"
                                   "  FIX WEIGHTS (1) 0.5\n"
                                   " ENDSTAGE1\nENDFITMODE\n"));
    CHECK(issues_text(basis.fm) == "BasisNotKept line 7 FIX STAGE1 0\n"
                                   "BasisNotKept line 8 FIX STAGE1 0\n");
  }
  SECTION(
      "a solver key of the optional module beside a closed-form algorithm") {
    const Resolved r = resolve_file(
        s.write("run/m.train",
                "FITMODE\n" + data +
                    " STAGE1\n  SOLVER\n   MAXEVAL 10\n  ENDSOLVER\n"
                    " ENDSTAGE1\nENDFITMODE\n"),
        with_module());
    CHECK(issues_text(r.fm) == "KeyOfAlgorithm line 7 MAXEVAL SOLVER 0\n");
  }
  SECTION("the loss in a stage that no stage of training data is inside, "
          "with its validation data and an iterative algorithm") {
    // Before the fix: no issue for the plain fit, which tadah train refuses
    // as a configuration without datasets; stage 1 of the nested fit is
    // judged under the loss, with issues of its TRAINING line and of an
    // algorithm that it does not name.
    const std::string val = " DATA\n  ID val\n  DBFILE b.db\n ENDDATA\n";
    const std::string loss = "  VALIDATION val\n  FIT RCUT2B (1) 4.0 6.5\n"
                             "  OBJECTIVE\n   FORM LOSS\n   PC_ERMSE 0 1\n"
                             "  ENDOBJECTIVE\n  SOLVER\n   LIB NLOPT\n"
                             "   ALGO LN_BOBYQA\n  ENDSOLVER\n";
    const Resolved plain = resolve_file(
        s.write("run/p.train", "FITMODE\n" + val + " STAGE1\n" + loss +
                                   " ENDSTAGE1\nENDFITMODE\n"),
        with_module());
    CHECK(issues_text(plain.fm) == "NoStageInside line 10 FORM OBJECTIVE 0\n");
    // Stage 1 of a nested fit, whose strategy has the loss in stage 2: one
    // issue, and the stage is resolved under the sum, which reads its
    // TRAINING line; stage 2 scores its fit.
    const Resolved nested = resolve_file(
        s.write("run/n.train",
                "FITMODE\n STRATEGY NFP\n DATA\n  ID train\n  DBFILE a.db\n"
                " ENDDATA\n" + val +
                    " STAGE1\n  TRAINING train\n  OBJECTIVE\n   FORM LOSS\n"
                    "  ENDOBJECTIVE\n ENDSTAGE1\n STAGE2\n" + loss +
                    " ENDSTAGE2\nENDFITMODE\n"),
        with_module());
    CHECK(issues_text(nested.fm) ==
          "NoStageInside line 14 FORM OBJECTIVE 0\n");
    CHECK(nested.fm.stages.at(1).form == "SUM");
    CHECK(nested.fm.stages.at(2).inside == 1);
  }
}

TEST_CASE("fitmode resolve: what a plain fit meets of its DATA blocks and "
          "its objective",
          "[fitmode]") {
  LogLevelGuard guard;
  Scratch s;
  SECTION("the one DATA block without an ID is read by the stage, and no "
          "TRAINING line of the completed stage names nothing") {
    const Resolved r = resolve_file(s.write("run/config.train", plain_fit()));
    REQUIRE(r.fm.issues.empty());
    const CompletedBlock &stage = r.fm.completed.blocks.at(
        r.fm.stages.at(1).block);
    CHECK(stage.line("TRAINING") == nullptr);
    CHECK(r.fm.stages.at(1).training == std::vector<std::size_t>{0});
    CHECK(read_values(stage_context(r.fm, 1), "DBFILE") ==
          "../../data/ta_eos_train.tadahdb");
    // With an ID, the default line names it.
    const Resolved named = resolve_file(s.write(
        "run/named.train", "FITMODE\n DATA\n  ID eos\n  DBFILE a.db\n "
                           "ENDDATA\nENDFITMODE\n"));
    REQUIRE(named.fm.issues.empty());
    const SettingLine *line =
        named.fm.completed.blocks.at(named.fm.stages.at(1).block)
            .line("TRAINING");
    REQUIRE(line);
    CHECK(line->values == Words{"eos"});
    CHECK(line->source == Source::Default);
  }
  SECTION("an ID that names a stage or a DESCRIPTOR block, in any letter "
          "case") {
    const std::string block = " DATA\n  ID %\n  DBFILE a.db\n ENDDATA\n";
    const auto with_id = [&](const std::string &id) {
      std::string text = block;
      text.replace(text.find('%'), 1, id);
      return "FITMODE\n" + text + "ENDFITMODE\n";
    };
    for (const char *id : {"STAGE1", "stage2", "Stage7"}) {
      INFO(id);
      const Resolved r = resolve_file(s.write("run/i.train", with_id(id)));
      CHECK(issues_text(r.fm) == "ReservedId line 3 ID DATA 0\n");
    }
    for (const char *id : {"stage", "stages", "eos"}) {
      INFO(id);
      const Resolved r = resolve_file(s.write("run/i.train", with_id(id)));
      CHECK(issues_text(r.fm).empty());
    }
    const Resolved d = resolve_file(
        s.write("run/d.train", "DESCRIPTOR ta DM_Embed\nENDDESCRIPTOR\n" +
                                   with_id("TA")));
    CHECK(issues_text(d.fm) == "ReservedId line 5 ID DATA 0 other 1\n");
  }
  SECTION("LAMBDA -1 in OBJECTIVE is refused: FIT LAMBDA asks for the "
          "evidence approximation") {
    const Resolved r = resolve_file(s.write(
        "run/l.train", "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
                       "  OBJECTIVE\n   LAMBDA -1\n  ENDOBJECTIVE\n "
                       "ENDSTAGE1\nENDFITMODE\n"));
    CHECK(issues_text(r.fm) == "InvalidValue line 7 LAMBDA OBJECTIVE 0\n");
  }
  SECTION("the defaults of ALPHA and BETA, the start of the evidence "
          "approximation, reach a stage of FIT LAMBDA alone; a line of one "
          "every stage") {
    const Resolved plain =
        resolve_file(s.write("run/config.train", plain_fit()));
    const Context sum = stage_context(plain.fm, 1);
    CHECK_FALSE(sum.has_stored("ALPHA"));
    CHECK_FALSE(sum.has_stored("BETA"));
    const Resolved evidence = resolve_file(s.write(
        "run/e.train", "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
                       "  FIT LAMBDA\n  OBJECTIVE\n   ALPHA 2\n  "
                       "ENDOBJECTIVE\n ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(evidence.fm.issues.empty());
    const Context ea = stage_context(evidence.fm, 1);
    CHECK(read_values(ea, "ALPHA") == "2");
    CHECK(ea.has_stored("BETA"));
    CHECK(read_values(ea, "LAMBDA") == "-1");
    const Resolved written = resolve_file(s.write(
        "run/w.train", "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
                       "  OBJECTIVE\n   BETA 2\n  ENDOBJECTIVE\n "
                       "ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(written.fm.issues.empty());
    const Context beta = stage_context(written.fm, 1);
    CHECK(read_values(beta, "BETA") == "2");
    CHECK_FALSE(beta.has_stored("ALPHA"));
  }
  SECTION("a line of an error scale gives a fit the values it writes; the "
          "completed line holds the default of the second") {
    const Resolved r = resolve_file(s.write(
        "run/s.train", "FITMODE\n DATA\n  DBFILE a.db\n ENDDATA\n STAGE1\n"
                       "  OBJECTIVE\n   SSIGMA 0.4\n  ENDOBJECTIVE\n "
                       "ENDSTAGE1\nENDFITMODE\n"));
    REQUIRE(r.fm.issues.empty());
    const CompletedBlock &objective =
        *r.fm.completed.blocks.at(r.fm.stages.at(1).block).block("OBJECTIVE");
    CHECK(objective.line("SSIGMA")->values == Words{"0.4", "0"});
    const Context stage = stage_context(r.fm, 1);
    CHECK(stage(std::string("SSIGMA")) == Words{"0.4"});
    // A default line gives both values.
    CHECK(stage(std::string("FSIGMA")) == Words{"0.1", "0"});
  }
}

TEST_CASE("fitmode resolve: a key takes the values that its key of a "
          "training configuration or of a target file takes",
          "[fitmode]") {
  LogLevelGuard guard;
  Scratch s;
  const std::string data = " DATA\n  DBFILE a.db\n ENDDATA\n";
  // A run setting on line 2.
  const auto run = [&](const std::string &line) {
    return "FITMODE\n " + line + "\n" + data + "ENDFITMODE\n";
  };
  // An objective setting on line 7.
  const auto objective = [&](const std::string &line) {
    return "FITMODE\n" + data + " STAGE1\n  OBJECTIVE\n   " + line +
           "\n  ENDOBJECTIVE\n ENDSTAGE1\nENDFITMODE\n";
  };
  // RANK_TOL on line 9 under ALGO SVD, on line 8 under FIT LAMBDA.
  const auto svd = [&](const std::string &tol) {
    return "FITMODE\n" + data +
           " STAGE1\n  SOLVER\n   LIB TADAH\n   ALGO SVD\n"
           "   RANK_TOL " +
           tol + "\n  ENDSOLVER\n ENDSTAGE1\nENDFITMODE\n";
  };
  const auto evidence = [&](const std::string &tol) {
    return "FITMODE\n" + data +
           " STAGE1\n  FIT LAMBDA\n  SOLVER\n   RANK_TOL " + tol +
           "\n  ENDSOLVER\n ENDSTAGE1\nENDFITMODE\n";
  };
  struct Case {
    std::string text, issues, key, values;
  };
  const std::vector<Case> cases{
      // AUDIT_SAMPLE: an integer; 0 or below scans every structure.
      {run("AUDIT_SAMPLE 0"), "", "AUDIT_SAMPLE", "0"},
      {run("AUDIT_SAMPLE -1"), "", "AUDIT_SAMPLE", "-1"},
      {run("AUDIT_SAMPLE 2147483648"),
       "InvalidValue line 2 AUDIT_SAMPLE FITMODE 0\n", "", ""},
      {run("AUDIT_SAMPLE 1.5"), "InvalidValue line 2 AUDIT_SAMPLE FITMODE 0\n",
       "", ""},
      // RANK_TOL, the second value of OALGO: below 1, and not 0 under SVD,
      // whose RANK_TOL below 0 is the machine precision.
      {svd("-1"), "", "OALGO", "1 -1"},
      {svd("0.5"), "", "OALGO", "1 0.5"},
      {svd("0"), "InvalidValue line 9 RANK_TOL SOLVER 0\n", "", ""},
      {svd("1"), "InvalidValue line 9 RANK_TOL SOLVER 0\n", "", ""},
      {evidence("0"), "", "OALGO", "3 0"},
      {evidence("-2"), "", "OALGO", "3 -2"},
      {evidence("1"), "InvalidValue line 8 RANK_TOL SOLVER 0\n", "", ""},
      // The other keys of a training configuration.
      {run("VERBOSE 3"), "", "VERBOSE", "3"},
      {run("VERBOSE 2147483648"), "InvalidValue line 2 VERBOSE FITMODE 0\n", "",
       ""},
      {run("VERBOSE +1"), "InvalidValue line 2 VERBOSE FITMODE 0\n", "", ""},
      {run("VERBOSE 01"), "InvalidValue line 2 VERBOSE FITMODE 0\n", "", ""},
      {run("NUMERIC 0"), "", "NUMERIC", "0"},
      {run("NUMERIC 99999999999999999999"), "", "NUMERIC",
       "99999999999999999999"},
      {run("OUTFILE out.tadah"), "", "OUTFILE", "out.tadah"},
      {run("OUTFILE 123"), "InvalidValue line 2 OUTFILE FITMODE 0\n", "", ""},
      {objective("ESIGMA 1e-310"), "", "ESIGMA", "1e-310"},
      {objective("ESIGMA .5"), "InvalidValue line 7 ESIGMA OBJECTIVE 0\n", "",
       ""},
      {objective("ESIGMA 0"), "InvalidValue line 7 ESIGMA OBJECTIVE 0\n", "",
       ""},
      {objective("ALPHA 0"), "", "ALPHA", "0"},
      {objective("BETA -1"), "", "BETA", "-1"},
      {"FITMODE\n DATA\n  DBFILE 42\n ENDDATA\nENDFITMODE\n",
       "InvalidValue line 3 DBFILE DATA 0\nMissingKey line 2 DBFILE DATA 0\n",
       "", ""},
      // The keys of a target file. Directly in FITMODE of a plain fit,
      // whose stage makes no evaluations, a line of a run setting that only
      // the evaluations read is refused for that alone: its value is one
      // of the key's (WORKERS 007, PC_WORKER_TIMEOUT .5, QFLUSH 0).
      {run("WORKERS 007"), "NoEvaluations line 2 WORKERS FITMODE 0\n", "", ""},
      {run("WORKERS 2147483648"), "InvalidValue line 2 WORKERS FITMODE 0\n", "",
       ""},
      {run("OUTPUT +5"), "InvalidValue line 2 OUTPUT FITMODE 0\n", "", ""},
      {run("QFLUSH 0"), "NoEvaluations line 2 QFLUSH FITMODE 0\n", "", ""},
      {run("DIGITS 16"), "InvalidValue line 2 DIGITS FITMODE 0\n", "", ""},
      {run("PC_WORKER_TIMEOUT .5"),
       "NoEvaluations line 2 PC_WORKER_TIMEOUT FITMODE 0\n", "", ""},
      {run("PC_WORKER_TIMEOUT 1e-310"),
       "InvalidValue line 2 PC_WORKER_TIMEOUT FITMODE 0\n", "", ""}};
  for (const Case &c : cases) {
    INFO(c.text);
    const Resolved r = resolve_file(s.write("run/v.train", c.text));
    CHECK(issues_text(r.fm) == c.issues);
    if (!c.key.empty() && r.fm.issues.empty())
      CHECK(read_values(stage_context(r.fm, 1), c.key) == c.values);
  }
}

TEST_CASE("fitmode block_names: every block of the registry opens where it "
          "stands, a stage by its number",
          "[fitmode]") {
  const BlockNames names = block_names(with_module(), no_value);
  CHECK(names.opens("FITMODE", ""));
  CHECK_FALSE(names.opens("DATA", ""));
  CHECK(names.opens("DATA", "FITMODE"));
  CHECK(names.opens("STAGE1", "FITMODE"));
  CHECK(names.opens("STAGE2", "FITMODE"));
  CHECK_FALSE(names.opens("STAGE3", "FITMODE"));
  CHECK_FALSE(names.opens("STAGE", "FITMODE"));
  CHECK(names.opens("OBJECTIVE", "STAGE2"));
  CHECK(names.opens("SOLVER", "STAGE1"));
  CHECK_FALSE(names.opens("SOLVER", "FITMODE"));
  CHECK(names.opens("INIT", "EXPLORE"));
  CHECK(names.closes("ENDSTAGE2"));
  CHECK(names.takes_no_value("DATA", {"train"}) == "DATA takes no value");
}
