# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for docs/source/config/read_anneal_keys.py (the ANNEAL key tables).

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import importlib
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.normpath(os.path.join(HERE, '..', '..'))
CONFIG = os.path.join(DOCS, 'source', 'config')

HAVE_TOMLLIB = importlib.util.find_spec('tomllib') is not None
HAVE_DOCUTILS = importlib.util.find_spec('docutils') is not None

# Imports the script with tomllib blocked, as on Python 3.10 and older: a
# None entry in sys.modules makes `import tomllib` raise ImportError.
BLOCKED_IMPORT = (
    "import sys\n"
    "sys.modules['tomllib'] = None\n"
    "sys.path.insert(0, {config!r})\n"
    "import read_anneal_keys\n")


class ReadAnnealKeysPythonTest(unittest.TestCase):
    def test_python_without_tomllib_stops_with_a_clear_message(self):
        # Pins: without tomllib (Python 3.10 and older) the script -- which
        # read_solvers_registry.py imports for every docs build -- exits
        # non-zero as it is imported, with a message that it needs Python 3.11 or later, that
        # it reads HPO's blueprint/anneal_keys.toml with tomllib, and which
        # Python it is; no traceback, nothing written to the working
        # directory, and no fallback to the third-party toml package
        # (docs/requirements.txt installs it for generate_cli.py).
        # Before the fix: the import fell back to toml and succeeded (exit
        # 0, no message); without toml installed it failed with a traceback,
        # "ModuleNotFoundError: No module named 'toml'".
        with tempfile.TemporaryDirectory() as tmp:
            r = subprocess.run(
                [sys.executable, '-c', BLOCKED_IMPORT.format(config=CONFIG)],
                cwd=tmp, capture_output=True, text=True,
                env=dict(os.environ, PYTHONDONTWRITEBYTECODE='1'))
            self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn('read_anneal_keys.py needs Python 3.11 or later: '
                          "it reads HPO's blueprint/anneal_keys.toml with "
                          'tomllib, which Python %d.%d does not have'
                          % sys.version_info[:2], r.stderr)
            self.assertIn(sys.executable, r.stderr)
            self.assertNotIn('Traceback', r.stderr)
            self.assertEqual(os.listdir(tmp), [])

    @unittest.skipIf(not HAVE_TOMLLIB,
                     'tomllib needs Python 3.11 or later, as the docs do')
    def test_the_registry_is_read_with_tomllib(self):
        # Pins: with tomllib (Python 3.11 and later) the script imports
        # without side effects and reads a TOML file with it.
        # Before the fix: passes as well (a pin; tomllib was the first
        # choice).
        sys.path.insert(0, CONFIG)
        try:
            rak = importlib.import_module('read_anneal_keys')
        finally:
            sys.path.remove(CONFIG)
        import tomllib
        self.assertIs(rak.tomllib, tomllib)
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'keys.toml')
            with open(path, 'w') as fh:
                fh.write('[[key]]\nname = "NT"\nrank = 2\n')
            self.assertEqual(rak._load(path),
                             {'key': [{'name': 'NT', 'rank': 2}]})


@unittest.skipIf(not HAVE_TOMLLIB,
                 'tomllib needs Python 3.11 or later, as the docs do')
@unittest.skipIf(not HAVE_DOCUTILS,
                 'docutils is required to verify rendered table structure')
class ReadAnnealKeysTableTest(unittest.TestCase):
    def test_reference_cells_preserve_defaults_values_and_constraints(self):
        from docutils import nodes
        from docutils.core import publish_doctree

        sys.path.insert(0, CONFIG)
        try:
            rak = importlib.import_module('read_anneal_keys')
        finally:
            sys.path.remove(CONFIG)

        kinds = ['serial', 'pt', 'pa']
        data = {
            'key': [
                dict(name='COUNT', type='count', kinds=kinds,
                     group='budget', rank=1, default=4, default_serial=6,
                     min=1, doc='Number of repetitions.'),
                dict(name='SCALE', type='float', kinds=kinds,
                     group='steps', rank=1, default=0.25, min=0, max=1,
                     doc='Proposal scale.'),
                dict(name='MODE', type='enum', kinds=kinds,
                     group='init', rank=1, default='LOCAL',
                     values=['LOCAL', 'GLOBAL'], doc='Initialisation mode.'),
                dict(name='ACTIVE', type='bool', kinds=kinds,
                     group='init', rank=2, default=1,
                     doc='Enables proposal adaptation.'),
            ],
            'rule': [
                dict(type='requires_flag', key='SCALE', flag='ACTIVE'),
                dict(type='conflicts_flag', key='COUNT', flag='ACTIVE'),
                dict(type='unused_when_set', key='ACTIVE', other='COUNT'),
                dict(type='unused_when_flag_off', key='SCALE', flag='ACTIVE'),
                dict(type='requires_enum', key='SCALE',
                     enum_key='MODE', value='LOCAL'),
            ],
        }
        for kind in kinds:
            with self.subTest(kind=kind):
                tree = publish_doctree(rak.render(kind, data),
                                       settings_overrides={'halt_level': 2})
                tables = list(tree.findall(nodes.table))
                self.assertEqual(len(tables), 3)
                actual = {}
                for table in tables:
                    columns = list(table.findall(nodes.colspec))
                    self.assertEqual([c['colwidth'] for c in columns],
                                     [28, 72])
                    rows = list(table.findall(nodes.row))
                    self.assertEqual([c.astext() for c in rows[0].children],
                                     ['Key', 'Reference'])
                    for row in rows[1:]:
                        self.assertEqual(len(row.children), 2)
                        key, reference = row.children
                        self.assertTrue(all(isinstance(p, nodes.paragraph)
                                            for p in reference.children))
                        self.assertNotIn(key.astext(), actual)
                        actual[key.astext()] = [p.astext()
                                                for p in reference.children]
                expected = {
                    'COUNT': [
                        'Default: ' + ('6' if kind == 'serial' else '4'),
                        'Values: >= 1',
                        'Number of repetitions. Refused when ACTIVE is ON.',
                    ],
                    'SCALE': [
                        'Default: 0.25', 'Values: [0, 1]',
                        'Proposal scale. Refused unless ACTIVE is ON. '
                        'Refused unless MODE is LOCAL.',
                    ],
                    'MODE': [
                        'Default: LOCAL', 'Values: LOCAL | GLOBAL',
                        'Initialisation mode.',
                    ],
                    'ACTIVE': [
                        'Default: ON', 'Values: ON | OFF',
                        'Enables proposal adaptation. '
                        'Refused when COUNT is set.',
                    ],
                }
                self.assertEqual(actual, expected)

    def test_auto_is_listed_for_the_kinds_that_accept_it(self):
        # A key's AUTO token is a value of the kinds in its auto_kinds (all
        # its kinds when the field is absent): CHAIN_LENGTH and NT take AUTO
        # in the serial TADAH:ANNEAL only, so the TADAH:ANNEAL_PA table
        # lists integers >= 1 for them. The shipped registry is read too.
        # Before the fix: every kind of an AUTO key listed AUTO, which
        # TADAH:ANNEAL_PA accepted and resolved to 0 evaluations per
        # temperature step.
        sys.path.insert(0, CONFIG)
        try:
            rak = importlib.import_module('read_anneal_keys')
        finally:
            sys.path.remove(CONFIG)
        key = dict(name='LEN', type='count', kinds=['serial', 'pa'],
                   group='steps', rank=1, default_pa=50, min=1,
                   accepts_auto=0.0, auto_kinds=['serial'],
                   doc='Proposals per rung.')
        self.assertEqual(rak.range_for(key, 'serial'), '>= 1 | ``AUTO``')
        self.assertEqual(rak.range_for(key, 'pa'), '>= 1')
        everywhere = dict(key)
        del everywhere['auto_kinds']
        self.assertEqual(rak.range_for(everywhere, 'pa'), '>= 1 | ``AUTO``')
        data = rak._load(rak.locate_toml())
        for name in ('CHAIN_LENGTH', 'NT'):
            with self.subTest(key=name):
                k = next(k for k in data['key'] if k['name'] == name)
                self.assertIn('``AUTO``', rak.range_for(k, 'serial'))
                self.assertNotIn('AUTO', rak.range_for(k, 'pa'))


    def test_a_default_in_words_comes_from_the_registry(self):
        # Pins: a default that is no value (a calibration, a rule of other
        # keys) is the default_doc of the registry, for every kind of the
        # key or for one kind (default_doc_<kind>), with its key names and
        # tokens as literals; a key that a kind refuses (a kind_reject
        # rule) has no row in that kind's table; a kind with neither a
        # default nor a default_doc stops the generator. The shipped
        # registry gives T_INIT its calibration and RESET_TO_BEST no row
        # for TADAH:ANNEAL_PA, and every ON/OFF key a default ON or OFF.
        # Before the fix: the texts were a table of this script, a key
        # missing from it read "Default: auto", a token the key refuses,
        # and the TADAH:ANNEAL_PA table listed RESET_TO_BEST, which
        # TADAH:ANNEAL_PA refuses.
        sys.path.insert(0, CONFIG)
        try:
            rak = importlib.import_module('read_anneal_keys')
        finally:
            sys.path.remove(CONFIG)
        kinds = ['serial', 'pt', 'pa']
        temp = dict(name='T_START', type='float', kinds=kinds, group='budget',
                    rank=1, default_doc='calibrated with probes',
                    default_doc_pt='T_HOT divided by LADDER_SPAN',
                    doc='Starting temperature.')
        reset = dict(name='RESET', type='bool', kinds=kinds, group='steps',
                     rank=1, default_doc_serial='OFF; ON with CORANA ON',
                     default_doc_pt='OFF', doc='Moves back to the best.')
        self.assertEqual(rak.default_for(temp, 'serial'),
                         'calibrated with probes')
        self.assertEqual(rak.default_for(temp, 'pt'),
                         '``T_HOT`` divided by ``LADDER_SPAN``')
        self.assertEqual(rak.default_for(reset, 'serial'),
                         '``OFF``; ``ON`` with ``CORANA ON``')
        with self.assertRaises(Exception) as caught:
            rak.default_for(reset, 'pa')
        self.assertIn('RESET', str(caught.exception))
        data = {'key': [temp, reset],
                'rule': [dict(type='kind_reject', key='RESET', kind='pa',
                              msg='refused')]}
        self.assertNotIn('``RESET``', rak.render('pa', data))
        self.assertIn('``RESET``', rak.render('pt', data))

        shipped = rak._load(rak.locate_toml())
        by_name = {k['name']: k for k in shipped['key']}
        self.assertEqual(rak.default_for(by_name['T_INIT'], 'serial'),
                         'calibrated with probes')
        self.assertNotIn('``RESET_TO_BEST``', rak.render('pa', shipped))
        for kind in kinds:
            text = rak.render(kind, shipped)
            with self.subTest(kind=kind):
                self.assertNotIn('Default: auto', text)
            for k in shipped['key']:
                if k['type'] != 'bool' or kind not in k['kinds']:
                    continue
                if any(r['type'] == 'kind_reject' and r['key'] == k['name']
                       and r['kind'] == kind for r in shipped['rule']):
                    continue
                with self.subTest(kind=kind, key=k['name']):
                    self.assertRegex(rak.default_for(k, kind),
                                     r'^``(ON|OFF)``')



def conf_exclude_patterns():
    '''The list docs/source/conf.py assigns to exclude_patterns.'''
    import ast
    with open(os.path.join(DOCS, 'source', 'conf.py'), encoding='utf-8') as fh:
        tree = ast.parse(fh.read())
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(
                isinstance(target, ast.Name) and target.id == 'exclude_patterns'
                for target in node.targets):
            return ast.literal_eval(node.value)
    return []


@unittest.skipIf(not HAVE_TOMLLIB,
                 'tomllib needs Python 3.11 or later, as the docs do')
class FragmentsAreNotPagesTest(unittest.TestCase):
    # Pins: the fragments that read_anneal_keys.py writes when it runs as a
    # script (config/anneal_keys_serial.rst, _pt.rst and _pa.rst), which no
    # page includes, are left out of the pages by conf.py's
    # exclude_patterns, so a checkout that holds them, from a build that
    # generated them or a run of the script, builds with sphinx-build -W.
    # Before the fix: exclude_patterns did not cover them, and the build
    # warned "document isn't included in any toctree" for each.
    def test_conf_excludes_the_fragments_of_the_script(self):
        import fnmatch
        sys.path.insert(0, CONFIG)
        try:
            rak = importlib.import_module('read_anneal_keys')
        finally:
            sys.path.remove(CONFIG)
        patterns = conf_exclude_patterns()
        for fname, _label in rak.KINDS.values():
            name = 'config/' + fname
            with self.subTest(name=name):
                self.assertTrue(any(fnmatch.fnmatch(name, pattern)
                                    for pattern in patterns), patterns)


if __name__ == '__main__':
    unittest.main()
