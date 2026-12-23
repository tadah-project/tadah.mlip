# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for docs/tools/fit_domain.py (the :fit: roles and entries).

Each case builds a small Sphinx project with the extension: a page of
entries, written as the reference generators write them, and a page that
cites them. Requires Sphinx and sphinx_rtd_theme.

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import collections
import html as html_lib
import importlib.util
import os
import re
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, '..'))
CONFIG = os.path.normpath(os.path.join(TOOLS, '..', 'source', 'config'))
NFP_DOCS = os.path.normpath(os.path.join(TOOLS, '..', '..', 'tests',
                                         'nfp_docs'))
SOLVERS_VAR = 'TADAH_SOLVERS_SOURCE_DIR'
HAVE_SPHINX = all(importlib.util.find_spec(m) for m in
                  ('sphinx', 'sphinx_rtd_theme'))

# Entries as the generators write them: two keys of one name in two
# blocks, and a retired name of that name; an INIT method whose name is a
# retired name too; a key of several blocks with an id for each; a key
# cited by a long id, a block, an algorithm, a PARAM key, a retired name, a
# library target before its section, a key of FITMODE whose name is the
# name of a retired block, and a topic (a rule) headed by words.
ENTRIES = '''\
Reference
=========

.. fit:key:: SOLVER.MAXEVAL
   :names: MAXEVAL
   :text: MAXEVAL
   :also: EXPLORE.MAXEVAL INNER.MAXEVAL

   The evaluation budget.

   :Syntax:
      ``MAXEVAL <n>``

.. fit:key:: SOLVER.SEED
   :names: SEED
   :text: SEED

   The seed of the solver.

.. fit:key:: INIT.SEED
   :names: SEED
   :text: SEED

   The seed of the starting points.

.. fit:retired:: RETIRED.SEED
   :names: SEED
   :text: SEED
   :hint: moved into an INIT block.
   :scope: key

.. fit:key:: METHOD.WARM
   :names: WARM
   :text: WARM

   Starting points from earlier runs.

.. fit:retired:: RETIRED.WARM
   :names: WARM
   :text: WARM
   :hint: replaced by METHOD WARM.
   :scope: key

.. fit:topic:: RULE.one_solver
   :text: A stage names one solver

   A rule between two keys.

.. fit:key:: PC_OBSERVABLE.cohesive_energy.--max-wall-time
   :names: --max-wall-time
   :text: --max-wall-time

   The wall-clock limit of a relaxation.

.. fit:key:: FIT.range
   :names: range
   :text: <low> <high>
   :also: FIT.bounds

   A box.

.. fit:key:: FITMODE.STRATEGY
   :names: STRATEGY
   :text: STRATEGY

   The arrangement of the stages.

.. fit:block:: BLOCK.SOLVER
   :names: SOLVER
   :text: SOLVER

   How the stage minimises its objective.

.. fit:param:: PARAM.ASA:ASA.Temperature_Ratio_Scale
   :names: Temperature_Ratio_Scale
   :text: Temperature_Ratio_Scale

   The main control of the annealing rate.

.. fit:retired:: RETIRED.INIT_K
   :names: INIT_K
   :text: INIT_K
   :hint: renamed to K_TOTAL inside an INIT block.
   :scope: key

.. fit:retired:: RETIRED.STRATEGY
   :names: STRATEGY
   :text: STRATEGY
   :hint: its lines stand in the SOLVER block.
   :scope: key

.. fit:target:: NLOPT
   :kind: algo
   :text: NLOPT

NLOPT
-----

.. fit:algo:: NLOPT:LN_SBPLX
   :names: LN_SBPLX
   :text: NLOPT:LN_SBPLX

   A local search.
'''


def page(title, text):
    return f'{title}\n{"=" * len(title)}\n\n{text}\n'


def build(files, extensions=('fit_domain',), strict=False):
    """Build a project of *files* (relative path -> text); returns (exit
    status, warning and error lines with the project path removed, {page:
    html})."""
    with tempfile.TemporaryDirectory(prefix='tadah_fit_domain_') as tmp:
        src = os.path.join(tmp, 'src')
        toctree = ''.join(f'   {n[:-4]}\n' for n in sorted(files)
                          if n != 'index.rst')
        files = dict({'index.rst': page('Fixture', '.. toctree::\n\n'
                                        + toctree)}, **files)
        conf = (f'import sys\nsys.path.insert(0, {TOOLS!r})\n'
                "project = 'Fixture'\n"
                f'extensions = {list(extensions)!r}\n'
                "html_theme = 'sphinx_rtd_theme'\n")
        for name, text in dict(files, **{'conf.py': conf}).items():
            path = os.path.join(src, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write(text)
        out = os.path.join(tmp, 'html')
        # --no-color: the warnings are compared as text, whatever the
        # environment says about colour (FORCE_COLOR).
        cmd = [sys.executable, '-m', 'sphinx', '-b', 'html', '-q',
               '--no-color']
        if strict:
            cmd += ['-W', '--keep-going']
        proc = subprocess.run(cmd + [src, out], capture_output=True,
                              text=True, timeout=120)
        warnings = [l.replace(src + os.sep, '') for l in proc.stderr.splitlines()
                    if 'WARNING' in l or 'ERROR' in l]
        html = {}
        for name in files:
            path = os.path.join(out, name[:-4] + '.html')
            if os.path.isfile(path):
                with open(path, encoding='utf-8') as fh:
                    html[name[:-4]] = fh.read()
        return proc.returncode, warnings, html


def links(html):
    """(href, text) of each link to an entry: an <a> around a <code>."""
    return [(href, re.sub(r'<[^>]+>', '', inner)) for href, inner in
            re.findall(r'<a class="reference internal" href="([^"]+)"[^>]*>'
                       r'(<code[^>]*>.*?</code>)</a>', html)]


def literals(html):
    """The text of each inline literal the page holds."""
    return [re.sub(r'<[^>]+>', '', m) for m in
            re.findall(r'<code class="[^"]*literal[^"]*">(.*?)</code>', html)]


@unittest.skipUnless(HAVE_SPHINX, 'Sphinx and sphinx_rtd_theme are required')
class RoleTest(unittest.TestCase):
    def test_a_unique_name_or_an_id_links_to_its_entry(self):
        # Pins: a bare name of one entry, an id, a second id of an entry, an
        # option cited by its long id, a block, a bare ALGO, a library, a
        # PARAM key and a form each link to their entry and show the name
        # as inline literal text; the build has no warning.
        # Before the fix: the fit roles do not exist; every role is an
        # error ("Unknown interpreted text role").
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', '\n\n'.join([
                'A budget :fit:key:`MAXEVAL`.',
                'By id :fit:key:`SOLVER.MAXEVAL`.',
                'In an exploration :fit:key:`EXPLORE.MAXEVAL`.',
                'An option :fit:key:`PC_OBSERVABLE.cohesive_energy.--max-wall-time`.',
                'A block :fit:block:`SOLVER`.',
                'An algorithm :fit:algo:`LN_SBPLX` of :fit:algo:`NLOPT`.',
                'A PARAM key :fit:param:`PARAM.ASA:ASA.Temperature_Ratio_Scale`.',
                'The box :fit:key:`FIT.range`.',
                'Another text :fit:key:`the budget <MAXEVAL>`.']))},
            strict=True)
        self.assertEqual((status, warnings), (0, []))
        self.assertEqual(links(html['guide']), [
            ('reference.html#SOLVER.MAXEVAL', 'MAXEVAL'),
            ('reference.html#SOLVER.MAXEVAL', 'MAXEVAL'),
            ('reference.html#EXPLORE.MAXEVAL', 'MAXEVAL'),
            ('reference.html#PC_OBSERVABLE.cohesive_energy.--max-wall-time',
             '--max-wall-time'),
            ('reference.html#BLOCK.SOLVER', 'SOLVER'),
            ('reference.html#NLOPT:LN_SBPLX', 'LN_SBPLX'),
            ('reference.html#NLOPT', 'NLOPT'),
            ('reference.html#PARAM.ASA:ASA.Temperature_Ratio_Scale',
             'Temperature_Ratio_Scale'),
            ('reference.html#FIT.range', '&lt;low&gt; &lt;high&gt;'),
            ('reference.html#SOLVER.MAXEVAL', 'the budget')])
        # The library target names its section, not the entry after it.
        self.assertRegex(html['reference'], r'<section id="nlopt">\s*'
                         r'<span id="NLOPT"></span>\s*<h2>NLOPT')

    def test_the_no_link_form_shows_the_name_without_a_link(self):
        # Pins: '!' gives the inline literal without a link and without the
        # xref class, also when the entry is cited by id.
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'Later :fit:key:`!MAXEVAL` and '
                              ':fit:key:`!SOLVER.MAXEVAL` and '
                              ':fit:block:`!SOLVER`.')}, strict=True)
        self.assertEqual((status, warnings), (0, []))
        self.assertEqual(links(html['guide']), [])
        self.assertEqual(
            [l for l in literals(html['guide'])],
            ['MAXEVAL', 'MAXEVAL', 'SOLVER'])
        self.assertNotIn('xref', re.search(r'<p>Later.*?</p>', html['guide'],
                                           re.S).group(0))

    def test_a_live_entry_wins_over_a_retired_name(self):
        # Pins: a name of one entry that is also a retired name cites the
        # entry (the method WARM, the retired WARM; the key STRATEGY of
        # FITMODE, the retired block STRATEGY).
        # Before the fix: a warning listed METHOD.WARM and RETIRED.WARM, and
        # the second, as advised, warned again.
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'A method :fit:key:`WARM`; a '
                              'strategy :fit:key:`STRATEGY`.')},
            strict=True)
        self.assertEqual((status, warnings), (0, []))
        self.assertEqual(links(html['guide']), [
            ('reference.html#METHOD.WARM', 'WARM'),
            ('reference.html#FITMODE.STRATEGY', 'STRATEGY')])

    def test_a_topic_is_shown_by_its_title_in_words(self):
        # Pins: an entry headed by words (a rule) is a topic; cited by id
        # with :fit:topic:, it shows its title as text, not as code, and its
        # entry carries the class topic, which the stylesheet sets in the
        # font of the text.
        # Before the fix: a rule was a key, shown as code.
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'See :fit:topic:`RULE.one_solver`'
                              ' and :fit:topic:`!RULE.one_solver`.')},
            strict=True)
        self.assertEqual((status, warnings), (0, []))
        m = re.search(r'<a class="reference internal" href="reference.html'
                      r'#RULE.one_solver"[^>]*>(.*?)</a>', html['guide'])
        self.assertIn('A stage names one solver', m.group(1))
        self.assertNotIn('<code', m.group(1))
        self.assertEqual(html['guide'].count('A stage names one solver'), 2)
        self.assertRegex(html['reference'], r'<dl class="fit topic"')

    def test_an_ambiguous_name_is_a_warning_naming_the_candidates(self):
        # Pins: the warning lists the entries of the name, each of which
        # resolves it, and not a retired name of that name.
        # Before the fix: it listed RETIRED.SEED too.
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'Line three.\n\nThe :fit:key:`SEED`.')},
            strict=True)
        self.assertNotEqual(status, 0)
        self.assertEqual(len(warnings), 1, warnings)
        self.assertRegex(warnings[0], r"^guide\.rst:6: WARNING: fit:key: 'SEED' "
                         r"names 2 entries: INIT\.SEED, SOLVER\.SEED; write "
                         r"the id of one")
        self.assertEqual(links(html['guide']), [])
        self.assertIn('SEED', literals(html['guide']))

    def test_warnings_are_plain_text_when_the_environment_forces_colour(self):
        env = {k: v for k, v in os.environ.items() if k != 'NO_COLOR'}
        with mock.patch.dict(os.environ, dict(env, FORCE_COLOR='1'), clear=True):
            status, warnings, _ = build({
                'reference.rst': ENTRIES,
                'guide.rst': page('Guide', 'One :fit:key:`MAXEVL`.')})
        self.assertEqual(len(warnings), 1, warnings)
        self.assertRegex(warnings[0], r"^guide\.rst:4: WARNING: fit:key: ")
        self.assertNotIn('\x1b', warnings[0])

    def test_an_unknown_name_is_a_warning_at_its_page_and_line(self):
        status, warnings, _ = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'One :fit:key:`MAXEVL`.\n\n'
                              'Two :fit:key:`!NOSUCHKEY`.\n\n'
                              'Three :fit:key:`SOLVER`.\n\n'
                              'Four :fit:algo:`NLOPT:LN_NOSUCH`.\n\n'
                              'Five :fit:key:`OPTIMIZER.MAXEVAL`.')},
            strict=True)
        self.assertNotEqual(status, 0)
        self.assertEqual(len(warnings), 5, warnings)
        self.assertRegex(warnings[0], r"^guide\.rst:4: WARNING: fit:key: "
                         r"'MAXEVL' is not a key of the FITMODE reference "
                         r"\(close: MAXEVAL")
        # The no-link form is checked too.
        self.assertRegex(warnings[1], r"^guide\.rst:6: WARNING: fit:key: "
                         r"'NOSUCHKEY' is not a key")
        # A name of another kind says which role takes it.
        self.assertRegex(warnings[2], r"^guide\.rst:8: WARNING: fit:key: "
                         r"'SOLVER' is not a key of the FITMODE "
                         r"reference \(it is a block: :fit:block:\)")
        self.assertRegex(warnings[3], r"^guide\.rst:10: WARNING: fit:algo: "
                         r"'NLOPT:LN_NOSUCH' is not an algorithm of the "
                         r"FITMODE reference")
        # An id of a block that FITMODE does not have.
        self.assertRegex(warnings[4], r"^guide\.rst:12: WARNING: fit:key: "
                         r"'OPTIMIZER\.MAXEVAL' is not a key of the FITMODE "
                         r"reference")

    def test_a_retired_name_is_a_warning_with_its_hint(self):
        # Pins: a role of a retired name fails the build with the hint of
        # its entry, cited by name or by id, as a key and as a block.
        # Before the fix: the fit roles do not exist.
        status, warnings, html = build({
            'reference.rst': ENTRIES,
            'guide.rst': page('Guide', 'Old :fit:key:`INIT_K`.\n\n'
                              'By id :fit:key:`RETIRED.INIT_K`.\n\n'
                              'A block :fit:block:`STRATEGY`.')},
            strict=True)
        self.assertNotEqual(status, 0)
        self.assertEqual(len(warnings), 3, warnings)
        for line, warning in zip((4, 6), warnings):
            self.assertIn(f"guide.rst:{line}: WARNING: fit:key: '", warning)
            self.assertIn("' is retired from FITMODE (RETIRED.INIT_K): "
                          "renamed to K_TOTAL inside an INIT block.", warning)
        self.assertIn("guide.rst:8: WARNING: fit:block: 'STRATEGY' is retired "
                      "from FITMODE (RETIRED.STRATEGY): its lines stand in the "
                      "SOLVER block.", warnings[2])
        # A retired name is no entry of a role: the text has no link.
        self.assertEqual(links(html['guide']), [])

    def test_a_name_declared_twice_is_a_warning(self):
        status, warnings, _ = build({
            'reference.rst': ENTRIES,
            'more.rst': page('More', '.. fit:key:: SOLVER.MAXEVAL\n'
                             '   :names: MAXEVAL\n\n   Again.')})
        self.assertEqual(len(warnings), 1, warnings)
        self.assertIn('fit: entry SOLVER.MAXEVAL is declared twice',
                      warnings[0])

    def test_a_long_id_is_not_a_long_literal_for_the_layout_rules(self):
        # Pins: with nfp_checks, a page of the Nested Fitting chapter may cite
        # an entry by an id longer than 40 characters: the literal the
        # rules see while the page is read is the name, as on the page.
        status, warnings, _ = build({
            'nfp/reference.rst': ENTRIES,
            'nfp/guide.rst': page(
                'Guide', 'A limit :fit:key:`PC_OBSERVABLE.cohesive_energy.'
                '--max-wall-time` and :fit:key:`!PC_OBSERVABLE.cohesive_'
                'energy.--max-wall-time`.')},
            extensions=('fit_domain', 'nfp_checks'))
        # No warning about the citing page (the others are about the root
        # document of the fixture, which has no Nested Fitting toctree).
        self.assertEqual(status, 0, warnings)
        self.assertEqual([w for w in warnings if w.startswith('nfp/guide')],
                         [])



def registry():
    """(the registry of the module in the HPO checkout the build finds,
    None) or (None, why there is none). A $TADAH_SOLVERS_SOURCE_DIR that names no
    checkout with the registry is a failure."""
    sys.path.insert(0, CONFIG)
    try:
        import read_solvers_registry
        import source_locator
    finally:
        sys.path.remove(CONFIG)
    try:
        solvers = read_solvers_registry.locate_solvers()
    except source_locator.SourceNotFound as err:
        if SOLVERS_VAR in os.environ:
            raise AssertionError(f'{SOLVERS_VAR} names no HPO checkout with the '
                                 f'registry: {err}')
        return None, f'no HPO checkout with the registry: {err}'
    blueprint = os.path.join(solvers, 'blueprint')
    loader = read_solvers_registry.load_loader(blueprint)
    return loader.load(blueprint), None


def nfp_files():
    sys.path.insert(0, NFP_DOCS)
    try:
        import nfp_files as module
    finally:
        sys.path.remove(NFP_DOCS)
    return module


def code_blocks(html, language):
    """The text of each code block of *language* the page shows."""
    return [html_lib.unescape(re.sub(r'<[^>]+>', '', m)) for m in re.findall(
        rf'<div class="highlight-{language} notranslate"><div '
        r'class="highlight"><pre>(.*?)</pre>', html, re.S)]


REG, NO_REGISTRY = (registry() if HAVE_SPHINX else (None, 'no Sphinx'))


@unittest.skipUnless(HAVE_SPHINX, 'Sphinx and sphinx_rtd_theme are required')
@unittest.skipIf(REG is None, NO_REGISTRY or '')
class RefusalTest(unittest.TestCase):
    """``.. fit:refusal::`` quotes a refusal of the module's parser from the
    invalid lines of the module's registry, which its conformance test
    checks against the parser: the line as a ``none`` block and the message
    as a ``text`` block, wrapped to 80 characters."""

    @classmethod
    def setUpClass(cls):
        invalid = [c for c in REG.cases() if c.kind == 'invalid']
        by_text = collections.defaultdict(list)
        for c in invalid:
            by_text[c.text.strip()].append(c)
        # A one-line invalid text of one entry, with a message longer than
        # a code line; and a text that several entries refuse differently.
        cls.single = next(
            v[0] for k, v in by_text.items() if len(v) == 1
            and '\n' not in k and '\n' not in v[0].error
            and 100 < len(v[0].error) < 400 and len(k) < 60)
        cls.ambiguous = next(
            v for k, v in by_text.items() if '\n' not in k
            and len({c.error for c in v}) > 1
            and len({c.wrap for c in v}) == len(v))

    def build_guide(self, text):
        return build({'nfp/guide.rst': page('Guide', text)},
                     extensions=('fit_domain', 'nfp_checks'))

    def guide_warnings(self, warnings):
        # The fixture's root document has no Nested Fitting toctree, which
        # nfp_checks reports; only the guide's warnings count here.
        return [w for w in warnings if w.startswith('nfp/guide')]

    def test_an_invalid_line_shows_the_message_of_its_entry(self):
        c = self.single
        status, warnings, html = self.build_guide(
            f'.. fit:refusal::\n\n   {c.text.strip()}\n')
        self.assertEqual(self.guide_warnings(warnings), [])
        self.assertEqual(code_blocks(html['nfp/guide'], 'none'),
                         [c.text.strip() + '\n'])
        shown = code_blocks(html['nfp/guide'], 'text')
        self.assertEqual(len(shown), 1, shown)
        lines = shown[0].rstrip('\n').split('\n')
        files = nfp_files()
        self.assertEqual(lines, files.wrap_output(c.error))
        self.assertGreater(len(lines), 1)
        self.assertTrue(all(len(l) <= 80 for l in lines), lines)
        # The convention of the quotes joins the lines into the message.
        self.assertIsNone(files.match_quote(lines, c.error))

    def test_a_line_of_several_entries_names_its_wrapper(self):
        cases = self.ambiguous
        text = cases[0].text.strip()
        status, warnings, html = self.build_guide(
            f'Line 3.\n\n.. fit:refusal::\n\n   {text}\n')
        mine = self.guide_warnings(warnings)
        self.assertEqual(len(mine), 1, warnings)
        self.assertRegex(mine[0], r'^nfp/guide\.rst:6: WARNING: fit:refusal: '
                         rf'"{re.escape(text)}" is an invalid line of '
                         rf'{len(cases)} entries with different messages')
        for c in cases:
            self.assertIn(f':wrap: {c.wrap} ({c.owner})', mine[0])
        c = cases[1]
        status, warnings, html = self.build_guide(
            f'.. fit:refusal::\n   :wrap: {c.wrap}\n\n   {text}\n')
        self.assertEqual(self.guide_warnings(warnings), [])
        self.assertEqual(code_blocks(html['nfp/guide'], 'text'),
                         ['\n'.join(nfp_files().wrap_output(c.error)) + '\n'])

    def test_the_file_option_shows_the_line_in_its_wrapper(self):
        c = self.single
        status, warnings, html = self.build_guide(
            f'.. fit:refusal::\n   :file:\n\n   {c.text.strip()}\n')
        self.assertEqual(self.guide_warnings(warnings), [])
        shown = code_blocks(html['nfp/guide'], 'none')
        self.assertEqual(len(shown), 1, shown)
        self.assertIn(c.text.strip(), shown[0])
        if c.wrap != 'none':
            self.assertGreater(len(shown[0].strip().split('\n')), 1)

    def test_a_line_no_entry_refuses_is_a_warning_with_the_closest(self):
        c = self.single
        wrong = c.text.strip() + ' extra'
        status, warnings, html = self.build_guide(
            f'Line 3.\n\n.. fit:refusal::\n\n   {wrong}\n')
        mine = self.guide_warnings(warnings)
        self.assertEqual(len(mine), 1, warnings)
        self.assertRegex(mine[0], r'^nfp/guide\.rst:6: WARNING: fit:refusal: '
                         rf'no invalid line of the registry of the module is '
                         rf'"{re.escape(wrong)}" \(closest: ')
        self.assertIn(f'"{c.text.strip()}" (:wrap: {c.wrap}, {c.owner})',
                      mine[0])
        self.assertEqual(code_blocks(html['nfp/guide'], 'text'), [])
        status, warnings, html = self.build_guide(
            f'.. fit:refusal::\n   :wrap: nosuchwrapper\n\n   '
            f'{c.text.strip()}\n')
        mine = self.guide_warnings(warnings)
        self.assertEqual(len(mine), 1, warnings)
        self.assertIn('with :wrap: nosuchwrapper', mine[0])

    def test_a_refusal_is_a_tested_quote_for_the_lint(self):
        # nfp_checks accepts the text block of the directive as a quote
        # that a test checks; a text block of the page without a marker is
        # a warning.
        c = self.single
        status, warnings, html = self.build_guide(
            f'.. fit:refusal::\n\n   {c.text.strip()}\n\n'
            '.. code-block:: text\n\n   unmarked\n')
        mine = self.guide_warnings(warnings)
        self.assertEqual(len(mine), 1, warnings)
        self.assertRegex(mine[0], r'^nfp/guide\.rst:8: WARNING: program output')


if __name__ == '__main__':
    unittest.main()
