#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The EAM benchmark on its synthetic table (tests of CMakeLists.txt here).

Writes the synthetic table and its exact potential (eam_benchmark.py
synthetic), and three potentials with one known change each, and runs the
benchmark command on the table with each:

* exact: the curve errors are those of LAMMPS's interpolation of the table
  alone (bounds below, about 100 times the errors measured; F' is larger
  near rho = 0, where the interpolation takes a one-sided difference);
* phi: the first pair coefficient larger by DELTA_PHI, so phi differs by
  DELTA_PHI (3 - r)_+^5: the largest phi error is DELTA_PHI (3 - r_min)^5
  at r_min, that of phi' 5 DELTA_PHI (3 - r_min)^4;
* rho: the first density amplitude larger by DELTA_RHO: the largest rho
  error is DELTA_RHO (3.5 - r_min)^5 at r_min, that of rho'
  5 DELTA_RHO (3.5 - r_min)^4;
* F: the last embedding coefficient larger by DELTA_F, so F - F(0) differs
  by DELTA_F (rho - 3)_+^5: the largest F error is DELTA_F (rho_max - 3)^5
  at rho_max, that of F' 5 DELTA_F (rho_max - 3)^4.
In each changed potential the other two functions have the errors of the
exact one.

With --lmp (an lmp with eam/alloy and tadah), the LAMMPS check runs too:
the exact potential matches eam/alloy on every structure to the
interpolation error, and the energy of the phi-changed one on the lattice
scan differs by DELTA_PHI/2 sum_j (3 - r_j)_+^5 per atom, computed here
from the lattice. --lmp= (empty) exits 77 (Skipped), naming what is
missing.
"""

import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import eam_benchmark as bench  # noqa: E402

DELTA_PHI = 1.0e-3
DELTA_RHO = 1.0e-3
DELTA_F = 1.0e-1
# Curve errors of the exact potential: the interpolation of the table.
EXACT_CURVES = {"phi": 1e-10, "dphi": 1e-7, "rho": 1e-11, "drho": 1e-8,
                "F": 1e-4, "dF": 5e-3}
# Check errors of the exact potential (meV/atom, meV/A, GPa).
EXACT_CHECK = 1e-5
# eam_benchmark.py samples each curve at CURVE_POINTS points.
CURVE_POINTS = 2000
# Arithmetic that rounds differently (a native fast-math build) moves the
# position of the largest error by an ulp or so and the error of a curve
# that the change leaves alone by rounding noise. The position of the
# largest error must be the same sample: it agrees within this fraction of
# the grid step (a neighbouring sample is one step away). An unchanged
# curve's error agrees with the exact potential's within a relative
# CLOSE_REL and this fraction of the bound of the exact potential's error
# (a change of the potential gives errors far above that bound).
POSITION_TOL = 1e-3
UNCHANGED_TOL = 1e-3
CLOSE_REL = 1e-6


def run(args, workdir, potential, table):
    out = os.path.join(workdir, os.path.basename(potential) + ".out")
    cmd = [sys.executable, os.path.join(HERE, "eam_benchmark.py"),
           "--curves", args.curves, "--potential", potential, "--out", out,
           table]
    if args.lmp:
        cmd += ["--lmp", args.lmp]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    print(proc.stdout)
    if proc.returncode != 0:
        sys.exit(f"the benchmark failed ({proc.returncode}): "
                 f"{proc.stderr.strip()}")
    with open(os.path.join(out, "results.json"), encoding="utf-8") as handle:
        return json.load(handle)["results"][0]


def close(got, want, rel=CLOSE_REL):
    return abs(got - want) <= rel * abs(want)


def grid_step(lo, hi, n):
    """The step of the n-point grid on [lo, hi] (as eam_curves makes it)."""
    return (hi - lo) / (n - 1)


def same_position(got, want, step):
    """The same sample of the grid, to rounding."""
    return abs(got - want) <= POSITION_TOL * step


def same_unchanged(got, want, key):
    """An error that the change leaves alone, to rounding."""
    return abs(got - want) <= (CLOSE_REL * abs(want)
                               + UNCHANGED_TOL * EXACT_CURVES[key])


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--curves", required=True)
    p.add_argument("--workdir", required=True)
    p.add_argument("--lmp")
    args = p.parse_args()
    if args.lmp is not None and not args.lmp:
        print("Skipped: TADAH_LMP_EAM names no LAMMPS executable with the "
              "pair styles eam/alloy and tadah")
        return 77
    os.makedirs(args.workdir, exist_ok=True)
    table, exact = bench.write_synthetic(args.workdir)
    failures = []
    res = run(args, args.workdir, exact, table)
    for key, bound in EXACT_CURVES.items():
        if not res["curves"][key]["max"] <= bound:
            failures.append(f"exact: {key} error {res['curves'][key]['max']}"
                            f" above {bound}")
    r_min, rho_max = res["r_min"], res["rho_max"]

    # (function, index of the coefficient, change, where the largest error
    # is, the distance from the knot there)
    mu_phi = bench.SYNTHETIC["phi"][0][0]
    mu_rho = bench.SYNTHETIC["rho"][0][0]
    mu_f = bench.SYNTHETIC["F"][0][-1]
    r_step = grid_step(r_min, bench.SYNTHETIC["cut"], CURVE_POINTS)
    rho_step = grid_step(0.0, rho_max, CURVE_POINTS)
    changes = [("phi", 0, DELTA_PHI, r_min, mu_phi - r_min, r_step),
               ("rho", 0, DELTA_RHO, r_min, mu_rho - r_min, r_step),
               ("F", -1, DELTA_F, rho_max, rho_max - mu_f, rho_step)]
    changed = {}
    for func, index, delta, where, t, step in changes:
        spec = dict(bench.SYNTHETIC)
        centres, coeffs = spec[func]
        coeffs = list(coeffs)
        coeffs[index] += delta
        spec[func] = (centres, coeffs)
        path = os.path.join(args.workdir, f"changed_{func}.tadah")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(bench.synthetic_potential_text(spec))
        ch = run(args, args.workdir, path, table)
        changed[func] = ch
        got = ch["curves"]
        deriv = "d" + func
        want, want_d = delta * t ** 5, 5.0 * delta * t ** 4
        if (not close(got[func]["max"], want)
                or not same_position(got[func]["at"], where, step)):
            failures.append(f"{func} changed: {func} error {got[func]['max']}"
                            f" at {got[func]['at']}, expected {want} at "
                            f"{where}")
        if not close(got[deriv]["max"], want_d):
            failures.append(f"{func} changed: {func}' error "
                            f"{got[deriv]['max']}, expected {want_d}")
        for key in ("phi", "dphi", "rho", "drho", "F", "dF"):
            if key in (func, deriv):
                continue
            if not same_unchanged(got[key]["max"], res["curves"][key]["max"],
                                  key):
                failures.append(f"{func} changed: {key} error "
                                f"{got[key]['max']} differs from the exact "
                                f"potential's {res['curves'][key]['max']}")

    if args.lmp:
        for key in ("liquid_energy_mev", "force_mev_a", "stress_gpa",
                    "scan_ambient_mev", "scan_compressed_mev"):
            if not res["check"][key]["max"] <= EXACT_CHECK:
                failures.append(f"exact: {key} {res['check'][key]['max']} "
                                f"above {EXACT_CHECK}")
        if res["liquid"]["min_distance"] < r_min:
            failures.append("liquid: atoms closer than r_min")
        ch = changed["phi"]
        for s, got_mev in zip(ch["check"]["scan_s"], ch["check"]["scan_mev"]):
            dist = bench.neighbour_distances(
                bench.SYNTHETIC["lattice"], s * bench.SYNTHETIC["a0"],
                bench.SYNTHETIC["cut"])
            want = 1000.0 * 0.5 * DELTA_PHI * sum(
                (mu_phi - d) ** 5 for d in dist if d < mu_phi)
            if abs(got_mev - want) > 1e-6 + 1e-6 * abs(want):
                failures.append(f"phi changed: scan energy at a/a0 = {s:.4f} "
                                f"differs by {got_mev} meV/atom, expected "
                                f"{want}")
        if not ch["check"]["force_mev_a"]["max"] > 1000.0 * EXACT_CHECK:
            failures.append("phi changed: the forces match those of the "
                            "table")

    for line in failures:
        print("FAIL", line)
    print("checked: the exact potential and those with phi, rho and F "
          "changed"
          + (", with the LAMMPS check" if args.lmp else ", curves only"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
