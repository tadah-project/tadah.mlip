// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train refuses a training configuration with a part below C^3, in a
// plain fit and at the startup of a nested fit (--dry-run makes its checks),
// with one line for each part: its name and key, the line of the
// configuration that holds it, its order, and the C^3 form that replaces
// it. The configuration with that form in its place trains, and passes the
// checks of a nested fit. One case for each class of form below C^3:
// D2_Blip, the knots of degree 3, DM_mBlipEnv, F_SQRT (DM_mSQRT), the Blip
// radial functions (DM_PS_SQ), DM_Blip, DM_REAM with the Blip basis, the
// DM_Embed bases Blip, Knot5 of degree 3 and WendlandC2, the envelopes
// SinInv and Smoothstep2, the cutoffs Cut_Cos, Cut_Poly and Cut_Tanh with
// basis functions that reach past their radius, and a descriptor of a
// joined line. D2_EAM and DM_EAM, whose setfl tables are C^1 at their
// points, are refused with tadah expand as their replacement, and the
// lines of the potential that tadah expand writes train.
// The same forms from the lines of a potential (CONFIG of the earlier
// Quick Start potential: D2_Blip under Cut_Cos, DM_mBlipEnv) train, with
// their warnings; the lines of that potential written into a configuration
// are refused.
// Before the change: each configuration trains, with warnings.
#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/below_c3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_QUICKSTART_DIR
#error "TADAH_QUICKSTART_DIR must name docs/source/quickstart of the source tree"
#endif
#ifndef TADAH_DOCS_SOURCE_DIR
#error "TADAH_DOCS_SOURCE_DIR must name docs/source of the source tree"
#endif

namespace {

namespace fs = std::filesystem;

/* A scratch directory with the datasets of tutorial unit 1 in data/ and
 * the working directory of a case, run/, whose configurations name them
 * as ../data/. Restored and removed on exit. */
struct Scratch {
  fs::path root, run, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_train_below_c3_" + name + "_" +
              std::to_string(::getpid()))),
        run(root / "run"), old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(run);
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(run);
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

struct CliRun {
  int status = 0;
  std::string text;  // an escaping exception, standard output and error
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files of @p dir.root. main() maps an
 * escaping exception to status 1, and so does this. */
CliRun run_tadah(const Scratch &dir, std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  const std::string out_file = (dir.root / "run.stdout").string();
  const std::string err_file = (dir.root / "run.stderr").string();
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open(out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open(err_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fe, STDERR_FILENO);
  ::close(fo);
  ::close(fe);
  std::string what;
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      what = e.what();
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
  r.text = what + "\n" + slurp(out_file) + slurp(err_file);
  return r;
}

/* tadah train -c config.train -o pot.tadah with @p options. */
CliRun train(const Scratch &dir, const std::vector<std::string> &options) {
  std::vector<std::string> args{"tadah", "train", "-c", "config.train", "-o",
                                "pot.tadah", "-v", "0"};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(dir, args);
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

/* The plain fit: one DATA block of the training dataset of unit 1. */
const char *const kPlainFit = "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  ../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "ENDFITMODE\n";

/* A nested fit of RCUT2B on a grid of two points. */
const char *const kNestedFit =
    "FITMODE\n"
    "    STRATEGY   NFP\n"
    "    WORKERS    1\n"
    "    DATA\n"
    "        ID     train\n"
    "        DBFILE ../data/ta_eos_train.tadahdb\n"
    "    ENDDATA\n"
    "    DATA\n"
    "        ID     val\n"
    "        DBFILE ../data/ta_eos_val.tadahdb\n"
    "    ENDDATA\n"
    "    STAGE1\n"
    "        TRAINING   train\n"
    "    ENDSTAGE1\n"
    "    STAGE2\n"
    "        VALIDATION val\n"
    "        FIT        RCUT2B (1) 5.0 5.6\n"
    "        OBJECTIVE\n"
    "            PC_ERMSE   0 1\n"
    "        ENDOBJECTIVE\n"
    "        SOLVER\n"
    "            LIB    TADAH\n"
    "            ALGO   GRID\n"
    "            PARAM  GRID_POINTS 2\n"
    "        ENDSOLVER\n"
    "    ENDSTAGE2\n"
    "ENDFITMODE\n";

/* The sentence of the rule, which every refusal gives. */
const char *const kRule =
    "below C^3: a fit takes only forms whose energy has continuous first, "
    "second and third derivatives at every distance and density (C^3).";

/* A pair term of C^3 forms, lines 1 to 6: quintic blips under Cut_PT. */
const std::string kPair = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n";

const std::string kModel = "MODEL      M_BLR BF_Linear\n";

/* A DM_Embed block of the density @p density (its lines from BASIS, from
 * line 10) under the cutoff @p cutoff (its TYPE line 16) and the embedding
 * @p embedding (its lines from BASIS, from line 21), from line 7, after
 * kPair. */
std::string embed_block(const std::string &density,
                        const std::string &embedding,
                        const std::string &cutoff = "Cut_Poly7") {
  return "DESCRIPTOR ta DM_Embed\n"
         "  PAIRS Ta Ta\n"
         "  DENSITY\n" +
         density +
         "    FORM NONNEG\n"
         "    AMPLITUDES 1.0\n"
         "    CUTOFF\n"
         "      TYPE " + cutoff + "\n"
         "      RADIUS 5.3\n"
         "    ENDCUTOFF\n"
         "  ENDDENSITY\n"
         "  EMBEDDING\n" +
         embedding +
         "  ENDEMBEDDING\n"
         "ENDDESCRIPTOR\n"
         "WATOM 0.1\n";
}

const std::string kGaussianDensity = "    BASIS Gaussian\n"
                                     "    CENTRES 3.0\n"
                                     "    ETA 1.0\n";

const std::string kBlip5Embedding = "    BASIS Blip5\n"
                                    "    CENTRES LIN 5 0.0 2.0\n"
                                    "    ETA LIN 5 2.0 2.0\n"
                                    "    REFERENCE ZERO\n";

/* A configuration below C^3, the lines its refusal gives (after "  - "),
 * and the configuration with the C^3 forms those lines name. */
struct Case {
  std::string name;
  std::string offender;
  std::vector<std::string> parts;
  std::string replacement;
};

std::vector<Case> cases() {
  const std::string dm_embed = embed_block(kGaussianDensity, kBlip5Embedding);
  return {
      {"D2_Blip",
       "INIT2B     true\n"
       "TYPE2B     D2_Blip 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_PT\n"
       "RCUT2B     5.3\n"
       "CGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 1.5 1.5\n" +
           kModel,
       {"D2_Blip (TYPE2B, line 2 of config.train): C^2 at its knots; "
        "D2_Blip5 with SGRID2B x1.5 is C^4"},
       kPair + kModel},
      {"KDEG2B 3",
       "INIT2B     true\n"
       "TYPE2B     D2_Knot5 3 3 Ta Ta\n"
       "RCTYPE2B   Cut_Dummy\n"
       "RCUT2B     5.0\n"
       "CGRID2B    3.5 4.2 5.0\n"
       "KDEG2B     3 5 5\n" +
           kModel,
       {"D2_Knot5 (KDEG2B, line 6 of config.train): C^2 at its knots of "
        "degree 3; KDEG2B 5 is C^4"},
       "INIT2B     true\n"
       "TYPE2B     D2_Knot5 3 3 Ta Ta\n"
       "RCTYPE2B   Cut_Dummy\n"
       "RCUT2B     5.0\n"
       "CGRID2B    3.5 4.2 5.0\n"
       "KDEG2B     5 5 5\n" +
           kModel},
      {"DM_mBlipEnv",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_mBlipEnv 0 1 1 5 5 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    3.0\n"
           "SGRIDMB    1.0\n"
           "RCUTENV    1.0\n"
           "CEMBFUNC   0.0 0.5 1.0 1.5 2.0\n"
           "SEMBFUNC   2.0 2.0 2.0 2.0 2.0\n"
           "WATOM      0.1\n" +
           kModel,
       {"DM_mBlipEnv (TYPEMB, line 8 of config.train): C^1 at RCUTENV and "
        "C^2 at its embedding knots; DM_Embed is C^4 with a DESCRIPTOR block "
        "of a Gaussian density (CENTRES, ETA and CUTOFF RADIUS as CGRIDMB, "
        "SGRIDMB and RCUTMB, CUTOFF TYPE Cut_Poly7) and a Blip5 embedding "
        "(ETA 1 over the spacing of its CENTRES, REFERENCE ZERO)"},
       kPair + dm_embed + kModel},
      {"DM_mSQRT",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_mSQRT 0 1 1 0 1 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    3.0\n"
           "SGRIDMB    1.0\n"
           "SEMBFUNC   1.0\n"
           "WATOM      0.1\n" +
           kModel,
       {"DM_mSQRT (TYPEMB, line 8 of config.train): C^0 at a density of 0; "
        "DM_Embed is C^4 with a DESCRIPTOR block"},
       kPair + dm_embed + kModel},
      {"DM_PS_SQ",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_PS_SQ 2 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.6 3.4\n"
           "SGRIDMB    1.5 2.0\n" +
           kModel,
       {"DM_PS_SQ (TYPEMB, line 8 of config.train): C^2 at its radial "
        "knots; DM_GPS_SQ, with Gaussian radial functions, and DM_P4PS_SQ "
        "and DM_BSPS_SQ are C^3"},
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_GPS_SQ 2 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.6 3.4\n"
           "SGRIDMB    1.5 2.0\n" +
           kModel},
      {"DM_Blip",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_Blip 0 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.5 3.5\n"
           "SGRIDMB    1.0 1.0\n" +
           kModel,
       {"DM_Blip (TYPEMB, line 8 of config.train): C^2 at its knots; DM_EAD, "
        "with Gaussian densities, is C^inf"},
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_EAD 0 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.5 3.5\n"
           "SGRIDMB    1.0 1.0\n" +
           kModel},
      {"DM_REAM Blip",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_REAM 0 1 1 1 2 2 0 0 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.0\n"
           "SGRIDMB    0.6664\n"
           "AMPGRIDMB  1\n"
           "RHOFORM    SIGNED\n"
           "CEMBFUNC   0 1\n"
           "SEMBFUNC   1 1\n"
           "WATOM      0.1\n" +
           kModel,
       {"DM_REAM (TYPEMB, line 8 of config.train): C^2 at its density and "
        "embedding knots; the Blip5 basis (code 3) with SGRIDMB and SEMBFUNC "
        "x1.5 is C^4"},
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_REAM 3 1 1 1 2 2 0 0 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.0\n"
           "SGRIDMB    0.9996\n"
           "AMPGRIDMB  1\n"
           "RHOFORM    SIGNED\n"
           "CEMBFUNC   0 1\n"
           "SEMBFUNC   1.5 1.5\n"
           "WATOM      0.1\n" +
           kModel},
      {"DM_Embed density Blip",
       kPair +
           embed_block("    BASIS Blip\n"
                       "    CENTRES 3.0\n"
                       "    ETA 1.0\n",
                       kBlip5Embedding) +
           kModel,
       {"DM_Embed ta DENSITY BASIS Blip (line 10 of config.train): C^2 at its "
        "knots; BASIS Blip5 is C^4"},
       kPair +
           embed_block("    BASIS Blip5\n"
                       "    CENTRES 3.0\n"
                       "    ETA 1.0\n",
                       kBlip5Embedding) +
           kModel},
      {"DM_Embed density under Cut_Poly",
       kPair +
           embed_block("    BASIS Blip5\n"
                       "    CENTRES 3.0\n"
                       "    ETA 1.0\n",
                       kBlip5Embedding, "Cut_Poly") +
           kModel,
       {"DM_Embed ta DENSITY CUTOFF TYPE Cut_Poly (line 16 of config.train): "
        "C^2 at RADIUS, which 1 density function reaches past; functions "
        "that end inside RADIUS, or the cutoff Cut_Poly7 or Cut_PT, give "
        "C^3"},
       kPair +
           embed_block("    BASIS Blip5\n"
                       "    CENTRES 3.0\n"
                       "    ETA 1.0\n",
                       kBlip5Embedding) +
           kModel},
      {"DM_Embed Knot5 of degree 3",
       kPair +
           embed_block(kGaussianDensity, "    BASIS Knot5\n"
                                         "    CENTRES 0.0 1.0 2.0\n"
                                         "    DEGREES 3 5 5\n") +
           kModel,
       {"DM_Embed ta EMBEDDING BASIS Knot5 (line 23 of config.train): C^2 at "
        "its knots; DEGREES 5 is C^4"},
       kPair +
           embed_block(kGaussianDensity, "    BASIS Knot5\n"
                                         "    CENTRES 0.0 1.0 2.0\n"
                                         "    DEGREES 5 5 5\n") +
           kModel},
      {"DM_Embed WendlandC2",
       kPair +
           embed_block(kGaussianDensity, "    BASIS WendlandC2\n"
                                         "    CENTRES LIN 5 0.0 2.0\n"
                                         "    ETA LIN 5 2.0 2.0\n") +
           kModel,
       {"DM_Embed ta EMBEDDING BASIS WendlandC2 (line 21 of config.train): "
        "C^2 at its knots; BASIS WendlandC4 is C^4"},
       kPair +
           embed_block(kGaussianDensity, "    BASIS WendlandC4\n"
                                         "    CENTRES LIN 5 0.0 2.0\n"
                                         "    ETA LIN 5 2.0 2.0\n") +
           kModel},
      {"DM_Embed envelope SinInv",
       kPair +
           embed_block(kGaussianDensity, kBlip5Embedding +
                                             "    ENVELOPE\n"
                                             "      TYPE SinInv\n"
                                             "      CUTOFF 2.0\n"
                                             "    ENDENVELOPE\n") +
           kModel,
       {"DM_Embed ta ENVELOPE TYPE SinInv (line 26 of config.train): C^1 at "
        "its CUTOFF; TYPE Smoothstep4 is C^4 there, and TYPE OFF C^inf"},
       kPair +
           embed_block(kGaussianDensity, kBlip5Embedding +
                                             "    ENVELOPE\n"
                                             "      TYPE Smoothstep4\n"
                                             "      CUTOFF 2.0\n"
                                             "    ENDENVELOPE\n") +
           kModel},
      {"DM_Embed envelope Smoothstep2",
       kPair +
           embed_block(kGaussianDensity, kBlip5Embedding +
                                             "    ENVELOPE\n"
                                             "      TYPE Smoothstep2\n"
                                             "      CUTOFF 2.0\n"
                                             "    ENDENVELOPE\n") +
           kModel,
       {"DM_Embed ta ENVELOPE TYPE Smoothstep2 (line 26 of config.train): C^2 "
        "at its CUTOFF; TYPE Smoothstep4 is C^4 there, and TYPE OFF C^inf"},
       kPair + dm_embed + kModel},
      {"Cut_Cos under Gaussians",
       "INIT2B     true\n"
       "TYPE2B     D2_BP 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_Cos\n"
       "RCUT2B     5.3\n"
       "CGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 1.0 1.0\n" +
           kModel,
       {"RCTYPE2B Cut_Cos (line 3 of config.train): C^1 at RCUT2B, where the "
        "Gaussian pair basis functions do not vanish; the cutoff Cut_Poly7 "
        "or Cut_PT gives C^3"},
       "INIT2B     true\n"
       "TYPE2B     D2_BP 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_Poly7\n"
       "RCUT2B     5.3\n"
       "CGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 1.0 1.0\n" +
           kModel},
      {"Cut_Poly under bumps past RCUT2B",
       "INIT2B     true\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_Poly\n"
       "RCUT2B     5.3\n"
       "CGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25\n" +
           kModel,
       {"RCTYPE2B Cut_Poly (line 3 of config.train): C^2 at RCUT2B, which 1 "
        "pair basis function reaches past; functions that end inside RCUT2B, "
        "or the cutoff Cut_Poly7 or Cut_PT, give C^3"},
       "INIT2B     true\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_Poly7\n"
       "RCUT2B     5.3\n"
       "CGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25\n" +
           kModel},
      {"Cut_Tanh under a Gaussian density",
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_EAD 0 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_Tanh\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.5 3.5\n"
           "SGRIDMB    1.0 1.0\n" +
           kModel,
       {"RCTYPEMB Cut_Tanh (line 9 of config.train): C^2 at RCUTMB, where "
        "the Gaussian density does not vanish; the cutoff Cut_Poly7 or "
        "Cut_PT gives C^3"},
       kPair +
           "INITMB     true\n"
           "TYPEMB     DM_EAD 0 2 2 Ta Ta\n"
           "RCTYPEMB   Cut_PT\n"
           "RCUTMB     5.3\n"
           "CGRIDMB    2.5 3.5\n"
           "SGRIDMB    1.0 1.0\n" +
           kModel},
      {"a descriptor of a joined line",
       "INIT2B     true\n"
       "TYPE2B     D2_mJoin\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "TYPE2B     D2_BP 4 4 Ta Ta\n"
       "RCTYPE2B   Cut_PT\n"
       "RCTYPE2B   Cut_Cos\n"
       "RCUT2B     5.3 5.3\n"
       "CGRID2B    LIN 9 2.0 4.0 LIN 4 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25 LIN 4 1.0 1.0\n" +
           kModel,
       {"RCTYPE2B Cut_Cos (line 6 of config.train): C^1 at RCUT2B, where the "
        "Gaussian pair basis functions do not vanish; the cutoff Cut_Poly7 "
        "or Cut_PT gives C^3"},
       "INIT2B     true\n"
       "TYPE2B     D2_mJoin\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "TYPE2B     D2_BP 4 4 Ta Ta\n"
       "RCTYPE2B   Cut_PT\n"
       "RCTYPE2B   Cut_Poly7\n"
       "RCUT2B     5.3 5.3\n"
       "CGRID2B    LIN 9 2.0 4.0 LIN 4 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25 LIN 4 1.0 1.0\n" +
           kModel},
      {"a blip of a joined line",
       "INIT2B     true\n"
       "TYPE2B     D2_mJoin\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "TYPE2B     D2_Blip 4 4 Ta Ta\n"
       "RCTYPE2B   Cut_PT Cut_PT\n"
       "RCUT2B     5.3 5.3\n"
       "CGRID2B    LIN 9 2.0 4.0 LIN 4 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25 LIN 4 1.5 1.5\n" +
           kModel,
       {"D2_Blip (TYPE2B, line 4 of config.train): C^2 at its knots; "
        "D2_Blip5 with SGRID2B x1.5 is C^4"},
       "INIT2B     true\n"
       "TYPE2B     D2_mJoin\n"
       "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "TYPE2B     D2_Blip5 4 4 Ta Ta\n"
       "RCTYPE2B   Cut_PT Cut_PT\n"
       "RCUT2B     5.3 5.3\n"
       "CGRID2B    LIN 9 2.0 4.0 LIN 4 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25 LIN 4 2.25 2.25\n" +
           kModel},
  };
}

/* Whether @p text holds the refusal with each of @p parts. */
void require_refusal(const CliRun &r, const std::vector<std::string> &parts) {
  INFO(r.text);
  CHECK(r.status == 1);
  CHECK(r.text.find(kRule) != std::string::npos);
  for (const std::string &p : parts)
    CHECK(r.text.find("\n  - " + p) != std::string::npos);
}

}  // namespace

TEST_CASE("tadah train refuses a configuration below C^3 in a plain fit, "
          "naming each part, its line and its C^3 replacement, and the "
          "replacement trains",
          "[TadahCLI][fitmode][below_c3]") {
  for (const Case &c : cases()) {
    SECTION(c.name) {
      Scratch dir("plain");
      write("config.train", c.offender + kPlainFit);
      require_refusal(train(dir, {}), c.parts);
      CHECK_FALSE(fs::exists("pot.tadah"));

      write("config.train", c.replacement + kPlainFit);
      const CliRun r = train(dir, {});
      INFO(r.text);
      CHECK(r.status == 0);
      CHECK(fs::exists("pot.tadah"));
    }
  }
}

#ifdef TADAH_ENABLE_SOLVERS
TEST_CASE("tadah train refuses a configuration below C^3 at the startup of "
          "a nested fit, and the replacement passes its checks",
          "[TadahCLI][fitmode][nfp][below_c3]") {
  for (const Case &c : cases()) {
    SECTION(c.name) {
      Scratch dir("nested");
      write("config.train", c.offender + kNestedFit);
      require_refusal(train(dir, {"--dry-run"}), c.parts);

      write("config.train", c.replacement + kNestedFit);
      const CliRun r = train(dir, {"--dry-run"});
      INFO(r.text);
      CHECK(r.status == 0);
    }
  }
}
#endif

TEST_CASE("tadah train fits the forms below C^3 of a potential that its "
          "configuration includes, with their warnings, and refuses the "
          "same lines written into the configuration",
          "[TadahCLI][fitmode][below_c3]") {
  Scratch dir("potential");
  const fs::path earlier =
      fs::path(TADAH_DOCS_SOURCE_DIR) / ".." / ".." / "tests" /
      "quickstart_values" / "pot.tadah";
  fs::copy_file(earlier, "earlier.tadah");
  fs::copy_file(fs::path(TADAH_QUICKSTART_DIR) / "db.train", "db.train");
  const std::string fit = "FITMODE\n"
                          "    DATA\n"
                          "        DBFILE  db.train\n"
                          "    ENDDATA\n"
                          "ENDFITMODE\n";

  write("config.train", "CONFIG earlier.tadah\n" + fit);
  const CliRun r = run_tadah(dir, {"tadah", "train", "-c", "config.train",
                                   "-o", "pot.tadah"});
  INFO(r.text);
  CHECK(r.status == 0);
  CHECK(fs::exists("pot.tadah"));
  CHECK(r.text.find(kRule) == std::string::npos);
  CHECK(r.text.find("D2_Blip (TYPE2B): C^2 at its knots; D2_Blip5 with "
                    "SGRID2B x1.5 is C^4") != std::string::npos);
  fs::remove("pot.tadah");

  /* The key lines of the potential, without its weights, as the lines of
   * the configuration. */
  std::string lines;
  {
    std::istringstream in(slurp("earlier.tadah"));
    for (std::string l; std::getline(in, l);) {
      if (l.empty() || l[0] == '#' || l.rfind("POTENTIAL_FORMAT", 0) == 0 ||
          l.rfind("WEIGHTS", 0) == 0)
        continue;
      lines += l + "\n";
    }
  }
  write("config.train", lines + fit);
  const CliRun refused = run_tadah(dir, {"tadah", "train", "-c",
                                         "config.train", "-o", "pot.tadah"});
  INFO(refused.text);
  CHECK(refused.status == 1);
  CHECK(refused.text.find(kRule) != std::string::npos);
  CHECK(refused.text.find("\n  - D2_Blip (TYPE2B, line ") != std::string::npos);
  CHECK(refused.text.find("\n  - DM_mBlipEnv (TYPEMB, line ") !=
        std::string::npos);
  CHECK_FALSE(fs::exists("pot.tadah"));
}

namespace {

/* The text of the configuration @p text parsed as a training
 * configuration file @p name in the working directory, refused or not by
 * the check of tadah train ("" when it passes). */
std::string checked(const std::string &name, const std::string &text) {
  write(name, text);
  const tadah::core::Context c = tadah::core::CoreUserConfigParser().parse(name);
  return tadah::models::below_c3_refusal(c);
}

/* The `.. code-block:: ini` blocks of @p page that hold an architecture (a
 * TYPE2B, TYPEMB or DESCRIPTOR line), without the indent and without a
 * FITMODE block. */
std::vector<std::string> architecture_snippets(const fs::path &page) {
  std::vector<std::string> out;
  std::istringstream in(slurp(page));
  std::vector<std::string> lines;
  for (std::string l; std::getline(in, l);) lines.push_back(l);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    const std::string &l = lines[i];
    const auto at = l.find(".. code-block:: ini");
    if (at == std::string::npos) continue;
    std::string text;
    bool arch = false, fitmode = false;
    std::size_t indent = std::string::npos;
    for (std::size_t j = i + 1; j < lines.size(); ++j) {
      const std::string &b = lines[j];
      const auto first = b.find_first_not_of(' ');
      if (first == std::string::npos) {
        text += "\n";
        continue;
      }
      if (first <= at) break;
      if (indent == std::string::npos) indent = first;
      const std::string body = b.substr(std::min(indent, first));
      const std::string word = body.substr(0, body.find_first_of(" \t"));
      if (word == "FITMODE") fitmode = true;
      if (!fitmode) {
        if (word == "TYPE2B" || word == "TYPEMB" || word == "DESCRIPTOR")
          arch = true;
        text += body + "\n";
      }
      if (word == "ENDFITMODE") fitmode = false;
    }
    if (arch) out.push_back(text);
  }
  return out;
}

/* The lines of the key @p key that hold @p n descriptors @p line: the line
 * itself for one; for more, a joined line @p join and one line per
 * descriptor. */
std::string joined(std::size_t n, const std::string &key,
                   const std::string &line, const std::string &join) {
  if (n == 1) return key + " " + line + "\n";
  std::string out = key + " " + join + "\n";
  for (std::size_t k = 0; k < n; ++k) out += key + " " + line + "\n";
  return out;
}

std::size_t words(const std::string &value) {
  std::istringstream in(value);
  std::size_t n = 0;
  for (std::string w; in >> w;) ++n;
  return n;
}

std::string repeated(std::size_t n, const std::string &value) {
  std::string out;
  for (std::size_t k = 0; k < n; ++k) out += (k ? " " : "") + value;
  return out;
}

/* "0 1 ... @p n - 1": @p n distinct values. */
std::string steps(std::size_t n) {
  std::string out;
  for (std::size_t k = 0; k < n; ++k)
    out += (k ? " " : "") + std::to_string(k);
  return out;
}

}  // namespace

TEST_CASE("every configuration of the pages and every example of the keys "
          "that name forms in the blueprint passes the check of forms below "
          "C^3",
          "[TadahCLI][docs][below_c3]") {
  Scratch dir("pages");
  tadah::core::PeriodicTable::initialize();
  std::vector<std::string> refused;
  std::size_t count = 0;
  auto check = [&](const std::string &what, const std::string &text) {
    ++count;
    std::string r;
    try {
      r = checked("snippet.train", text);
    } catch (const std::exception &e) {
      r = std::string("does not build: ") + e.what();
    }
    if (!r.empty()) refused.push_back(what + ":\n" + text + "\n" + r);
  };

  /* The pages: each snippet of an architecture. */
  std::size_t snippets = 0;
  for (const auto &e :
       fs::recursive_directory_iterator(fs::path(TADAH_DOCS_SOURCE_DIR))) {
    if (e.path().extension() != ".rst") continue;
    const std::vector<std::string> found = architecture_snippets(e.path());
    for (std::size_t k = 0; k < found.size(); ++k)
      check(e.path().filename().string() + ", snippet " +
                std::to_string(k + 1),
            found[k]);
    snippets += found.size();
  }
  /* descriptors.rst has three, dm_embed.rst one, and others more */
  CHECK(snippets >= 4);

  /* The examples of the keys that name forms, each in a configuration
   * whose other lines are C^3. */
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  for (const std::string &ex : keys.at("RCTYPE2B").examples) {
    const std::size_t n = words(ex);
    check("RCTYPE2B " + ex,
          "INIT2B true\n" + joined(n, "TYPE2B", "D2_BP 4 4 Ta Ta", "D2_mJoin") +
              "RCTYPE2B " + ex + "\nRCUT2B " + repeated(n, "5.0") +
              "\nCGRID2B " + repeated(n, "LIN 4 2 4") + "\nSGRID2B " +
              repeated(n, "LIN 4 1 1") + "\n");
  }
  for (const std::string &ex : keys.at("RCTYPEMB").examples) {
    const std::size_t n = words(ex);
    check("RCTYPEMB " + ex,
          "INIT2B false\nINITMB true\n" +
              joined(n, "TYPEMB", "DM_EAD 0 4 4 Ta Ta", "DM_mJoin") +
              "RCTYPEMB " + ex + "\nRCUTMB " + repeated(n, "5.0") +
              "\nCGRIDMB " + repeated(n, "LIN 4 2 4") + "\nSGRIDMB " +
              repeated(n, "LIN 4 1 1") + "\n");
  }
  for (const std::string &ex : keys.at("KDEG2B").examples) {
    const std::string n = std::to_string(words(ex));
    check("KDEG2B " + ex, "INIT2B true\nTYPE2B D2_Knot5 " + n + " " + n +
                              " Ta Ta\nRCTYPE2B Cut_Dummy\nRCUT2B 5.0\n"
                              "CGRID2B LIN " + n + " 3 5\nKDEG2B " + ex +
                              "\n");
  }
  for (const char *key : {"KDEGMB", "KDEGEMB"})
    for (const std::string &ex : keys.at(key).examples) {
      const std::string n = std::to_string(words(ex));
      /* the counts of the line: KDEGMB values <nKd>, KDEGEMB values <nKe> */
      const bool density = std::string(key) == "KDEGMB";
      const std::string kd = density ? n : "0", ke = density ? "0" : n;
      check(std::string(key) + " " + ex,
            "INIT2B false\nINITMB true\nTYPEMB DM_REAM 2 " + n + " 0 " + n +
                " " + n + " 0 " + kd + " " + ke +
                " Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n"
                "CGRIDMB LIN " + n + " 3 5\nAMPGRIDMB " +
                repeated(words(ex), "0.1") + "\nCEMBFUNC " +
                steps(words(ex)) + "\nRHOFORM SIGNED\n" + key + " " + ex +
                "\n");
    }
  for (const std::string &ex : keys.at("TYPE2B").examples) {
    /* each descriptor with the grids its sizes ask for */
    std::istringstream in(ex);
    std::size_t n = 0;
    std::string grids_c, grids_s;
    for (std::string l; std::getline(in, l);) {
      std::istringstream w(l);
      std::string name, a, b;
      w >> name >> a >> b;
      if (name == "D2_mJoin") continue;
      ++n;
      if (name.rfind("D2_Blip5", 0) == 0) {
        grids_c += " LIN " + a + " 2 3";
        grids_s += " LIN " + b + " 2.25 2.25";
      }
    }
    std::string lines;
    {
      std::istringstream again(ex);
      for (std::string l; std::getline(again, l);) lines += "TYPE2B " + l + "\n";
    }
    check("TYPE2B " + ex, "INIT2B true\n" + lines + "RCTYPE2B " +
                              repeated(n, "Cut_Poly7") + "\nRCUT2B " +
                              repeated(n, "5.0") + "\nCGRID2B" + grids_c +
                              "\nSGRID2B" + grids_s + "\n");
  }
  for (const std::string &ex : keys.at("TYPEMB").examples) {
    if (ex.rfind("@", 0) == 0) {
      /* a block: the DM_Embed block of C^3 forms of this test */
      check("TYPEMB " + ex,
            "INIT2B false\nTYPEMB " + ex + "\n" +
                embed_block(kGaussianDensity, kBlip5Embedding));
      continue;
    }
    std::istringstream in(ex);
    std::size_t n = 0;
    std::string grids_c, grids_s, lines;
    for (std::string l; std::getline(in, l);) {
      lines += "TYPEMB " + l + "\n";
      std::istringstream w(l);
      std::string name, lmax, a, b;
      w >> name >> lmax >> a >> b;
      if (name == "DM_mJoin") continue;
      ++n;
      grids_c += " LIN " + a + " 2 4";
      grids_s += " LIN " + b + " 1 1";
    }
    check("TYPEMB " + ex, "INIT2B false\nINITMB true\n" + lines +
                              "RCTYPEMB " + repeated(n, "Cut_Poly7") +
                              "\nRCUTMB " + repeated(n, "5.0") + "\nCGRIDMB" +
                              grids_c + "\nSGRIDMB" + grids_s + "\n");
  }

  std::string listed;
  for (const std::string &r : refused) listed += r + "\n";
  INFO(count << " configurations checked; refused:\n" << listed);
  CHECK(refused.empty());
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: a nested fit judges the cutoffs that a fit derives, as a plain fit
 * does. D2_Blip5 under Cut_Dummy takes RCUT2B from the end of its last
 * bump (5.333 for RCUT2B 5.0) and D2_Knot5 from its largest knot (5 for
 * RCUT2B 4.5): the dry runs of the plain fit and of a nested fit of a
 * centre both exit 0, with no refusal of a part below C^3.
 * Before the fix: the nested fit judged the stated RCUT2B and refused each
 * ("RCTYPE2B Cut_Dummy (line 3 of config.train): discontinuous at RCUT2B,
 * which 1 pair basis function reaches past"), where the plain fit passed. */
TEST_CASE("tadah train judges the derived cutoff of D2_Blip5 under Cut_Dummy "
          "and of D2_Knot5 in a nested fit as in a plain fit",
          "[TadahCLI][fitmode][nfp][below_c3]") {
  struct Derived {
    const char *name, *lines, *fit;
  };
  const Derived derived[] = {
      {"D2_Blip5 under Cut_Dummy",
       "INIT2B     true\nTYPE2B     D2_Blip5 9 9 Ta Ta\n"
       "RCTYPE2B   Cut_Dummy\nRCUT2B     5.0\nCGRID2B    LIN 9 2.0 4.0\n"
       "SGRID2B    LIN 9 2.25 2.25\n",
       "CGRID2B (1) 1.8 2.2"},
      {"D2_Knot5",
       "INIT2B     true\nTYPE2B     D2_Knot5 3 3 Ta Ta\n"
       "RCTYPE2B   Cut_Dummy\nRCUT2B     4.5\nCGRID2B    3.5 4.2 5.0\n"
       "KDEG2B     5 5 5\n",
       "CGRID2B (1) 3.3 3.7"}};
  for (const Derived &d : derived) {
    SECTION(d.name) {
      Scratch dir("derived");
      write("config.train", std::string(d.lines) + kModel + kPlainFit);
      const CliRun plain = train(dir, {"--dry-run"});
      INFO("plain fit:\n" << plain.text);
      CHECK(plain.status == 0);
      CHECK(plain.text.find("below C^3") == std::string::npos);

      std::string nested = kNestedFit;
      const std::string box = "RCUT2B (1) 5.0 5.6";
      nested.replace(nested.find(box), box.size(), d.fit);
      write("config.train", std::string(d.lines) + kModel + nested);
      const CliRun r = train(dir, {"--dry-run"});
      INFO("nested fit:\n" << r.text);
      CHECK(r.status == 0);
      CHECK(r.text.find("below C^3") == std::string::npos);
    }
  }
}
#endif

namespace {

/* A single-element (Ta) setfl file of cutoff 4.5 A with analytic tables:
 * F(rho) = -sqrt(rho) on rho in [0, 50], rho(r) = (rc - r)^2 and phi(r) =
 * 0.5 (rc - r)^3 (z2r = r phi) below the cutoff, 0 beyond (tables to
 * 5 A). */
std::string small_ta_setfl() {
  const int nrho = 501, nr = 501;
  const double drho = 0.1, dr = 0.01, rc = 4.5;
  std::ostringstream os;
  os.precision(17);
  os << "Small Ta setfl\nanalytic tables\n\n1 Ta\n"
     << nrho << " " << drho << " " << nr << " " << dr << " 4.5\n"
     << "73 180.95 3.304 bcc\n";
  for (int i = 0; i < nrho; ++i) os << -std::sqrt(i * drho) << "\n";
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? (rc - r) * (rc - r) : 0.0) << "\n";
  }
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? r * 0.5 * (rc - r) * (rc - r) * (rc - r) : 0.0) << "\n";
  }
  return os.str();
}

/* The part below C^3 of D2_EAM, and of DM_EAM, at the line @p where. */
std::string eam_part(const std::string &who, const std::string &where) {
  const bool pair = who == "D2_EAM";
  return who + (pair ? " (TYPE2B, " : " (TYPEMB, ") + where +
         "): C^1 at the points of its " + (pair ? "table" : "tables") +
         "; tadah expand writes the potential of the SETFL file in C^4 "
         "forms";
}

/* A configuration that fits D2_EAM, DM_EAM, both, or D2_EAM of a joined
 * line, on the setfl file ta.eam.alloy, and the parts its refusal gives. */
struct SetflCase {
  std::string name;
  std::string lines;
  std::vector<std::string> parts;
};

std::vector<SetflCase> setfl_cases() {
  const std::string pair = "INIT2B     true\n"
                           "TYPE2B     D2_EAM 0 Ta Ta\n"
                           "RCTYPE2B   Cut_Dummy\n"
                           "RCUT2B     4.5\n";
  const std::string many = "INITMB     true\n"
                           "TYPEMB     DM_EAM 0 Ta Ta\n"
                           "RCTYPEMB   Cut_Dummy\n"
                           "RCUTMB     4.5\n";
  const std::string setfl = "SETFL      ta.eam.alloy\n";
  return {
      {"D2_EAM",
       pair + setfl + kModel,
       {eam_part("D2_EAM", "line 2 of config.train")}},
      {"DM_EAM",
       kPair + many + setfl + kModel,
       {eam_part("DM_EAM", "line 8 of config.train")}},
      {"D2_EAM and DM_EAM",
       pair + many + setfl + kModel,
       {eam_part("D2_EAM", "line 2 of config.train"),
        eam_part("DM_EAM", "line 6 of config.train")}},
      {"D2_EAM of a joined line",
       "INIT2B     true\n"
       "TYPE2B     D2_mJoin\n"
       "TYPE2B     D2_BP 4 4 Ta Ta\n"
       "TYPE2B     D2_EAM 0 Ta Ta\n"
       "RCTYPE2B   Cut_Poly7 Cut_Dummy\n"
       "RCUT2B     5.3 4.5\n"
       "CGRID2B    LIN 4 2.0 4.0\n"
       "SGRID2B    LIN 4 1.0 1.0\n" +
           setfl + kModel,
       {eam_part("D2_EAM", "line 4 of config.train")}},
  };
}

}  // namespace

/* Pins: a training configuration that fits D2_EAM or DM_EAM, alone, both,
 * or in a joined line, is refused in a plain fit and at the startup of a
 * nested fit, with the rule and one line for each descriptor: its key, its
 * line, its order at the points of its tables (C^1) and tadah expand. The
 * potential that tadah expand writes of the setfl file, its key lines
 * written into a configuration, trains with no refusal.
 * Before the change: each configuration trains, with no warning. */
TEST_CASE("tadah train refuses a configuration that fits D2_EAM or DM_EAM, "
          "naming tadah expand, and the lines of the potential that tadah "
          "expand writes train",
          "[TadahCLI][fitmode][below_c3][eam]") {
  for (const SetflCase &c : setfl_cases()) {
    SECTION(c.name) {
      Scratch dir("setfl");
      write("ta.eam.alloy", small_ta_setfl());
      write("config.train", c.lines + kPlainFit);
      require_refusal(train(dir, {}), c.parts);
      CHECK_FALSE(fs::exists("pot.tadah"));
#ifdef TADAH_ENABLE_SOLVERS
      write("config.train", c.lines + kNestedFit);
      require_refusal(train(dir, {"--dry-run"}), c.parts);
#endif
    }
  }

  SECTION("the potential of tadah expand") {
    Scratch dir("expand");
    write("ta.eam.alloy", small_ta_setfl());
    const CliRun e = run_tadah(dir, {"tadah", "expand", "--eam",
                                     "ta.eam.alloy", "-o", "expanded.tadah"});
    INFO(e.text);
    REQUIRE(e.status == 0);
    /* Its key lines and its DESCRIPTOR block, without its weights. */
    std::string lines;
    {
      std::istringstream in(slurp("expanded.tadah"));
      for (std::string l; std::getline(in, l);) {
        if (l.empty() || l[0] == '#' || l.rfind("POTENTIAL_FORMAT", 0) == 0 ||
            l.rfind("WEIGHTS", 0) == 0)
          continue;
        lines += l + "\n";
      }
    }
    write("config.train", lines + kPlainFit);
    const CliRun r = train(dir, {});
    INFO(lines << r.text);
    CHECK(r.status == 0);
    CHECK(r.text.find("below C^3") == std::string::npos);
    CHECK(fs::exists("pot.tadah"));
  }
}
