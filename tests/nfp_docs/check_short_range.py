#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Checks that the energy of a potential rises as atoms come closer.

    check_short_range.py --tadah <tadah> --potential <pot.tadah>
                         --workdir <scratch> --nfp ON|OFF
                         [--dimer-to 1.0] [--bcc-to 2.0] [--table <csv>]
                         [--inexact-build ON|OFF]

Two curves, each on a grid of 0.02 Å, with ``tadah predict`` (which adds
the fixed core, CORE, of the potential to its model):

  * the dimer: two atoms of the potential's first element at a distance r
    in a cubic box of 40 Å, r from --dimer-to to 6.0 Å;
  * bcc: the 2-atom cubic cell of the body-centred cubic crystal at the
    lattice constant a, a from --bcc-to to 4.0 Å, energy per atom.

Each curve has its minimum inside the grid, and its energy rises at every
step as the distance falls from the minimum to the lower end of the grid.
A failure prints the first step that does not rise.

--table names the table of the curves that a page shows: two columns, a
header row ``Quantity,Value``, and rows of these quantities, each checked
against the curves:

  Dimer minimum (Å)                       the r of the lowest dimer energy;
  Dimer energy at the minimum (eV)        that energy;
  Dimer energy at <r> Å (eV)              the dimer energy at the point
                                          <r> of the grid;
  bcc minimum (Å)                         the a of the lowest energy;
  bcc energy per atom at the minimum (eV) that energy;
  bcc energy per atom at a = <a> Å (eV)   the energy per atom at <a>.

A distance agrees within one step of the grid, an energy within 1e-2 of
its value, the tolerance of the properties of the line of the page in the
manifest. A row of another quantity, or of a point off the grid, is an
error. With --inexact-build ON (a build with TADAH_MARCH_NATIVE or
TADAH_ENABLE_FAST_MATH, as check_nfp_run.py takes it) the nested fit can
end elsewhere: a row outside its tolerance is listed as "differs" and does
not fail the check, while both curves still have to rise. The test
tadah_nfp_unit4_short_range checks so the potential of the nested fit of
tutorial unit 4, kept by tadah_nfp_unit4 (its fixture); with --nfp OFF
that run writes none, and the script exits 77, which CTest reports as
Skipped. Before the fix: fails, the dimer of that potential falls from
1.48 Å inwards and its bcc energy from a = 2.28 Å.
"""
import argparse
import csv
import os
import re
import subprocess
import sys

SKIP = 77
STEP = 0.02
BOX = 40.0
# A row of --table: its curve, and its minimum or the energy at a point.
ROW = re.compile(r'(?P<curve>Dimer|bcc) (?:(?P<kind>minimum) \(Å\)|'
                 r'(?:energy|energy per atom) at '
                 r'(?P<at>the minimum|a = [0-9.]+ Å|[0-9.]+ Å) \(eV\))')


def grid(lo, hi):
    '''The points lo, lo + STEP, ..., up to hi, rounded to 1e-9 Å.'''
    n = int(round((hi - lo) / STEP))
    return [round(lo + i * STEP, 9) for i in range(n + 1)]


def first_element(potential):
    '''The first element of the ATOM line of *potential*.'''
    with open(potential, encoding='utf-8') as fh:
        for line in fh:
            words = line.split()
            if words and words[0] == 'ATOM' and len(words) > 1:
                return words[1]
    raise SystemExit(f'FAIL: {potential} has no ATOM line')


def structure(label, cell, atoms):
    '''A structure of the dataset format: zero energy, stress and forces.'''
    rows = [label, '1 1 1', '0 0']
    rows += [' '.join(f'{x:.9f}' for x in v) for v in cell]
    rows += ['0 0 0'] * 3
    rows += [f'{el} {x:.9f} {y:.9f} {z:.9f} 0 0 0' for el, x, y, z in atoms]
    return '\n'.join(rows) + '\n'


def write_dataset(path, element, rs, as_):
    with open(path, 'w', encoding='utf-8') as fh:
        box = [[BOX, 0, 0], [0, BOX, 0], [0, 0, BOX]]
        c = BOX / 2
        for r in rs:
            fh.write(structure(f'dimer r={r}', box,
                               [(element, c, c, c - r / 2),
                                (element, c, c, c + r / 2)]) + '\n')
        for a in as_:
            fh.write(structure(f'bcc a={a}',
                               [[a, 0, 0], [0, a, 0], [0, 0, a]],
                               [(element, 0, 0, 0),
                                (element, a / 2, a / 2, a / 2)]) + '\n')


def energies(path):
    '''The predicted energies per atom of the energy file *path*.'''
    out = []
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            words = line.split()
            if len(words) < 3:
                continue
            try:
                out.append(float(words[2]))
            except ValueError:
                continue
    return out


def check(name, xs, es, unit):
    '''Problems of the curve *es* over *xs*: a minimum on the lower end of
    the grid or the upper one, or a step below the minimum that does not
    rise as the distance falls.'''
    i = min(range(len(es)), key=es.__getitem__)
    print(f'{name}: minimum {es[i]:.6g} eV at {xs[i]:.2f} {unit}; '
          f'{es[0]:.6g} eV at {xs[0]:.2f} {unit}')
    if i == 0 or i == len(es) - 1:
        return [f'{name}: the minimum lies on the end of the grid, '
                f'{xs[i]:.2f} {unit}']
    for k in range(i, 0, -1):
        if not es[k - 1] > es[k]:
            return [f'{name}: the energy does not rise from {xs[k]:.2f} to '
                    f'{xs[k - 1]:.2f} {unit} ({es[k]:.6g} to '
                    f'{es[k - 1]:.6g} eV)']
    return []


def table_problems(path, rs, dimer, as_, bcc):
    '''The rows of the table *path* that the curves do not give.'''
    curves = {'Dimer': (rs, dimer), 'bcc': (as_, bcc)}
    problems = []
    with open(path, encoding='utf-8', newline='') as fh:
        rows = list(csv.reader(fh))
    if not rows or rows[0] != ['Quantity', 'Value']:
        return [f'{path}: the header is not "Quantity,Value"']
    for row in rows[1:]:
        if len(row) != 2:
            problems.append(f'{path}: the row {row} has not two columns')
            continue
        name, text = row
        m = ROW.fullmatch(name)
        if not m:
            problems.append(f'{path}: no quantity of this check: "{name}"')
            continue
        xs, es = curves[m.group('curve')]
        i = min(range(len(es)), key=es.__getitem__)
        value = float(text)
        if m.group('kind') == 'minimum':
            got, tol = xs[i], STEP * 1.001
        else:
            at = m.group('at')
            if at != 'the minimum':
                x = float(at.split('=')[-1].split()[0])
                if not any(abs(x - g) < 1e-6 for g in xs):
                    problems.append(f'{path}: {x} Å is not a point of the '
                                    f'grid: "{name}"')
                    continue
                i = min(range(len(xs)), key=lambda k: abs(xs[k] - x))
            got, tol = es[i], 1e-2 * abs(value)
        if abs(got - value) > tol:
            problems.append(f'{path}: "{name}" is {got:.6g}, not {text} '
                            f'within {tol:.3g}')
    return problems


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--tadah', required=True)
    ap.add_argument('--potential', required=True)
    ap.add_argument('--workdir', required=True)
    ap.add_argument('--nfp', choices=('ON', 'OFF'), default='ON')
    ap.add_argument('--dimer-to', type=float, default=1.0)
    ap.add_argument('--bcc-to', type=float, default=2.0)
    ap.add_argument('--table')
    ap.add_argument('--inexact-build', choices=('ON', 'OFF'), default='OFF')
    args = ap.parse_args(argv)
    if args.nfp == 'OFF':
        print('a build without nested fitting: no potential to check')
        return SKIP
    if not os.path.isfile(args.potential):
        print(f'FAIL: no potential {args.potential}')
        return 1
    workdir = os.path.abspath(args.workdir)
    tadah = os.path.abspath(args.tadah) if os.sep in args.tadah else args.tadah
    os.makedirs(workdir, exist_ok=True)
    rs = grid(args.dimer_to, 6.0)
    as_ = grid(args.bcc_to, 4.0)
    data = os.path.join(workdir, 'short_range.tadahdb')
    pred = os.path.join(workdir, 'short_range.pred')
    write_dataset(data, first_element(args.potential), rs, as_)
    run = subprocess.run([tadah, 'predict', '-p',
                          os.path.abspath(args.potential), '-d', data,
                          '--numeric', '12', '-o', pred],
                         cwd=workdir, capture_output=True, text=True)
    if run.returncode != 0:
        print(run.stdout + run.stderr)
        print(f'FAIL: tadah predict exited with {run.returncode}')
        return 1
    es = energies(pred)
    if len(es) != len(rs) + len(as_):
        print(f'FAIL: {pred} holds {len(es)} energies, not '
              f'{len(rs) + len(as_)}')
        return 1
    dimer = [2 * e for e in es[:len(rs)]]
    bcc = es[len(rs):]
    problems = (check('dimer energy', rs, dimer, 'Å')
                + check('bcc energy per atom', as_, bcc, 'Å'))
    if args.table:
        rows = table_problems(args.table, rs, dimer, as_, bcc)
        if args.inexact_build == 'ON':
            for p in rows:
                print(f'differs (an inexact build): {p}')
        else:
            problems += rows
    for p in problems:
        print(f'FAIL: {p}')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
