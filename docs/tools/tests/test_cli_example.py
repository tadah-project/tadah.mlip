# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for tests/cli_examples/check_cli_example.py, the run of a CLI example
of the documentation (tadah_cli_example_<name>): the README of the example,
which gives the commands of its page and links the page, the files of the
other examples a page's commands read (../<other example>/...), the
potential of `tadah train -o`, and the fit balance tables an example ships
(<potential>.balance.txt), which the run's potentials must have within the
tolerance the script states.

The runs use a stand-in for tadah, a Python script that writes the files
tadah writes and records each call; no tadah build is needed.

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import contextlib
import io
import os
import shutil
import stat
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, os.path.join(REPO, 'tests', 'doc_commands'))
sys.path.insert(0, os.path.join(REPO, 'tests', 'cli_examples'))
import check_cli_example  # noqa: E402

# The stand-in for tadah. In its working directory it appends its working
# directory and arguments to calls.log; an argument of -c or --config must
# name an existing file; `train` writes the potential (-o, else the file of
# an OUTFILE line of the configuration, else pot_<strategy>.tadah of its
# STRATEGY line in lower case, pot_single.tadah without one; pot.tadah
# whatever these say when the file `ignore_o` exists) with a
# training record that ends with the lines of the file `table` (none
# without it).
FAKE_TADAH = '''#!{python}
import os, sys
args = sys.argv[1:]
with open('calls.log', 'a') as fh:
    fh.write(os.getcwd() + ' ' + ' '.join(args) + '\\n')
for opt in ('-c', '--config'):
    if opt in args and not os.path.isfile(args[args.index(opt) + 1]):
        print('no such configuration: ' + args[args.index(opt) + 1])
        sys.exit(3)
if args[:1] == ['train']:
    import re
    config = open(args[args.index('-c') + 1]).read() if '-c' in args else ''
    for name in re.findall(r'^CONFIG\\s+(\\S+)', config, re.M):
        config += open(name).read()
    strategy = re.search(r'^\\s*STRATEGY\\s+(\\S+)', config, re.M | re.I)
    outfile = re.search(r'^\\s*OUTFILE\\s+(\\S+)', config, re.M | re.I)
    out = ('pot_' + (strategy.group(1).lower() if strategy else 'single') +
           '.tadah')
    if outfile:
        out = outfile.group(1)
    if '-o' in args:
        out = args[args.index('-o') + 1]
    if os.path.isfile('ignore_o'):
        out = 'pot.tadah'
    record = ['DBFILE ../ex_a/data.db']
    if os.path.isfile('table'):
        record += open('table').read().splitlines()
    with open(out, 'w') as fh:
        fh.write('# --- training record (no key is read from it) ---\\n')
        for line in record:
            fh.write('# ' + line + '\\n')
        fh.write('# --- end of training record ---\\nMODEL M_BLR BF_Linear\\n')
'''

URL = 'https://tadah.readthedocs.io/latest/examples/ex_b.html'

PAGE = '''Example B
=========

The fit below reads the files of another example:

.. code-block:: bash

   tadah train -c ../ex_a/config.train -o mine.tadah
'''

README = '''Example B
---------

A fit that reads the files of another example:

.. code-block:: bash

   tadah train -c ../ex_a/config.train -o mine.tadah

The page: https://tadah.readthedocs.io/latest/examples/ex_b.html
'''

CLI_PAGE = '''Help
====

.. code-block:: bash

   tadah --help
   tadah explain train.verbose
'''

TABLE = '''Fit balance: LAMBDA 1e-07; 14 coefficients, rank 14
  error scales: ESIGMA 1 meV/atom; FSIGMA 0.1 0 eV/Å
  quantity  dataset      n     RMSE  unit      r/sigma     share  gamma
  energy    all        100   0.1317  meV/atom   0.1317  0.005681  1.073
  force     all      16200  0.01369  eV/Å       0.1369    0.9942  11.93
  prior                                                 1.19e-04  1.001
'''

# A table of FIT LAMBDA whose first line and error scales are wrapped.
TABLE_EA = '''Fit balance: FIT LAMBDA (evidence approximation: 0.0598433); ENORM SQRT;
    8 coefficients (1 more fixed), rank 8
  error scales: ESIGMA 1 meV per sqrt(atom); FSIGMA 0.1 0.05 eV/Å;
    SSIGMA 0.5 0 GPa
  quantity  dataset      n     RMSE  unit      r/sigma     share  gamma
  energy    all        100   0.1317  meV/atom    1.215  0.005681  1.073
  force     all      16200  0.01369  eV/Å       0.1369    0.9900  5.930
  stress    all        600   0.5000  GPa         1.000  0.004319  1.000
  prior                                                 1.19e-04  1.001
'''


class CliExampleTest(unittest.TestCase):
    '''Examples ex_a (config.train, data.db) and ex_b (README.rst) in a
    scratch examples/CLI directory, and the page of ex_b.'''

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix='tadah_cli_example_')
        self.addCleanup(shutil.rmtree, self.tmp)
        self.cli = os.path.join(self.tmp, 'examples', 'CLI')
        for ex in ('ex_a', 'ex_b'):
            os.makedirs(os.path.join(self.cli, ex))
        self.put('ex_a/config.train', 'DBFILE data.db\n')
        self.put('ex_a/data.db', 'data\n')
        self.put('ex_b/README.rst', README)
        self.page = os.path.join(self.tmp, 'ex_b.rst')
        with open(self.page, 'w', encoding='utf-8') as fh:
            fh.write(PAGE)
        self.tadah = os.path.join(self.tmp, 'tadah')
        with open(self.tadah, 'w', encoding='utf-8') as fh:
            fh.write(FAKE_TADAH.format(python=sys.executable))
        os.chmod(self.tadah, os.stat(self.tadah).st_mode | stat.S_IXUSR)
        self.work = os.path.join(self.tmp, 'work')

    def put(self, rel, text):
        with open(os.path.join(self.cli, rel), 'w', encoding='utf-8') as fh:
            fh.write(text)

    def run_check(self, example='ex_b'):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), \
                contextlib.redirect_stderr(out):
            status = check_cli_example.main([
                '--tadah', self.tadah, '--page', self.page,
                '--example', os.path.join(self.cli, example), '--url', URL,
                '--workdir', self.work, '--nfp', 'ON'])
        return status, out.getvalue()

    def tree(self):
        return sorted(os.path.relpath(os.path.join(d, f), self.cli)
                      for d, _, fs in os.walk(self.cli) for f in fs)

    def test_the_files_of_another_example_are_read_where_they_are(self):
        before = self.tree()
        status, out = self.run_check()
        self.assertEqual(status, 0, out)
        run_dir = os.path.join(self.work, 'ex_b')
        with open(os.path.join(run_dir, 'calls.log'), encoding='utf-8') as fh:
            calls = fh.read().splitlines()
        self.assertEqual(calls, [
            run_dir + ' train -c ../ex_a/config.train -o mine.tadah'])
        self.assertTrue(os.path.isfile(os.path.join(run_dir, 'mine.tadah')))
        # The source tree is not written.
        self.assertEqual(self.tree(), before)

    def test_the_potential_of_the_outfile_option_must_be_written(self):
        self.put('ex_b/ignore_o', '')
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('mine.tadah was not written', out)

    def test_a_balance_table_within_its_tolerance_passes(self):
        self.put('ex_b/mine.balance.txt', TABLE)
        # Two units of the last digit of each number (4 significant digits,
        # 3 in exponent form) are within the tolerance.
        self.put('ex_b/table', TABLE.replace('0.1317  meV', '0.1319  meV')
                 .replace('1.19e-04', '1.21e-04').replace('11.93', '11.91'))
        status, out = self.run_check()
        self.assertEqual(status, 0, out)
        self.assertIn('ok: the fit balance table of mine.tadah is '
                      'mine.balance.txt', out)

    def test_a_wrapped_balance_table_within_its_tolerance_passes(self):
        self.put('ex_b/mine.balance.txt', TABLE_EA)
        # The lambda of the evidence approximation within two units of its
        # sixth digit.
        self.put('ex_b/table', TABLE_EA.replace('0.0598433', '0.0598435'))
        status, out = self.run_check()
        self.assertEqual(status, 0, out)
        self.put('ex_b/table', TABLE_EA.replace('0.0598433', '0.0598436'))
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('lambda 0.0598436, expected 0.0598433', out)

    def test_a_balance_table_outside_its_tolerance_fails(self):
        self.put('ex_b/mine.balance.txt', TABLE)
        cases = {
            ('0.1317  meV', '0.1320  meV'): 'RMSE 0.1320, expected 0.1317',
            ('1.19e-04', '1.22e-04'): 'share 1.22e-04, expected 1.19e-04',
            ('16200', '16201'): 'n 16201, expected 16200',
            ('FSIGMA 0.1 0', 'FSIGMA 0.2 0'): 'FSIGMA 0.2 0 eV/Å", expected',
            ('rank 14', 'rank 13'): 'rank 13',
            ('eV/Å ', 'GPa  '): 'unit GPa, expected eV/Å',
            ('  force     all', '  stress    all'): 'stress',
        }
        for (old, new), message in cases.items():
            with self.subTest(old=old, new=new):
                self.assertIn(old, TABLE)
                self.put('ex_b/table', TABLE.replace(old, new))
                status, out = self.run_check()
                self.assertEqual(status, 1, out)
                self.assertIn('FAIL', out)
                self.assertIn(message, out)

    def test_a_table_of_other_rows_fails(self):
        self.put('ex_b/mine.balance.txt', TABLE)
        lines = TABLE.splitlines()
        self.put('ex_b/table', '\n'.join(lines[:4] + lines[5:]) + '\n')
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('has 5 lines, mine.balance.txt 6', out)

    def test_a_potential_without_a_table_fails(self):
        self.put('ex_b/mine.balance.txt', TABLE)
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('mine.tadah has no fit balance table', out)

    def test_an_expected_table_no_command_writes_fails(self):
        self.put('ex_b/other.balance.txt', TABLE)
        self.put('ex_b/table', TABLE)
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('other.balance.txt: no tadah train command of the '
                      'page writes other.tadah', out)

    def use_page(self, command):
        '''Example B with *command* as the one command of its page and of
        its README.'''
        old = 'tadah train -c ../ex_a/config.train -o mine.tadah'
        with open(self.page, 'w', encoding='utf-8') as fh:
            fh.write(PAGE.replace(old, command))
        self.put('ex_b/README.rst', README.replace(old, command))

    # Pins: without -o, a nested fit writes pot_nfp.tadah, and the run
    # checks that file; the OUTFILE line of the FITMODE block, also in a
    # file the configuration includes, names the potential, and a table
    # the example ships for it is checked. A STRATEGY line inside an INIT
    # block is another key. Before the fix: the run checked
    # pot_single.tadah after every tadah train without -o, and a table
    # for the file of an OUTFILE line was one that no command writes.
    def test_a_nested_fit_without_o_writes_pot_nfp(self):
        self.put('ex_b/nested.train', 'FITMODE\n  strategy NFP\n'
                 '  STAGE2\n    SOLVER\n      INIT\n        STRATEGY CONFIG\n'
                 '      ENDINIT\n    ENDSOLVER\n  ENDSTAGE2\nENDFITMODE\n')
        self.use_page('tadah train -c nested.train')
        status, out = self.run_check()
        self.assertEqual(status, 0, out)
        self.assertTrue(os.path.isfile(
            os.path.join(self.work, 'ex_b', 'pot_nfp.tadah')), out)
        self.assertNotIn('pot_single.tadah', out)

    def test_the_outfile_line_names_the_potential(self):
        self.put('ex_b/arch.train', 'FITMODE  # the run\n  OUTFILE mine2.tadah\n'
                 'ENDFITMODE\n')
        self.put('ex_b/run.train', 'CONFIG arch.train\n')
        self.put('ex_b/mine2.balance.txt', TABLE)
        self.put('ex_b/table', TABLE)
        self.use_page('tadah train -c run.train')
        status, out = self.run_check()
        self.assertEqual(status, 0, out)
        self.assertIn('ok: the fit balance table of mine2.tadah is '
                      'mine2.balance.txt', out)

    def test_the_readme_must_give_the_commands_of_the_page(self):
        cases = {
            'other': README.replace('mine.tadah', 'other.tadah'),
            'none': README.replace('   tadah train', '   ls'),
            'more': README.replace('mine.tadah', 'mine.tadah\n   tadah -h'),
        }
        for name, text in cases.items():
            with self.subTest(case=name):
                self.put('ex_b/README.rst', text)
                status, out = self.run_check()
                self.assertEqual(status, 1, out)
                self.assertIn('the tadah commands of', out)
                self.assertFalse(os.path.isdir(self.work), out)

    def test_the_readme_must_link_its_page(self):
        self.put('ex_b/README.rst', README.replace('ex_b.html', 'ex_a.html'))
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('does not link its page ' + URL, out)

    def run_page(self, text):
        '''check_cli_example.py without --example: the commands of a page
        of *text* run in an empty working directory.'''
        page = os.path.join(self.tmp, 'cli.rst')
        with open(page, 'w', encoding='utf-8') as fh:
            fh.write(text)
        out = io.StringIO()
        with contextlib.redirect_stdout(out), \
                contextlib.redirect_stderr(out):
            status = check_cli_example.main([
                '--tadah', self.tadah, '--page', page,
                '--workdir', self.work, '--nfp', 'ON'])
        return status, out.getvalue()

    def test_the_commands_of_a_page_without_an_example_run(self):
        status, out = self.run_page(CLI_PAGE)
        self.assertEqual(status, 0, out)
        with open(os.path.join(self.work, 'calls.log'),
                  encoding='utf-8') as fh:
            calls = fh.read().splitlines()
        self.assertEqual(calls, [self.work + ' --help',
                                 self.work + ' explain train.verbose'])

    def test_a_command_of_a_page_without_an_example_that_fails_fails(self):
        status, out = self.run_page(
            CLI_PAGE.replace('explain train.verbose', 'train -c none'))
        self.assertEqual(status, 1, out)
        self.assertIn('FAIL: `tadah train -c none` exited with 3', out)

    def test_a_page_without_an_example_needs_a_command(self):
        status, out = self.run_page('Help\n====\n\nNo command.\n')
        self.assertEqual(status, 1, out)
        self.assertIn('has no tadah command', out)

    def test_an_example_without_a_readme_fails(self):
        os.remove(os.path.join(self.cli, 'ex_b', 'README.rst'))
        status, out = self.run_check()
        self.assertEqual(status, 1, out)
        self.assertIn('README.rst does not exist', out)


if __name__ == '__main__':
    unittest.main()
