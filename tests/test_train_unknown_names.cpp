// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train and a name that names nothing: the Quick Start's
// configuration and training data (docs/source/quickstart), with one line
// changed. An unknown model, basis function or kernel of MODEL, descriptor
// of TYPE2B or TYPEMB and cutoff function of RCTYPE2B or RCTYPEMB is
// refused before any other check reads it, naming the key, its line, the
// name and the names the key takes; an unknown kernel of M_KRR without
// SBASIS is refused as an unknown kernel. A refusal of the configuration
// that the parse meets (RCUT2B -5) is printed once, as the program prints
// an error, without a time. Another caller of a name, tadah predict of a
// potential edited to hold an unknown kernel, names the name and the
// registered names, without a type of the program.
// Before the fix: the refusal of an unknown name gave the mangled type of
// the program ('Type "M_XYZ" of base "N5tadah4mlip12M_Tadah_BaseE" is not
// registered.') and no key, line or names; MODEL M_KRR Kern_Foo was
// refused for its missing SBASIS; RCUT2B -5 printed its refusal twice, the
// first time with the time and "Context::updateInternalKeys".
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/context.h>
#include <tadah/mlip/fit/strategy.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_QUICKSTART_DIR
#error "TADAH_QUICKSTART_DIR must name docs/source/quickstart of the source tree"
#endif

namespace {

namespace fs = std::filesystem;

/* A scratch directory, the working directory while it lives, with the
 * Quick Start's db.train; w/ holds the files of a case and the standard
 * output and error of its runs stand beside it. Restored and removed on
 * exit. */
struct Scratch {
  fs::path root, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_train_unknown_names_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "w");
    fs::current_path(root / "w");
    fs::copy_file(fs::path(TADAH_QUICKSTART_DIR) / "db.train", "db.train");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
  /* What the program prints: its standard output and error, and the line
   * main() prints of an exception that escapes. */
  std::string printed() const {
    return out + err + (what.empty() ? "" : "ERROR: " + what + "\n");
  }
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files beside it. main() maps an escaping
 * exception to status 1, and so does this. */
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

/* The number of times @p what stands in @p text. */
std::size_t count(const std::string &text, const std::string &what) {
  std::size_t n = 0;
  for (std::size_t at = text.find(what); at != std::string::npos;
       at = text.find(what, at + what.size()))
    ++n;
  return n;
}

/* A configuration of the Quick Start's data with a flat many-body
 * descriptor, DM_mBlipEnv, on a TYPEMB line with its RCTYPEMB line (lines
 * 9 and 11): the Quick Start's config.train declares its many-body term in
 * a DESCRIPTOR block, which has neither line. */
const char *const kFlatManyBody =
    "INIT2B     true\n"
    "TYPE2B     D2_Blip5 4 4 Ta Ta\n"
    "RCUT2B     5.3\n"
    "RCTYPE2B   Cut_Poly7\n"
    "SGRID2B    GEOM 4 0.15 1.5\n"
    "CGRID2B    LIN 4 1.0 5.3\n"
    "\n"
    "INITMB     true\n"
    "TYPEMB     DM_mBlipEnv 0 1 1 5 5 Ta Ta\n"
    "RCUTMB     5.0\n"
    "RCTYPEMB   Cut_Poly7\n"
    "CGRIDMB    2.88\n"
    "SGRIDMB    8.0\n"
    "CEMBFUNC   0.5 0.75 1.0 1.25 1.5\n"
    "SEMBFUNC   2.0 2.0 2.0 2.0 2.0\n"
    "RCUTENV    0.6\n"
    "WATOM      0.309\n"
    "\n"
    "MODEL      M_KRR Kern_Linear\n"
    "\n"
    "FITMODE\n"
    "    DATA\n"
    "        DBFILE     db.train\n"
    "    ENDDATA\n"
    "ENDFITMODE\n";

/* The configuration @p base, by default the Quick Start's config.train,
 * with the line of @p key replaced by the lines @p lines (each without its
 * end of line). */
std::string quickstart_with(const std::string &key,
                            const std::vector<std::string> &lines,
                            const std::string &base = "") {
  std::istringstream in(base.empty()
                            ? slurp(fs::path(TADAH_QUICKSTART_DIR) /
                                    "config.train")
                            : base);
  std::string out, line;
  bool replaced = false;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string first;
    words >> first;
    if (first == key && !replaced) {
      for (const std::string &l : lines)
        out += l + "\n";
      replaced = true;
      continue;
    }
    out += line + "\n";
  }
  REQUIRE(replaced);
  return out;
}

/* Writes @p config to config.train and runs tadah train -c config.train
 * -o pot.tadah. */
CliRun train(const std::string &config) {
  std::ofstream("config.train") << config;
  return run_tadah(
      {"tadah", "train", "-c", "config.train", "-o", "pot.tadah"});
}

const char *const kKernels =
    "Kern_LQ, Kern_Linear, Kern_Polynomial, Kern_Quadratic, Kern_RBF or "
    "Kern_Sigmoid";
const char *const kCutoffs =
    "Cut_Cos, Cut_CosS, Cut_Dummy, Cut_PT, Cut_Poly, Cut_Poly7, Cut_PolyS or "
    "Cut_Tanh";

}  // namespace

/* Pins: each line refused at its key and line, with the unknown name and
 * the names the key takes, exit 1 and no potential; the message names no
 * type of the program. A name of a D2_mJoin line is refused at the line
 * that holds it. A kernel under M_BLR is no basis function of it.
 * Before the fix: 'Type "M_XYZ" of base "N5tadah4mlip12M_Tadah_BaseE" is
 * not registered.' (and alike of BF_Foo, D2_Nope, Cut_Foo, DM_Nope,
 * Cut_Bar), without the key, its line or the names it takes; MODEL M_BLR
 * Kern_RBF: "Provided object is not of BF_Base type". */
TEST_CASE("tadah train refuses an unknown model, function, descriptor or "
          "cutoff function at its key and line with the names the key takes",
          "[TadahCLI][train][unknown_names]") {
  const struct {
    const char *name;
    std::string key;
    std::vector<std::string> lines;
    std::string refusal;
    std::string base;  // empty: the Quick Start's config.train
  } cases[] = {
      {"model", "MODEL", {"MODEL M_XYZ Kern_Linear"},
       "MODEL on line 34 of config.train: M_XYZ is no model; MODEL takes "
       "M_BLR or M_KRR."},
      {"basis function", "MODEL", {"MODEL M_BLR BF_Foo"},
       "MODEL on line 34 of config.train: BF_Foo is no basis function of "
       "M_BLR; M_BLR takes BF_Expand, BF_Linear or BF_Polynomial2."},
      {"kernel under M_BLR", "MODEL", {"MODEL M_BLR Kern_RBF"},
       "MODEL on line 34 of config.train: Kern_RBF is no basis function of "
       "M_BLR; M_BLR takes BF_Expand, BF_Linear or BF_Polynomial2."},
      {"two-body descriptor", "TYPE2B", {"TYPE2B D2_Nope 4 4 Ta Ta"},
       "TYPE2B on line 2 of config.train: D2_Nope is no two-body "
       "descriptor; TYPE2B takes D2_BP, D2_Bessel, D2_Blip, D2_Blip5, "
       "D2_Dummy, D2_EAM, D2_Knot5, D2_LJ, D2_MIE, D2_Poly4, D2_ZBL or "
       "D2_mJoin."},
      {"joined two-body descriptor", "TYPE2B",
       {"TYPE2B D2_mJoin", "TYPE2B D2_Blip 4 4 Ta Ta",
        "TYPE2B D2_Nope 4 4 Ta Ta"},
       "TYPE2B on line 4 of config.train: D2_Nope is no two-body "
       "descriptor; TYPE2B takes D2_BP, D2_Bessel, D2_Blip, D2_Blip5, "
       "D2_Dummy, D2_EAM, D2_Knot5, D2_LJ, D2_MIE, D2_Poly4, D2_ZBL or "
       "D2_mJoin."},
      {"two-body cutoff function", "RCTYPE2B", {"RCTYPE2B Cut_Foo"},
       "RCTYPE2B on line 5 of config.train: Cut_Foo is no cutoff function; "
       "RCTYPE2B takes " + std::string(kCutoffs) + "."},
      {"many-body descriptor", "TYPEMB", {"TYPEMB DM_Nope 0 1 1 5 5 Ta Ta"},
       "TYPEMB on line 9 of config.train: DM_Nope is no many-body "
       "descriptor; TYPEMB takes DM_BSOW_Blip, ", kFlatManyBody},
      {"many-body cutoff function", "RCTYPEMB", {"RCTYPEMB Cut_Bar"},
       "RCTYPEMB on line 11 of config.train: Cut_Bar is no cutoff function; "
       "RCTYPEMB takes " + std::string(kCutoffs) + ".", kFlatManyBody},
  };
  for (const auto &c : cases) {
    SECTION(c.name) {
      Scratch s("names");
      const CliRun r = train(quickstart_with(c.key, c.lines, c.base));
      const std::string printed = r.printed();
      INFO("status " << r.status << "\n" << printed);
      CHECK(r.status == 1);
      CHECK(r.what.find(c.refusal) == 0);
      CHECK(count(printed, c.refusal) == 1);
      CHECK(printed.find("N5tadah") == std::string::npos);
      CHECK(printed.find("is not registered") == std::string::npos);
      CHECK_FALSE(fs::exists("pot.tadah"));
    }
  }
}

/* Pins: MODEL M_KRR Kern_Foo without SBASIS is refused as an unknown
 * kernel, listing the kernels, not for its SBASIS; so is a nested fit's
 * dry run of it.
 * Before the fix: "M_KRR Kern_Foo 1 needs SBASIS, the number of basis
 * vectors training draws (...)". */
TEST_CASE("tadah train refuses an unknown kernel without SBASIS as an "
          "unknown kernel",
          "[TadahCLI][train][unknown_names]") {
  Scratch s("kernel");
  const std::string refusal =
      "MODEL on line 34 of config.train: Kern_Foo is no kernel of M_KRR; "
      "M_KRR takes " + std::string(kKernels) + ".";
  const std::string config = quickstart_with("MODEL", {"MODEL M_KRR Kern_Foo"});
  for (const bool dry : {false, true}) {
    std::ofstream("config.train") << config;
    std::vector<std::string> args = {"tadah", "train", "-c", "config.train",
                                     "-o", "pot.tadah"};
    if (dry)
      args.push_back("--dry-run");
    const CliRun r = run_tadah(args);
    const std::string printed = r.printed();
    INFO((dry ? "--dry-run: " : "") << "status " << r.status << "\n"
                                    << printed);
    CHECK(r.status == 1);
    CHECK(r.what == refusal);
    CHECK(printed.find("SBASIS") == std::string::npos);
    CHECK_FALSE(fs::exists("pot.tadah"));
  }
}

/* Pins: the plain fit of a context that a program builds (no lines)
 * refuses an unknown kernel without SBASIS as an unknown kernel, naming
 * the key alone.
 * Before the fix: "M_KRR Kern_Foo 1 needs SBASIS, ...". */
TEST_CASE("The plain fit of a program's context refuses an unknown kernel "
          "without SBASIS as an unknown kernel",
          "[train][unknown_names]") {
  Scratch s("program");
  tadah::core::Context c;
  c.add("INIT2B", true);
  for (const char *v : {"D2_Blip", "4", "4", "Ta", "Ta"})
    c.add<std::string>("TYPE2B", v);
  c.add("RCUT2B", 5.3);
  c.add<std::string>("RCTYPE2B", "Cut_Cos");
  for (const double v : {0.1, 0.2, 0.5, 1.0})
    c.add("SGRID2B", v);
  for (const double v : {1.0, 2.0, 3.0, 4.0})
    c.add("CGRID2B", v);
  c.add<std::string>("MODEL", "M_KRR");
  c.add<std::string>("MODEL", "Kern_Foo");
  c.add<std::string>("DBFILE", "db.train");
  tadah::mlip::fit::RunInput input;
  input.context = c;
  std::string what;
  try {
    tadah::mlip::fit::StrategyRegistry::create("SINGLE")->run(input);
  } catch (const std::exception &e) {
    what = e.what();
  }
  CHECK(what == "MODEL: Kern_Foo is no kernel of M_KRR; M_KRR takes " +
                    std::string(kKernels) + ".");
}

/* Pins: RCUT2B -5 gives one line, the line main() prints of the refusal,
 * with no "Context::" and no time.
 * Before the fix: two lines, "[<time>] ERROR: Context::updateInternalKeys
 * -> RCUT2B or RCUTMB has negative values." and "ERROR: RCUT2B or RCUTMB
 * has negative values.". */
TEST_CASE("tadah train prints a refusal of the configuration's values once, "
          "without the time",
          "[TadahCLI][train][unknown_names]") {
  Scratch s("rcut");
  const CliRun r = train(quickstart_with("RCUT2B", {"RCUT2B -5"}));
  const std::string printed = r.printed();
  INFO("status " << r.status << "\n" << printed);
  CHECK(r.status == 1);
  CHECK(r.what == "RCUT2B or RCUTMB has negative values.");
  CHECK(printed == "ERROR: RCUT2B or RCUTMB has negative values.\n");
  CHECK(printed.find("Context::") == std::string::npos);
}

/* Pins: tadah predict of the Quick Start's potential edited to hold
 * MODEL M_KRR Kern_Foo exits 1 naming Kern_Foo and the registered names,
 * without a type of the program.
 * Before the fix: 'Type "Kern_Foo" of base
 * "N5tadah4mlip16DM_Function_BaseE" is not registered.' */
TEST_CASE("tadah predict refuses an unknown kernel of a potential naming "
          "the registered names",
          "[TadahCLI][predict][unknown_names]") {
  Scratch s("predict");
  std::istringstream in(slurp(fs::path(TADAH_QUICKSTART_DIR) / "pot.tadah"));
  std::string pot, line;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string first;
    words >> first;
    pot += (first == "MODEL" ? std::string("MODEL M_KRR Kern_Foo") : line) +
           "\n";
  }
  std::ofstream("pot.tadah") << pot;
  const CliRun r =
      run_tadah({"tadah", "predict", "-p", "pot.tadah", "-d", "db.train"});
  const std::string printed = r.printed();
  INFO("status " << r.status << "\n" << printed);
  CHECK(r.status == 1);
  CHECK(r.what ==
        "Kern_Foo is not a registered name; the registered names are "
        "BF_Expand, BF_Linear, BF_Polynomial2, Kern_LQ, Kern_Linear, "
        "Kern_Polynomial, Kern_Quadratic, Kern_RBF and Kern_Sigmoid.");
  CHECK(printed.find("N5tadah") == std::string::npos);
}
