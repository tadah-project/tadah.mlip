// SPDX-License-Identifier: LGPL-2.1-or-later
// The message of the deprecated items a read uses (core/deprecations.h):
// a command (TaskFactory) gives one message for the deprecated options of
// its command line and the deprecated keys, values and names of its
// configuration file, a read of a potential one for those of the
// potential: the number of items, then one line per item with where it is,
// its replacement and, when set, the release that drops it. A read that
// uses none gives nothing. The items are marked for the test alone
// (core::DeprecationsOverride): a key (BIAS), a value of a key (M_KRR of
// MODEL), a registered name (the cutoff Cut_Cos) and an option (--outfile
// of tadah train).

#include "catch2/catch.hpp"

#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task_factory.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace tadah::core;

namespace {

using KV = std::unordered_map<std::string, std::vector<std::string>>;

/* A programmatic task input: a task name and its options. */
struct NamedInput : tadah::mlip::ITaskInput {
  std::string task;
  KV kv;
  NamedInput(std::string t, KV k) : task(std::move(t)), kv(std::move(k)) {}
  std::string getTaskName() const override { return task; }
  KV getKeyValueData() const override { return kv; }
};

/* TaskFactory stores the default VERBOSE into the context, which sets the
 * global log level: put it back afterwards. */
struct LogLevelGuard {
  LogLevel saved = Logger::instance().getLogLevel();
  ~LogLevelGuard() { Logger::instance().setLogLevel(saved); }
};

/* A file of the test, removed with the object. */
struct TempFile {
  std::string path;
  TempFile(const std::string &name, const std::string &text)
      : path("deprecation_message_" + std::to_string(::getpid()) + "_" +
             name) {
    std::ofstream(path) << text;
  }
  ~TempFile() { std::remove(path.c_str()); }
};

/* The key lines of a D2_LJ pair potential. */
const char *kArchitecture =
    "ATOM     Ta\n"
    "BIAS     false\n"
    "DIMER     false     0     false\n"
    "INIT2B     true\n"
    "INITMB     false\n"
    "MODEL     M_KRR     Kern_Linear\n"
    "NORM     false\n"
    "RCTYPE2B     Cut_Cos\n"
    "RCUT2B     6.5\n"
    "TYPE2B     D2_LJ     Ta     Ta\n"
    "WATOM     73\n";

/* The four items, marked for the test alone; two of them name the release
 * that drops them. */
Deprecations marked_for_test() {
  Deprecations d;
  d.add(DeprecatedItem{DeprecatedKind::Key, "BIAS", "",
                       Deprecation{"A test key.", "INTERCEPT", "9.9.0"}});
  d.add(DeprecatedItem{DeprecatedKind::Value, "M_KRR", "MODEL",
                       Deprecation{"A test value.", "", ""}});
  d.add(DeprecatedItem{DeprecatedKind::Name, "Cut_Cos", "",
                       Deprecation{"A test name.", "Cut_CosS", "9.9.0"}});
  d.add(DeprecatedItem{DeprecatedKind::Option, "--outfile", "TRAIN",
                       Deprecation{"A test option.", "-o", ""}, "OUTFILE"});
  return d;
}

}  // namespace

/* Pins: tadah train -c config.train --outfile x, with a configuration that
 * uses the marked key, value and name, gives one notice: "4 deprecated
 * items:", the option of the command line first, then the items of the
 * file in line order, each with its line and file, its replacement
 * ("replaced by X", "no replacement") and the release when set; reading the
 * potential of the same lines gives one notice of its three items, at
 * their lines; and nothing else is reported. A capture (a pair_coeff of
 * pair_style tadah) gets each item once, and a process that reported the
 * items does not report them again on standard error.
 * Before the change: the items could not be marked (no
 * core::Deprecations), and a deprecated key had one warning of its own. */
TEST_CASE("A read gives one message of the deprecated key, value, name and "
          "option it uses",
          "[deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  LogLevelGuard guard;
  const TempFile config("config.train", kArchitecture);
  const TempFile potential(
      "pot.tadah", std::string("POTENTIAL_FORMAT 1\n") + kArchitecture +
                       "WEIGHTS     14.2     2604.4\n");

  SECTION("a configuration and the command line") {
    IgnoredKeyNoticeCapture notices;
    tadah::mlip::TaskFactory().createTasksFromInput(NamedInput(
        "TRAIN", {{"config", {config.path}}, {"outfile", {"x.tadah"}}}));
    REQUIRE(notices.notices().size() == 1u);
    CHECK(notices.notices()[0] ==
          "4 deprecated items:\n"
          "  option --outfile of tadah train (the command line): replaced "
          "by -o\n"
          "  key BIAS (line 2 of " + config.path + "): replaced by "
          "INTERCEPT; removed in 9.9.0\n"
          "  value M_KRR of MODEL (line 6 of " + config.path + "): no "
          "replacement\n"
          "  name Cut_Cos (line 8 of " + config.path + "): replaced by "
          "Cut_CosS; removed in 9.9.0");
  }
  SECTION("a potential") {
    IgnoredKeyNoticeCapture notices;
    parse_potential_file(potential.path);
    REQUIRE(notices.notices().size() == 1u);
    CHECK(notices.notices()[0] ==
          "3 deprecated items:\n"
          "  key BIAS (line 3 of " + potential.path + "): replaced by "
          "INTERCEPT; removed in 9.9.0\n"
          "  value M_KRR of MODEL (line 7 of " + potential.path + "): no "
          "replacement\n"
          "  name Cut_Cos (line 9 of " + potential.path + "): replaced by "
          "Cut_CosS; removed in 9.9.0");
  }
  SECTION("once per capture, and once per process on standard error") {
    for (int load = 0; load < 2; ++load) {
      IgnoredKeyNoticeCapture notices;  // as each pair_coeff loads
      parse_potential_file(potential.path);
      parse_potential_file(potential.path);
      CHECK(notices.notices().size() == 1u);
    }
    std::ostringstream err;
    std::streambuf *old = std::cerr.rdbuf(err.rdbuf());
    try {
      parse_potential_file(potential.path);
    } catch (...) {
      std::cerr.rdbuf(old);
      throw;
    }
    std::cerr.rdbuf(old);
    CHECK(err.str().empty());
  }
}

/* Pins: a read that uses no deprecated item gives no notice, whatever is
 * marked: the configuration and the potential of the test without the
 * marked items, read with the test's marks and with the blueprint's.
 * Before the change: the same (no item was marked but the keys of the
 * blueprint). */
TEST_CASE("A read without a deprecated item gives no message",
          "[deprecations]") {
  LogLevelGuard guard;
  const TempFile config("plain.train",
                        "ATOM Ta\nINIT2B true\nRCTYPE2B Cut_Poly\nRCUT2B 6.5\n"
                        "TYPE2B D2_LJ Ta Ta\nMODEL M_BLR BF_Linear\n");
  const auto read = [&] {
    IgnoredKeyNoticeCapture notices;
    tadah::mlip::TaskFactory().createTasksFromInput(
        NamedInput("TRAIN", {{"config", {config.path}}}));
    CoreUserConfigParser().parse(config.path);
    return notices.notices();
  };
  CHECK(read().empty());
  const DeprecationsOverride marked(marked_for_test());
  CHECK(read().empty());
}
