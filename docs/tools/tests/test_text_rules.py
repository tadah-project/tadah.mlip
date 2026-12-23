# SPDX-License-Identifier: LGPL-2.1-or-later
"""Wording rules of the documentation that a pattern decides.

The prose of every page under docs/source (not the code, the literal blocks
and the program output) and the help text of the CORE and HPO blueprints
(the `description`, `long_description`, `input`, `output`, `behaviour` and
`doc` fields, which the generated pages and the command-line help show)
never address the reader, never use the filler, process and invented words
the documentation rules ban, and never tell history. No hand-written page carries a version note
(`versionchanged`, `versionadded`, `versionremoved`, `deprecated`): a page
states what the program does, and the changelog holds the difference
between versions. For the same reason no page names a release of Tadah!:
a sentence about files of another release names the property of the file
that the program tests, such as a key line it has.

What the release rule finds in the prose (release_names): a number of three
parts (`1.5.0`, `v2.0.0`, `1.3.0-beta.1`, `1.5.x`), a release series (`1.x`),
and the name of the program or of one of its modules followed by a number of
two parts or more, with or without the word version or release (`Tadah! 2.0`,
`Tadah!MLIP 1.6`, `tadah version 1.5`). What it does not find, and a review
has to: a release named without a number (`an older build`), and a number of
two parts without the name before it (`since 1.6`, `before 2.0`), which no
pattern tells from a quantity. What it reports although it is no release of
Tadah!: a number of three parts of a program that OTHER_PROGRAMS does not
list (`NLopt 2.7.1`), a section number of three parts (`2.1.3`) and a date
written `30.09.26`; such a number is written as a literal, or its program is
added to the list. A number in a command, a literal, a code block or program
output is no prose and is not read.

The prose is read by paragraph, as docutils reads it: an inline literal, a
role or a link may wrap over a line end. The text a role or a link shows
(`text <target>`) is prose; its target is not. The body of a footnote is
prose. The introduction of the configuration-keys page, which
config/read_toml.py holds, is read as a page is. The other text of the
generated pages comes from the blueprints: the cases of the help text
apply the wording rules to its help fields and the release rule to every
text of a blueprint (blueprint_texts): the help, the reasons and
conversions of retired and deprecated keys and the messages of the target
file, which the program prints and the generated pages show. Only the
fields that hold a version by design (VERSION_FIELDS: the version of
Tadah! and of the optimisation library it was exported with) are not read.

One set of names holds for the parts: Tadah! for the whole, `tadah` for the
program, `pair_style tadah` for the pair style and ML-TADAH, with a plain
hyphen, for the LAMMPS package. The retired names (RETIRED_NAMES:
Tadah!MLIP, Tadah!LAMMPS, "plugin" and ML-TADAH written with a non-breaking
hyphen, which a search for the package's name misses) appear in no page
(its whole text, code included), no README, no file at the root that users
read (CHANGELOG.md, CONTRIBUTING.md, CITATION.cff), no Python file that
writes a page, no help text of the blueprints and no string literal of the
C++ sources, which hold the messages of the program. Tests and third-party
sources are not read. The dotted names of the modules (Tadah.MLIP,
Tadah.LAMMPS) are no retired names. A page that is rewritten on its own
may hold the retired names until then (STILL_TO_REWRITE); a case fails
once such a page holds none, so that its entry goes with that rewrite.

One command trains every potential, `tadah train`, and nested fitting is
its strategy NFP, so the names of the command and of the files it replaced
are retired too (RETIRED_TERMS, in any letter case): `tadah hpo`, the
target file and its option `--hpotarget`, the validation configuration and
its option `--validation`, and HPO, which names no feature of Tadah!. No
hand-written page holds one (its whole text, code included, the hand-written
introduction of the configuration-keys page too), but the glossary entry of
HPO (TERM_ENTRIES), which gives the word's meaning in the literature. The
changelog names them in the entry that retired them; the text of the
generated pages comes from the blueprints and registries. A page that is
rewritten on its own may hold them until then (TERMS_STILL_TO_REWRITE),
with the same rule as STILL_TO_REWRITE.

The READMEs and the files at the root that users read name neither the
retired command `tadah hpo` nor its option `--hpotarget` (RETIRED_COMMAND,
in any letter case, also over a line end), but in a paragraph that speaks
of an earlier release (EARLIER_RELEASE); the CHANGELOG, whose entry retired
them, is not read. The other retired terms are not refused there: the
registry of the optional module names the target file, the form in which
its tests write the lines of a stage. No README calls nested fitting
hyperparameter optimisation (LITERATURE_NAME), with the same exception;
CITATION.cff keeps the words among its keywords, as the literature names
the method.

The prose of the pages names a value that a stage fits a fitted value,
gives it bounds, and calls the method of a stage its solver: search
parameter, search space, optimiser and top-level key are retired as terms
(RETIRED_PROSE_TERMS, in any letter case). They are read in the prose
alone, as the wording rules are, since program output and the names of
labels and files may still hold them.

The blueprint cases read the CORE and HPO checkouts the documentation build
uses (source_locator.py) and are skipped, saying why, without one; a
$TADAH_CORE_SOURCE_DIR or $TADAH_SOLVERS_SOURCE_DIR that names no checkout is a
failure.

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
import importlib.util
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.normpath(os.path.join(HERE, '..', '..', 'source'))
CONFIG = os.path.join(SOURCE, 'config')
HAVE_TOMLLIB = importlib.util.find_spec('tomllib') is not None
HAVE_PYTOMLPP = importlib.util.find_spec('pytomlpp') is not None
# The help fields of the blueprints: those of a command ([TASKS.*]; input,
# output and behaviour are a command's only) and `doc`, HPO's.
HELP_FIELDS = ('description', 'long_description', 'input', 'output',
               'behaviour', 'doc')
# The blueprint fields that hold a version by design, which the release
# rule does not read: the version of Tadah! ([TADAH] version) and of NLopt
# (optimizers_gen.toml, [meta] nlopt_version).
VERSION_FIELDS = ('version', 'nlopt_version')
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))

# The retired names of the parts, in any letter case; ‑ is the
# non-breaking hyphen.
RETIRED_NAMES = re.compile(
    r'Tadah!MLIP|Tadah!LAMMPS|\bplug-?ins?\b|ML‑TADAH', re.I)
# The pages, relative to docs/source, that are rewritten on their own and
# hold retired names until then.
STILL_TO_REWRITE = ()
# The retired names of the command of nested fitting and of its files, in
# any letter case. Words that only hold one (training_hpo, run_nfp) are none.
RETIRED_TERMS = re.compile(
    r'\btadah\s+hpo\b|\btarget\s+files?\b|\bhpo(?:target)?\b|'
    r'\bvalidation\s+configurations?\b|--validation\b', re.I)
# The terms that the prose of a page no longer uses, in any letter case,
# also over a line end.
RETIRED_PROSE_TERMS = re.compile(
    r'\bsearch\s+parameters?\b|\bsearch\s+spaces?\b|\boptimi[sz]ers?\b|'
    r'\btop-level\s+keys?\b', re.I)
# The glossary entries, by page and term, whose term line and body may hold
# a retired term.
TERM_ENTRIES = {'glossary.rst': ('HPO',)}
# The pages, relative to docs/source, that are rewritten on their own and
# hold retired terms until then.
TERMS_STILL_TO_REWRITE = ()
# The retired command of nested fitting and its option (its key, too), in
# any letter case, also over a line end; and the words of a paragraph that
# speaks of an earlier release, which may name them.
RETIRED_COMMAND = re.compile(
    r'\btadah\s+hpo\b|--hpotarget\b|\bhpotarget\b', re.I)
EARLIER_RELEASE = re.compile(r'\bearlier\s+releases?\b', re.I)
# The name that the literature gives nested fitting, in any letter case,
# also hyphenated or over a line end.
LITERATURE_NAME = re.compile(
    r'\bhyper-?\s*parameter[\s-]+optimi[sz]ation\b', re.I)
# A paragraph of a Markdown or plain text file: lines between blank lines.
PARAGRAPH = re.compile(r'(?:^[ \t]*\S.*(?:\n|$))+', re.M)
# Directories that hold no text a user reads from the repository: tests,
# third-party sources and what a build or a documentation build writes.
NOT_USER_TEXT = ('external', 'tests', '_deps', '_build')
ROOT_FILES = ('CHANGELOG.md', 'CONTRIBUTING.md', 'CITATION.cff')
CPP_SUFFIXES = ('.cpp', '.h', '.hpp', '.cc', '.cxx')

READER = re.compile(r"\b(you|your|yours|yourself|we|our|us|let's)\b", re.I)
FILLER = re.compile(
    r"\b(simply|easily|in order to|note that|utilis\w+|utiliz\w+|"
    r"leverag\w+|facilitat\w+|comprehensive|crucial|pivotal|vital|"
    r"streamlin\w+|empower\w*|unlock\w*|harness\w*|journey|realm|myriad|"
    r"plethora|boasts|elevate|foster\w*|holistic|intricate|nuanced|"
    r"meticulous|dive into|in summary|in conclusion)\b", re.I)
PROCESS = re.compile(
    r"\b(TODO|FIXME|TBD|WIP|next pass|follow-up|deferred|as requested|"
    r"we decided|for now)\b", re.I)
JARGON = re.compile(
    r"\b(outer-search file|root directives?|subblocks?|run policy|"
    r"layout template|composite driver|result contract|stanza|posture|"
    r"knobs?)\b", re.I)
HISTORY = re.compile(
    r"\b(no longer|previously|used to|legacy|former|earlier versions)\b",
    re.I)
RULES = (('addresses the reader', READER), ('filler wording', FILLER),
         ('process wording', PROCESS), ('invented jargon', JARGON),
         ('tells history', HISTORY))
# A version note, also as the first thing of a list item or a table cell.
# docutils reads directive names in any case.
VERSION_NOTE = re.compile(
    r'^\s*(?:(?:[-*+]|#\.|\d+\.)\s+)*\.\.\s+'
    r'(?:version(?:changed|added|removed)|deprecated)::', re.I)

# A release number: three parts of at most three digits (a date such as
# 11.11.2026 is none), the last a number or `x`, with a pre-release tail
# (`1.3.0-beta.1`), or a release series (`1.x`).
RELEASE_NUMBER = re.compile(
    r'(?<![\w.])v?\d{1,3}\.\d{1,3}\.(?:\d{1,3}|x)'
    r'(?:-[A-Za-z]+(?:\.\d+)?)?(?![\w])'
    r'|(?<![\w.])\d{1,3}\.x\b')
# The name of the program, or of a module (Tadah!MLIP, Tadah.LAMMPS), with
# a number of two parts or more.
NAMED_RELEASE = re.compile(
    r'\btadah!?[A-Za-z.]*\s+(?:(?:version|release)\s+)?v?\d+\.\d+', re.I)
# Programs whose release a page may name: the number directly after the
# name, or after its spelled-out name in brackets, also over a line end.
# The DFT codes and LAMMPS, whose files Tadah! reads or which it runs, and
# the two tools every build needs.
OTHER_PROGRAMS = ('VASP', 'CASTEP', 'LAMMPS', 'CMake', 'Python')
OTHER_PROGRAM_BEFORE = re.compile(
    r'\b(?:' + '|'.join(OTHER_PROGRAMS) + r')(?:\s+\([^()]*\))?\s+$')

# Directives whose body is not prose of the page.
OPAQUE = re.compile(
    r'^\s*\.\.\s+(code-block|sourcecode|literalinclude|parsed-literal|'
    r'math|raw|include|toctree|'
    r'only|autodoxygen\w*|doxygen\w*|csv-table)::')
# A comment, label, target or substitution: ".." not followed by a
# directive name and "::", nor by the label of a footnote or citation,
# whose body is prose. The other directives (note, list-table, glossary,
# figure) hold prose, which is checked.
COMMENT = re.compile(
    r'^\s*\.\.(?!\s+\w[\w:+-]*::)(?!\s+\[[^\]]+\](\s|$))(\s|$)')
DIRECTIVE = re.compile(r'^\s*\.\.\s+\w[\w:+-]*::')
# Inline markup, which may wrap over a line end: a literal, a role, a link
# or interpreted text.
INLINE = re.compile(r"``.*?``|:\w+(?::\w+)*:`[^`]*`|`[^`]*`_{0,2}", re.S)
# A role (but math) or a link that shows a text of its own: `text <target>`.
TITLED = re.compile(
    r'(?::(?!math:)\w+(?::\w+)*:)?`(?P<title>[^`<]*[^`<\s])\s*<[^`<>]*>`'
    r'_{0,2}', re.S)


def indent(line):
    return len(line) - len(line.lstrip())


def without_inline(match):
    """What replaces inline markup: a space, the text a role or a link
    shows, and as many line ends as the markup had."""
    markup = match.group(0)
    titled = TITLED.fullmatch(markup)
    shown = titled.group('title') if titled else ''
    return (' ' + shown + ' ' +
            '\n' * (markup.count('\n') - shown.count('\n')))


def source_lines(text):
    """Yields (line number, line) of the lines of an rst source that hold
    prose: without literal blocks, directive bodies that are no prose and
    comments. Inline markup is still in them."""
    skip_above = None
    previous = ''
    for number, line in enumerate(text.splitlines(), 1):
        if skip_above is not None:
            if not line.strip() or indent(line) > skip_above:
                continue
            skip_above = None
        if OPAQUE.match(line) or COMMENT.match(line):
            skip_above = indent(line)
            continue
        if (previous.rstrip().endswith('::') and not line.strip()
                and not DIRECTIVE.match(previous)):
            skip_above = indent(previous)
            previous = line
            continue
        previous = line
        yield number, line


def prose_paragraphs(text):
    """Yields (number of the first line, text) of the paragraphs of the
    prose of an rst source: the lines of source_lines() that follow one
    another without a blank line, joined, with the inline markup replaced
    over the whole paragraph (without_inline), so that markup which wraps
    over a line end is read as docutils reads it. The line ends are kept:
    line n of the text is line first + n of the source."""
    first, lines = None, []
    for number, line in source_lines(text):
        if lines and (not line.strip() or number != first + len(lines)):
            yield first, INLINE.sub(without_inline, '\n'.join(lines))
            lines = []
        if line.strip():
            if not lines:
                first = number
            lines.append(line)
    if lines:
        yield first, INLINE.sub(without_inline, '\n'.join(lines))


def prose_lines(text):
    """Yields (line number, line) of the prose of an rst source: without
    literal blocks, directive bodies that are no prose, comments and
    inline literals."""
    for first, paragraph in prose_paragraphs(text):
        for offset, line in enumerate(paragraph.split('\n')):
            yield first + offset, line


# What the build generates (git ignores it) or what is no page.
# The generated pages of nfp/reference stand beside its hand-written
# index.rst.
GENERATED = ('config',)
GENERATED_BESIDE = {os.path.join('nfp', 'reference'): 'index.rst'}
NOT_PAGES = ('API', '_extra', '_static', 'images', 'mlips')


def source_pages(not_pages=NOT_PAGES):
    for dirpath, dirs, files in os.walk(SOURCE):
        relative = os.path.relpath(dirpath, SOURCE)
        dirs[:] = sorted(d for d in dirs if d not in not_pages and
                         os.path.normpath(os.path.join(relative, d))
                         not in GENERATED)
        for name in sorted(files):
            generated = (name in ('cli_auto_gen.rst',
                                  'cli_map_auto_gen.rst') or
                         (relative in GENERATED_BESIDE and
                          name != GENERATED_BESIDE[relative]))
            if name.endswith('.rst') and not generated:
                yield os.path.join(dirpath, name)


def version_notes(text, label):
    """The version notes of an rst source, as violations. A note quoted in
    a literal block or an inline literal is none."""
    return [f'{label}:{number}: version note: {line.strip()}'
            for number, line in prose_lines(text)
            if VERSION_NOTE.match(line)]


def release_names(text, label):
    """The places where the prose of an rst source names a release of
    Tadah!, as violations."""
    found = []
    for first, paragraph in prose_paragraphs(text):
        spans = []
        for match in RELEASE_NUMBER.finditer(paragraph):
            if not OTHER_PROGRAM_BEFORE.search(paragraph[:match.start()]):
                spans.append(match.span())
        for match in NAMED_RELEASE.finditer(paragraph):
            if not any(start < match.end() and match.start() < end
                       for start, end in spans):
                spans.append(match.span())
        lines = paragraph.split('\n')
        for start, end in sorted(spans):
            # The line of the number, the last word of the match.
            offset = paragraph.count('\n', 0, end - 1)
            name = ' '.join(paragraph[start:end].split())
            found.append(f'{label}:{first + offset}: names a release: '
                         f'"{name}" in: {lines[offset].strip()}')
    return found


def violations(lines, label):
    found = []
    for number, line in lines:
        for rule, pattern in RULES:
            for match in pattern.finditer(line):
                found.append(f'{label}:{number}: {rule}: '
                             f'"{match.group(0)}" in: {line.strip()}')
    return found


def checkout(repo):
    """The CORE or HPO checkout, or None and why."""
    sys.path.insert(0, CONFIG)
    try:
        import source_locator
    finally:
        sys.path.remove(CONFIG)
    variable = source_locator.REPOS[repo][0]
    try:
        return source_locator.locate(repo), None
    except source_locator.SourceNotFound as err:
        if variable in os.environ:
            raise AssertionError(f'{variable} names no {repo} checkout: '
                                 f'{err}')
        return None, f'no {repo} checkout: {err}'


def help_texts(path):
    import tomllib
    with open(path, 'rb') as fh:
        data = tomllib.load(fh)
    found = []

    def walk(node, where):
        if isinstance(node, dict):
            for key, value in node.items():
                if key in HELP_FIELDS and isinstance(value, str):
                    found.append((f'{where}.{key}', value))
                else:
                    walk(value, f'{where}.{key}')
        elif isinstance(node, list):
            for value in node:
                walk(value, where)

    walk(data, '')
    return found


def blueprint_texts(path):
    """(place, text) of every text of a blueprint but the fields of
    VERSION_FIELDS: the help, and the reasons and messages that the program
    prints and the generated pages show."""
    import tomllib
    with open(path, 'rb') as fh:
        data = tomllib.load(fh)
    found = []

    def walk(node, where):
        if isinstance(node, dict):
            for key, value in node.items():
                if not (key in VERSION_FIELDS and isinstance(value, str)):
                    walk(value, f'{where}.{key}')
        elif isinstance(node, list):
            for value in node:
                walk(value, where)
        elif isinstance(node, str):
            found.append((where, node))

    walk(data, '')
    return found


RAW_PREFIX = re.compile(r'(?<![\w])(?:u8|[LuU])?R$')
RAW_DELIMITER = re.compile(r'"([^()\\\s]{0,16})\(')


def cpp_strings(text):
    """Yields (line number, text) of the string literals of a C++ source:
    not its comments and not its character literals. A raw string
    (R"x(...)x") is one literal, also over line ends; a quote after a digit
    is a digit separator (1'000)."""
    starts = [0] + [m.end() for m in re.finditer('\n', text)]

    def line(position):
        low, high = 0, len(starts)
        while high - low > 1:
            middle = (low + high) // 2
            if starts[middle] <= position:
                low = middle
            else:
                high = middle
        return low + 1

    i, n = 0, len(text)
    while i < n:
        if text.startswith('//', i):
            end = text.find('\n', i)
            i = n if end < 0 else end
        elif text.startswith('/*', i):
            end = text.find('*/', i + 2)
            i = n if end < 0 else end + 2
        elif text[i] == "'" and i > 0 and text[i - 1].isdigit():
            i += 1
        elif text[i] in '\'"':
            quote = text[i]
            raw = (quote == '"' and RAW_PREFIX.search(text, max(0, i - 3), i) and
                   RAW_DELIMITER.match(text, i))
            if raw:
                close = ')' + raw.group(1) + '"'
                end = text.find(close, raw.end())
                end = n if end < 0 else end
                yield line(i), text[raw.end():end]
                i = end + len(close)
                continue
            j = i + 1
            while j < n and text[j] != quote and text[j] != '\n':
                j += 2 if text[j] == '\\' else 1
            if quote == '"':
                yield line(i), text[i + 1:j]
            i = j + 1
        else:
            i += 1


def user_files():
    """The files of the repository, outside docs/source, whose text a user
    reads: READMEs, the files at the root that ROOT_FILES names, the
    Python files that write pages (outside tests) and the C++ sources (the
    messages of the program). Yields their paths relative to REPO."""
    for dirpath, dirs, files in os.walk(REPO):
        dirs[:] = sorted(
            d for d in dirs
            if d not in NOT_USER_TEXT and not d.startswith('.') and
            not os.path.exists(os.path.join(dirpath, d, 'CMakeCache.txt')))
        relative = os.path.relpath(dirpath, REPO)
        for name in sorted(files):
            path = os.path.normpath(os.path.join(relative, name))
            if (name.startswith('README') or path in ROOT_FILES or
                    name.endswith('.py') or name.endswith(CPP_SUFFIXES)):
                yield path


def retired_names(lines, label):
    """The retired names in (line number, text) pairs, as violations."""
    return [f'{label}:{number}: retired name "{match.group(0)}" in: '
            f'{" ".join(text.split())[:160]}'
            for number, text in lines
            for match in RETIRED_NAMES.finditer(text)]


def retired_names_in_file(path):
    """The retired names in a file of the repository (relative to REPO):
    in the string literals of a C++ source, in every line of the others."""
    with open(os.path.join(REPO, path), encoding='utf-8') as fh:
        text = fh.read()
    if path.endswith(CPP_SUFFIXES):
        lines = cpp_strings(text)
    else:
        lines = enumerate(text.splitlines(), 1)
    return retired_names(lines, path)


class RetiredNamesTest(unittest.TestCase):
    def test_no_page_uses_a_retired_name(self):
        # The pages of the API reference are hand-written too.
        not_pages = tuple(d for d in NOT_PAGES if d != 'API')
        found = []
        for path in source_pages(not_pages):
            label = os.path.relpath(path, SOURCE)
            if label in STILL_TO_REWRITE:
                continue
            with open(path, encoding='utf-8') as fh:
                found += retired_names(enumerate(fh.read().splitlines(), 1),
                                       label)
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_a_page_still_to_rewrite_holds_a_retired_name(self):
        # Once the page holds none, its entry in STILL_TO_REWRITE goes.
        for label in STILL_TO_REWRITE:
            with open(os.path.join(SOURCE, label), encoding='utf-8') as fh:
                self.assertRegex(fh.read(), RETIRED_NAMES,
                                 f'{label} holds no retired name: its '
                                 f'entry in STILL_TO_REWRITE goes')

    def test_no_readme_message_or_page_writer_uses_a_retired_name(self):
        paths = list(user_files())
        for expected in ('README.md', 'CITATION.cff',
                         os.path.join('docs', 'source', 'config',
                                      'read_toml.py'),
                         os.path.join('lammps', 'ML-TADAH',
                                      'pair_tadah.cpp')):
            self.assertIn(expected, paths)
        found = []
        for path in paths:
            found += retired_names_in_file(path)
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    @unittest.skipUnless(HAVE_TOMLLIB, 'tomllib needs Python 3.11')
    def test_no_help_text_uses_a_retired_name(self):
        found = []
        for repo in ('CORE', 'HPO'):
            root, why = checkout(repo)
            if root is None:
                self.skipTest(why)
            directory = os.path.join(root, 'blueprint')
            for name in sorted(os.listdir(directory)):
                if name.endswith('.toml'):
                    for where, text in help_texts(
                            os.path.join(directory, name)):
                        found += retired_names(
                            [(1, text)], f'{repo}/blueprint/{name}{where}')
        self.assertEqual(found, [], '\n' + '\n'.join(found))


def without_entries(text, terms):
    """The text of a glossary page without the term line and the body of
    each entry whose term is one of *terms*, each such line left blank so
    that the line numbers stay."""
    lines = text.splitlines()
    skip_above = None
    for number, line in enumerate(lines):
        if skip_above is not None:
            if not line.strip() or indent(line) > skip_above:
                lines[number] = ''
                continue
            skip_above = None
        if line.strip() in terms:
            skip_above = indent(line)
            lines[number] = ''
    return '\n'.join(lines)


def retired_terms(text, label, entries=()):
    """The retired terms of a text, outside the glossary entries of
    *entries*, as violations. A term may wrap over a line end."""
    text = without_entries(text, entries)
    return [f'{label}:{text.count(chr(10), 0, match.start()) + 1}: retired '
            f'term "{" ".join(match.group(0).split())}"'
            for match in RETIRED_TERMS.finditer(text)]


class RetiredTermsTest(unittest.TestCase):
    def test_no_page_uses_a_retired_term(self):
        # The pages of the API reference are hand-written too.
        not_pages = tuple(d for d in NOT_PAGES if d != 'API')
        found = []
        for path in source_pages(not_pages):
            label = os.path.relpath(path, SOURCE)
            if label in TERMS_STILL_TO_REWRITE:
                continue
            with open(path, encoding='utf-8') as fh:
                found += retired_terms(fh.read(), label,
                                       TERM_ENTRIES.get(label, ()))
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_a_page_still_to_rewrite_holds_a_retired_term(self):
        # Once the page holds none, its entry in TERMS_STILL_TO_REWRITE goes.
        for label in TERMS_STILL_TO_REWRITE:
            with open(os.path.join(SOURCE, label), encoding='utf-8') as fh:
                self.assertNotEqual(
                    retired_terms(fh.read(), label,
                                  TERM_ENTRIES.get(label, ())), [],
                    f'{label} holds no retired term: its entry in '
                    f'TERMS_STILL_TO_REWRITE goes')

    def test_the_glossary_entry_of_a_retired_term_is_a_page_entry(self):
        # Each entry that TERM_ENTRIES names stands on its page.
        for label, terms in TERM_ENTRIES.items():
            with open(os.path.join(SOURCE, label), encoding='utf-8') as fh:
                lines = [line.strip() for line in fh.read().splitlines()]
            for term in terms:
                self.assertIn(term, lines, f'{label} has no entry {term}')

    @unittest.skipUnless(HAVE_PYTOMLPP, 'pytomlpp is not installed')
    def test_the_introduction_of_the_keys_page_uses_no_retired_term(self):
        sys.path.insert(0, CONFIG)
        try:
            import read_toml
        finally:
            sys.path.remove(CONFIG)
        found = retired_terms(read_toml.header,
                              os.path.join('config', 'read_toml.py (header)'))
        self.assertEqual(found, [], '\n' + '\n'.join(found))


def command_files():
    """The READMEs and the files at the root that users read, but the
    CHANGELOG, relative to REPO."""
    return [path for path in user_files()
            if (os.path.basename(path).startswith('README') or
                path in ROOT_FILES) and path != 'CHANGELOG.md']


def retired_command(text, label, pattern=RETIRED_COMMAND,
                    what='retired command'):
    """The retired command and its option (or what *pattern* finds) in a
    text, outside a paragraph that speaks of an earlier release, as
    violations."""
    found = []
    for paragraph in PARAGRAPH.finditer(text):
        if EARLIER_RELEASE.search(paragraph.group(0)):
            continue
        for match in pattern.finditer(paragraph.group(0)):
            line = text.count('\n', 0, paragraph.start() + match.start()) + 1
            found.append(f'{label}:{line}: {what} '
                         f'"{" ".join(match.group(0).split())}"')
    return found


class RetiredCommandTest(unittest.TestCase):
    def test_no_readme_or_root_file_names_the_retired_command(self):
        paths = command_files()
        for expected in ('CONTRIBUTING.md', os.path.join('solvers',
                                                         'README.md'),
                         os.path.join('solvers', 'blueprint', 'README.md')):
            self.assertIn(expected, paths)
        self.assertNotIn('CHANGELOG.md', paths)
        found = []
        for path in paths:
            with open(os.path.join(REPO, path), encoding='utf-8') as fh:
                found += retired_command(fh.read(), path)
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_the_command_is_found_outside_an_earlier_release(self):
        text = ('The command `tadah\n  HPO` and --hpotarget.\n\n'
                'A file of an earlier release named `tadah hpo`.\n'
                'Its HPOTARGET line too.\n\n'
                '`tadah train`, hpo_run.log, the target file, HPO.\n\n'
                'Earlier\nreleases ran `tadah hpo`.\n  \n'
                'Then tadah hpo and HPOTARGET.')
        found = retired_command(text, 'x.md')
        self.assertEqual([f.split('"')[1] for f in found],
                         ['tadah HPO', '--hpotarget', 'tadah hpo',
                          'HPOTARGET'])
        self.assertEqual([f.split(':')[1] for f in found],
                         ['1', '2', '12', '12'])

    def test_no_readme_calls_nested_fitting_by_the_literature_name(self):
        paths = [path for path in command_files()
                 if os.path.basename(path).startswith('README')]
        self.assertIn('README.md', paths)
        found = []
        for path in paths:
            with open(os.path.join(REPO, path), encoding='utf-8') as fh:
                found += retired_command(fh.read(), path, LITERATURE_NAME,
                                         'literature name')
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_the_literature_name_is_found_outside_an_earlier_release(self):
        text = ('A hyperparameter\n  optimisation engine, a\n'
                'Hyper-parameter Optimization and a\n'
                'hyperparameter-optimisation driver.\n\n'
                'The hyperparameters of a model, their optimisation.\n\n'
                'An earlier release had a hyperparameter optimisation.\n')
        found = retired_command(text, 'x.md', LITERATURE_NAME,
                                'literature name')
        self.assertEqual([f.split('"')[1] for f in found],
                         ['hyperparameter optimisation',
                          'Hyper-parameter Optimization',
                          'hyperparameter-optimisation'])
        self.assertEqual([f.split(':')[1] for f in found], ['1', '3', '4'])


def retired_prose_terms(text, label):
    """The retired terms of the prose of an rst source, as violations."""
    found = []
    for first, paragraph in prose_paragraphs(text):
        for match in RETIRED_PROSE_TERMS.finditer(paragraph):
            line = first + paragraph.count('\n', 0, match.start())
            found.append(f'{label}:{line}: retired term in prose '
                         f'"{" ".join(match.group(0).split())}"')
    return found


class RetiredProseTermsTest(unittest.TestCase):
    def test_no_page_uses_a_retired_term_in_prose(self):
        found = []
        for path in source_pages():
            with open(path, encoding='utf-8') as fh:
                found += retired_prose_terms(fh.read(),
                                             os.path.relpath(path, SOURCE))
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    @unittest.skipUnless(HAVE_PYTOMLPP, 'pytomlpp is not installed')
    def test_the_introduction_of_the_keys_page_uses_none_in_prose(self):
        sys.path.insert(0, CONFIG)
        try:
            import read_toml
        finally:
            sys.path.remove(CONFIG)
        found = retired_prose_terms(
            read_toml.header, os.path.join('config', 'read_toml.py (header)'))
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_the_terms_are_found_in_prose_and_only_there(self):
        text = ('A search parameter, the search\nspace, the Optimiser,\n'
                'optimizers and a top-level key.\n\n'
                '.. code-block:: text\n\n   Optimiser status : done\n\n'
                'The ``search parameters`` line and :ref:`nfp_search_space`.\n')
        self.assertEqual(
            [f.split('"')[1] for f in retired_prose_terms(text, 'x.rst')],
            ['search parameter', 'search space', 'Optimiser', 'optimizers',
             'top-level key'])
        self.assertEqual(
            [f.split(':')[1] for f in retired_prose_terms(text, 'x.rst')],
            ['1', '1', '2', '3', '3'])


class RetiredTermsSelfTest(unittest.TestCase):
    def test_every_retired_term_is_found_in_any_case(self):
        text = ('``tadah hpo``, ``tadah\n   HPO``, the Target File, two target\n'
                'files, --hpotarget, config.hpo, HPO, the validation\n'
                'configuration and --validation.\n')
        self.assertEqual(
            [f.split('"')[1] for f in retired_terms(text, 'x.rst')],
            ['tadah hpo', 'tadah HPO', 'Target File', 'target files',
             'hpotarget', 'hpo', 'HPO', 'validation configuration',
             '--validation'])
        self.assertEqual(
            [f.split(':')[1] for f in retired_terms(text, 'x.rst')],
            ['1', '1', '2', '2', '3', '3', '3', '3', '4'])

    def test_the_words_that_stay_are_none(self):
        text = ('``tadah train``, :ref:`training_hpo`, hpo_run.log, the\n'
                'validation data, VALIDATION val, the target of a loss\n'
                'term, a file of targets and the label nfp_training_hpo.\n')
        self.assertEqual(retired_terms(text, 'x.rst'), [])

    def test_the_entry_of_a_term_is_left_out_and_no_other(self):
        text = ('.. glossary::\n\n   NFP\n      Nested Fitting Procedure\n\n'
                '   HPO\n      Hyperparameter optimisation, as\n'
                '      in tadah hpo.\n\n   Run\n      One tadah hpo.\n')
        self.assertEqual(retired_terms(text, 'g.rst', ('HPO',)),
                         ['g.rst:11: retired term "tadah hpo"'])


class RetiredNamesSelfTest(unittest.TestCase):
    def test_every_retired_name_is_found_in_any_case(self):
        text = ('Tadah!MLIP and Tadah!LAMMPS, the LAMMPS plugin, plug-ins,\n'
                'Plugins and ML‑TADAH; also TADAH!mlip.\n')
        self.assertEqual(
            [f.split('"')[1] for f in
             retired_names(enumerate(text.splitlines(), 1), 'x.rst')],
            ['Tadah!MLIP', 'Tadah!LAMMPS', 'plugin', 'plug-ins', 'Plugins',
             'ML‑TADAH', 'TADAH!mlip'])

    def test_the_names_that_stay_are_none(self):
        text = ('Tadah! and its program ``tadah``, ``pair_style tadah``,\n'
                'the package ML-TADAH (PKG_ML-TADAH), the modules\n'
                'Tadah.MLIP and Tadah.LAMMPS, plugging and plugins_dir.\n')
        self.assertEqual(
            retired_names(enumerate(text.splitlines(), 1), 'x.rst'), [])

    def test_only_the_string_literals_of_cpp_are_read(self):
        text = ('// the LAMMPS plugin\n'
                '/* Tadah!MLIP\n   plugin */ int n = 1\'000;\n'
                'char q = \'"\'; log("Tadah!LAMMPS {}", n);\n'
                'auto s = R"x(a "plugin"\nhere)x"; auto t = "a \\" plugin";\n'
                'auto u = u8"ok"; // "plugin"\n')
        self.assertEqual(list(cpp_strings(text)),
                         [(4, 'Tadah!LAMMPS {}'), (5, 'a "plugin"\nhere'),
                          (6, 'a \\" plugin'), (7, 'ok')])
        self.assertEqual(
            [f.split(': ')[0] for f in
             retired_names(cpp_strings(text), 'x.cpp')],
            ['x.cpp:4', 'x.cpp:5', 'x.cpp:6'])


class ProseRulesTest(unittest.TestCase):
    def test_pages_follow_the_wording_rules(self):
        found = []
        for path in source_pages():
            with open(path, encoding='utf-8') as fh:
                found += violations(prose_lines(fh.read()),
                                    os.path.relpath(path, SOURCE))
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_no_hand_written_page_carries_a_version_note(self):
        # The pages of the API reference are hand-written too.
        not_pages = tuple(d for d in NOT_PAGES if d != 'API')
        found = []
        for path in source_pages(not_pages):
            with open(path, encoding='utf-8') as fh:
                found += version_notes(fh.read(),
                                       os.path.relpath(path, SOURCE))
        self.assertEqual(found, [], '\n' + '\n'.join(found))


    def test_no_page_names_a_release_of_tadah(self):
        # The pages of the API reference are hand-written too.
        not_pages = tuple(d for d in NOT_PAGES if d != 'API')
        found = []
        for path in source_pages(not_pages):
            with open(path, encoding='utf-8') as fh:
                found += release_names(fh.read(),
                                       os.path.relpath(path, SOURCE))
        self.assertEqual(found, [], '\n' + '\n'.join(found))


    @unittest.skipUnless(HAVE_PYTOMLPP, 'pytomlpp is not installed')
    def test_the_introduction_of_the_keys_page_follows_the_rules(self):
        # config/read_toml.py holds the hand-written introduction of the
        # generated configuration-keys page.
        sys.path.insert(0, CONFIG)
        try:
            import read_toml
        finally:
            sys.path.remove(CONFIG)
        label = os.path.join('config', 'read_toml.py (header)')
        found = (violations(prose_lines(read_toml.header), label) +
                 release_names(read_toml.header, label))
        self.assertEqual(found, [], '\n' + '\n'.join(found))


@unittest.skipUnless(HAVE_TOMLLIB, 'tomllib needs Python 3.11')
class HelpTextRulesTest(unittest.TestCase):
    def blueprints(self, repo):
        root, why = checkout(repo)
        if root is None:
            self.skipTest(why)
        directory = os.path.join(root, 'blueprint')
        return [(os.path.join(directory, name), f'{repo}/blueprint/{name}')
                for name in sorted(os.listdir(directory))
                if name.endswith('.toml')]

    def check_blueprints(self, repo):
        found = []
        for path, label in self.blueprints(repo):
            for where, text in help_texts(path):
                one_line = [(1, INLINE.sub(' ', text))]
                found += violations(one_line, f'{label}{where}')
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def check_release_names(self, repo):
        found = []
        for path, label in self.blueprints(repo):
            for where, text in blueprint_texts(path):
                found += release_names(text, f'{label}{where}')
        self.assertEqual(found, [], '\n' + '\n'.join(found))

    def test_core_help_text_follows_the_wording_rules(self):
        self.check_blueprints('CORE')

    def test_solvers_help_text_follows_the_wording_rules(self):
        self.check_blueprints('HPO')

    def test_no_core_help_text_or_message_names_a_release_of_tadah(self):
        self.check_release_names('CORE')

    def test_no_solvers_help_text_or_message_names_a_release_of_tadah(self):
        self.check_release_names('HPO')

    def test_every_text_of_a_blueprint_but_a_version_is_read(self):
        import tempfile
        toml = ('[TADAH]\nversion = "2.0.0"\n'
                '[meta]\nnlopt_version = "2.10.0"\n'
                '[KEYS.A]\ndescription = "Retired: a key of Tadah! 1.5.0."\n'
                'examples = ["1 2 3"]\n'
                '[KEYS.A.retired]\nreason = """Written by 1.0.0 \\\n'
                'to 1.5.0."""\n'
                '[[rule]]\nmsg = "a build of Tadah! 1.5"\n'
                'version = ["1.4.0"]\n'
                '[[rule.invalid]]\nerror = "as ``tadah 1.3.0`` wrote"\n')
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'x.toml')
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write(toml)
            found = [f.split(': names a release: ')[0] + ' ' +
                     f.split('"')[1]
                     for where, text in blueprint_texts(path)
                     for f in release_names(text, f'x.toml{where}')]
        self.assertEqual(found, ['x.toml.KEYS.A.description:1 1.5.0',
                                 'x.toml.KEYS.A.retired.reason:1 1.0.0',
                                 'x.toml.KEYS.A.retired.reason:1 1.5.0',
                                 'x.toml.rule.msg:1 Tadah! 1.5',
                                 'x.toml.rule.version:1 1.4.0'])

    def test_every_help_field_of_a_command_is_read(self):
        # Pins: the wording rules read every help field of a command
        # ([TASKS.*]: description, long_description, input, output,
        # behaviour), which the command-line help and the CLI page show,
        # and not its examples.
        # Before the fix: input, output and behaviour were not read, so a
        # help text in them escaped the rules.
        import tempfile
        toml = ('[TASKS.demo]\ndescription = "Does a thing."\n'
                'long_description = "General text."\n'
                'input = "A dataset."\noutput = "A file."\n'
                'behaviour = "Refuses an empty dataset."\n'
                'examples = ["tadah demo"]\n')
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, 'x.toml')
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write(toml)
            found = [where for where, _ in help_texts(path)]
        self.assertEqual(found, ['.TASKS.demo.description',
                                 '.TASKS.demo.long_description',
                                 '.TASKS.demo.input', '.TASKS.demo.output',
                                 '.TASKS.demo.behaviour'])


class RuleSelfTest(unittest.TestCase):
    def test_prose_outside_literals_is_checked(self):
        text = ('Intro.\n\nYou can run it.\n\n.. code-block:: bash\n\n'
                '   you --simply\n\n.. versionchanged:: 2.0.0\n\n'
                '   Previously it differed.\n\nThe ``we`` key is simply '
                'listed.\n')
        found = violations(prose_lines(text), 'x.rst')
        self.assertEqual([f.split(': ')[1] for f in found],
                         ['addresses the reader', 'tells history',
                          'filler wording'])

    def test_a_version_note_is_found_at_any_indentation(self):
        text = ('Intro.\n\n.. versionchanged:: 2.0.0\n   It differed.\n\n'
                '* item\n\n  .. versionadded:: 2.0.0\n     New.\n\n'
                '``.. versionchanged::`` in a literal is no note.\n\n'
                '.. deprecated:: 2.0.0\n   A key.\n')
        self.assertEqual(version_notes(text, 'x.rst'), [
            'x.rst:3: version note: .. versionchanged:: 2.0.0',
            'x.rst:8: version note: .. versionadded:: 2.0.0',
            'x.rst:13: version note: .. deprecated:: 2.0.0'])

    def test_every_kind_of_version_note_is_found(self):
        text = ('.. versionremoved:: 2.0\n   Gone.\n\n'
                '.. VersionChanged:: 2.0.0\n   It differed.\n\n'
                '* - .. versionadded:: 2.0.0\n       New.\n\n'
                '#. .. deprecated:: 2.0.0\n      Old.\n')
        self.assertEqual([f.split(': ', 2)[2]
                          for f in version_notes(text, 'x.rst')],
                         ['.. versionremoved:: 2.0',
                          '.. VersionChanged:: 2.0.0',
                          '* - .. versionadded:: 2.0.0',
                          '#. .. deprecated:: 2.0.0'])

    def test_a_note_shown_in_a_literal_block_is_no_note(self):
        text = ('The syntax::\n\n   .. versionchanged:: 2.0.0\n\n'
                '.. code-block:: rst\n\n   .. deprecated:: 2.0.0\n\nProse.\n')
        self.assertEqual(version_notes(text, 'x.rst'), [])

    def test_a_release_of_tadah_named_in_prose_is_found(self):
        text = ('A potential written by Tadah! 1.5.0 has the line.\n\n'
                'Datasets converted before 1.3.0-beta.1 differ, as do\n'
                'those of 1.0.0 to 1.5.x.\n\n'
                'It stays readable by later 1.x releases.\n\n'
                '* - Line of tadah 1.5\n     - The tag v2.0.0.\n\n'
                'The API may change in Tadah! 2.0.\n')
        self.assertEqual([f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['1.5.0', '1.3.0-beta.1', '1.0.0', '1.5.x', '1.x',
                          'tadah 1.5', 'v2.0.0', 'Tadah! 2.0'])
        self.assertEqual(
            release_names(text, 'x.rst')[0],
            'x.rst:1: names a release: "1.5.0" in: A potential written by '
            'Tadah! 1.5.0 has the line.')

    def test_other_numbers_and_literals_name_no_release(self):
        text = ('The data come from VASP 5.4.4.\n\n'
                'VASP (Vienna Ab initio Simulation Package) 5.4.4 wrote '
                'them.\n\n'
                'A value of 6.241509074e-3, 0.5 or 1.0 1.0 1.0, CMake 3.24,\n'
                'the licence GPL-3.0 and section 2.1 are no release, nor is\n'
                'the date 11.11.2026.\n\n'
                'The tag is ``v2.0.0``::\n\n   git clone -b v2.0.0 url\n\n'
                '.. code-block:: text\n\n   Tadah version  : 2.0.0\n\n'
                'The run of ``tadah hpo`` 2 is the second.\n')
        self.assertEqual(release_names(text, 'x.rst'), [])

    def test_a_number_after_another_program_is_checked_beyond_its_name(self):
        text = ('Converted from a VASP OUTCAR by 1.5.0.\n\n'
                'LAMMPS and Tadah! 2.0.0 agree.\n')
        self.assertEqual([f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['1.5.0', '2.0.0'])

    def test_a_release_of_a_listed_program_is_none_also_over_a_line_end(self):
        text = ('The build needs CMake 3.24.1 and Python 3.11.4, and CMake\n'
                '3.x reads the presets.\n\n'
                'The reference data were computed with VASP\n'
                '5.4.4 and with CASTEP (Cambridge Serial Total Energy\n'
                'Package) 23.1.1.\n')
        self.assertEqual(release_names(text, 'x.rst'), [])

    def test_the_name_with_a_version_word_or_a_line_end_is_found(self):
        text = ('It differs from Tadah! version 1.5 and from tadah\n'
                'release 1.6, and from the files of Tadah!\n1.4.\n\n'
                'Tadah!MLIP 1.6 and Tadah.LAMMPS 1.7 read it.\n')
        self.assertEqual([f.split(': ', 2)[0] + ' ' + f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['x.rst:1 Tadah! version 1.5',
                          'x.rst:2 tadah release 1.6', 'x.rst:3 Tadah! 1.4',
                          'x.rst:5 Tadah!MLIP 1.6',
                          'x.rst:5 Tadah.LAMMPS 1.7'])

    def test_what_the_release_rule_cannot_tell(self):
        # Not found: a number of two parts without the name before it, and
        # a release named without a number.
        text = ('Since 1.6 the key is read; it may change before 2.0, and\n'
                'an older build refuses it.\n')
        self.assertEqual(release_names(text, 'x.rst'), [])
        # Reported, though no release of Tadah!: a number of three parts
        # of a program OTHER_PROGRAMS does not list, a section number and
        # a date with a year of two digits. The page writes such a number
        # as a literal.
        text = ('NLopt 2.7.1 runs it (section 2.1.3) since 30.09.26, and\n'
                '``NLopt 2.7.1`` is a literal.\n')
        self.assertEqual([f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['2.7.1', '2.1.3', '30.09.26'])

    def test_inline_markup_that_wraps_over_a_line_end_is_no_prose(self):
        # The second line begins inside a literal: what follows its end
        # is prose, and what stands before it is not.
        text = ('A potential that ``tadah train`` or ``tadah\n'
                'hpo`` of Tadah! 1.0.0 to 1.5.0 wrote, as you know, has\n'
                '``EWEIGHT`` lines.\n')
        self.assertEqual([f.split(': ', 2)[0] + ' ' + f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['x.rst:2 1.0.0', 'x.rst:2 1.5.0'])
        found = violations(prose_lines(text), 'x.rst')
        self.assertEqual([f.split(': ')[:2] for f in found],
                         [['x.rst:2', 'addresses the reader']])
        text = ('The release is cloned with ``git clone -b\n'
                'v2.0.0 url`` and :ref:`a label\n<we_1.5.0>`, then ``you\n'
                'simply --run`` it.\n')
        self.assertEqual(release_names(text, 'x.rst'), [])
        self.assertEqual(violations(prose_lines(text), 'x.rst'), [])

    def test_a_paragraph_ends_at_a_blank_line_and_keeps_its_lines(self):
        text = ('One ``literal\n\nNot in it: Tadah! 1.5.0.\n\n'
                '* an item\n* of 1.4.0\n\n'
                '.. note::\n\n   First line.\n   Then 1.3.0 and you.\n')
        self.assertEqual([f.split(' in: ')[0]
                          for f in release_names(text, 'x.rst')],
                         ['x.rst:3: names a release: "1.5.0"',
                          'x.rst:6: names a release: "1.4.0"',
                          'x.rst:11: names a release: "1.3.0"'])
        self.assertEqual([f.split(': ')[:2] for f in
                          violations(prose_lines(text), 'x.rst')],
                         [['x.rst:11', 'addresses the reader']])

    def test_the_text_a_role_or_a_link_shows_is_prose(self):
        text = ('See :ref:`the conversion of 1.5.0 <fit_objective>` and\n'
                '`your notes of Tadah! 1.4 <https://example.org/1.3.0>`_.\n\n'
                'The file :download:`pot.tadah <files/pot_1.5.0.tadah>`,\n'
                ':math:`x <y>` and :ref:`we_1.2.0` are not.\n')
        self.assertEqual([f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['1.5.0', 'Tadah! 1.4'])
        self.assertEqual([f.split(': ')[:2] for f in
                          violations(prose_lines(text), 'x.rst')],
                         [['x.rst:2', 'addresses the reader']])

    def test_the_body_of_a_footnote_is_prose(self):
        text = ('Text [1]_.\n\n.. [1] Read by Tadah! 1.5.0, as you know.\n'
                '   And by 1.4.0.\n\n.. [Ref2020] Simply cited.\n\n'
                '.. a comment of 1.3.0 for you\n\n.. _label_1.2.0:\n')
        self.assertEqual([f.split('"')[1]
                          for f in release_names(text, 'x.rst')],
                         ['1.5.0', '1.4.0'])
        self.assertEqual([f.split(': ')[1] for f in
                          violations(prose_lines(text), 'x.rst')],
                         ['addresses the reader', 'filler wording'])

    def test_the_body_of_a_deprecation_note_is_prose(self):
        text = '.. deprecated:: 2.0.0\n   Previously you used it.\n'
        found = violations(prose_lines(text), 'x.rst')
        self.assertEqual([f.split(': ')[1] for f in found],
                         ['addresses the reader', 'tells history'])

    def test_literal_blocks_after_a_double_colon_are_skipped(self):
        text = 'Run it:\n\n::\n\n   we simply go\n\nBack to prose.\n'
        self.assertEqual(violations(prose_lines(text), 'x.rst'), [])

    def test_prose_inside_admonitions_and_tables_is_checked(self):
        text = ('.. note::\n\n   You can run it.\n\n.. list-table::\n'
                '   :header-rows: 1\n\n   * - Key\n     - Previously 0.\n\n'
                '..  warning::\n\n   It is simply run.\n')
        found = violations(prose_lines(text), 'x.rst')
        self.assertEqual([f.split(': ')[1] for f in found],
                         ['addresses the reader', 'tells history',
                          'filler wording'])

    def test_comments_labels_and_substitutions_are_skipped(self):
        text = ('.. _we_label:\n\n.. a comment that says you\n   and we\n\n'
                '.. |we| replace:: you\n\n..\n   you again\n\nProse.\n')
        self.assertEqual(violations(prose_lines(text), 'x.rst'), [])

    def test_hand_written_pages_beside_generated_ones_are_checked(self):
        pages = [os.path.relpath(path, SOURCE) for path in source_pages()]
        reference = os.path.join('nfp', 'reference')
        self.assertIn(os.path.join(reference, 'index.rst'), pages)
        self.assertNotIn(os.path.join(reference, 'target_keys.rst'), pages)
        self.assertNotIn(os.path.join('config', 'config_keys.rst'), pages)


if __name__ == '__main__':
    unittest.main()
