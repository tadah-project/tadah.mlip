# SPDX-License-Identifier: LGPL-2.1-or-later
"""Unit tests of acceptance.py: the parts that need no program (no LAMMPS,
no eam_curves, no eam_ladder, no tadah). Run by tadah_eam_acceptance_units."""

import io
import json
import math
import os
import stat
import sys
import tempfile
import unittest
from contextlib import redirect_stdout

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import acceptance as acc  # noqa: E402
import eam_benchmark as bench  # noqa: E402

POTENTIAL = """POTENTIAL_FORMAT 1
# --- training record (no key is read from it) ---
# OUTFILE pot.tadah
DESCRIPTOR eam DM_Embed
  PAIRS Cu Cu
  DENSITY
    BASIS Blip5
    CENTRES -0.5 0 0.5
    ETA 2 2 2
    FORM SIGNED
    AMPLITUDES 3 2 1
    CUTOFF
      TYPE NONE
      RADIUS 1
    ENDCUTOFF
  ENDDENSITY
  EMBEDDING
    BASIS Blip5
    CENTRES -2 -1 0 1
    ETA 1 1 1 1
    REFERENCE ZERO
  ENDEMBEDDING
ENDDESCRIPTOR
ATOM              Cu
CGRID2B           -0.25   0   0.25   0.5   0.75
SGRID2B           4   4   4   4   4
TYPE2B            D2_Blip5   5   5   Cu   Cu
WEIGHTS           10   8   6   4   2   -1   -2   -3   -4
"""


def ladder_row(maxbasis, func, n, m, value_met=True, derivative_met=True):
    return {"maxbasis": maxbasis, "func": func, "n": n, "M": m,
            "value_ratio": m, "derivative_ratio": m,
            "value_met": value_met, "derivative_met": derivative_met}


class AnalyticTableTest(unittest.TestCase):

    def test_functions(self):
        table = acc.analytic_table()
        self.assertEqual((table.element, table.lattice, table.a0),
                         ("Ta", "bcc", 3.3))
        self.assertEqual(table.cut, 5.0)
        self.assertEqual(table.frho[0], 8.0 - 2.0 * 4.0)
        i = 500
        r = i * table.dr
        u = 1.0 - r / 5.0
        self.assertAlmostEqual(table.rhor[i], 10.0 * u ** 4, places=12)
        self.assertAlmostEqual(table.z2r[i],
                               r * u ** 3 * ((2.4 / r) ** 8 - 0.3),
                               places=9)
        # phi(1) below r = 1 A
        j = 100
        self.assertLess(j * table.dr, 1.0)
        self.assertAlmostEqual(table.z2r[j] / (j * table.dr),
                               0.8 ** 3 * (2.4 ** 8 - 0.3), places=6)
        self.assertEqual(table.rhor[-1], 0.0)

    def test_prepare(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = acc.prepare_table("analytic", tmp)
            self.assertEqual(bench.read_setfl(path).lattice, "bcc")
            path = acc.prepare_table("synthetic", tmp)
            self.assertEqual(bench.read_setfl(path).lattice, "fcc")
            self.assertEqual(acc.prepare_table("x/Cu.eam.alloy", tmp),
                             "x/Cu.eam.alloy")


class PotentialTest(unittest.TestCase):

    def test_parse(self):
        p = acc.parse_potential(POTENTIAL)
        self.assertEqual(p["phi"]["centres"], [-0.25, 0.0, 0.25, 0.5, 0.75])
        self.assertEqual(p["phi"]["scales"], [4.0] * 5)
        self.assertEqual(p["phi"]["c"], [10.0, 8.0, 6.0, 4.0, 2.0])
        self.assertEqual(p["rho"]["c"], [3.0, 2.0, 1.0])
        self.assertEqual(p["rho"]["scales"], [2.0] * 3)
        self.assertEqual(p["F"]["centres"], [-2.0, -1.0, 0.0, 1.0])
        self.assertEqual(p["F"]["c"], [-1.0, -2.0, -3.0, -4.0])

    def test_refusals(self):
        with self.assertRaisesRegex(bench.BenchmarkError, "not a potential"):
            acc.parse_potential(POTENTIAL.replace("WEIGHTS", "# WEIGHTS"))
        with self.assertRaisesRegex(bench.BenchmarkError,
                                    "F has 4 centres, 4 scales and 3"):
            acc.parse_potential(POTENTIAL.replace("   -4\n", "\n"))


class ReferenceTest(unittest.TestCase):

    def setUp(self):
        self.pot = acc.parse_potential(POTENTIAL)
        self.ref = acc.reference_entry(self.pot, "abc")

    def test_entry(self):
        self.assertEqual(self.ref["sha256"], "abc")
        self.assertEqual(self.ref["phi"], {"n": 5, "centre0": -0.25,
                                           "h": 0.25, "scale": 4.0,
                                           "c": [10.0, 8.0, 6.0, 4.0, 2.0]})
        self.assertEqual(acc.compare_reference(self.pot, self.ref), [])

    def test_coefficients(self):
        """Within 1e-10 of the largest |c| of the reference: the same."""
        self.pot["phi"]["c"][4] = 2.0 + 0.5e-10 * 10.0
        self.assertEqual(acc.compare_reference(self.pot, self.ref), [])
        self.pot["phi"]["c"][4] = 2.0 + 2e-10 * 10.0
        diffs = acc.compare_reference(self.pot, self.ref)
        self.assertEqual(len(diffs), 1)
        self.assertIn("phi: coefficient 4 differs", diffs[0])

    def test_basis(self):
        pot = acc.parse_potential(POTENTIAL)
        pot["rho"]["centres"][2] += 1e-9
        pot["F"]["scales"][0] *= 1.0 + 1e-9
        diffs = acc.compare_reference(pot, self.ref)
        self.assertEqual(len(diffs), 2)
        self.assertIn("rho: centres differ", diffs[0])
        self.assertIn("F: scales differ", diffs[1])
        pot = acc.parse_potential(POTENTIAL)
        pot["rho"]["centres"][2] += 1e-14
        self.assertEqual(acc.compare_reference(pot, self.ref), [])

    def test_size(self):
        ref = dict(self.ref)
        ref["F"] = dict(ref["F"], n=5)
        self.assertEqual(acc.compare_reference(self.pot, ref),
                         ["F: 4 functions, the reference 5"])

    def test_write(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "ref.json")
            acc.write_reference(path, {"b": self.ref, "a": self.ref})
            with open(path, encoding="utf-8") as handle:
                text = handle.read()
            back = json.loads(text)
        self.assertEqual(list(back["tables"]), ["a", "b"])
        self.assertEqual(back["tables"]["a"], self.ref)
        self.assertEqual(back["about"], acc.REFERENCE_ABOUT)
        self.assertIn('   "phi": {"n":5,', text)


class OutsideTest(unittest.TestCase):
    """The checks below r_min and of F: each fails on a curve made to break
    it alone."""

    def rows(self):
        rs = [0.01 * i for i in range(101)]
        radial = [(r, (2 - r) ** 2, -2 * (2 - r), math.exp(-r),
                   -math.exp(-r)) for r in rs]
        embed = [(0.1 * i, -math.sqrt(0.1 * i), 0.0) for i in range(50)]
        return radial, embed

    def held(self, radial, embed):
        return [h for _, h in acc.outside_checks(radial, embed)]

    def test_all_hold(self):
        self.assertEqual(self.held(*self.rows()), [True] * 5)

    def test_each_fails(self):
        radial, embed = self.rows()
        r = list(radial)
        r[40] = r[40][:2] + (0.1,) + r[40][3:]
        self.assertEqual(self.held(r, embed),
                         [False, False, True, True, True])
        r = list(radial)
        r[40] = r[40][:2] + (r[39][2] - 0.001,) + r[40][3:]
        self.assertEqual(self.held(r, embed), [True, False, True, True, True])
        r = list(radial)
        r[3] = r[3][:3] + (-1e-9, r[3][4])
        self.assertEqual(self.held(r, embed), [True, True, False, True, True])
        r = list(radial)
        r[70] = r[70][:4] + (0.2,)
        self.assertEqual(self.held(r, embed), [True, True, True, False, True])
        e = list(embed)
        e[20] = (e[20][0], math.inf, 0.0)
        self.assertEqual(self.held(radial, e), [True, True, True, True, False])
        e[20] = (e[20][0], 0.0, math.nan)
        self.assertEqual(self.held(radial, e), [True, True, True, True, False])


class MaxbasisRuleTest(unittest.TestCase):

    def test_holds(self):
        rows = [ladder_row(8, "phi", 8, 3.0, False, False),
                ladder_row(12, "phi", 12, 2.0, False, False),
                ladder_row(16, "phi", 16, 0.9),
                ladder_row(24, "phi", 16, 0.9),
                # a ratio that starts to count: M larger, still <= 1
                ladder_row(32, "phi", 32, 0.95)]
        self.assertEqual(acc.maxbasis_rule(rows), [])

    def test_misses_after_meeting(self):
        rows = [ladder_row(8, "rho", 8, 0.9), ladder_row(12, "rho", 12, 1.2)]
        self.assertEqual(acc.maxbasis_rule(rows),
                         ["rho: meets its targets at MAXBASIS 8, misses them "
                          "at 12 (M = 1.2)"])

    def test_no_target_met_grows(self):
        rows = [ladder_row(12, "F", 12, 2.0, False, False),
                ladder_row(8, "F", 8, 3.0, False, False),
                ladder_row(16, "F", 12, 2.5, False, False)]
        self.assertEqual(acc.maxbasis_rule(rows),
                         ["F: no size meets a target; M grows from 2 at "
                          "MAXBASIS 12 to 2.5 at 16"])

    def test_one_target_met_may_grow(self):
        """M may grow when a ratio starts to count and the function still
        misses its targets: that is not a breach."""
        rows = [ladder_row(8, "F", 8, 2.0, True, False),
                ladder_row(12, "F", 12, 2.5, True, True)]
        self.assertEqual(acc.maxbasis_rule(rows), [])

    def test_too_many(self):
        self.assertEqual(acc.maxbasis_rule([ladder_row(8, "phi", 12, 0.5)]),
                         ["phi: 12 functions at MAXBASIS 8"])

    def test_run_ladder(self):
        with tempfile.TemporaryDirectory() as tmp:
            tool = os.path.join(tmp, "eam_ladder")
            with open(tool, "w", encoding="utf-8") as handle:
                handle.write("#!/bin/sh\necho \"$2 $3\" > scan.txt\n"
                             "shift 3\nfor m; do for f in phi rho F;"
                             " do echo ladder $m $f 8 1 2 3 4 1 0 0.5; done;"
                             " done\n")
            os.chmod(tool, os.stat(tool).st_mode | stat.S_IXUSR)
            cwd = os.getcwd()
            os.chdir(tmp)
            try:
                rows = acc.run_ladder(tool, "t", (0.9, 1.1), (8, 12))
            finally:
                os.chdir(cwd)
            with open(os.path.join(tmp, "scan.txt"), encoding="utf-8") as h:
                self.assertEqual(h.read().split(),
                                 ["0.90000000000000002", "1.1000000000000001"])
            self.assertEqual(len(rows), 6)
            self.assertEqual(rows[1], {
                "maxbasis": 8, "func": "rho", "n": 8, "value_ratio": 0.5,
                "derivative_ratio": 0.75, "value_met": True,
                "derivative_met": False, "M": 0.5})
            with open(tool, "w", encoding="utf-8") as handle:
                handle.write("#!/bin/sh\necho ladder 8 phi 8 1 2 3 4 1 0 0.5"
                             "\n")
            with self.assertRaisesRegex(bench.BenchmarkError, "incomplete"):
                acc.run_ladder(tool, "t", (0.75, 1.1), (8,))
            with open(tool, "w", encoding="utf-8") as handle:
                handle.write("#!/bin/sh\necho 'no crystal' >&2\nexit 2\n")
            with self.assertRaisesRegex(bench.BenchmarkError,
                                        "eam_ladder failed: no crystal"):
                acc.run_ladder(tool, "t", (0.75, 1.1), (8,))


class CheckCriteriaTest(unittest.TestCase):
    """The check against eam/alloy decides: a key held to its target or to
    the table's limit; a liquid key that the table's data leaves out is
    reported (passed None); any other key not measured misses."""

    def res(self, check):
        return {"targets": dict(bench.TARGETS, force_mev_a=300.0),
                "check": {k: {"max": v} for k, v in check.items()}}

    def test_limits(self):
        entry = bench.table_entry("Q.eam.fs", {
            "classes": {"smooth": {}}, "tables": {"Q.eam.fs": {
                "class": "smooth", "limits": {"force_mev_a": 300.0},
                "cause": "c"}}})
        got = acc.check_criteria(self.res({
            "scan_ambient_mev": 0.05, "scan_compressed_mev": 2.0,
            "liquid_energy_mev": 0.5, "force_mev_a": 250.0,
            "stress_gpa": 0.005}), entry)
        self.assertEqual([c[1] for c in got], [True, False, True, True, True])
        self.assertEqual(got[3][2], "250 (limit 300)")
        self.assertEqual(got[1][2], "2 (target 1)")

    def test_not_measured(self):
        scan = {"scan_ambient_mev": 0.05, "scan_compressed_mev": 0.5}
        alone = bench.table_entry("Al_mm.eam.fs")
        got = acc.check_criteria(self.res(scan), alone)
        self.assertEqual([c[1] for c in got], [True, True, None, None, None])
        self.assertEqual(got[2][2], "not measured: the lattice scan alone")
        got = acc.check_criteria(self.res(scan),
                                 bench.table_entry("Cu_zhou.eam.alloy"))
        self.assertEqual([c[1] for c in got],
                         [True, True, False, False, False])
        self.assertEqual(got[4][2], "not measured")


class ReportTest(unittest.TestCase):

    def test_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            for stem, criteria in (
                    ("B_eam_alloy", [
                        ["time", True, ""],
                        ["check scan_ambient_mev", True, "0.05 (target 0.1)"],
                        ["check force_mev_a", False, "2 (limit 1.7)"],
                        ["check stress_gpa", None, "not measured"],
                        ["limits", None, "the cause"],
                        ["curves phi", None,
                         "error / target: value 0.5, derivative 4.75"],
                        ["curves F", None,
                         "error / target: value 2, derivative 0.25"],
                        ["outside: rho >= 0 below r_min", True, ""],
                        ["maxbasis", True, ""], ["reference", True, ""]]),
                    ("A_eam_fs", [["time", True, ""]])):
                os.makedirs(os.path.join(tmp, stem))
                with open(os.path.join(tmp, stem, "acceptance.json"), "w",
                          encoding="utf-8") as handle:
                    json.dump({"table": stem.replace("_eam_", ".eam."),
                               "class": "smooth",
                               "sizes": {"phi": 8, "rho": 12, "F": 16},
                               "criteria": criteria}, handle)
            text = acc.report(tmp)
        lines = text.splitlines()
        self.assertEqual(len(lines), 4)
        self.assertEqual(lines[2], "| A.eam.fs | smooth | 8, 12, 16 | pass | "
                         "- | - | - | - | - | - |")
        self.assertEqual(lines[3], "| B.eam.alloy | smooth | 8, 12, 16 | "
                         "pass | MISS force_mev_a | pass | pass | pass | "
                         "phi 4.8, F 2 | force_mev_a |")


FAKE_CURVES = """
import sys
pot, el, r_lo, r_hi, nr, q_lo, q_hi, nq = sys.argv[1:]
r_lo, r_hi, q_lo, q_hi = map(float, (r_lo, r_hi, q_lo, q_hi))
nr, nq = int(nr), int(nq)
print("rcut 5 5")
for i in range(nr):
    r = r_lo + (r_hi - r_lo) * i / max(nr - 1, 1)
    print("r", r, (5 - r) ** 2, -2 * (5 - r), (5 - r) ** 2, -2 * (5 - r))
for i in range(nq):
    q = q_lo + (q_hi - q_lo) * i / max(nq - 1, 1)
    print("F", q, -q, -1.0)
"""


class CommandLineTest(unittest.TestCase):
    """Without LAMMPS the criteria that need none are held: the run is
    Skipped (77) when they pass, and fails when one misses (here the
    coefficients of the reference)."""

    def programs(self, tmp):
        paths = {}
        for name, body in (
                ("tadah", "#!/bin/sh\ncat > pot.tadah <<'EOF'\n" + POTENTIAL
                 + "EOF\n"),
                ("eam_curves", f"#!{sys.executable}\n" + FAKE_CURVES),
                ("eam_ladder", "#!/bin/sh\nshift 3\nfor m; do for f in phi "
                 "rho F; do echo ladder $m $f 5 1 2 1 2 1 1 0.5; done; "
                 "done\n")):
            paths[name] = os.path.join(tmp, name)
            with open(paths[name], "w", encoding="utf-8") as handle:
                handle.write(body)
            os.chmod(paths[name], 0o755)
        return paths

    def run_main(self, tmp, reference):
        p = self.programs(tmp)
        out = io.StringIO()
        with redirect_stdout(out):
            status = acc.main(["--tadah", p["tadah"], "--curves",
                               p["eam_curves"], "--ladder", p["eam_ladder"],
                               "--lmp=", "--reference", reference,
                               "--workdir", os.path.join(tmp, "w"),
                               "analytic"])
        return status, out.getvalue()

    def test_skipped_without_lammps(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref = os.path.join(tmp, "ref.json")
            acc.write_reference(ref, {"analytic.eam.alloy": acc.reference_entry(
                acc.parse_potential(POTENTIAL), "x")})
            status, out = self.run_main(tmp, ref)
        self.assertEqual(status, 77, out)
        self.assertIn("PASS  reference", out)
        self.assertIn("PASS  time", out)
        self.assertNotIn("check scan_ambient_mev", out)
        self.assertIn("Skipped: the check against pair_style eam/alloy", out)

    def test_reference_checked_without_lammps(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref = os.path.join(tmp, "ref.json")
            entry = acc.reference_entry(acc.parse_potential(POTENTIAL), "x")
            entry["F"]["c"][1] += 1e-6
            acc.write_reference(ref, {"analytic.eam.alloy": entry})
            status, out = self.run_main(tmp, ref)
        self.assertEqual(status, 1, out)
        self.assertIn("MISS  reference: F: coefficient 1 differs", out)
        self.assertNotIn("Skipped", out)


if __name__ == "__main__":
    unittest.main()
