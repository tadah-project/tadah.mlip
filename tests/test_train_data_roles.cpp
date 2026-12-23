// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block: the data rules that are refusals. A DATA
// block that no stage reads is refused at its line, every such block with
// its own line; beside the refusal of the layout of several blocks, which
// prints each block with the lines that read it, it is not. One file that
// is training data of stage 1 and validation data of stage 2 of a nest is
// refused, judged on files (two spellings of a path, a symbolic link),
// naming the DBFILE lines of both blocks; one block that both stages read
// is refused at the VALIDATION line, naming the TRAINING line. WDBFILE and
// ZERO_COM_FORCE in a block that is read as validation data only are
// refused at their line. A dry run meets each refusal too, and no refused
// run writes a potential.
// Before the fix: a block that no stage reads, and a file of both roles,
// run; the refusal of WDBFILE in a block of validation data says "validation
// data alone".
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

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

namespace {

namespace fs = std::filesystem;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and its
 * working directory tutorial/case/, from which the configurations name the
 * data as ../../data/. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_data_roles_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "case");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "tutorial" / "case");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

/* The refusal of tadah train -c @p config -v 0 @p options, run in process
 * with its standard output and error in files: what it prints after
 * "ERROR: ", "" when it is not refused. */
std::string refusal(const std::string &config,
                    std::vector<std::string> options = {}) {
  std::vector<std::string> args{"tadah", "train", "-c", config, "-v", "0"};
  args.insert(args.end(), options.begin(), options.end());
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  int status = 0;
  std::string what;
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
      status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      status = 1;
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
  if (status == 0)
    return std::string();
  std::string text = what.empty() ? slurp("../run.stderr") : what;
  const std::size_t at = text.find("ERROR: ");
  if (at != std::string::npos)
    text = text.substr(at + 7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* The architecture of tutorial unit 1, as the file ta.arch. */
void write_arch() {
  write("ta.arch", std::string("INIT2B     true\n") +
                       "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
                       "RCTYPE2B   Cut_PT\n" + "RCUT2B     5.3\n" +
                       "CGRID2B    LIN 9 2.0 4.0\n" +
                       "SGRID2B    LIN 9 2.25 2.25\n" +
                       "MODEL      M_BLR BF_Linear\n");
}

/* A DATA block of the ID @p id and the lines @p lines. */
std::string data(const std::string &id, const std::string &lines) {
  return std::string("    DATA\n") + "        ID      " + id + "\n" + lines +
         "    ENDDATA\n";
}

const std::string kTrainFile = "../../data/ta_eos_train.tadahdb";
const std::string kValFile = "../../data/ta_eos_val.tadahdb";

/* The DBFILE line of the file @p file in a DATA block. */
std::string dbfile(const std::string &file) {
  return "        DBFILE  " + file + "\n";
}

/* A plain fit of the blocks @p blocks, whose STAGE1 holds @p stage1. Lines
 * 1 and 2 are CONFIG ta.arch and FITMODE; the blocks start on line 3. */
std::string plain(const std::string &blocks, const std::string &stage1) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" + blocks +
         "    STAGE1\n" + stage1 + "    ENDSTAGE1\n" + "ENDFITMODE\n";
}

}  // namespace

TEST_CASE("tadah train: a DATA block that no stage reads is refused at its "
          "line, every such block",
          "[TadahCLI][train][fitmode][data]") {
  Scratch scratch;
  write_arch();
  const std::string train = data("train", dbfile(kTrainFile));
  const std::string val = data("val", dbfile(kValFile));
  const std::string ext = data("ext", dbfile(kValFile));
  // Lines 3 to 6 are the block train, 7 to 10 val, 11 to 14 ext.
  write("t.train", plain(train + val, "        TRAINING  train\n"));
  CHECK(refusal("t.train") ==
        "DATA on line 7 of t.train (ID val) is read by no stage; a TRAINING "
        "or VALIDATION line of a stage names it, or the block is left out");
  CHECK(refusal("t.train", {"--dry-run"}) ==
        "DATA on line 7 of t.train (ID val) is read by no stage; a TRAINING "
        "or VALIDATION line of a stage names it, or the block is left out");
  // Every block that no stage reads, together.
  write("t.train", plain(train + val + ext, "        TRAINING  train\n"));
  CHECK(refusal("t.train") ==
        "DATA on line 7 of t.train (ID val) is read by no stage; a TRAINING "
        "or VALIDATION line of a stage names it, or the block is left out\n"
        "DATA on line 11 of t.train (ID ext) is read by no stage; a TRAINING "
        "or VALIDATION line of a stage names it, or the block is left out");
  // The refusal of the layout, which prints every block, stands alone.
  write("t.train", plain(train + val, ""));
  const std::string layout = refusal("t.train");
  CHECK(layout.rfind("tadah train: t.train has 2 DATA blocks", 0) == 0);
  CHECK(layout.find("is read by no stage") == std::string::npos);
  // Both blocks read: the fit runs.
  write("t.train", plain(train + val, "        TRAINING  train val\n"));
  CHECK(refusal("t.train", {"-o", "pot.tadah"}).empty());
  CHECK(fs::exists("pot.tadah"));
}

#ifdef TADAH_ENABLE_SOLVERS

namespace {

/* A nest of unit 1 with the DATA blocks @p blocks, of 4 lines each from
 * line 4, and the TRAINING line @p training of STAGE1 and the VALIDATION
 * line @p validation of STAGE2 (each a line, or empty). Its lines are
 * joined from parts, so that no literal of this file reads as a target
 * file. With two blocks, line 13 is the TRAINING line of STAGE1 and line
 * 16 the VALIDATION line of STAGE2. */
std::string nest(const std::string &blocks,
                 const std::string &training = "        TRAINING  train\n",
                 const std::string &validation =
                     "        VALIDATION  val\n") {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + blocks + "    STAGE1\n" + training +
         "    ENDSTAGE1\n" + "    STAGE2\n" + validation +
         "        FIT  RCUT2B (1) 4.0 6.5\n" + "        OBJECTIVE\n" +
         "            PC_ERMSE  0 1\n" + "        ENDOBJECTIVE\n" +
         "        SOLVER\n" + "            LIB    TADAH\n" +
         "            ALGO   GRID\n" + "            PARAM  GRID_POINTS 3\n" +
         "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Requires that tadah train -c t.train, and its dry run, are refused with
 * @p text, and that no potential is written. */
void refused(const std::string &config, const std::string &text) {
  INFO(config);
  write("t.train", config);
  CHECK(refusal("t.train") == text);
  CHECK(refusal("t.train", {"--dry-run"}) == text);
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

}  // namespace

TEST_CASE("tadah train: a DATA block that no stage of a nest reads is "
          "refused at its line",
          "[TadahCLI][train][fitmode][data][nfp]") {
  Scratch scratch;
  write_arch();
  const std::string train = data("train", dbfile(kTrainFile));
  const std::string val = data("val", dbfile(kValFile));
  // Stage 2 has no VALIDATION line; the block val is on lines 8 to 11.
  refused(nest(train + val, "        TRAINING  train\n", ""),
          "DATA on line 8 of t.train (ID val) is read by no stage; a "
          "TRAINING or VALIDATION line of a stage names it, or the block is "
          "left out");
}

TEST_CASE("tadah train: one file as training data of stage 1 and validation "
          "data of stage 2 is refused, naming both DBFILE lines",
          "[TadahCLI][train][fitmode][data][nfp]") {
  Scratch scratch;
  write_arch();
  const std::string train = data("train", dbfile(kTrainFile));
  // The DBFILE line of train is line 6, that of val line 10.
  refused(nest(train + data("val", dbfile(kTrainFile))),
          "tadah train: ../../data/ta_eos_train.tadahdb is training data of "
          "stage 1 (DBFILE on line 6 of t.train) and validation data of "
          "stage 2 (DBFILE on line 10 of t.train); in a nest a file has one "
          "role. The DBFILE line of one of the two blocks names other data");
  // Judged on files: another spelling of the path, and a symbolic link.
  refused(nest(train + data("val", dbfile("../../data/../data/"
                                          "ta_eos_train.tadahdb"))),
          "tadah train: ../../data/ta_eos_train.tadahdb is training data of "
          "stage 1 (DBFILE on line 6 of t.train) and validation data of "
          "stage 2 as ../../data/../data/ta_eos_train.tadahdb (DBFILE on "
          "line 10 of t.train); in a nest a file has one role. The DBFILE "
          "line of one of the two blocks names other data");
  fs::create_symlink(kTrainFile, "link.tadahdb");
  refused(nest(train + data("val", dbfile(kValFile) + dbfile("link.tadahdb"))),
          "tadah train: ../../data/ta_eos_train.tadahdb is training data of "
          "stage 1 (DBFILE on line 6 of t.train) and validation data of "
          "stage 2 as link.tadahdb (DBFILE on line 11 of t.train); in a nest "
          "a file has one role. The DBFILE line of one of the two blocks "
          "names other data");
  // One block that both stages read: the VALIDATION line names it.
  refused(nest(train, "        TRAINING  train\n",
               "        VALIDATION  train\n"),
          "Key VALIDATION on line 12 of t.train is not accepted here: the "
          "block train is training data of stage 1 (TRAINING on line 9 of "
          "t.train), and in a nest a file has one role; the line names a "
          "DATA block of other data");
  // Different files: the dry run passes.
  write("t.train", nest(train + data("val", dbfile(kValFile))));
  CHECK(refusal("t.train", {"--dry-run"}).empty());
}

TEST_CASE("tadah train: WDBFILE and ZERO_COM_FORCE in a block that a nest "
          "reads as validation data only are refused at their line",
          "[TadahCLI][train][fitmode][data][nfp]") {
  Scratch scratch;
  write_arch();
  const std::string train = data("train", dbfile(kTrainFile));
  // The block val is on lines 8 to 12, its line of the key on line 11.
  refused(nest(train + data("val", dbfile(kValFile) +
                                       "        WDBFILE  2\n")),
          "Key WDBFILE on line 11 of t.train is not accepted here: the block "
          "val is read as validation data only, and priorities act on "
          "training data; the line is left out");
  refused(nest(train + data("val", dbfile(kValFile) +
                                       "        ZERO_COM_FORCE  true\n")),
          "Key ZERO_COM_FORCE on line 11 of t.train is not accepted here: the "
          "block val is read as validation data only, and ZERO_COM_FORCE acts "
          "on training data; the line is left out");
  // In the block of the training data, both are read.
  write("t.train",
        nest(data("train", dbfile(kTrainFile) + "        WDBFILE  2\n" +
                               "        ZERO_COM_FORCE  true\n") +
             data("val", dbfile(kValFile))));
  CHECK(refusal("t.train", {"--dry-run"}).empty());
}

#endif  // TADAH_ENABLE_SOLVERS
