#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Every source file of Tadah! names its licence, third-party files keep
their own, and the written statements of the licence agree.

    check_licence_lines.py --source DIR [--git GIT]
    check_licence_lines.py --self-test DIR [--git GIT]

Tadah! is distributed under LGPL-2.1-or-later. The two files of the pair
style (GPL_FILES) hold LAMMPS code and stay under the licence of LAMMPS,
GPL-2.0-only. The check prints one line per problem, `<path>: <problem>`
or `<path>:<line>: <problem>`, and exits 1 when there is one.

The files are those git tracks (GIT, default git: git ls-files), when DIR
is the top of a git work tree: the files of the repository. What else lies
in the tree is not read, whether git ignores it or not: a build directory,
a directory of downloaded sources, a file not yet added. A file is checked
from the moment git tracks it. A tree that is no git work tree (a release
archive unpacked) is not checked, since nothing there tells the files of
the repository from the others: the script says so and exits 77 (skipped).

A source file is a file of C or C++ (.c .cc .cpp .cxx .h .hh .hpp .hxx
.ipp .inl), Python (.py), CMake (CMakeLists.txt, .cmake), the shell
(.sh .bash), JavaScript (.js), a style sheet (.css) or make (Makefile,
.mk), a template of one (the same name with .in), or a file whose name
does not show its kind (NAMED_KINDS). Pages of the documentation,
configuration files and data are not source files: the licence file covers
them.

A source file of Tadah!
  - has the licence line as its first line, or as its second after a `#!`
    line: the comment mark of its language (`//` or `#`), one space, the
    SPDX tag and LGPL-2.1-or-later, and nothing else (in a style sheet the
    same between `/* ` and ` */`); a file of GPL_FILES has GPL-2.0-only
    there, and keeps the lines of the header of LAMMPS (LAMMPS_HEADER)
    with its contributing author;
  - has no second line that starts with the SPDX tag;
  - has no copyright line of its own (GPL_FILES excepted, which keep the
    one of LAMMPS): the holders are named once, in the licence section of
    README.md, and once for the documentation, in docs/source/conf.py.

Third-party code is every file under a directory named external, the
files of Catch2 in cmake/testing and the snippets of other software kept
among the files of Tadah! (THIRD_PARTY_FILES), less the files Tadah! wrote
in those directories (TADAH_IN_THIRD_PARTY). A third-party source file
  - does not start with the licence line of Tadah!;
  - holds a notice of its own (the words licence, license, copyright or
    public domain), unless it is one that came without (NO_NOTICE: the
    licence file of its directory covers it, or it is a snippet);
and the licence files of the third-party directories (LICENCE_FILES) are
there.

The statements: LICENSE is the text of the GNU Lesser General Public
License, version 2.1, and LICENSE.GPL-2.0 that of the GNU General Public
License, version 2; a file of Tadah! named LICENSE or COPYING elsewhere is
a copy of LICENSE; CITATION.cff, README.md (its badge and its licence
section), the licence page of the documentation, README.md of the LAMMPS
package and its manifest name the licences and the two texts; README.md
has one copyright line, and docs/source/conf.py names the same years and
holders.

--self-test makes a throw-away git repository in DIR whose tree passes,
then breaks one rule at a time, and fails unless each break gives exactly
its lines; files in the tree that git does not track give none.

Before the change: fails, one line per source file of Tadah! (none had a
licence line), one per file of the pair style (a word of the header of
LAMMPS was corrupted) and one per statement (the text and the statements
were of GPL-3.0, and the text of the licence of the pair style was
missing).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

OURS = "LGPL-2.1-or-later"
LAMMPS = "GPL-2.0-only"
TAG = "SPDX-License-Identifier:"

# In two pieces, so that no line of this file is a copyright line.
_NOTICE_WORD = "Copy" + "right"

GPL_FILES = ("lammps/ML-TADAH/pair_tadah.cpp", "lammps/ML-TADAH/pair_tadah.h")
# What a file of GPL_FILES keeps of the header of LAMMPS: its title, the
# four lines of its notice, each whole, and the line of the author.
LAMMPS_HEADER = (
    "LAMMPS - Large-scale Atomic/Molecular Massively Parallel Simulator",
    _NOTICE_WORD + " (2003) Sandia Corporation.  Under the terms of Contract",
    "DE-AC04-94AL85000 with Sandia Corporation, the U.S. Government retains",
    "certain rights in this software.  This software is distributed under",
    "the GNU General Public License.",
    "Contributing author:",
)

_THIRD_PARTY = re.compile(
    r"(^|/)external/|^cmake/testing/(catch2/|Catch\.cmake$|CatchAddTests\.cmake$)")
# Snippets of other software among the files of Tadah!: the make file that
# Sphinx writes for a new project, and the tag of the site's statistics.
THIRD_PARTY_FILES = frozenset((
    "docs/Makefile",
    "docs/source/_static/js/ganalytics.js",
))
# Source files of Tadah! whose name does not show their kind, with their
# comment mark: a copy of the C++ template of the embedded blueprint.
NAMED_KINDS = {"core/blueprint/embed/cmake": "//"}
# The build file and the wrappers of the bundled annealing code.
TADAH_IN_THIRD_PARTY = frozenset("solvers/external/asa/" + name for name in (
    "CMakeLists.txt", "asa_build.c", "asa_pristine.c", "tadah_asa_config.h",
    "tadah_asa_hook.c", "tadah_asa_hook.h", "tadah_asa_pristine_config.h"))
# Third-party source files that came without a notice: a directory (with
# its "/") or a file.
NO_NOTICE = (
    "core/external/cmrc-master/",
    "core/external/toml11/.clusterfuzzlite/",
    "core/external/toml11/CMakeLists.txt",
    "core/external/toml11/cmake/",
    "core/external/toml11/tests/",
    "core/external/toml11/toml/color.hpp",
    "core/external/toml11/toml/macros.hpp",
    "core/external/toml11/toml/version.hpp",
) + tuple(sorted(THIRD_PARTY_FILES))
LICENCE_FILES = (
    "core/external/cmrc-master/LICENSE.txt",
    "core/external/toml11/LICENSE",
    "external/boost/libs/iostreams/LICENSE",
    "solvers/external/asa/ASA-LICENSE",
    "mlip/external/RapidXml/license.txt",
    "mlip/external/boost/libs/iostreams/LICENSE",
)

_SLASH_KINDS = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
                ".ipp", ".inl", ".js")
_HASH_KINDS = (".py", ".cmake", ".sh", ".bash", ".mk")
_BLOCK_KINDS = (".css",)
_TAG_LINE = re.compile(r"^\s*(//|#|/\*|\*)?\s*" + re.escape(TAG))
_NOTICE = re.compile(r"licen[sc]e|copyright|public domain", re.I)
_COPYRIGHT = re.compile(r"copyright\s*(\(c\)|©|\(?[0-9]{4})", re.I)
_LICENCE_NAME = re.compile(r"^(LICEN[SC]E|COPYING)(\.txt|\.md)?$", re.I)

LGPL_HEAD = ["GNU LESSER GENERAL PUBLIC LICENSE", "Version 2.1, February 1999"]
GPL_HEAD = ["GNU GENERAL PUBLIC LICENSE", "Version 2, June 1991"]


def comment_mark(rel):
    """The comment mark of the source file REL, or None for another file."""
    if rel in NAMED_KINDS:
        return NAMED_KINDS[rel]
    name = os.path.basename(rel)
    if name.endswith(".in"):
        name = name[:-3]
    if name in ("CMakeLists.txt", "Makefile"):
        return "#"
    kind = os.path.splitext(name)[1]
    if kind in _SLASH_KINDS:
        return "//"
    if kind in _HASH_KINDS:
        return "#"
    if kind in _BLOCK_KINDS:
        return "/*"
    return None


def licence_line(mark, licence):
    if mark == "/*":
        return "/* %s %s */" % (TAG, licence)
    return "%s %s %s" % (mark, TAG, licence)


def is_third_party(rel):
    return rel in THIRD_PARTY_FILES or (
        bool(_THIRD_PARTY.search(rel)) and rel not in TADAH_IN_THIRD_PARTY)


def read_lines(path):
    with open(path, "rb") as handle:
        return handle.read().decode("utf-8", "replace").splitlines()


def tadah_source_problems(rel, lines):
    """The problems of the source file REL of Tadah!."""
    licence = LAMMPS if rel in GPL_FILES else OURS
    want = licence_line(comment_mark(rel), licence)
    at = 1 if lines and lines[0].startswith("#!") else 0
    problems = []
    if len(lines) <= at or lines[at] != want:
        problems.append("%s:%d: the line is not '%s'" % (rel, at + 1, want))
    for number, line in enumerate(lines):
        if number != at and _TAG_LINE.match(line):
            problems.append("%s:%d: a second line with the SPDX tag"
                            % (rel, number + 1))
    if rel in GPL_FILES:
        for part in LAMMPS_HEADER:
            if not any(part in line for line in lines):
                problems.append("%s: the header of LAMMPS lacks '%s'"
                                % (rel, part))
    else:
        for number, line in enumerate(lines):
            if _COPYRIGHT.search(line):
                problems.append(
                    "%s:%d: a copyright line of its own (the holders are "
                    "named in README.md and docs/source/conf.py)"
                    % (rel, number + 1))
    return problems


def third_party_source_problems(rel, lines):
    """The problems of the third-party source file REL."""
    problems = []
    stamped = [number for number, line in enumerate(lines[:2])
               if _TAG_LINE.match(line)
               and line.split(TAG)[1].split()[:1] in ([OURS], [LAMMPS])]
    for number in stamped:
        problems.append("%s:%d: a third-party file with the licence line "
                        "of Tadah!" % (rel, number + 1))
    without = any(rel == entry or (entry.endswith("/")
                                   and rel.startswith(entry))
                  for entry in NO_NOTICE)
    if not without and not any(_NOTICE.search(line)
                               for number, line in enumerate(lines)
                               if number not in stamped):
        problems.append("%s: a third-party file without a notice of its "
                        "own (licence, license, copyright, public domain)"
                        % rel)
    return problems


def head_of(path):
    """The first two lines of PATH that hold text, without their margins."""
    return [line.strip() for line in read_lines(path) if line.strip()][:2]


def statement_problems(root, paths):
    """The problems of the licence texts and of the files that state the
    licence."""
    problems = []

    def text_of(rel):
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            problems.append("%s: the file is missing" % rel)
            return None
        return "\n".join(read_lines(path))

    def names(rel, text, *parts):
        for part in parts:
            if part not in text:
                problems.append("%s: does not hold '%s'" % (rel, part))

    for rel, head, what in (
            ("LICENSE", LGPL_HEAD, "GNU Lesser General Public License, "
             "version 2.1"),
            ("LICENSE.GPL-2.0", GPL_HEAD, "GNU General Public License, "
             "version 2")):
        if text_of(rel) is not None and head_of(
                os.path.join(root, rel)) != head:
            problems.append("%s: is not the text of the %s" % (rel, what))
    for rel in paths:
        if (rel not in ("LICENSE", "LICENSE.GPL-2.0")
                and _LICENCE_NAME.match(os.path.basename(rel))
                and not is_third_party(rel)
                and os.path.isfile(os.path.join(root, rel))
                and os.path.isfile(os.path.join(root, "LICENSE"))):
            with open(os.path.join(root, rel), "rb") as one, \
                    open(os.path.join(root, "LICENSE"), "rb") as two:
                if one.read() != two.read():
                    problems.append("%s: a licence file of Tadah! that is "
                                    "not a copy of LICENSE" % rel)
    for rel in LICENCE_FILES:
        if not os.path.isfile(os.path.join(root, rel)):
            problems.append("%s: the licence file of a third-party "
                            "directory is missing" % rel)

    text = text_of("CITATION.cff")
    if text is not None:
        stated = re.findall(r"^license:\s*(.*?)\s*$", text, re.M)
        if stated != [OURS]:
            problems.append("CITATION.cff: license is %s, not %s"
                            % (", ".join(stated) or "not stated", OURS))

    readme = text_of("README.md")
    notice = None
    if readme is not None:
        names("README.md", readme,
              "license-" + OURS.replace("-", "--") + "-", OURS, LAMMPS,
              "(LICENSE)", "(LICENSE.GPL-2.0)")
        found = [line.strip() for line in readme.splitlines()
                 if _COPYRIGHT.search(line)]
        if len(found) != 1:
            problems.append("README.md: %d copyright lines, not one"
                            % len(found))
        else:
            notice = re.match("^" + _NOTICE_WORD + r" \(C\) (\S+) (.+?)\.?$",
                              found[0])
            if not notice:
                problems.append("README.md: the copyright line is not '"
                                + _NOTICE_WORD + " (C) <years> <holders>'")
    conf = text_of("docs/source/conf.py")
    if conf is not None:
        stated = re.findall(r"^copyright = '([^,']+), ([^']+)'$", conf, re.M)
        if len(stated) != 1:
            problems.append("docs/source/conf.py: no single line "
                            "copyright = '<years>, <holders>'")
        elif notice and stated[0] != notice.groups():
            problems.append(
                "docs/source/conf.py: copyright is '%s, %s', and README.md "
                "has '%s %s'" % (stated[0] + notice.groups()))

    page = text_of("docs/source/LICENSE.rst")
    if page is not None:
        names("docs/source/LICENSE.rst", page, OURS, LAMMPS)
        included = re.findall(r"^\.\. literalinclude:: (\S+)\s*$", page, re.M)
        for rel in ("../../LICENSE", "../../LICENSE.GPL-2.0"):
            if rel not in included:
                problems.append("docs/source/LICENSE.rst: does not include "
                                "%s" % rel)
    package = text_of("export/package/README.md")
    if package is not None:
        names("export/package/README.md", package, OURS, LAMMPS,
              "(LICENSE)", "(LICENSE.GPL-2.0)")
    manifest = text_of("export/manifest")
    if manifest is not None:
        entries = [line.split()[0] for line in manifest.splitlines()
                   if line.split()]
        for rel in ("LICENSE", "LICENSE.GPL-2.0"):
            if rel not in entries:
                problems.append("export/manifest: no entry %s" % rel)
    return problems


def problems_of(root, paths):
    """Every problem of the tree ROOT, whose files are PATHS, and the
    numbers of source files of Tadah! and of third parties read."""
    problems = []
    ours = theirs = 0
    for rel in paths:
        path = os.path.join(root, rel)
        if (comment_mark(rel) is None or not os.path.isfile(path)
                or os.path.islink(path)):
            continue
        lines = read_lines(path)
        if is_third_party(rel):
            theirs += 1
            problems += third_party_source_problems(rel, lines)
        else:
            ours += 1
            problems += tadah_source_problems(rel, lines)
    for rel in GPL_FILES:
        if rel not in paths:
            problems.append("%s: the file is missing" % rel)
    return problems + statement_problems(root, paths), ours, theirs


def files_of(root, git):
    """The paths, relative to ROOT, of the files git tracks there, or None
    when ROOT is not the top of a git work tree."""
    try:
        top = subprocess.run([git, "-C", root, "rev-parse", "--show-toplevel"],
                             capture_output=True, text=True)
    except OSError:
        return None
    if (top.returncode != 0 or os.path.realpath(top.stdout.strip())
            != os.path.realpath(root)):
        return None
    out = subprocess.run(
        [git, "-c", "core.quotepath=off", "-C", root, "ls-files", "-z"],
        capture_output=True, check=True)
    return sorted({p.decode("utf-8", "replace")
                   for p in out.stdout.split(b"\0") if p})


# --------------------------------------------------------------------------
# The self-test
# --------------------------------------------------------------------------
_HOLDERS = "A. Author and B. Author"


def _clean_tree():
    """The files of a tree that passes: path -> text."""
    ours = licence_line("//", OURS) + "\n"
    hash_ours = licence_line("#", OURS) + "\n"
    block_ours = licence_line("/*", OURS) + "\n"
    lammps_header = ("/* " + "\n   ".join(LAMMPS_HEADER[:5]) + "\n*/\n/* "
                     + LAMMPS_HEADER[5] + " A. Author */\n")
    tree = {
        "LICENSE": "   " + LGPL_HEAD[0] + "\n      " + LGPL_HEAD[1] + "\n\ntext\n",
        "LICENSE.GPL-2.0": "  " + GPL_HEAD[0] + "\n   " + GPL_HEAD[1] + "\n\ntext\n",
        "CITATION.cff": "title: x\nlicense: " + OURS + "\n",
        "README.md": ("[![license](https://example.org/badge/license-"
                      + OURS.replace("-", "--") + "-blue.svg)](LICENSE)\n\n"
                      "## Licence\n\n" + _NOTICE_WORD + " (C) 2001–2002 "
                      + _HOLDERS + "\n\n" + OURS + ", [LICENSE](LICENSE); the "
                      "pair style " + LAMMPS
                      + ", [LICENSE.GPL-2.0](LICENSE.GPL-2.0).\n"),
        "docs/source/conf.py": (hash_ours + "project = 'x'\ncopyright = "
                                "'2001–2002, " + _HOLDERS + "'\n"),
        "docs/source/LICENSE.rst": (
            "Licence\n=======\n\n" + OURS + " and " + LAMMPS + ".\n\n"
            ".. literalinclude:: ../../LICENSE\n   :language: text\n\n"
            ".. literalinclude:: ../../LICENSE.GPL-2.0\n   :language: text\n"),
        "docs/source/page.rst": "Page\n====\n",
        "docs/source/_static/tables.css": block_ours + "p { margin: 0; }\n",
        "docs/source/_static/js/ganalytics.js": "window.x = [];\n",
        "docs/Makefile": "# A make file that Sphinx wrote.\nhelp:\n",
        "export/package/README.md": (
            OURS + ", [LICENSE](LICENSE); " + LAMMPS
            + ", [LICENSE.GPL-2.0](LICENSE.GPL-2.0).\n"),
        "export/manifest": "# The package.\nLICENSE\nLICENSE.GPL-2.0\n",
        "CMakeLists.txt": hash_ours + "project(x)\n",
        "cmake/x.cmake": hash_ours + "set(x 1)\n",
        "cmake/x.cmake.in": hash_ours + "set(x @X@)\n",
        "core/src/a.cpp": ours + "int a() { return 1; }\n",
        "core/include/a.h": ours + "#pragma once\n",
        "core/blueprint/a.hpp.in": ours + "#pragma once\n",
        "core/blueprint/a.toml": "[a]\n",
        "core/blueprint/embed/cmake": ours + "const char b[] = \"\";\n",
        "tools/run.py": "#!/usr/bin/env python3\n" + hash_ours + "print(1)\n",
        "tools/run.sh": "#!/bin/sh\n" + hash_ours + "true\n",
        "lammps/tests/mpi/run.in": "units metal\n",
        GPL_FILES[0]: licence_line("//", LAMMPS) + "\n" + lammps_header,
        GPL_FILES[1]: licence_line("//", LAMMPS) + "\n" + lammps_header,
        "solvers/external/asa/asa.c": "/* ASA, " + _NOTICE_WORD.lower()
                                  + " its author. */\n",
        "solvers/external/asa/asa_build.c": ours + '#include "asa.c"\n',
        "cmake/testing/Catch.cmake": "# Distributed under a License.\n",
        "cmake/testing/catch2/catch.hpp": (
            licence_line("//", "BSL-1.0") + "\n"),
        "core/external/toml11/toml.hpp": "// The MIT License (MIT)\n",
        "core/external/toml11/toml/color.hpp": "#pragma once\n",
        "core/external/toml11/tests/t.cpp": "int main() {}\n",
        "external/new/n.md": "No source file.\n",
    }
    for rel in LICENCE_FILES:
        tree[rel] = "The licence of a third party.\n"
    return tree


def _breaks():
    """(what is broken, {path: new text, or None to remove}, the lines)
    and, in a fourth place, {path: text} of files that git does not
    track."""
    ours = licence_line("//", OURS)
    clean = _clean_tree()
    notice = _NOTICE_WORD + " (C) 2001–2002 " + _HOLDERS
    return [
        ("a source without the line",
         {"core/src/a.cpp": "int a() { return 1; }\n"},
         ["core/src/a.cpp:1: the line is not '" + ours + "'"]),
        ("an empty source", {"core/include/a.h": ""},
         ["core/include/a.h:1: the line is not '" + ours + "'"]),
        ("the line of another licence",
         {"core/src/a.cpp": licence_line("//", "GPL-3.0-only") + "\n"},
         ["core/src/a.cpp:1: the line is not '" + ours + "'"]),
        ("the line below the first",
         {"core/src/a.cpp": "// A file.\n" + ours + "\n"},
         ["core/src/a.cpp:1: the line is not '" + ours + "'",
          "core/src/a.cpp:2: a second line with the SPDX tag"]),
        ("a #! line and no line after it",
         {"tools/run.sh": "#!/bin/sh\ntrue\n"},
         ["tools/run.sh:2: the line is not '" + licence_line("#", OURS)
          + "'"]),
        ("the comment mark of another language",
         {"cmake/x.cmake.in": ours + "\n"},
         ["cmake/x.cmake.in:1: the line is not '"
          + licence_line("#", OURS) + "'"]),
        ("two lines",
         {"core/src/a.cpp": ours + "\n" + " * " + TAG + " MIT\n"},
         ["core/src/a.cpp:2: a second line with the SPDX tag"]),
        ("a copyright line in a source",
         {"core/src/a.cpp": ours + "\n// " + _NOTICE_WORD + " 2020 A. Author\n"},
         ["core/src/a.cpp:2: a copyright line of its own (the holders are "
          "named in README.md and docs/source/conf.py)"]),
        ("a new source file that git tracks",
         {"md/src/new.cxx": "int n;\n"},
         ["md/src/new.cxx:1: the line is not '" + ours + "'"]),
        # Without the rule that only tracked files are read: a line for
        # each of the four source files and for the licence file below.
        ("files in the tree that git does not track: downloaded sources, "
         "a build directory, a file not yet added", {}, [],
         {"sources/lammps/src/pair.cpp": "int p;\n",
          "sources/lammps.sha256": "0\n",
          "sources/lammps/LICENSE": clean["LICENSE.GPL-2.0"],
          "objects/CMakeCache.txt": "\n",
          "objects/generated.cpp": "int g;\n",
          "objects/_deps/dlib/CMakeLists.txt": "project(dlib)\n",
          "core/src/scratch.cpp": "int s;\n"}),
        ("a style sheet without the line",
         {"docs/source/_static/tables.css": "p { margin: 0; }\n"},
         ["docs/source/_static/tables.css:1: the line is not '"
          + licence_line("/*", OURS) + "'"]),
        ("a style sheet with the comment mark of another language",
         {"docs/source/_static/tables.css": ours + "\n"},
         ["docs/source/_static/tables.css:1: the line is not '"
          + licence_line("/*", OURS) + "'"]),
        ("a script and a make file of Tadah! without the line",
         {"docs/source/_static/js/menu.js": "window.m = 1;\n",
          "tools/Makefile": "all:\n", "tools/rules.mk": "all:\n"},
         ["docs/source/_static/js/menu.js:1: the line is not '" + ours + "'",
          "tools/Makefile:1: the line is not '" + licence_line("#", OURS)
          + "'",
          "tools/rules.mk:1: the line is not '" + licence_line("#", OURS)
          + "'"]),
        ("the file whose name does not show its kind without the line",
         {"core/blueprint/embed/cmake": "const char b[] = \"\";\n"},
         ["core/blueprint/embed/cmake:1: the line is not '" + ours + "'"]),
        ("a snippet of other software with the line of Tadah!",
         {"docs/Makefile": licence_line("#", OURS) + "\nhelp:\n"},
         ["docs/Makefile:1: a third-party file with the licence line of "
          "Tadah!"]),
        ("a file of Tadah! in a third-party directory without the line",
         {"solvers/external/asa/asa_build.c": '#include "asa.c"\n'},
         ["solvers/external/asa/asa_build.c:1: the line is not '" + ours + "'"]),
        ("the pair style under the licence of the rest",
         {GPL_FILES[0]: clean[GPL_FILES[0]].replace(LAMMPS, OURS)},
         [GPL_FILES[0] + ":1: the line is not '"
          + licence_line("//", LAMMPS) + "'"]),
        ("the pair style without the header of LAMMPS",
         {GPL_FILES[1]: licence_line("//", LAMMPS) + "\n"},
         [GPL_FILES[1] + ": the header of LAMMPS lacks '%s'" % part
          for part in LAMMPS_HEADER]),
        ("a corrupted word in the header of LAMMPS",
         {GPL_FILES[0]: clean[GPL_FILES[0]].replace("retains", "rgrid_2bins")},
         [GPL_FILES[0] + ": the header of LAMMPS lacks '" + LAMMPS_HEADER[2]
          + "'"]),
        ("a line of the header of LAMMPS broken in two",
         {GPL_FILES[1]: clean[GPL_FILES[1]].replace(
             "Sandia Corporation, the", "Sandia Corporation,\n   the")},
         [GPL_FILES[1] + ": the header of LAMMPS lacks '" + LAMMPS_HEADER[2]
          + "'"]),
        ("the pair style removed", {GPL_FILES[1]: None},
         [GPL_FILES[1] + ": the file is missing"]),
        ("a third-party file with the line of Tadah!",
         {"core/external/toml11/toml.hpp": ours + "\n// The MIT License\n"},
         ["core/external/toml11/toml.hpp:1: a third-party file with the "
          "licence line of Tadah!"]),
        ("a third-party file that lost its notice",
         {"solvers/external/asa/asa.c": "/* ASA. */\n"},
         ["solvers/external/asa/asa.c: a third-party file without a notice of "
          "its own (licence, license, copyright, public domain)"]),
        ("a third-party file whose notice the line of Tadah! replaced",
         {"cmake/testing/catch2/catch.hpp": ours + "\n"},
         ["cmake/testing/catch2/catch.hpp:1: a third-party file with the "
          "licence line of Tadah!",
          "cmake/testing/catch2/catch.hpp: a third-party file without a "
          "notice of its own (licence, license, copyright, public domain)"]),
        ("a new third-party file without a notice",
         {"external/new/n.hpp": "#pragma once\n"},
         ["external/new/n.hpp: a third-party file without a notice of its "
          "own (licence, license, copyright, public domain)"]),
        ("a third-party licence file removed",
         {"core/external/toml11/LICENSE": None},
         ["core/external/toml11/LICENSE: the licence file of a third-party "
          "directory is missing"]),
        ("another text in LICENSE",
         {"LICENSE": clean["LICENSE.GPL-2.0"]},
         ["LICENSE: is not the text of the GNU Lesser General Public "
          "License, version 2.1"]),
        ("no text of the licence of the pair style",
         {"LICENSE.GPL-2.0": None},
         ["LICENSE.GPL-2.0: the file is missing"]),
        ("a module with another licence text",
         {"core/LICENSE": clean["LICENSE.GPL-2.0"]},
         ["core/LICENSE: a licence file of Tadah! that is not a copy of "
          "LICENSE"]),
        ("the citation file with another licence",
         {"CITATION.cff": "title: x\nlicense: GPL-3.0-only\n"},
         ["CITATION.cff: license is GPL-3.0-only, not " + OURS]),
        ("the README without the licence of the pair style",
         {"README.md": clean["README.md"].replace(LAMMPS, "another")},
         ["README.md: does not hold '" + LAMMPS + "'"]),
        ("the README with the badge of another licence",
         {"README.md": clean["README.md"].replace("--", "-")},
         ["README.md: does not hold 'license-"
          + OURS.replace("-", "--") + "-'"]),
        ("the README with two copyright lines",
         {"README.md": clean["README.md"] + "\n" + notice + "\n"},
         ["README.md: 2 copyright lines, not one"]),
        ("the documentation with other holders",
         {"docs/source/conf.py": clean["docs/source/conf.py"].replace(
             " and B. Author", "")},
         ["docs/source/conf.py: copyright is '2001–2002, A. Author', and "
          "README.md has '2001–2002 " + _HOLDERS + "'"]),
        ("the licence page without the second text",
         {"docs/source/LICENSE.rst": clean["docs/source/LICENSE.rst"].replace(
             ".. literalinclude:: ../../LICENSE.GPL-2.0\n", "")},
         ["docs/source/LICENSE.rst: does not include "
          "../../LICENSE.GPL-2.0"]),
        ("the package without the second text",
         {"export/manifest": "LICENSE\n",
          "export/package/README.md": OURS + ", [LICENSE](LICENSE).\n"},
         ["export/package/README.md: does not hold '" + LAMMPS + "'",
          "export/package/README.md: does not hold '(LICENSE.GPL-2.0)'",
          "export/manifest: no entry LICENSE.GPL-2.0"]),
    ]


def _write_tree(root, git, tree, untracked):
    """Make the files of ROOT, a git repository, those of TREE, all
    tracked, and then write UNTRACKED there."""
    for name in os.listdir(root):
        if name != ".git":
            path = os.path.join(root, name)
            if os.path.isdir(path):
                shutil.rmtree(path)
            else:
                os.remove(path)
    for files in (tree, untracked):
        for rel, text in files.items():
            path = os.path.join(root, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8", newline="") as handle:
                handle.write(text)
        if files is tree:
            subprocess.run([git, "-C", root, "add", "-A", "-f"], check=True)


def self_test(scratch, git):
    bad = 0
    scratch = os.path.abspath(scratch)
    root = os.path.join(scratch, "tree")
    plain = os.path.join(scratch, "no_git")
    for folder in (root, plain):
        shutil.rmtree(folder, ignore_errors=True)
        os.makedirs(folder)
    try:
        subprocess.run([git, "-C", root, "init", "-q"], check=True)
    except OSError:
        print("self-test: %s does not run: not checked" % git)
        return 77
    if files_of(plain, git) is not None:
        bad += 1
        print("self-test: a directory that is no git work tree has files")
    cases = [("a tree that passes", {}, [])] + _breaks()
    for what, changes, expected, *rest in cases:
        tree = _clean_tree()
        for rel, text in changes.items():
            if text is None:
                del tree[rel]
            else:
                tree[rel] = text
        _write_tree(root, git, tree, rest[0] if rest else {})
        found, _, _ = problems_of(root, files_of(root, git))
        if sorted(found) != sorted(expected):
            bad += 1
            print("self-test: %s: expected %r, got %r"
                  % (what, sorted(expected), sorted(found)))
    for folder in (root, plain):
        shutil.rmtree(folder, ignore_errors=True)
    print("self-test: %d of %d cases gave other lines than theirs"
          % (bad, len(cases) + 1))
    return 1 if bad else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--source")
    parser.add_argument("--git", default="git")
    parser.add_argument("--self-test", metavar="DIR")
    args = parser.parse_args()
    if args.self_test:
        return self_test(args.self_test, args.git)
    if not args.source:
        parser.error("--source DIR or --self-test DIR is required")
    root = os.path.abspath(args.source)
    paths = files_of(root, args.git)
    if paths is None:
        print("%s is not the top of a git work tree (asked of %s): the files "
              "of the repository cannot be told from the others there; not "
              "checked" % (root, args.git))
        return 77
    problems, ours, theirs = problems_of(root, paths)
    for problem in problems:
        print(problem)
    print("%d problems in %d source files of Tadah!, %d third-party source "
          "files and the statements of the licence (the files git tracks "
          "under %s)" % (len(problems), ours, theirs, root))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
