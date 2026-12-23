#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The tests of keep_nfp_run.py and check_write_nested.py, with a fake tadah
and a fake writer of a configuration, on a manifest of their own.

    test_check_write_nested.py [-v]

The fake tadah (FAKE_TADAH) writes the tables and the potential of a
search (best_pot.tadah of ``tadah hpo``, pot_nfp.tadah or the file of -o
of ``tadah train``), for ``tadah hpo`` from its target file and for ``tadah
train`` from its configuration; the fake program of the nested fit of three
files (FAKE_NESTED) runs as the fake ``tadah hpo``, logged as ``nested``,
and its form ``train`` as the fake ``tadah train``, logged as ``nested
train``: that the fake writer (FAKE_WRITER) writes from the training
configuration and the target file, or that a page ships: a file's lines
``LOSS <x>`` and ``STATS <y>`` give the values of its tables, and ``METHOD
WARM <file>`` adds the best loss of that potential to the losses. It writes
each of its command lines to calls.log beside itself; FAKE_TADAH=rounds
adds 0.5 to the STATS of ``tadah train`` run as tadah, not in the program
of the three files, as a build whose two programs round otherwise. A test runs a line of the
manifest as tadah_nfp_<id> runs it (keep_nfp_run.py), then as
tadah_write_nested_<id> does (check_write_nested.py), or the second alone:
a kept run of tadah_nfp_<id> is used, read once; without one the searches
of the page run in check_write_nested.py; a kept run of a line that failed
fails. The pages run their searches as tadah hpo on three files (``two``,
``seed``, ``warm``), or as tadah train on a configuration of a nested fit
whose three files the directory THREE keeps (``conf``, ``warm_conf``): it
runs as the nested fit of them, and the writer's text of them is the page's
configuration. With --one-program ON the side of the page of such a
configuration runs in the program of the three files too.
"""

import contextlib
import io
import json
import os
import shutil
import stat
import sys
import tempfile
import textwrap
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_write_nested  # noqa: E402
import keep_nfp_run  # noqa: E402

FAKE_TADAH = r'''
import json, os, sys, time

here = os.path.dirname(os.path.abspath(__file__))
argv = sys.argv[1:]
with open(os.path.join(here, 'calls.log'), 'a', encoding='utf-8') as fh:
    fh.write(json.dumps(argv) + '\n')
# The form train of the program of the three files: tadah train in it.
in_nested = argv[:2] == ['nested', 'train']
if in_nested:
    argv = argv[1:]


def value(args, name):
    return args[args.index(name) + 1] if name in args else None


def keys(path):
    found = {}
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            words = line.split()
            if words[:1] in (['LOSS'], ['STATS']):
                found[words[0]] = float(words[1])
            elif words[:2] == ['METHOD', 'WARM']:
                found['WARM'] = words[2]
    return found


def tables(found, potential):
    loss, stats = found['LOSS'], found['STATS']
    if 'WARM' in found:
        with open(found['WARM'], encoding='utf-8') as fh:
            loss += float(fh.readline().split()[2])
    ms = int(time.monotonic() * 1000) % 997
    out = {
        'train.log': 'Solver status : SUCCESS\nTotal evaluations : 2\n',
        'stage2_loss.tadah': f'#ITERATION SLOT TOTAL_LOSS/N\n1 1 {loss + 1}\n'
                      f'2 1 {loss}\n',
        'stage2_params.tadah': '#ITERATION SLOT RCUT2B\n1 1 5.0\n2 1 5.5\n',
        'stage2_stats.tadah': f'#ITERATION SLOT ERMSE\n1 1 {stats + 1}\n'
                       f'2 1 {stats}\n',
        'stage2_outvar.tadah': f'#ITERATION IT-TIME/ms SLOT ERMSE\n1 {ms} 1 '
                        f'{stats + 1}\n2 {ms + 1} 1 {stats}\n',
        'stage2_best_loss.tadah': f'#IMPROVEMENT EVAL SLOT TOTAL_LOSS/N\n'
                           f'1 2 1 {loss}\n',
        'stage2_best_params.tadah': '#IMPROVEMENT EVAL SLOT RCUT2B\n1 2 1 5.5\n',
        'stage2_best_stats.tadah': f'#IMPROVEMENT EVAL SLOT ERMSE\n1 2 1 {stats}\n',
        'stage2_best_outvar.tadah': f'#IMPROVEMENT EVAL IT-TIME/ms SLOT ERMSE\n'
                             f'1 2 {ms} 1 {stats}\n',
        'stage2_bounds.tsv': 'label\tlo\thi\nRCUT2B\t4.0\t6.0\n',
        potential: f'# HPO_BEST_LOSS {loss}\n# written {ms}\n'
                   'RCUT2B 5.5\nWEIGHTS 1 2\n',
    }
    for name, text in out.items():
        with open(name, 'w', encoding='utf-8') as fh:
            fh.write(text)


if argv[:1] in (['hpo'], ['nested']):
    if '--check' not in argv:
        target = keys(value(argv, '--hpotarget'))
        if 'FAIL' in os.environ.get('FAKE_TADAH', ''):
            sys.exit(3)
        if 'nfpstats' in os.environ.get('FAKE_TADAH', ''):
            target['STATS'] += 5
        tables(target, 'best_pot.tadah')
elif argv[:1] == ['train']:
    if '--dry-run' not in argv:
        found = keys(value(argv, '-c'))
        if 'rounds' in os.environ.get('FAKE_TADAH', '') and not in_nested:
            found['STATS'] += 0.5
        tables(found, value(argv, '-o') or 'pot_nfp.tadah')
elif argv[:1] == ['predict']:
    if not os.path.isfile(value(argv, '-p')):
        sys.exit(4)
else:
    sys.exit(2)
'''

# The nested fit of three files: the fake tadah of the word nested, beside
# this program.
FAKE_NESTED = r'''
import os, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
sys.exit(subprocess.call([os.path.join(here, 'tadah'), 'nested'] +
                         sys.argv[1:]))
'''

# CONFIGURATION OUTPUT TARGET [VALIDATION]: the configuration, then the
# target file. FAKE_WRITER=stats writes another STATS value.
FAKE_WRITER = r'''
import os, sys

config, output, target = sys.argv[1:4]
text = open(config, encoding='utf-8').read() + open(target,
                                                    encoding='utf-8').read()
if os.environ.get('FAKE_WRITER') == 'stats':
    text = text.replace('STATS 2', 'STATS 7')
with open(output, 'w', encoding='utf-8') as fh:
    fh.write(text)
'''

PAGE = '''\
Page
====

.. code-block:: bash

   tadah hpo -c config.train --hpotarget a.hpo --check
   tadah hpo -c config.train --hpotarget a.hpo
   tadah hpo -c config.train --hpotarget b.hpo
'''

SEED_PAGE = '''\
Seed
====

.. code-block:: bash

   tadah hpo -c config.train --hpotarget seed.hpo
'''

WARM_PAGE = '''\
Warm
====

.. code-block:: bash

   tadah hpo -c config.train --hpotarget warm.hpo
'''

# The commands the fake tadah logs: tadah train on the written file, and
# the start of a tadah hpo command of the pages (its target file follows).
TRAIN = ['train', '-c', 'written_nested.train']
RETIRED = ['hpo', '-c', 'config.train', '--hpotarget']
STATS_DIFFER = ("FAIL: run 1 (a.hpo): stage2_stats.tadah, line 2: tadah hpo gives "
                "'1 1 3.0', tadah train on the written file gives '1 1 8.0'")

# A page that ships its nested fits as configurations, and the three files
# of today they were written from (THREE): the fake writer writes the
# training configuration, then the target file.
CONF_PAGE = '''\
Conf
====

.. code-block:: bash

   tadah train -c a.train --dry-run
   tadah train -c a.train
   tadah train -c b.train
'''

# A search of CONF_PAGE and the prediction with its potential.
PREDICT_PAGE = '''\
Predict
=======

.. code-block:: bash

   tadah train -c a.train
   tadah predict -p pot_nfp.tadah -d db.tadahdb -A
'''

WARM_CONF_PAGE = '''\
Warm conf
=========

.. code-block:: bash

   tadah train -c warm.train
'''

NESTED = 'FITMODE\nSTRATEGY NFP\nENDFITMODE\n'
SEARCHES = ('conf | a.train | config.train | config.val | a.hpo\n'
            'conf | b.train | config.train | - | b.hpo\n'
            'warm_conf | warm.train | config.train | - | warm.hpo\n')
# The nested fit of the three files of conf.
RETIRED3 = ['nested', '--config', 'config.train']
RETIRED3_A = RETIRED3 + ['--validation', 'config.val', '--hpotarget', 'a.hpo']
RETIRED3_B = RETIRED3 + ['--hpotarget', 'b.hpo']
CONF = ['train', '-c']

MANIFEST = '''\
two | nfp/page.rst | two | - | 60 | best_loss=1e-3
two_short | nfp/page.rst | two | - | 60 | best_loss=1e-3 | b.hpo
seed | nfp/seed.rst | seed | - | 60 | best_loss=1e-3
warm | nfp/warm.rst | warm | - | 60 | best_loss=1e-3
conf | nfp/conf.rst | conf | - | 60 | best_loss=1e-3
conf_short | nfp/conf.rst | conf | - | 60 | best_loss=1e-3 | b.train
warm_conf | nfp/warm_conf.rst | warm_conf | - | 60 | best_loss=1e-3
predict | nfp/predict.rst | conf | - | 60 | best_loss=1e-3 | a.train
'''


class WriteNestedTest(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='write_nested_')
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.files = os.path.join(self.tmp, 'docs', 'source', 'nfp', 'files')
        self.put('manifest.txt', MANIFEST)
        self.put('../page.rst', PAGE)
        self.put('../seed.rst', SEED_PAGE)
        self.put('../warm.rst', WARM_PAGE)
        for d in ('two', 'seed', 'warm'):
            self.put(f'{d}/config.train', 'DBFILE db.tadahdb\n')
        self.put('two/a.hpo', 'LOSS 1\nSTATS 2\n')
        self.put('two/b.hpo', 'LOSS 3\nSTATS 2\n')
        self.put('two/expected.csv',
                 'Quantity,Value\nBest loss (a.hpo),1\nBest loss (b.hpo),3\n')
        self.put('seed/seed.hpo', 'LOSS 0.5\nSTATS 2\n')
        self.put('seed/expected.csv', 'Quantity,Value\nBest loss,0.5\n')
        self.put('warm/warm.hpo',
                 'LOSS 1\nSTATS 2\nINIT\nMETHOD WARM ../seed/best_pot.tadah\n'
                 'END\n')
        self.put('warm/expected.csv', 'Quantity,Value\nBest loss,1.5\n')
        self.put('../conf.rst', CONF_PAGE)
        self.put('../predict.rst', PREDICT_PAGE)
        self.put('../warm_conf.rst', WARM_CONF_PAGE)
        self.put('conf/a.train', NESTED + 'LOSS 1\nSTATS 2\n')
        self.put('conf/b.train', NESTED + 'LOSS 3\nSTATS 2\n')
        self.put('conf/expected.csv', 'Quantity,Value\nBest loss (a.train),1\n'
                 'Best loss (b.train),3\n')
        self.put('warm_conf/warm.train', NESTED + 'LOSS 1\nSTATS 2\n'
                 'INIT\nMETHOD WARM ../seed/best_pot.tadah\nEND\n')
        self.put('warm_conf/expected.csv', 'Quantity,Value\nBest loss,1.5\n')
        self.three = os.path.join(self.tmp, 'three_files')
        for d in ('conf', 'warm_conf'):
            self.put_three(f'{d}/config.train', NESTED)
        self.put_three('conf/config.val', 'DBFILE val.tadahdb\n')
        self.put_three('conf/a.hpo', 'LOSS 1\nSTATS 2\n')
        self.put_three('conf/b.hpo', 'LOSS 3\nSTATS 2\n')
        self.put_three('warm_conf/warm.hpo', 'LOSS 1\nSTATS 2\nINIT\n'
                       'METHOD WARM ../seed/best_pot.tadah\nEND\n')
        self.put_three('searches.txt', SEARCHES)
        self.bin = os.path.join(self.tmp, 'bin')
        os.makedirs(self.bin)
        self.tadah = self.program('tadah', FAKE_TADAH)
        self.writer = self.program('writer', FAKE_WRITER)
        self.nested = self.program('nested', FAKE_NESTED)
        for name in ('FAKE_TADAH', 'FAKE_WRITER'):
            self.addCleanup(os.environ.pop, name, None)

    def put_three(self, rel, text):
        path = os.path.join(self.three, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as fh:
            fh.write(text)

    def put(self, rel, text):
        path = os.path.normpath(os.path.join(self.files, rel))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as fh:
            fh.write(textwrap.dedent(text))

    def program(self, name, text):
        path = os.path.join(self.bin, name)
        with open(path, 'w', encoding='utf-8') as fh:
            fh.write(f'#!{sys.executable}\n{text}')
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        return path

    def nfp_run_dir(self, rid):
        return os.path.join(self.tmp, 'nfp', rid)

    def run_nfp(self, rid, nfp='ON'):
        '''tadah_nfp_<rid>: (exit status, output).'''
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = keep_nfp_run.main([
                '--manifest', os.path.join(self.files, 'manifest.txt'),
                '--id', rid, '--tadah', self.tadah,
                '--workdir', self.nfp_run_dir(rid), '--nfp', nfp])
        return status, out.getvalue()

    def run_nested(self, rid, nfp='ON', three=True, one_program=None):
        '''tadah_write_nested_<rid>: (exit status, output).'''
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = check_write_nested.main([
                '--manifest', os.path.join(self.files, 'manifest.txt'),
                '--id', rid, '--tadah', self.tadah, '--writer', self.writer,
                '--workdir', os.path.join(self.tmp, 'nested', rid),
                '--nfp-run', self.nfp_run_dir(rid), '--nfp', nfp,
                '--nested', self.nested]
                + (['--three-files', self.three] if three else [])
                + (['--one-program', one_program] if one_program else []))
        return status, out.getvalue()

    def calls(self):
        '''The command lines the fake tadah ran, and forgets them.'''
        path = os.path.join(self.bin, 'calls.log')
        if not os.path.isfile(path):
            return []
        with open(path, encoding='utf-8') as fh:
            found = [json.loads(line) for line in fh]
        os.remove(path)
        return found

    def kept(self, rid):
        '''The text of kept.txt of the run of *rid*, or None.'''
        path = os.path.join(self.nfp_run_dir(rid), 'kept.txt')
        if not os.path.isfile(path):
            return None
        with open(path, encoding='utf-8') as fh:
            return fh.read()

    @staticmethod
    def searches(calls):
        return [c[c.index('--hpotarget') + 1] for c in calls
                if c[:1] in (['hpo'], ['nested']) and '--check' not in c]

    # A kept run of tadah_nfp_<id> is used.

    def test_one_run_of_the_two_tests_runs_each_search_once(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.searches(self.calls()), ['a.hpo', 'b.hpo'])
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIn('tadah hpo: the run of tadah_nfp_two before it', out)
        self.assertIn('ok: run 1 (a.hpo) gives the same tables', out)
        self.assertIn('ok: run 2 (b.hpo) gives the same tables', out)
        self.assertIn('PASS: 2 search(es)', out)
        self.assertEqual(self.calls(), [TRAIN + ['--dry-run'], TRAIN, TRAIN])

    def test_the_run_keeps_every_file_that_is_compared(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        for n in ('1', '2'):
            kept = os.listdir(os.path.join(self.nfp_run_dir('two'), 'snap', n))
            for name in check_write_nested.COMPARED + ('best_pot.tadah',):
                self.assertIn(name, kept)
        self.assertEqual(self.kept('two'), 'id two\nrun '
                         f'{check_write_nested.run_of_tests()}\nexit 0\n')

    def test_a_short_variant_reads_the_files_of_its_search(self):
        status, out = self.run_nfp('two_short')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.searches(self.calls()), ['b.hpo'])
        status, out = self.run_nested('two_short')
        self.assertEqual(status, 0, out)
        self.assertIn('ok: run 2 (b.hpo) gives the same tables', out)
        self.assertEqual(self.searches(self.calls()), [])

    def test_a_warm_seed_is_the_one_of_the_run(self):
        status, out = self.run_nfp('warm')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.searches(self.calls()), ['seed.hpo', 'warm.hpo'])
        status, out = self.run_nested('warm')
        self.assertEqual(status, 0, out)
        self.assertIn('seed: seed/best_pot.tadah of the tadah hpo side', out)
        self.assertEqual(self.calls(), [TRAIN])
        # The copy is the potential of the run (its comment line, the time
        # it was written, is that of the run's).
        with open(os.path.join(self.nfp_run_dir('warm'), 'files', 'seed',
                               'best_pot.tadah'), encoding='utf-8') as fh:
            kept = fh.read()
        with open(os.path.join(self.tmp, 'nested', 'warm', 'train', 'seed',
                               'best_pot.tadah'), encoding='utf-8') as fh:
            self.assertEqual(fh.read(), kept)

    def test_a_written_configuration_that_gives_another_table_fails(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        os.environ['FAKE_WRITER'] = 'stats'
        status, out = self.run_nested('two')
        self.assertEqual(status, 1, out)
        self.assertIn(STATS_DIFFER, out)

    def test_a_kept_run_is_read_once(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIsNone(self.kept('two'))
        self.calls()
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIn('tadah hpo: no run of tadah_nfp_two before it', out)
        self.assertEqual(self.searches(self.calls()), ['a.hpo', 'b.hpo'])

    # No kept run: the searches run with tadah hpo here.

    def test_without_a_kept_run_the_searches_run_here_once(self):
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIn('tadah hpo: no run of tadah_nfp_two before it in this '
                      'run of the tests: the searches run here', out)
        self.assertIn('ok: run 1 (a.hpo) gives the same tables', out)
        self.assertIn('ok: run 2 (b.hpo) gives the same tables', out)
        self.assertEqual(self.calls(), [
            RETIRED + ['a.hpo', '--check'], TRAIN + ['--dry-run'],
            RETIRED + ['a.hpo'], TRAIN, RETIRED + ['b.hpo'], TRAIN])

    def test_without_a_kept_run_a_short_variant_and_a_seed_run_once(self):
        status, out = self.run_nested('two_short')
        self.assertEqual(status, 0, out)
        self.assertIn('ok: run 2 (b.hpo) gives the same tables', out)
        self.assertEqual(self.calls(), [RETIRED + ['b.hpo'], TRAIN])
        status, out = self.run_nested('warm')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.calls(), [RETIRED + ['seed.hpo'],
                                        RETIRED + ['warm.hpo'], TRAIN])

    def test_without_a_kept_run_another_table_fails(self):
        os.environ['FAKE_WRITER'] = 'stats'
        status, out = self.run_nested('two')
        self.assertEqual(status, 1, out)
        self.assertIn(STATS_DIFFER, out)

    def test_a_killed_run_leaves_no_run_to_read(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        self.calls()
        with mock.patch.object(keep_nfp_run.check_nfp_run, 'main',
                               side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                self.run_nfp('two')
        self.assertIsNone(self.kept('two'))
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIn('tadah hpo: no run of tadah_nfp_two before it', out)
        self.assertEqual(self.searches(self.calls()), ['a.hpo', 'b.hpo'])

    def test_a_kept_run_of_another_run_of_the_tests_is_not_read(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        self.calls()
        path = os.path.join(self.nfp_run_dir('two'), 'kept.txt')
        with open(path, encoding='utf-8') as fh:
            text = fh.read()
        with open(path, 'w', encoding='utf-8') as fh:
            fh.write(text.replace(f'run {check_write_nested.run_of_tests()}',
                                  'run 1 2'))
        status, out = self.run_nested('two')
        self.assertEqual(status, 0, out)
        self.assertIn('is of another run of the tests: not read', out)
        self.assertIn('tadah hpo: no run of tadah_nfp_two before it', out)
        self.assertEqual(self.searches(self.calls()), ['a.hpo', 'b.hpo'])
        self.assertIsNone(self.kept('two'))

    # A kept run of a line that failed fails.

    def test_a_kept_run_that_failed_fails(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        os.environ['FAKE_TADAH'] = 'FAIL'
        status, out = self.run_nfp('two')
        self.assertEqual(status, 1, out)
        self.calls()
        status, out = self.run_nested('two')
        self.assertEqual(status, 1, out)
        self.assertIn('FAIL: the run of tadah_nfp_two before it exited with 1: '
                      'FAIL: `', out)
        self.assertIn('--hpotarget a.hpo` exited with 3:', out)
        self.assertEqual(self.calls(), [])
        self.assertIsNone(self.kept('two'))

    def test_the_files_of_an_earlier_run_are_not_read(self):
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        self.calls()
        # A run that stops before it starts again from a fresh copy: the
        # files of the earlier run stay where they were.
        self.put('two/expected.csv', 'Best loss (a.hpo),1\n')
        status, out = self.run_nfp('two')
        self.assertEqual(status, 1, out)
        self.assertTrue(os.path.isdir(os.path.join(self.nfp_run_dir('two'),
                                                   'snap', '2')))
        status, out = self.run_nested('two')
        self.assertEqual(status, 1, out)
        self.assertIn('FAIL: the run of tadah_nfp_two before it exited with 1: '
                      'FAIL: ', out)
        self.assertIn('the header row is not "Quantity,Value"', out)
        self.assertEqual(self.calls(), [])

    # A page that runs its nested fits as configurations.

    def test_a_configuration_runs_as_the_nested_fit_of_its_three_files(self):
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.calls(), [
            CONF + ['a.train', '--dry-run'], CONF + ['a.train', '--dry-run'],
            CONF + ['a.train'], CONF + ['b.train', '--dry-run'],
            CONF + ['b.train']])
        status, out = self.run_nested('conf')
        self.assertEqual(status, 0, out)
        self.assertIn('page: the run of tadah_nfp_conf before it', out)
        self.assertIn('ok: the writer writes the lines of a.train from '
                      'config.train, config.val and a.hpo', out)
        self.assertIn('ok: the writer writes the lines of b.train from '
                      'config.train, - and b.hpo', out)
        self.assertIn('ok: run 1 (a.train) gives the same tables', out)
        self.assertIn('ok: run 2 (b.train) gives the same tables', out)
        self.assertIn('PASS: 2 search(es)', out)
        self.assertEqual(self.calls(), [RETIRED3_A + ['--check'], RETIRED3_A, RETIRED3_B])

    def test_a_short_variant_of_a_configuration_runs_its_search(self):
        status, out = self.run_nfp('conf_short')
        self.assertEqual(status, 0, out)
        self.calls()
        status, out = self.run_nested('conf_short')
        self.assertEqual(status, 0, out)
        self.assertIn('ok: run 2 (b.train) gives the same tables', out)
        self.assertEqual(self.calls(), [RETIRED3_B])

    def test_a_configuration_other_than_the_writers_text_fails(self):
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 0, out)
        self.put('conf/a.train', NESTED + 'LOSS 1\nSTATS 3\n')
        status, out = self.run_nested('conf')
        self.assertEqual(status, 1, out)
        self.assertIn("FAIL: nfp/conf.rst:6: line 5 of a.train, its files "
                      "included, is 'STATS 3'; the writer writes 'STATS 2' "
                      "from config.train, config.val and a.hpo", out)

    def test_another_table_of_the_nested_fit_of_the_three_files_fails(self):
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 0, out)
        os.environ['FAKE_TADAH'] = 'nfpstats'
        status, out = self.run_nested('conf')
        self.assertEqual(status, 1, out)
        self.assertIn("FAIL: run 1 (a.train): stage2_stats.tadah, line 2: tadah train "
                      "on the configuration of the page gives '1 1 3.0', "
                      "the nested fit of the three files gives '1 1 8.0'",
                      out)

    def test_a_prediction_after_a_search_reads_the_potential_of_the_page(self):
        # Pins: on the side of the nested fit of the three files, whose search
        # writes best_pot.tadah, the tadah predict of the page after the
        # search reads pot_nfp.tadah, the potential that the page's search
        # of tadah train writes, with the potential of that side. Before
        # the potential of tadah train: both sides wrote best_pot.tadah.
        status, out = self.run_nested('predict')
        self.assertEqual(status, 0, out)
        self.assertIn('ok: run 1 (a.train) gives the same tables and '
                      'potential', out)
        self.assertIn(['predict', '-p', 'pot_nfp.tadah', '-d', 'db.tadahdb',
                       '-A'], self.calls())

    def test_without_a_kept_run_the_page_runs_here_once(self):
        status, out = self.run_nested('conf')
        self.assertEqual(status, 0, out)
        self.assertIn('page: no run of tadah_nfp_conf before it in this '
                      'run of the tests: the searches run here', out)
        self.assertEqual(self.calls(), [
            CONF + ['a.train', '--dry-run'], RETIRED3_A + ['--check'],
            CONF + ['a.train'], RETIRED3_A, CONF + ['b.train'], RETIRED3_B])

    def test_a_warm_seed_of_a_configuration_is_the_one_of_the_run(self):
        status, out = self.run_nfp('warm_conf')
        self.assertEqual(status, 0, out)
        self.assertEqual(self.searches(self.calls()), ['seed.hpo'])
        status, out = self.run_nested('warm_conf')
        self.assertEqual(status, 0, out)
        self.assertIn('seed: seed/best_pot.tadah of the page side', out)
        self.assertEqual(self.calls(), [RETIRED3 + ['--hpotarget', 'warm.hpo']])

    # A build whose two programs round otherwise (--one-program ON).

    def test_two_programs_that_round_otherwise_part(self):
        # What --one-program ON is for: tadah, which the run of
        # tadah_nfp_<id> runs, gives another table than the program of the
        # three files.
        os.environ['FAKE_TADAH'] = 'rounds'
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 0, out)
        status, out = self.run_nested('conf')
        self.assertEqual(status, 1, out)
        self.assertIn("FAIL: run 1 (a.train): stage2_stats.tadah, line 2: "
                      "tadah train on the configuration of the page gives "
                      "'1 1 3.5', the nested fit of the three files gives "
                      "'1 1 3.0'", out)

    def test_one_program_runs_the_page_in_the_program_of_the_three_files(self):
        os.environ['FAKE_TADAH'] = 'rounds'
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 0, out)
        self.calls()
        status, out = self.run_nested('conf', one_program='ON')
        self.assertEqual(status, 0, out)
        self.assertIn('page: the run of tadah_nfp_conf before it ran tadah, '
                      'and this build rounds otherwise in the program of the '
                      'three files (--one-program ON): its searches are not '
                      'compared', out)
        self.assertIn('ok: run 1 (a.train) gives the same tables', out)
        self.assertIn('ok: run 2 (b.train) gives the same tables', out)
        self.assertIn('PASS: 2 search(es)', out)
        self.assertEqual(self.calls(), [
            ['nested'] + CONF + ['a.train', '--dry-run'], RETIRED3_A + ['--check'],
            ['nested'] + CONF + ['a.train'], RETIRED3_A,
            ['nested'] + CONF + ['b.train'], RETIRED3_B])
        self.assertIsNone(self.kept('conf'))

    def test_one_program_without_a_kept_run_runs_the_page_here(self):
        status, out = self.run_nested('conf_short', one_program='ON')
        self.assertEqual(status, 0, out)
        self.assertIn('page: the searches run here, in ', out)
        self.assertIn('ok: run 2 (b.train) gives the same tables', out)
        self.assertEqual(self.calls(), [['nested'] + CONF + ['b.train'],
                                        RETIRED3_B])

    def test_one_program_a_kept_run_that_failed_fails(self):
        self.put('conf/expected.csv', 'Best loss (a.train),1\n')
        status, out = self.run_nfp('conf')
        self.assertEqual(status, 1, out)
        self.calls()
        status, out = self.run_nested('conf', one_program='ON')
        self.assertEqual(status, 1, out)
        self.assertIn('FAIL: the run of tadah_nfp_conf before it exited with 1: '
                      'FAIL: ', out)
        self.assertEqual(self.calls(), [])

    def test_one_program_leaves_a_page_of_the_retired_command_to_tadah(self):
        # No configuration of a nested fit: both sides run tadah already.
        status, out = self.run_nfp('two')
        self.assertEqual(status, 0, out)
        self.calls()
        status, out = self.run_nested('two', one_program='ON')
        self.assertEqual(status, 0, out)
        self.assertIn('tadah hpo: the run of tadah_nfp_two before it', out)
        self.assertEqual(self.calls(), [TRAIN + ['--dry-run'], TRAIN, TRAIN])

    def test_a_search_that_searches_txt_does_not_list_is_an_error(self):
        self.put_three('searches.txt', SEARCHES.replace('a.train', 'c.train'))
        status, out = self.run_nested('conf')
        self.assertEqual(status, 2, out)
        self.assertIn('lists no search of a.train in conf', out)

    def test_a_configuration_needs_its_three_files(self):
        status, out = self.run_nested('conf', three=False)
        self.assertEqual(status, 1, out)
        self.assertIn('FAIL: nfp/conf.rst runs a configuration of a nested '
                      'fit, and no --three-files names the three files it '
                      'was written from', out)
        self.assertEqual(self.calls(), [])

    def test_both_are_skipped_without_nfp(self):
        status, _ = self.run_nfp('two', nfp='OFF')
        self.assertEqual(status, 77)
        status, _ = self.run_nested('two', nfp='OFF')
        self.assertEqual(status, 77)
        self.assertEqual(self.calls(), [])


class LegendTest(unittest.TestCase):
    '''compare() reads the legend rows of the labels of the nested fit of
    the three files (FIXWEIGHT[n], OALGO[2]) as a FITMODE block writes them
    (WEIGHTS[n], <ID>.WDBFILE[n], RANK_TOL), and the label of a fitted
    linear parameter, FIXWEIGHT[n], and its column title cut to fit
    (FIXWEI*[26]) as WEIGHTS[n], on the side of the three files alone, and
    every other row as it is. Before the change the rows of the legend of
    a fitted linear parameter and a priority differed, and so did the
    label of a fitted linear parameter.'''

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.three = os.path.join(self.tmp.name, 'three')
        self.block = os.path.join(self.tmp.name, 'block')
        os.mkdir(self.three)
        os.mkdir(self.block)

    def tearDown(self):
        self.tmp.cleanup()

    def bounds(self, where, legend, row='1\tRCUT2B\t4\t6.5'):
        with open(os.path.join(where, 'stage2_bounds.tsv'), 'w',
                  encoding='utf-8') as fh:
            fh.write('# The bounds of stage 2 -- one row for each fitted '
                     'value, in the order of the solver\n'
                     + ''.join(l.replace('# ', '#                ', 1) + '\n'
                               for l in legend) + row + '\n')

    def params(self, where, titles):
        with open(os.path.join(where, 'stage2_params.tadah'), 'w',
                  encoding='utf-8') as fh:
            fh.write('#ITERATION SLOT ' + ' '.join(titles) + '\n'
                     '1 0 ' + ' '.join('1.0' for _ in titles) + '\n')

    def legends(self):
        return ([three for three, _ in check_write_nested.LEGEND],
                [block for _, block in check_write_nested.LEGEND])

    def test_the_legend_of_the_three_files_is_the_one_of_the_block(self):
        three, block = self.legends()
        self.bounds(self.three, three)
        self.bounds(self.block, block)
        for sides, a, b in (('nfp', self.three, self.block),
                            ('train', self.block, self.three),
                            ('one', self.block, self.three)):
            self.assertIsNone(check_write_nested.compare(
                a, b, 'run 1', check_write_nested.SIDES[sides]), sides)

    def test_the_legend_of_the_three_files_on_the_side_of_the_block_fails(
            self):
        three, _ = self.legends()
        self.bounds(self.three, three)
        self.bounds(self.block, three)
        self.assertIn("stage2_bounds.tsv, line 2: ", check_write_nested.compare(
            self.three, self.block, 'run 1', check_write_nested.SIDES['nfp']))

    def test_another_row_still_fails(self):
        three, block = self.legends()
        self.bounds(self.three, three)
        self.bounds(self.block, block, '1\tRCUT2B\t4\t6.6')
        self.assertIn("stage2_bounds.tsv, line 5: ", check_write_nested.compare(
            self.three, self.block, 'run 1', check_write_nested.SIDES['nfp']))

    def test_a_fitted_linear_parameter_is_named_weights(self):
        # The label of stage2_bounds.tsv and the titles of the history
        # files, whole or cut to 11 characters as tadah cuts them: WEIGHTS[26]
        # fits where FIXWEIGHT[26] is cut, WEIGHTS[100] is cut too.
        three, block = self.legends()
        self.bounds(self.three, three, '1\tFIXWEIGHT[26]\t0\t20')
        self.bounds(self.block, block, '1\tWEIGHTS[26]\t0\t20')
        for three_titles, block_titles in (
                (['FIXWEIGHT[26]'], ['WEIGHTS[26]']),
                (['FIXWEI*[26]', 'FIXWE*[100]', 'RCUT2B'],
                 ['WEIGHTS[26]', 'WEIGH*[100]', 'RCUT2B'])):
            self.params(self.three, three_titles)
            self.params(self.block, block_titles)
            for sides, a, b in (('nfp', self.three, self.block),
                                ('train', self.block, self.three)):
                self.assertIsNone(check_write_nested.compare(
                    a, b, 'run 1', check_write_nested.SIDES[sides]),
                    (sides, three_titles))

    def test_a_fitted_linear_parameter_of_the_block_is_not_renamed(self):
        # FIXWEIGHT[26] on the side of the block, and another indexed
        # label on the side of the three files, are read as they are.
        three, block = self.legends()
        self.bounds(self.three, three, '1\tFIXWEIGHT[26]\t0\t20')
        self.bounds(self.block, block, '1\tFIXWEIGHT[26]\t0\t20')
        self.assertIn("stage2_bounds.tsv, line 5: ", check_write_nested.compare(
            self.block, self.three, 'run 1', check_write_nested.SIDES['train']))
        self.bounds(self.three, three, '1\tCGRID2B[2]\t2\t3')
        self.bounds(self.block, block, '1\tWEIGHTS[2]\t2\t3')
        self.assertIn("stage2_bounds.tsv, line 5: ", check_write_nested.compare(
            self.three, self.block, 'run 1', check_write_nested.SIDES['nfp']))


if __name__ == '__main__':
    unittest.main()
