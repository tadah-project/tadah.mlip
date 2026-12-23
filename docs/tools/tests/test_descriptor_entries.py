# SPDX-License-Identifier: LGPL-2.1-or-later
"""The entries of the Descriptors page that come from the headers.

Each `doxygenclass` directive of docs/source/descriptors.rst shows the
Doxygen comment of a class: the block that ends right before the class's
definition (its template line aside), and a block that names the class with
a `\\class` command. That comment is the text of the entry, which a user
reads to choose a descriptor, so it is written in the words of a
configuration. It names:

- no C++ scope (`tadah::core::Context`);
- no class of the program that a configuration does not name: `Context`,
  the class of a configuration, and each class of the headers whose name is
  written in CamelCase (`DescriptorsCalc`, `EAMSetflIO`). The descriptors,
  cutoffs and embedding functions, which a configuration and the page name,
  are written with an underscore (`D2_LJ`, `Cut_Cos`, `F_SQ`);
- no function (`name()`) and no source file (`name.h`, `name.cpp`);
- no parameter, return value or exception of a C++ function (`\\param`,
  `\\tparam`, `\\return`, `\\throws`).

A `\\ref` in it names another entry of the page: a key has no anchor
there, and its name is written as code.

The synthetic cases check the reader of the comments and the rules; the
last case reads the page and the headers.
Before the fix: the last case fails. D2_LJ, D2_BP, D2_EAM, D2_ZBL, DM_Blip,
DM_EAD and DM_EAM end with "Required tadah::core::Context keys" and `\\ref`
to keys; D2_Dummy and DM_Dummy name DescriptorsCalc; D2_EAM and DM_EAM name
EAMSetflIO and two functions, D2_Knot5 a source file, DM_Blip the scope
tadah::models, F_Blip a Context parameter, DM_Poly its template parameters,
the classes of its radial bases and aggregations and a source file, and
DM_REAM three source files and two classes (the fix leaves the DM_REAM
entry to the descriptor's own page).

Run: python3 -m unittest discover -s docs/tools/tests -v
"""
from collections import namedtuple
from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
PAGE = ROOT / 'docs' / 'source' / 'descriptors.rst'

DIRECTIVE = re.compile(r'^\.\. doxygenclass::\s*(\S+)\s*$', re.M)
SCOPE = re.compile(r'\b[A-Za-z_]\w*(?:::~?[A-Za-z_]\w*)+')
FUNCTION = re.compile(r'\b[A-Za-z_]\w*\(\)')
SOURCE_FILE = re.compile(r'\b[\w/-]+\.(?:h|hpp|cpp|cc)\b')
CPP_FIELD = re.compile(r'[\\@](?:tparam|param|returns?|throws?|exception)\b')
REF = re.compile(r'[\\@]ref\s+([A-Za-z_]\w*)')
WORD = re.compile(r'\b[A-Za-z_]\w*\b')
CAMEL_CASE = re.compile(r'[A-Za-z0-9]*[a-z0-9][A-Z][A-Za-z0-9]*')
# The class of a configuration, whose name is a plain word.
PLAIN_CLASSES = {'Context'}


Header = namedtuple('Header', 'path text code')


def headers(root):
    """The headers of the modules (*/include and include), read once."""
    dirs = sorted(root.glob('*/include')) + [root / 'include']
    paths = sorted(path for d in dirs if d.is_dir()
                   for path in d.rglob('*') if path.suffix in ('.h', '.hpp'))
    return [read_header(path) for path in paths]


def read_header(path):
    text = path.read_text(encoding='utf-8', errors='replace')
    return Header(path, text, blank_comments(text))


def blank_comments(text):
    """The text with each comment turned into spaces (line ends kept)."""
    def blank(m):
        return re.sub(r'[^\n]', ' ', m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*', blank, text, flags=re.S)


def declared_classes(code):
    """The classes and structs that the code of a header defines."""
    return set(re.findall(
        r'(?:^|[;{}])\s*(?:template\s*<[^;{}]*>\s*)?(?:class|struct)\s+'
        r'([A-Za-z_]\w*)\s*(?:final\s*)?[:{]', code, flags=re.M))


def is_doxygen_block(block):
    return block.startswith(('/**', '/*!')) and not block.startswith('/**/')


def comment_before(text, start):
    """The Doxygen comment that ends right before offset @p start."""
    head = text[:start].rstrip()
    if head.endswith('*/'):
        block = head[head.rfind('/*'):]
        return block if is_doxygen_block(block) else ''
    lines = []
    for line in reversed(head.split('\n')):
        if not line.strip().startswith(('///', '//!')):
            break
        lines.append(line.strip())
    return '\n'.join(reversed(lines))


def entry_text(name, sources):
    """The definitions of class @p name in the headers @p sources, and its
    Doxygen text: ([(path, line)], [(path, line, text)])."""
    definition = re.compile(
        r'(?:^|(?<=[;{}]))[ \t]*(?:template\s*<[^;{}]*>\s*)?(?:class|struct)'
        r'\s+' + re.escape(name) + r'\s*(?:final\s*)?[:{]', re.M)
    named = re.compile(r'[\\@]class\s+' + re.escape(name) + r'\b')
    found, blocks = [], []
    for h in sources:
        if name not in h.text:
            continue
        for m in definition.finditer(h.code):
            start = m.start() + len(m.group(0)) - len(m.group(0).lstrip())
            line = h.text.count('\n', 0, start) + 1
            found.append((h.path, line))
            block = comment_before(h.text, start)
            if block:
                blocks.append((h.path, line, block))
        if not named.search(h.text):
            continue
        for m in re.finditer(r'/\*.*?\*/', h.text, flags=re.S):
            if is_doxygen_block(m.group(0)) and named.search(m.group(0)):
                item = (h.path, h.text.count('\n', 0, m.start()) + 1,
                        m.group(0))
                if all(b[2] != item[2] for b in blocks):
                    blocks.append(item)
    return found, blocks


def findings(text, entries, api_classes):
    """What the entry text @p text names that a configuration does not."""
    out = []
    for rule, pattern in (('C++ scope', SCOPE), ('function', FUNCTION),
                          ('source file', SOURCE_FILE),
                          ('C++ function field', CPP_FIELD)):
        out += [f"{rule} '{m.group(0)}'" for m in pattern.finditer(text)]
    out += [f"class '{w}'" for w in sorted(set(WORD.findall(text)) &
                                            api_classes)]
    out += [f"\\ref '{t}' to no entry of the page"
            for t in REF.findall(text) if t not in entries]
    return out


def api_class_names(sources, entries):
    """The classes a configuration does not name (module docstring)."""
    names = set().union(*(declared_classes(h.code) for h in sources))
    camel = {n for n in names if '_' not in n and CAMEL_CASE.fullmatch(n)}
    return (camel | (PLAIN_CLASSES & names)) - set(entries)


class ReaderTest(unittest.TestCase):
    HEADER = '''namespace tadah {
namespace models {
class Fwd;
/** \\brief Block of A. */
class A : public Base {
  /** member */
  void f();
};

/// Line one of B.
/// Line two of B.
struct B {};

/* plain comment */
class C {};

/** Block of T. */
template <typename F,
          typename G = Def>
class T : public Base {};

/**
 * @class D
 * @brief Named block of D.
 */
void unrelated();
class D {};
}  // namespace models
}  // namespace tadah
'''

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='tadah_entries_')
        self.addCleanup(tmp.cleanup)
        path = Path(tmp.name) / 'x.h'
        path.write_text(self.HEADER, encoding='utf-8')
        self.header = read_header(path)

    def text(self, name):
        found, blocks = entry_text(name, [self.header])
        self.assertEqual(len(found), 1, name)
        return '\n'.join(b[2] for b in blocks)

    def test_reads_the_block_before_a_definition(self):
        self.assertIn('Block of A.', self.text('A'))
        self.assertNotIn('member', self.text('A'))

    def test_reads_doc_lines_and_skips_plain_comments(self):
        self.assertIn('Line one of B.\n/// Line two of B.', self.text('B'))
        self.assertEqual(self.text('C'), '')

    def test_reads_the_block_before_a_template(self):
        self.assertIn('Block of T.', self.text('T'))

    def test_reads_a_block_that_names_the_class(self):
        self.assertIn('Named block of D.', self.text('D'))

    def test_a_declaration_is_no_definition(self):
        self.assertEqual(entry_text('Fwd', [self.header])[0], [])

    def test_declared_classes(self):
        self.assertEqual(declared_classes(self.header.code),
                         {'A', 'B', 'C', 'T', 'D'})


class RulesTest(unittest.TestCase):
    API = {'Context', 'DescriptorsCalc', 'EAMSetflIO'}
    ENTRIES = {'D2_EAM', 'DM_EAM'}

    def found(self, text):
        return findings(text, self.ENTRIES, self.API)

    def test_the_lines_of_the_old_entries_are_refused(self):
        self.assertEqual(
            self.found('Required tadah::core::Context keys:\n'
                       ' * \\ref INIT2B \\ref CGRID2B'),
            ["C++ scope 'tadah::core::Context'", "class 'Context'", "\\ref 'INIT2B' to no entry of the page",
             "\\ref 'CGRID2B' to no entry of the page"])
        self.assertEqual(
            self.found('satisfy DescriptorsCalc requirements'),
            ["class 'DescriptorsCalc'"])
        self.assertEqual(
            self.found('reported (report_eam_placeholder()) by the\n'
                       ' * \\ref EAMSetflIO class of eam_setfl_io.h'),
            ["function 'report_eam_placeholder()'",
             "source file 'eam_setfl_io.h'", "class 'EAMSetflIO'",
             "\\ref 'EAMSetflIO' to no entry of the page"])
        self.assertEqual(
            self.found('@param context Reference to a Context instance.'),
            ["C++ function field '@param'", "class 'Context'"])
        self.assertEqual(self.found('\\tparam F the function'),
                         ["C++ function field '\\tparam'"])

    def test_the_words_of_a_configuration_pass(self):
        self.assertEqual(self.found(
            'The pair function of the setfl file of `SETFL`, read with\n'
            ' * \\ref DM_EAM; `TYPE2B D2_EAM 0 Ta Ta`, `RCTYPE2B Cut_Dummy`.\n'
            ' * Embedded Atom Method, with a context of its own.'), [])


class PageTest(unittest.TestCase):
    def test_the_entries_name_what_a_configuration_names(self):
        entries = DIRECTIVE.findall(PAGE.read_text(encoding='utf-8'))
        self.assertTrue(entries, f'{PAGE} includes no class')
        names = [e.split('::')[-1] for e in entries]
        sources = headers(ROOT)
        api = api_class_names(sources, names)
        self.assertIn('DescriptorsCalc', api)
        problems = []
        for name in names:
            found, blocks = entry_text(name, sources)
            if len(found) != 1:
                problems.append(f'{name}: {len(found)} definitions in the '
                                f'headers, {found}')
                continue
            for path, line, text in blocks:
                for item in findings(text, set(names), api):
                    problems.append(f'{path.relative_to(ROOT)}:{line}: '
                                    f'{name}: {item}')
        self.assertEqual(problems, [], '\n' + '\n'.join(problems))


if __name__ == '__main__':
    unittest.main()
