# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for the labels of the published site and their check
(docs/tools/published_labels.py and published_labels.toml)."""
import copy
import hashlib
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib
import unittest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import legacy_routes  # noqa: E402
import published_labels  # noqa: E402

HAVE_DOCUTILS = importlib.util.find_spec('docutils') is not None
HAVE_PYTOMLPP = importlib.util.find_spec('pytomlpp') is not None

HEADER = """header = '''
.. _ConfigSection:

Configuration File
==================

.. _SupportedKEYS:

Supported KEYS
--------------
'''
"""


class ShippedListTest(unittest.TestCase):
    # Pins: the list holds the 223 labels of the 23 pages of release 1.5.0
    # that have labels, the 146 keys of its configuration page among them;
    # the digest checks the list itself, so a label dropped from it fails
    # here.
    def test_lists_the_labels_of_release_1_5_0(self):
        with open(published_labels.DEFAULT_LABELS, 'rb') as stream:
            self.assertEqual(tomllib.load(stream)['release'], '1.5.0')
        pages = published_labels.load()
        lines = sorted(f'{page} {label}'
                       for page, labels in pages.items() for label in labels)
        digest = hashlib.sha256(('\n'.join(lines) + '\n').encode())
        self.assertEqual((len(pages), len(lines)), (23, 223))
        self.assertEqual(len(pages['config/config_keys.html']), 148)
        self.assertEqual(digest.hexdigest(),
                         '72c9590ea68b0e6153749276b7e7f6f7f33887a2ff18234a'
                         'f816b8c5e871b2f0')

    # Pins: each label of the published site is on its page of the
    # documentation, is an anchor of its page in the redirect table, or is
    # listed there as removed from a page the site still builds.
    # Before the fix: nothing checked it; config/config_keys.html#task,
    # examples.html#cli-example-2 and quickstart.html#task-file had no
    # entry, and fail here without the table's removed.
    def test_every_published_label_has_a_page_to_land_on(self):
        self.assertEqual(published_labels.check(), [])

    # Pins: a change that removes a published label from its page, without
    # an entry in the redirect table, fails the check, which names the
    # page, the label and its id.
    def test_a_label_removed_without_an_entry_is_named(self):
        published = published_labels.load()
        routes = legacy_routes.load_routes()
        trunk = published_labels.page_labels()
        self.assertIn('train_outputs', trunk['training.html'])
        trunk['training.html'].remove('train_outputs')
        self.assertEqual(
            published_labels.problems(published, routes, trunk),
            ['training.html: label train_outputs (id train-outputs) is not '
             'on the page, and the redirect table does not list it as '
             'removed'])
        routes['removed']['training.html'].append('train-outputs')
        self.assertEqual(
            published_labels.problems(published, routes, trunk), [])

    @unittest.skipIf(not HAVE_DOCUTILS, 'docutils is not installed')
    def test_html_id_is_the_id_docutils_makes(self):
        from docutils.nodes import make_id
        for labels in published_labels.load().values():
            for label in labels:
                with self.subTest(label=label):
                    self.assertEqual(published_labels.html_id(label),
                                     make_id(label))

    # Pins: the labels read for config/config_keys.html are those its
    # generator writes for the blueprint and the registry of the FITMODE
    # block that the documentation build reads: a key of the block keeps
    # its label there.
    @unittest.skipIf(not HAVE_PYTOMLPP, 'pytomlpp is not installed')
    def test_configuration_page_labels_are_those_its_generator_writes(self):
        config = str(TOOLS.parent / 'source' / 'config')
        sys.path.insert(0, config)
        try:
            import blueprint_source
            import fitmode_registry
            import read_toml
        finally:
            sys.path.remove(config)
        fitmode = fitmode_registry.load_every_build(
            fitmode_registry.locate_mlip())
        with open(blueprint_source.locate_blueprint(), 'rb') as stream:
            page = read_toml.render(tomllib.load(stream), fitmode)
        self.assertIn('.. _dbfile:', page)
        self.assertEqual(
            published_labels.page_labels()['config/config_keys.html'],
            published_labels._LABEL_LINE.findall(page))


class CheckTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='tadah_labels_')
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.source = self.root / 'source'
        self.write('config/read_toml.py', HEADER)
        self.write('a.rst', '.. _a_top:\n\nA\n=\n\n.. include:: part.rst\n')
        self.write('part.rst', '   .. _a_part:\n\nPart\n----\n')
        self.write('sub/b.rst', '.. _B_Top:\n\nB\n=\n')
        self.blueprint = self.root / 'blueprint.toml'
        self.blueprint.write_text('[ALLOWED_KEYS.ALPHA]\n[ALLOWED_KEYS.RCUT2B]\n',
                                  encoding='utf-8')
        self.published = {'a.html': ['a_top', 'a_part'],
                          'sub/b.html': ['B_Top'],
                          'config/config_keys.html': ['ConfigSection',
                                                      'ALPHA', 'RCUT2B'],
                          'old.html': ['old_label']}
        self.routes = {'version': 1, 'pages': {'old.html': {
            'default': 'a.html', 'title': 'Old',
            'anchors': {'old-label': 'a.html#a-top'}}}}

    def write(self, name, text):
        path = self.source / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')

    def problems(self):
        trunk = published_labels.page_labels(self.source, self.blueprint)
        return published_labels.problems(self.published, self.routes, trunk)

    def test_labels_of_pages_includes_and_the_configuration_page(self):
        # A configuration page that a build left in the tree is read as
        # its generator writes it.
        self.write('config/config_keys.rst', '.. _stale:\n')
        labels = published_labels.page_labels(self.source, self.blueprint)
        self.assertEqual(labels['a.html'], ['a_top', 'a_part'])
        self.assertEqual(labels['part.html'], ['a_part'])
        self.assertEqual(labels['sub/b.html'], ['B_Top'])
        self.assertEqual(labels['config/config_keys.html'],
                         ['ConfigSection', 'SupportedKEYS', 'ALPHA', 'RCUT2B'])
        self.assertEqual(self.problems(), [])

    def test_each_kind_of_missing_label_is_named(self):
        self.write('part.rst', 'Part\n----\n')
        self.write('sub/b.rst', 'B\n=\n')
        self.blueprint.write_text('[ALLOWED_KEYS.ALPHA]\n', encoding='utf-8')
        self.routes['pages']['old.html']['anchors'] = {'other': 'a.html'}
        self.published['gone.html'] = ['gone']
        self.assertEqual(self.problems(), [
            'a.html: label a_part (id a-part) is not on the page, and the '
            'redirect table does not list it as removed',
            'config/config_keys.html: label RCUT2B (id rcut2b) is not on the '
            'page, and the redirect table does not list it as removed',
            'gone.html: label gone (id gone) is on a page that neither the '
            'documentation nor the redirect table has',
            'old.html: label old_label (id old-label) is not an anchor of its '
            'page in the redirect table',
            'sub/b.html: label B_Top (id b-top) is not on the page, and the '
            'redirect table does not list it as removed'])
        # The table's removed accepts an id of a page that the
        # documentation has, and of no other page.
        self.routes['removed'] = {'a.html': ['a-part'],
                                  'config/config_keys.html': ['rcut2b'],
                                  'gone.html': ['gone'],
                                  'sub/b.html': ['b-top']}
        self.assertEqual(len(self.problems()), 2)

    def test_the_labels_of_a_markdown_page_are_its_target_lines(self):
        # Before the fix: a .md page was not read, so its labels were not
        # on any page.
        self.write('c.md', '(c_top)=\n\n# C\n\n```{include} ../part.md\n```\n'
                   '\n.. _not_a_label:\n')
        self.published['c.html'] = ['c_top']
        self.assertEqual(
            published_labels.page_labels(self.source, self.blueprint)['c.html'],
            ['c_top'])
        self.assertEqual(self.problems(), [])

    def test_a_label_kept_under_another_spelling_of_its_id_passes(self):
        self.write('a.rst', '.. _a-top:\n\n.. _A_PART:\n')
        self.assertEqual(self.problems(), [])

    def test_command_line_reports_and_exits_1(self):
        labels = self.root / 'labels.toml'
        labels.write_text('version = 1\nrelease = "1.5.0"\n[pages]\n'
                          '"a.html" = ["a_top", "missing"]\n', encoding='utf-8')
        env = {'TADAH_CORE_SOURCE_DIR': str(self.root / 'core'),
               'PYTHONDONTWRITEBYTECODE': '1'}
        self.blueprint.parent.joinpath('core', 'blueprint').mkdir(parents=True)
        self.blueprint.rename(self.root / 'core/blueprint/blueprint_tadah.toml')
        routes = TOOLS / 'legacy_routes.toml'
        run = subprocess.run(
            [sys.executable, str(TOOLS / 'published_labels.py'),
             '--labels', str(labels), '--routes', str(routes),
             '--source', str(self.source)],
            capture_output=True, text=True, env=env, timeout=60)
        self.assertEqual(run.returncode, 1, run.stderr)
        self.assertIn('a.html: label missing (id missing) is not on the page',
                      run.stderr)
        labels.write_text(labels.read_text().replace(', "missing"', ''),
                          encoding='utf-8')
        run = subprocess.run(
            [sys.executable, str(TOOLS / 'published_labels.py'),
             '--labels', str(labels), '--routes', str(routes),
             '--source', str(self.source)],
            capture_output=True, text=True, env=env, timeout=60)
        self.assertEqual(run.returncode, 0, run.stderr)

    def test_refuses_a_list_of_another_form(self):
        valid = {'version': 1, 'release': '1.5.0',
                 'pages': {'a.html': ['a_top']}}
        self.assertEqual(published_labels.validate(copy.deepcopy(valid)),
                         {'a.html': ['a_top']})
        invalid = [
            {'version': 1, 'pages': valid['pages']},
            dict(valid, extra=1),
            dict(valid, version=2),
            dict(valid, version=True),
            dict(valid, release='latest'),
            dict(valid, pages={}),
            dict(valid, pages={'a.rst': ['a_top']}),
            dict(valid, pages={'../a.html': ['a_top']}),
            dict(valid, pages={'a.html': []}),
            dict(valid, pages={'a.html': 'a_top'}),
            dict(valid, pages={'a.html': ['bad label']}),
            dict(valid, pages={'a.html': ['a_top', 'A-TOP']}),
        ]
        for table in invalid:
            with self.subTest(table=table):
                with self.assertRaises(ValueError):
                    published_labels.validate(table)


if __name__ == '__main__':
    unittest.main()
