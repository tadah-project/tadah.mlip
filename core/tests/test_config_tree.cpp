// SPDX-License-Identifier: LGPL-2.1-or-later
// The tree reader of the configuration parser (config_tree.h): a block that
// holds blocks, read into a ConfigNode beside the Context, with the block
// names that the test registers. Before the fix: none of these compiles (no
// config_tree.h; the parser read no block but a DESCRIPTOR block).
#include "catch2/catch.hpp"
#include <tadah/core/config_tree.h>
#include <tadah/core/core_user_config_parser.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

using namespace tadah::core;

namespace {
using Words = std::vector<std::string>;

/* A scratch directory unique to this process (ctest runs every test case in
 * a process of its own, possibly concurrently), removed with its files when
 * the object goes out of scope. */
class TreeScratch {
public:
  TreeScratch()
      : dir_(std::filesystem::temp_directory_path() /
             ("tadah_core_config_tree_" + std::to_string(::getpid()))) {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
    std::filesystem::create_directories(dir_);
  }
  ~TreeScratch() {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  TreeScratch(const TreeScratch &) = delete;
  TreeScratch &operator=(const TreeScratch &) = delete;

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

/* The reason the test gives for a line of the block @p name with values. */
BlockNames::ValueReason no_value(const std::string &name) {
  return [name](const std::vector<std::string> &values) {
    return name + " opens a block and takes no value (unexpected '" +
           values.front() + "')";
  };
}

/* Five names, each opening inside the one before: ONE at the top level of a
 * file, TWO in ONE, THREE in TWO, FOUR in THREE and FIVE in FOUR. */
BlockNames five_deep() {
  BlockNames names;
  names.add("ONE", {""}, no_value("ONE"));
  names.add("TWO", {"ONE"}, no_value("TWO"));
  names.add("THREE", {"TWO"}, no_value("THREE"));
  names.add("FOUR", {"THREE"}, no_value("FOUR"));
  names.add("FIVE", {"FOUR"}, no_value("FIVE"));
  return names;
}

/* The message of the std::runtime_error that a parse of @p file with the
 * names of five_deep() throws; fails the case when it throws none. */
std::string refusal_of(const std::string &file) {
  const BlockNames names = five_deep();
  std::vector<ConfigNode> trees;
  try {
    (void)CoreUserConfigParser().parse(file, names, trees);
  } catch (const std::runtime_error &e) {
    return e.what();
  }
  FAIL("the parse of " << file << " did not throw std::runtime_error");
  return {};
}

/* Checks that @p line holds @p words, on line @p n of @p file alone. */
void check_line(const LogicalLine &line, const Words &words,
                const std::string &file, std::size_t n) {
  INFO("line " << n << ": " << line.text);
  CHECK(line.words == words);
  CHECK(line.origin.file == file);
  CHECK(line.origin.first == n);
  CHECK(line.origin.last == n);
}

/* Checks that @p node is the block @p name, from line @p first to its END on
 * line @p end of @p file, with @p lines lines and @p blocks blocks. */
void check_node(const ConfigNode &node, const std::string &name,
                const std::string &file, std::size_t first, std::size_t end,
                std::size_t lines, std::size_t blocks) {
  INFO("block " << name);
  CHECK(node.name == name);
  CHECK(node.origin.file == file);
  CHECK(node.origin.first == first);
  CHECK(node.end.file == file);
  CHECK(node.end.first == end);
  CHECK(node.lines.size() == lines);
  CHECK(node.blocks.size() == blocks);
}
}  // namespace

TEST_CASE("Config tree: a block five deep is read into a tree beside the "
          "Context, each line with its origin",
          "[config_tree]") {
  TreeScratch dir;
  const std::string inc = dir.write("inc.train",
                                    "# a tree five blocks deep\n"  // 1
                                    "ONE\n"                        // 2
                                    "  ALPHA 1\n"                  // 3
                                    "  TWO\n"                      // 4
                                    "    BETA 2 3\n"               // 5
                                    "    THREE\n"                  // 6
                                    "      GAMMA x  # a comment\n" // 7
                                    "      four\n"                 // 8
                                    "        DELTA\n"              // 9
                                    "        FIVE\n"               // 10
                                    "          EPSILON a b\n"      // 11
                                    "          AUTO\n"             // 12
                                    "          ONE\n"              // 13
                                    "\n"                           // 14
                                    "        ENDFIVE\n"            // 15
                                    "        ZETA 4\n"             // 16
                                    "      endfour\n"              // 17
                                    "    ENDTHREE\n"               // 18
                                    "  ENDTWO\n"                   // 19
                                    "ENDONE\n");                   // 20
  const std::string run = dir.write("run.train", "INIT2B true\n"   // 1
                                                 "CONFIG " + inc + "\n"
                                                 "ONE\n"           // 3
                                                 "  ETA 5\n"       // 4
                                                 "ENDONE\n"        // 5
                                                 "ATOM Ta\n");     // 6
  const BlockNames names = five_deep();
  std::vector<ConfigNode> trees;
  const Context c = CoreUserConfigParser().parse(run, names, trees);

  // The lines outside the blocks are the Context's; those inside are not.
  CHECK(c.get<bool>("INIT2B"));
  CHECK(c("ATOM") == Words{"Ta"});
  for (const char *key : {"ONE", "ALPHA", "BETA", "AUTO", "ETA"}) {
    INFO("key " << key);
    CHECK_FALSE(c.has_stored(key));
  }

  // The blocks of the included file and of the file itself, in line order.
  REQUIRE(trees.size() == 2);
  const ConfigNode &one = trees[0];
  check_node(one, "ONE", inc, 2, 20, 1, 1);
  check_line(one.lines[0], {"ALPHA", "1"}, inc, 3);
  REQUIRE(one.blocks.size() == 1);
  const ConfigNode &two = one.blocks[0];
  check_node(two, "TWO", inc, 4, 19, 1, 1);
  check_line(two.lines[0], {"BETA", "2", "3"}, inc, 5);
  REQUIRE(two.blocks.size() == 1);
  const ConfigNode &three = two.blocks[0];
  check_node(three, "THREE", inc, 6, 18, 1, 1);
  check_line(three.lines[0], {"GAMMA", "x"}, inc, 7);
  CHECK(three.lines[0].text == "      GAMMA x");
  REQUIRE(three.blocks.size() == 1);
  // A name in any letter case opens and closes its block; the node holds
  // it upper case.
  const ConfigNode &four = three.blocks[0];
  check_node(four, "FOUR", inc, 8, 17, 2, 1);
  REQUIRE(four.lines.size() == 2);
  check_line(four.lines[0], {"DELTA"}, inc, 9);
  check_line(four.lines[1], {"ZETA", "4"}, inc, 16);
  REQUIRE(four.blocks.size() == 1);
  // A word alone that is no name of a block (AUTO), or a name of a block
  // that opens elsewhere (ONE), is a line of the block around it.
  const ConfigNode &five = four.blocks[0];
  check_node(five, "FIVE", inc, 10, 15, 3, 0);
  REQUIRE(five.lines.size() == 3);
  check_line(five.lines[0], {"EPSILON", "a", "b"}, inc, 11);
  check_line(five.lines[1], {"AUTO"}, inc, 12);
  check_line(five.lines[2], {"ONE"}, inc, 13);

  // Every line of the included file names the CONFIG line that includes it.
  const LineOrigin &deep = five.lines[1].origin;
  REQUIRE(deep.included_by.size() == 1);
  CHECK(deep.included_by[0].key == "CONFIG");
  CHECK(deep.included_by[0].file == run);
  CHECK(deep.included_by[0].first == 2);
  CHECK(deep.text() ==
        "line 12 of " + inc + " (CONFIG on line 2 of " + run + ")");
  CHECK(one.origin.included_by.size() == 1);
  CHECK(five.end.included_by.size() == 1);

  const ConfigNode &own = trees[1];
  check_node(own, "ONE", run, 3, 5, 1, 0);
  check_line(own.lines[0], {"ETA", "5"}, run, 4);
  CHECK(own.origin.included_by.empty());
}

TEST_CASE("Config tree: the reader knows no block name; a parse without "
          "names reads a word alone as a key",
          "[config_tree]") {
  TreeScratch dir;
  const std::string file = dir.write("plain.train", "ATOM Ta\n"
                                                    "ONE\n"
                                                    "ENDONE\n");
  try {
    (void)CoreUserConfigParser().parse(file);
    FAIL("a parse without names read the line ONE");
  } catch (const std::runtime_error &e) {
    CHECK_THAT(e.what(), Catch::Matchers::StartsWith(
                             "Invalid key ONE on line 2 of " + file));
  }
  // With the names, a name registered for another place stays a key: TWO
  // opens in ONE alone.
  const std::string top = dir.write("top.train", "ATOM Ta\n"
                                                 "TWO\n");
  CHECK_THAT(refusal_of(top), Catch::Matchers::StartsWith(
                                  "Invalid key TWO on line 2 of " + top));
}

TEST_CASE("Config tree: a block that is not closed is refused, naming the "
          "innermost block open",
          "[config_tree]") {
  TreeScratch dir;
  SECTION("an inner block") {
    const std::string file = dir.write("open.train", "ATOM Ta\n"
                                                     "ONE\n"
                                                     "  TWO\n"
                                                     "    ALPHA 1\n"
                                                     "# the end\n");
    CHECK(refusal_of(file) ==
          "TWO on line 3 of " + file + " is not closed; expected ENDTWO");
  }
  SECTION("the outer block, in an included file") {
    const std::string inc = dir.write("inc.train", "ONE\n"
                                                   "  TWO\n"
                                                   "  ENDTWO\n");
    const std::string run = dir.write("run.train", "CONFIG " + inc + "\n");
    CHECK(refusal_of(run) == "ONE on line 1 of " + inc +
                                 " (CONFIG on line 1 of " + run +
                                 ") is not closed; expected ENDONE");
  }
}

TEST_CASE("Config tree: a block closed by the END line of another block is "
          "refused",
          "[config_tree]") {
  TreeScratch dir;
  SECTION("the END line of the block around it") {
    const std::string file = dir.write("mismatch.train", "ONE\n"
                                                         "  TWO\n"
                                                         "    THREE\n"
                                                         "  ENDTWO\n"
                                                         "ENDONE\n");
    CHECK(refusal_of(file) ==
          "Mismatched ENDTWO on line 4 of " + file + "; expected ENDTHREE");
  }
  SECTION("an END line that holds more than the name") {
    const std::string file = dir.write("more.train", "ONE\n"
                                                     "  TWO\n"
                                                     "  ENDTWO now\n"
                                                     "ENDONE\n");
    CHECK_THAT(refusal_of(file), Catch::Matchers::StartsWith(
                                     "Mismatched ENDTWO on line 3 of " + file));
  }
}

TEST_CASE("Config tree: a line that opens a block and holds a value is "
          "refused with the reason of its name",
          "[config_tree]") {
  TreeScratch dir;
  SECTION("inside a block") {
    const std::string file = dir.write("inner.train", "ONE\n"
                                                      "  TWO train\n"
                                                      "  ENDTWO\n"
                                                      "ENDONE\n");
    CHECK(refusal_of(file) ==
          "Key TWO on line 2 of " + file +
              " is not accepted here: TWO opens a block and takes no value "
              "(unexpected 'train')");
  }
  SECTION("at the top level") {
    const std::string file = dir.write("top.train", "ATOM Ta\n"
                                                    "ONE extra\n"
                                                    "ENDONE\n");
    CHECK(refusal_of(file) ==
          "Key ONE on line 2 of " + file +
              " is not accepted here: ONE opens a block and takes no value "
              "(unexpected 'extra')");
  }
}

/* Pins: a name registered without a reason for a line with values (the
 * retired blocks of a target file in FITMODE) opens its block on a line of
 * the name alone, and a line of the name with values is a line of the
 * block around it, which its reader refuses with its own text.
 * Before the fix: the line is refused with an empty reason. */
TEST_CASE("Config tree: a name registered without a reason opens a block "
          "alone, and a line of it with values is a line of its block",
          "[config_tree]") {
  TreeScratch dir;
  BlockNames names;
  names.add("ONE", {""}, no_value("ONE"));
  names.add("OLD", {"ONE"}, BlockNames::ValueReason());
  CHECK(names.line_with_values("OLD"));
  CHECK_FALSE(names.line_with_values("ONE"));
  const std::string file = dir.write("old.train", "ONE\n"
                                                  "  OLD\n"
                                                  "    KEY 1\n"
                                                  "  ENDOLD\n"
                                                  "  OLD value\n"
                                                  "ENDONE\n");
  std::vector<ConfigNode> trees;
  (void)CoreUserConfigParser().parse(file, names, trees);
  REQUIRE(trees.size() == 1);
  check_node(trees[0], "ONE", file, 1, 6, 1, 1);
  check_node(trees[0].blocks[0], "OLD", file, 2, 4, 1, 0);
  check_line(trees[0].lines[0], {"OLD", "value"}, file, 5);
}

TEST_CASE("Config tree: a block whose END line is optional ends at the END "
          "line of the block around it, or at the end of the lines",
          "[config_tree]") {
  TreeScratch dir;
  BlockNames names;
  names.add("ONE", {""}, no_value("ONE"));
  names.add("OLD", {"ONE"}, BlockNames::ValueReason());
  names.set_end_optional("OLD");
  CHECK(names.end_optional("old"));
  CHECK_FALSE(names.end_optional("ONE"));
  SECTION("closed by its own END line") {
    const std::string file = dir.write("closed.train", "ONE\n"
                                                       "  OLD\n"
                                                       "    KEY 1\n"
                                                       "  ENDOLD\n"
                                                       "ENDONE\n");
    std::vector<ConfigNode> trees;
    (void)CoreUserConfigParser().parse(file, names, trees);
    REQUIRE(trees.size() == 1);
    check_node(trees[0], "ONE", file, 1, 5, 0, 1);
    check_node(trees[0].blocks[0], "OLD", file, 2, 4, 1, 0);
  }
  SECTION("without it, closed by the END line of ONE") {
    const std::string file = dir.write("open.train", "ONE\n"
                                                     "  OLD\n"
                                                     "    KEY 1\n"
                                                     "ENDONE\n");
    std::vector<ConfigNode> trees;
    (void)CoreUserConfigParser().parse(file, names, trees);
    REQUIRE(trees.size() == 1);
    check_node(trees[0], "ONE", file, 1, 4, 0, 1);
    CHECK(trees[0].blocks[0].name == "OLD");
    CHECK(trees[0].blocks[0].origin.first == 2);
    CHECK(trees[0].blocks[0].end.first == 0);
    CHECK(trees[0].blocks[0].lines.size() == 1);
  }
  SECTION("the END line of another block is still refused") {
    const std::string file = dir.write("other.train", "ONE\n"
                                                      "  OLD\n"
                                                      "  ENDTWO\n"
                                                      "ENDONE\n");
    names.add("TWO", {"ONE"}, no_value("TWO"));
    std::vector<ConfigNode> trees;
    CHECK_THROWS_WITH(CoreUserConfigParser().parse(file, names, trees),
                      Catch::Matchers::StartsWith("Mismatched ENDTWO on line 3 of ") &&
                          Catch::Matchers::EndsWith("; expected ENDONE"));
  }
}

TEST_CASE("Config tree: the lines of a block are no key lines of its file",
          "[config_tree]") {
  // A WEIGHTS line makes a file a potential, whose run settings are not
  // stored; a WEIGHTS line inside a block does not.
  TreeScratch dir;
  const std::string file = dir.write("settings.train", "ATOM Ta\n"
                                                       "OUTFILE run.tadah\n"
                                                       "ONE\n"
                                                       "  WEIGHTS 0.25 -0.5\n"
                                                       "ENDONE\n");
  const BlockNames names = five_deep();
  std::vector<ConfigNode> trees;
  const Context c = CoreUserConfigParser().parse(file, names, trees);
  CHECK(c("OUTFILE") == Words{"run.tadah"});
  CHECK_FALSE(c.has_stored("WEIGHTS"));
  REQUIRE(trees.size() == 1);
  REQUIRE(trees[0].lines.size() == 1);
  check_line(trees[0].lines[0], {"WEIGHTS", "0.25", "-0.5"}, file, 4);
}
