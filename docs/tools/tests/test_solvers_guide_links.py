# SPDX-License-Identifier: LGPL-2.1-or-later
"""Reference entries link to the guide that owns the choice they describe."""
import copy
import os
import re
import tempfile
import unittest

from test_read_solvers_registry import (
    HAVE_SPHINX, HAVE_TOMLLIB, build_pages, entries_of, field_of,
    generator, solvers_checkout,
)


@unittest.skipUnless(HAVE_TOMLLIB, 'tomllib needs Python 3.11 or later')
class GuideLinksTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        solvers, reason = solvers_checkout()
        if solvers is None:
            raise unittest.SkipTest(reason)
        cls.rhr = generator()
        cls.sources = cls.rhr.read_sources(solvers)

    def links(self):
        return self.rhr.read_guide_links()

    def test_every_generated_entry_and_secondary_id_has_an_explicit_link(self):
        # Pins: every entry of the pages has a link by its id, a link names
        # an id of an entry or a secondary id of one, and every entry of the
        # module's registry that FITMODE takes has a link by its id on the
        # pages; each name that FITMODE retires links to the guidance for
        # its replacement.
        # Before the fix: the links named the ids of the module's registry,
        # OPTIMIZER.MAXEVAL among them.
        reg, optimizers, anneal = self.sources
        data = self.rhr.read_fitmode_registry()
        writer = self.rhr.Writer(reg, optimizers, anneal, data)
        pages = writer.pages()
        primary = {entry.ident for page in pages for entry in page.entries()}
        ids = primary | {ident for page in pages for entry in page.entries()
                         for ident in entry.also}
        links = self.links()
        self.assertLessEqual(primary, set(links))
        self.assertLessEqual(set(links), ids)
        taken = {writer.view.page_id(i) for i in reg.by_id()
                 if writer.view.takes(i)}
        self.assertTrue(taken.issubset(links))
        self.assertTrue({'RETIRED.' + n for n in writer.view.retired}
                        .issubset(links))
        self.assertTrue(all(re.fullmatch(r'nfp_[a-z0-9_]+', label)
                            for label in links.values()))
        # Each entry links a guide page or a section of it: the label of a
        # section starts with the label of its page, but the section of the
        # overview on the configuration of a nested fit (nfp_configuration).
        # The run settings, which the guide of the output files covers, are
        # keys of every build, on the page of every build.
        guides = ('nfp_configuration', 'nfp_search_space',
                  'nfp_targets', 'nfp_optimizer_block', 'nfp_choosing',
                  'nfp_annealing', 'nfp_asa')
        for label in set(links.values()):
            with self.subTest(label=label):
                self.assertTrue(any(label == g or label.startswith(g + '_')
                                    for g in guides), label)
        self.assertEqual({g for g in guides
                          if any(label == g or label.startswith(g + '_')
                                 for label in links.values())}, set(guides))

    def test_choices_link_to_their_owner_not_a_second_reference(self):
        links = self.links()
        # The section of the guide page that owns the choice.
        owners = {
            'READING': 'nfp_configuration',
            'RULE.settings_taken_by_lines': 'nfp_targets_mean',
            'RETIRED.OPTIM': 'nfp_search_space_parameters',
            'RULE.fit_LAMBDA_negative': 'nfp_targets_failures',
            'FIT.AUTO': 'nfp_search_space_bounds',
            'FIT.LOG': 'nfp_search_space_transforms',
            'RETIRED.OPTIM_SCALE': 'nfp_search_space_scaling',
            'OBJECTIVE.RHOGATE': 'nfp_search_space_feasibility',
            'FIT.TARGET.FIXWEIGHT': 'nfp_search_space_coefficients',
            'OBJECTIVE.PC_ERMSE': 'nfp_targets_losses',
            'OBJECTIVE.LOSS': 'nfp_targets_function',
            'PC_LAMMPS.--varloss': 'nfp_targets_scripts',
            'PC_OBSERVABLE.cohesive_energy.--ptol': 'nfp_targets_observables',
            'OBJECTIVE.FAILSCORE': 'nfp_targets_failures',
            'SOLVER.N_STARTS': 'nfp_optimizer_block_strategies',
            'METHOD.WARM': 'nfp_optimizer_block_initialisation',
            'SOLVER.MAXEVAL': 'nfp_optimizer_block_budgets',
            'RETIRED.THREADS': 'nfp_optimizer_block_threads',
            'RESTART.MAX': 'nfp_optimizer_block_restart',
            'NOISE.AUTO': 'nfp_optimizer_block_noise',
            'BLOCK.INNER': 'nfp_choosing_inner',
            'NLOPT:LN_BOBYQA': 'nfp_choosing_local',
            'DLIB:GFS': 'nfp_choosing_global',
            'DLIB:BFGS': 'nfp_choosing_gradients',
            'RETIRED.GRAD_STRATEGY': 'nfp_choosing_gradients',
            'SOLVER.GRADIENT': 'nfp_choosing_gradients',
            'TADAH:GRID': 'nfp_choosing_baselines',
            'SOLVER.STEP': 'nfp_choosing_step',
            'PARAM.TADAH:ANNEAL.T_HOT': 'nfp_annealing_temperatures',
            'PARAM.TADAH:ANNEAL.REPLICAS': 'nfp_annealing_replicas',
            'PARAM.TADAH:ANNEAL.STEP_FRAC': 'nfp_annealing_steps',
            'PARAM.TADAH:ANNEAL.INIT_MODE': 'nfp_annealing_initialisation',
            'PARAM.TADAH:ANNEAL.NEPS': 'nfp_annealing_stopping',
            'PARAM.ASA:ASA.Temperature_Ratio_Scale': 'nfp_asa_tuning',
            'PARAM.ASA:ASA.Accepted_To_Generated_Ratio': 'nfp_asa_tuning',
            'PARAM.ASA:ASA.Gener_Block': 'nfp_asa_batches',
            'PARAM.ASA:ASA.Limit_Generated': 'nfp_asa_stopping',
        }
        for ident, label in owners.items():
            with self.subTest(entry=ident):
                self.assertEqual(links.get(ident), label)

    def test_every_entry_renders_one_guide_field(self):
        links = self.links()
        pages = self.rhr.render(*self.sources)
        count = 0
        for text in pages.values():
            for ident, (kind, body) in entries_of(text).items():
                # fit:target declares a library heading's anchor without
                # an entry body; its algorithms each have their own entry.
                if kind == 'target':
                    self.assertIsNone(field_of(body, 'Guide'))
                    continue
                with self.subTest(entry=ident):
                    self.assertEqual(field_of(body, 'Guide'),
                                     f':ref:`{links[ident]}`')
                    self.assertEqual(body.count(':Guide:'), 1)
                count += 1
        self.assertGreater(count, 300)

    def test_missing_coverage_names_each_id(self):
        links = self.links()
        for ident in ('SOLVER.MAXEVAL', 'FIT.AUTO'):
            del links[ident]
        with self.assertRaises(self.rhr.GenerationError) as caught:
            self.rhr.render(*self.sources, guide_links=links)
        self.assertIn('without guide links', str(caught.exception))
        self.assertIn('SOLVER.MAXEVAL', str(caught.exception))
        self.assertIn('FIT.AUTO', str(caught.exception))

    def test_unknown_ids_are_not_silently_ignored(self):
        links = dict(self.links(), **{'ROOT.NOT_A_KEY': 'nfp_search_space'})
        with self.assertRaisesRegex(self.rhr.GenerationError,
                                    'unknown.*ROOT.NOT_A_KEY'):
            self.rhr.render(*self.sources, guide_links=links)

    def test_a_registry_key_added_without_guidance_stops_generation(self):
        # A key of the OBJECTIVE block, which FITMODE takes.
        reg, optimizers, anneal = self.sources
        reg = copy.copy(reg)
        key = copy.copy(next(k for k in reg.keys if k.id == 'ROOT.BUMPGATE'))
        key.id, key.name = 'ROOT.NEW_SETTING', 'NEW_SETTING'
        reg.keys = list(reg.keys) + [key]
        with self.assertRaisesRegex(self.rhr.GenerationError,
                                    'without guide links.*'
                                    'OBJECTIVE.NEW_SETTING'):
            self.rhr.render(reg, optimizers, anneal)

    def test_a_registry_key_fitmode_neither_takes_nor_retires_stops(self):
        # Pins: a key of the module's registry that stands in no block of
        # FITMODE, has no key of its name there and is no name that FITMODE
        # retires stops generation: FITMODE refuses it as an unknown name.
        # Before the fix: the pages showed every key of the registry.
        reg, optimizers, anneal = self.sources
        reg = copy.copy(reg)
        key = copy.copy(next(k for k in reg.keys if k.id == 'ROOT.DIGITS'))
        key.id, key.name = 'ROOT.NEW_SETTING', 'NEW_SETTING'
        reg.keys = list(reg.keys) + [key]
        with self.assertRaisesRegex(self.rhr.GenerationError,
                                    'neither takes nor retires.*'
                                    'ROOT.NEW_SETTING'):
            self.rhr.render(reg, optimizers, anneal)

    def test_secondary_id_cannot_choose_a_different_owner(self):
        links = dict(self.links(), **{'INNER.MAXEVAL': 'nfp_targets'})
        with self.assertRaisesRegex(self.rhr.GenerationError,
                                    'INNER.MAXEVAL.*same guide.*'
                                    'SOLVER.MAXEVAL'):
            self.rhr.render(*self.sources, guide_links=links)

    def test_map_schema_and_label_spelling_are_checked(self):
        bad = (
            ('[other]\n', 'links'),
            ('[guides]\n"ROOT.OPTIM" = ["ROOT.OPTIM"]\n', 'ROOT.OPTIM'),
            ('[guides]\n"nfp_search_space" = 1\n', 'nfp_search_space'),
            ('[guides]\n"nfp_search_space" = []\n', 'nfp_search_space'),
            ('[guides]\n"nfp_search_space`bad" = ["ROOT.OPTIM"]\n',
             'nfp_search_space`bad'),
            ('[guides]\n"nfp_ref_pc_options" = ["ROOT.OPTIM"]\n',
             'nfp_ref_pc_options'),
            ('[guides]\n"nfp_search_space" = [1]\n', 'nfp_search_space'),
        )
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'links.toml')
            for text, message in bad:
                with self.subTest(text=text):
                    with open(path, 'w', encoding='utf-8') as fh:
                        fh.write(text)
                    with self.assertRaisesRegex(self.rhr.GenerationError,
                                                message):
                        self.rhr.read_guide_links(path)

    def test_an_id_has_exactly_one_guide_owner(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'links.toml')
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write('[guides]\nnfp_search_space = ["ROOT.OPTIM"]\n'
                         'nfp_targets = ["ROOT.OPTIM"]\n')
            with self.assertRaisesRegex(self.rhr.GenerationError,
                                        'ROOT.OPTIM.*more than once'):
                self.rhr.read_guide_links(path)

    def test_missing_or_malformed_map_is_a_generation_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, 'links.toml')
            with self.assertRaisesRegex(self.rhr.GenerationError,
                                        'guide links.*links.toml'):
                self.rhr.read_guide_links(path)
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write('[links\n')
            with self.assertRaisesRegex(self.rhr.GenerationError,
                                        'guide links.*links.toml'):
                self.rhr.read_guide_links(path)

    @unittest.skipUnless(HAVE_SPHINX, 'Sphinx and sphinx_rtd_theme are required')
    def test_sphinx_checks_guide_labels_and_renders_links(self):
        links = self.links()
        pages = self.rhr.render(*self.sources)
        labels = sorted(set(links.values()))

        def guides(omit=None):
            # The choices are subsections of one section: a page has at
            # most seven sections.
            text = ['Guidance', '========', '', 'Choices', '-------', '']
            for i, label in enumerate(labels):
                if label != omit:
                    text += [f'.. _{label}:', '']
                title = f'Choice {i}'
                text += [title, '~' * len(title), '', 'Choice guidance.', '']
            return '\n'.join(text)

        extra = {'guide_targets.rst': guides(),
                 'nfp/reference/optimizer_keys.rst': pages['optimizer_keys']}
        status, warnings, html = build_pages(pages, extra)
        self.assertEqual((status, warnings), (0, []))
        self.assertIn('guide_targets.html#nfp-optimizer-block',
                      html['nfp/reference/optimizer_keys'])

        extra['guide_targets.rst'] = guides('nfp_optimizer_block')
        status, warnings, _html = build_pages(pages, extra)
        self.assertNotEqual(status, 0)
        self.assertTrue(any('undefined label' in warning
                            and 'nfp_optimizer_block' in warning
                            for warning in warnings), warnings)


if __name__ == '__main__':
    unittest.main()
