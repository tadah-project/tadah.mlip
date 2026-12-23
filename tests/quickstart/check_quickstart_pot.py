#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The shipped Quick Start potential is what its configuration trains.

    check_quickstart_pot.py --tadah <tadah> --quickstart <docs/source/quickstart>
                            --workdir <scratch> [--inexact-build ON|OFF]

docs/source/quickstart ships config.train, the datasets and the potential
they train, pot.tadah, which the LAMMPS example (in.ml) runs. This guard
retrains it as the Quick Start page says, ``tadah train -c config.train``,
in a scratch copy of the directory (the source tree is never written).

The command must exit 0 and write pot_single.tadah, beside the shipped
pot.tadah. Its first line must be the format line, POTENTIAL_FORMAT 1, and
that of the shipped pot.tadah, when it has one, the same; the format line is
no key of the model, and the keys below are compared without it. The
retrained potential must equal the shipped one:

  * every key other than WEIGHTS, with the same values, token by token, and
    no key more or less (in a build with TADAH_MARCH_NATIVE or
    TADAH_ENABLE_FAST_MATH, --inexact-build ON, the values of a grid
    generator within the bound below);
  * the same number of weights, and the same predictions: ``tadah predict
    -F -S`` on db.predict with each potential, and every predicted energy,
    force and stress component equal to the shipped potential's within
    1e-9 times the largest magnitude of that quantity.

The weights are not compared directly: the two-body and many-body columns
of this model are nearly collinear, so the weights move far more than the
predictions under a change in the last bits of the data or the arithmetic
(-march=native, -ffast-math), while the predictions are what a user gets.

A grid generator of config.train (LIN or GEOM, as in SGRID2B GEOM 4 0.1
1.0) is expanded by the code into the values the potential holds, and in a
build with TADAH_MARCH_NATIVE or TADAH_ENABLE_FAST_MATH the compiler may
evaluate that arithmetic otherwise than the default build that wrote the
shipped file: there each of those values is compared to the shipped one
within twice the bound of the roundings of its expansion (each build's
value within the bound of the exact grid), and every other token still
exactly. With GCC 15.2 and both options, GEOM's first point exp(ln 0.1)
was folded to 0.1 itself: SGRID2B was 0.100000000000000006
0.215443469003188337 0.464158883361277752 0.999999999999999556 against the
shipped 0.100000000000000033 0.21544346900318842 0.464158883361277919
0.999999999999999889, at most 0.14 of twice the bound, and the predictions
differed by at most 2.0e-12 eV/A (forces). The bound, in units of u = 2^-53
relative, to first order, with each call of log, exp or pow within 2u of
its value (one unit in the last place, the bound of glibc and musl), e the
double nearest to e (within u) and n the number of points:

  GEOM n a b: the points are e^(ln a) (a itself where the compiler folds
  it) and its products with r = e^((ln b - ln a)/(n-1)), one product per
  point. The first point is within E0 = 3 |ln a| + 2 of a; with y =
  (ln b - ln a)/(n-1), r is within Er = 2 (|ln a| + |ln b|)/(n-1) + 4 |y|
  + 2 of its value (the two logs, the subtraction and the division or a
  reciprocal and a product, e, and the exp or pow); point i is within E0 +
  i (Er + 1) of a (b/a)^(i/(n-1)).
  LIN n a b: the step d = (b - a)/(n-1) is within 3 |d| u of its value
  (the subtraction and the division or a reciprocal and a product), and
  point i < n-1 is a + i d, within (4 i |d| + |x_i|) u of its value (the
  step times i, the product unless fused, the sum); the last point is b.

A failure means that pot.tadah is stale (it is not what the shipped
config.train and the current code produce) or that the commands of the
page no longer work: regenerate pot.tadah with ``tadah train -c
config.train -o pot.tadah`` in that directory, and check the numbers the
page quotes.

It is a guard, not a test of one defect: it keeps the shipped potential, which
the LAMMPS test of the page runs ("quickstart: in.ml with the shipped
pot.tadah ..." in test_tadah), the one the page's commands make.

Pins: the command exits 0 and writes pot_single.tadah, whose first line is
POTENTIAL_FORMAT 1 and which has exactly the keys of the shipped pot.tadah with the same value tokens (WEIGHTS: the same
count) and predicts every energy, force and stress component of db.predict
within 1e-9 times the largest magnitude of that quantity of the shipped
potential.
Before the fix: fails. The shipped D2_LJ pot.tadah was written by an older
writer: it lacks ESHIFT_ATOM, ESHIFT_DBATOM, FORCE, LSCALE, STRESS,
WDBFILE_AUTO and ZERO_COM_FORCE, and has EWEIGHT, FWEIGHT and SWEIGHT 1.0
where the writer writes 1 (the predictions of the retrained potentials agreed
with it to 1.5e-14). Before the bound of the grid generators, in a build
with TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH (GCC 15.2): fails, on
SGRID2B alone (above).
"""
import argparse
import math
import os
import shutil
import subprocess
import sys

REL_TOL = 1e-9
U = 2.0 ** -53  # half a unit in the last place of 1, relative


def generator_bounds(tokens):
    """The bound of the roundings of each value that the tokens of a key
    expand to (the module documentation), as an absolute value: a float per
    value of a LIN or GEOM generator, None for a plain value; None for the
    whole key when it holds no generator."""
    bounds, i, found = [], 0, False
    while i < len(tokens):
        gen = tokens[i].upper()
        if gen not in ('LIN', 'GEOM') or i + 3 >= len(tokens):
            bounds.append(None)
            i += 1
            continue
        found = True
        n = int(float(tokens[i + 1]))
        a, b = float(tokens[i + 2]), float(tokens[i + 3])
        for k in range(n):
            if gen == 'GEOM':
                la, lb = math.log(a), math.log(b)
                y = (lb - la) / (n - 1) if n > 1 else 0.0
                e0 = 3 * abs(la) + 2
                er = 2 * (abs(la) + abs(lb)) / max(n - 1, 1) + 4 * abs(y) + 2
                exact = a * math.exp(k * y)
                bounds.append((e0 + k * (er + 1)) * U * abs(exact))
            elif k == n - 1 and n > 1:
                bounds.append(0.0)  # the last point is b
            else:
                d = (b - a) / (n - 1) if n > 1 else 0.0
                bounds.append((4 * k * abs(d) + abs(a + k * d)) * U)
        i += 4
    return bounds if found else None


def run(tadah, argv, cwd):
    shown = ' '.join(['tadah'] + argv)
    print(f'$ {shown}   (in {cwd})', flush=True)
    proc = subprocess.run([tadah] + argv, cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, timeout=600)
    if proc.returncode != 0:
        tail = '\n'.join(proc.stdout.splitlines()[-40:])
        raise RuntimeError(f'`{shown}` exited with {proc.returncode}:\n{tail}')


FORMAT_KEY = 'POTENTIAL_FORMAT'


def format_line(path):
    """The words of the first line of *path* when it is the format line
    (POTENTIAL_FORMAT ...), else None."""
    with open(path, encoding='utf-8') as fh:
        first = fh.readline().split('#', 1)[0].split()
    return first if first and first[0] == FORMAT_KEY else None


def read_pot(path):
    """KEY -> list of value tokens; a key may appear once. The format line
    (format_line()) is no key of the model and is left out. A key inside a
    block (DESCRIPTOR <id> ... ENDDESCRIPTOR, and the blocks within it such
    as DENSITY ... ENDDENSITY) is named by the path of its blocks, as in
    DESCRIPTOR ta/DENSITY/CUTOFF/TYPE, so that BASIS of the density and
    BASIS of the embedding are two keys."""
    keys = {}
    blocks = []
    with open(path, encoding='utf-8') as fh:
        for n, line in enumerate(fh, 1):
            line = line.split('#', 1)[0].split()
            if not line:
                continue
            if n == 1 and line[0] == FORMAT_KEY:
                continue
            word = line[0]
            if blocks and word == 'END' + blocks[-1].split()[0]:
                blocks.pop()
                continue
            if word == 'DESCRIPTOR' and len(line) >= 2:
                blocks.append(f'DESCRIPTOR {line[1]}')
                key = '/'.join(blocks)
                value = line[2:]
            elif blocks and len(line) == 1:
                blocks.append(word)
                continue
            else:
                key = '/'.join(blocks + [word])
                value = line[1:]
            if key in keys:
                raise RuntimeError(f'{path}: key {key} repeated on line {n}')
            keys[key] = value
    if blocks:
        raise RuntimeError(f'{path}: block {"/".join(blocks)} has no end')
    return keys


def predictions(path):
    """The predicted column of a .pred file (index, dataset value, prediction)."""
    values = []
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            t = line.split()
            if not t or not t[0].isdigit():
                continue  # the header
            if len(t) != 3:
                raise RuntimeError(f'{path}: expected 3 columns: {line!r}')
            values.append(float(t[2]))
    if not values:
        raise RuntimeError(f'{path} has no prediction')
    return values


def predict(tadah, pot, data_dir, workdir):
    """Predictions of @p pot on db.predict: {name: [values]}."""
    os.makedirs(workdir)
    shutil.copy(os.path.join(data_dir, 'db.predict'), workdir)
    run(tadah, ['predict', '-p', pot, '-d', 'db.predict', '-F', '-S'],
        workdir)
    return {q: predictions(os.path.join(workdir, f'{q}.pred'))
            for q in ('energy', 'forces', 'stress')}


def within_rounding(name, key, got, shipped, bounds):
    """The problems of a key whose values a grid generator gives: the same
    count, each plain value the same token, each generated value within
    twice the bound of the roundings of its expansion."""
    if len(got) != len(shipped) or len(got) != len(bounds):
        return [f'{name}: {key} {" ".join(got)}, shipped {" ".join(shipped)}']
    worst = 0.0
    for g, w, bound in zip(got, shipped, bounds):
        if bound is None:
            if g != w:
                return [f'{name}: {key} {" ".join(got)}, shipped '
                        f'{" ".join(shipped)}']
            continue
        dev = abs(float(g) - float(w))
        if dev > 2 * bound:
            return [f'{name}: {key} {" ".join(got)}, shipped '
                    f'{" ".join(shipped)}: {g} is {dev:.3e} from {w}, above '
                    f'twice the bound of the roundings of its grid '
                    f'({2 * bound:.3e})']
        if bound > 0:
            worst = max(worst, dev / (2 * bound))
    print(f'{name}: {key}: the values of its grid generator within '
          f'{worst:.2f} of twice the bound of their roundings')
    return []


def compare(name, pot, shipped, shipped_format, pred, shipped_pred, config,
            inexact):
    """The differences of a retrained potential from the shipped one, whose
    keys are *shipped* and whose format line *shipped_format*."""
    problems = []
    got_format = format_line(pot)
    if got_format != [FORMAT_KEY, '1']:
        problems.append(f'{name}: its first line is not the format line '
                        f'{FORMAT_KEY} 1')
    if shipped_format is not None and shipped_format != got_format:
        problems.append(f'{name}: format line {" ".join(got_format or [])}, '
                        f'shipped {" ".join(shipped_format)}')
    got = read_pot(pot)
    for key in sorted(set(shipped) | set(got)):
        if key not in got:
            problems.append(f'{name}: no key {key} (shipped: '
                            f'{" ".join(shipped[key])})')
        elif key not in shipped:
            problems.append(f'{name}: key {key} {" ".join(got[key])} is not '
                            'in the shipped pot.tadah')
        elif key == 'WEIGHTS':
            if len(got[key]) != len(shipped[key]):
                problems.append(f'{name}: {len(got[key])} weights, shipped '
                                f'{len(shipped[key])}')
        elif got[key] != shipped[key]:
            bounds = (generator_bounds(config[key])
                      if inexact and key in config else None)
            if bounds is not None:
                problems += within_rounding(name, key, got[key], shipped[key],
                                            bounds)
            else:
                problems.append(f'{name}: {key} {" ".join(got[key])}, '
                                f'shipped {" ".join(shipped[key])}')
    for q, ref in shipped_pred.items():
        mine = pred[q]
        if len(mine) != len(ref):
            problems.append(f'{name}: {len(mine)} {q} predictions, shipped '
                            f'{len(ref)}')
            continue
        scale = max(abs(v) for v in ref)
        dev = max(abs(a - b) for a, b in zip(mine, ref))
        ok = dev <= REL_TOL * scale
        print(f'{name}: {q}: max |pred - shipped| = {dev:.3e} '
              f'(tolerance {REL_TOL:g} x {scale:.6g})'
              + ('' if ok else '  FAIL'))
        if not ok:
            problems.append(f'{name}: {q} predictions differ by up to '
                            f'{dev:.3e} (tolerance {REL_TOL * scale:.3e})')
    return problems


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--tadah', required=True)
    ap.add_argument('--quickstart', required=True)
    ap.add_argument('--workdir', required=True)
    ap.add_argument('--inexact-build', choices=('ON', 'OFF'), default='OFF',
                    help='ON: a build with TADAH_MARCH_NATIVE or '
                         'TADAH_ENABLE_FAST_MATH')
    args = ap.parse_args()

    src = os.path.abspath(args.quickstart)
    work = os.path.abspath(args.workdir)
    shipped_pot = os.path.join(src, 'pot.tadah')
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)

    try:
        shipped = read_pot(shipped_pot)
        config = read_pot(os.path.join(src, 'config.train'))
        shipped_pred = predict(args.tadah, shipped_pot, src,
                               os.path.join(work, 'predict_shipped'))

        retrained = {}
        train_dir = os.path.join(work, 'train')
        shutil.copytree(src, train_dir)
        run(args.tadah, ['train', '-c', 'config.train'], train_dir)
        retrained['tadah train -c config.train'] = train_dir

        problems = []
        for i, (name, d) in enumerate(retrained.items()):
            pot = os.path.join(d, 'pot_single.tadah')
            if not os.path.isfile(pot):
                problems.append(f'{name}: wrote no pot_single.tadah')
                continue
            pred = predict(args.tadah, pot, src,
                           os.path.join(work, f'predict_{i}'))
            problems += compare(name, pot, shipped, format_line(shipped_pot),
                                pred, shipped_pred, config,
                                args.inexact_build == 'ON')
    except (RuntimeError, OSError, ValueError) as e:
        print(f'FAIL: {e}')
        return 1

    if problems:
        print('FAIL: the shipped pot.tadah is not what the Quick Start '
              'commands train:\n  ' + '\n  '.join(problems))
        return 1
    print('PASS: tadah train -c config.train reproduces the shipped '
          'pot.tadah')
    return 0


if __name__ == '__main__':
    sys.exit(main())
