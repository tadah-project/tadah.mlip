# SPDX-License-Identifier: LGPL-2.1-or-later
"""The setfl files of tadah export in LAMMPS, against pair_style tadah.

For each case, tadah export writes the potential as an eam/alloy or eam/fs
file, and an lmp computes the energy and the forces of one displaced cell
with pair_style tadah on the potential and with the EAM style on the file.
Every force component agrees within 1e-8 eV/A and the energy per atom within
1e-10 eV/atom.

The cell: 1024 atoms of a bcc crystal at a = 3.30 A (8 x 8 x 8 cells), each
moved by up to 0.15 A (displace_atoms, a fixed seed); with two elements, 30 %
of the atoms (a fixed seed) are of the second.

The potentials (beside this file), each a linear model with a D2_Blip5 pair
term and one DM_Embed block:
  B2      Ta and W, WATOM by element (3 2), BIAS false;
  B2bias  the same with BIAS true;
  B2pt    Ta and W, WATOM by element pair (Ta Ta 3 W W 2 Ta W 1), which
          eam/alloy cannot hold;
  TaNorm  Ta, NORM true and BIAS true, a density of one pair (PAIRS Ta Ta).

  check_export.py --tadah TADAH --lmp LMP --data DIR --workdir DIR

Without an lmp (--lmp empty) it exits with 77, naming what is missing.
"""

import argparse
import os
import subprocess
import sys

CASES = [("B2", "alloy"), ("B2", "fs"), ("B2bias", "alloy"),
         ("B2bias", "fs"), ("B2pt", "fs"), ("TaNorm", "alloy"),
         ("TaNorm", "fs")]
FORCE_TOL = 1e-8     # eV/A
ENERGY_TOL = 1e-10   # eV/atom

CELL = """units           metal
boundary        p p p
atom_modify     map array
lattice         bcc 3.30
region          box block 0 8 0 8 0 8
create_box      {ntypes} box
create_atoms    1 box
{fraction}displace_atoms  all random 0.15 0.15 0.15 1234
mass            * 180.948
pair_style      {style}
pair_coeff      * * {file} {elements}
compute         pe all pe/atom
dump            d all custom 1 {dump} id type fx fy fz c_pe
dump_modify     d format float %.17g sort id
run             0
"""


def elements(potential):
    with open(potential) as f:
        for line in f:
            words = line.split()
            if words and words[0] == "ATOM":
                return words[1:]
    raise SystemExit(f"{potential}: no ATOM line")


def run_lmp(lmp, workdir, name, style, file, els):
    script = os.path.join(workdir, name + ".in")
    dump = os.path.join(workdir, name + ".dump")
    with open(script, "w") as f:
        f.write(CELL.format(
            ntypes=len(els), style=style, file=file, elements=" ".join(els),
            dump=dump,
            fraction=("set             type 1 type/fraction 2 0.3 4321\n"
                      if len(els) > 1 else "")))
    subprocess.run([lmp, "-in", script, "-log",
                    os.path.join(workdir, name + ".log"), "-screen", "none"],
                   check=True, cwd=workdir)
    with open(dump) as f:
        lines = f.read().split("\n")
    start = lines.index("ITEM: ATOMS id type fx fy fz c_pe") + 1
    return {int(l.split()[0]): [float(x) for x in l.split()[2:]]
            for l in lines[start:] if l.strip()}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--tadah", required=True)
    p.add_argument("--lmp", default="")
    p.add_argument("--data", required=True)
    p.add_argument("--workdir", required=True)
    a = p.parse_args()
    if not a.lmp:
        print("SKIP: no lmp with the pair styles tadah, eam/alloy and eam/fs "
              "(TADAH_LMP_EAM)")
        return 77
    a.workdir = os.path.abspath(a.workdir)
    a.data = os.path.abspath(a.data)
    os.makedirs(a.workdir, exist_ok=True)
    reference = {}
    failed = []
    for pot, style in CASES:
        src = os.path.join(a.data, pot + ".tadah")
        els = elements(src)
        if pot not in reference:
            reference[pot] = run_lmp(a.lmp, a.workdir, pot + "_tadah",
                                     "tadah", src, els)
        out = os.path.join(a.workdir, f"{pot}.eam.{style}")
        subprocess.run([a.tadah, "export", "-p", src, "-o", out,
                        "--style", style], check=True)
        got = run_lmp(a.lmp, a.workdir, f"{pot}_{style}", "eam/" + style,
                      out, els)
        ref = reference[pot]
        df = max(abs(ref[k][c] - got[k][c]) for k in ref for c in range(3))
        fmax = max(abs(ref[k][c]) for k in ref for c in range(3))
        de = abs(sum(v[3] for v in ref.values()) -
                 sum(v[3] for v in got.values())) / len(ref)
        ok = df <= FORCE_TOL and de <= ENERGY_TOL
        print(f"{pot} eam/{style}: max |dF| {df:.2e} eV/A (max |F| "
              f"{fmax:.3f}), |dE|/N {de:.2e} eV/atom"
              f"{'' if ok else '  FAILED'}")
        if not ok:
            failed.append(f"{pot} eam/{style}")
    if failed:
        print("FAILED: " + ", ".join(failed))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
