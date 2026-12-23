# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for the skip of tests/docs_layout/check_site_layout.py.

The check skips (exit status 77, a SKIP line naming the module) when a Python
module of docs/requirements.txt is not installed, also when the module is
dotted and its parent package is missing (importlib.util.find_spec raises
ModuleNotFoundError for it instead of returning None).

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, '..'))
SCRIPT = os.path.normpath(os.path.join(
    TOOLS, '..', '..', 'tests', 'docs_layout', 'check_site_layout.py'))
SKIP = 77


def run_check(requirements):
    '''Run the check on a docs tree whose requirements.txt is *requirements*;
    the interpreter stands in for Doxygen. Returns the finished process.'''
    with tempfile.TemporaryDirectory() as tmp:
        docs = os.path.join(tmp, 'docs')
        os.makedirs(os.path.join(docs, 'source'))
        os.symlink(TOOLS, os.path.join(docs, 'tools'))
        with open(os.path.join(docs, 'requirements.txt'), 'w',
                  encoding='utf-8') as fh:
            fh.write(requirements)
        return subprocess.run(
            [sys.executable, SCRIPT,
             '--docs-source', os.path.join(docs, 'source'),
             '--doxyfile', os.path.join(tmp, 'Doxyfile'),
             '--workdir', os.path.join(tmp, 'work'),
             '--doxygen', sys.executable],
            capture_output=True, text=True,
            env=dict(os.environ, PYTHONDONTWRITEBYTECODE='1'))


class AbsentModuleTest(unittest.TestCase):

    def check_skip(self, requirements, module):
        done = run_check(requirements)
        self.assertEqual(done.returncode, SKIP, done.stdout + done.stderr)
        self.assertNotIn('Traceback', done.stderr)
        self.assertIn(f'SKIP: the Python module(s) {module} of '
                      'docs/requirements.txt are not installed', done.stdout)

    def test_missing_module_is_skipped(self):
        self.check_skip('tadah_absent_module\n', 'tadah_absent_module')

    def test_module_under_a_parent_that_is_no_package_is_skipped(self):
        self.check_skip('os.tadah_absent_module\n', 'os.tadah_absent_module')

    def test_module_under_a_missing_parent_package_is_skipped(self):
        self.check_skip('tadah_absent_package.sub\n',
                        'tadah_absent_package.sub')

    def test_each_missing_module_is_named(self):
        self.check_skip('tadah_absent_one\ntadah_absent_package.sub\n',
                        'tadah_absent_one, tadah_absent_package.sub')


if __name__ == '__main__':
    unittest.main()
