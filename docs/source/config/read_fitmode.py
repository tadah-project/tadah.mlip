#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Generate config/fitmode_keys.rst, the reference of the blocks and keys of
the FITMODE block that every build reads, from MLIP's registry.

    read_fitmode.py [--out FILE]

Sources:

    MLIP's blueprint/fitmode.toml   the registry of the block (read and
                                    checked by MLIP's own loader,
                                    gen_fitmode.load: fitmode_registry.py)
    CORE's blueprint_tadah.toml     the text of a key whose text field is
                                    blueprint: its configuration key
    HPO's blueprint/nfptarget.toml  the text of a key whose text field is
                                    module: the top-level key of its name in
                                    the registry of the optional module
                                    (read_solvers_registry.py reads it)

The page holds one entry per block, strategy, key, form and closed-form
algorithm of the registry, each a directive of the fit domain
(docs/tools/fit_domain.py) whose target is its id, so that the :fit: roles
find it: a block BLOCK.<name>, a strategy STRATEGY.<name>, a key the block
it stands in and its name (BLOCK.KEY; a key of several blocks has the id of
each), a form FORM.<name>, an algorithm LIB:ALGO. An entry shows its text
(the doc field, or the text that its text field names) and a field list of
what the registry says of it (Syntax, Values, Default, Where, Kind, Repeat
and the like; an empty field is left out). The page is written into
docs/source/config/ (or FILE) and ignored by git; conf.py runs this script
on every build. The output depends only on the registries (no date, no
path), so two runs write the same file. A registry that its loader
refuses, a key whose text cannot be found, a value type or a field that
the page has no words for stops the build with the reason.
"""
from __future__ import annotations

import argparse
import os
import re
import sys

try:
    import tomllib
except ImportError:
    sys.exit(
        "read_fitmode.py needs Python 3.11 or later: it reads MLIP's "
        "blueprint/fitmode.toml with tomllib, which Python "
        f"{sys.version_info.major}.{sys.version_info.minor} does not have "
        f"({sys.executable}); build the documentation with Python 3.11 or "
        "later")

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import blueprint_source  # noqa: E402
import fitmode_registry as fmr  # noqa: E402
import read_solvers_registry as rhr  # noqa: E402
import source_locator  # noqa: E402
from read_solvers_registry import literal, role  # noqa: E402

OUT = os.path.join(HERE, 'fitmode_keys.rst')
LABEL = 'fitmode_keys'
TITLE = 'FITMODE Block'
INTRO = (
    'This page lists the blocks and keys of the ``FITMODE`` block that every '
    'build of ``tadah`` reads, each entry with its syntax, values, default '
    'and the blocks it stands in: the strategies and the run settings, the '
    'data settings of a ``DATA`` block, the lines of a stage, the forms and '
    'settings of an objective, and the closed-form algorithms of a solver. '
    'The keys outside the block are on :ref:`ConfigSection`, and those that '
    'the optional module of the iterative solvers reads are on '
    ':ref:`nfp_reference`.')

#: The words of a kind of setting (the field kind of a key).
KINDS = {'run': 'a run setting', 'data': 'a data setting',
         'objective': 'an objective setting', 'solver': 'a solver setting'}
#: The words of a repeat rule of a key and of a block.
KEY_REPEAT = {'once': 'Once: a second line is refused.',
              'add': 'Each line adds one more.'}
BLOCK_REPEAT = {'once': 'Once: a second block is refused.',
                'add': 'Each block is one more.'}
#: The placeholder of a value of each type in a line's syntax.
PLACEHOLDERS = {'integer': '<n>', 'unsigned': '<n>', 'digits': '<n>',
                'number': '<x>', 'decimal': '<x>', 'string': '<file>',
                'name': '<name>', 'tokens': '...', 'strategy': '<strategy>',
                'form': '<form>'}
#: The noun of a whole number and of a number, by type.
NOUNS = {'integer': 'an integer', 'unsigned': 'a whole number',
         'digits': 'a whole number', 'number': 'a number',
         'decimal': 'a number'}
#: The keys and blocks that the optional module reads in a block of every
#: build, by the page of the module that lists them.
MODULE_PAGES = {
    'OBJECTIVE': 'the lines of the loss that the optional module reads in '
                 'it are on :ref:`nfp_ref_pc_options` and '
                 ':ref:`nfp_ref_target_keys`',
    'SOLVER': 'the keys and blocks of an iterative algorithm, which the '
              'optional module reads in it, are on '
              ':ref:`nfp_ref_optimizer_keys` and :ref:`nfp_ref_target_keys`'}


class GenerationError(Exception):
    """The registry cannot be written as the reference page; says why."""


class Page(rhr.Page):
    GENERATED = ('.. Generated by config/read_fitmode.py from the registry '
                 'of the FITMODE block,\n   mlip/blueprint/fitmode.toml: do '
                 'not edit by hand.')


class Texts:
    """The writer of the entries: registry text as reStructuredText, its
    `code` spans and the {name} placeholders of a message that a check's
    doc names as inline literals, and every other markup character
    escaped (read_solvers_registry.prose)."""

    @staticmethod
    def text(text, entry):
        return rhr.prose(re.sub(r'(?<![$`])(\{[A-Za-z_]\w*\})', r'`\1`',
                                text))


def blueprint_text(text):
    """A text of CORE's blueprint, reStructuredText already, as the lines of
    one paragraph block: a blank line before and after a top-level list,
    as config/read_toml.py writes the text, the lines joined with the
    indent of an entry's body."""
    out, in_list, previous_blank = [], False, True
    for line in text.strip('\n').splitlines():
        if line.startswith(('- ', '* ', '+ ')):
            if not in_list and not previous_blank:
                out.append('')
            in_list = True
        elif not line.strip():
            in_list = False
        elif in_list and not line[0].isspace():
            out.append('')
            in_list = False
        out.append(line)
        previous_blank = not line.strip()
    return '\n   '.join(out).replace('\n   \n', '\n\n')


def number(value):
    return rhr.number(value)


def value_text(value, data):
    """One value of a line in words."""
    kind = value['type']
    if kind in NOUNS:
        lo = number(value['min']) if 'min' in value else None
        hi = number(value['max']) if 'max' in value else None
        text = rhr.number_range(NOUNS[kind], lo, hi,
                                bool(value.get('min_open')),
                                bool(value.get('max_open')))
        if value.get('excluded'):
            text += ', other than ' + ' or '.join(number(v) for v in
                                                  value['excluded'])
    elif kind == 'word':
        text = 'one of ' + rhr.words(value['words'])
        if value.get('case') == 'any':
            text += ', in any letter case'
    elif kind == 'bool':
        text = rhr.words(['true', 'false'])
    elif kind == 'string':
        text = 'a file'
    elif kind == 'name':
        text = 'a name'
    elif kind == 'tokens':
        text = 'the rest of the line'
    elif kind == 'strategy':
        text = 'a strategy, ' + ' or '.join(
            role('key', 'STRATEGY.' + s['name']) for s in data['strategy'])
    elif kind == 'form':
        text = 'a form, ' + ', '.join(
            role('key', 'FORM.' + f['name']) for f in data['form'])
    else:
        raise GenerationError(f'a value of type {kind!r} has no words on the '
                              'reference page')
    flags = []
    if value.get('repeat'):
        flags.append('one or more')
    if value.get('optional'):
        flags.append('optional')
    return text + ('; ' + ', '.join(flags) if flags else '')


def syntax(key):
    """The syntax of a key's line, a placeholder for each value; two values
    of one placeholder are numbered."""
    values = key['values']
    marks = []
    for v in values:
        if v['type'] == 'word':
            marks.append(' | '.join(v['words']))
        elif v['type'] == 'bool':
            marks.append('true | false')
        elif v['type'] in PLACEHOLDERS:
            marks.append(PLACEHOLDERS[v['type']])
        else:
            raise GenerationError(f"{key['name']}: a value of type "
                                  f"{v['type']!r} has no placeholder")
    counts = {m: marks.count(m) for m in marks if m.startswith('<')}
    seen = {}
    for i, m in enumerate(marks):
        if counts.get(m, 0) > 1:
            seen[m] = seen.get(m, 0) + 1
            marks[i] = m[:-1] + str(seen[m]) + '>'
    out = []
    for v, m in zip(values, marks):
        if v.get('repeat'):
            m += ' ...'
        out.append(f'[{m}]' if v.get('optional') else m)
    return ' '.join([key['name']] + out), marks


class Reference:
    """The page of the registry of every build *data*, with the texts of
    CORE's blueprint *blueprint* and of the module's registry *module*."""

    def __init__(self, data, blueprint, module):
        self.data, self.module = data, module
        self.allowed = {k.upper(): v for k, v in
                        blueprint.get('ALLOWED_KEYS', {}).items()}
        self.by_id = module.by_id()
        self.writer = Texts()

    def entry(self, *args, **kw):
        return rhr.Entry(self.writer, *args, **kw)

    def blocks(self, names):
        return ', '.join('the top level of a configuration' if n == 'ROOT'
                         else role('block', 'BLOCK.' + n) for n in names)

    def text(self, entry, key):
        """The text of a key: its doc, or the text its text field names."""
        if 'doc' in key:
            return entry.para(key['doc'])
        home, name = key['text'], key['name']
        if home == 'blueprint':
            b = self.allowed.get(name)
            if b is None:
                raise GenerationError(f'[[key]] {name}: text is blueprint, '
                                      'and the blueprint has no configuration '
                                      f'key {name}')
            for field in ('description', 'long_description'):
                if b.get(field, '').strip():
                    entry.para(blueprint_text(b[field]), raw=True)
            return entry
        e = self.by_id.get('ROOT.' + name)
        if e is None:
            raise GenerationError(f'[[key]] {name}: text is module, and the '
                                  'registry of the module has no top-level '
                                  f'key {name}')
        for text in (e.doc, e.long_doc, getattr(e, 'quirk', '')):
            entry.para(text)
        return entry

    def module_checks(self, entry, key):
        """The Checks field of a key whose text is the module's: the
        messages of the checks of the module's key, each captioned with
        when it comes."""
        if key.get('text') == 'module':
            entry.checks(self.by_id['ROOT.' + key['name']].checks)
        return entry

    # ---- entries --------------------------------------------------------
    def block_entry(self, b):
        name = b['name'] + ('<n>' if b.get('numbered') else '')
        names = [b['name']]
        if b.get('numbered'):
            names += [f"{b['name']}{i}" for i in range(1, max(
                s['stages'] for s in self.data['strategy']) + 1)]
        entry = self.entry('block', 'BLOCK.' + b['name'], name, names=names)
        entry.para(b['doc'])
        entry.line('Syntax', f'{literal(name)} … {literal("END" + name)}')
        entry.line('Where', self.blocks(b['parents']))
        entry.line('Repeat', BLOCK_REPEAT[b['repeat']])
        keys = [k for k in self.data['key'] if b['name'] in k['blocks']]
        entry.line('Keys', ', '.join(
            role('key', fmr.key_id(b['name'], k['name'])) for k in keys))
        children = [c['name'] for c in self.data['block']
                    if b['name'] in c['parents']]
        entry.line('Blocks', self.blocks(children))
        if b['name'] in MODULE_PAGES:
            entry.line('Module', rhr.capital(rhr.sentence(
                MODULE_PAGES[b['name']])))
        return entry

    def strategy_entry(self, s):
        entry = self.entry('key', 'STRATEGY.' + s['name'], s['name'],
                           names=[s['name']], annotation='(STRATEGY)')
        entry.para(s['doc'])
        entry.line('Syntax', literal('STRATEGY ' + s['name']))
        entry.items('Stages', [
            f"{role('block', 'STAGE' + str(i) + ' <BLOCK.STAGE>')}, of the "
            f"form {role('key', 'FORM.' + form)}"
            for i, form in enumerate(s['forms'], start=1)])
        return entry

    def key_entry(self, k):
        name, blocks = k['name'], k['blocks']
        ident = fmr.key_id(blocks[0], name)
        also = tuple(fmr.key_id(b, name) for b in blocks[1:])
        entry = self.entry('key', ident, name, names=[name], also=also)
        self.text(entry, k)
        line, marks = syntax(k)
        entry.line('Syntax', literal(line))
        if len(k['values']) == 1:
            entry.line('Values', rhr.sentence(rhr.capital(
                value_text(k['values'][0], self.data))))
        else:
            entry.items('Values', [
                f'{literal(m)}: ' + rhr.sentence(value_text(v, self.data))
                if m.startswith('<') else
                rhr.sentence(rhr.capital(value_text(v, self.data)))
                for v, m in zip(k['values'], marks)])
        entry.line('Default', self.default(k))
        entry.line('Where', self.blocks(blocks))
        if k.get('kind'):
            entry.line('Kind', rhr.capital(rhr.sentence(KINDS[k['kind']])))
        entry.line('Repeat', KEY_REPEAT[k.get('repeat', 'once')])
        if k.get('restate'):
            entry.line('Restated', 'A stage may restate it, or give it the '
                       'value ``NONE``, under which the stage takes its '
                       'default.')
        if k.get('fit'):
            entry.line('Fitted', 'A ' + role('key', 'STAGE.FIT') + ' line '
                       'of the stage around can fit it.')
        if k.get('training_only'):
            entry.line('Data', 'It acts on training data alone.')
        if k.get('forms'):
            entry.line('Forms', 'An objective of the form ' + rhr.rhr_words(
                [role('key', 'FORM.' + f) for f in k['forms']]) + ' reads it.')
        if k.get('read_with'):
            entry.line('Read with', 'Only the fit of a stage with the line '
                       f"{literal('FIT ' + k['read_with'])} reads it.")
        takers = [f"{a['lib']}:{a['name']}" for a in self.data['algorithm']
                  if name in a.get('keys', [])]
        if takers:
            entry.line('Algorithms', ', '.join(role('algo', a)
                                               for a in takers)
                       + ' take it.')
        if k.get('module') == 'solvers':
            entry.line('Read by', 'The iterative solvers of the optional '
                       'module.')
        return self.module_checks(entry, k)

    @staticmethod
    def default(k):
        values = k.get('default', [])
        if not values:
            return ''
        text = literal(' '.join(values).replace('{strategy}', '<strategy>'))
        if '{strategy}' in ' '.join(values):
            text += ', with the name of the strategy in lower case'
        if k.get('default_per'):
            text += (' for each entry of '
                     + role('key', fmr.key_id(k['blocks'][0],
                                              k['default_per'])))
        return text

    def form_entry(self, f):
        entry = self.entry('key', 'FORM.' + f['name'], f['name'],
                           annotation='(FORM)')
        entry.line('Syntax', literal('FORM ' + f['name']))
        if f['lib']:
            algo = role('algo', f"{f['lib']}:{f['algo']}")
            entry.line('Algorithm', f'{algo}, in a stage whose '
                       f"{role('block', 'BLOCK.SOLVER')} block has no "
                       f"{role('key', 'SOLVER.LIB')} and "
                       f"{role('key', 'SOLVER.ALGO')} line.")
        else:
            entry.line('Algorithm', 'An iterative algorithm of the optional '
                       'module.')
        data = [w for w, on in (('TRAINING', f['training']),
                                ('VALIDATION', f['validation'])) if on]
        entry.line('Data', 'It reads the data of the '
                   + ' and '.join(role('key', 'STAGE.' + d) for d in data)
                   + ' line of its stage.' if data else '')
        stages = [f"{role('block', 'STAGE' + str(i) + ' <BLOCK.STAGE>')} of "
                  f"{role('key', 'STRATEGY.' + s['name'])}"
                  for s in self.data['strategy']
                  for i, form in enumerate(s['forms'], start=1)
                  if form == f['name']]
        entry.line('Default of', ', '.join(stages))
        return entry

    def algorithm_entry(self, a):
        name = f"{a['lib']}:{a['name']}"
        entry = self.entry('algo', name, name,
                           names=[a['name']] if '_' in a['name'] else [])
        entry.line('Syntax', literal(f"LIB {a['lib']}") + ' with '
                   + literal(f"ALGO {a['name']}"))
        entry.line('Forms', ', '.join(role('key', 'FORM.' + f)
                                      for f in a['forms']))
        defaults = [role('key', 'FORM.' + f['name'])
                    for f in self.data['form']
                    if (f['lib'], f['algo']) == (a['lib'], a['name'])]
        entry.line('Default of', ', '.join(defaults))
        entry.line('Keys', ', '.join(role('key', fmr.key_id('SOLVER', k))
                                     for k in a.get('keys', [])))
        for key, values in sorted(a.get('values', {}).items()):
            entry.line('Values of ' + key, rhr.sentence(rhr.capital(
                value_text(values[0], self.data))))
        if a.get('implied_by'):
            entry.line('Implied by', 'The line '
                       f"{literal('FIT ' + a['implied_by'])} of its stage.")
        return entry

    # ---- the page -------------------------------------------------------
    def page(self):
        data = self.data
        page = Page('fitmode_keys', LABEL, TITLE, INTRO)
        page.section('Blocks', [self.block_entry(b) for b in data['block']])

        def keys(block):
            return [self.key_entry(k) for k in data['key']
                    if k['blocks'][0] == block]
        fitmode = keys('FITMODE')
        page.section('FITMODE block', fitmode[:1] + [
            self.strategy_entry(s) for s in data['strategy']] + fitmode[1:])
        page.section('DATA block', keys('DATA'))
        page.section('A stage', keys('STAGE'))
        objective = keys('OBJECTIVE')
        page.section('OBJECTIVE block', objective[:1] + [
            self.form_entry(f) for f in data['form']] + objective[1:])
        page.section('SOLVER block', keys('SOLVER') + [
            self.algorithm_entry(a) for a in data['algorithm']])
        listed = {e.ident for e in page.entries()}
        missing = [k['name'] for k in data['key']
                   if fmr.key_id(k['blocks'][0], k['name']) not in listed]
        if missing:
            raise GenerationError('keys of the registry without an entry on '
                                  'the page: ' + ', '.join(missing))
        return page

    def render(self):
        return self.page().render()


def read_blueprint():
    """CORE's blueprint, whose configuration keys hold the text of a key
    with text = "blueprint"."""
    with open(blueprint_source.locate_blueprint(), 'rb') as fh:
        return tomllib.load(fh)


def render(data=None, blueprint=None, module=None):
    """The text of config/fitmode_keys.rst from the registry of every build
    *data* (fitmode.toml), CORE's blueprint and the module's registry;
    each is read from its checkout when not given."""
    if data is None:
        data = rhr.read_fitmode_registry()
    if blueprint is None:
        blueprint = read_blueprint()
    if module is None:
        module = rhr.read_sources(rhr.locate_solvers())[0]
    return Reference(data, blueprint, module).render()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--out', default=OUT,
                    help='the page to write (default: '
                         'docs/source/config/fitmode_keys.rst)')
    args = ap.parse_args(argv)
    text = render()
    with open(args.out, 'w', encoding='utf-8') as fh:
        fh.write(text)
    print(f'read_fitmode.py: wrote {args.out}')


if __name__ == '__main__':
    try:
        main()
    except source_locator.SourceNotFound as err:
        sys.exit(f'read_fitmode.py: {err}')
    except (GenerationError, rhr.GenerationError) as err:
        sys.exit(f'read_fitmode.py: {err}')
