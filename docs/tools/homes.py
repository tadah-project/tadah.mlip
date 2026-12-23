#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Check homes.toml, the table of where each documented fact lives.

    homes.py [--homes FILE] [--source DIR]

The table holds `version = 1` and one [[home]] row per fact, with exactly
the fields fact, label and page: the fact, the label of the section that
states it and the page that holds the label, a path under docs/source.
The check reports
 - a fact in two rows (compared without case and extra blanks);
 - a label named for two facts (compared without case, as Sphinx compares
   labels);
 - a label that is not on its page, naming the pages that hold it, so a
   fact moved to another page shows where it went;
 - a page that the documentation has not.
A table that is missing, is not TOML or does not have that form is
refused. Exit status: 0 without a problem, 1 with the problems printed.

The labels of a page are its `.. _label:` lines, and those of a Markdown
page (.md) its MyST target lines `(label)=`. Three kinds of page are
written by the documentation build, and their labels are read from what
their generators write:
 - config/config_keys.rst: the labels of its introduction, the header text
   of config/read_toml.py, read without running it (the generator needs
   pytomlpp). The entries of the keys, which the blueprint gives, are not
   read: the blueprint is the home of each key;
 - config/fitmode_keys.rst: the label of the page, LABEL of
   config/read_fitmode.py, read without running it. The entries of the
   keys of the FITMODE block are not read: its registry is their home;
 - the pages of nfp/reference that config/read_solvers_registry.py writes,
   rendered from the HPO registry of the HPO sources the documentation
   build uses (source_locator.py).
"""
import argparse
import ast
from pathlib import Path
import re
import sys

try:
    import tomllib
except ImportError:
    sys.exit(
        "homes.py needs Python 3.11 or later: it reads "
        "docs/tools/homes.toml with tomllib, which Python "
        f"{sys.version_info.major}.{sys.version_info.minor} does not have "
        f"({sys.executable})")

DEFAULT_HOMES = Path(__file__).with_suffix('.toml')
DEFAULT_SOURCE = Path(__file__).resolve().parents[1] / 'source'
FIELDS = ('fact', 'label', 'page')
CONFIG_KEYS = 'config/config_keys.rst'
FITMODE_KEYS = 'config/fitmode_keys.rst'
REFERENCE = 'nfp/reference'
_LABEL = re.compile(r'[A-Za-z0-9_][A-Za-z0-9_.-]*')
_LABEL_LINE = re.compile(r'^\.\. _([^:`\s][^:`]*):[ \t]*$', re.MULTILINE)
_MD_LABEL_LINE = re.compile(r'^\(([^()\s]+)\)=[ \t]*$', re.MULTILINE)
_PAGE = re.compile(r'(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.(?:rst|md)')


def _text(row, index, field):
    value = row[field]
    if (not isinstance(value, str) or not value or value != value.strip()
            or not value.isprintable()):
        raise ValueError(f'row {index}: {field} must be one line of text: '
                         f'{value!r}')
    return value


def validate(table):
    """The rows of a parsed table, refusing any other form."""
    if not isinstance(table, dict) or set(table) != {'version', 'home'}:
        raise ValueError('the table needs exactly version and [[home]] rows')
    if type(table['version']) is not int or table['version'] != 1:
        raise ValueError(f'version must be 1: {table["version"]!r}')
    rows = table['home']
    if not isinstance(rows, list) or not rows:
        raise ValueError('home must be a non-empty array of rows')
    for index, row in enumerate(rows, 1):
        if not isinstance(row, dict) or set(row) != set(FIELDS):
            raise ValueError(f'row {index} needs exactly fact, label and '
                             f'page: {row!r}')
        for field in FIELDS:
            _text(row, index, field)
        if not _LABEL.fullmatch(row['label']):
            raise ValueError(f'row {index}: invalid label {row["label"]!r}')
        if not _PAGE.fullmatch(row['page']):
            raise ValueError(f'row {index}: page must be the path of an '
                             f'.rst or .md page under docs/source: '
                             f'{row["page"]!r}')
    return rows


def load(path=DEFAULT_HOMES):
    """The rows of the table at *path*."""
    with open(path, 'rb') as stream:
        return validate(tomllib.load(stream))


def labels_in(text, markdown=False):
    """The labels a page text (*markdown*: of a .md page) defines, lower
    case as Sphinx keeps them."""
    line = _MD_LABEL_LINE if markdown else _LABEL_LINE
    return {label.lower() for label in line.findall(text)}


def written_labels(source):
    """{page: labels} of the .rst and .md files under *source*."""
    source = Path(source)
    return {path.relative_to(source).as_posix():
            labels_in(path.read_text(encoding='utf-8'),
                      markdown=path.suffix == '.md')
            for path in sorted([*source.rglob('*.rst'),
                                *source.rglob('*.md')])}


def _config_keys_header(source):
    """The header text of config/read_toml.py: its module-level string
    `header`, which starts config/config_keys.rst."""
    script = Path(source) / 'config' / 'read_toml.py'
    tree = ast.parse(script.read_text(encoding='utf-8'), str(script))
    for node in tree.body:
        if (isinstance(node, ast.Assign)
                and any(isinstance(t, ast.Name) and t.id == 'header'
                        for t in node.targets)
                and isinstance(node.value, ast.Constant)
                and isinstance(node.value.value, str)):
            return node.value.value
    raise ValueError(f'{script} has no string header')


def _fitmode_keys_label(source):
    """LABEL of config/read_fitmode.py, the label of config/fitmode_keys.rst."""
    script = Path(source) / 'config' / 'read_fitmode.py'
    tree = ast.parse(script.read_text(encoding='utf-8'), str(script))
    for node in tree.body:
        if (isinstance(node, ast.Assign)
                and any(isinstance(t, ast.Name) and t.id == 'LABEL'
                        for t in node.targets)
                and isinstance(node.value, ast.Constant)
                and isinstance(node.value.value, str)):
            return node.value.value
    raise ValueError(f'{script} has no string LABEL')


def _reference_pages(source):
    """{name: text} of the pages config/read_solvers_registry.py writes."""
    config = str(Path(source) / 'config')
    sys.path.insert(0, config)
    try:
        import read_solvers_registry as generator
    finally:
        sys.path.remove(config)
    pages = generator.render(*generator.read_sources(generator.locate_solvers()))
    if sorted(pages) != sorted(generator.PAGES):
        raise ValueError(f'read_solvers_registry.py rendered {sorted(pages)}, '
                         f'not its pages {sorted(generator.PAGES)}')
    return pages


def generated_labels(source):
    """{page: labels} of the pages the documentation build writes."""
    labels = {CONFIG_KEYS: labels_in(_config_keys_header(source)),
              FITMODE_KEYS: {_fitmode_keys_label(source).lower()}}
    for name, text in _reference_pages(source).items():
        labels[f'{REFERENCE}/{name}.rst'] = labels_in(text)
    return labels


def page_labels(source=DEFAULT_SOURCE):
    """{page: labels} of every page: the written pages, and the generated
    ones as their generators write them (a generated page that a build
    left in the tree is read as the generator writes it)."""
    labels = written_labels(source)
    labels.update(generated_labels(source))
    return labels


def problems(rows, labels):
    """The problems of *rows* against {page: labels}, one line each."""
    found = []
    facts, owners = {}, {}
    for row in rows:
        fact = ' '.join(row['fact'].split()).casefold()
        if fact in facts:
            found.append(f'fact {row["fact"]!r} is in two rows (labels '
                         f'{facts[fact]} and {row["label"]})')
        else:
            facts[fact] = row['label']
        label = row['label'].lower()
        if label in owners:
            found.append(f'label {row["label"]} is named for two facts: '
                         f'{owners[label]!r} and {row["fact"]!r}')
        else:
            owners[label] = row['fact']
        page = row['page']
        if page not in labels:
            found.append(f'{row["label"]}: page {page} is not a page of '
                         'the documentation')
        elif label not in labels[page]:
            elsewhere = sorted(p for p, ls in labels.items() if label in ls)
            where = (f'; it is on {", ".join(elsewhere)}' if elsewhere
                     else '; no page has it')
            found.append(f'{row["label"]}: not a label of {page}{where} '
                         f'(fact {row["fact"]!r})')
    return found


def check(homes=DEFAULT_HOMES, source=DEFAULT_SOURCE):
    """Every problem of the table at *homes*, one line each."""
    try:
        rows = load(homes)
    except (OSError, ValueError) as error:
        return [f'{homes}: {error}']
    return problems(rows, page_labels(source))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--homes', default=DEFAULT_HOMES,
                        help='the table (default: homes.toml beside this '
                             'script)')
    parser.add_argument('--source', default=DEFAULT_SOURCE,
                        help='the documentation sources (default: '
                             'docs/source)')
    args = parser.parse_args(argv)
    found = check(args.homes, args.source)
    for line in found:
        print(line, file=sys.stderr)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
