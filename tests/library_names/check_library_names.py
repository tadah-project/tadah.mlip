#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No file of the repository names the two libraries the build dropped.

    check_library_names.py --source DIR [--git GIT]

Tadah! builds neither the nonlinear least-squares library it once fetched
nor the linear-algebra template library that came
with it, and no file names them: not the build, the documentation, the
changelog, the messages, the comments or the tests. The names are spelled
here in pieces (NAMES), so that this file does not name them either.

The files: with GIT, when DIR is the top of a git work tree, those git
tracks or would track (git ls-files --cached --others --exclude-standard),
so that ignored files are not read; otherwise every file under DIR. Of
these, none in a build tree inside DIR: a directory .git or _deps, one
whose name starts with build or cmake-build-, or one that holds
CMakeCache.txt (what a build generated and downloaded there). A file that
holds a NUL byte is binary and is not read; the path of every file is read
as well. The history of git is not read.

A word names a library when it is one of NAMES, in any case and with an
optional "lib" in front. Words are the runs of letters, split where a
lower-case letter is followed by an upper-case one ("FooBar": "Foo",
"Bar"), so that digits, "_", "::", "/" and the like end a word. A run
followed by "-" and a lower-case letter is the first half of a compound
word and names no library when it is the second name: that is the physics
prefix ("eigen-energy" in the output of DFT codes). Words of which a name is
only a part ("eigenvalue", "forceResidual") name none.

Before the change: fails, listing every line that names either library in
the build files, the sources, the tests, the documentation and the
changelog, and the paths of the files named after them.
"""
import argparse
import os
import re
import subprocess
import sys

# The two names, written in pieces.
NAMES = ("ce" "res", "ei" "gen")
_PHYSICS_PREFIX = NAMES[1]

_RUN = re.compile(r"[A-Za-z]+")
_WORD = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+")
_SKIP_DIR = re.compile(r"^(\.git|_deps|build.*|cmake-build-.*)$")


def names_in(text):
    """The words of TEXT that name a library, in order."""
    found = []
    for run in _RUN.finditer(text):
        after = text[run.end():run.end() + 2]
        compound = len(after) == 2 and after[0] == "-" and after[1].islower()
        words = _WORD.findall(run.group())
        for i, word in enumerate(words):
            low = word.lower()
            if low.startswith("lib"):
                low = low[3:] if low[3:] in NAMES else low
            if low not in NAMES:
                continue
            if (low == _PHYSICS_PREFIX and compound
                    and i == len(words) - 1):
                continue
            found.append(word)
    return found


def self_test():
    """The rule on lines that name a library and on lines that do not."""
    c, e = NAMES
    named = [c.capitalize() + " Solver", c.upper() + "_LM",
             "TADAH_ENABLE_" + c.upper(), "lib" + c + ".so",
             c + "-solver-2.2.0.tar.gz", "#include <" + c + "/" + c + ".h>",
             e.capitalize() + "::MatrixXd", e.capitalize() + "3::"
             + e.capitalize(), "lib" + e + "3-dev", e.upper() + "_MAX_ALIGN",
             "is_" + e + "_matrix", e.capitalize() + "Base",
             c.capitalize() + "Solver", e + "-3.4.0", e.capitalize() + ".",
             "(" + c + ")"]
    unnamed = ["eigenvalue", "Eigenvalues of the Hessian", "eigenvector",
               "eigen-energy convergence tolerance", "forceResidual",
               "pieceResult", "symmetric_eigenvalues", "a ceresin wax", ""]
    bad = [line for line in named if not names_in(line)]
    bad += [line for line in unnamed if names_in(line)]
    for line in bad:
        print("check_library_names.py: the rule misreads %r" % line)
    return not bad


def outside_build_trees(root, paths):
    """PATHS (relative to ROOT) less those inside a build tree."""
    skipped = {}

    def skip(folder):
        if folder not in skipped:
            name = os.path.basename(folder)
            skipped[folder] = bool(folder) and (
                bool(_SKIP_DIR.match(name))
                or os.path.isfile(os.path.join(root, folder, "CMakeCache.txt"))
                or skip(os.path.dirname(folder)))
        return skipped[folder]

    return [p for p in paths if not skip(os.path.dirname(p))]


def files_of(root, git):
    """The paths, relative to ROOT, of the files to read."""
    if git:
        top = subprocess.run([git, "-C", root, "rev-parse", "--show-toplevel"],
                             capture_output=True, text=True)
        if (top.returncode == 0 and os.path.realpath(top.stdout.strip())
                == os.path.realpath(root)):
            out = subprocess.run(
                [git, "-c", "core.quotepath=off", "-C", root, "ls-files",
                 "-z", "--cached", "--others", "--exclude-standard"],
                capture_output=True, check=True)
            names = [p.decode("utf-8", "replace")
                     for p in out.stdout.split(b"\0") if p]
            return (outside_build_trees(root, sorted(set(names))),
                    "the files git tracks or would track")
    paths = []
    for here, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not _SKIP_DIR.match(d))
        for name in files:
            paths.append(os.path.relpath(os.path.join(here, name), root))
    return outside_build_trees(root, sorted(paths)), "every file under the root"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--source", required=True)
    parser.add_argument("--git", default="")
    args = parser.parse_args()
    if not self_test():
        return 1
    root = os.path.abspath(args.source)
    paths, which = files_of(root, args.git)
    hits = 0
    read = 0
    for rel in paths:
        path = os.path.join(root, rel)
        if names_in(rel):
            print("%s: the path names %s" % (rel, ", ".join(names_in(rel))))
            hits += 1
        if not os.path.isfile(path) or os.path.islink(path):
            continue
        with open(path, "rb") as handle:
            data = handle.read()
        if b"\0" in data:
            continue
        read += 1
        text = data.decode("utf-8", "replace")
        if not any(name in text.lower() for name in NAMES):
            continue
        for number, line in enumerate(text.splitlines(), 1):
            if names_in(line):
                print("%s:%d: %s" % (rel, number, line.strip()[:160]))
                hits += 1
    print("%d lines of %d files (%s under %s) name a library the build "
          "dropped" % (hits, read, which, root))
    return 1 if hits else 0


if __name__ == "__main__":
    sys.exit(main())
