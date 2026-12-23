#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Runs a CLI example of the documentation, as its page says.

    check_cli_example.py --tadah <tadah> --page <docs/source/examples/NAME.rst>
                         --example <examples/CLI/NAME> --url <URL of the page>
                         --workdir <scratch> --nfp ON|OFF

The page holds the example's text and commands; the README.rst of the
example directory says what it shows, gives the same commands and links
the page. The README must give the ``tadah`` commands of the page, in the
same order, and name the page by <URL>.

The example directory is copied to <workdir>/<NAME> (the source tree is
never written), and every other directory beside it (the other examples)
is linked into <workdir>, so that a command can read the files of
another example where they are (``../other/tdata.db``). Every ``tadah``
command in the ``.. code-block:: bash`` blocks of the page runs in
<workdir>/<NAME>, in order, with <tadah> in place of ``tadah``. Each
command must exit 0, and, unless it asks for help (-h, --help):

  * after ``tadah train``: the potential it writes exists: the file of
    -o/--outfile, else the file of the OUTFILE line of the FITMODE block of
    its configuration, else pot_<strategy>.tadah, the strategy of the
    STRATEGY line of the block in lower case (pot_single.tadah without one,
    pot_nfp.tadah under STRATEGY NFP);
  * after ``tadah hpo``: best_pot.tadah exists and stage2_best_loss.tadah has at
    least one row -- an hpo run in which every evaluation fails still exits
    0, with no best at all.

An example may ship the fit balance table of a potential a ``tadah train``
command writes: <stem>.balance.txt for <stem>.tadah, the table as tadah
prints it, which the documentation quotes. The table of the training record
of the potential the run writes must have its lines: the same words, counts
and error scales (its first lines, to the column header, word for word),
and each other number (RMSE, r/sigma, share, gamma, the lambda of the
evidence approximation) within two units of the last digit the expected
table prints (4 significant digits, 3 in exponent form, 6 for the lambda).
An expected table that no command of the page writes is an error.

A page without a ``tadah`` command is an error. An example that runs
``tadah hpo`` needs a build with TADAH_ENABLE_SOLVERS; with --nfp OFF it runs
nothing and exits 77, which CTest reports as Skipped.

Without --example (and --url), the page has no example directory and no
README, and it may ship no balance table: its commands run in an empty
<workdir>, with the same checks (the CLI page, whose commands ask for
help).
"""
import argparse
import glob
import math
import os
import re
import shlex
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                '..', 'doc_commands'))
from doc_commands import tadah_commands  # noqa: E402

SKIP = 77
RECORD_OPEN = '# --- training record (no key is read from it) ---'
RECORD_END = '# --- end of training record ---'
BALANCE = '.balance.txt'
# The columns of a row: quantity, dataset, n, RMSE, unit, r/sigma, share,
# gamma (the error scales are a line of their own above the header).
COLUMNS = ['quantity', 'dataset', 'n', 'RMSE', 'unit', 'r/sigma', 'share',
           'gamma']


def readme_commands(path):
    '''The `tadah` command lines of the bash code blocks of the rst file
    *path* (a page or a README), in order (doc_commands.py).'''
    return tadah_commands(path)


def data_rows(path):
    with open(path, encoding='utf-8') as fh:
        return [l for l in fh if l.strip() and not l.lstrip().startswith('#')]


def option(argv, *names):
    '''The value of the first of the options *names* in *argv*, or None.'''
    for i, a in enumerate(argv[:-1]):
        if a in names:
            return argv[i + 1]
    return None


# The blocks that open inside a FITMODE block on a line of their name alone,
# besides STAGE1, STAGE2, ...: only a line directly in FITMODE is a run
# setting, and STRATEGY in an INIT block is another key.
FITMODE_BLOCKS = ('DATA', 'OBJECTIVE', 'SOLVER', 'INIT', 'NOISE', 'EXPLORE',
                  'INNER', 'RESTART')


def fitmode_settings(cwd, path, keys=None):
    '''The values of the lines STRATEGY and OUTFILE directly in the FITMODE
    block of the configuration *path* and of the files it includes with
    CONFIG, each path read from the working directory *cwd*, as tadah reads
    them; a key in any letter case, comments and continued lines as tadah
    reads them.'''
    keys = {} if keys is None else keys
    try:
        with open(os.path.join(cwd, path), encoding='utf-8') as fh:
            text = re.sub(r'\\[ \t]*(#[^\n]*)?\n', '', fh.read())
    except OSError:
        # A file tadah could not read either: the command failed already.
        return keys
    depth = 0
    for line in text.splitlines():
        words = line.split('#', 1)[0].split()
        if not words:
            continue
        key = words[0].upper()
        if depth == 0:
            if key == 'CONFIG' and len(words) > 1:
                fitmode_settings(cwd, words[1], keys)
            elif key == 'FITMODE' and len(words) == 1:
                depth = 1
        elif len(words) == 1 and (key in FITMODE_BLOCKS or
                                  re.fullmatch(r'STAGE\d+', key)):
            depth += 1
        elif len(words) == 1 and key.startswith('END'):
            depth -= 1
        elif depth == 1 and key in ('STRATEGY', 'OUTFILE') and len(words) > 1:
            keys[key] = words[1]
    return keys


def train_output(argv, cwd):
    '''The potential that the `tadah train` command *argv*, run in *cwd*,
    writes: the file of -o/--outfile, else that of the OUTFILE line of its
    FITMODE block, else pot_<strategy>.tadah.'''
    out = option(argv, '-o', '--outfile')
    if out:
        return out
    config = option(argv, '-c', '--config')
    keys = fitmode_settings(cwd, config) if config else {}
    if 'OUTFILE' in keys:
        return keys['OUTFILE']
    return 'pot_' + keys.get('STRATEGY', 'SINGLE').lower() + '.tadah'


def record_table(path):
    '''The lines of the fit balance table of the training record of the
    potential *path*: from its "Fit balance:" line to the end of the
    record, without the leading "# ".'''
    with open(path, encoding='utf-8') as fh:
        lines = fh.read().splitlines()
    table, inside = [], False
    for line in lines:
        if line == RECORD_OPEN:
            inside = True
        elif line == RECORD_END:
            inside = False
        elif inside:
            text = line[2:] if line.startswith('# ') else line[1:]
            if table or text.startswith('Fit balance:'):
                table.append(text)
    return table


def unit_of_last_digit(text, digits):
    '''One unit of the last digit of the number *text*, printed with
    *digits* significant digits (fewer in exponent form: digits - 1).'''
    v = float(text)
    if v == 0.0:
        return 0.0
    sig = digits - 1 if 'e' in text.lower() else digits
    return 10.0 ** (math.floor(math.log10(abs(v))) - (sig - 1))


def compare_number(name, got, want, digits, where):
    '''A failure, or None: *got* is not *want* within two units of the last
    digit of *want* ("-" only as "-").'''
    if want == '-' or got == '-':
        return None if got == want else f'{where}: {name} {got}, expected {want}'
    try:
        g, w = float(got), float(want)
    except ValueError:
        return f'{where}: {name} {got}, expected {want}'
    if abs(g - w) > 2.0 * unit_of_last_digit(want, digits) * (1 + 1e-9):
        return (f'{where}: {name} {got}, expected {want} (within two units '
                f'of its last digit)')
    return None


def compare_tables(got, want, potential, expected):
    '''The failures of the table *got* of *potential* against the table
    *want* of the file *expected*.'''
    if len(got) != len(want):
        return [f'the fit balance table of {potential} has {len(got)} '
                f'lines, {expected} {len(want)}:\n' + '\n'.join(got)]
    fails = []
    header = False  # past the column header
    for k, (g_line, w_line) in enumerate(zip(got, want)):
        where = f'{expected}:{k + 1}'
        g, w = g_line.split(), w_line.split()
        if not header and w[:1] != ['quantity']:
            # Fit balance: LAMBDA <l>, or FIT LAMBDA (evidence
            # approximation: <x>); ...,
            # the lines that continue it and those of the error scales.
            m_g = re.search(r'approximation: (\S+)\);', g_line)
            m_w = re.search(r'approximation: (\S+)\);', w_line)
            if m_g and m_w:
                f = compare_number('lambda', m_g.group(1), m_w.group(1), 6,
                                   where)
                if f:
                    fails.append(f)
                g_line = g_line.replace(m_g.group(1), '')
                w_line = w_line.replace(m_w.group(1), '')
            if g_line.split() != w_line.split():
                fails.append(f'{where}: "{g_line}", expected "{w_line}"')
            continue
        if w[:1] == ['quantity']:
            header = True
            if g != w:
                fails.append(f'{where}: "{g_line}", expected "{w_line}"')
            continue
        if g[:1] == ['prior'] or w[:1] == ['prior']:
            if g[:1] != w[:1] or len(g) != len(w) or len(w) != 3:
                fails.append(f'{where}: "{g_line}", expected "{w_line}"')
                continue
            for name, a, b in zip(('share', 'gamma'), g[1:], w[1:]):
                f = compare_number(name, a, b, 4, where)
                if f:
                    fails.append(f)
            continue
        if not g or not w or g[0] != w[0]:
            fails.append(f'{where}: quantity {g[:1]}, expected {w[:1]}: '
                         f'"{g_line}"')
            continue
        if len(g) != len(w) or len(w) != len(COLUMNS):
            fails.append(f'{where}: "{g_line}", expected "{w_line}"')
            continue
        for name, i in (('dataset', 1), ('n', 2), ('unit', 4)):
            if g[i] != w[i]:
                fails.append(f'{where}: {name} {g[i]}, expected {w[i]}')
        for name, i in (('RMSE', 3), ('r/sigma', 5), ('share', 6),
                        ('gamma', 7)):
            f = compare_number(name, g[i], w[i], 4, where)
            if f:
                fails.append(f)
    return fails


def link_siblings(example, workdir):
    '''Links every directory beside *example* into *workdir*.'''
    parent = os.path.dirname(os.path.abspath(example))
    name = os.path.basename(os.path.abspath(example))
    for other in sorted(os.listdir(parent)):
        src = os.path.join(parent, other)
        if other != name and os.path.isdir(src):
            os.symlink(src, os.path.join(workdir, other))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--tadah', required=True)
    ap.add_argument('--page', required=True)
    ap.add_argument('--example')
    ap.add_argument('--url')
    ap.add_argument('--workdir', required=True)
    ap.add_argument('--nfp', required=True, choices=('ON', 'OFF'))
    args = ap.parse_args(argv)

    page = args.page
    commands = readme_commands(page)
    if not commands:
        print(f'FAIL: {page} has no tadah command in a bash code block')
        return 1
    if (args.example is None) != (args.url is None):
        print('FAIL: --example and --url go together')
        return 1
    if args.nfp == 'OFF' and any(c[1:2] == ['hpo'] for c in commands):
        print(f'SKIP: {page} runs tadah hpo, which needs a build with '
              'TADAH_ENABLE_SOLVERS=ON')
        return SKIP
    if args.example is None:
        return run(args, page, commands, None, {})
    readme = os.path.join(args.example, 'README.rst')
    if not os.path.isfile(readme):
        print(f'FAIL: {readme} does not exist')
        return 1
    if readme_commands(readme) != commands:
        print(f'FAIL: the tadah commands of {readme} are not those of '
              f'{page}:\n' + '\n'.join(
                  ' '.join(shlex.quote(a) for a in argv)
                  for argv in readme_commands(readme)))
        return 1
    with open(readme, encoding='utf-8') as fh:
        if args.url not in fh.read():
            print(f'FAIL: {readme} does not link its page {args.url}')
            return 1

    # The tables the example expects, by the potential that has them.
    expected = {os.path.basename(p)[:-len(BALANCE)] + '.tadah': p
                for p in glob.glob(os.path.join(args.example, '*' + BALANCE))}
    written = {train_output(argv, args.example)
               for argv in commands if argv[1:2] == ['train']}
    orphans = [p for pot, p in sorted(expected.items()) if pot not in written]
    if orphans:
        for p in orphans:
            stem = os.path.basename(p)[:-len(BALANCE)]
            print(f'FAIL: {os.path.basename(p)}: no tadah train command of '
                  f'the page writes {stem}.tadah')
        return 1
    return run(args, page, commands, args.example, expected)


def run(args, page, commands, example, expected):
    '''Runs *commands* of *page* in a scratch copy of the directory
    *example* (an empty directory when it is None) and checks them.'''
    shutil.rmtree(args.workdir, ignore_errors=True)
    os.makedirs(args.workdir)
    if example is None:
        rundir = args.workdir
    else:
        rundir = os.path.join(args.workdir,
                              os.path.basename(os.path.abspath(example)))
        shutil.copytree(example, rundir)
        link_siblings(example, args.workdir)
    for argv in commands:
        shown = ' '.join(shlex.quote(a) for a in argv)
        print(f'$ {shown}', flush=True)
        proc = subprocess.run([args.tadah] + argv[1:], cwd=rundir,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=600)
        tail = '\n'.join(proc.stdout.splitlines()[-40:])
        if proc.returncode != 0:
            print(f'FAIL: `{shown}` exited with {proc.returncode}:\n{tail}')
            return 1
        missing, fails, oks = [], [], []
        if '-h' in argv or '--help' in argv:
            pass
        elif argv[1:2] == ['train']:
            pot = train_output(argv, rundir)
            path = os.path.join(rundir, pot)
            if not os.path.isfile(path):
                missing.append(f'{pot} was not written')
            elif pot in expected:
                with open(expected[pot], encoding='utf-8') as fh:
                    want = fh.read().splitlines()
                got = record_table(path)
                name = os.path.basename(expected[pot])
                if not got:
                    fails.append(f'{pot} has no fit balance table in its '
                                 f'training record ({name} expects one)')
                else:
                    fails += compare_tables(got, want, pot, name)
                    if not fails:
                        oks.append(f'ok: the fit balance table of {pot} is '
                                   f'{name}')
        elif argv[1:2] == ['hpo']:
            if not os.path.isfile(os.path.join(rundir, 'best_pot.tadah')):
                missing.append('best_pot.tadah was not written')
            best = os.path.join(rundir, 'stage2_best_loss.tadah')
            if not os.path.isfile(best) or not data_rows(best):
                missing.append('stage2_best_loss.tadah has no row: no evaluation '
                               'gave a best (see train.log)')
        if missing:
            print(f'FAIL: `{shown}` exited with 0, but '
                  + '; '.join(missing) + f':\n{tail}')
            return 1
        if fails:
            for f in fails:
                print(f'FAIL: {f}')
            return 1
        for ok in oks:
            print(ok)
        print('ok (exit 0)', flush=True)
    print(f'PASS: {len(commands)} command(s) of {page}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
