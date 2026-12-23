#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Every potential file of the tree begins with the format line.

    check_potential_format.py <source directory>
    check_potential_format.py --self-test <scratch directory>

A potential file is a file of data (not a source, a page or a table of the
repository: CODE_SUFFIXES) with a key line WEIGHTS, the line by which every
reader knows a potential. Its first line must be the format line,
POTENTIAL_FORMAT 1, which every potential that tadah writes begins with.
The files of EARLIER are potentials of an earlier release, without the
line on purpose: the inputs of the tests of `tadah upgrade` and of the
tests of the loads of such a potential. The files of OTHER_PROGRAM are in
the format of another program, which Tadah! does not read. The files of
CONFIGURATIONS are read as a training configuration, not loaded as a
potential: their FIXINDEX, FIXWEIGHT and OALGO lines, which the format
moves into the training record, are what their tests read. A potential
file without the line is reported, `<path>: <first line>`, and the status
is 1; an entry of these sets that names no potential file without the
line is reported too.
The directories .git, those of the build trees and caches that .gitignore
names (BUILD_DIRECTORIES) and every build directory (one with
CMakeCache.txt) are not read. --self-test checks the rules on a throw-away
tree.
"""

import fnmatch
import os
import shutil
import sys

FORMAT_LINE = ["POTENTIAL_FORMAT", "1"]

# Sources, pages and tables of the repository: a WEIGHTS line in them is
# the text of a potential, not a potential file.
CODE_SUFFIXES = {
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".ipp", ".inl",
    ".py", ".cmake", ".in", ".sh", ".bash", ".js", ".css", ".toml", ".json",
    ".yml", ".yaml", ".rst", ".md", ".txt", ".html",
}

# The directories of build trees and caches in .gitignore: what a build or
# a compiler cache writes there is no file of the source. A list, not git,
# so that a release archive is read the same way.
BUILD_DIRECTORIES = ("build", "build_*", "cmake-build-*", "_build", "out",
                     ".cache")

# Potential files of an earlier release, kept as that release wrote them.
EARLIER = {
    # The inputs of the tests of tadah upgrade (tests/test_potential_upgrade.cpp)
    # and of the refusal of a potential of tadah 1.5.0 by its readers.
    "lammps/tests/tests_data/pots/ta_blip_1.5.0.tadah",
    "lammps/tests/tests_data/pots/ta_ream_knot5.tadah",
    # Fits of tadah 1.5.0 and what it predicted with them, which the readers
    # refuse and the files that tadah upgrade writes from them reproduce
    # (mlip/tests/test_retired_keys_fit.cpp, test_joined_knot_potential.cpp).
    "mlip/tests/tests_data/potentials_1_5/ta_blip_1.5.0.tadah",
    "mlip/tests/tests_data/potentials_1_5/joined_knot/pot_2b_1.5.0.tadah",
    "mlip/tests/tests_data/potentials_1_5/joined_knot/pot_mb_1.5.0.tadah",
    "mlip/tests/tests_data/potentials_1_5/wdbfile_auto/pot_1.5.0.tadah",
    # The published potentials as they were published before the format
    # line (tests/test_tadah_cli_exit_status.cpp, [published]).
    "tests/earlier_published/Tadah.Kr1",
    "tests/earlier_published/Tadah.Kr2",
    "tests/earlier_published/tadah.n2",
}

# The DM_REAM seed of the target files of HPO's tests (target_files/
# dm_ream_embf0.hpo), read as their training configuration: its FIXINDEX
# and FIXWEIGHT lines pin every weight. The frozen corpora hold copies.
CONFIGURATIONS = {
    "solvers/tests/data/ta/ta2_refit_seed.tadah",
    "solvers/tests/data/nfptarget_corpus/trees/solvers-data/ta/ta2_refit_seed.tadah",
    "solvers/tests/data/nested_fit_corpus/trees/solvers-data/ta/ta2_refit_seed.tadah",
}

# Potentials in the format of the program Ta-dah!, which the page "Trained
# MLIPs" offers and Tadah! refuses (tests/test_published_potentials.cpp).
OTHER_PROGRAM = {
    "docs/source/mlips/ta-dah.kr1",
    "docs/source/mlips/ta-dah.kr2",
}


def is_read(top, name):
    """Whether the walk enters the directory `name` of the directory `top`."""
    return not (name == ".git"
                or any(fnmatch.fnmatchcase(name, pattern)
                       for pattern in BUILD_DIRECTORIES)
                or os.path.exists(os.path.join(top, name, "CMakeCache.txt")))


def data_files(root):
    """The paths, relative to `root` with '/', of the files of the tree
    that are not sources, pages or tables (CODE_SUFFIXES)."""
    for top, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if is_read(top, d))
        for name in sorted(files):
            if os.path.splitext(name)[1].lower() in CODE_SUFFIXES:
                continue
            if name == "CMakeLists.txt":
                continue
            path = os.path.join(top, name)
            yield os.path.relpath(path, root).replace(os.sep, "/")


def lines_of(path):
    """The lines of the text file `path`, or None for a file that is not
    text."""
    try:
        with open(path, encoding="utf-8") as f:
            return f.read().splitlines()
    except (UnicodeDecodeError, OSError):
        return None


def is_potential(lines):
    return any(line.split()[:1] and line.split()[0].upper() == "WEIGHTS"
               for line in lines)


def problems(root):
    found = []
    without = set()
    for rel in data_files(root):
        lines = lines_of(os.path.join(root, rel))
        if lines is None or not is_potential(lines):
            continue
        first = lines[0] if lines else ""
        if first.split() == FORMAT_LINE:
            continue
        without.add(rel)
        if rel not in EARLIER | OTHER_PROGRAM | CONFIGURATIONS:
            found.append(f"{rel}: the first line is {first.strip()!r}, "
                         "not POTENTIAL_FORMAT 1")
    for name, listed in (("EARLIER", EARLIER),
                         ("OTHER_PROGRAM", OTHER_PROGRAM),
                         ("CONFIGURATIONS", CONFIGURATIONS)):
        for rel in sorted(listed - without):
            found.append(f"{rel}: listed in {name}, and no potential file "
                         "without the format line")
    return found


def self_test(scratch):
    shutil.rmtree(scratch, ignore_errors=True)
    files = {
        "a/old.tadah": "ATOM Ta\nWEIGHTS 1 2\n",
        "a/new.tadah": "POTENTIAL_FORMAT 1\n# record\nATOM Ta\nWEIGHTS 1 2\n",
        "a/late.tadah": "# a comment\nPOTENTIAL_FORMAT 1\nWEIGHTS 1 2\n",
        "a/config": "ATOM Ta\nFIX WEIGHTS (1) 0\n",
        "a/lower": "atom Ta\nweights 1 2\n",
        "a/code.cpp": "const char *p = \"\nWEIGHTS 1 2\n\";\n",
        "a/binary.dat": b"\xff\xfeWEIGHTS 1\n",
        "build/ccache/tmp/a.ii": "# 0 \"a.cpp\"\nWEIGHTS 1 2\n",
        "tree/CMakeCache.txt": "x\n",
        "tree/pot.tadah": "WEIGHTS 1 2\n",
        "lammps/tests/tests_data/pots/ta_blip_1.5.0.tadah": "WEIGHTS 1\n",
    }
    for rel, text in files.items():
        path = os.path.join(scratch, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(text if isinstance(text, bytes) else text.encode())
    got = problems(scratch)
    want = [
        "a/late.tadah: the first line is '# a comment', not "
        "POTENTIAL_FORMAT 1",
        "a/lower: the first line is 'atom Ta', not POTENTIAL_FORMAT 1",
        "a/old.tadah: the first line is 'ATOM Ta', not POTENTIAL_FORMAT 1",
    ] + [f"{rel}: listed in EARLIER, and no potential file without the "
         "format line" for rel in sorted(EARLIER)
         if rel != "lammps/tests/tests_data/pots/ta_blip_1.5.0.tadah"] + [
        f"{rel}: listed in OTHER_PROGRAM, and no potential file without "
        "the format line" for rel in sorted(OTHER_PROGRAM)] + [
        f"{rel}: listed in CONFIGURATIONS, and no potential file without "
        "the format line" for rel in sorted(CONFIGURATIONS)]
    if got != want:
        print("self-test: expected")
        print("\n".join(want))
        print("got")
        print("\n".join(got))
        return 1
    print("self-test: ok")
    return 0


def main(argv):
    if len(argv) == 3 and argv[1] == "--self-test":
        return self_test(argv[2])
    if len(argv) != 2:
        print(__doc__)
        return 2
    found = problems(argv[1])
    for line in found:
        print(line)
    if found:
        return 1
    print("every potential file begins with POTENTIAL_FORMAT 1")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
