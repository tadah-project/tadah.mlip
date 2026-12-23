// SPDX-License-Identifier: LGPL-2.1-or-later
// How a reader of a potential reads a potential file
// (CoreUserConfigParser::set_potential_reading(), potential_format.h): a
// file with WEIGHTS and no format line is refused with the command of
// tadah upgrade, and a potential with the line holds the keys of its
// architecture alone; Context::write_potential() writes such a file.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/potential_format.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

using namespace tadah::core;

namespace {

/* A directory of its own, removed with what it holds when it goes. */
class Scratch {
public:
  Scratch()
      : dir_(std::filesystem::temp_directory_path() /
             ("tadah_core_potential_reading_" + std::to_string(::getpid()))) {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
    std::filesystem::create_directories(dir_);
  }
  ~Scratch() {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;

  /* Writes @p body to <dir>/<name>; returns the path as a string. */
  std::string write(const std::string &name, const std::string &body) const {
    const auto p = dir_ / name;
    std::ofstream os(p);
    os << body;
    os.close();
    REQUIRE_FALSE(os.fail());
    return p.string();
  }

private:
  std::filesystem::path dir_;
};

/* The message of what @p f throws; empty when it throws nothing. */
template <class F> std::string thrown(F f) {
  try {
    f();
  } catch (const std::exception &e) {
    return e.what();
  }
  return std::string();
}

/* The text of the refusal of a line of a potential with the format line:
 * "Key <key> on <where> is not accepted here: <what>, and ...". */
std::string old_line_text(const std::string &key, const std::string &where,
                          const std::string &what) {
  return "Key " + key + " on " + where + " is not accepted here: " + what +
         ", and a potential with the line POTENTIAL_FORMAT 1 holds the keys "
         "of its model alone. A potential of an earlier release, a "
         "file without the POTENTIAL_FORMAT line, is written in this format "
         "by tadah upgrade";
}

const char *const kArchitecture = "ATOM Ta\nWATOM 73\nWEIGHTS 0.25 -0.5\n";

}  // namespace

// Pins: a reader of a potential (PotentialReading::Current, as
// parse_potential_file() and a parser so set read) refuses a potential file
// without the format line before a line of it is read, with the text of the
// programs of tadah: the file, "has WEIGHTS and no POTENTIAL_FORMAT line",
// the command tadah upgrade -p FILE -o FILE' that writes it with the line
// (FILE' with ".upgraded" before the extension), and for a file that a
// CONFIG line includes, that line after its name and the sentence that the
// CONFIG line then names the new file; the exception carries the file and
// the CONFIG line. A file with a key of no release (the file of another
// program, which tadah upgrade refuses too) is refused at that key. A potential from memory (the lines and stream
// overloads) is not checked, a potential with the line is read, and the
// library's parse (PotentialReading::Any, the default) reads the file as
// before. Before the change: every parse read the file, and nothing
// refused it.
TEST_CASE("A reader of a potential refuses a potential file without the "
          "format line, naming tadah upgrade",
          "[config][potential_format][reader]") {
  Scratch dir;
  const std::string old = dir.write("old.tadah", kArchitecture);
  const std::string expected_new =
      old.substr(0, old.size() - std::string(".tadah").size()) +
      ".upgraded.tadah";

  SECTION("the file of the parse") {
    std::string what, file, at = "unset";
    try {
      (void)parse_potential_file(old);
    } catch (const PotentialWithoutFormatLine &e) {
      what = e.what();
      file = e.file();
      at = e.included_at();
    }
    CHECK(what == old + " has WEIGHTS and no POTENTIAL_FORMAT line. tadah "
                        "upgrade -p " + old + " -o " + expected_new +
                  " writes it with the line.");
    CHECK(file == old);
    CHECK(at.empty());
  }
  SECTION("refused before a line of it is read") {
    const std::string bad =
        dir.write("bad.tadah", std::string(kArchitecture) + "RCUT2B many\n");
    CHECK_THROWS_AS(parse_potential_file(bad), PotentialWithoutFormatLine);
  }
  SECTION("a potential with a DESCRIPTOR block is refused before a line "
          "of it is read, its CONFIG line among them") {
    const std::string blocked = dir.write(
        "blocked.tadah", std::string(kArchitecture) +
                             "CONFIG no_such_file.tadah\n"
                             "DESCRIPTOR eam DM_Embed\nENDDESCRIPTOR\n");
    CHECK_THROWS_AS(parse_potential_file(blocked),
                    PotentialWithoutFormatLine);
  }
  SECTION("a file with a key of no release of Tadah!, the file of another "
          "program, is refused at that key") {
    const std::string other =
        dir.write("other.tadah", std::string(kArchitecture) + "FOO 1\n");
    const std::string what = thrown([&] { parse_potential_file(other); });
    CHECK(what.rfind("Invalid key FOO on line 4 of " + other, 0) == 0);
    CHECK(what.find("POTENTIAL_FORMAT") == std::string::npos);
  }
  SECTION("a file that a CONFIG line includes, under a parser so set") {
    const std::string cfg =
        dir.write("fit.train", "# a retrain\nCONFIG " + old + "\n");
    CoreUserConfigParser parser;
    parser.set_potential_reading(PotentialReading::Current);
    std::string what, at;
    try {
      (void)parser.parse(cfg);
    } catch (const PotentialWithoutFormatLine &e) {
      what = e.what();
      at = e.included_at();
    }
    CHECK(at == "CONFIG on line 2 of " + cfg);
    CHECK(what == old + " (CONFIG on line 2 of " + cfg +
                      ") has WEIGHTS and no POTENTIAL_FORMAT line. tadah "
                      "upgrade -p " + old + " -o " + expected_new +
                      " writes it with the line, and the CONFIG line then "
                      "names the new file.");
  }
  SECTION("a potential with the format line is read") {
    const std::string pot = dir.write(
        "pot.tadah", std::string("POTENTIAL_FORMAT 1\n# record\n") +
                         kArchitecture);
    const Context c = parse_potential_file(pot);
    CHECK(c("WEIGHTS") == std::vector<std::string>{"0.25", "-0.5"});
  }
  SECTION("a potential from memory is not checked") {
    CoreUserConfigParser parser;
    parser.set_potential_reading(PotentialReading::Current);
    const Context from_lines =
        parser.parse(std::vector<std::string>{"ATOM Ta", "WEIGHTS 0.25 -0.5"});
    std::istringstream in(kArchitecture);
    const Context from_stream = parser.parse(in);
    CHECK(from_lines.has_stored("WEIGHTS"));
    CHECK(from_stream.has_stored("WEIGHTS"));
  }
  SECTION("the library's parse reads it") {
    const Context c = CoreUserConfigParser().parse(old);
    CHECK(c("WEIGHTS") == std::vector<std::string>{"0.25", "-0.5"});
  }
}

// Pins: under PotentialReading::ListEarlier a potential file without the
// format line is read as the library's parse reads it, with its notices,
// and listed (earlier_potentials(): its path and the CONFIG lines that
// include it), for the caller to refuse or to name with the command that
// upgrades it; a file with the format line is not listed. Before the
// change: no reading lists a file.
TEST_CASE("A parse that lists a potential of an earlier release reads it "
          "as the library does",
          "[config][potential_format][reader]") {
  Scratch dir;
  const std::string old = dir.write(
      "old.tadah", std::string(kArchitecture) +
                       "MBLOCK 4\nANALYTICS true\nEWEIGHT 1\n");
  const std::string cfg = dir.write("fit.train", "CONFIG " + old + "\n");
  std::vector<std::string> listed_notices, library_notices;
  {
    IgnoredKeyNoticeCapture notices;
    CoreUserConfigParser parser;
    parser.set_potential_reading(PotentialReading::ListEarlier);
    const Context c = parser.parse(cfg);
    CHECK(c("WEIGHTS") == std::vector<std::string>{"0.25", "-0.5"});
    REQUIRE(parser.earlier_potentials().size() == 1);
    CHECK(parser.earlier_potentials()[0].file == old);
    CHECK(parser.earlier_potentials()[0].included_at ==
          "CONFIG on line 1 of " + cfg);
    CHECK(c.retired_keys().size() == 1);
    listed_notices = notices.notices();
  }
  {
    IgnoredKeyNoticeCapture notices;
    CoreUserConfigParser parser;
    (void)parser.parse(cfg);
    CHECK(parser.earlier_potentials().empty());
    library_notices = notices.notices();
  }
  CHECK(library_notices.size() == 3);
  CHECK(listed_notices == library_notices);
  {
    const std::string pot = dir.write(
        "pot.tadah", std::string("POTENTIAL_FORMAT 1\n") + kArchitecture);
    CoreUserConfigParser parser;
    parser.set_potential_reading(PotentialReading::ListEarlier);
    (void)parser.parse(pot);
    CHECK(parser.earlier_potentials().empty());
  }
}

// Pins: a reader of a potential refuses, at its line, a key line of a
// potential with the format line whose key is no key of its architecture
// (potential_keys()): a setting of a fit (LAMBDA, DBFILE), a run setting
// (VERBOSE), a retired key (EWEIGHT), a deprecated key (MBLOCK), a key of
// another command (ANALYTICS) and the third value of MODEL, each named for
// what it is, with the sentence on tadah upgrade; such a line is not passed
// over. A DESCRIPTOR block, a CONFIG line and a MODEL line of two values
// are lines of a potential. The library's parse reads them as before.
// Before the change: each line was passed over or read.
TEST_CASE("A reader refuses a line of a potential with the format line "
          "that is no key of its architecture",
          "[config][potential_format][reader]") {
  Scratch dir;
  struct Case {
    std::string line, key, what;
  };
  const std::vector<Case> cases = {
      {"LAMBDA 0", "LAMBDA", "LAMBDA is a setting of a fit"},
      {"DBFILE ta.db", "DBFILE", "DBFILE is a setting of a fit"},
      {"VERBOSE 0", "VERBOSE", "VERBOSE is a setting of a run"},
      {"EWEIGHT 1", "EWEIGHT", "EWEIGHT is a retired key"},
      {"MBLOCK 4", "MBLOCK", "MBLOCK is a deprecated key"},
      {"ANALYTICS true", "ANALYTICS",
       "ANALYTICS is the option --analytics (-A) of tadah predict"},
      {"MODEL M_KRR Kern_Linear 2", "MODEL",
       "the third value of MODEL is a setting of a fit"},
  };
  for (const Case &c : cases) {
    INFO(c.line);
    const std::string pot = dir.write(
        "pot.tadah", std::string("POTENTIAL_FORMAT 1\n") + kArchitecture +
                         c.line + "\n");
    CHECK(thrown([&] { (void)parse_potential_file(pot); }) ==
          old_line_text(c.key, "line 5 of " + pot, c.what));
    CHECK_NOTHROW(CoreUserConfigParser().parse(pot));
  }
  {
    const std::string inc = dir.write("inc.cfg", "WATOM 73\n");
    const std::string pot = dir.write(
        "pot.tadah", "POTENTIAL_FORMAT 1\nATOM Ta\nMODEL M_BLR BF_Linear\n"
                     "CONFIG " + inc + "\nWEIGHTS 0.25 -0.5\n");
    CHECK_NOTHROW(parse_potential_file(pot));
  }
}

// Pins: the file named as the output of tadah upgrade in the texts of a
// refused potential has ".upgraded" before the extension of its file name,
// in its directory, and the command names both.
TEST_CASE("The upgraded file and the command of tadah upgrade",
          "[potential_format]") {
  CHECK(upgraded_path("old.tadah") == "old.upgraded.tadah");
  CHECK(upgraded_path("../pots/best_pot.tadah") ==
        "../pots/best_pot.upgraded.tadah");
  CHECK(upgraded_path("Ta.kr.pot") == "Ta.kr.upgraded.pot");
  CHECK(upgraded_path("pot") == "pot.upgraded");
  CHECK(upgraded_path("dir.v2/pot") == "dir.v2/pot.upgraded");
  CHECK(upgraded_path(".pot") == ".pot.upgraded");
  CHECK(upgrade_command("a/old.tadah") ==
        "tadah upgrade -p a/old.tadah -o a/old.upgraded.tadah");
}

// Pins: Context::write_potential() writes a potential file that a reader
// reads: the format line first, then the comment lines it is given, then
// the key lines of the keys of the architecture alone, MODEL with its
// first two values; a setting of the fit (LAMBDA, ESIGMA), NUMERIC and a
// key of no potential are not written. Before the change: the file had no
// format line and every key, and a reader refused it.
TEST_CASE("Context::write_potential writes the format line and the keys of "
          "the architecture alone",
          "[context][potential_format]") {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", "73");
  c.add("MODEL", "M_KRR");
  c.add("MODEL", "Kern_Linear");
  c.add("MODEL", "2");
  c.add("LAMBDA", "1e-8");
  c.add("ESIGMA", "1");
  c.add("NUMERIC", "12");
  c.add("WEIGHTS", "0.25");
  c.add("WEIGHTS", "-0.5");
  std::ostringstream os;
  c.write_potential(os, 18, "# a record\n");
  std::istringstream lines(os.str());
  std::vector<std::string> keys;
  std::string line, model;
  std::getline(lines, line);
  CHECK(line == "POTENTIAL_FORMAT 1");
  std::getline(lines, line);
  CHECK(line == "# a record");
  while (std::getline(lines, line)) {
    std::istringstream words(line);
    std::string key;
    words >> key;
    keys.push_back(key);
    if (key == "MODEL") model = line;
  }
  CHECK(keys == std::vector<std::string>{"ATOM", "MODEL", "WATOM", "WEIGHTS"});
  CHECK(model.find("Kern_Linear") != std::string::npos);
  CHECK(model.find(" 2") == std::string::npos);

  Scratch dir;
  const std::string pot = dir.write("pot.tadah", os.str());
  const Context read = parse_potential_file(pot);
  CHECK(read("MODEL") == std::vector<std::string>{"M_KRR", "Kern_Linear"});
  CHECK(read("WEIGHTS") == std::vector<std::string>{"0.25", "-0.5"});
}
