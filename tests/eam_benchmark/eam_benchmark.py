#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The EAM benchmark: how well a Tadah! potential reproduces a tabulated EAM.

For each single-element setfl table (eam/alloy or eam/fs) and a Tadah!
potential of it, the benchmark measures:

* the curves: the error of phi(r), rho(r) and F(rho) and of their first
  derivatives, phi and rho on [r_min, rcut], F on [0, rho_max]. The table's
  functions are LAMMPS's interpolation of it (PairEAM::interpolate); the
  potential's are those pair_style tadah evaluates (the program eam_curves).
  r_min is the nearest-neighbour distance of the header's lattice at
  a/a0 = smin, rho_max the largest host density of the lattice scan
  a/a0 = smin..smax (defaults 0.75 and 1.10). F is compared as F(rho) - F(0);
* the check: energies, forces and stresses of random liquid-like structures
  (atoms at random in a periodic cubic box, no two closer than r_min, at
  several densities) and the energies of the lattice scan, from LAMMPS with
  pair_style eam/alloy on the table and pair_style tadah on the potential.
  Energies are taken relative to the isolated atom (E - N F(0)), so that a
  potential whose embedding is zero at rho = 0 compares with any table;
* the run time of the command that made the potential, when the benchmark
  runs it (--expand).

The targets. The largest errors of the check are held to TARGETS, changed
for a table by the data of the benchmark's tables (TABLE_DATA, read from
benchmark_tables.json): the class of the table, whose force target
replaces that of TARGETS (the class "cubic knots": tables whose functions
are cubic splines through a few knots, whose phi'' jumps at the knots, which
a uniform basis follows slowly), and for a table with a known limit its
cause, the limits that replace the targets of the errors it misses, its
scan and whether the liquid-like structures are placed. A table the data
does not name is of the class "smooth", with the default scan and the
liquid-like structures.

The curves have a target for the value and one for the derivative of each
function on its fitted range: phi and rho on [r_min, rcut], F on
[rho_low, rho_max], rho_low half the host density of the lattice at
a/a0 = smax (below it `tadah expand` replaces F by a quadratic). They are
the targets of the energy (the ambient scan's) and of the force of the
table's class (not its limits) turned into targets of each function through
lattice sums, as `tadah expand` turns its TOLERANCE into them: with Z the
largest multiplicity of a neighbour shell of the crystal at a0 within rcut,
F1 and F2 the largest |F'| and |F''| on [rho_low, rho_max] and R1 the
largest |rho'| on [r_min, rcut], phi: 2E/Z and Fo/Z; rho: min(E/(Z F1),
Fo/(F2 Z^2 R1)) and Fo/(2 Z F1); F: E and Fo/(2 Z R1) (E the energy target
in eV/atom, Fo the force target in eV/A). They assume that every error
adds up over the neighbours of an atom, so they are strict: a potential
can meet the targets of the check while a function misses its own.

One command, one table per run or several:

  eam_benchmark.py --curves BUILD/tests/eam_benchmark/eam_curves \\
      --lmp LMP --tadah BUILD/tadah --expand --out DIR TABLE...
  eam_benchmark.py --curves ... --lmp LMP --potential pot.tadah --out DIR TABLE
  eam_benchmark.py synthetic DIR      # the synthetic table and its potential
  eam_benchmark.py report DIR [TITLE] # the table of DIR/*/result.json

--expand runs `tadah expand` on each table first, with its defaults and the
scan of --smin and --smax, and records its run time and, when it fails, the
failure. Without --lmp the check is not run and the results say so; with
--no-liquid it has the lattice scan alone. The results are written to DIR/results.json and as a
Markdown table to DIR/results.md and to standard output, and those of each
table to DIR/<table>/result.json: `report` makes the table of tables run
one at a time (in parallel) into the same DIR.

The LAMMPS executable must list the pair styles eam/alloy (package MANYBODY)
and tadah (ML-TADAH). Every run is serial and needs no network. The Python
standard library is all the script uses.
"""

import argparse
import json
import math
import os
import random
import shutil
import subprocess
import sys
import time

BAR_TO_GPA = 1.0e-4

# Targets of the check, the largest error a potential may have against the
# table: energy per atom in meV/atom on the lattice scan at ambient
# (a/a0 >= AMBIENT_SMIN) and compressed scales, and on the liquid-like
# structures; force components in meV/A; stress components in GPa.
AMBIENT_SMIN = 0.95
TARGETS = {
    "scan_ambient_mev": 0.1,
    "scan_compressed_mev": 1.0,
    "liquid_energy_mev": 1.0,
    "force_mev_a": 1.0,
    "stress_gpa": 0.01,
}

LATTICES = ("fcc", "bcc", "hcp")
SMIN, SMAX = 0.75, 1.10   # the default scan, that of tadah expand


class BenchmarkError(Exception):
    """A failure the benchmark reports for one table."""


def load_table_data(path):
    """The data of the benchmark's tables (benchmark_tables.json): the
    classes, each with its force target, and the tables by file name."""
    with open(path, encoding="utf-8") as handle:
        data = json.load(handle)
    allowed = {"class", "limits", "cause", "scan", "liquid"}
    for name, entry in data["tables"].items():
        if set(entry) - allowed:
            raise BenchmarkError(f"{path}: {name}: unknown fields "
                                 f"{sorted(set(entry) - allowed)}")
        if entry["class"] not in data["classes"]:
            raise BenchmarkError(f"{path}: {name} has the class "
                                 f"'{entry['class']}', which is not listed")
        if set(entry.get("limits", {})) - set(TARGETS):
            raise BenchmarkError(f"{path}: {name}: limits of keys that are "
                                 "not in TARGETS")
        changed = (entry.get("limits") or entry.get("liquid") is False
                   or entry.get("scan", [SMIN, SMAX]) != [SMIN, SMAX])
        if bool(changed) != bool(entry.get("cause")):
            raise BenchmarkError(f"{path}: {name}: a cause with limits, a "
                                 "scan or the lattice scan alone, and "
                                 "neither without")
    return data


TABLE_DATA = load_table_data(
    os.path.join(os.path.dirname(os.path.abspath(__file__)),
                 "benchmark_tables.json"))


def table_entry(name, data=None):
    """The entry of the table of file name `name` (its base name) in the
    data of the tables: class "smooth", the default scan and the
    liquid-like structures for a table the data does not name."""
    data = TABLE_DATA if data is None else data
    entry = {"class": "smooth", "scan": [SMIN, SMAX], "liquid": True,
             "limits": {}, "cause": ""}
    entry.update(data["tables"].get(os.path.basename(name), {}))
    return entry


def table_class(name, data=None):
    """The class of the table of file name `name`."""
    return table_entry(name, data)["class"]


def targets_of(name, data=None, limits=True):
    """The targets of the check for the table of file name `name`: TARGETS,
    the force target of its class, and its limits (with `limits`)."""
    data = TABLE_DATA if data is None else data
    entry = table_entry(name, data)
    out = dict(TARGETS)
    out.update(data["classes"][entry["class"]])
    if limits:
        out.update(entry["limits"])
    return out


# ---------------------------------------------------------------------------
# setfl tables and LAMMPS's interpolation of them
# ---------------------------------------------------------------------------

class Setfl:
    """A single-element setfl table (eam/alloy or eam/fs layout)."""

    def __init__(self, element, mass, a0, lattice, nrho, drho, nr, dr, cut,
                 frho, rhor, z2r, comments=("", "", ""), number=0):
        self.element = element
        self.number = number
        self.mass = mass
        self.a0 = a0
        self.lattice = lattice
        self.nrho = nrho
        self.drho = drho
        self.nr = nr
        self.dr = dr
        self.cut = cut
        self.frho = frho
        self.rhor = rhor
        self.z2r = z2r            # r * phi(r), as the file holds it
        self.comments = comments


def read_setfl(path):
    """Reads a single-element setfl file; refuses anything else."""
    with open(path, encoding="utf-8", errors="replace") as handle:
        lines = handle.read().splitlines()
    if len(lines) < 6:
        raise BenchmarkError(f"{path}: not a setfl file (fewer than 6 lines)")
    words = lines[3].split()
    try:
        count = int(words[0])
    except (IndexError, ValueError):
        raise BenchmarkError(f"{path}: line 4 does not start with the number "
                             "of elements: not a setfl file") from None
    if count != 1 or len(words) < 2:
        raise BenchmarkError(f"{path}: {count} elements; the benchmark takes "
                             "single-element setfl tables")
    element = words[1]
    try:
        grid = lines[4].split()
        nrho, drho = int(grid[0]), float(grid[1])
        nr, dr, cut = int(grid[2]), float(grid[3]), float(grid[4])
        head = lines[5].split()
        number, mass, a0 = int(head[0]), float(head[1]), float(head[2])
        lattice = head[3].lower() if len(head) > 3 else ""
        values = [float(v) for line in lines[6:] for v in line.split()]
    except (IndexError, ValueError) as err:
        raise BenchmarkError(f"{path}: unreadable setfl header or values "
                             f"({err})") from None
    if len(values) < nrho + 2 * nr:
        raise BenchmarkError(f"{path}: {len(values)} values, the header "
                             f"needs {nrho + 2 * nr}")
    frho = values[:nrho]
    rhor = values[nrho:nrho + nr]
    z2r = values[nrho + nr:nrho + 2 * nr]
    return Setfl(element, mass, a0, lattice, nrho, drho, nr, dr, cut,
                 frho, rhor, z2r, tuple(lines[:3]), number)


def write_setfl(path, table):
    """Writes a single-element setfl file (the eam/alloy layout)."""
    out = list(table.comments) + [
        f"1 {table.element}",
        f"{table.nrho} {table.drho:.17g} {table.nr} {table.dr:.17g} "
        f"{table.cut:.17g}",
        f"{table.number} {table.mass:.17g} {table.a0:.17g} {table.lattice}",
    ]
    for block in (table.frho, table.rhor, table.z2r):
        for i in range(0, len(block), 5):
            out.append(" ".join(f"{v:.17e}" for v in block[i:i + 5]))
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(out) + "\n")


class LammpsSpline:
    """The cubic interpolation of PairEAM::interpolate on x = 0, d, 2d, ...

    eval() follows PairEAM::compute: the segment index of x is
    min(int(x/d + 1), n - 1) (and at least 1 with clamp_low), the fraction
    at most 1, so values beyond the last point are those of its end."""

    def __init__(self, values, delta):
        n = len(values)
        if n < 5:
            raise BenchmarkError("a setfl function needs at least 5 points")
        s = [[0.0] * 7 for _ in range(n + 1)]
        for m in range(1, n + 1):
            s[m][6] = values[m - 1]
        s[1][5] = s[2][6] - s[1][6]
        s[2][5] = 0.5 * (s[3][6] - s[1][6])
        s[n - 1][5] = 0.5 * (s[n][6] - s[n - 2][6])
        s[n][5] = s[n][6] - s[n - 1][6]
        for m in range(3, n - 1):
            s[m][5] = ((s[m - 2][6] - s[m + 2][6])
                       + 8.0 * (s[m + 1][6] - s[m - 1][6])) / 12.0
        for m in range(1, n):
            s[m][4] = (3.0 * (s[m + 1][6] - s[m][6]) - 2.0 * s[m][5]
                       - s[m + 1][5])
            s[m][3] = s[m][5] + s[m + 1][5] - 2.0 * (s[m + 1][6] - s[m][6])
        s[n][4] = 0.0
        s[n][3] = 0.0
        for m in range(1, n + 1):
            s[m][2] = s[m][5] / delta
            s[m][1] = 2.0 * s[m][4] / delta
            s[m][0] = 3.0 * s[m][3] / delta
        self.s = s
        self.n = n
        self.rdelta = 1.0 / delta

    def eval(self, x, clamp_low=False):
        return self.eval2(x, clamp_low)[:2]

    def eval2(self, x, clamp_low=False):
        """Value, first and second derivative (that of the segment's
        cubic; 0 beyond the last point)."""
        p = x * self.rdelta + 1.0
        m = min(int(p), self.n - 1)
        if clamp_low:
            m = max(1, m)
        p -= m
        beyond = p > 1.0
        p = min(p, 1.0)
        c = self.s[m]
        value = ((c[3] * p + c[4]) * p + c[5]) * p + c[6]
        deriv = (c[0] * p + c[1]) * p + c[2]
        second = 0.0 if beyond else (2.0 * c[0] * p + c[1]) * self.rdelta
        return value, deriv, second


class TableFunctions:
    """phi, rho and F of a table as pair_style eam/alloy evaluates them."""

    def __init__(self, table):
        self.table = table
        self.cut = table.cut
        self.rhomax = (table.nrho - 1) * table.drho
        self._z2r = LammpsSpline(table.z2r, table.dr)
        self._rhor = LammpsSpline(table.rhor, table.dr)
        self._frho = LammpsSpline(table.frho, table.drho)

    def phi(self, r):
        if r >= self.cut:
            return 0.0, 0.0
        z2, z2p = self._z2r.eval(r)
        recip = 1.0 / r
        phi = z2 * recip
        return phi, z2p * recip - phi * recip

    def rho(self, r):
        if r >= self.cut:
            return 0.0, 0.0
        return self._rhor.eval(r)

    def embed(self, rho):
        return self.embed2(rho)[:2]

    def embed2(self, rho):
        """F, F' and F'' (F'' is 0 on the linear continuation)."""
        value, deriv, second = self._frho.eval2(rho, clamp_low=True)
        if rho > self.rhomax:
            value += deriv * (rho - self.rhomax)
            second = 0.0
        return value, deriv, second


# ---------------------------------------------------------------------------
# Lattices and the lattice scan
# ---------------------------------------------------------------------------

def lattice_cell(lattice, a):
    """Orthogonal cell lengths and the Cartesian basis of the lattice, as
    LAMMPS's lattice command builds it (hcp with the ideal c/a)."""
    if lattice == "fcc":
        lengths = (a, a, a)
        frac = [(0, 0, 0), (0, .5, .5), (.5, 0, .5), (.5, .5, 0)]
    elif lattice == "bcc":
        lengths = (a, a, a)
        frac = [(0, 0, 0), (.5, .5, .5)]
    elif lattice == "hcp":
        lengths = (a, a * math.sqrt(3.0), a * math.sqrt(8.0 / 3.0))
        frac = [(0, 0, 0), (.5, .5, 0), (.5, 5.0 / 6.0, .5),
                (0, 1.0 / 3.0, .5)]
    else:
        raise BenchmarkError(f"lattice '{lattice}': the benchmark takes fcc, "
                             "bcc or hcp in the table's header")
    basis = [tuple(f[k] * lengths[k] for k in range(3)) for f in frac]
    return lengths, basis


def nearest_neighbour(lattice, a):
    return {"fcc": a / math.sqrt(2.0), "bcc": a * math.sqrt(3.0) / 2.0,
            "hcp": a}[lattice]


def volume_per_atom(lattice, a):
    lengths, basis = lattice_cell(lattice, a)
    return lengths[0] * lengths[1] * lengths[2] / len(basis)


def neighbour_distances(lattice, a, rcut):
    """Distances from one atom to every other atom within rcut (every atom
    of these lattices has the same surroundings)."""
    lengths, basis = lattice_cell(lattice, a)
    reps = [int(math.ceil(rcut / length)) + 1 for length in lengths]
    origin = basis[0]
    out = []
    for i in range(-reps[0], reps[0] + 1):
        for j in range(-reps[1], reps[1] + 1):
            for k in range(-reps[2], reps[2] + 1):
                for b in basis:
                    d = math.sqrt(sum(
                        (b[x] + (i, j, k)[x] * lengths[x] - origin[x]) ** 2
                        for x in range(3)))
                    if 0.0 < d < rcut:
                        out.append(d)
    return sorted(out)


def scan_scales(smin, smax, count):
    return [smin + (smax - smin) * i / (count - 1) for i in range(count)]


def host_density(funcs, lattice, a):
    """The host density of the crystal of lattice constant a."""
    return sum(funcs.rho(d)[0]
               for d in neighbour_distances(lattice, a, funcs.cut))


def region(funcs, lattice, a0, smin, smax, count):
    """r_min, rho_max and the host density along the lattice scan."""
    host = [host_density(funcs, lattice, s * a0)
            for s in scan_scales(smin, smax, count)]
    return nearest_neighbour(lattice, smin * a0), max(host)


def shell_multiplicity(lattice, a0, rcut):
    """The largest number of neighbours at one distance (a shell) of the
    crystal of lattice constant a0 within rcut."""
    count, last, best = 0, None, 0
    for d in neighbour_distances(lattice, a0, rcut):
        if last is not None and d - last <= 1e-9 * last:
            count += 1
        else:
            count, last = 1, d
        best = max(best, count)
    return max(best, 1)


def curve_targets(funcs, lattice, a0, r_min, rho_low, rho_max, targets,
                  points=2001):
    """The targets of the value and the derivative of phi, rho and F (the
    module's docstring), from the energy target of the ambient scan and the
    force target of `targets` (meV/atom, meV/A)."""
    energy = 1e-3 * targets["scan_ambient_mev"]
    force = 1e-3 * targets["force_mev_a"]
    z = shell_multiplicity(lattice, a0, funcs.cut)
    f1 = f2 = r1 = 0.0
    for i in range(points):
        t = i / (points - 1)
        _, d, d2 = funcs.embed2(rho_low + (rho_max - rho_low) * t)
        f1, f2 = max(f1, abs(d)), max(f2, abs(d2))
        r1 = max(r1, abs(funcs.rho(r_min + (funcs.cut - r_min) * t)[1]))
    tiny = sys.float_info.min
    f1, f2, r1 = max(f1, tiny), max(f2, tiny), max(r1, tiny)
    return {
        "shell": z,
        "phi": {"value": 2.0 * energy / z, "derivative": force / z},
        "rho": {"value": min(energy / (z * f1), force / (f2 * z * z * r1)),
                "derivative": force / (2.0 * z * f1)},
        "F": {"value": energy, "derivative": force / (2.0 * z * r1)},
    }


# ---------------------------------------------------------------------------
# The curves
# ---------------------------------------------------------------------------

def potential_curves(curves_tool, potential, element, r_lo, r_hi, nr,
                     rho_hi, nrho):
    """phi, rho and F of a Tadah! potential from the program eam_curves."""
    cmd = [curves_tool, potential, element, f"{r_lo:.17g}", f"{r_hi:.17g}",
           str(nr), "0", f"{rho_hi:.17g}", str(nrho)]
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        raise BenchmarkError("eam_curves failed: "
                             + (proc.stderr.strip() or proc.stdout.strip()))
    radial, embed, rcut = [], [], None
    for line in proc.stdout.splitlines():
        words = line.split()
        if not words:
            continue
        if words[0] == "r":
            radial.append(tuple(float(w) for w in words[1:6]))
        elif words[0] == "F":
            embed.append(tuple(float(w) for w in words[1:4]))
        elif words[0] == "rcut":
            rcut = (float(words[1]), float(words[2]))
    if len(radial) != nr or len(embed) != nrho or rcut is None:
        raise BenchmarkError("eam_curves printed an incomplete table")
    return radial, embed, rcut


def errors(candidate, reference):
    """Max and RMS of the difference, and the largest |reference|."""
    diff = [c - r for c, r in zip(candidate, reference)]
    worst = max(range(len(diff)), key=lambda i: abs(diff[i]))
    return {
        "max": abs(diff[worst]),
        "rms": math.sqrt(sum(d * d for d in diff) / len(diff)),
        "scale": max(abs(r) for r in reference),
        "at": worst,
    }


def curve_metrics(funcs, radial, embed, rho_low=0.0):
    """Errors of phi, phi', rho, rho' (on the r grid of `radial`) and of
    F - F(0), F' (on the rho grid of `embed`, which starts at 0); F_fit and
    dF_fit: those of F on the part of the grid from rho_low."""
    rs = [row[0] for row in radial]
    ref_r = [funcs.phi(r) + funcs.rho(r) for r in rs]
    out = {}
    for k, name in enumerate(("phi", "dphi", "rho", "drho")):
        e = errors([row[k + 1] for row in radial], [ref[k] for ref in ref_r])
        e["at"] = rs[e["at"]]
        out[name] = e
    qs = [row[0] for row in embed]
    f0_ref = funcs.embed(0.0)[0]
    f0_pot = embed[0][1]
    ref_f = [funcs.embed(q) for q in qs]
    e = errors([row[1] - f0_pot for row in embed],
               [ref[0] - f0_ref for ref in ref_f])
    e["at"] = qs[e["at"]]
    out["F"] = e
    e = errors([row[2] for row in embed], [ref[1] for ref in ref_f])
    e["at"] = qs[e["at"]]
    out["dF"] = e
    fit = [i for i, q in enumerate(qs) if q >= rho_low]
    if fit:
        e = errors([embed[i][1] - f0_pot for i in fit],
                   [ref_f[i][0] - f0_ref for i in fit])
        e["at"] = qs[fit[e["at"]]]
        out["F_fit"] = e
        e = errors([embed[i][2] for i in fit], [ref_f[i][1] for i in fit])
        e["at"] = qs[fit[e["at"]]]
        out["dF_fit"] = e
    return out, f0_ref, f0_pot


def curve_ratios(curves, targets):
    """The ratio of each error on the fitted range to its target (the
    targets of curve_targets()): {function: {"value": r, "derivative": r}}."""
    keys = {"phi": ("phi", "dphi"), "rho": ("rho", "drho"),
            "F": ("F_fit", "dF_fit")}
    return {func: {"value": curves[v]["max"] / targets[func]["value"],
                   "derivative": curves[d]["max"]
                   / targets[func]["derivative"]}
            for func, (v, d) in keys.items()}


# ---------------------------------------------------------------------------
# Random liquid-like structures
# ---------------------------------------------------------------------------

def random_structure(natoms, length, dmin, rng, max_attempts):
    """natoms points at random in a periodic cube, no two closer than dmin
    (random sequential addition)."""
    dmin2 = dmin * dmin
    ncell = max(1, int(length / dmin))
    side = length / ncell
    cells = {}
    points = []
    attempts = 0
    while len(points) < natoms:
        attempts += 1
        if attempts > max_attempts:
            raise BenchmarkError(
                f"{natoms} atoms with no two closer than {dmin:.4f} A do not "
                f"fit a cube of {length:.4f} A in {max_attempts} attempts: "
                "lower the density (--liquid-packing)")
        p = (rng.random() * length, rng.random() * length,
             rng.random() * length)
        c = tuple(min(int(x / side), ncell - 1) for x in p)
        ok = True
        for di in (-1, 0, 1):
            for dj in (-1, 0, 1):
                for dk in (-1, 0, 1):
                    key = ((c[0] + di) % ncell, (c[1] + dj) % ncell,
                           (c[2] + dk) % ncell)
                    for q in cells.get(key, ()):
                        d2 = 0.0
                        for x in range(3):
                            d = p[x] - q[x]
                            d -= length * round(d / length)
                            d2 += d * d
                        if d2 < dmin2:
                            ok = False
                            break
                    if not ok:
                        break
                if not ok:
                    break
            if not ok:
                break
        if ok:
            points.append(p)
            cells.setdefault(c, []).append(p)
    return points


def liquid_scales(lattice, a0, dmin, smax, smin, count, packing):
    """Scales a/a0 of the densities of the liquid-like structures: count of
    them, evenly from the densest whose packing fraction of spheres of
    diameter dmin is at most `packing` (and no denser than smin) to smax."""
    v0 = volume_per_atom(lattice, a0)
    s_pack = ((math.pi / 6.0) * dmin ** 3 / (packing * v0)) ** (1.0 / 3.0)
    s_lo = max(smin, s_pack)
    if s_lo >= smax:
        return [smax]
    if count == 1:
        return [smax]
    return [s_lo + (smax - s_lo) * i / (count - 1) for i in range(count)]


def liquid_structures(lattice, a0, dmin, args):
    """The liquid-like structures: (name, cube length, points)."""
    rng = random.Random(args.seed)
    v0 = volume_per_atom(lattice, a0)
    out = []
    for i, s in enumerate(liquid_scales(lattice, a0, dmin, args.smax,
                                        args.smin, args.liquid_densities,
                                        args.liquid_packing)):
        length = (args.liquid_atoms * v0 * s ** 3) ** (1.0 / 3.0)
        for j in range(args.liquid_per_density):
            pts = random_structure(args.liquid_atoms, length, dmin, rng,
                                   args.max_attempts)
            out.append((f"liquid_{i}_{j}_s{s:.4f}", length, pts))
    return out


def structure_coverage(funcs, structures):
    """The smallest pair distance and the largest host density (of the
    table) in the structures: how far they reach into the region."""
    rmin, rhomax = float("inf"), 0.0
    for _, length, pts in structures:
        for i, p in enumerate(pts):
            host = 0.0
            for j, q in enumerate(pts):
                if i == j:
                    continue
                d0 = [p[x] - q[x] - length * round((p[x] - q[x]) / length)
                      for x in range(3)]
                # every periodic image within the cutoff
                reps = int(math.ceil(funcs.cut / length))
                for a in range(-reps, reps + 1):
                    for b in range(-reps, reps + 1):
                        for c in range(-reps, reps + 1):
                            d = math.sqrt((d0[0] + a * length) ** 2
                                          + (d0[1] + b * length) ** 2
                                          + (d0[2] + c * length) ** 2)
                            if d < funcs.cut:
                                host += funcs.rho(d)[0]
                                rmin = min(rmin, d)
            rhomax = max(rhomax, host)
    return rmin, rhomax


# ---------------------------------------------------------------------------
# LAMMPS
# ---------------------------------------------------------------------------

def lammps_pair_styles(lmp):
    try:
        proc = subprocess.run([lmp, "-h"], capture_output=True, text=True,
                              check=False)
    except OSError as err:
        raise BenchmarkError(f"cannot run the LAMMPS executable {lmp}: "
                             f"{err}") from None
    styles, inside = set(), False
    for line in proc.stdout.splitlines():
        if line.startswith("* Pair styles"):
            inside = True
            continue
        if inside and line.startswith("* "):
            break
        if inside:
            styles.update(line.split())
    return styles


def check_lammps(lmp):
    styles = lammps_pair_styles(lmp)
    missing = [s for s in ("eam/alloy", "tadah") if s not in styles]
    if missing:
        raise BenchmarkError(
            f"the LAMMPS executable {lmp} lists no pair style "
            + " and no ".join(missing)
            + " (eam/alloy: package MANYBODY; tadah: ML-TADAH)")


def write_data(path, lengths, points):
    lines = ["structure of the EAM benchmark", "",
             f"{len(points)} atoms", "1 atom types", "",
             f"0 {lengths[0]:.17g} xlo xhi", f"0 {lengths[1]:.17g} ylo yhi",
             f"0 {lengths[2]:.17g} zlo zhi", "", "Atoms # atomic", ""]
    for i, p in enumerate(points, start=1):
        lines.append(f"{i} 1 {p[0]:.17g} {p[1]:.17g} {p[2]:.17g}")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")


def lattice_supercell(lattice, a, rcut):
    lengths, basis = lattice_cell(lattice, a)
    reps = [max(1, int(math.ceil(2.0 * rcut / length))) for length in lengths]
    points = []
    for i in range(reps[0]):
        for j in range(reps[1]):
            for k in range(reps[2]):
                for b in basis:
                    points.append((b[0] + i * lengths[0],
                                   b[1] + j * lengths[1],
                                   b[2] + k * lengths[2]))
    return [lengths[x] * reps[x] for x in range(3)], points


def run_lammps(lmp, workdir, pair_lines, mass, cases):
    """Energy, pressure tensor (bar) and forces of each case (name, data
    file) from one serial LAMMPS run."""
    os.makedirs(workdir, exist_ok=True)
    results = os.path.join(workdir, "results.txt")
    if os.path.exists(results):
        os.remove(results)
    script = []
    for name, data in cases:
        script += [
            "clear", "units metal", "atom_style atomic",
            "atom_modify map array", "boundary p p p",
            f"read_data {data}", f"mass 1 {mass:.17g}"] + pair_lines + [
            "neighbor 1.0 bin",
            "thermo_style custom step pe pxx pyy pzz pxy pxz pyz",
            "run 0",
            f'print "{name} $(atoms) $(pe:%.17g) $(pxx:%.17g) $(pyy:%.17g) '
            f'$(pzz:%.17g) $(pxy:%.17g) $(pxz:%.17g) $(pyz:%.17g)" '
            "append results.txt screen no",
            f"write_dump all custom {name}.forces id fx fy fz modify sort id "
            "format float %.17g"]
    with open(os.path.join(workdir, "in.bench"), "w",
              encoding="utf-8") as handle:
        handle.write("\n".join(script) + "\n")
    proc = subprocess.run([lmp, "-in", "in.bench", "-log", "log.lammps",
                           "-screen", "none"], cwd=workdir,
                          capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        tail = ""
        log = os.path.join(workdir, "log.lammps")
        if os.path.exists(log):
            with open(log, encoding="utf-8", errors="replace") as handle:
                tail = " | ".join(handle.read().splitlines()[-5:])
        raise BenchmarkError(f"LAMMPS failed in {workdir}: "
                             f"{(proc.stderr.strip() or tail)[-600:]}")
    out = {}
    with open(results, encoding="utf-8") as handle:
        for line in handle:
            words = line.split()
            out[words[0]] = {"natoms": int(float(words[1])),
                             "energy": float(words[2]),
                             "pressure": [float(w) for w in words[3:9]]}
    for name, _ in cases:
        forces = []
        with open(os.path.join(workdir, f"{name}.forces"),
                  encoding="utf-8") as handle:
            rows = handle.read().splitlines()[9:]
        for row in rows:
            forces.extend(float(w) for w in row.split()[1:4])
        out[name]["forces"] = forces
    return out


def check_metrics(ref, pot, f0_ref, f0_pot, liquid_names, scan_names,
                  scan_s):
    """Errors of the potential against the table on the structures: of the
    lattice scan at ambient and compressed scales, and with liquid_names
    those of the liquid-like structures (without, their keys are absent).
    A set of structures that holds no value is refused."""
    def energy(res, f0):
        return (res["energy"] - res["natoms"] * f0) / res["natoms"]

    def stats(key, values):
        if not values:
            raise BenchmarkError(f"the check has no value of {key}")
        return {"max": max(abs(x) for x in values),
                "rms": math.sqrt(sum(x * x for x in values) / len(values))}

    scan = [1000.0 * (energy(pot[n], f0_pot) - energy(ref[n], f0_ref))
            for n in scan_names]
    out = {
        "scan_ambient_mev": stats("scan_ambient_mev", [
            abs(d) for d, s in zip(scan, scan_s) if s >= AMBIENT_SMIN]),
        "scan_compressed_mev": stats("scan_compressed_mev", [
            abs(d) for d, s in zip(scan, scan_s) if s < AMBIENT_SMIN]),
        "scan_mev": scan,
    }
    if liquid_names:
        out["liquid_energy_mev"] = stats("liquid_energy_mev", [
            1000.0 * (energy(pot[n], f0_pot) - energy(ref[n], f0_ref))
            for n in liquid_names])
        out["force_mev_a"] = stats("force_mev_a", [
            1000.0 * (fp - fr) for n in liquid_names
            for fp, fr in zip(pot[n]["forces"], ref[n]["forces"])])
        out["stress_gpa"] = stats("stress_gpa", [
            BAR_TO_GPA * (sp - sr) for n in liquid_names
            for sp, sr in zip(pot[n]["pressure"], ref[n]["pressure"])])
    return out


# ---------------------------------------------------------------------------
# tadah expand
# ---------------------------------------------------------------------------

def run_expand(tadah, table_path, workdir, scan=(SMIN, SMAX)):
    """Runs `tadah expand` on the table, with --scan when `scan` is not its
    default; returns (pot.tadah, seconds)."""
    cmd = [tadah, "expand", "--eam", os.path.abspath(table_path), "-o",
           "pot.tadah"]
    if tuple(scan) != (SMIN, SMAX):
        cmd += ["--scan", f"{scan[0]:.17g}", f"{scan[1]:.17g}"]
    start = time.monotonic()
    with open(os.path.join(workdir, "expand.out"), "w",
              encoding="utf-8") as log:
        proc = subprocess.run(cmd, cwd=workdir, stdout=log,
                              stderr=subprocess.STDOUT, check=False)
    seconds = time.monotonic() - start
    pot = os.path.join(workdir, "pot.tadah")
    if proc.returncode != 0 or not os.path.exists(pot):
        with open(os.path.join(workdir, "expand.out"), encoding="utf-8",
                  errors="replace") as handle:
            lines = [l for l in handle.read().splitlines() if l.strip()]
        why = lines[-1] if lines else "no output"
        raise BenchmarkError(f"tadah expand failed (exit {proc.returncode}, "
                             f"{seconds:.1f} s): {why}")
    return pot, seconds


# ---------------------------------------------------------------------------
# One table
# ---------------------------------------------------------------------------

def benchmark_table(table_path, args, potential=None):
    name = os.path.basename(table_path)
    stem = name.replace(".", "_")
    workdir = os.path.join(args.out, stem)
    os.makedirs(workdir, exist_ok=True)
    result = {"table": name, "status": "ok"}
    try:
        table = read_setfl(table_path)
        if table.lattice not in LATTICES or not table.a0 > 0.0:
            raise BenchmarkError(
                f"{name}: the header names lattice '{table.lattice}' and "
                f"a0 = {table.a0}; the benchmark needs fcc, bcc or hcp and "
                "a0 > 0")
        result["lattice"] = table.lattice
        result["a0"] = table.a0
        funcs = TableFunctions(table)
        r_min, rho_max = region(funcs, table.lattice, table.a0, args.smin,
                                args.smax, args.scan_points)
        rho_low = 0.5 * host_density(funcs, table.lattice,
                                     args.smax * table.a0)
        result["r_min"] = r_min
        result["rcut"] = table.cut
        result["rho_max"] = rho_max
        result["rho_low"] = rho_low
        entry = table_entry(name)
        result["class"] = entry["class"]
        result["targets"] = targets_of(name)
        result["limits"] = entry["limits"]
        result["cause"] = entry["cause"]
        result["scan"] = [args.smin, args.smax]
        result["curve_targets"] = curve_targets(
            funcs, table.lattice, table.a0, r_min, rho_low, rho_max,
            targets_of(name, limits=False))

        if args.expand:
            pot, seconds = run_expand(args.tadah, table_path, workdir,
                                      (args.smin, args.smax))
            result["fit_seconds"] = seconds
        else:
            pot = potential
        result["potential"] = os.path.abspath(pot)

        radial, embed, rcut = potential_curves(
            args.curves, pot, table.element, r_min, table.cut,
            args.curve_points, rho_max, args.curve_points)
        # the r grid ends below the table's cutoff: [r_min, rcut)
        radial = [row for row in radial if row[0] < table.cut]
        curves, f0_ref, f0_pot = curve_metrics(funcs, radial, embed,
                                               rho_low)
        result["curves"] = curves
        result["curve_ratios"] = curve_ratios(curves,
                                              result["curve_targets"])
        result["potential_rcut"] = rcut

        if args.lmp:
            structures = [] if args.no_liquid else liquid_structures(
                table.lattice, table.a0, r_min, args)
            if structures:
                cover_r, cover_rho = structure_coverage(funcs, structures)
                result["liquid"] = {
                    "structures": len(structures),
                    "atoms": args.liquid_atoms,
                    "scales": sorted({float(n.split("_s")[1])
                                      for n, _, _ in structures}),
                    "min_distance": cover_r,
                    "max_host_density": cover_rho,
                }
            cases, liquid_names, scan_names = [], [], []
            data_dir = os.path.join(workdir, "structures")
            os.makedirs(data_dir, exist_ok=True)
            for sname, length, pts in structures:
                path = os.path.join(data_dir, sname + ".data")
                write_data(path, (length, length, length), pts)
                cases.append((sname, path))
                liquid_names.append(sname)
            scan_s = scan_scales(args.smin, args.smax, args.scan_points)
            for i, s in enumerate(scan_s):
                sname = f"scan_{i}_s{s:.4f}"
                lengths, pts = lattice_supercell(table.lattice, s * table.a0,
                                                 table.cut)
                path = os.path.join(data_dir, sname + ".data")
                write_data(path, lengths, pts)
                cases.append((sname, path))
                scan_names.append(sname)
            table_abs = os.path.abspath(table_path)
            ref = run_lammps(args.lmp, os.path.join(workdir, "lammps_table"),
                             ["pair_style eam/alloy",
                              f"pair_coeff * * {table_abs} {table.element}"],
                             table.mass, cases)
            got = run_lammps(args.lmp, os.path.join(workdir,
                                                    "lammps_potential"),
                             ["pair_style tadah",
                              f"pair_coeff * * {os.path.abspath(pot)} "
                              f"{table.element}"],
                             table.mass, cases)
            result["check"] = check_metrics(ref, got, f0_ref, f0_pot,
                                            liquid_names, scan_names, scan_s)
            result["check"]["scan_s"] = scan_s
    except BenchmarkError as err:
        result["status"] = "failed"
        result["error"] = str(err)
    with open(os.path.join(workdir, "result.json"), "w",
              encoding="utf-8") as handle:
        json.dump(result, handle, indent=1)
    return result


def collect(directory):
    """The results of the tables of a results directory (DIR/*/result.json),
    for runs of one table each into the same --out."""
    out = []
    for entry in sorted(os.listdir(directory)):
        path = os.path.join(directory, entry, "result.json")
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as handle:
                out.append(json.load(handle))
    return out


# ---------------------------------------------------------------------------
# The report
# ---------------------------------------------------------------------------

def fmt(x):
    if x is None:
        return "-"
    if x == 0.0:
        return "0"
    if abs(x) >= 1000 or abs(x) < 0.01:
        return f"{x:.1e}"
    return f"{x:.3g}"


def markdown(results, title):
    head = ["table", "lattice", "fit s",
            "phi", "phi'", "rho", "rho'", "F", "F'",
            "E scan amb", "E scan comp", "E liquid", "force", "stress"]
    units = ["", "", "s", "eV", "eV/A", "(rho)", "(rho)/A", "eV", "eV/(rho)",
             "meV/atom", "meV/atom", "meV/atom", "meV/A", "GPa"]
    lines = [f"### {title}", "",
             "| " + " | ".join(head) + " |",
             "| " + " | ".join(units) + " |",
             "|" + "---|" * len(head)]
    notes = []
    for res in results:
        row = [res["table"], res.get("lattice", "-"),
               fmt(res.get("fit_seconds"))]
        curves = res.get("curves")
        for key in ("phi", "dphi", "rho", "drho", "F", "dF"):
            row.append(fmt(curves[key]["max"]) if curves else "-")
        check = res.get("check")
        targets = res.get("targets", TARGETS)
        for key in ("scan_ambient_mev", "scan_compressed_mev",
                    "liquid_energy_mev", "force_mev_a", "stress_gpa"):
            if not check or key not in check:
                row.append("-")
                continue
            value = check[key]["max"]
            mark = "" if value <= targets[key] else " *"
            row.append(fmt(value) + mark)
        if res["status"] != "ok":
            notes.append(f"- {res['table']}: {res['error']}")
        elif not check:
            notes.append(f"- {res['table']}: check not run (no --lmp)")
        lines.append("| " + " | ".join(row) + " |")
    lines += ["", "Curves: largest error on [r_min, rcut] (phi, rho) and "
              "[0, rho_max] (F - F(0)). Check: largest error; * above the "
              "target (" + ", ".join(f"{k} {v}" for k, v in TARGETS.items())
              + "; for a table, its class and its limits in "
              "benchmark_tables.json)."]
    if notes:
        lines += [""] + notes
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# The synthetic table and its exact potential
# ---------------------------------------------------------------------------

# Every function of the synthetic table is a sum of quintic knots, which a
# Tadah! potential of D2_Knot5 and DM_Embed Knot5 holds exactly:
#   phi(r) = sum c_k (mu_k - r)_+^5,  rho(r) = sum a_n (nu_n - r)_+^5,
#   F(rho) = sum w_m [(rho - e_m)_+^5 - (-e_m)_+^5]   (F(0) = 0).
SYNTHETIC = {
    "element": "Cu", "number": 29, "mass": 63.546, "a0": 3.6, "lattice": "fcc",
    "cut": 5.0, "nr": 2001, "nrho": 2001, "rhomax": 12.0,
    "phi": ([3.0, 5.0], [0.5, -0.0005]),
    "rho": ([3.5, 5.0], [0.004, 0.0009]),
    "F": ([-3.0, -1.0, 1.0, 3.0], [-0.002, 0.012, -0.034, 0.08]),
}


def knot_sum(centres, coeffs, x, right=False):
    v = d = 0.0
    for mu, c in zip(centres, coeffs):
        t = (x - mu) if right else (mu - x)
        if t > 0.0:
            v += c * t ** 5
            d += (5.0 if right else -5.0) * c * t ** 4
    return v, d


def synthetic_functions(spec):
    def phi(r):
        return knot_sum(*spec["phi"], r)

    def rho(r):
        return knot_sum(*spec["rho"], r)

    def embed(q):
        v, d = knot_sum(*spec["F"], q, right=True)
        return v - knot_sum(*spec["F"], 0.0, right=True)[0], d

    return phi, rho, embed


def synthetic_table(spec=SYNTHETIC):
    phi, rho, embed = synthetic_functions(spec)
    dr = spec["cut"] / (spec["nr"] - 1)
    drho = spec["rhomax"] / (spec["nrho"] - 1)
    return Setfl(
        spec["element"], spec["mass"], spec["a0"], spec["lattice"],
        spec["nrho"], drho, spec["nr"], dr, spec["cut"],
        [embed(i * drho)[0] for i in range(spec["nrho"])],
        [rho(i * dr)[0] for i in range(spec["nr"])],
        [i * dr * phi(i * dr)[0] for i in range(spec["nr"])],
        ("synthetic table of the EAM benchmark: quintic knots",
         "phi, rho and F of tests/eam_benchmark/eam_benchmark.py SYNTHETIC",
         "not a physical potential"), spec["number"])


def synthetic_potential_text(spec=SYNTHETIC):
    """pot.tadah of the synthetic table's functions."""
    el = spec["element"]
    pc, pw = spec["phi"]
    dc, da = spec["rho"]
    fc, fw = spec["F"]

    def num(values):
        return " ".join(f"{v:.17g}" for v in values)

    return "\n".join([
        "POTENTIAL_FORMAT 1",
        f"ATOM {el}", "WATOM 1", "BIAS false", "NORM false",
        "INIT2B true", "INITMB true",
        f"TYPE2B D2_Knot5 {len(pc)} 0 {el} {el}",
        f"CGRID2B {num(pc)}", "RCTYPE2B Cut_Dummy",
        f"RCUT2B {max(pc):.17g}",
        "MODEL M_BLR BF_Linear",
        "DESCRIPTOR eam DM_Embed", f"PAIRS {el} {el}",
        "DENSITY", "BASIS Knot5", "FORM SIGNED", f"CENTRES {num(dc)}",
        f"AMPLITUDES {num(da)}", "CUTOFF", "TYPE NONE",
        f"RADIUS {max(dc):.17g}", "ENDCUTOFF", "ENDDENSITY",
        "EMBEDDING", "BASIS Knot5", f"CENTRES {num(fc)}", "REFERENCE ZERO",
        "ENDEMBEDDING", "ENDDESCRIPTOR",
        f"WEIGHTS {num(list(pw) + list(fw))}", ""])


def write_synthetic(directory, spec=SYNTHETIC):
    os.makedirs(directory, exist_ok=True)
    table = os.path.join(directory, "synthetic.eam.alloy")
    pot = os.path.join(directory, "synthetic.tadah")
    write_setfl(table, synthetic_table(spec))
    with open(pot, "w", encoding="utf-8") as handle:
        handle.write(synthetic_potential_text(spec))
    return table, pot


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------

def parse_args(argv):
    p = argparse.ArgumentParser(
        prog="eam_benchmark.py",
        description="The EAM benchmark: curve errors and a LAMMPS check of "
        "a Tadah! potential against a single-element setfl table.")
    p.add_argument("tables", nargs="+", metavar="TABLE",
                   help="setfl tables (eam/alloy or eam/fs)")
    p.add_argument("--out", required=True, help="directory of the results")
    p.add_argument("--curves", required=True,
                   help="the program eam_curves of a Tadah! build")
    p.add_argument("--potential", help="the Tadah! potential of the table "
                   "(one table)")
    p.add_argument("--expand", action="store_true",
                   help="make the potential with tadah expand")
    p.add_argument("--tadah", help="the tadah executable (with --expand)")
    p.add_argument("--lmp", help="LAMMPS executable with eam/alloy and tadah; "
                   "without it the check is not run")
    p.add_argument("--title", default="EAM benchmark")
    p.add_argument("--smin", type=float, default=SMIN)
    p.add_argument("--smax", type=float, default=SMAX)
    p.add_argument("--no-liquid", action="store_true",
                   help="the lattice scan alone: no liquid-like structures")
    p.add_argument("--scan-points", type=int, default=36)
    p.add_argument("--curve-points", type=int, default=2000)
    p.add_argument("--liquid-atoms", type=int, default=100)
    p.add_argument("--liquid-densities", type=int, default=4)
    p.add_argument("--liquid-per-density", type=int, default=2)
    p.add_argument("--liquid-packing", type=float, default=0.30,
                   help="the largest packing fraction of spheres of diameter "
                   "r_min the structures reach")
    p.add_argument("--max-attempts", type=int, default=2000000)
    p.add_argument("--seed", type=int, default=2026)
    args = p.parse_args(argv)
    if bool(args.potential) == bool(args.expand):
        p.error("give one of --potential and --expand")
    if args.potential and len(args.tables) != 1:
        p.error("--potential is the potential of one table")
    if args.expand and not args.tadah:
        p.error("--expand needs --tadah")
    if not 0.0 < args.smin < 1.0 < args.smax:
        p.error("--smin and --smax: 0 < smin < 1 < smax")
    if args.scan_points < 2 or args.curve_points < 2:
        p.error("--scan-points and --curve-points: at least 2")
    return args


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] == "report":
        if len(argv) not in (2, 3):
            print("usage: eam_benchmark.py report DIR [TITLE]",
                  file=sys.stderr)
            return 2
        results = collect(argv[1])
        if not results:
            print(f"eam_benchmark: no */result.json in {argv[1]}",
                  file=sys.stderr)
            return 2
        sys.stdout.write(markdown(results, argv[2] if len(argv) == 3
                                  else "EAM benchmark"))
        return 0
    if argv and argv[0] == "synthetic":
        if len(argv) != 2:
            print("usage: eam_benchmark.py synthetic DIR", file=sys.stderr)
            return 2
        table, pot = write_synthetic(argv[1])
        print(table)
        print(pot)
        return 0
    args = parse_args(argv)
    # the programs run in the work directories: absolute paths
    for key in ("lmp", "curves", "tadah"):
        value = getattr(args, key)
        if value:
            found = shutil.which(value)
            if not found:
                print(f"eam_benchmark: --{key} {value} is not an executable "
                      "program", file=sys.stderr)
                return 2
            setattr(args, key, os.path.abspath(found))
    if args.lmp:
        try:
            check_lammps(args.lmp)
        except BenchmarkError as err:
            print(f"eam_benchmark: {err}", file=sys.stderr)
            return 2
    args.out = os.path.abspath(args.out)
    os.makedirs(args.out, exist_ok=True)
    results = [benchmark_table(t, args, args.potential) for t in args.tables]
    with open(os.path.join(args.out, "results.json"), "w",
              encoding="utf-8") as handle:
        json.dump({"title": args.title, "targets": TARGETS,
                   "results": results}, handle, indent=1)
    text = markdown(results, args.title)
    with open(os.path.join(args.out, "results.md"), "w",
              encoding="utf-8") as handle:
        handle.write(text)
    sys.stdout.write(text)
    return 0 if all(r["status"] == "ok" for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
