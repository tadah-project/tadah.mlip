# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for docs/source/config/read_fitmode.py (the page of the keys of the
FITMODE block that every build reads) and for the reference of the whole
block: that page with the pages of the optional module under nfp/reference
(config/read_solvers_registry.py).

The cases read MLIP's registry of the block, CORE's blueprint and HPO's
registry from the sources the documentation build uses
(source_locator.py); without them they are skipped, saying why.

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import copy
import importlib
import importlib.util
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CONFIG = os.path.normpath(os.path.join(HERE, '..', '..', 'source', 'config'))
HAVE_TOMLLIB = importlib.util.find_spec('tomllib') is not None
PAGES = ('target_keys', 'optimizer_keys', 'pc_options', 'optimisers',
         'anneal_params', 'asa_params')
_ENTRY = re.compile(r'^\.\. fit:(\w+):: (\S+)\n((?:(?:   .*)?\n)*)', re.M)


def module(name):
    sys.path.insert(0, CONFIG)
    try:
        return importlib.import_module(name)
    finally:
        sys.path.remove(CONFIG)


def entries_of(text):
    """{id: (directive, body)} of the entries of a page; the body is the
    entry's indented lines, the indent of three removed."""
    return {m.group(2): (m.group(1), '\n'.join(
        l[3:] for l in m.group(3).split('\n'))) for m in _ENTRY.finditer(text)}


def ids_of(text):
    """Every id of the entries of a page: their ids and their second ids."""
    ids = re.findall(r'^\.\. fit:\w+:: (\S+)$', text, re.M)
    for also in re.findall(r'^   :also: (.+)$', text, re.M):
        ids += also.split()
    return ids


def field_of(body, name):
    """The body of the field *name* of an entry, its lines joined, or
    None."""
    lines = body.split('\n')
    for i, line in enumerate(lines):
        if line.strip() == f':{name}:':
            out = []
            for nxt in lines[i + 1:]:
                if nxt.strip() and len(nxt) - len(nxt.lstrip()) <= \
                        len(line) - len(line.lstrip()):
                    break
                out.append(nxt.strip())
            return ' '.join(' '.join(out).split())
    return None


@unittest.skipIf(not HAVE_TOMLLIB,
                 'tomllib needs Python 3.11 or later, as the docs do')
class FitmodePageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        source_locator = module('source_locator')
        try:
            cls.rf = module('read_fitmode')
            cls.rhr = module('read_solvers_registry')
            cls.data = cls.rhr.read_fitmode_registry()
            cls.blueprint = cls.rf.read_blueprint()
            cls.reg, cls.optimizers, cls.anneal = cls.rhr.read_sources(
                cls.rhr.locate_solvers())
        except source_locator.SourceNotFound as err:
            raise unittest.SkipTest(f'no checkout with a registry: {err}')
        cls.page = cls.rf.render(cls.data, cls.blueprint, cls.reg)
        cls.pages = cls.rhr.render(cls.reg, cls.optimizers, cls.anneal,
                                   data=cls.data)
        cls.view = cls.rhr.fmr.ModuleView(cls.reg, cls.data)

    def test_each_key_of_the_block_has_one_entry(self):
        # Pins: each key of FITMODE, in each block it stands in, has one
        # entry on the reference of the block, by the id BLOCK.KEY: the keys
        # of every build (MLIP's fitmode.toml) on config/fitmode_keys.rst,
        # those that the optional module adds (its registry, placed as the
        # program places them) on the pages of nfp/reference; no id is
        # declared twice.
        # Before the fix: no page held the keys of FITMODE; the keys of
        # every build were entries of the configuration file outside the
        # block, and the pages of the module held the keys of a file of
        # the module (OPTIMIZER.MAXEVAL, ROOT.PC_LAMMPS).
        found = ids_of(self.page)
        for name in PAGES:
            found += ids_of(self.pages[name])
        self.assertEqual(len(found), len(set(found)),
                         sorted(i for i in set(found) if found.count(i) > 1))
        keys = set(self.rhr.fmr.every_build_ids(self.data))
        self.assertLessEqual(keys, set(ids_of(self.page)))
        module_keys = set(self.view.key_ids())
        on_module_pages = {i for n in PAGES for i in ids_of(self.pages[n])}
        self.assertLessEqual(module_keys, on_module_pages)
        self.assertEqual(keys & module_keys, set())
        for ident in ('DATA.DBFILE', 'FITMODE.WORKERS', 'STAGE.OUTPUT',
                      'OBJECTIVE.ESIGMA', 'SOLVER.RANK_TOL', 'SOLVER.LIB',
                      'SOLVER.MAXEVAL', 'EXPLORE.LIB', 'INNER.MAXEVAL',
                      'OBJECTIVE.PC_LAMMPS', 'INIT.METHOD', 'RESTART.SEED'):
            with self.subTest(key=ident):
                self.assertIn(ident, found)
        for ident in ('OPTIMIZER.MAXEVAL', 'ROOT.PC_LAMMPS', 'ROOT.OPTIM',
                      'SOLVER.THREADS', 'SOLVER.GRAD_STRATEGY'):
            with self.subTest(gone=ident):
                self.assertNotIn(ident, found)

    def test_the_blocks_strategies_forms_and_algorithms(self):
        # Pins: the page holds an entry for each block, strategy, form and
        # closed-form algorithm of the registry of every build, each with
        # what the registry says of it. The entry of FORM KERNEL names no
        # third value of MODEL, a value that a configuration refuses.
        # Before that fix: its field Model read "It gives a fit the third
        # value 2 of MODEL."
        entries = entries_of(self.page)
        for b in self.data['block']:
            with self.subTest(block=b['name']):
                kind, body = entries['BLOCK.' + b['name']]
                self.assertEqual(kind, 'block')
                self.assertIn(' '.join(b['doc'].split())[:40],
                              ' '.join(body.split()))
        self.assertIn(':names: STAGE STAGE1 STAGE2',
                      entries['BLOCK.STAGE'][1])
        for s in self.data['strategy']:
            with self.subTest(strategy=s['name']):
                kind, body = entries['STRATEGY.' + s['name']]
                self.assertEqual(kind, 'key')
                self.assertEqual(field_of(body, 'Syntax'),
                                 f"``STRATEGY {s['name']}``")
        nfp = field_of(entries['STRATEGY.NFP'][1], 'Stages')
        self.assertIn(':fit:key:`FORM.SUM`', nfp)
        self.assertIn(':fit:key:`FORM.LOSS`', nfp)
        for f in self.data['form']:
            with self.subTest(form=f['name']):
                self.assertEqual(entries['FORM.' + f['name']][0], 'key')
                self.assertIsNone(field_of(entries['FORM.' + f['name']][1],
                                           'Model'))
                self.assertNotIn('third value',
                                 entries['FORM.' + f['name']][1])
        algos = {f"{a['lib']}:{a['name']}" for a in self.data['algorithm']}
        for a in algos:
            with self.subTest(algorithm=a):
                self.assertEqual(entries[a][0], 'algo')
        evidence = entries['TADAH:SVD_EVIDENCE'][1]
        self.assertIn(':names: SVD_EVIDENCE', evidence)
        self.assertEqual(field_of(evidence, 'Implied by'),
                         'The line ``FIT LAMBDA`` of its stage.')
        self.assertIn(':fit:algo:`TADAH:SVD`',
                      field_of(entries['SOLVER.RANK_TOL'][1], 'Algorithms'))

    def test_a_key_shows_what_the_registry_says_of_it(self):
        # Pins: the fields of a key come from the registry: its syntax and
        # values, its default (the name of the strategy in lower case for
        # OUTFILE, one value for each dataset for WDBFILE), the blocks it
        # stands in, its kind, repeat rule, whether a stage restates it, a
        # fit determines it and the optional module reads it.
        entries = entries_of(self.page)
        outfile = entries['FITMODE.OUTFILE'][1]
        self.assertEqual(field_of(outfile, 'Syntax'), '``OUTFILE <file>``')
        self.assertEqual(field_of(outfile, 'Default'),
                         '``pot_<strategy>.tadah``, with the name of the '
                         'strategy in lower case')
        wdbfile = entries['DATA.WDBFILE'][1]
        self.assertEqual(field_of(wdbfile, 'Default'),
                         '``1`` for each entry of :fit:key:`DATA.DBFILE`')
        self.assertIn('Fitted', wdbfile)
        self.assertEqual(field_of(wdbfile, 'Data'),
                         'It acts on training data alone.')
        output = entries['FITMODE.OUTPUT'][1]
        self.assertIn(':also: STAGE.OUTPUT', output)
        self.assertEqual(field_of(output, 'Where'),
                         ':fit:block:`BLOCK.FITMODE`, :fit:block:`BLOCK.STAGE`')
        self.assertIn('Restated', output)
        self.assertEqual(field_of(output, 'Read by'),
                         'The iterative solvers of the optional module.')
        self.assertNotIn('Read by', entries['FITMODE.VERBOSE'][1])
        fsigma = entries['OBJECTIVE.FSIGMA'][1]
        self.assertEqual(field_of(fsigma, 'Syntax'),
                         '``FSIGMA <x1> [<x2>]``')
        self.assertEqual(field_of(fsigma, 'Kind'), 'An objective setting.')
        audit = entries['FITMODE.AUDIT'][1]
        self.assertEqual(field_of(audit, 'Values'),
                         'One of ``off``, ``warn`` or ``error``, in any '
                         'letter case.')
        alpha = entries['OBJECTIVE.ALPHA'][1]
        self.assertEqual(field_of(alpha, 'Read with'),
                         'Only the fit of a stage with the line ``FIT '
                         'LAMBDA`` reads it.')
        self.assertEqual(field_of(entries['OBJECTIVE.ENERGY'][1], 'Forms'),
                         'An objective of the form :fit:key:`FORM.SUM` or '
                         ':fit:key:`FORM.KERNEL` reads it.')
        self.assertEqual(field_of(entries['TADAH:SVD'][1], 'Values of '
                                  'RANK_TOL'),
                         'A number below 1, other than 0.')

    def test_the_text_of_a_key_is_the_one_its_text_field_names(self):
        # Pins: a key shows its doc, the description and long description
        # of the blueprint's configuration key of its name (text =
        # "blueprint"), or the text and the checks of the module's
        # top-level key of its name (text = "module"); a key whose text
        # cannot be found stops the generator.
        entries = entries_of(self.page)
        for k in self.data['key']:
            ident = f"{k['blocks'][0]}.{k['name']}"
            body = ' '.join(entries[ident][1].split())
            with self.subTest(key=ident):
                if 'doc' in k:
                    self.assertIn(' '.join(k['doc'].split())[:30], body)
                elif k['text'] == 'blueprint':
                    allowed = {n.upper(): v for n, v in
                               self.blueprint['ALLOWED_KEYS'].items()}
                    self.assertIn(' '.join(
                        allowed[k['name']]['description'].split())[:30], body)
                else:
                    e = self.reg.by_id()['ROOT.' + k['name']]
                    self.assertIn(' '.join(e.doc.split())[:30], body)
                    self.assertEqual(bool(e.checks), 'Checks:' in body)
        data = copy.deepcopy(self.data)
        key = next(k for k in data['key'] if k.get('text') == 'blueprint')
        key['name'] = 'NO_SUCH_KEY'
        with self.assertRaisesRegex(self.rf.GenerationError,
                                    'NO_SUCH_KEY: text is blueprint'):
            self.rf.render(data, self.blueprint, self.reg)
        data = copy.deepcopy(self.data)
        key = next(k for k in data['key'] if k.get('text') == 'module')
        key['name'] = 'NO_SUCH_KEY'
        with self.assertRaisesRegex(self.rf.GenerationError,
                                    'NO_SUCH_KEY: text is module'):
            self.rf.render(data, self.blueprint, self.reg)

    def test_the_registry_is_read_by_its_own_loader(self):
        # Pins: the page reads fitmode.toml through MLIP's loader, which
        # refuses a registry the program could not be built from.
        fmr = self.rhr.fmr
        mlip = fmr.locate_mlip()
        self.assertEqual(fmr.load_every_build(mlip), self.data)
        self.assertTrue(all(('doc' in k) != ('text' in k)
                            for k in self.data['key']))

    def test_a_key_without_its_text_is_refused_by_the_loader(self):
        # Pins: the loader of the registry refuses a key that has neither a
        # doc nor a text field, or both, and a text field that names no
        # home, so that every entry of the page has its text.
        # Before the fix: the registry had no text, and its loader refused
        # the fields doc and text as unknown.
        import shutil
        import tempfile
        fmr = self.rhr.fmr
        mlip = fmr.locate_mlip()
        source = open(os.path.join(mlip, fmr.FITMODE_TOML),
                      encoding='utf-8').read()
        cases = (
            ('text = "blueprint"\n', '', 'a key has one of doc and text'),
            ('text = "blueprint"\n', 'text = "blueprint"\ndoc = "Both."\n',
             'a key has one of doc and text'),
            ('text = "blueprint"\n', 'text = "elsewhere"\n',
             'text is not one of blueprint, module'),
        )
        for old, new, message in cases:
            with self.subTest(message=message, new=new), \
                    tempfile.TemporaryDirectory() as tmp:
                os.makedirs(os.path.join(tmp, 'blueprint'))
                shutil.copy(os.path.join(mlip, fmr.LOADER),
                            os.path.join(tmp, 'blueprint'))
                with open(os.path.join(tmp, fmr.FITMODE_TOML), 'w',
                          encoding='utf-8') as fh:
                    fh.write(source.replace(old, new, 1))
                with self.assertRaisesRegex(fmr.RegistryError, message):
                    fmr.load_every_build(tmp)

    def test_the_output_does_not_depend_on_the_run(self):
        self.assertEqual(self.rf.render(self.data, self.blueprint, self.reg),
                         self.page)
        self.assertTrue(self.page.startswith(
            '.. Generated by config/read_fitmode.py'))
        self.assertIn('\n.. _fitmode_keys:\n\nFITMODE Block\n=============\n',
                      self.page)


if __name__ == '__main__':
    unittest.main()
