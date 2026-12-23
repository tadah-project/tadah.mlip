# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for docs/tools/homes.py and its table, docs/tools/homes.toml.

The synthetic cases check the rules on small tables and pages; the cases
on the table read the pages of docs/source, the generated ones as their
generators write them (the reference pages of Nested Fitting from the HPO
sources the documentation build uses).
Before the fix: every case fails, the table and homes.py do not exist.

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1]
SOURCE = TOOLS.parent / 'source'
sys.path.insert(0, str(TOOLS))
import homes  # noqa: E402

ROWS = [
    {'fact': 'Format of the training configuration', 'label': 'config_file',
     'page': 'quickstart.rst'},
    {'fact': 'Dataset format', 'label': 'dataset', 'page': 'quickstart.rst'},
    {'fact': 'Cutoff functions', 'label': 'cutoffs', 'page': 'cutoffs.rst'},
]
PAGES = {
    'quickstart.rst': '.. _config_file:\n\nConfig File\n-----------\n\n'
                      '.. _dataset:\n\nDataset Format\n--------------\n',
    'cutoffs.rst': '.. _cutoffs:\n\nCutoff Functions\n================\n',
    'nfp/overview.rst': '.. _nested_fitting:\n\nNested Fitting\n',
}


def toml_table(rows, version=1):
    lines = [f'version = {json.dumps(version)}']
    for row in rows:
        lines.append('\n[[home]]')
        lines.extend(f'{key} = {json.dumps(value)}'
                     for key, value in row.items())
    return '\n'.join(lines) + '\n'


class Fixture(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='tadah_homes_')
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.source = self.root / 'source'
        for name, text in PAGES.items():
            path = self.source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding='utf-8')
        self.table = self.root / 'homes.toml'
        self.rows = [dict(row) for row in ROWS]

    def found(self, rows=None):
        rows = self.rows if rows is None else rows
        self.table.write_text(toml_table(rows), encoding='utf-8')
        return homes.problems(homes.load(self.table),
                              homes.written_labels(self.source))


class RulesTest(Fixture):
    def test_a_table_of_labels_on_their_pages_passes(self):
        self.assertEqual(self.found(), [])

    def test_labels_are_read_from_the_label_lines(self):
        self.assertEqual(homes.written_labels(self.source), {
            'quickstart.rst': {'config_file', 'dataset'},
            'cutoffs.rst': {'cutoffs'},
            'nfp/overview.rst': {'nested_fitting'},
        })
        # A reference to a label, a comment or a target with a URL is no
        # label line.
        self.assertEqual(homes.labels_in(
            'See :ref:`dataset`.\n.. dataset\n'
            '.. _site: https://example.org\n.. _ConfigSection:\n'),
            {'configsection'})

    def test_the_labels_of_a_markdown_page_are_its_target_lines(self):
        # Before the fix: a .md page was refused in the table and not read.
        (self.source / 'contribute.md').write_text(
            '(contact)=\n\n# Contributing\n\n.. _not_a_label:\n',
            encoding='utf-8')
        self.assertEqual(homes.written_labels(self.source)['contribute.md'],
                         {'contact'})
        self.rows.append({'fact': 'Contributing', 'label': 'contact',
                          'page': 'contribute.md'})
        self.assertEqual(self.found(), [])

    def test_a_label_not_on_its_page_fails(self):
        self.rows[2]['label'] = 'cutoff_functions'
        found = self.found()
        self.assertEqual(len(found), 1, found)
        self.assertIn('cutoff_functions: not a label of cutoffs.rst', found[0])
        self.assertIn('no page has it', found[0])

    def test_a_fact_moved_to_another_page_names_where_it_went(self):
        # The section of the dataset format moves to a page of its own and
        # the table keeps the old page: the check names the page that
        # holds the label.
        (self.source / 'quickstart.rst').write_text(
            '.. _config_file:\n\nConfig File\n-----------\n',
            encoding='utf-8')
        (self.source / 'dataset.rst').write_text(
            '.. _dataset:\n\nDataset Format\n==============\n',
            encoding='utf-8')
        found = self.found()
        self.assertEqual(len(found), 1, found)
        self.assertIn('dataset: not a label of quickstart.rst; it is on '
                      'dataset.rst', found[0])
        self.rows[1]['page'] = 'dataset.rst'
        self.assertEqual(self.found(), [])

    def test_a_page_the_documentation_has_not_fails(self):
        self.rows[2]['page'] = 'cutoff.rst'
        found = self.found()
        self.assertEqual(len(found), 1, found)
        self.assertIn('page cutoff.rst is not a page', found[0])

    def test_a_fact_in_two_rows_fails(self):
        for fact in ('Dataset format', 'dataset  FORMAT'):
            with self.subTest(fact=fact):
                rows = self.rows + [{'fact': fact, 'label': 'nested_fitting',
                                     'page': 'nfp/overview.rst'}]
                found = self.found(rows)
                self.assertEqual(len(found), 1, found)
                self.assertIn('is in two rows', found[0])

    def test_a_label_named_for_two_facts_fails(self):
        # Sphinx compares labels without case.
        for label in ('dataset', 'DataSet'):
            with self.subTest(label=label):
                rows = self.rows + [{'fact': 'Units', 'label': label,
                                     'page': 'quickstart.rst'}]
                found = self.found(rows)
                self.assertEqual(len(found), 1, found)
                self.assertIn('is named for two facts', found[0])

    def test_a_table_of_another_form_is_refused(self):
        row = toml_table(ROWS[:1])
        invalid = [
            '', 'version = 1\n', 'version = 1\nhome = []\n',
            row.replace('version = 1', 'version = 2'),
            row.replace('version = 1', 'version = "1"'),
            row.replace('version = 1', 'schema = 1'),
            row + '\n[other]\n',
            row.replace('fact = ', 'topic = '),
            row.replace('label = ', 'anchor = '),
            row + 'note = "x"\n',
            row.replace('"config_file"', '""'),
            row.replace('"config_file"', '1'),
            row.replace('"config_file"', '"config file"'),
            row.replace('"Format of the training configuration"',
                        '" Format"'),
            row.replace('"Format of the training configuration"',
                        '"Format\\nof"'),
            row.replace('"quickstart.rst"', '"quickstart"'),
            row.replace('"quickstart.rst"', '"../quickstart.rst"'),
            row.replace('"quickstart.rst"', '"/quickstart.rst"'),
            'version = 1\n[home]\nfact = "a"\nlabel = "b"\npage = "c.rst"\n',
            'version = 1\n[[home]]\nfact = "a"\nlabel = "b"\n'
            'page = "c.rst"\nlabel = "d"\n',
        ]
        for text in invalid:
            with self.subTest(text=text):
                self.table.write_text(text, encoding='utf-8')
                with self.assertRaises(ValueError):
                    homes.load(self.table)
                found = homes.check(self.table, self.source)
                self.assertEqual(len(found), 1, found)

    def test_a_missing_table_fails(self):
        found = homes.check(self.root / 'missing.toml', self.source)
        self.assertEqual(len(found), 1, found)
        self.assertIn('missing.toml', found[0])


class GeneratedPagesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.labels = homes.generated_labels(SOURCE)

    def test_the_configuration_keys_page_has_the_labels_of_its_header(self):
        self.assertIn('configsection', self.labels['config/config_keys.rst'])
        self.assertIn('supportedkeys', self.labels['config/config_keys.rst'])

    def test_the_page_of_the_fitmode_block_has_its_label(self):
        # Pins: the page of the keys of FITMODE that every build reads,
        # which the build writes, has the label its generator gives it.
        # Before the fix: the page did not exist.
        self.assertEqual(self.labels['config/fitmode_keys.rst'],
                         {'fitmode_keys'})

    def test_each_reference_page_has_its_label(self):
        reference = {page: labels for page, labels in self.labels.items()
                     if page.startswith('nfp/reference/')}
        self.assertEqual(len(reference), 6, sorted(reference))
        for page, labels in reference.items():
            with self.subTest(page=page):
                self.assertIn('nfp_ref_' + Path(page).stem, labels)


class TableTest(unittest.TestCase):
    def test_the_table_exists_and_passes(self):
        self.assertTrue(homes.DEFAULT_HOMES.is_file(), homes.DEFAULT_HOMES)
        self.assertEqual(homes.check(), [])

    def test_the_table_with_a_wrong_label_fails(self):
        text = homes.DEFAULT_HOMES.read_text(encoding='utf-8')
        self.assertIn('label = "config_file"', text)
        with tempfile.TemporaryDirectory(prefix='tadah_homes_') as tmp:
            table = Path(tmp) / 'homes.toml'
            table.write_text(text.replace('label = "config_file"',
                                          'label = "config_files"'),
                             encoding='utf-8')
            found = homes.check(table)
        self.assertEqual(len(found), 1, found)
        self.assertIn('config_files: not a label of config/config_keys.rst',
                      found[0])

    def test_the_command_line_reports_and_exits_1(self):
        script = TOOLS / 'homes.py'
        ok = subprocess.run([sys.executable, '-I', '-B', str(script)],
                            capture_output=True, text=True)
        self.assertEqual((ok.returncode, ok.stderr), (0, ''))
        with tempfile.TemporaryDirectory(prefix='tadah_homes_') as tmp:
            bad = subprocess.run(
                [sys.executable, '-I', '-B', str(script),
                 '--homes', str(Path(tmp) / 'missing.toml')],
                capture_output=True, text=True)
        self.assertEqual(bad.returncode, 1)
        self.assertIn('missing.toml', bad.stderr)


if __name__ == '__main__':
    unittest.main()
