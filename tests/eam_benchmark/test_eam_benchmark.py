# SPDX-License-Identifier: LGPL-2.1-or-later
"""Unit tests of eam_benchmark.py: the parts that need no program (no
LAMMPS, no eam_curves, no tadah). Run by tadah_eam_benchmark_units."""

import json
import math
import os
import random
import stat
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_synthetic as check  # noqa: E402
import eam_benchmark as bench  # noqa: E402


def cubic(x):
    return 0.3 - 1.2 * x + 0.7 * x * x - 0.05 * x ** 3


def dcubic(x):
    return -1.2 + 1.4 * x - 0.15 * x * x


class SplineTest(unittest.TestCase):
    """LAMMPS's PairEAM::interpolate: fourth-order node derivatives, so a
    cubic is reproduced exactly away from the two ends."""

    def test_cubic_exact_inside(self):
        d = 0.1
        spline = bench.LammpsSpline([cubic(i * d) for i in range(60)], d)
        for x in (0.25, 1.0, 2.37, 5.55):
            v, dv = spline.eval(x)
            self.assertAlmostEqual(v, cubic(x), places=11)
            self.assertAlmostEqual(dv, dcubic(x), places=10)

    def test_end_clamped(self):
        d = 0.1
        spline = bench.LammpsSpline([cubic(i * d) for i in range(60)], d)
        last = spline.eval(5.9)
        self.assertEqual(spline.eval(7.0), last)
        self.assertEqual(spline.eval(1e3), last)

    def test_first_segment_one_sided(self):
        """The derivative at the first node is the one-sided difference."""
        d = 0.1
        values = [cubic(i * d) for i in range(60)]
        spline = bench.LammpsSpline(values, d)
        self.assertAlmostEqual(spline.eval(0.0)[1],
                               (values[1] - values[0]) / d, places=12)

    def test_too_short(self):
        with self.assertRaises(bench.BenchmarkError):
            bench.LammpsSpline([1.0, 2.0, 3.0], 0.1)

    def test_second_derivative(self):
        """The second derivative of the segment's cubic: exact for a cubic
        inside, 0 beyond the last point."""
        d = 0.1
        spline = bench.LammpsSpline([cubic(i * d) for i in range(60)], d)
        for x in (0.25, 1.0, 2.37, 5.55):
            self.assertAlmostEqual(spline.eval2(x)[2], 1.4 - 0.3 * x,
                                   places=9)
            self.assertEqual(spline.eval2(x)[:2], spline.eval(x))
        self.assertEqual(spline.eval2(7.0)[2], 0.0)


def small_table(nr=200, nrho=200, cut=5.0, rhomax=10.0, lattice="fcc"):
    dr = cut / (nr - 1)
    drho = rhomax / (nrho - 1)
    return bench.Setfl(
        "Cu", 63.546, 3.6, lattice, nrho, drho, nr, dr, cut,
        [cubic(i * drho) for i in range(nrho)],
        [math.exp(-i * dr) for i in range(nr)],
        [cubic(i * dr) for i in range(nr)],
        ("one", "two", "three"), 29)


class TableTest(unittest.TestCase):

    def test_phi_from_r_phi(self):
        """The file holds r phi(r) (here a cubic, which the interpolation
        holds exactly); eam/alloy divides by r."""
        funcs = bench.TableFunctions(small_table())
        for r in (1.0, 2.5, 4.0):
            phi, dphi = funcs.phi(r)
            self.assertAlmostEqual(phi, cubic(r) / r, places=11)
            self.assertAlmostEqual(dphi, (dcubic(r) - cubic(r) / r) / r,
                                   places=10)

    def test_zero_at_cutoff(self):
        funcs = bench.TableFunctions(small_table())
        self.assertEqual(funcs.phi(5.0), (0.0, 0.0))
        self.assertEqual(funcs.rho(5.2), (0.0, 0.0))

    def test_embedding_linear_above_rhomax(self):
        funcs = bench.TableFunctions(small_table())
        f_end, df_end = funcs.embed(funcs.rhomax)
        f, df = funcs.embed(funcs.rhomax + 2.0)
        self.assertEqual(df, df_end)
        self.assertAlmostEqual(f, f_end + 2.0 * df_end, places=12)
        self.assertEqual(funcs.embed2(funcs.rhomax + 2.0)[2], 0.0)
        self.assertAlmostEqual(funcs.embed2(3.0)[2], 1.4 - 0.9, places=8)


class SetflTest(unittest.TestCase):

    def test_round_trip(self):
        table = small_table()
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "t.eam.alloy")
            bench.write_setfl(path, table)
            back = bench.read_setfl(path)
        for key in ("element", "number", "mass", "a0", "lattice", "nrho",
                    "drho", "nr", "dr", "cut"):
            self.assertEqual(getattr(back, key), getattr(table, key), key)
        for key in ("frho", "rhor", "z2r"):
            self.assertEqual(getattr(back, key), getattr(table, key), key)

    def test_lattice_lower_case(self):
        table = small_table()
        table.lattice = "BCC"
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "t.eam.alloy")
            bench.write_setfl(path, table)
            self.assertEqual(bench.read_setfl(path).lattice, "bcc")

    def test_refusals(self):
        with tempfile.TemporaryDirectory() as tmp:
            two = os.path.join(tmp, "two")
            with open(two, "w", encoding="utf-8") as handle:
                handle.write("a\nb\nc\n2 Cu Ni\n10 0.1 10 0.1 1\n"
                             "29 63.5 3.6 fcc\n")
            with self.assertRaisesRegex(bench.BenchmarkError, "2 elements"):
                bench.read_setfl(two)
            short = os.path.join(tmp, "short")
            with open(short, "w", encoding="utf-8") as handle:
                handle.write("a\nb\nc\n1 Cu\n10 0.1 10 0.1 1\n"
                             "29 63.5 3.6 fcc\n1 2 3\n")
            with self.assertRaisesRegex(bench.BenchmarkError, "needs 30"):
                bench.read_setfl(short)
            funcfl = os.path.join(tmp, "funcfl")
            with open(funcfl, "w", encoding="utf-8") as handle:
                handle.write("Cu functions\n29 63.55 3.615 FCC\n"
                             "500 0.05 500 0.01 4.95\n1\n2\n3\n")
            with self.assertRaises(bench.BenchmarkError):
                bench.read_setfl(funcfl)


class LatticeTest(unittest.TestCase):

    def shells(self, lattice, a, rcut):
        dist = bench.neighbour_distances(lattice, a, rcut)
        out = {}
        for d in dist:
            key = round(d, 9)
            out[key] = out.get(key, 0) + 1
        return sorted(out.items())

    def test_fcc(self):
        a = 4.0
        self.assertEqual(self.shells("fcc", a, 4.1),
                         [(round(a / math.sqrt(2), 9), 12), (a, 6)])

    def test_bcc(self):
        a = 3.0
        self.assertEqual(self.shells("bcc", a, 3.1),
                         [(round(a * math.sqrt(3) / 2, 9), 8), (a, 6)])

    def test_hcp_ideal(self):
        """Ideal c/a: twelve nearest neighbours at a, then six at sqrt(2) a."""
        a = 3.0
        self.assertEqual(self.shells("hcp", a, 4.3),
                         [(a, 12), (round(a * math.sqrt(2), 9), 6)])

    def test_volume_per_atom(self):
        self.assertAlmostEqual(bench.volume_per_atom("fcc", 2.0), 2.0)
        self.assertAlmostEqual(bench.volume_per_atom("bcc", 2.0), 4.0)
        self.assertAlmostEqual(bench.volume_per_atom("hcp", 2.0),
                               8.0 / math.sqrt(2))

    def test_unknown_lattice(self):
        with self.assertRaisesRegex(bench.BenchmarkError, "fcc, bcc or hcp"):
            bench.lattice_cell("sc", 1.0)

    def test_region(self):
        """r_min: the nearest neighbour at smin; rho_max: the host density
        of the most compressed lattice for a decreasing rho."""
        funcs = bench.TableFunctions(small_table())
        r_min, rho_max = bench.region(funcs, "fcc", 3.6, 0.75, 1.1, 8)
        self.assertAlmostEqual(r_min, 0.75 * 3.6 / math.sqrt(2))
        dist = bench.neighbour_distances("fcc", 0.75 * 3.6, 5.0)
        self.assertAlmostEqual(rho_max, sum(funcs.rho(d)[0] for d in dist))

    def test_supercell(self):
        lengths, points = bench.lattice_supercell("bcc", 3.0, 5.0)
        self.assertEqual(lengths, [12.0, 12.0, 12.0])
        self.assertEqual(len(points), 2 * 4 ** 3)

    def test_shell_multiplicity(self):
        """fcc: 12, 6, 24, 12 neighbours at a/sqrt(2), a, a sqrt(3/2),
        a sqrt(2); bcc: 8, 6, 12; hcp (ideal): 12, 6, 2, 18."""
        self.assertEqual(bench.shell_multiplicity("fcc", 4.0, 4.1), 12)
        self.assertEqual(bench.shell_multiplicity("fcc", 4.0, 6.0), 24)
        self.assertEqual(bench.shell_multiplicity("bcc", 3.0, 2.7), 8)
        self.assertEqual(bench.shell_multiplicity("bcc", 3.0, 4.3), 12)
        self.assertEqual(bench.shell_multiplicity("hcp", 3.0, 5.4), 18)
        self.assertEqual(bench.shell_multiplicity("fcc", 4.0, 1.0), 1)


def table_data(tables):
    return {"classes": {"smooth": {"force_mev_a": 1.0},
                        "cubic knots": {"force_mev_a": 30.0}},
            "tables": tables}


class TargetTest(unittest.TestCase):
    """The targets of the curves, and the data of the tables: classes,
    limits, scan and liquid-like structures."""

    def test_classes(self):
        for name in ("Al_mm.eam.fs", "Fe_mm.eam.fs", "/x/y/Mg_mm.eam.fs",
                     "Zr_mm.eam.fs"):
            self.assertEqual(bench.table_class(name), "cubic knots", name)
        for name in ("Al_mm.eam.fs", "Fe_mm.eam.fs", "/x/y/Mg_mm.eam.fs"):
            self.assertEqual(bench.targets_of(name)["force_mev_a"], 30.0)
        for name in ("Cu_zhou.eam.alloy", "W_zhou.eam.alloy", "synthetic",
                     "AlFe_mm.eam.fs"):
            self.assertEqual(bench.table_class(name), "smooth", name)
        for name in ("Cu_zhou.eam.alloy", "analytic.eam.alloy",
                     "synthetic.eam.alloy", "Al_zhou.eam.alloy"):
            self.assertEqual(bench.targets_of(name), bench.TARGETS, name)

    def test_entries(self):
        """A table with limits holds them in place of its targets; a table
        the data does not name has the defaults."""
        data = table_data({
            "A.eam.fs": {"class": "cubic knots",
                         "limits": {"force_mev_a": 300.0}, "cause": "c"},
            "B.eam.fs": {"class": "smooth", "scan": [0.9, 1.1],
                         "liquid": False, "cause": "d"}})
        self.assertEqual(bench.targets_of("x/A.eam.fs", data)["force_mev_a"],
                         300.0)
        self.assertEqual(bench.targets_of("A.eam.fs", data)["stress_gpa"],
                         0.01)
        self.assertEqual(bench.targets_of("A.eam.fs", data, limits=False)
                         ["force_mev_a"], 30.0)
        b = bench.table_entry("B.eam.fs", data)
        self.assertEqual((b["scan"], b["liquid"], b["limits"], b["cause"]),
                         ([0.9, 1.1], False, {}, "d"))
        c = bench.table_entry("C.eam.fs", data)
        self.assertEqual((c["class"], c["scan"], c["liquid"], c["cause"]),
                         ("smooth", [0.75, 1.10], True, ""))
        self.assertEqual(bench.targets_of("C.eam.fs", data), bench.TARGETS)

    def test_shipped_data(self):
        """The data of the tables: the eight LAMMPS tables, as the build
        lists them for the acceptance check, and each known limit with its
        cause."""
        data = bench.TABLE_DATA
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                               "CMakeLists.txt"), encoding="utf-8") as h:
            text = h.read()
        listed = text[text.index("foreach(_table"):].split(")")[0].split()[1:]
        self.assertEqual(sorted(listed), sorted(data["tables"]))
        self.assertEqual(data["tables"]["W_zhou.eam.alloy"]["limits"]
                         ["force_mev_a"], 840.0)
        self.assertFalse(bench.table_entry("Al_mm.eam.fs")["liquid"])

    def test_data_refusals(self):
        cases = [
            ({"A": {"class": "round"}}, "the class 'round'"),
            ({"A": {"class": "smooth", "limits": {"force_mev_a": 2.0}}},
             "a cause with limits"),
            ({"A": {"class": "smooth", "cause": "c"}}, "a cause with limits"),
            ({"A": {"class": "smooth", "liquid": False}},
             "a cause with limits"),
            ({"A": {"class": "smooth", "limits": {"force": 2.0},
                    "cause": "c"}}, "not in TARGETS"),
            ({"A": {"class": "smooth", "limit": {}}}, "unknown fields")]
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "tables.json")
            for tables, message in cases:
                with open(path, "w", encoding="utf-8") as handle:
                    json.dump(table_data(tables), handle)
                with self.assertRaisesRegex(bench.BenchmarkError, message):
                    bench.load_table_data(path)

    def test_curve_targets(self):
        """The formulas of the docstring, with the lattice sums of the
        table: Z = 24, the shell at a0 sqrt(3/2) = 4.41 A of fcc a0 = 3.6
        within 5 A; F = the cubic, rho = exp(-r). The targets of the class
        cubic knots: those of the derivatives 30 times larger."""
        funcs = bench.TableFunctions(small_table())
        r_min, rho_low, rho_max = 2.0, 1.0, 6.0
        t = bench.curve_targets(funcs, "fcc", 3.6, r_min, rho_low, rho_max,
                                bench.TARGETS)
        z = 24
        self.assertEqual(t["shell"], z)
        f1 = max(abs(1.4 * q - 0.15 * q * q - 1.2)
                 for q in (rho_low + 5.0 * i / 2000 for i in range(2001)))
        f2 = max(abs(1.4 - 0.3 * q) for q in (rho_low, rho_max))
        r1 = math.exp(-r_min)
        e, f = 1e-4, 1e-3
        self.assertAlmostEqual(t["phi"]["value"], 2 * e / z)
        self.assertAlmostEqual(t["phi"]["derivative"], f / z)
        self.assertAlmostEqual(t["F"]["value"], e)
        self.assertAlmostEqual(t["F"]["derivative"] / (f / (2 * z * r1)),
                               1.0, places=3)
        self.assertAlmostEqual(t["rho"]["derivative"] / (f / (2 * z * f1)),
                               1.0, places=6)
        self.assertAlmostEqual(
            t["rho"]["value"] / min(e / (z * f1), f / (f2 * z * z * r1)),
            1.0, places=3)
        loose = bench.curve_targets(funcs, "fcc", 3.6, r_min, rho_low,
                                    rho_max, bench.targets_of("Fe_mm.eam.fs"))
        self.assertAlmostEqual(loose["phi"]["derivative"],
                               30 * t["phi"]["derivative"])
        self.assertEqual(loose["phi"]["value"], t["phi"]["value"])


class LiquidTest(unittest.TestCase):

    def test_min_distance_and_count(self):
        rng = random.Random(1)
        length, dmin = 10.0, 1.9
        pts = bench.random_structure(100, length, dmin, rng, 10 ** 6)
        self.assertEqual(len(pts), 100)
        for i, p in enumerate(pts):
            for q in pts[:i]:
                d = math.sqrt(sum((p[x] - q[x] - length
                                   * round((p[x] - q[x]) / length)) ** 2
                                  for x in range(3)))
                self.assertGreaterEqual(d, dmin)
            self.assertTrue(all(0.0 <= c < length for c in p))

    def test_same_seed_same_structure(self):
        a = bench.random_structure(50, 9.0, 1.5, random.Random(7), 10 ** 6)
        b = bench.random_structure(50, 9.0, 1.5, random.Random(7), 10 ** 6)
        self.assertEqual(a, b)

    def test_too_dense(self):
        with self.assertRaisesRegex(bench.BenchmarkError, "do not fit"):
            bench.random_structure(100, 5.0, 2.0, random.Random(1), 20000)

    def test_scales(self):
        """The densest structure packs spheres of diameter dmin to the
        packing fraction given; the last one is at smax."""
        dmin = 0.75 * 3.6 / math.sqrt(2)
        scales = bench.liquid_scales("fcc", 3.6, dmin, 1.1, 0.75, 4, 0.3)
        self.assertEqual(len(scales), 4)
        self.assertAlmostEqual(scales[-1], 1.1)
        v = bench.volume_per_atom("fcc", 3.6) * scales[0] ** 3
        self.assertAlmostEqual(math.pi / 6 * dmin ** 3 / v, 0.3)
        self.assertEqual(bench.liquid_scales("fcc", 3.6, 3.0, 1.1, 0.75, 4,
                                             0.3), [1.1])


class MetricTest(unittest.TestCase):

    def test_curve_metrics(self):
        funcs = bench.TableFunctions(small_table())
        rs = [1.0 + 0.01 * i for i in range(300)]
        radial = [(r,) + funcs.phi(r) + funcs.rho(r) for r in rs]
        qs = [0.02 * i for i in range(100)]
        # the potential's F is the table's less F(0): no F error
        f0 = funcs.embed(0.0)[0]
        embed = [(q, funcs.embed(q)[0] - f0, funcs.embed(q)[1]) for q in qs]
        out, f0_ref, f0_pot = bench.curve_metrics(funcs, radial, embed)
        for key in ("phi", "dphi", "rho", "drho", "F", "dF"):
            self.assertLess(out[key]["max"], 1e-12, key)
        self.assertEqual((f0_ref, f0_pot), (f0, 0.0))
        radial[50] = (rs[50], radial[50][1] + 0.25) + radial[50][2:]
        out, _, _ = bench.curve_metrics(funcs, radial, embed)
        self.assertAlmostEqual(out["phi"]["max"], 0.25)
        self.assertAlmostEqual(out["phi"]["rms"], 0.25 / math.sqrt(300))
        self.assertEqual(out["phi"]["at"], rs[50])

    def test_curve_metrics_fitted_range(self):
        """F_fit and dF_fit: the errors of F from rho_low on; an error
        below rho_low counts in F and dF alone."""
        funcs = bench.TableFunctions(small_table())
        radial = [(r,) + funcs.phi(r) + funcs.rho(r) for r in (1.0, 2.0)]
        f0 = funcs.embed(0.0)[0]
        qs = [0.02 * i for i in range(100)]
        embed = [(q, funcs.embed(q)[0] - f0, funcs.embed(q)[1]) for q in qs]
        embed[10] = (qs[10], embed[10][1] + 0.5, embed[10][2] + 0.7)
        embed[60] = (qs[60], embed[60][1] + 0.1, embed[60][2] - 0.2)
        out, _, _ = bench.curve_metrics(funcs, radial, embed, rho_low=1.0)
        self.assertAlmostEqual(out["F"]["max"], 0.5)
        self.assertAlmostEqual(out["dF"]["max"], 0.7)
        self.assertAlmostEqual(out["F_fit"]["max"], 0.1)
        self.assertAlmostEqual(out["dF_fit"]["max"], 0.2)
        self.assertEqual(out["F_fit"]["at"], qs[60])
        ratios = bench.curve_ratios(out, {
            "phi": {"value": 1.0, "derivative": 1.0},
            "rho": {"value": 1.0, "derivative": 1.0},
            "F": {"value": 0.05, "derivative": 0.4}})
        self.assertAlmostEqual(ratios["F"]["value"], 2.0)
        self.assertAlmostEqual(ratios["F"]["derivative"], 0.5)
        self.assertLess(ratios["phi"]["value"], 1e-12)

    def test_check_metrics_isolated_atom(self):
        """Energies relative to the isolated atom: an F(0) of the table
        that the potential does not have is no error."""
        ref = {"a": {"natoms": 10, "energy": -30.0 + 10 * 2.0,
                     "pressure": [1e4, 0, 0, 0, 0, 0], "forces": [0.1] * 30},
               "s": {"natoms": 4, "energy": -12.0 + 4 * 2.0,
                     "pressure": [0] * 6, "forces": [0.0] * 12}}
        pot = {"a": {"natoms": 10, "energy": -30.0 + 10 * 0.0005,
                     "pressure": [1e4 + 50, 0, 0, 0, 0, 0],
                     "forces": [0.1] * 29 + [0.102]},
               "s": {"natoms": 4, "energy": -12.0,
                     "pressure": [0] * 6, "forces": [0.0] * 12}}
        ref["t"], pot["t"] = ref["s"], pot["s"]
        out = bench.check_metrics(ref, pot, 2.0, 0.0, ["a"], ["s", "t"],
                                  [0.8, 1.0])
        self.assertAlmostEqual(out["liquid_energy_mev"]["max"], 0.5)
        self.assertAlmostEqual(out["force_mev_a"]["max"], 2.0)
        self.assertAlmostEqual(out["stress_gpa"]["max"], 0.005)
        self.assertEqual(out["scan_compressed_mev"]["max"], 0.0)
        self.assertEqual(out["scan_ambient_mev"]["max"], 0.0)

    def test_check_metrics_refuses_no_value(self):
        """A set of structures without a value is refused, never 0: a scan
        without an ambient or a compressed point; without liquid-like
        structures their keys are absent."""
        res = {n: {"natoms": 2, "energy": -1.0, "pressure": [0.0] * 6,
                   "forces": [0.0] * 6} for n in ("a", "s", "t")}
        with self.assertRaisesRegex(bench.BenchmarkError,
                                    "no value of scan_ambient_mev"):
            bench.check_metrics(res, res, 0.0, 0.0, ["a"], ["s"], [0.8])
        with self.assertRaisesRegex(bench.BenchmarkError,
                                    "no value of scan_compressed_mev"):
            bench.check_metrics(res, res, 0.0, 0.0, ["a"], ["s"], [1.0])
        out = bench.check_metrics(res, res, 0.0, 0.0, [], ["s", "t"],
                                  [0.8, 1.0])
        self.assertEqual(sorted(out), ["scan_ambient_mev",
                                       "scan_compressed_mev", "scan_mev"])

    def test_markdown(self):
        ok = {"table": "A.eam.alloy", "status": "ok", "lattice": "fcc",
              "fit_seconds": 12.5,
              "curves": {k: {"max": 1e-3} for k in
                         ("phi", "dphi", "rho", "drho", "F", "dF")},
              "check": {k: {"max": 2 * v} for k, v in bench.TARGETS.items()}}
        bad = {"table": "B.eam.fs", "status": "failed",
               "error": "tadah expand failed (exit 1, 3.0 s): no"}
        text = bench.markdown([ok, bad], "T")
        self.assertIn("| A.eam.alloy | fcc | 12.5 | 1.0e-03", text)
        self.assertEqual(text.count(" * |"), 5)
        self.assertIn("| B.eam.fs | - | - |", text)
        self.assertIn("- B.eam.fs: tadah expand failed (exit 1, 3.0 s): no",
                      text)

    def test_markdown_class_force_target(self):
        """A force error of 20 meV/A is above the target of a smooth table
        and within that of a table of cubic knots."""
        check = {k: {"max": 0.5 * v} for k, v in bench.TARGETS.items()}
        check["force_mev_a"] = {"max": 20.0}
        rows = [{"table": name, "status": "ok", "lattice": "bcc",
                 "targets": bench.targets_of(name),
                 "check": check} for name in ("Fe_mm.eam.fs", "W.eam.alloy")]
        text = bench.markdown(rows, "T")
        self.assertEqual(text.count(" * |"), 1)
        self.assertIn("| W.eam.alloy | bcc", text.splitlines()[6])
        self.assertTrue(text.splitlines()[6].endswith(
            "| " + bench.fmt(20.0) + " * | " + bench.fmt(0.005) + " |"))


class ExpandTest(unittest.TestCase):

    def fake_tadah(self, tmp, body):
        path = os.path.join(tmp, "tadah")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write("#!/bin/sh\n" + body)
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        return path

    def test_failure_recorded(self):
        with tempfile.TemporaryDirectory() as tmp:
            tadah = self.fake_tadah(
                tmp, "echo 'tadah expand: the header names no lattice'\n"
                     "exit 1\n")
            with self.assertRaisesRegex(bench.BenchmarkError,
                                        r"exit 1, .* names no lattice"):
                bench.run_expand(tadah, "x.eam.alloy", tmp)

    def test_command_line_and_time(self):
        with tempfile.TemporaryDirectory() as tmp:
            tadah = self.fake_tadah(
                tmp, "printf '%s\\n' \"$@\" > args.txt\ntouch pot.tadah\n")
            pot, seconds = bench.run_expand(tadah, "x.eam.alloy", tmp)
            self.assertEqual(pot, os.path.join(tmp, "pot.tadah"))
            self.assertGreaterEqual(seconds, 0.0)
            with open(os.path.join(tmp, "args.txt"), encoding="utf-8") as h:
                args = h.read().splitlines()
            self.assertEqual(args, ["expand", "--eam",
                                    os.path.abspath("x.eam.alloy"), "-o",
                                    "pot.tadah"])
            bench.run_expand(tadah, "x.eam.alloy", tmp, (0.9, 1.1))
            with open(os.path.join(tmp, "args.txt"), encoding="utf-8") as h:
                args = h.read().splitlines()
            self.assertEqual(args[-3:], ["--scan", "0.90000000000000002",
                                         "1.1000000000000001"])


class LammpsStylesTest(unittest.TestCase):

    def test_missing_style(self):
        with tempfile.TemporaryDirectory() as tmp:
            lmp = os.path.join(tmp, "lmp")
            with open(lmp, "w", encoding="utf-8") as handle:
                handle.write("#!/bin/sh\nprintf '* Pair styles:\\n\\n"
                             "born  eam  lj/cut  tadah\\n\\n"
                             "* Bond styles:\\n\\nharmonic\\n'\n")
            os.chmod(lmp, 0o755)
            self.assertEqual(bench.lammps_pair_styles(lmp),
                             {"born", "eam", "lj/cut", "tadah"})
            with self.assertRaisesRegex(bench.BenchmarkError,
                                        "no pair style eam/alloy"):
                bench.check_lammps(lmp)


class SyntheticTest(unittest.TestCase):

    def test_table_holds_the_functions(self):
        """Between the nodes the table's interpolation is within 1e-9 of
        the synthetic functions (phi, rho), 1e-6 for F."""
        table = bench.synthetic_table()
        funcs = bench.TableFunctions(table)
        phi, rho, embed = bench.synthetic_functions(bench.SYNTHETIC)
        for r in (1.9, 2.3456, 3.0, 4.111):
            self.assertAlmostEqual(funcs.phi(r)[0], phi(r)[0], delta=1e-9)
            self.assertAlmostEqual(funcs.rho(r)[0], rho(r)[0], delta=1e-9)
        for q in (0.5, 2.2222, 4.0):
            self.assertAlmostEqual(funcs.embed(q)[0], embed(q)[0],
                                   delta=1e-6)
        self.assertEqual(embed(0.0)[0], 0.0)

    def test_potential_text(self):
        text = bench.synthetic_potential_text()
        self.assertIn("TYPE2B D2_Knot5 2 0 Cu Cu", text)
        self.assertIn("WEIGHTS 0.5 -0.00050000000000000001 -0.002", text)

    def test_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            table, pot = bench.write_synthetic(tmp)
            self.assertEqual(bench.read_setfl(table).lattice, "fcc")
            self.assertTrue(os.path.isfile(pot))


class SyntheticToleranceTest(unittest.TestCase):
    """The comparisons of check_synthetic.py: results of different
    floating-point arithmetic (a fast-math build) pass, a real change of
    the potential fails."""

    def test_position_one_ulp(self):
        where = 4.220883435776275
        step = 12.0 / 1999
        self.assertTrue(check.same_position(
            math.nextafter(where, 0.0), where, step))
        self.assertTrue(check.same_position(
            where + 1e-13 * where, where, step))

    def test_position_one_sample_off(self):
        where = 4.220883435776275
        step = 12.0 / 1999
        self.assertFalse(check.same_position(where + step, where, step))
        self.assertFalse(check.same_position(where - step, where, step))
        self.assertFalse(check.same_position(where + 0.01 * step, where,
                                             step))

    def test_grid_steps(self):
        self.assertEqual(check.grid_step(1.0, 5.0, 5), 1.0)
        self.assertEqual(check.grid_step(0.0, 12.0, 2000), 12.0 / 1999)

    def test_unchanged_error_rounding(self):
        # the exact potential's error and the same to rounding, then a
        # change as small as one tenth of the exact bound's thousandth
        for key, bound in check.EXACT_CURVES.items():
            want = 0.4 * bound
            self.assertTrue(check.same_unchanged(
                math.nextafter(want, 1.0), want, key))
            self.assertTrue(check.same_unchanged(
                want * (1.0 + 1e-9), want, key))
            self.assertFalse(check.same_unchanged(want + 0.5 * bound, want,
                                                  key))
            self.assertFalse(check.same_unchanged(want * 1.01 + 0.01 * bound,
                                                  want, key))

    def test_unchanged_error_real_change(self):
        # an error of a changed curve (e.g. 1e-3 in phi) is far above
        for key in check.EXACT_CURVES:
            self.assertFalse(check.same_unchanged(1e-3, 1e-12, key))


class ReportTest(unittest.TestCase):

    def test_collect(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name in ("b", "a"):
                os.makedirs(os.path.join(tmp, name))
                with open(os.path.join(tmp, name, "result.json"), "w",
                          encoding="utf-8") as handle:
                    handle.write('{"table": "%s", "status": "ok"}' % name)
            os.makedirs(os.path.join(tmp, "empty"))
            self.assertEqual([r["table"] for r in bench.collect(tmp)],
                             ["a", "b"])


if __name__ == "__main__":
    unittest.main()
