#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Every part of other software has an entry in the table of notices.

    check_notices.py --source DIR --cmake CMAKE --work DIR [--git GIT]

The table is cmake/third_party_notices.cmake: one tadah_notice() entry per
part of other software that a build may compile, from which the configure
step writes the notices that the install puts into share/doc/tadah. The
check fails, with one line per problem, unless

  - each directory under a directory named external that git tracks (the
    first name below `external/`) is the FROM of an entry;
  - each source of cmake/TadahSources.cmake (tadah_source()) is the FROM
    of an entry;
  - each FROM is one of those, and each licence file (FILES) of an entry
    of the repository is a file git tracks; an entry that a build compiles
    (WHEN is not NEVER) has one;
  - the entries marked PACKAGE are those of the third-party directories
    whose files export/manifest takes into the LAMMPS package;
  - export/package/THIRD-PARTY-NOTICES.txt is what
    `cmake -P cmake/third_party_notices.cmake` writes, and it holds the text
    of each licence file of the PACKAGE entries.

Then the same check, on the files of the repository with one more
third-party directory (mlip/external/newpart), one more source of
cmake/TadahSources.cmake (newsource), an entry with a licence file that is
not there and a manifest that takes in a directory of an entry that is not
PACKAGE, must name each, and nothing else: so a part added without its
notice fails the check.

The files are those git tracks (GIT, default git), when DIR is the top of
a git work tree; another tree (a release archive unpacked) is not checked,
and the script says so and exits 77 (skipped).

Before the change: fails, no table (the install wrote no notices).
"""
import argparse
import os
import re
import subprocess
import sys

TABLE = "cmake/third_party_notices.cmake"
SOURCES = "cmake/TadahSources.cmake"
MANIFEST = "export/manifest"
PACKAGE_NOTICES = "export/package/THIRD-PARTY-NOTICES.txt"
_EXTERNAL = re.compile(r"^((?:[^/]+/)*?external/[^/]+)/")
_KEYWORDS = ("FROM", "WHEN", "NOTE", "FILES", "PACKAGE")


def cmake_arguments(text, start):
    """The arguments of the CMake command whose `(` is at text[start - 1],
    and the index after its `)`."""
    out = []
    i = start
    while i < len(text):
        c = text[i]
        if c == ")":
            return out, i + 1
        if c.isspace():
            i += 1
        elif c == "#":
            i = text.find("\n", i)
            i = len(text) if i < 0 else i
        elif c == '"':
            j = i + 1
            word = []
            while text[j] != '"':
                if text[j] == "\\":
                    j += 1
                word.append(text[j])
                j += 1
            out.append("".join(word))
            i = j + 1
        else:
            j = i
            while j < len(text) and not text[j].isspace() and text[j] not in "()#":
                j += 1
            out.append(text[i:j])
            i = j
    raise ValueError("an unclosed command")


def entries(text):
    """The tadah_notice() entries of the table TEXT: dictionaries with
    name, licence, FROM, WHEN, NOTE, FILES and PACKAGE."""
    found = []
    for match in re.finditer(r"(?m)^tadah_notice\(", text):
        args, _ = cmake_arguments(text, match.end())
        entry = {"name": args[0], "licence": args[1], "FROM": "",
                 "WHEN": [], "NOTE": [], "FILES": [], "PACKAGE": False}
        key = None
        for arg in args[2:]:
            if arg == "PACKAGE":
                entry["PACKAGE"] = True
                key = None
            elif arg in _KEYWORDS:
                key = arg
            elif key == "FROM":
                entry["FROM"] = arg
            elif key:
                entry[key].append(arg)
        found.append(entry)
    return found


def source_names(text):
    """The names of the sources of cmake/TadahSources.cmake."""
    return re.findall(r"(?m)^tadah_source\((\S+)", text)


def third_party_dirs(paths):
    """The directories under a directory named external that hold PATHS."""
    return sorted({m.group(1) for m in map(_EXTERNAL.match, paths) if m})


def manifest_dirs(text, dirs):
    """The third-party directories DIRS whose files the manifest TEXT takes
    in (an entry that is no `!` or `@` entry and starts with one)."""
    taken = set()
    for line in text.splitlines():
        words = line.split("#", 1)[0].split()
        if not words or words[0][0] in "!@":
            continue
        for d in dirs:
            if words[0].startswith(d + "/"):
                taken.add(d)
    return taken


def problems_of(paths, table, sources, manifest):
    """The problems of the table TABLE against the files PATHS of the
    repository, the text SOURCES of cmake/TadahSources.cmake and the
    manifest MANIFEST."""
    problems = []
    tracked = set(paths)
    rows = entries(table)
    froms = {row["FROM"] for row in rows}
    names = source_names(sources)
    dirs = third_party_dirs(paths)
    for d in dirs:
        if d not in froms:
            problems.append("%s: a third-party directory without an entry "
                            "in %s" % (d, TABLE))
    for name in names:
        if name not in froms:
            problems.append("%s: a source of %s without an entry in %s"
                            % (name, SOURCES, TABLE))
    for row in rows:
        what = "%s: the entry %s" % (TABLE, row["name"])
        if row["FROM"] not in dirs and row["FROM"] not in names:
            problems.append("%s: FROM %s is neither a third-party directory "
                            "nor a source of %s" % (what, row["FROM"], SOURCES))
        if "NEVER" not in row["WHEN"] and not row["FILES"]:
            problems.append("%s: names no licence file" % what)
        if row["FROM"] in dirs:
            for item in row["FILES"]:
                rel = row["FROM"] + "/" + item.split("|")[0]
                if rel not in tracked:
                    problems.append("%s: its licence file %s is not there"
                                    % (what, rel))
    package = {row["FROM"] for row in rows if row["PACKAGE"]}
    taken = manifest_dirs(manifest, dirs)
    for d in sorted(taken - package):
        problems.append("%s: takes %s into the package, and its entry in %s "
                        "is not PACKAGE" % (MANIFEST, d, TABLE))
    for d in sorted(package - taken):
        problems.append("%s: the entry of %s is PACKAGE, and %s takes none "
                        "of its files" % (TABLE, d, MANIFEST))
    return problems


def broken_cases(paths, table, sources, manifest):
    """The problems of the inputs with one break each that the check must
    name: (expected lines, problems)."""
    cases = []
    cases.append((["mlip/external/newpart: a third-party directory without "
                   "an entry in %s" % TABLE],
                  problems_of(paths + ["mlip/external/newpart/a.h"], table,
                              sources, manifest)))
    cases.append((["newsource: a source of %s without an entry in %s"
                   % (SOURCES, TABLE)],
                  problems_of(paths, table, sources
                              + "\ntadah_source(newsource 1.0\n  u\n  s)\n",
                              manifest)))
    extra = ('\ntadah_notice("A part" MIT\n  FROM external/CLI11  WHEN '
             'ALWAYS\n  FILES COPYING)\n')
    cases.append((["%s: the entry A part: its licence file "
                   "external/CLI11/COPYING is not there" % TABLE],
                  problems_of(paths, table + extra, sources, manifest)))
    cases.append((["%s: takes mlip/external/RapidXml into the package, and "
                   "its entry in %s is not PACKAGE" % (MANIFEST, TABLE)],
                  problems_of(paths, table, sources, manifest
                              + "\nmlip/external/RapidXml/rapidxml.hpp\n")))
    return cases


def git_paths(source, git):
    """The files git tracks in SOURCE, or None when it is no work tree."""
    top = subprocess.run([git, "-C", source, "rev-parse", "--show-toplevel"],
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         universal_newlines=True)
    if top.returncode != 0 or os.path.realpath(top.stdout.strip()) \
            != os.path.realpath(source):
        return None
    listed = subprocess.run([git, "-C", source, "ls-files", "-z"],
                            stdout=subprocess.PIPE, check=True)
    return [p for p in listed.stdout.decode("utf-8").split("\0") if p]


def read(path):
    with open(path, encoding="utf-8", newline="") as handle:
        return handle.read()


def notice_text(tree, item):
    """The text that the notices give for the FILES item ITEM of an entry
    whose sources are TREE, as cmake/third_party_notices.cmake writes it
    (LF line ends, no blank lines or spaces at its ends), or None when the
    file or its lines are not there."""
    parts = item.split("|")
    path = os.path.join(tree, parts[0])
    if not os.path.isfile(path):
        return None
    with open(path, "rb") as handle:
        text = handle.read().decode("utf-8", "replace").replace("\r\n", "\n")
    if len(parts) == 3:
        at = text.find(parts[1])
        end = text.find(parts[2], at) if at >= 0 else -1
        if end < 0:
            return None
        start = text.rfind("\n", 0, at) + 1
        stop = text.find("\n", end + len(parts[2]))
        text = text[start:stop if stop >= 0 else len(text)]
    return text.strip()


def package_problems(source, cmake, work, table):
    """The problems of the notices file of the package."""
    os.makedirs(work, exist_ok=True)
    written = os.path.join(work, "THIRD-PARTY-NOTICES.txt")
    if os.path.exists(written):
        os.remove(written)
    command = [cmake, "-DOUT=" + written, "-P",
               os.path.join(source, TABLE)]
    run = subprocess.run(command, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, universal_newlines=True)
    if run.returncode != 0 or not os.path.isfile(written):
        return ["%s failed (exit %d):\n%s" % (" ".join(command),
                                               run.returncode, run.stdout)]
    problems = []
    text = read(written)
    if text != read(os.path.join(source, PACKAGE_NOTICES)):
        problems.append("%s: not what `cmake -P %s` writes, which writes it "
                        "anew" % (PACKAGE_NOTICES, TABLE))
    for row in entries(table):
        if row["PACKAGE"]:
            for item in row["FILES"]:
                licence = notice_text(os.path.join(source, row["FROM"]), item)
                if licence is None or licence not in text:
                    problems.append("%s: does not hold the text of %s/%s"
                                    % (PACKAGE_NOTICES, row["FROM"], item))
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", required=True)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--git", default="git")
    args = parser.parse_args()
    source = os.path.realpath(args.source)
    paths = git_paths(source, args.git)
    if paths is None:
        print("%s is no git work tree: nothing tells the files of the "
              "repository from others; skipped" % source)
        return 77
    table = read(os.path.join(source, TABLE))
    sources = read(os.path.join(source, SOURCES))
    manifest = read(os.path.join(source, MANIFEST))

    problems = problems_of(paths, table, sources, manifest)
    problems += package_problems(source, args.cmake, args.work, table)
    for expected, got in broken_cases(paths, table, sources, manifest):
        if got != expected:
            problems.append("the check, with one break, gave %s and not %s"
                            % (got, expected))
    for problem in problems:
        print(problem)
    if problems:
        return 1
    print("%d entries; %d third-party directories and %d sources, each with "
          "its entry; the notices of the package as written; each break "
          "named" % (len(entries(table)), len(third_party_dirs(paths)),
                     len(source_names(sources))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
