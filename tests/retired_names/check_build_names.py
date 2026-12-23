#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No file of the repository uses a retired build name.

    check_build_names.py --source DIR [--git GIT]

The build options, the compile definitions, the library and the
diagnostic variables of the optional module of nested fitting have the
names TADAH_ENABLE_SOLVERS, TADAH_SOLVERS_MPI (and
TADAH_SOLVERS_MPI_SKIP_LIB_CHECK), libtadah.solvers and TADAH_SOLVERS_*,
and the build of the pages takes --solvers-source. A file that names one of
the retired names (RETIRED) uses a name that nothing defines: an #ifdef or
an if() of CMake on it is false in every build, and its code is left out
without a message. The configure step refuses the retired options
(cmake/TadahRepository.cmake), and the test of that refusal and the
CHANGELOG name them: those files (ALLOWED) are not read.

The files: with GIT, when DIR is the top of a git work tree, those git
tracks or would track (git ls-files --cached --others --exclude-standard);
otherwise every file under DIR. Of these, none in a build tree inside DIR:
a directory .git or _deps, or one whose name starts with build or
cmake-build-. A file that holds a NUL byte is binary and is not read.

Before the change: fails, listing the lines of the build files, the
sources, the tests and the pages that use the names of the options, the
diagnostic variables and the option of the build of the pages.
"""
import argparse
import os
import re
import subprocess
import sys

# The retired names, written in pieces so that this file names none.
RETIRED = re.compile(
    "TADAH_" "ENABLE_NFP"
    "|TADAH_" "HPO_MPI"
    "|TADAH_" "HPO_(?:BENCH|STAGE_WARN_MS|DEBUG_WRITER|TEST_[A-Z_]+|"
    "SOURCE_DIR)"
    "|--" "hpo-source"
    "|lib" r"tadah\.hpo")

# The files that name them on purpose: the refusal, its test and the
# CHANGELOG.
ALLOWED = ("CHANGELOG.md", "cmake/TadahRepository.cmake",
           "tests/default_build/check_default_build.py")

_SKIP_DIR = re.compile(r"^(\.git|_deps|build.*|cmake-build-.*)$")


def self_test():
    """The rule on lines that use a retired name and on lines that do not."""
    named = ["#ifdef TADAH_" "ENABLE_NFP", "if(TADAH_" "HPO_MPI)",
             "-DTADAH_" "HPO_MPI_SKIP_LIB_CHECK=ON",
             'getenv("TADAH_' 'HPO_BENCH")', "TADAH_" "HPO_TEST_IO_FAULT=x",
             "$TADAH_" "HPO_SOURCE_DIR", "--" "hpo-source DIR",
             "lib" "tadah.hpo.so"]
    unnamed = ["#ifdef TADAH_ENABLE_SOLVERS", "if(TADAH_SOLVERS_MPI)",
               "TADAH_SOLVERS_BENCH", "TADAH_HPO_TA_DATA_DIR",
               "--solvers-source DIR", "libtadah.solvers.so", "tadah.hpo",
               "TADAH_HPO_TESTS_RHO_GATE_FIXTURES_H", ""]
    bad = [line for line in named if not RETIRED.search(line)]
    bad += [line for line in unnamed if RETIRED.search(line)]
    for line in bad:
        print("check_build_names.py: the rule misreads %r" % line)
    return not bad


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
            names = sorted(set(p.decode("utf-8", "replace")
                               for p in out.stdout.split(b"\0") if p))
            return [p for p in names
                    if not any(_SKIP_DIR.match(d)
                               for d in p.split("/")[:-1])]
    paths = []
    for here, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not _SKIP_DIR.match(d))
        for name in files:
            paths.append(os.path.relpath(os.path.join(here, name), root)
                         .replace(os.sep, "/"))
    return sorted(paths)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--source", required=True)
    parser.add_argument("--git", default="")
    args = parser.parse_args()
    if not self_test():
        return 1
    root = os.path.abspath(args.source)
    hits = 0
    read = 0
    for path in files_of(root, args.git):
        if path in ALLOWED:
            continue
        full = os.path.join(root, path)
        if not os.path.isfile(full):
            continue
        with open(full, "rb") as f:
            data = f.read()
        if b"\0" in data:
            continue
        read += 1
        for number, line in enumerate(
                data.decode("utf-8", "replace").splitlines(), 1):
            if RETIRED.search(line):
                hits += 1
                print("%s:%d: %s" % (path, number, line.strip()[:160]))
    if hits:
        print("%d line(s) use a retired build name (of %d files read)"
              % (hits, read))
        return 1
    print("no retired build name in %d files" % read)
    return 0


if __name__ == "__main__":
    sys.exit(main())
