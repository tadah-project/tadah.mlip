#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The acceptance check of `tadah expand` on one table.

Runs `tadah expand` on the table with its defaults and the scan of the
table's data (eam_benchmark.py, benchmark_tables.json), and holds the
potential to each criterion; prints PASS or MISS for each, and info for
what is reported and decides nothing, writes them to
DIR/<table>/acceptance.json, and exits 0 when every criterion passes, 1
when one misses:

* time: the run of `tadah expand` takes less than TIME_LIMIT_S;
* check: the energies of the benchmark's lattice scan, and the energies,
  forces and stresses of its liquid-like structures (unless the table's
  data gives the lattice scan alone), against pair_style eam/alloy on the
  table, within the benchmark's targets of the table: TARGETS, the force
  target of its class, and the limits of a table with a known limit (info:
  their cause);
* outside: the functions as pair_style tadah evaluates them (eam_curves)
  outside the fitted range: below r_min phi falls with r and is convex, rho
  is non-negative and monotone; F and F' are finite from 0 to
  F_OUTSIDE_FACTOR rho_max;
* maxbasis: the size each function takes at each MAXBASIS of MAXBASIS_SWEEP
  (eam_ladder) keeps the rule of MAXBASIS: no more than MAXBASIS functions;
  once a function meets its targets (its measure M at most 1), it meets
  them at every larger MAXBASIS; while no size meets either of its targets,
  a larger MAXBASIS never gives a larger M;
* reference: the basis and the coefficients of the potential are those of
  the reference file (expand_reference.json): the same number of functions,
  centres and scales within BASIS_TOL of their largest magnitude, and each
  coefficient within COEFF_TOL of the largest magnitude of the reference's;
* curves (info): the largest error of the value and of the derivative of
  phi, rho and F on its fitted range, against the targets of the curves of
  the benchmark (its docstring says how they are made).

TABLE is a setfl file, or `synthetic` (the benchmark's synthetic table:
fcc, quintic knots) or `analytic` (a smooth bcc table of analytic
functions), which are written into DIR. With --lmp= (empty) the check is
left out: the other criteria are held, and when they pass the exit status
is 77 (Skipped), naming what is missing.

  acceptance.py --tadah T --curves C --ladder L --lmp LMP
      --reference expand_reference.json --workdir DIR TABLE
  acceptance.py ... --write-reference FILE TABLE   # add the table's entry
  acceptance.py report DIR                         # the table of DIR/*/

The Python standard library is all the script uses.
"""

import argparse
import hashlib
import json
import math
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import eam_benchmark as bench  # noqa: E402

TIME_LIMIT_S = 10.0
MAXBASIS_SWEEP = (8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512,
                  768, 1024)
COEFF_TOL = 1e-10
BASIS_TOL = 1e-12
OUTSIDE_POINTS = 2001
F_OUTSIDE_FACTOR = 3.0
FUNCTIONS = ("phi", "rho", "F")
REFERENCE_ABOUT = (
    "The potentials of tadah expand at its defaults, by table (its sha256): "
    "for phi, rho and F the number of Blip5 functions n, the first centre, "
    "the spacing h of the centres, the scale and the coefficients c (13 "
    "digits), written by a build without TADAH_MARCH_NATIVE and "
    "TADAH_ENABLE_FAST_MATH with acceptance.py --write-reference. Every "
    "build must give them within the tolerances of acceptance.py.")
CHECK_KEYS = ("scan_ambient_mev", "scan_compressed_mev", "liquid_energy_mev",
              "force_mev_a", "stress_gpa")
LIQUID_KEYS = ("liquid_energy_mev", "force_mev_a", "stress_gpa")


# ---------------------------------------------------------------------------
# The synthetic tables
# ---------------------------------------------------------------------------

ANALYTIC_CUT = 5.0


def analytic_table():
    """A smooth single-element bcc "Ta" table: rho = 10 (1 - r/rc)^4,
    phi = (1 - r/rc)^3 ((2.4/r)^8 - 0.3) (phi(1) below r = 1 A, far below
    the fitted range), F = 8 - 2 sqrt(rho + 16), rc = 5 A, 2000 points,
    rho up to 30. Only + - * / and sqrt: every machine writes the same."""
    rc, n = ANALYTIC_CUT, 2000

    def rho(r):
        if r >= rc:
            return 0.0
        u = 1.0 - r / rc
        return 10.0 * (u * u) * (u * u)

    def phi(r):
        if r >= rc:
            return 0.0
        r = max(r, 1.0)
        u = 1.0 - r / rc
        s2 = (2.4 / r) * (2.4 / r)
        s4 = s2 * s2
        return u * u * u * (s4 * s4 - 0.3)

    dr, drho = rc / (n - 1), 30.0 / (n - 1)
    return bench.Setfl(
        "Ta", 180.95, 3.3, "bcc", n, drho, n, dr, rc,
        [8.0 - 2.0 * math.sqrt(i * drho + 16.0) for i in range(n)],
        [rho(i * dr) for i in range(n)],
        [i * dr * phi(i * dr) for i in range(n)],
        ("analytic table of the acceptance check of tadah expand",
         "phi, rho and F of tests/eam_benchmark/acceptance.py",
         "not a physical potential"), 73)


def prepare_table(name, workdir):
    """The path of the table TABLE names (a synthetic one written)."""
    if name == "synthetic":
        return bench.write_synthetic(os.path.join(workdir, "tables"))[0]
    if name == "analytic":
        os.makedirs(os.path.join(workdir, "tables"), exist_ok=True)
        path = os.path.join(workdir, "tables", "analytic.eam.alloy")
        bench.write_setfl(path, analytic_table())
        return path
    return name


def sha256(path):
    with open(path, "rb") as handle:
        return hashlib.sha256(handle.read()).hexdigest()


# ---------------------------------------------------------------------------
# The potential's basis and coefficients
# ---------------------------------------------------------------------------

def parse_potential(text):
    """phi, rho and F of a potential of tadah expand: for each, the centres
    and scales of its Blip5 functions and its coefficients."""
    top, block, sub = {}, {}, None
    in_descriptor = False
    for line in text.splitlines():
        words = line.split()
        if not words or words[0].startswith("#"):
            continue
        key = words[0]
        if key == "DESCRIPTOR":
            in_descriptor = True
        elif key == "ENDDESCRIPTOR":
            in_descriptor = False
        elif in_descriptor and key in ("DENSITY", "EMBEDDING"):
            sub = key
        elif in_descriptor and key in ("ENDDENSITY", "ENDEMBEDDING"):
            sub = None
        elif in_descriptor and sub:
            block[(sub, key)] = words[1:]
        elif not in_descriptor:
            top[key] = words[1:]

    def floats(words):
        return [float(w) for w in words]

    try:
        n_phi = int(top["TYPE2B"][1])
        weights = floats(top["WEIGHTS"])
        out = {
            "phi": {"centres": floats(top["CGRID2B"]),
                    "scales": floats(top["SGRID2B"]),
                    "c": weights[:n_phi]},
            "rho": {"centres": floats(block[("DENSITY", "CENTRES")]),
                    "scales": floats(block[("DENSITY", "ETA")]),
                    "c": floats(block[("DENSITY", "AMPLITUDES")])},
            "F": {"centres": floats(block[("EMBEDDING", "CENTRES")]),
                  "scales": floats(block[("EMBEDDING", "ETA")]),
                  "c": weights[n_phi:]},
        }
    except (KeyError, IndexError, ValueError) as err:
        raise bench.BenchmarkError(
            f"not a potential of tadah expand ({err!r} missing or "
            "unreadable)") from None
    for func, f in out.items():
        if not len(f["centres"]) == len(f["scales"]) == len(f["c"]) > 0:
            raise bench.BenchmarkError(
                f"the potential's {func} has {len(f['centres'])} centres, "
                f"{len(f['scales'])} scales and {len(f['c'])} coefficients")
    return out


def reference_entry(expansion, table_sha):
    """The entry of a table in the reference file: for each function its
    size, first centre, spacing, scale and coefficients (13 digits)."""
    entry = {"sha256": table_sha}
    for func in FUNCTIONS:
        f = expansion[func]
        n = len(f["c"])
        entry[func] = {
            "n": n,
            "centre0": f["centres"][0],
            "h": (f["centres"][-1] - f["centres"][0]) / (n - 1),
            "scale": f["scales"][0],
            "c": [float(f"{x:.12e}") for x in f["c"]],
        }
    return entry


def write_reference(path, tables):
    """The reference file of the entries `tables` (by table name), sorted,
    one line per function."""
    names = sorted(tables)
    lines = ["{", f' "about": {json.dumps(REFERENCE_ABOUT)},',
             ' "tables": {']
    for i, name in enumerate(names):
        entry = tables[name]
        lines += [f"  {json.dumps(name)}: {{",
                  f'   "sha256": {json.dumps(entry["sha256"])},']
        for j, func in enumerate(FUNCTIONS):
            lines.append(f"   {json.dumps(func)}: "
                         + json.dumps(entry[func], separators=(",", ":"))
                         + ("," if j < len(FUNCTIONS) - 1 else ""))
        lines.append("  }" + ("," if i < len(names) - 1 else ""))
    lines += [" }", "}"]
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")


def compare_reference(expansion, ref):
    """The differences of the potential's basis and coefficients from the
    reference entry beyond the tolerances (an empty list: the same)."""
    out = []
    for func in FUNCTIONS:
        f, r = expansion[func], ref[func]
        n = len(f["c"])
        if n != r["n"]:
            out.append(f"{func}: {n} functions, the reference {r['n']}")
            continue
        want = [r["centre0"] + k * r["h"] for k in range(n)]
        scale = max(abs(x) for x in want)
        worst = max(abs(a - b) for a, b in zip(f["centres"], want))
        if worst > BASIS_TOL * scale:
            out.append(f"{func}: centres differ by up to {worst:.3g}")
        worst = max(abs(s - r["scale"]) for s in f["scales"])
        if worst > BASIS_TOL * abs(r["scale"]):
            out.append(f"{func}: scales differ by up to {worst:.3g}")
        cmax = max(abs(x) for x in r["c"])
        k = max(range(n), key=lambda i: abs(f["c"][i] - r["c"][i]))
        diff = abs(f["c"][k] - r["c"][k])
        if diff > COEFF_TOL * cmax:
            out.append(f"{func}: coefficient {k} differs by {diff:.3g}, "
                       f"{diff / cmax:.3g} of the largest |c|")
    return out


# ---------------------------------------------------------------------------
# Outside the fitted range
# ---------------------------------------------------------------------------

def outside_checks(radial, embed):
    """The checks of the shape outside the fitted range: `radial` the rows
    (r, phi, phi', rho, rho') from 0 to r_min, `embed` the rows (rho, F, F')
    from 0 up. A list of (what, held)."""
    dphi = [row[2] for row in radial]
    rho = [row[3] for row in radial]
    drho = [row[4] for row in radial]
    finite = all(math.isfinite(x) for row in embed for x in row[1:])
    finite_r = all(math.isfinite(x) for row in radial for x in row[1:])
    falls = finite_r and all(d < 0.0 for d in dphi)
    convex = finite_r and all(b >= a for a, b in zip(dphi, dphi[1:]))
    signs = {(d > 0.0) - (d < 0.0) for d in drho} - {0}
    return [
        ("phi falls with r below r_min", falls),
        ("phi is convex below r_min", convex),
        ("rho >= 0 below r_min", finite_r and all(x >= 0.0 for x in rho)),
        ("rho is monotone below r_min", finite_r and len(signs) <= 1),
        (f"F and F' are finite from 0 to {F_OUTSIDE_FACTOR:g} rho_max",
         finite),
    ]


# ---------------------------------------------------------------------------
# The rule of MAXBASIS
# ---------------------------------------------------------------------------

def run_ladder(tool, table, scan, sweep=MAXBASIS_SWEEP):
    """The rows of eam_ladder for the scan `scan` (smallest and largest
    a/a0) and each MAXBASIS of `sweep`."""
    proc = subprocess.run([tool, table, f"{scan[0]:.17g}", f"{scan[1]:.17g}"]
                          + [str(m) for m in sweep],
                          capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise bench.BenchmarkError("eam_ladder failed: "
                                   + (proc.stderr.strip()
                                      or proc.stdout.strip()))
    rows = []
    for line in proc.stdout.splitlines():
        w = line.split()
        if len(w) == 11 and w[0] == "ladder":
            rows.append({"maxbasis": int(w[1]), "func": w[2], "n": int(w[3]),
                         "value_ratio": float(w[4]) / float(w[5]),
                         "derivative_ratio": float(w[6]) / float(w[7]),
                         "value_met": w[8] == "1",
                         "derivative_met": w[9] == "1", "M": float(w[10])})
    if len(rows) != len(FUNCTIONS) * len(sweep):
        raise bench.BenchmarkError("eam_ladder printed an incomplete table")
    return rows


def maxbasis_rule(rows):
    """The breaches of the rule of MAXBASIS in the rows of eam_ladder (an
    empty list: none)."""
    out = []
    for func in FUNCTIONS:
        seq = sorted((r for r in rows if r["func"] == func),
                     key=lambda r: r["maxbasis"])
        met, last = None, None
        for r in seq:
            m = r["maxbasis"]
            if r["n"] > m:
                out.append(f"{func}: {r['n']} functions at MAXBASIS {m}")
            if met is not None and r["M"] > 1.0:
                out.append(f"{func}: meets its targets at MAXBASIS {met}, "
                           f"misses them at {m} (M = {r['M']:.4g})")
            if met is None and r["M"] <= 1.0:
                met = m
            none = not r["value_met"] and not r["derivative_met"]
            if none and last is not None and r["M"] > last["M"]:
                out.append(f"{func}: no size meets a target; M grows from "
                           f"{last['M']:.4g} at MAXBASIS {last['maxbasis']}"
                           f" to {r['M']:.4g} at {m}")
            last = r
    return out


# ---------------------------------------------------------------------------
# One table
# ---------------------------------------------------------------------------

def bench_args(args, table):
    """The arguments of the benchmark for the table: its scan and whether
    its liquid-like structures are placed, from the data of the tables."""
    entry = bench.table_entry(table)
    argv = ["--out", args.workdir, "--curves", args.curves, "--tadah",
            args.tadah, "--expand", "--smin", f"{entry['scan'][0]:.17g}",
            "--smax", f"{entry['scan'][1]:.17g}", table]
    if args.lmp:
        argv += ["--lmp", args.lmp]
    if not entry["liquid"]:
        argv.append("--no-liquid")
    return bench.parse_args(argv)


def check_criteria(res, entry):
    """The criteria of the check: (criterion, passed, detail); passed None
    for a key the table's data leaves out (the lattice scan alone)."""
    out = []
    targets, check = res["targets"], res["check"]
    for key in CHECK_KEYS:
        if key in check:
            value = check[key]["max"]
            kind = "limit" if key in entry["limits"] else "target"
            out.append((f"check {key}", value <= targets[key],
                        f"{value:.3g} ({kind} {targets[key]:g})"))
        elif not entry["liquid"] and key in LIQUID_KEYS:
            out.append((f"check {key}", None,
                        "not measured: the lattice scan alone"))
        else:
            out.append((f"check {key}", False, "not measured"))
    return out


def accept(args, table):
    """The criteria of the table: a list of (criterion, passed, detail),
    passed None for a value that is reported and decides nothing, and the
    benchmark's result. Without --lmp, the criteria of the check are left
    out."""
    entry = bench.table_entry(table)
    res = bench.benchmark_table(table, bench_args(args, table))
    if res["status"] != "ok":
        return [("benchmark", False, res["error"])], res
    out = []
    seconds = res["fit_seconds"]
    out.append(("time", seconds < TIME_LIMIT_S,
                f"{seconds:.2f} s (limit {TIME_LIMIT_S:g} s)"))

    if args.lmp:
        out += check_criteria(res, entry)
    if entry["cause"]:
        out.append(("limits", None, entry["cause"]))

    for func in FUNCTIONS:
        ratio = res["curve_ratios"][func]
        out.append((f"curves {func}", None,
                    f"error / target: value {ratio['value']:.3g}, "
                    f"derivative {ratio['derivative']:.3g}"))

    workdir = os.path.dirname(res["potential"])
    element = bench.read_setfl(table).element
    radial, embed, _ = bench.potential_curves(
        args.curves, res["potential"], element, 0.0, res["r_min"],
        OUTSIDE_POINTS, F_OUTSIDE_FACTOR * res["rho_max"], OUTSIDE_POINTS)
    for what, held in outside_checks(radial, embed):
        out.append((f"outside: {what}", held, ""))

    rows = run_ladder(args.ladder, table, entry["scan"])
    with open(os.path.join(workdir, "ladder.json"), "w",
              encoding="utf-8") as handle:
        json.dump(rows, handle, indent=1)
    breaches = maxbasis_rule(rows)
    sizes = {f: [r["n"] for r in rows if r["func"] == f] for f in FUNCTIONS}
    out.append(("maxbasis", not breaches,
                "; ".join(breaches) if breaches else
                "sizes at MAXBASIS " + "/".join(str(m) for m in
                                                 MAXBASIS_SWEEP) + ": "
                + ", ".join(f"{f} " + "/".join(map(str, sizes[f]))
                            for f in FUNCTIONS)))

    with open(res["potential"], encoding="utf-8") as handle:
        expansion = parse_potential(handle.read())
    res["sizes"] = {f: len(expansion[f]["c"]) for f in FUNCTIONS}
    table_sha = sha256(table)
    name = os.path.basename(table)
    if args.write_reference:
        tables = {}
        if os.path.exists(args.write_reference):
            with open(args.write_reference, encoding="utf-8") as handle:
                tables = json.load(handle)["tables"]
        tables[name] = reference_entry(expansion, table_sha)
        write_reference(args.write_reference, tables)
    with open(args.reference, encoding="utf-8") as handle:
        ref = json.load(handle)["tables"].get(name)
    if ref is None:
        out.append(("reference", False,
                    f"{name} has no entry in {args.reference}"))
    else:
        diffs = compare_reference(expansion, ref)
        if diffs and ref["sha256"] != table_sha:
            diffs.append(f"{name} is not the table of the reference "
                         "(another sha256)")
        out.append(("reference", not diffs, "; ".join(diffs) if diffs else
                    f"within {COEFF_TOL:g} of the largest |c|"))
    return out, res


# ---------------------------------------------------------------------------
# The report of several tables
# ---------------------------------------------------------------------------

def report(directory):
    """A Markdown table of DIR/*/acceptance.json: one row per table, one
    column per group of criteria that decide (the misses named), the
    largest error / target of each curve, and the keys held to limits."""
    groups = ("time", "check", "outside", "maxbasis", "reference")
    lines = ["| table | class | n (phi, rho, F) | " + " | ".join(groups)
             + " | curves (largest error / target) | limits |",
             "|" + "---|" * (len(groups) + 5)]
    for entry in sorted(os.listdir(directory)):
        path = os.path.join(directory, entry, "acceptance.json")
        if not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8") as handle:
            acc = json.load(handle)
        criteria = acc["criteria"]
        cells = []
        for g in groups:
            items = [c for c in criteria
                     if c[0].split(":")[0].split(" ")[0] == g
                     and c[1] is not None]
            missed = [c[0][len(g):].strip(" :") or g for c in items
                      if not c[1]]
            cells.append("pass" if items and not missed else
                         "MISS " + ", ".join(missed) if items else "-")
        curves = []
        for c in criteria:
            if c[0].startswith("curves "):
                worst = max(float(w.strip(",")) for w in c[2].split()
                            if w[0].isdigit())
                curves.append(f"{c[0][7:]} {worst:.2g}")
        limits = [c[0][6:] for c in criteria if c[0].startswith("check ")
                  and "(limit " in c[2]]
        sizes = acc.get("sizes")
        lines.append(f"| {acc['table']} | {acc.get('class', '-')} | "
                     + (", ".join(str(sizes[f]) for f in FUNCTIONS)
                        if sizes else "-")
                     + " | " + " | ".join(cells) + " | "
                     + (", ".join(curves) or "-") + " | "
                     + (", ".join(limits) or "-") + " |")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------

def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] == "report":
        if len(argv) != 2:
            print("usage: acceptance.py report DIR", file=sys.stderr)
            return 2
        sys.stdout.write(report(argv[1]))
        return 0
    p = argparse.ArgumentParser(prog="acceptance.py")
    p.add_argument("table", metavar="TABLE",
                   help="a setfl table, synthetic or analytic")
    p.add_argument("--tadah", required=True)
    p.add_argument("--curves", required=True)
    p.add_argument("--ladder", required=True)
    p.add_argument("--lmp", required=True,
                   help="the LAMMPS executable of the check; empty: none")
    p.add_argument("--reference", required=True)
    p.add_argument("--workdir", required=True)
    p.add_argument("--write-reference", metavar="FILE",
                   help="add the table's entry to FILE first")
    args = p.parse_args(argv)
    for key in ("tadah", "curves", "ladder", "lmp"):
        if key == "lmp" and not args.lmp:
            continue
        found = shutil.which(getattr(args, key))
        if not found:
            print(f"acceptance: --{key} {getattr(args, key)} is not an "
                  "executable program", file=sys.stderr)
            return 2
        setattr(args, key, os.path.abspath(found))
    if args.lmp:
        try:
            bench.check_lammps(args.lmp)
        except bench.BenchmarkError as err:
            print(f"acceptance: {err}", file=sys.stderr)
            return 2
    args.workdir = os.path.abspath(args.workdir)
    os.makedirs(args.workdir, exist_ok=True)
    table = prepare_table(args.table, args.workdir)
    if not os.path.isfile(table):
        print(f"acceptance: {table} is not a file", file=sys.stderr)
        return 2
    try:
        criteria, res = accept(args, table)
    except bench.BenchmarkError as err:
        criteria, res = [("acceptance", False, str(err))], {}
    name = os.path.basename(table)
    for what, passed, detail in criteria:
        word = "info" if passed is None else "PASS" if passed else "MISS"
        print(f"{word:4}  {what}" + (f": {detail}" if detail else ""))
    stem = name.replace(".", "_")
    os.makedirs(os.path.join(args.workdir, stem), exist_ok=True)
    with open(os.path.join(args.workdir, stem, "acceptance.json"), "w",
              encoding="utf-8") as handle:
        json.dump({"table": name, "class": res.get("class"),
                   "sizes": res.get("sizes"),
                   "criteria": criteria}, handle, indent=1)
    decided = [c for c in criteria if c[1] is not None]
    missed = [c[0] for c in decided if not c[1]]
    print(f"{name}: " + ("every criterion passes" if not missed else
                         f"{len(missed)} of {len(decided)} criteria miss"))
    if missed:
        return 1
    if not args.lmp:
        print("Skipped: the check against pair_style eam/alloy; "
              "TADAH_LMP_EAM names no LAMMPS executable with the pair styles "
              "eam/alloy and tadah")
        return 77
    return 0


if __name__ == "__main__":
    sys.exit(main())
