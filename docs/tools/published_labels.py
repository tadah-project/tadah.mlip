#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Check that each label of the published site has a page to land on.

    published_labels.py [--labels FILE] [--routes FILE] [--source DIR]

published_labels.toml lists the labels of the published site, by the HTML
page that holds each one, from the release the site was built from. A
link reaches a label by its HTML id (html_id). A label passes when
 - its page is one of the pages of the redirect table
   (legacy_routes.toml) and its id is one of that page's anchors;
 - the page of the documentation with the same path has a label with the
   same id; or
 - the table's removed lists its id for that page.
Each other label is reported with its page and id. Exit status: 0 without
a problem, 1 with the problems printed.

The labels of a page are its `.. _label:` lines and those of the files it
includes (`.. include::`; a file that is not there adds none), and those of
a Markdown page (.md) its MyST target lines `(label)=`. The build writes
one page that has published labels, config/config_keys.rst; its labels
are read from what its generator,
config/read_toml.py, writes: the labels of its introduction (the string
`header`, read without running the script, which needs pytomlpp) and one
label per key of ALLOWED_KEYS of the CORE blueprint that the documentation
build reads (blueprint_source.py).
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
        "published_labels.py needs Python 3.11 or later: it reads "
        "docs/tools/published_labels.toml with tomllib, which Python "
        f"{sys.version_info.major}.{sys.version_info.minor} does not have "
        f"({sys.executable})")

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import legacy_routes  # noqa: E402

DEFAULT_LABELS = Path(__file__).with_suffix('.toml')
DEFAULT_SOURCE = TOOLS.parent / 'source'
CONFIG_KEYS = 'config/config_keys.html'
_PAGE = re.compile(r'(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_-]+\.html')
_LABEL = re.compile(r'[A-Za-z0-9_][A-Za-z0-9_.-]*')
_LABEL_LINE = re.compile(r'^[ \t]*\.\. _([^:`\s][^:`]*):[ \t]*$', re.MULTILINE)
_MD_LABEL_LINE = re.compile(r'^\(([^()\s]+)\)=[ \t]*$', re.MULTILINE)
_INCLUDE = re.compile(r'^[ \t]*\.\. include::[ \t]*(\S+)[ \t]*$', re.MULTILINE)


def html_id(label):
    """The HTML id of a label, as docutils makes it (nodes.make_id) from
    ASCII text: lower case, each run of other characters than letters and
    digits a hyphen, without leading hyphens or digits or trailing
    hyphens."""
    text = re.sub(r'[^a-z0-9]+', '-', label.lower())
    return re.sub(r'^[-0-9]+|-+$', '', text)


def validate(table):
    """{page: labels} of a parsed table, refusing any other form."""
    if (not isinstance(table, dict)
            or set(table) != {'version', 'release', 'pages'}):
        raise ValueError('the table needs exactly version, release and pages')
    if type(table['version']) is not int or table['version'] != 1:
        raise ValueError(f'version must be 1: {table["version"]!r}')
    release = table['release']
    if not isinstance(release, str) or not re.fullmatch(
            r'\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?', release):
        raise ValueError(f'release must be a version: {release!r}')
    pages = table['pages']
    if not isinstance(pages, dict) or not pages:
        raise ValueError('pages must be a non-empty table')
    for page, labels in pages.items():
        if not isinstance(page, str) or not _PAGE.fullmatch(page):
            raise ValueError(f'invalid page path: {page!r}')
        if not isinstance(labels, list) or not labels:
            raise ValueError(f'{page} needs a non-empty list of labels')
        for label in labels:
            if not isinstance(label, str) or not _LABEL.fullmatch(label):
                raise ValueError(f'{page}: invalid label {label!r}')
        ids = [html_id(label) for label in labels]
        if len(set(ids)) != len(ids):
            raise ValueError(f'{page}: two labels with one id')
    return pages


def load(path=DEFAULT_LABELS):
    """{page: labels} of the table at *path*."""
    with open(path, 'rb') as stream:
        return validate(tomllib.load(stream))


def _file_labels(path, source, seen=()):
    text = path.read_text(encoding='utf-8')
    if path.suffix == '.md':
        return _MD_LABEL_LINE.findall(text)
    labels = _LABEL_LINE.findall(text)
    for name in _INCLUDE.findall(text):
        included = (source / name.lstrip('/') if name.startswith('/')
                    else path.parent / name).resolve()
        if included.is_file() and included not in seen:
            labels += _file_labels(included, source, (*seen, path.resolve()))
    return labels


def _config_keys_header(source):
    """The string `header` of config/read_toml.py, which starts
    config/config_keys.rst."""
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


def _blueprint():
    config = str(DEFAULT_SOURCE / 'config')
    sys.path.insert(0, config)
    try:
        import blueprint_source
    finally:
        sys.path.remove(config)
    return blueprint_source.locate_blueprint()


def page_labels(source=DEFAULT_SOURCE, blueprint=None):
    """{HTML page: labels} of the documentation at *source*; *blueprint* is
    the CORE blueprint of config/config_keys.html (default: the one the
    documentation build reads)."""
    source = Path(source).resolve()
    pages = {path.relative_to(source).with_suffix('.html').as_posix():
             _file_labels(path, source)
             for path in sorted([*source.rglob('*.rst'),
                                 *source.rglob('*.md')])}
    with open(blueprint or _blueprint(), 'rb') as stream:
        keys = list(tomllib.load(stream).get('ALLOWED_KEYS', {}))
    pages[CONFIG_KEYS] = _LABEL_LINE.findall(_config_keys_header(source)) + keys
    return pages


def check(labels_file=DEFAULT_LABELS, routes_file=legacy_routes.DEFAULT_ROUTES,
          source=DEFAULT_SOURCE, blueprint=None):
    """The published labels that have no page to land on, one line each."""
    return problems(load(labels_file), legacy_routes.load_routes(routes_file),
                    page_labels(source, blueprint))


def problems(published, routes, trunk):
    """The labels of *published* ({page: labels}) that have no page to land
    on, given the redirect table *routes* and the labels of the
    documentation *trunk* ({page: labels})."""
    removed = routes.get('removed', {})
    found = []
    for page, labels in sorted(published.items()):
        routed = routes['pages'].get(page)
        if routed is not None:
            ids = set(routed['anchors'])
        elif page in trunk:
            ids = {html_id(label) for label in trunk[page]}
            ids.update(removed.get(page, []))
        else:
            ids = set()
        for label in labels:
            if html_id(label) in ids:
                continue
            if routed is not None:
                where = 'is not an anchor of its page in the redirect table'
            elif page in trunk:
                where = ('is not on the page, and the redirect table does '
                         'not list it as removed')
            else:
                where = ('is on a page that neither the documentation nor '
                         'the redirect table has')
            found.append(f'{page}: label {label} (id {html_id(label)}) '
                         f'{where}')
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--labels', default=DEFAULT_LABELS,
                        help='TOML list of published labels')
    parser.add_argument('--routes', default=legacy_routes.DEFAULT_ROUTES,
                        help='TOML redirect table')
    parser.add_argument('--source', default=DEFAULT_SOURCE,
                        help='documentation source directory')
    args = parser.parse_args(argv)
    try:
        found = check(args.labels, args.routes, args.source)
    except (OSError, ValueError, RuntimeError) as error:
        print(f'published_labels: {error}', file=sys.stderr)
        return 1
    for problem in found:
        print(f'published_labels: {problem}', file=sys.stderr)
    if found:
        return 1
    print('published_labels: every published label has a page to land on')
    return 0


if __name__ == '__main__':
    sys.exit(main())
