// SPDX-License-Identifier: LGPL-2.1-or-later
// The blueprint fields `deprecated` (BlueprintKey::deprecated) and
// `deprecated_values` and the table [DEPRECATED_NAMES], and the rules
// BlueprintParser enforces for them. Parser behaviour for deprecated keys in
// configuration files is in test_deprecated_keys.cpp.

#include "catch2/catch.hpp"

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/utils.h>

#include <sstream>
#include <string>
#include <toml.hpp>

using namespace tadah::core;

namespace {

/* The examples line of a deprecated key: an empty list, which also
 * overrides the examples of an inherited TYPES table. */
const std::string kNoExamples = "examples = []\n";

/* One key table in the form the blueprint uses after INHERIT expansion;
 * `examples` is its examples line. */
toml::value key_table(const std::string &extra_fields,
                      const std::string &examples = "examples = [\"20\"]\n") {
  const std::string text = "[KEY]\n"
                           "value_type = [\"UINT\"]\n"
                           "value_format = [\"<unsigned integer>\"]\n"
                           "value_N = [1]\n"
                           "description = \"A key.\"\n" +
                           examples + extra_fields;
  std::istringstream in(text);
  return toml::find(toml::parse(in), "KEY");
}

} // namespace

TEST_CASE("Blueprint: the legacy MPI keys are deprecated, with the reason",
          "[BlueprintParser][deprecated]") {
  const auto &keys = BlueprintParser::getKeysMapRef();
  for (const std::string key : {"MPIWPCKG", "MBLOCK", "NBLOCK"}) {
    INFO(key);
    const BlueprintKey &k = keys.at(key);
    CHECK(k.isDeprecated());
    CHECK_THAT(k.deprecated.reason,
               Catch::Matchers::Contains("Removed with the MPI training build") &&
                   Catch::Matchers::Contains("TADAH_BUILD_MPI") &&
                   Catch::Matchers::Contains("ignored"));
    /* Nothing replaces them, and they have no effect. */
    CHECK(k.deprecated.replacement.empty());
    CHECK(k.deprecated.ignored);
    CHECK(k.default_value.empty());
    CHECK(k.cli_long_flag.empty());
    CHECK(k.cli_short_flag.empty());
    /* TYPES.UINT, which the keys inherit, has examples: the keys clear
     * them, so no page or error message shows how to use them. */
    CHECK(k.examples.empty());
  }
  /* SIGMA: replaced by the posterior of a fit with POSTERIOR true. */
  CHECK(keys.at("SIGMA").deprecated.replacement == "POSTERIOR true");
  CHECK(keys.at("SIGMA").deprecated.ignored);
  /* An ordinary key is not deprecated. */
  CHECK_FALSE(keys.at("LAMBDA").isDeprecated());
}

/* Pins: the table `deprecated` gives the reason, the optional replacement
 * and release that drops the key, and ignored (false when absent); a key
 * that is not ignored may keep a default and a CLI flag (an option that
 * still works).
 * Before the change: `deprecated` was one string. */
TEST_CASE("BlueprintParser::buildKey reads `deprecated`",
          "[BlueprintParser][deprecated]") {
  const BlueprintKey plain = BlueprintParser::buildKey("KEY", key_table(""));
  CHECK_FALSE(plain.isDeprecated());
  CHECK(plain.deprecated.reason.empty());

  const BlueprintKey dep = BlueprintParser::buildKey(
      "KEY", key_table("[KEY.deprecated]\nreason = \"Old.\"\n"
                       "replacement = \"OTHER\"\nremoved_in = \"9.9.0\"\n",
                       kNoExamples));
  CHECK(dep.isDeprecated());
  CHECK(dep.deprecated.reason == "Old.");
  CHECK(dep.deprecated.replacement == "OTHER");
  CHECK(dep.deprecated.removed_in == "9.9.0");
  CHECK_FALSE(dep.deprecated.ignored);
  /* The format is kept: a deprecated key's value is still validated. */
  CHECK(dep.value_type == std::vector<std::string>{"UINT"});

  const BlueprintKey bare = BlueprintParser::buildKey(
      "KEY", key_table("deprecated = { reason = \"Old.\", ignored = true }\n",
                       kNoExamples));
  CHECK(bare.deprecated.replacement.empty());
  CHECK(bare.deprecated.removed_in.empty());
  CHECK(bare.deprecated.ignored);

  REQUIRE_NOTHROW(BlueprintParser::buildKey(
      "KEY", key_table("deprecated = { reason = \"Old.\" }\n"
                       "default_value = [\"1\"]\ncli_long_flag = \"--key\"\n",
                       kNoExamples)));
}

TEST_CASE("BlueprintParser::buildKey rejects an inconsistent deprecated key",
          "[BlueprintParser][deprecated]") {
  using Catch::Matchers::Contains;
  const std::string ignored =
      "deprecated = { reason = \"Gone.\", ignored = true }\n";
  SECTION("a default value would be inserted by Context::contains()") {
    REQUIRE_THROWS_WITH(
        BlueprintParser::buildKey(
            "KEY", key_table(ignored + "default_value = [\"1\"]\n",
                             kNoExamples)),
        Contains("Deprecated key KEY marked ignored must not define "
                 "default_value"));
  }
  SECTION("a CLI flag would offer a key without effect to new users") {
    REQUIRE_THROWS_WITH(
        BlueprintParser::buildKey(
            "KEY", key_table(ignored + "cli_long_flag = \"--key\"\n",
                             kNoExamples)),
        Contains("Deprecated key KEY marked ignored must not define a CLI "
                 "flag"));
    REQUIRE_THROWS_WITH(
        BlueprintParser::buildKey(
            "KEY", key_table(ignored + "cli_short_flag = \"-k\"\n",
                             kNoExamples)),
        Contains("Deprecated key KEY marked ignored must not define a CLI "
                 "flag"));
  }
  SECTION("examples would show how to use a key that must be deleted") {
    REQUIRE_THROWS_WITH(
        BlueprintParser::buildKey(
            "KEY", key_table("deprecated = { reason = \"Gone.\" }\n")),
        Contains("Deprecated key KEY must not define examples"));
    /* An empty list is accepted. */
    REQUIRE_NOTHROW(BlueprintParser::buildKey(
        "KEY", key_table("deprecated = { reason = \"Gone.\" }\n",
                         kNoExamples)));
  }
  SECTION("the table needs a non-empty reason and takes no other field") {
    for (const std::string bad :
         {"deprecated = \"Gone.\"\n", "deprecated = true\n",
          "deprecated = {}\n", "deprecated = { reason = \"\" }\n",
          "deprecated = { reason = \"  \\n\" }\n",
          "deprecated = { reason = \"R\", replacement = \"\" }\n",
          "deprecated = { reason = \"R\", removed_in = 2 }\n",
          "deprecated = { reason = \"R\", ignored = \"yes\" }\n",
          "deprecated = { reason = \"R\", since = \"1.0\" }\n"}) {
      INFO(bad);
      REQUIRE_THROWS_WITH(
          BlueprintParser::buildKey("KEY", key_table(bad, kNoExamples)),
          Contains("'deprecated' of key KEY must be a table of reason"));
    }
  }
}

/* Pins: `deprecated_values` marks values of a key, each with its status
 * (no ignored), each a value the key takes, in the order of their names;
 * a key without STRING values, a value outside allowed_values and a
 * field ignored are refused.
 * Before the change: a value could not be marked. */
TEST_CASE("BlueprintParser::buildKey reads `deprecated_values`",
          "[BlueprintParser][deprecated]") {
  using Catch::Matchers::Contains;
  const auto key = [](const std::string &extra) {
    const std::string text = "[KEY]\n"
                             "value_type = [\"STRING\"]\n"
                             "value_format = [\"<word>\"]\n"
                             "value_N = [1]\n"
                             "description = \"A key.\"\n"
                             "allowed_values = [\"OLD\", \"NEW\", \"ODD\"]\n"
                             "examples = [\"NEW\"]\n" + extra;
    std::istringstream in(text);
    return BlueprintParser::buildKey("KEY", toml::find(toml::parse(in), "KEY"));
  };
  const BlueprintKey k =
      key("[KEY.deprecated_values.OLD]\nreason = \"Old.\"\n"
          "replacement = \"NEW\"\nremoved_in = \"9.9.0\"\n"
          "[KEY.deprecated_values.ODD]\nreason = \"Odd.\"\n");
  REQUIRE(k.deprecated_values.size() == 2u);
  CHECK(k.deprecated_values[0].first == "ODD");
  CHECK(k.deprecated_values[0].second.replacement.empty());
  CHECK(k.deprecated_values[1].first == "OLD");
  CHECK(k.deprecated_values[1].second.replacement == "NEW");
  CHECK(k.deprecated_values[1].second.removed_in == "9.9.0");
  CHECK_FALSE(k.isDeprecated());

  REQUIRE_THROWS_WITH(
      key("[KEY.deprecated_values.GONE]\nreason = \"Gone.\"\n"),
      Contains("The deprecated value GONE of key KEY is not in its "
               "allowed_values"));
  REQUIRE_THROWS_WITH(
      key("[KEY.deprecated_values.OLD]\nreason = \"Old.\"\nignored = true\n"),
      Contains("'deprecated' of value OLD of key KEY must be a table"));
  REQUIRE_THROWS_WITH(
      BlueprintParser::buildKey(
          "KEY", key_table("[KEY.deprecated_values.1]\nreason = \"R\"\n")),
      Contains("'deprecated_values' needs a key whose value_type has STRING "
               "values: KEY"));
}

/* Pins: [DEPRECATED_NAMES] gives each registered name, as spelt, with its
 * status; none without the table (the embedded blueprint marks none); a
 * name of two words and an entry that is no status are refused.
 * Before the change: a name could not be marked. */
TEST_CASE("BlueprintParser::buildDeprecatedNames reads [DEPRECATED_NAMES]",
          "[BlueprintParser][deprecated]") {
  using Catch::Matchers::Contains;
  const auto names = [](const std::string &text) {
    std::istringstream in(text);
    return BlueprintParser::buildDeprecatedNames(toml::parse(in));
  };
  CHECK(names("[OTHER]\nx = 1\n").empty());
  CHECK(BlueprintParser::getDeprecatedNamesRef().empty());
  const auto two = names("[DEPRECATED_NAMES.Cut_Old]\nreason = \"Old.\"\n"
                         "replacement = \"Cut_New\"\n"
                         "[DEPRECATED_NAMES.D2_Old]\nreason = \"Old.\"\n"
                         "removed_in = \"9.9.0\"\n");
  REQUIRE(two.size() == 2u);
  CHECK(two.at("Cut_Old").replacement == "Cut_New");
  CHECK(two.at("D2_Old").removed_in == "9.9.0");
  REQUIRE_THROWS_WITH(names("[DEPRECATED_NAMES]\n\"Cut Old\" = { reason = "
                            "\"R\" }\n"),
                      Contains("Error building the deprecated names") &&
                          Contains("is not one word"));
  REQUIRE_THROWS_WITH(names("[DEPRECATED_NAMES]\nCut_Old = \"Old.\"\n"),
                      Contains("Error building the deprecated names") &&
                          Contains("'deprecated' of name Cut_Old must be a "
                                   "table"));
}

/* Pins: the field rename of a status (the rule of tadah upgrade) is read
 * for a key, a value and a name, false when absent; it needs a replacement
 * of one word, is refused beside ignored and is true or false; a renamed
 * value is replaced by a value of the key that is not deprecated.
 * Before the change: a status had no rule, and rename was refused as
 * another field. */
TEST_CASE("BlueprintParser reads the field rename of a deprecated item",
          "[BlueprintParser][deprecated]") {
  using Catch::Matchers::Contains;
  const BlueprintKey renamed = BlueprintParser::buildKey(
      "KEY", key_table("deprecated = { reason = \"Old.\", replacement = "
                       "\"OTHER\", rename = true }\n",
                       kNoExamples));
  CHECK(renamed.deprecated.rename);
  CHECK(renamed.deprecated.replacement == "OTHER");
  CHECK_FALSE(BlueprintParser::buildKey(
                  "KEY", key_table("deprecated = { reason = \"Old.\", "
                                   "replacement = \"OTHER\" }\n",
                                   kNoExamples))
                  .deprecated.rename);
  for (const std::string bad :
       {"deprecated = { reason = \"R\", rename = true }\n",
        "deprecated = { reason = \"R\", replacement = \"A B\", "
        "rename = true }\n"}) {
    INFO(bad);
    REQUIRE_THROWS_WITH(
        BlueprintParser::buildKey("KEY", key_table(bad, kNoExamples)),
        Contains("'deprecated' of key KEY sets rename, which needs a "
                 "replacement of one word"));
  }
  REQUIRE_THROWS_WITH(
      BlueprintParser::buildKey(
          "KEY", key_table("deprecated = { reason = \"R\", replacement = "
                           "\"A\", rename = \"yes\" }\n",
                           kNoExamples)),
      Contains("'deprecated' of key KEY must be a table of reason"));
  REQUIRE_THROWS_WITH(
      BlueprintParser::buildKey(
          "KEY", key_table("deprecated = { reason = \"R\", replacement = "
                           "\"A\", ignored = true, rename = true }\n",
                           kNoExamples)),
      Contains("Deprecated key KEY marked ignored must not set rename"));

  const auto key = [](const std::string &extra) {
    const std::string text = "[KEY]\n"
                             "value_type = [\"STRING\"]\n"
                             "value_format = [\"<word>\"]\n"
                             "value_N = [1]\n"
                             "description = \"A key.\"\n"
                             "allowed_values = [\"OLD\", \"NEW\", \"ODD\"]\n"
                             "examples = [\"NEW\"]\n" + extra;
    std::istringstream in(text);
    return BlueprintParser::buildKey("KEY", toml::find(toml::parse(in), "KEY"));
  };
  const BlueprintKey k = key("[KEY.deprecated_values.OLD]\nreason = \"Old.\"\n"
                             "replacement = \"NEW\"\nrename = true\n");
  REQUIRE(k.deprecated_values.size() == 1u);
  CHECK(k.deprecated_values[0].second.rename);
  for (const std::string to : {"GONE", "ODD"}) {
    INFO(to);
    REQUIRE_THROWS_WITH(
        key("[KEY.deprecated_values.OLD]\nreason = \"Old.\"\n"
            "replacement = \"" + to + "\"\nrename = true\n"
            "[KEY.deprecated_values.ODD]\nreason = \"Odd.\"\n"),
        Contains("The deprecated value OLD of key KEY is renamed to " + to +
                 ", which is not a value of the key that is not "
                 "deprecated"));
  }

  std::istringstream names("[DEPRECATED_NAMES.Cut_Old]\nreason = \"Old.\"\n"
                           "replacement = \"Cut_New\"\nrename = true\n");
  CHECK(BlueprintParser::buildDeprecatedNames(toml::parse(names))
            .at("Cut_Old")
            .rename);
}

/* Pins: each deprecated key of the embedded blueprint that its entry
 * renames is replaced by a key of ALLOWED_KEYS that is neither deprecated
 * nor retired, so that the configuration that tadah upgrade writes is
 * read without it. */
TEST_CASE("Blueprint: a renamed deprecated key is replaced by a current key",
          "[BlueprintParser][deprecated]") {
  const auto &keys = BlueprintParser::getKeysMapRef();
  for (const auto &kv : keys) {
    if (!kv.second.isDeprecated() || !kv.second.deprecated.rename) continue;
    INFO(kv.first);
    const auto to = keys.find(to_upper(kv.second.deprecated.replacement));
    REQUIRE(to != keys.end());
    CHECK_FALSE(to->second.isDeprecated());
    CHECK_FALSE(to->second.isRetired());
  }
}
