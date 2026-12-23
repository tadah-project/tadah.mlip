#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Runs the searches of a Nested Fitting page from the configuration that the
writer writes, and compares them with those of the nested fit of the three
files that it was written from.

    check_write_nested.py --manifest <docs/source/nfp/files/manifest.txt>
                          --id <id> --tadah <tadah>
                          --writer <tadah_write_fitmode> --workdir <scratch>
                          --nfp-run <the workdir of tadah_nfp_<id>>
                          --nfp ON|OFF [--three-files <three_files>]
                          [--nested <tadah_nested_three_files>]
                          [--one-program ON|OFF]

The line <id> of the manifest (nfp_docs/check_nfp_run.py describes it)
names a page and the directory its commands run in, and, for a short
variant, the searches it runs. Its commands (those of the page's bash code
blocks, check_nfp_run.line_commands) run in order, in the directory of the
line, in a copy of the manifest's directory, <workdir>/train. A search of
the page is one of two forms (check_nfp_run.command_kind):

  * a ``tadah hpo`` command, a nested fit of today's three files: it runs
    as ``tadah train -c written_nested.train``, with the options it gives
    but -c, --validation, --hpotarget and --check, and --dry-run for
    --check; first the writer of the test tree
    (fitmode_writer/write_fitmode.cpp) writes written_nested.train from its
    training configuration, its target file and its validation
    configuration. The other side of the comparison is the search of tadah
    hpo on the three files.
  * a ``tadah train`` command on a configuration of a nested fit, which the
    page ships (STRATEGY NFP in its FITMODE block): the three files of
    today that it was written from are kept in the test tree
    (<three_files>, fitmode_writer/three_files: today's files of each
    search under the directory of the manifest's files where the page held
    them, and <three_files>/searches.txt, the files of each search), and
    are copied into <workdir>/train over the files of the page. There the
    writer writes written_nested.train from them, which must hold the lines
    of the page's configuration, with the files it includes and in their
    order, comments, blank lines and empty blocks aside; then the search
    runs as the nested fit of the three files, as tadah hpo runs it, by the
    program of the test tree <nested> (fitmode_writer/
    nested_three_files.cpp): ``<nested> --config <training configuration>
    --validation <validation configuration> --hpotarget <target file>``,
    with the options the command gives but -c, and --check for --dry-run.
    The other side of the comparison is the search of tadah train on the
    page's configuration.

With --one-program ON, the side of the page of each tadah train command
on a configuration of a nested fit runs in the program <nested> too, as
``<nested> train`` with the arguments of the command: both sides of the
comparison then run the same machine code. A build that compiles the code
of the nested fit into tadah and into <nested> in two ways that round
otherwise (link-time optimisation with -ffast-math, which tests/
CMakeLists.txt reads from the configure) gives ON. The commands of the
line then run here, in <workdir>/nfp, as without a kept run, and a kept
run of tadah_nfp_<id> is read, and fails the check when it failed, but its
searches are not compared.

Every other command runs as the page gives it. searches.txt has a line per
search, ``<directory> | <-c of the page's command> | <training
configuration> | <validation configuration, or -> | <target file>``, the
directory relative to the manifest's directory, the files relative to it,
as the commands name them there; blank lines and lines starting with '#'
are comments.

The searches of the page that the runs in <workdir>/train are compared with
are those of the run of the line by the test tadah_nfp_<id>
(keep_nfp_run.py) that came before in the same run of the tests, when there
is one: <nfp-run>/kept.txt (PASSED) says how that run ended and which run
of the tests ran it (the parent process, ctest, run_of_tests()), and the
files of each of its searches are in <nfp-run>/snap/<n> (n counts the
page's searches from 1). kept.txt is read once and removed; tadah_nfp_<id>
removes it before it starts, so that a run of it that is killed leaves
none, and one of another run of the tests is not read. A kept run of
tadah_nfp_<id> that failed fails this check too. Without such a kept run,
the check says so and runs the commands of the line itself, in a second
copy, <workdir>/nfp, as the page gives them, and compares with those. The CTest fixture tadah_nfp_<id> runs tadah_nfp_<id>
first, also when tadah_write_nested_<id> is selected alone: in a run of the
tests that holds both, each search runs once as the page gives it.

Each command must exit 0, the commands of the line within its timeout
(twice that when the searches of the page run here too). After each search,
the run in <workdir>/train wrote the files that the search of the page
wrote (COMPARED: stage2_loss.tadah, stage2_params.tadah, stage2_stats.tadah,
stage2_outvar.tadah, stage2_best_loss.tadah, stage2_best_params.tadah,
stage2_best_stats.tadah, stage2_best_outvar.tadah, stage2_bounds.tsv; each row as its words, without the column IT-TIME/ms,
the time of an evaluation), each table that one of them wrote, and a
potential of the same key lines (the lines that are no comment and not
blank): best_pot.tadah of tadah hpo, pot_nfp.tadah of tadah train. A line
whose search starts from the best potential of another
line's directory (METHOD WARM, check_nfp_run.seed_lines) starts from the one
that the side of the page's run wrote there: in its own copy, the commands
of that line run first, as its page gives them; the potential is copied to
the same place of <workdir>/train before the commands of the line run.

Exit status: 0 when the runs agree; 1 with the first difference, a command
that failed or a kept run of tadah_nfp_<id> that failed; 2 for a manifest
error or a search of a configuration that searches.txt does not list; 77
for --nfp OFF (skipped: the build has no nested fit).
"""

import argparse
import os
import re
import shlex
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'nfp_docs'))
sys.path.insert(0, os.path.join(HERE, '..', 'doc_commands'))
from doc_commands import bash_commands  # noqa: E402
import check_nfp_run  # noqa: E402
import nfp_files  # noqa: E402

SKIP = 77
TABLES = ('stage2_loss.tadah', 'stage2_params.tadah', 'stage2_stats.tadah',
          'stage2_outvar.tadah', 'stage2_best_loss.tadah',
          'stage2_best_params.tadah', 'stage2_best_stats.tadah',
          'stage2_best_outvar.tadah', 'stage2_bounds.tsv')
# The files of a search that are compared, with its potential
# (POTENTIALS): those keep_nfp_run.py keeps.
COMPARED = TABLES
WRITTEN = 'written_nested.train'
# In the workdir of tadah_nfp_<id>: how the run of the line by
# keep_nfp_run.py ended, lines "id <id>", "run <run_of_tests()>", "exit
# <status>" and, when the status is not 0, "reason <its last FAIL line>".
PASSED = 'kept.txt'


class RunError(Exception):
    pass


def option(argv, names):
    '''The value of the option of *names* in *argv*, and *argv* without the
    option and its value.'''
    value, rest, i = None, [], 0
    while i < len(argv):
        a = argv[i]
        long_eq = [n for n in names if n.startswith('--')
                   and a.startswith(n + '=')]
        if long_eq:
            value = a.split('=', 1)[1]
        elif a in names and i + 1 < len(argv):
            value = argv[i + 1]
            i += 1
        else:
            rest.append(a)
        i += 1
    return value, rest


def rows(path):
    '''The rows of the table *path*, each as its words one blank apart,
    without the column IT-TIME/ms.'''
    out, drop = [], None
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            words = line.split()
            if drop is None:
                drop = (words.index('IT-TIME/ms') if 'IT-TIME/ms' in words
                        else len(words))
            out.append(' '.join(w for k, w in enumerate(words) if k != drop))
    return out


def key_lines(path):
    '''The lines of the potential *path* that are no comment and not
    blank.'''
    with open(path, encoding='utf-8') as fh:
        return [l.rstrip('\n') for l in fh
                if l.strip() and not l.lstrip().startswith('#')]


# The two sides of a comparison, by the form of the page's search: the run
# of the page (in <nfp-run> or <workdir>/nfp) and the run in <workdir>/train.
SIDES = {'nfp': ('tadah hpo', 'tadah train on the written file'),
         'train': ('tadah train on the configuration of the page',
                   'the nested fit of the three files'),
         'one': ('tadah train on the configuration of the page, in the '
                 'program of the three files',
                 'the nested fit of the three files')}
# The potentials of the two sides of SIDES: best_pot.tadah of tadah hpo,
# pot_nfp.tadah of tadah train.
POTENTIALS = {'nfp': ('best_pot.tadah', 'pot_nfp.tadah'),
              'train': ('pot_nfp.tadah', 'best_pot.tadah')}


# The rows of the legend of the labels of stage2_bounds.tsv, as their words
# one blank apart, that the nested fit of the three files and a FITMODE
# block write otherwise, each (the three files, the block): a fitted linear
# parameter is FIXWEIGHT[n] in the three files and WEIGHTS[n] under the
# block, a priority of a dataset WDBFILE[n] and <ID>.WDBFILE[n], the
# RANK_TOL of stage 1 OALGO[2] and RANK_TOL; the block refuses FIXWEIGHT,
# OALGO and a WDBFILE outside a DATA block.
LEGEND = (
    ('# label KEY[n]: the value n (1-based) of the key KEY; FIXWEIGHT[n] is '
     'WEIGHTS (n),',
     '# label KEY[n]: the value n (1-based) of the key KEY; WEIGHTS[n] is '
     'WEIGHTS (n),'),
    ('# OALGO[2] the RANK_TOL of stage 1; a key of one value other than '
     'FIXWEIGHT',
     '# <ID>.WDBFILE[n] is <ID>.WDBFILE (n), RANK_TOL is '
     'STAGE1.SOLVER.RANK_TOL (1);'),
    ('# carries no index',
     '# a key of one value other than WEIGHTS and WDBFILE carries no index'))

# A label with an index, or a column title of one cut to fit, with '*' for
# the characters left out (FIXWEI*[26] for FIXWEIGHT[26]).
INDEXED = re.compile(r'(?P<head>[A-Z]+)(?P<cut>\*?)(?P<index>\[\d+\])')


def fitmode_label(word):
    '''*word*, a word of a table of the nested fit of the three files, as a
    FITMODE block writes it: the label of a fitted linear parameter,
    FIXWEIGHT[n], is WEIGHTS[n]; a column title of the history files cut to
    fit (FIXWEI*[26]) is WEIGHTS[n] cut to the same width when it is wider,
    as those files cut a title (the index kept). Every other word as it
    is: a priority, WDBFILE[n] of the joined DBFILE lines, too, whose DATA
    block the tables of the three files do not name.'''
    m = INDEXED.fullmatch(word)
    if not m:
        return word
    head, cut, index = m.group('head', 'cut', 'index')
    if not (head == 'FIXWEIGHT' and not cut
            or cut and len(head) >= 3 and 'FIXWEIGHT'.startswith(head)):
        return word
    label = 'WEIGHTS' + index
    if cut and len(label) > len(word):
        label = label[:len(word) - len(index) - 1] + '*' + index
    return label


def fitmode_rows(rows):
    '''*rows* of a table of the nested fit of the three files as a FITMODE
    block writes them: a row of the legend LEGEND[k][0] as LEGEND[k][1],
    and each word of another row as fitmode_label() gives it.'''
    legend = dict(LEGEND)
    return [legend[r] if r in legend
            else ' '.join(fitmode_label(w) for w in r.split(' '))
            for r in rows]


def compare(a, b, search, sides=SIDES['nfp'], potentials=POTENTIALS['nfp']):
    '''The first difference between the files of the search *search* in the
    directories *a* (the run of the page) and *b* (the run in
    <workdir>/train), whose *sides* name them and whose potentials are
    *potentials*, or None. The tables of the nested fit of the three
    files, *a* when *sides* are SIDES['nfp'], else *b*, are read with the
    labels and the legend of a FITMODE block (fitmode_rows()).'''
    for name, name_b in [(t, t) for t in COMPARED] + [potentials]:
        pa, pb = os.path.join(a, name), os.path.join(b, name_b)
        if not os.path.isfile(pa) and not os.path.isfile(pb):
            continue
        if not os.path.isfile(pa) or not os.path.isfile(pb):
            return (f'{search}: {name if os.path.isfile(pa) else name_b} is '
                    f'written by '
                    f'{sides[0] if os.path.isfile(pa) else sides[1]} alone')
        read = key_lines if name == potentials[0] else rows
        ra, rb = read(pa), read(pb)
        if read is rows:
            if sides == SIDES['nfp']:
                ra = fitmode_rows(ra)
            else:
                rb = fitmode_rows(rb)
        for n in range(max(len(ra), len(rb))):
            la = ra[n] if n < len(ra) else None
            lb = rb[n] if n < len(rb) else None
            if la != lb:
                return (f'{search}: {name}, line {n + 1}: {sides[0]} gives '
                        f'{la!r}, {sides[1]} gives {lb!r}')
    return None


def read_searches(path):
    '''{(directory, configuration): (training configuration, validation
    configuration or None, target file)} of searches.txt at *path* (the
    module docstring), the directory normalised; RunError for a line out of
    its grammar.'''
    found = {}
    with open(path, encoding='utf-8') as fh:
        for number, line in enumerate(fh, 1):
            text = line.strip()
            if not text or text.startswith('#'):
                continue
            fields = [f.strip() for f in text.split('|')]
            if len(fields) != 5 or not all(fields):
                raise RunError(f'{path}:{number}: "{text}" is not <directory> '
                               '| <configuration> | <training configuration> '
                               '| <validation configuration, or -> | <target '
                               'file>')
            rdir, config, train, val, target = fields
            found[(os.path.normpath(rdir), config)] = (
                train, None if val == '-' else val, target)
    return found


def normalised_lines(path, cwd):
    '''The lines of the configuration *path* with the files it includes,
    read in *cwd* (nfp_files.configuration_lines()), each its words one
    blank apart with the key in capitals, without the blocks that hold no
    line (an OBJECTIVE or a SOLVER of comments alone).'''
    found = []
    for _, line in nfp_files.configuration_lines(path, cwd):
        text = ' '.join([line.words[0].upper()] + line.words[1:])
        if found and text == 'END' + found[-1]:
            found.pop()
            continue
        found.append(text)
    return found


def run_of_tests():
    '''The run of the tests that runs this process: its parent (ctest, or
    the shell of a run by hand), "<pid> <start>", the start as Linux gives
    it in /proc (clock ticks since boot; "-" where it cannot be read).'''
    pid = os.getppid()
    try:
        with open(f'/proc/{pid}/stat', encoding='utf-8') as fh:
            start = fh.read().rsplit(')', 1)[1].split()[19]
    except (OSError, IndexError):
        start = '-'
    return f'{pid} {start}'


def kept_run(nfp_run, rid):
    '''Whether *nfp_run* holds a run of the line *rid* by keep_nfp_run.py,
    of this run of the tests (run_of_tests()), that passed. PASSED is read
    once: it is removed. False without one, or with one of another run of
    the tests; RunError for one that failed or is not of the line.'''
    path = os.path.join(nfp_run, PASSED)
    if not os.path.isfile(path):
        return False
    with open(path, encoding='utf-8') as fh:
        fields = dict(line.rstrip('\n').partition(' ')[::2] for line in fh
                      if line.strip())
    os.remove(path)
    if fields.get('id') != rid:
        raise RunError(f'{path} is of the line {fields.get("id")!r}, not of '
                       f'{rid}')
    if fields.get('run') != run_of_tests():
        print(f'tadah hpo: the run of tadah_nfp_{rid} kept in {nfp_run} is '
              'of another run of the tests: not read', flush=True)
        return False
    if fields.get('exit') != '0':
        raise RunError(f'the run of tadah_nfp_{rid} before it exited with '
                       f'{fields.get("exit")}: '
                       f'{fields.get("reason") or "no reason given"}')
    return True


def run(args):
    runs = {r.id: r for r in check_nfp_run.parse_manifest(args.manifest)}
    if args.id not in runs:
        raise RunError(f'{args.manifest} has no run "{args.id}"')
    entry = runs[args.id]
    files = os.path.dirname(os.path.abspath(args.manifest))
    docs_source = os.path.normpath(os.path.join(files, '..', '..'))
    page = os.path.join(docs_source, entry.page)
    src_dir = os.path.join(files, entry.dir)
    page_commands = bash_commands(page)
    lines = check_nfp_run.line_commands(entry, page_commands,
                                        f'{args.manifest}:{entry.line}',
                                        src_dir)
    commands = [c for c in page_commands if c.line in lines]
    if args.nfp == 'OFF':
        print(f'SKIP: {entry.page} runs a nested fit, which needs a build '
              'with TADAH_ENABLE_SOLVERS=ON')
        return SKIP
    # The searches as the page counts them, which number the copies of
    # their files in the run of tadah_nfp_<id>.
    searches = [s for s in check_nfp_run.searches_and_predicts(
        page_commands, src_dir)[0] if s.line in lines]
    search_of_line = {s.line: s for s in searches}
    # The commands of a nested fit that the page ships as one configuration
    # (tadah train): the three files of today of each.
    nested = [c for c in commands if c.argv[1:2] == ['train']
              and check_nfp_run.nested_train(c.argv, src_dir)]
    three = None
    if nested:
        if not args.three_files:
            raise RunError(f'{entry.page} runs a configuration of a nested '
                           'fit, and no --three-files names the three files '
                           'it was written from')
        if not args.nested:
            raise RunError(f'{entry.page} runs a configuration of a nested '
                           'fit, and no --nested names the program of the '
                           'nested fit of the three files it was written '
                           'from')
        three = read_searches(os.path.join(args.three_files, 'searches.txt'))
    # The side of the page, named by the form of its searches.
    page_side = ('tadah hpo' if any(c.argv[1:2] == ['hpo'] for c in commands)
                 else 'page')
    # Both sides in the program of the three files (--one-program ON).
    one_program = args.one_program == 'ON' and bool(nested)
    tadah = os.path.abspath(args.tadah)
    writer = os.path.abspath(args.writer)
    workdir = os.path.abspath(args.workdir)
    nfp_run = os.path.abspath(args.nfp_run)
    shutil.rmtree(workdir, ignore_errors=True)
    copies = {'train': os.path.join(workdir, 'train')}
    kept = kept_run(nfp_run, entry.id)
    if kept and one_program:
        print(f'{page_side}: the run of tadah_nfp_{entry.id} before it ran '
              'tadah, and this build rounds otherwise in the program of the '
              'three files (--one-program ON): its searches are not '
              'compared', flush=True)
        kept = False
    if kept:
        # {n: the files of search n}, and the copy of the manifest's
        # directory that the run of tadah_nfp_<id> ran in.
        nfp_side = {s.n: os.path.join(nfp_run, 'snap', str(s.n))
                    for s in searches}
        run_files = os.path.join(nfp_run, 'files')
        for s in searches:
            if not os.path.isdir(nfp_side[s.n]):
                raise RunError(f'the run of tadah_nfp_{entry.id} in {nfp_run} '
                               'kept no files of '
                               f'{check_nfp_run.search_name(s)} '
                               f'({nfp_side[s.n]})')
        print(f'{page_side}: the run of tadah_nfp_{entry.id} before it, in '
              f'{nfp_run}', flush=True)
    else:
        copies['nfp'] = os.path.join(workdir, 'nfp')
        run_files = copies['nfp']
        nfp_side = {s.n: os.path.join(run_files, entry.dir) for s in searches}
        if one_program:
            print(f'{page_side}: the searches run here, in {run_files}, each '
                  'tadah train on a configuration of a nested fit in '
                  f'{os.path.basename(args.nested)}, the program of the three '
                  'files', flush=True)
        else:
            print(f'{page_side}: no run of tadah_nfp_{entry.id} before it in '
                  'this run of the tests: the searches run here, in '
                  f'{run_files}', flush=True)
    for copy in copies.values():
        shutil.copytree(files, copy)
    if nested:
        # Today's files of the searches, where the page held them.
        shutil.copytree(args.three_files, copies['train'], dirs_exist_ok=True)
    run_dir = os.path.join(copies['train'], entry.dir)
    deadline = time.monotonic() + (1 if kept else 2) * entry.timeout

    def call(argv, cwd, where):
        shown = ' '.join(shlex.quote(a) for a in argv)
        print(f'$ {shown}   ({where}, in {os.path.relpath(cwd, workdir)})',
              flush=True)
        try:
            proc = subprocess.run(argv, cwd=cwd, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, encoding='utf-8',
                                  errors='replace',
                                  timeout=max(deadline - time.monotonic(), 1))
        except subprocess.TimeoutExpired:
            raise RunError(f'`{shown}` did not end within '
                           f'{"the" if kept else "twice the"} '
                           f'{entry.timeout} s of the line') from None
        if proc.returncode != 0:
            tail = '\n'.join((proc.stdout + proc.stderr).splitlines()[-40:])
            raise RunError(f'`{shown}` exited with {proc.returncode}:\n{tail}')
        return proc

    def written(argv, cwd, where):
        '''The command of tadah train on the configuration that the writer
        writes from the files of the tadah hpo command *argv*.'''
        config, rest = option(argv[2:], ('-c', '--config'))
        validation, rest = option(rest, ('--validation',))
        target, rest = option(rest, ('--hpotarget',))
        check = '--check' in rest
        rest = [a for a in rest if a != '--check']
        call([writer, config, WRITTEN, target] +
             ([validation] if validation else []), cwd, where)
        return ([tadah, 'train', '-c', WRITTEN] + rest +
                (['--dry-run'] if check else []))

    def three_files(argv, cwd, where):
        '''The command of the nested fit of the three files that the
        configuration of the tadah train command *argv* was written from;
        first the writer writes them again, and its text must hold the lines
        of that configuration.'''
        config, rest = option(argv[2:], ('-c', '--config'))
        key = (os.path.normpath(entry.dir), config)
        if key not in three:
            raise check_nfp_run.ManifestError(
                f'{os.path.join(args.three_files, "searches.txt")} lists no '
                f'search of {config} in {entry.dir} ({where})')
        train, validation, target = three[key]
        call([writer, train, WRITTEN, target] +
             ([validation] if validation else []), cwd, where)
        shipped = normalised_lines(os.path.join(src_dir, config), src_dir)
        text = normalised_lines(os.path.join(cwd, WRITTEN), cwd)
        for n in range(max(len(shipped), len(text))):
            a = shipped[n] if n < len(shipped) else None
            b = text[n] if n < len(text) else None
            if a != b:
                raise RunError(f'{where}: line {n + 1} of {config}, its '
                               f'files included, is {a!r}; the writer writes '
                               f'{b!r} from {train}, {validation or "-"} and '
                               f'{target}')
        print(f'ok: the writer writes the lines of {config} from {train}, '
              f'{validation or "-"} and {target}', flush=True)
        check = '--dry-run' in rest
        rest = [a for a in rest if a != '--dry-run']
        return ([os.path.abspath(args.nested), '--config', train] +
                (['--validation', validation] if validation else []) +
                ['--hpotarget', target] + rest +
                (['--check'] if check else []))

    # A METHOD WARM seed in the directory of another line: the best
    # potential that the side of the page wrote there.
    for other in check_nfp_run.seed_lines(entry, list(runs.values()), files,
                                          commands):
        if not kept:
            for c in bash_commands(os.path.join(docs_source, other.page)):
                call([tadah] + c.argv[1:],
                     os.path.join(run_files, other.dir),
                     f'{other.page}:{c.line}')
        # The potential of the line's search: pot_nfp.tadah of tadah
        # train, best_pot.tadah of tadah hpo.
        seeds = [os.path.join(other.dir, name)
                 for name in nfp_files.POTENTIALS
                 if os.path.isfile(os.path.join(run_files, other.dir, name))]
        if not seeds:
            raise RunError(f'the {page_side} side wrote no potential in '
                           f'{os.path.join(run_files, other.dir)}, the seed '
                           'of a search of the line')
        for seed in seeds:
            shutil.copy2(os.path.join(run_files, seed),
                         os.path.join(copies['train'], seed))
            print(f'seed: {seed} of the {page_side} side', flush=True)
    for c in commands:
        where = f'{entry.page}:{c.line}'
        helps = '-h' in c.argv or '--help' in c.argv
        if not kept:
            program = (os.path.abspath(args.nested)
                       if one_program and c in nested and not helps
                       else tadah)
            call([program] + c.argv[1:], os.path.join(run_files, entry.dir),
                 where)
        if c.argv[1:2] == ['hpo'] and not helps:
            call(written(c.argv, run_dir, where), run_dir, where)
        elif c in nested and not helps:
            call(three_files(c.argv, run_dir, where), run_dir, where)
        else:
            call([tadah] + c.argv[1:], run_dir, where)
        search = search_of_line.get(c.line)
        if search is None:
            continue
        side = 'train' if c in nested else 'nfp'
        difference = compare(nfp_side[search.n], run_dir,
                             check_nfp_run.search_name(search),
                             SIDES['one' if one_program and side == 'train'
                                   else side], POTENTIALS[side])
        if difference:
            raise RunError(difference)
        print(f'ok: {check_nfp_run.search_name(search)} gives the same '
              'tables and potential', flush=True)
        # The commands of the page after the search (tadah predict) read
        # the potential by the name the page's search writes it with.
        page_potential, other_potential = POTENTIALS[side]
        if os.path.isfile(os.path.join(run_dir, other_potential)):
            shutil.copy2(os.path.join(run_dir, other_potential),
                         os.path.join(run_dir, page_potential))
    print(f'PASS: {len(searches)} search(es) of {entry.page} in {entry.dir}')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    for name in ('--manifest', '--id', '--tadah', '--writer', '--workdir',
                 '--nfp-run'):
        ap.add_argument(name, required=True)
    ap.add_argument('--three-files',
                    help='today\'s files of the searches of the pages that '
                         'ship a nested fit as one configuration, with '
                         'searches.txt (fitmode_writer/three_files)')
    ap.add_argument('--nested',
                    help='the program of the nested fit of three files, as '
                         'tadah hpo runs it (tadah_nested_three_files)')
    ap.add_argument('--nfp', choices=('ON', 'OFF'), required=True)
    ap.add_argument('--one-program', choices=('ON', 'OFF'), default='OFF',
                    help='ON: the side of the page of a search of a '
                         'configuration of a nested fit runs in the program '
                         'of --nested (its form train) too, for a build whose '
                         'two programs round otherwise')
    args = ap.parse_args(argv)
    try:
        return run(args)
    except check_nfp_run.ManifestError as err:
        print(f'manifest error: {err}', file=sys.stderr)
        return 2
    except (RunError, check_nfp_run.RunError) as err:
        print(f'FAIL: {err}')
        return 1


if __name__ == '__main__':
    sys.exit(main())
