// SPDX-License-Identifier: LGPL-2.1-or-later
// Potential-file precision of tadah hpo.
//
// NFPTargets resolves NUMERIC once, WITHOUT default insertion, into
// pot_digits: the significant digits of the non-integer numbers that
// best_pot.tadah and the BDUMP/DUMP archives record (Context::write_potential),
// except the numbers of the keys the blueprint marks exact_in_potential, the
// cutoffs and radial grids (RCUT2B, RCUTMB, CGRID2B, CGRIDMB, SGRID2B,
// SGRIDMB), which are written exactly whatever pot_digits is, since a load
// checks them exactly. Absent -> 18, an exact round trip. An explicit
// NUMERIC below 17 of the run's configuration is honoured but warned about
// in train.log, naming the line to delete. (The 'NUMERIC 12' line every
// tadah 1.5.0 hpo best_pot.tadah carries does not reach a run seeded with
// such a potential: no parse stores a potential's NUMERIC.)

#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/core/context.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

namespace fs = std::filesystem;

struct ScopedTempFile {
  fs::path path;
  explicit ScopedTempFile(const std::string& body)
  : path(solvers_test::unique_temp_path("tadah_pot_digits_", ".in"))
  {
    std::ofstream os(path);
    REQUIRE(os.good());
    os << body;
  }
  ~ScopedTempFile() { std::error_code ec; fs::remove(path, ec); }
};

/* A journal opened for one test case; returns its body at close. */
struct ScopedJournal {
  fs::path path;
  ScopedJournal()
  : path(solvers_test::unique_temp_path("tadah_pot_digits_", ".log"))
  {
    auto& log = tadah::solvers::NFPLog::instance();
    log.reset_for_test();
    log.open(path.string(), "test", "test_cwd", 0);
    REQUIRE(log.is_open());
  }
  std::string close_and_read() {
    tadah::solvers::NFPLog::instance().finish("TEST_DONE");
    std::ifstream in(path);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  }
  ~ScopedJournal() {
    tadah::solvers::NFPLog::instance().reset_for_test();
    std::error_code ec;
    fs::remove(path, ec);
  }
};

tadah::core::Context watom_ctx() {
  tadah::core::Context ctx;
  ctx.add("ATOM", "C"); ctx.add("ATOM", "H");
  ctx.add("WATOM", "C"); ctx.add("WATOM", "H"); ctx.add("WATOM", 1.0);
  return ctx;
}

const char* kTarget =
    "OPTIM WATOM (1) 0.1 5.0\n"
    "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 5\nENDOPTIMIZER\n";

}  // namespace

TEST_CASE("NFPTargets: NUMERIC absent -> 18 significant digits, nothing "
          "inserted, no warning", "[solvers][numeric][lossless]")
{
  ScopedJournal journal;
  ScopedTempFile in(kTarget);
  auto ctx = watom_ctx();
  tadah::solvers::NFPTargets trg(ctx, in.path.string());
  CHECK(trg.pot_digits == 18);
  CHECK(trg.pot_digits >= 17);          // must round-trip every double
  CHECK_FALSE(trg.pot_digits_explicit);
  CHECK_FALSE(ctx.has_stored("NUMERIC"));
  const std::string body = journal.close_and_read();
  CHECK(body.find("limits every non-integer number") == std::string::npos);
}

/* Pins: NUMERIC 12 gives pot_digits 12, and train.log has a WARNING that
 * NUMERIC 12 limits every non-integer number of the potential's key/value
 * lines, that integers are written exactly and so are the numbers of
 * CGRID2B, CGRIDMB, RCUT2B, RCUTMB, SGRID2B and SGRIDMB, and that the line
 * to delete is the configuration's ("delete the NUMERIC line from the
 * configuration that set it"), with no word of a 1.5.0 tadah hpo
 * potential ("tadah 1.5.0 hpo", "auto-inserted").
 * Before the fix: the WARNING said only that integers are written exactly
 * ('(integers are written exactly): values do not round-trip ...'), naming
 * no key.
 * Before the fix that reads no run setting of a potential: the advice was
 * "delete the NUMERIC line from the configuration or potential that set
 * it", followed by "Potential files written by tadah 1.5.0 hpo carry an
 * auto-inserted 'NUMERIC 12' line; if this configuration is (or was copied
 * from) such a best_pot.tadah, delete that line." (this case pinned that
 * sentence, as "the legacy 'NUMERIC 12' is honoured with a WARNING naming
 * the fix"): the advice checks fail.
 * Pins also: the WARNING names the files it is about, "the potential files
 * of the run (best_pot.tadah, BDUMP and DUMP archives): NUMERIC 12
 * limits". Before the wording of tadah train: "potential files of tadah hpo
 * (best_pot.tadah, ...". Before the fix that names them so: "HPO potential files (best_pot.tadah,
 * BDUMP/DUMP archives): NUMERIC 12 limits ...": that check fails. */
TEST_CASE("NFPTargets: a NUMERIC 12 of the configuration is honoured with a "
          "WARNING naming the fix", "[solvers][numeric][lossless]")
{
  ScopedJournal journal;
  ScopedTempFile in(kTarget);
  auto ctx = watom_ctx();
  ctx.add("NUMERIC", 12);
  tadah::solvers::NFPTargets trg(ctx, in.path.string());
  CHECK(trg.pot_digits == 12);
  CHECK(trg.pot_digits_explicit);
  const std::string body = journal.close_and_read();
  CHECK(body.find("WARNING") != std::string::npos);
  CHECK(body.find("the potential files of the run (best_pot.tadah, BDUMP "
                  "and DUMP archives): NUMERIC 12 limits") != std::string::npos);
  CHECK(body.find("NUMERIC 12 limits every non-integer number of the "
                  "potential's key/value lines") != std::string::npos);
  CHECK(body.find("integers are written exactly") != std::string::npos);
  CHECK(body.find("and so are the numbers of CGRID2B, CGRIDMB, RCUT2B, "
                  "RCUTMB, SGRID2B and SGRIDMB, which a load checks "
                  "exactly") != std::string::npos);
  CHECK(body.find("delete the NUMERIC line from the configuration that set "
                  "it") != std::string::npos);
  CHECK(body.find("tadah 1.5.0 hpo") == std::string::npos);
  CHECK(body.find("auto-inserted") == std::string::npos);
  CHECK(body.find("potential that set it") == std::string::npos);
}

TEST_CASE("NFPTargets: an explicit NUMERIC >= 17 is exact and silent",
          "[solvers][numeric][lossless]")
{
  for (int n : {17, 18, 25}) {
    INFO("NUMERIC " << n);
    ScopedJournal journal;
    ScopedTempFile in(kTarget);
    auto ctx = watom_ctx();
    ctx.add("NUMERIC", n);
    tadah::solvers::NFPTargets trg(ctx, in.path.string());
    CHECK(trg.pot_digits == n);
    CHECK(trg.pot_digits_explicit);
    const std::string body = journal.close_and_read();
    CHECK(body.find("limits every non-integer number") == std::string::npos);
  }
}
