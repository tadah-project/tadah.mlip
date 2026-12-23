# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests for docs/source/config/read_toml.py (the config-keys page generator).

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import importlib.util
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(DOCS, 'source', 'config'))

HAVE_PYTOMLPP = importlib.util.find_spec('pytomlpp') is not None

REASON = ('Removed in 2.0.0 with the legacy MPI training build. '
          'Delete the line.')
#: A registry of the FITMODE block without keys: every key of the blueprint
#: has its entry on the page.
NO_FITMODE = {'key': []}


def blueprint(extra_mblock=None):
    """A minimal blueprint: one ordinary key and one deprecated key, both
    inheriting their format and examples from a TYPES table as the real
    blueprint does. The deprecated key clears the inherited examples with
    an empty list, as CORE requires of a deprecated key."""
    mblock = {'INHERIT': ['TYPES.UINT'],
              'description': 'ScaLAPACK row block size.',
              'deprecated': {'reason': REASON, 'ignored': True},
              'examples': []}
    mblock.update(extra_mblock or {})
    return {
        'TYPES': {'UINT': {'value_type': ['UINT'],
                           'value_format': ['<unsigned integer>'],
                           'value_N': [1],
                           'examples': ['20']}},
        'ALLOWED_KEYS': {
            'LAMBDA': {'INHERIT': ['TYPES.UINT'],
                       'default_value': ['0'],
                       'description': 'Regularisation.'},
            'MBLOCK': mblock,
        },
    }


@unittest.skipIf(not HAVE_PYTOMLPP, 'pytomlpp is not installed')
class ReadTomlTest(unittest.TestCase):
    def setUp(self):
        import read_toml
        self.rt = read_toml

    def section(self, page, key):
        start = page.index('.. _%s:' % key)
        nxt = page.find('\n.. _', start + 1)
        return page[start:] if nxt < 0 else page[start:nxt]

    def test_import_has_no_side_effects(self):
        # conf.py runs the script; importing it (as these tests do) must not
        # look for CORE or write the generated page into the cwd.
        cwd = os.getcwd()
        with tempfile.TemporaryDirectory() as tmp:
            os.chdir(tmp)
            try:
                import importlib
                importlib.reload(self.rt)
                self.assertEqual(os.listdir(tmp), [])
            finally:
                os.chdir(cwd)

    def test_deprecated_key_is_rendered_as_a_warning_with_its_reason(self):
        page = self.rt.render(blueprint(), NO_FITMODE)
        sec = self.section(page, 'MBLOCK')
        self.assertIn('.. warning::\n\n   **Deprecated.** ' + REASON, sec)
        # The warning comes right after the title, before the format line.
        self.assertLess(sec.index('.. warning::'), sec.index('[*UINT*]'))
        # Inherited fields are still rendered.
        self.assertIn('[*UINT*] <unsigned integer>', sec)
        self.assertIn('ScaLAPACK row block size.', sec)
        self.assertNotIn('*Default*', sec)

    def test_deprecated_key_shows_no_example(self):
        # The page must not show how to use a key it says to delete: the
        # key's empty examples list wins over the inherited TYPES examples.
        # An example is a value of its key, shown as a line of the key (it
        # was shown bare, "20", before the examples became values only).
        page = self.rt.render(blueprint(), NO_FITMODE)
        self.assertNotIn('*Example*', self.section(page, 'MBLOCK'))
        self.assertIn('*Example* 1::\n\n       LAMBDA   20\n',
                      self.section(page, 'LAMBDA'))

    def test_each_example_line_is_shown_once_after_its_key(self):
        # Pins: an example is a value of its key (CORE's rule for the
        # blueprint), and one of several lines is one value per line; the
        # page shows each line once, as a configuration line of the key,
        # "<KEY>   <value>", as CoreUserConfigParser lists the examples of a
        # refused value. Blank lines and the blanks around a line are left
        # out; examples are numbered in order.
        # Before the fix: examples were shown as written, so a value was
        # shown without its key ("1.0 2.0"), and an example that began with
        # its key -- 64 in the blueprint until CORE made them values -- with
        # it once.
        bp = blueprint()
        bp['TYPES']['DOUBLES'] = {'value_type': ['{DOUBLE}'],
                                  'value_format': ['<double> ...'],
                                  'value_N': [-2147483647],
                                  'examples': ['2.0 -4.65 0.4']}
        bp['ALLOWED_KEYS']['CGRID2B'] = {
            'INHERIT': ['TYPES.DOUBLES'],
            'description': 'Centres.',
            'examples': ['LIN 10 0 6', '  1.0 2.0  \n\n1.5 2.5\n']}
        sec = self.section(self.rt.render(bp, NO_FITMODE), 'CGRID2B')
        self.assertIn('   *Example* 1::\n\n       CGRID2B   LIN 10 0 6\n\n',
                      sec)
        self.assertIn('   *Example* 2::\n\n       CGRID2B   1.0 2.0\n'
                      '       CGRID2B   1.5 2.5\n\n', sec)
        self.assertNotIn('*Example* 3', sec)
        self.assertEqual(sec.count('CGRID2B   '), 3)

    def test_key_of_a_lower_case_table_is_shown_by_its_upper_case_name(self):
        # Pins: a key is read whatever its letter case, and its section and
        # its example lines show it as the other keys are shown, in upper
        # case, so a link to it without a title reads BIAS. Its label keeps
        # the table's name (labels are matched without regard to case).
        # Before the fix: the section of a key whose blueprint table has a
        # lower-case name (bias, eamfast) had the heading "bias", which
        # every link to it without a title showed, and examples "bias   true".
        bp = blueprint()
        bp['TYPES']['BOOL'] = {'value_type': ['BOOL'],
                               'value_format': ['<boolean>'],
                               'value_N': [1],
                               'examples': ['true']}
        bp['ALLOWED_KEYS']['bias'] = {'INHERIT': ['TYPES.BOOL'],
                                      'description': 'An intercept.'}
        sec = self.section(self.rt.render(bp, NO_FITMODE), 'bias')
        self.assertTrue(sec.startswith('.. _bias:\n\nBIAS\n^^^^\n'), sec)
        self.assertIn('       BIAS   true\n', sec)
        self.assertNotIn('bias   ', sec)

    def test_ordinary_key_has_no_deprecation_warning(self):
        sec = self.section(self.rt.render(blueprint(), NO_FITMODE), 'LAMBDA')
        self.assertNotIn('Deprecated', sec)
        self.assertNotIn('.. warning::', sec)
        self.assertIn('*Default*: 0', sec)

    def test_long_description_is_a_paragraph_after_the_description(self):
        # Pins: the long description of a key, what it adds to the
        # description (when to change the key), starts a paragraph of its
        # own after the description.
        # Before the fix: its first line followed the description's line,
        # and RST joined the two into one paragraph.
        bp = blueprint()
        bp['ALLOWED_KEYS']['LAMBDA']['long_description'] = (
            '\nA positive value keeps the coefficients small.\n')
        sec = self.section(self.rt.render(bp, NO_FITMODE), 'LAMBDA')
        self.assertIn('   Regularisation.\n\n   A positive value keeps the '
                      'coefficients small.\n', sec)

    def test_page_intro_explains_deprecated_keys(self):
        page = self.rt.render(blueprint(), NO_FITMODE)
        intro = ' '.join(page[:page.index('.. _LAMBDA:')].split())
        self.assertIn('**Deprecated**', intro)
        # One warning per read lists the deprecated items it uses, each
        # once per run, with its line, its replacement and the release that
        # drops it. Before: one warning per key and process, with its
        # reason.
        self.assertIn('A read of a configuration or a potential that uses '
                      'deprecated items gives one warning on standard error',
                      intro)
        self.assertIn('Each item is listed once per run.', intro)
        self.assertIn('``WARNING: 2 deprecated items:``', intro)
        self.assertIn('``tadah info deprecated`` lists every deprecated and '
                      'retired item', intro)
        self.assertNotIn('Deprecated key MBLOCK', intro)
        # A potential holds no line of a deprecated key without effect:
        # every reader of a potential refuses it. Before: the page said
        # that a potential with one loads.
        self.assertIn('A deprecated key whose entry says that its value is '
                      'ignored has no effect: a potential holds no line of it '
                      '(:ref:`POTENTIAL_FORMAT`).', intro)
        self.assertNotIn('a potential that has it loads', intro)
        # The warning goes to standard error, also from pair_style tadah.
        self.assertIn('standard error', intro)
        self.assertIn('pair_style tadah', intro)

    def test_deprecated_key_and_values_give_their_replacement_and_no_release(self):
        # Pins: the entry of a deprecated key gives its reason and, when
        # set, what replaces it; each deprecated value of a key is a
        # paragraph of its entry, with its reason and replacement; the
        # release that drops an item, which the warning and tadah info
        # deprecated give, is not on the page (no version in a page).
        bp = blueprint({'deprecated': {'reason': 'Old.',
                                       'replacement': 'NBLOCK',
                                       'removed_in': '9.9.0'}})
        bp['ALLOWED_KEYS']['LAMBDA']['deprecated_values'] = {
            'OLD': {'reason': 'An old value.', 'replacement': 'NEW',
                    'removed_in': '9.9.0'}}
        page = self.rt.render(bp, NO_FITMODE)
        sec = self.section(page, 'MBLOCK')
        self.assertIn('**Deprecated.** Old.\n\n   Replaced by: NBLOCK\n', sec)
        lam = self.section(page, 'LAMBDA')
        self.assertIn('*Deprecated value* ``OLD``: An old value. Replaced by: '
                      'NEW.', lam)
        self.assertNotIn('.. warning::', lam)
        self.assertNotIn('9.9.0', page)
        self.assertNotIn('Replaced by', self.section(
            self.rt.render(blueprint(), NO_FITMODE), 'MBLOCK'))

    def test_the_page_starts_with_the_contents_block(self):
        # The page has more than three sections: the documentation build
        # (docs/tools/nfp_checks.py) requires the navigation block before
        # the first one. Before the fix: the page had none.
        page = self.rt.render(blueprint(), NO_FITMODE)
        block = ('.. contents::\n   :local:\n   :depth: 1\n'
                 '   :backlinks: none\n')
        self.assertEqual(page.count(block), 1, page[:2000])
        first = page.index('\n------')
        self.assertLess(page.index(block), first)
        self.assertGreater(page.index(block), page.index('\n======'))

    def test_page_intro_says_the_file_holds_the_fitmode_block(self):
        # A training configuration of `tadah train` holds the FITMODE block,
        # which every fit, nested fitting too, reads from it; its keys are
        # on a page of their own. The page said that nested fitting did not
        # use the file; then it named `tadah hpo`, whose three files a
        # nested fit of `tadah train` replaced by this one.
        page = self.rt.render(blueprint(), NO_FITMODE)
        intro = page[:page.index('.. _LAMBDA:')]
        self.assertNotRegex(intro, r'(?i)not used by|HPO module|tadah hpo')
        paragraphs = [p for p in intro.split('\n\n')
                      if 'holds a ``FITMODE`` block' in p]
        self.assertEqual(len(paragraphs), 1, intro)
        sentence = ' '.join(paragraphs[0].split())
        self.assertIn(':ref:`training_configuration`', sentence)
        self.assertIn(':ref:`fitmode_keys`', sentence)
        self.assertEqual(sentence.count('. '), 0, sentence)
        self.assertNotIn('.. note::', paragraphs[0])

    def test_allowed_values_are_listed(self):
        # blueprint field `allowed_values` (CORE): the only values of a
        # string key, matched without regard to case; any other value is an
        # error at its line.
        bp = blueprint()
        bp['TYPES']['STRING'] = {'value_type': ['STRING'],
                                 'value_format': ['<string>'],
                                 'value_N': [1],
                                 'examples': ['word']}
        bp['ALLOWED_KEYS']['EMBF0'] = {'INHERIT': ['TYPES.STRING'],
                                       'value_format': ['ZERO|FREE'],
                                       'allowed_values': ['ZERO', 'FREE'],
                                       'default_value': ['ZERO'],
                                       'examples': ['ZERO', 'FREE'],
                                       'description': 'Reference.'}
        sec = self.section(self.rt.render(bp, NO_FITMODE), 'EMBF0')
        self.assertIn('   *Allowed values*: ZERO / FREE (any case; any other '
                      'value is an error)\n', sec)
        self.assertLess(sec.index('*Allowed values*'), sec.index('*Default*'))
        self.assertNotIn('*Allowed values*', self.section(self.rt.render(bp, NO_FITMODE),
                                                          'LAMBDA'))

    def test_exact_in_potential_is_shown(self):
        # blueprint field `exact_in_potential` (CORE): a key whose numbers a
        # potential records exactly whatever NUMERIC is (the cutoff and grid
        # keys, which a load checks exactly). The page says so after the
        # value count; a key without the field (or with it false) says
        # nothing. Before the fix the field was not rendered.
        bp = blueprint()
        bp['TYPES']['DOUBLES'] = {'value_type': ['{DOUBLE}'],
                                  'value_format': ['<double> ...'],
                                  'value_N': [-2147483647],
                                  'examples': ['3.0']}
        bp['ALLOWED_KEYS']['RCUT2B'] = {'INHERIT': ['TYPES.DOUBLES'],
                                        'exact_in_potential': True,
                                        'description': 'Cutoff.'}
        bp['ALLOWED_KEYS']['WEIGHTS'] = {'INHERIT': ['TYPES.DOUBLES'],
                                         'exact_in_potential': False,
                                         'description': 'Weights.'}
        page = self.rt.render(bp, NO_FITMODE)
        sec = self.section(page, 'RCUT2B')
        self.assertIn('   *In a potential file*: written exactly, whatever '
                      'NUMERIC is (a load checks it exactly)\n', sec)
        self.assertLess(sec.index('*Max number of values*'),
                        sec.index('*In a potential file*'))
        self.assertNotIn('*In a potential file*',
                         self.section(page, 'WEIGHTS'))
        self.assertNotIn('*In a potential file*',
                         self.section(page, 'LAMBDA'))

    def test_multiline_reason_stays_inside_the_warning(self):
        sec = self.section(
            self.rt.render(blueprint({'deprecated': {'reason':
                                                     'Line one.\nLine two.'}}),
                           NO_FITMODE),
            'MBLOCK')
        self.assertIn('   **Deprecated.** Line one.\n   Line two.\n', sec)

    def test_retired_key_keeps_its_label_with_reason_replacement_and_conversion(self):
        # Pins: a retired key (CORE's blueprint field `retired`, a table of
        # reason, replacement and conversion) keeps its section and label
        # (an anchor the published pages cite), after the title a warning
        # "**Retired.**" with the reason, then "Replaced by:" and
        # "Conversion:", before the format line; it shows no example and no
        # default (a retired key has neither).
        # Before the fix: the field was not rendered: the section read as
        # an ordinary key.
        bp = blueprint()
        bp['TYPES']['DOUBLE'] = {'value_type': ['DOUBLE'],
                                 'value_format': ['<double>'],
                                 'value_N': [1],
                                 'examples': ['2.0']}
        bp['ALLOWED_KEYS']['FWEIGHT'] = {
            'INHERIT': ['TYPES.DOUBLE'],
            'description': 'Retired: the force weight.',
            'examples': [],
            'retired': {'reason': 'It weighted each force component.',
                        'replacement': 'FSIGMA, the force error scale',
                        'conversion': 'FSIGMA = 1/sqrt(FWEIGHT) eV/A.'}}
        sec = self.section(self.rt.render(bp, NO_FITMODE), 'FWEIGHT')
        self.assertTrue(sec.startswith('.. _FWEIGHT:\n\nFWEIGHT\n'))
        self.assertIn('.. warning::\n\n   **Retired.** It weighted each force '
                      'component.\n', sec)
        self.assertIn('   Replaced by: FSIGMA, the force error scale\n', sec)
        self.assertIn('   Conversion: FSIGMA = 1/sqrt(FWEIGHT) eV/A.\n', sec)
        self.assertLess(sec.index('**Retired.**'), sec.index('[*DOUBLE*]'))
        self.assertNotIn('*Example*', sec)
        self.assertNotIn('*Default*', sec)
        self.assertNotIn('**Retired.**', self.section(self.rt.render(bp, NO_FITMODE),
                                                      'LAMBDA'))

    def test_page_intro_explains_retired_keys(self):
        # Pins: the page says what a retired key does: a command that fits
        # nothing reads a configuration that has one, with one notice per
        # read, a fit refuses it with its conversion, and a potential holds
        # none (before every reader of a potential refused the line, a
        # potential that had one loaded with a notice); and what its entry
        # gives in words that fit every
        # retired key: the reason, what replaces it and the conversion
        # (EWEIGHT_TEMP has no key in its place, and UNCERTAINTY, WCOV and
        # WNOISE weighted no training data).
        # Before the fix: it said "another key replaces it"; then that every
        # retired key weighted the training data of a fit.
        page = self.rt.render(blueprint(), NO_FITMODE)
        intro = ' '.join(page[:page.index('.. _LAMBDA:')].split())
        self.assertIn('**Retired**', intro)
        self.assertIn('one notice', intro)
        self.assertIn('refuses', intro)
        self.assertIn('A potential holds no line of a retired key '
                      '(:ref:`POTENTIAL_FORMAT`).', ' '.join(intro.split()))
        self.assertNotIn('still loads', intro)
        self.assertIn('its entry gives the reason, what replaces it and its '
                      'conversion', intro)
        self.assertNotIn('another key replaces it', intro)
        self.assertNotIn('A key marked **Retired** weighted the training data',
                         intro)

    def command_blueprint(self):
        """blueprint() with a key only commands read (ANALYTICS, the option
        --analytics of predict, default false), a key of a nested command's
        configuration file (EAM of expand, which reads a
        configuration file, written out in its group), a key no command
        reads (QUANTITY), the positional argument of explain (OPTION) and
        an option that one command retires (THRESHOLD: a retired option of
        data balance, read by data dedup), as CORE marks them
        (command_only)."""
        bp = blueprint()
        bp['ALLOWED_KEYS']['analytics'] = {
            'INHERIT': ['TYPES.UINT'], 'description': 'Performs analytics.',
            'cli_long_flag': '--analytics', 'cli_short_flag': '-A',
            'default_value': ['false'], 'command_only': True}
        bp['ALLOWED_KEYS']['eam'] = {
            'INHERIT': ['TYPES.UINT'], 'description': 'EAM table.',
            'cli_long_flag': '', 'command_only': True}
        bp['ALLOWED_KEYS']['quantity'] = {
            'INHERIT': ['TYPES.UINT'], 'description': 'Generic quantity.',
            'cli_long_flag': '--quantity', 'command_only': True}
        bp['ALLOWED_KEYS']['option'] = {
            'INHERIT': ['TYPES.UINT'], 'description': 'Positional argument.',
            'cli_long_flag': 'OPTION', 'command_only': True}
        bp['ALLOWED_KEYS']['threshold'] = {
            'INHERIT': ['TYPES.UINT'], 'description': 'Threshold.',
            'cli_long_flag': '--threshold', 'command_only': True}
        retired = {'reason': 'It rescaled the priorities.',
                   'replacement': 'the priorities of the data',
                   'conversion': 'No option converts it.'}
        bp['TASKS'] = {
            'predict': {'description': 'Predicts.', 'long_description': '',
                        'examples': [],
                        'keys': {'INHERIT': ['ALLOWED_KEYS.analytics']}},
            'explain': {'description': 'Explains.', 'long_description': '',
                        'examples': [],
                        'keys': {'INHERIT': ['ALLOWED_KEYS.option']}},
            'data': {'description': 'Data.', 'long_description': '',
                     'examples': [],
                     'print': {'description': 'Prints.',
                               'long_description': '', 'examples': [],
                               'keys': {'INHERIT':
                                        ['ALLOWED_KEYS.analytics']}},
                     'balance': {'description': 'Balances.',
                                 'long_description': '', 'examples': [],
                                 'keys': {'INHERIT':
                                          ['ALLOWED_KEYS.threshold'],
                                          'threshold': {
                                              'description': 'Retired.',
                                              'retired': retired}}},
                     'dedup': {'description': 'Removes duplicates.',
                               'long_description': '', 'examples': [],
                               'keys': {'INHERIT':
                                        ['ALLOWED_KEYS.threshold']}}},
            'expand': {'description': 'Expands.', 'long_description': '',
                       'examples': [],
                       'groups': {'input': {
                           'description': 'One of:',
                           'keys': {'INHERIT': ['ALLOWED_KEYS.config'],
                                    'eam': {}}}}},
        }
        return bp

    def test_command_only_key_names_the_commands_that_read_it(self):
        # Pins: a key that only commands read (blueprint field command_only,
        # CORE) is marked so in its entry, with a link to the rule of such
        # a key (the Quick Start's Config File section, its owner), and
        # named as CORE's messages name it: the option and the commands
        # whose options or keys list it, "the option ``--analytics``
        # (``-A``) of ``tadah data print`` and ``tadah predict``"; a key of
        # a command's configuration file without an option, "a key of
        # ``tadah expand``"; one that no command reads, "read by no command;
        # every configuration file refuses its line". The entry does not
        # restate the rule of every such key. An ordinary key says none of
        # it.
        # Before the fix: each of the 79 entries restated the rule ("a
        # configuration file of another command refuses its line, and a
        # potential that holds it is read without it, with a warning"),
        # and QUANTITY's said that a configuration file of another command
        # refuses its line, of a key no command reads.
        page = self.rt.render(self.command_blueprint(), NO_FITMODE)
        sec = ' '.join(self.section(page, 'analytics').split())
        self.assertIn('*Command key* (:ref:`SupportedKEYS`): the option '
                      '``--analytics`` (``-A``) of ``tadah data print`` and '
                      '``tadah predict``.', sec)
        self.assertNotIn('refuses its line', sec)
        self.assertNotIn('potential', sec)
        eam = ' '.join(self.section(page, 'eam').split())
        self.assertIn('*Command key* (:ref:`SupportedKEYS`): a key of '
                      '``tadah expand``.', eam)
        self.assertNotIn('refuses its line', eam)
        quantity = ' '.join(self.section(page, 'quantity').split())
        self.assertIn('*Command key* (:ref:`SupportedKEYS`): read by no '
                      'command; every configuration file refuses its line.',
                      quantity)
        self.assertNotIn('another command', quantity)
        self.assertNotIn('Command key', self.section(page, 'LAMBDA'))

    def test_command_key_note_is_a_paragraph_of_its_own(self):
        # Pins: the note of a command key ends its paragraph, so that the
        # default after it is a paragraph of its own.
        # Before the fix: the note ended with one newline, and "*Default*:
        # false" was rendered inside the note's paragraph.
        sec = self.section(self.rt.render(self.command_blueprint(), NO_FITMODE),
                           'analytics')
        self.assertIn('``tadah predict``.\n\n   *Default*: false\n', sec)

    def test_a_command_that_retires_an_option_does_not_read_it(self):
        # Pins: a command whose table writes the key out as retired (an
        # option it refuses with the reason, such as --threshold of tadah
        # data balance) is not a command that reads it: THRESHOLD is read
        # by tadah data dedup alone, and its entry names that command
        # alone, as CORE's commands_reading_key does.
        # Before the fix: the entry named tadah data balance and tadah
        # data dedup.
        bp = self.command_blueprint()
        self.assertEqual(self.rt.commands_reading(bp)['THRESHOLD'],
                         ['tadah data dedup'])
        sec = ' '.join(self.section(self.rt.render(bp, NO_FITMODE), 'threshold').split())
        self.assertIn('the option ``--threshold`` of ``tadah data dedup``.',
                      sec)
        self.assertNotIn('balance', sec)

    def test_positional_key_is_the_argument_of_its_command(self):
        # Pins: a key whose cli_long_flag does not start with "-" is the
        # positional argument of the commands that read it (OPTION of tadah
        # explain), named so: "the argument of ``tadah explain``", as
        # CORE's messages name it.
        # Before the fix: "A key of ``tadah explain``", of a command that
        # reads no configuration file.
        sec = ' '.join(self.section(self.rt.render(self.command_blueprint(), NO_FITMODE),
                                    'option').split())
        self.assertIn('*Command key* (:ref:`SupportedKEYS`): the argument of '
                      '``tadah explain``.', sec)
        self.assertNotIn('a key of', sec)

    def test_command_key_of_no_configuration_file_shows_no_example(self):
        # Pins: an example of a key is shown as a line of a configuration
        # file ("<KEY>   <value>"); a command key that no command reading a
        # configuration file reads (an option of tadah predict or tadah
        # data, the argument of tadah explain, a key no command reads) has
        # no such line, as every configuration file refuses it, so its
        # entry shows no example: the reference of the command-line
        # options gives the options of each command with their examples. A
        # command key of a command that reads a configuration file (a key
        # of tadah expand) keeps its examples, as does every other key.
        # Before the fix: ANALYTICS showed the example "analytics   20", a
        # line every configuration file refuses.
        page = self.rt.render(self.command_blueprint(), NO_FITMODE)
        for key in ('analytics', 'quantity', 'option', 'threshold'):
            with self.subTest(key=key):
                self.assertNotIn('*Example*', self.section(page, key))
        self.assertIn('*Example* 1::\n\n       EAM   20\n',
                      self.section(page, 'eam'))
        self.assertIn('*Example* 1::\n\n       LAMBDA   20\n',
                      self.section(page, 'LAMBDA'))

    def test_page_intro_explains_command_only_keys(self):
        # Pins: the page says what a key marked Command key is, that its
        # entry names the commands and shows an example line only when one
        # of them reads a configuration file, that a configuration file of
        # another command, or of a command whose -c needs the key's option
        # (OUTFILE of tadah analysis dataset_stats), refuses its line (this
        # page is the rule's home: the format section no longer states it),
        # and that
        # a potential holds no such line (the entry of POTENTIAL_FORMAT
        # says that every reader of a potential refuses one).
        # Before every reader refused a line of a potential that is no key
        # of its model: it said that a potential was read without it, with
        # one warning per key that went where the warning of a deprecated
        # key goes, and that an OUTFILE line of a potential gave no warning.
        # Before the fix: it said that the line "is refused at its line"
        # and that the warning of a potential goes to standard error,
        # which pair_style tadah writes to its log instead; then it named
        # only a configuration file of another command, and gave every
        # line of a command key in a potential a warning, OUTFILE too.
        page = self.rt.render(self.command_blueprint(), NO_FITMODE)
        intro = ' '.join(page[:page.index('.. _LAMBDA:')].split())
        self.assertIn('only some commands read', intro)
        self.assertIn('Its entry names the commands, and shows an example '
                      'line only when one of them reads a configuration '
                      'file.', intro)
        self.assertIn('A configuration file of another command, or of a '
                      "command whose ``-c`` needs the key's option, "
                      'refuses its line.', intro)
        self.assertIn('A potential holds no such line '
                      '(:ref:`POTENTIAL_FORMAT`).', intro)
        self.assertNotIn('loads without it', intro)
        self.assertNotIn('is refused at its line', intro)

    def test_a_key_of_fitmode_keeps_its_label_and_links_to_its_entry(self):
        # Pins: a key whose text in the registry of the FITMODE block is
        # that of the blueprint (text = "blueprint") is a key of the block:
        # its entry on this page keeps its label, the anchor of the
        # published page, and its heading, and links to its entry on the
        # page of the block, BLOCK.KEY by the first block it stands in;
        # its own text is not repeated here. A key without such a line in
        # the registry keeps its entry.
        # Before the fix: every key of the blueprint had its whole entry
        # here, LAMBDA among them, and no page held the keys of FITMODE.
        fitmode = {'key': [
            {'name': 'LAMBDA', 'blocks': ['OBJECTIVE'], 'text': 'blueprint'},
            {'name': 'MBLOCK', 'blocks': ['FITMODE', 'STAGE'],
             'doc': 'A key of its own text.'}]}
        page = self.rt.render(blueprint(), fitmode)
        sec = self.section(page, 'LAMBDA')
        self.assertEqual(sec, '.. _LAMBDA:\n\nLAMBDA\n^^^^^^\n\n'
                         '   A key of the ``FITMODE`` block: '
                         ':fit:key:`OBJECTIVE.LAMBDA`.\n\n')
        self.assertNotIn('Regularisation.', page)
        self.assertIn('ScaLAPACK row block size.',
                      self.section(page, 'MBLOCK'))
        intro = ' '.join(page[:page.index('.. _LAMBDA:')].split())
        self.assertIn('This section contains the keys that Tadah! reads '
                      'outside the ``FITMODE`` block; :ref:`fitmode_keys` '
                      'holds those of the block. The entry here of a key of '
                      'the block links to its entry there.', intro)

    def test_the_keys_of_fitmode_are_those_of_the_registry(self):
        # Pins: the keys of the block whose text is the blueprint's are
        # read from MLIP's fitmode.toml, the registry the program is built
        # from; each is a configuration key of the blueprint.
        import fitmode_registry
        fitmode = fitmode_registry.load_every_build(
            fitmode_registry.locate_mlip())
        homes = self.rt.fitmode_homes(fitmode)
        self.assertEqual(homes['DBFILE'], 'DATA.DBFILE')
        self.assertEqual(homes['VERBOSE'], 'FITMODE.VERBOSE')
        self.assertEqual(homes['ESIGMA'], 'OBJECTIVE.ESIGMA')
        self.assertNotIn('STRATEGY', homes)
        import blueprint_source
        import pytomlpp
        allowed = {k.upper() for k in pytomlpp.load(
            blueprint_source.locate_blueprint()).get('ALLOWED_KEYS', {})}
        self.assertLessEqual(set(homes), allowed)


class HeaderTest(unittest.TestCase):
    """The text of the page above the keys (read_toml.header), read from
    the source of the generator: it runs without pytomlpp."""

    def header(self):
        import ast
        path = os.path.join(DOCS, 'source', 'config', 'read_toml.py')
        with open(path, encoding='utf-8') as f:
            tree = ast.parse(f.read())
        for node in tree.body:
            if (isinstance(node, ast.Assign) and
                    [getattr(t, 'id', None) for t in node.targets] ==
                    ['header']):
                return ast.literal_eval(node.value)
        self.fail('read_toml.py assigns no header')

    def test_no_form_a_training_configuration_refuses(self):
        # Pins: the rules of every key above the entries give no line of
        # a key that a training configuration refuses, and name none:
        # FIXINDEX and FIXWEIGHT (FIX WEIGHTS of a stage holds
        # coefficients), OALGO (ALGO of the SOLVER block) and LAMBDA -1
        # (FIT LAMBDA). Before the fix the separators were shown with
        # ``FIXWEIGHT 0.1,0.2`` and its line to write, ``FIXWEIGHT 0.1
        # 0.2``, the index lists with ``FIXINDEX 13,14``, and the lists
        # whose length other keys give named FIXWEIGHT.
        header = self.header()
        for retired in ('FIXINDEX', 'FIXWEIGHT', 'OALGO', 'LAMBDA -1'):
            with self.subTest(retired=retired):
                self.assertNotIn(retired, header)
        self.assertIn('``SGRID2B 0.1,0.2``', header)
        self.assertIn('(``SGRID2B 0.1 0.2``)', header)


if __name__ == '__main__':
    unittest.main()
