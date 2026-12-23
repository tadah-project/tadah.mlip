# SPDX-License-Identifier: LGPL-2.1-or-later
"""Sphinx extension: the ``fit`` domain of the keys of the FITMODE block.

conf.py lists ``fit_domain`` in ``extensions``. The reference pages of the
block hold one entry per key, block, algorithm and ``PARAM`` key: those of
every build on ``config/fitmode_keys.rst`` (written by
``config/read_fitmode.py`` from the registry of FITMODE), those that the
optional module reads under ``nfp/reference/`` (written by
``config/read_solvers_registry.py`` from the registry of the module). The
roles below cite them from any page.

Entries (written by the generators, not by hand)::

    .. fit:key:: SOLVER.MAXEVAL
       :names: MAXEVAL
       :text: MAXEVAL
       :also: EXPLORE.MAXEVAL INNER.MAXEVAL

       Body: paragraphs and a field list.

``fit:key``, ``fit:block``, ``fit:algo``, ``fit:param`` and ``fit:topic``
declare an entry whose anchor is its id (the argument); a topic is an
entry headed by words, such as a rule, and its heading and the roles that
cite it show those words as text, not as code. ``:names:`` lists the bare
names an entry answers to (without it, only the id reaches the entry),
``:text:`` is the name shown in its heading and by a role that cites it
by id, ``:annotation:`` a few words after the name, ``:also:`` further
ids of the same entry (a key that stands in several blocks has the id of
each, BLOCK.KEY). ``fit:retired`` declares a name that FITMODE does not
take (``:names:``, ``:hint:``, ``:scope:`` ``key`` or ``param``): its
entry is shown, and a role that names it is a warning with the hint.
``fit:target`` declares an id without an entry (a section heading follows
it). An id declared twice is a warning.

Roles::

    :fit:key:`MAXEVAL`            a key, option, form, loss function,
    :fit:key:`SOLVER.MAXEVAL`     method, environment variable, rule or
    :fit:key:`PC_LAMMPS.--hotvar` section, by bare name or by id
    :fit:block:`SOLVER`           a block
    :fit:algo:`NLOPT:LN_SBPLX`    an algorithm (LIB:ALGO, ALGO alone, or LIB)
    :fit:param:`GRID_POINTS`      a PARAM key (PARAM.<algorithm>.<name>)
    :fit:topic:`RULE.<name>`      a rule or another topic, by id
    :fit:key:`!MAXEVAL`           the same, not linked, still checked
    :fit:key:`text <MAXEVAL>`     another text

A role renders inline literal text (a topic: text): the name as written,
or the entry's ``:text:`` when it is cited by id, linked to the entry. An
id is looked up first, then a bare name; a name of one entry that is also
a retired name cites that entry. Each of these is a build warning at the
page and line of the role (so ``sphinx-build -W`` fails): a name no entry
of the role's kind answers to (naming the kind it is when another role
takes it); a name of several entries (naming their ids, each of which
resolves it); a retired name that no entry has (with its hint). The text
is then shown without a link.

Refusals::

    .. fit:refusal::
       :wrap: strategy

       maxeval 5

quotes how the parser of the optional module refuses a line. The content
is the line (or the lines) of an invalid case of the module's registry
(the ``[[...invalid]]`` tables of ``solvers/blueprint/nfptarget*.toml``: wrap,
text, error), which the module's conformance test runs through the
parser: the parser refuses each with exactly its error. The directive
shows the line as a ``none`` code block and the error as a ``text`` code
block, each line longer than 80 characters broken at blanks, its
continuation lines indented four blanks more (the convention of the
quotes of program output, tests/nfp_docs/nfp_files.py). The registry is
read as config/read_solvers_registry.py reads it (the module's own loader,
from the checkout config/source_locator.py finds). Options:

    :wrap: <name>    the wrapper of the case (root, strategy, none, ...),
                     needed when cases of several wrappers have the line
                     with different errors
    :entry: <id>     the entry the case belongs to (OPTIMIZER.MAXEVAL)
    :file:           show the whole file of the case (the line in its
                     wrapper) instead of the line: an error that names a
                     line number counts the lines of that file

The error is the parser's message for the line, which the program prints
after the file name and line number. Each of these is a build warning at
the directive's line: no invalid case has the content (with the closest
cases), cases with different errors have it, and a registry that cannot
be read.
"""
import difflib
import importlib.util
import os
import sys

from docutils import nodes
from docutils.parsers.rst import directives
from sphinx import addnodes
from sphinx.directives import ObjectDescription
from sphinx.domains import Domain, ObjType
from sphinx.roles import XRefRole
from sphinx.util import logging
from sphinx.util.docutils import SphinxDirective
from sphinx.util.nodes import make_refnode

logger = logging.getLogger(__name__)

#: The name of the domain, the prefix of its directives and roles.
DOMAIN = 'fit'
#: Object types, and the role of each.
KINDS = ('key', 'block', 'algo', 'param', 'topic')
KIND_WORDS = {'key': 'key', 'block': 'block', 'algo': 'algorithm',
              'param': 'PARAM key', 'topic': 'topic'}
ARTICLE = {'key': 'a', 'block': 'a', 'algo': 'an', 'param': 'a',
           'topic': 'a'}
#: The retired names each role checks: the names of keys and blocks that
#: FITMODE does not take (key and block) and the retired PARAM keys.
RETIRED_SCOPE = {'key': 'key', 'block': 'key', 'algo': None,
                 'param': 'param', 'topic': None}
#: The node of a role's text: a topic is words, the others are names.
TEXT_NODE = {k: nodes.inline if k == 'topic' else nodes.literal
             for k in KINDS}


def _names(text):
    return tuple(text.split()) if text else ()


HERE = os.path.dirname(os.path.abspath(__file__))
CONFIG_DIR = os.path.normpath(os.path.join(HERE, '..', 'source', 'config'))
NFP_FILES = os.path.normpath(os.path.join(HERE, '..', '..', 'tests',
                                          'nfp_docs', 'nfp_files.py'))
#: The registry of the optional module, read once per process: (registry,
#: loader, blueprint directory, None) or (None, None, None, why it cannot
#: be read).
_REGISTRY = []


def _load_nfp_files():
    """tests/nfp_docs/nfp_files.py: the wrap of the quotes of program
    output."""
    spec = importlib.util.spec_from_file_location('fit_quote_files',
                                                  NFP_FILES)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


nfp_files = _load_nfp_files()


def target_registry():
    """(registry, loader, blueprint, error) of the registry of the module
    that the build reads, as config/read_solvers_registry.py reads it."""
    if _REGISTRY:
        return _REGISTRY[0]
    if CONFIG_DIR not in sys.path:
        sys.path.insert(0, CONFIG_DIR)
    try:
        import read_solvers_registry
        import source_locator
    except (ImportError, SystemExit) as err:
        _REGISTRY.append((None, None, None, f'config/read_solvers_registry.py '
                          f'cannot be imported: {err}'))
        return _REGISTRY[0]
    try:
        solvers = read_solvers_registry.locate_solvers()
        blueprint = os.path.join(solvers, read_solvers_registry.BLUEPRINT)
        loader = read_solvers_registry.load_loader(blueprint)
    except (source_locator.SourceNotFound,
            read_solvers_registry.GenerationError) as err:
        _REGISTRY.append((None, None, None, str(err)))
        return _REGISTRY[0]
    try:
        _REGISTRY.append((loader.load(blueprint), loader, blueprint, None))
    except loader.RegistryError as err:
        _REGISTRY.append((None, None, None, f'the registry in {blueprint} '
                          f"does not pass the module's loader:\n{err}"))
    return _REGISTRY[0]


def _case_text(text):
    """The text of a case compared as a line of a page: its lines without
    trailing blanks, and without blank lines before and after."""
    return '\n'.join(l.rstrip() for l in text.split('\n')).strip('\n')


def _shown(text):
    return text.replace('\n', ' \\n ')


def _warn(message, node):
    logger.warning(message, location=node, type=DOMAIN, subtype='ref')


class FitEntry(ObjectDescription):
    """One reference entry: a key, block, algorithm, PARAM key or topic."""

    has_content = True
    required_arguments = 1
    final_argument_whitespace = False
    option_spec = dict(ObjectDescription.option_spec,
                       names=directives.unchanged,
                       text=directives.unchanged,
                       annotation=directives.unchanged,
                       also=directives.unchanged)

    def get_signatures(self):
        return [self.arguments[0].strip()]

    def handle_signature(self, sig, signode):
        text = self.options.get('text') or sig
        signode += addnodes.desc_name(text, text)
        annotation = self.options.get('annotation')
        if annotation:
            signode += addnodes.desc_annotation(' ' + annotation,
                                                ' ' + annotation)
        return sig

    def add_target_and_index(self, ident, sig, signode):
        ids = (ident,) + _names(self.options.get('also'))
        domain = self.env.get_domain(DOMAIN)
        for i, anchor in enumerate(ids):
            signode['ids'].append(anchor)
            self.register(domain, anchor, names=() if i else
                          _names(self.options.get('names')), node=signode)
        self.state.document.note_explicit_target(signode)

    def register(self, domain, ident, names, node):
        domain.note_object(ident, self.objtype, names,
                           self.options.get('text') or ident, node)


class FitRetired(FitEntry):
    """A name that FITMODE does not take, with the hint of its role
    warning."""

    option_spec = dict(FitEntry.option_spec, hint=directives.unchanged,
                       scope=lambda v: directives.choice(v, ('key', 'param')))

    def register(self, domain, ident, names, node):
        domain.note_retired(ident, self.options.get('scope', 'key'), names,
                            self.options.get('hint', ''), node)


class FitTarget(SphinxDirective):
    """An id without an entry of its own: ``.. fit:target:: NLOPT`` with
    ``:kind:``, ``:names:`` and ``:text:``; the section that follows is
    what it links to."""

    required_arguments = 1
    option_spec = {'kind': lambda v: directives.choice(v, KINDS),
                   'names': directives.unchanged,
                   'text': directives.unchanged}

    def run(self):
        ident = self.arguments[0].strip()
        node = nodes.target('', '', ids=[ident])
        self.set_source_info(node)
        self.state.document.note_explicit_target(node)
        self.env.get_domain(DOMAIN).note_object(
            ident, self.options.get('kind', 'key'),
            _names(self.options.get('names')),
            self.options.get('text') or ident, node)
        return [node]


class FitRole(XRefRole):
    """A citation of an entry; ``!`` gives the text without a link, still
    checked."""

    innernodeclass = nodes.literal

    def process_link(self, env, refnode, has_explicit_title, title, target):
        # Until the entry is found, an id shows its last part (the name, as
        # in OPTIMIZER.MAXEVAL), so that the checks made while the page is
        # read see the length of the name; resolve_xref then shows the
        # entry's text, or what was written when no entry answers.
        refnode['fit_written'] = title
        if not has_explicit_title and '.' in target:
            title = target.rsplit('.', 1)[1] or title
        return title, target

    def create_non_xref_node(self):
        if not self.has_explicit_title:
            self.title = self.title[1:]
        self.target = self.target[1:] if self.target.startswith('!') \
            else self.target
        if self.has_explicit_title and self.title.startswith('!'):
            self.title = self.title[1:]
        result, messages = self.create_xref_node()
        for node in result:
            if isinstance(node, addnodes.pending_xref):
                node['fit_nolink'] = True
        return result, messages


class FitRefusal(SphinxDirective):
    """A refusal of a line of the module's parser, quoted from an invalid
    case of its registry: the line, then the error."""

    has_content = True
    option_spec = {'wrap': directives.unchanged_required,
                   'entry': directives.unchanged_required,
                   'file': directives.flag}

    def warn(self, message):
        logger.warning(f'{DOMAIN}:refusal: {message}',
                       location=(self.env.docname, self.lineno), type=DOMAIN,
                       subtype='refusal')
        return []

    def run(self):
        text = _case_text('\n'.join(self.content))
        if not text:
            return self.warn('no line: the content is the invalid line')
        reg, loader, blueprint, error = target_registry()
        if error is not None:
            return self.warn(f'the registry of the module cannot be read: '
                             f'{error}')
        for name in reg.files:
            self.env.note_dependency(os.path.join(blueprint, name))
        invalid = [c for c in reg.cases() if c.kind == 'invalid']
        found = [c for c in invalid if _case_text(c.text) == text]
        named = ''
        for option, field in (('wrap', 'wrap'), ('entry', 'owner')):
            if option in self.options:
                found = [c for c in found
                         if getattr(c, field) == self.options[option]]
                named += f' with :{option}: {self.options[option]}'
        if not found:
            texts = sorted({_case_text(c.text) for c in invalid})
            close = difflib.get_close_matches(text, texts, n=3, cutoff=0.6)
            cases = [c for t in close for c in invalid
                     if _case_text(c.text) == t][:5]
            shown = ', '.join(f'"{_shown(_case_text(c.text))}" (:wrap: '
                              f'{c.wrap}, {c.owner})' for c in cases)
            return self.warn(f'no invalid line of the registry of the module '
                             f'is "{_shown(text)}"{named} (closest: '
                             f'{shown or "none"})')
        if len({c.error for c in found}) > 1:
            shown = ', '.join(f':wrap: {c.wrap} ({c.owner})' for c in found)
            return self.warn(f'"{_shown(text)}" is an invalid line of '
                             f'{len(found)} entries with different messages: '
                             f'{shown}; name one with :wrap: or :entry:')
        case = found[0]
        line = (loader.compose(reg, case.wrap, case.text, case.context)
                .file.rstrip('\n') if 'file' in self.options
                else _case_text(case.text))
        message = '\n'.join(nfp_files.wrap_output(case.error))
        blocks = []
        for content, language in ((line, 'none'), (message, 'text')):
            block = nodes.literal_block(content, content)
            block['language'] = language
            block['nfp_refusal'] = True
            self.set_source_info(block)
            blocks.append(block)
        return blocks


class FitDomain(Domain):
    """The entries of the reference of the FITMODE block and the roles
    citing them."""

    name = DOMAIN
    label = 'FITMODE block'
    object_types = {k: ObjType(KIND_WORDS[k], k) for k in KINDS}
    directives = dict({k: FitEntry for k in KINDS}, retired=FitRetired,
                      target=FitTarget, refusal=FitRefusal)
    roles = {k: FitRole(innernodeclass=TEXT_NODE[k]) for k in KINDS}
    initial_data = {'objects': {}, 'retired': {}}
    data_version = 1

    # objects: id -> (docname, kind, names, text)
    # retired: id -> (docname, scope, names, hint, text)

    def note_object(self, ident, kind, names, text, node):
        self._check_unique(ident, node)
        self.data['objects'][ident] = (self.env.docname, kind, tuple(names),
                                       text)

    def note_retired(self, ident, scope, names, hint, node):
        self._check_unique(ident, node)
        self.data['retired'][ident] = (self.env.docname, scope, tuple(names),
                                       hint, ident)

    def _check_unique(self, ident, node):
        for table in ('objects', 'retired'):
            if ident in self.data[table]:
                other = self.data[table][ident][0]
                logger.warning(f'{DOMAIN}: entry {ident} is declared twice '
                               f'(also in {other})', location=node,
                               type=DOMAIN, subtype='duplicate')

    def clear_doc(self, docname):
        for table in ('objects', 'retired'):
            for ident, record in list(self.data[table].items()):
                if record[0] == docname:
                    del self.data[table][ident]

    def merge_domaindata(self, docnames, otherdata):
        for table in ('objects', 'retired'):
            for ident, record in otherdata[table].items():
                if record[0] in docnames:
                    self.data[table][ident] = record

    def get_objects(self):
        for ident, (docname, kind, _names_, text) in sorted(
                self.data['objects'].items()):
            yield ident, text, kind, docname, ident, 1

    # ---------------------------------------------------------- lookup ----
    def lookup(self, role, target):
        """(status, detail) for *target* cited by *role*: ('found', id),
        ('ambiguous', ids), ('retired', [(id, hint)]) or ('unknown',
        hint): an id of an entry of the role's kind, else a bare name."""
        objects, retired = self.data['objects'], self.data['retired']
        scope = RETIRED_SCOPE[role]
        if target in objects and objects[target][1] == role:
            return 'found', target
        if target in retired and retired[target][1] == scope:
            return 'retired', [(target, retired[target][3])]
        found = sorted(i for i, r in objects.items()
                       if r[1] == role and target in r[2])
        gone = sorted(i for i, r in retired.items()
                      if r[1] == scope and target in r[2])
        # An entry of the name wins over a retired name: the name is in the
        # vocabulary of FITMODE.
        if len(found) == 1:
            return 'found', found[0]
        if len(found) > 1:
            return 'ambiguous', found
        if gone:
            return 'retired', [(i, retired[i][3]) for i in gone]
        others = sorted({r[1] for i, r in objects.items()
                         if r[1] != role and (target in r[2] or i == target)})
        known = {n for i, r in objects.items() if r[1] == role
                 for n in r[2] + (i,)}
        close = difflib.get_close_matches(target, sorted(known), n=3)
        hint = ''
        if others:
            hint += ' (it is ' + ' and '.join(
                f'{ARTICLE[k]} {KIND_WORDS[k]}: :{DOMAIN}:{k}:'
                for k in others) + ')'
        if close:
            hint += ' (close: ' + ', '.join(close) + ')'
        return 'unknown', hint

    def resolve_xref(self, env, fromdocname, builder, typ, target, node,
                     contnode):
        role = f'{DOMAIN}:{typ}:'
        status, detail = self.lookup(typ, target)
        if status == 'found':
            docname, _kind, _names_, text = self.data['objects'][detail]
            if not node.get('refexplicit') and target == detail:
                contnode = TEXT_NODE[typ](text, text,
                                          classes=contnode['classes'])
            if node.get('fit_nolink'):
                contnode['classes'] = [c for c in contnode['classes']
                                       if c != 'xref']
                return contnode
            return make_refnode(builder, fromdocname, docname, detail,
                                contnode, detail)
        if status == 'ambiguous':
            _warn(f"{role} '{target}' names {len(detail)} entries: "
                  f"{', '.join(detail)}; write the id of one", node)
        elif status == 'retired':
            for ident, hint in detail:
                _warn(f"{role} '{target}' is retired from FITMODE "
                      f"({ident}): {hint}", node)
        else:
            _warn(f"{role} '{target}' is not {ARTICLE[typ]} "
                  f"{KIND_WORDS[typ]} of the FITMODE reference{detail}",
                  node)
        written = node.get('fit_written', target)
        return TEXT_NODE[typ](written, written, classes=[
            c for c in contnode['classes'] if c != 'xref'])

    def resolve_any_xref(self, env, fromdocname, builder, target, node,
                         contnode):
        results = []
        for kind in KINDS:
            status, ident = self.lookup(kind, target)
            if status == 'found':
                docname = self.data['objects'][ident][0]
                results.append((f'{DOMAIN}:{kind}', make_refnode(
                    builder, fromdocname, docname, ident, contnode, ident)))
        return results


def setup(app):
    app.add_domain(FitDomain)
    return {'version': '1', 'env_version': 1, 'parallel_read_safe': True,
            'parallel_write_safe': True}
