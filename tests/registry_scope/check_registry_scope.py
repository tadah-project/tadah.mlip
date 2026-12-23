#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Each definition of a registry stands where the C++ standard allows it.

    check_registry_scope.py --source DIR [--git GIT]
    check_registry_scope.py --self-test DIR [--git GIT]

A list of descriptors, cutoffs, functions or models is a definition

    template<> ... tadah::core::Registry<...>::registry = ...;

an explicit specialisation of a static member. It may stand only in a
namespace that encloses the class template: the global one, tadah or
tadah::core. GCC accepts it in any other too, and Clang stops with "cannot
define or redeclare 'registry' here".

Checked: every C++ header and source of the tree at DIR but those in a
directory named external, in a hidden one and in a build tree. The files are
those git tracks or would track when GIT is given and DIR is the top of a
work tree, else all (library_names/check_library_names.py). Comments, strings
and preprocessor lines are not read. A definition elsewhere is reported as
``<file>:<line>: in the namespace <name>`` and the exit status is 1. So it is
when no definition is found, or when the braces of a file that has one do not
match, as nothing is checked then.

--self-test writes a small tree in DIR with definitions in each kind of place
and fails unless exactly the planted ones are reported, without git and, with
GIT, as a repository.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "library_names"))
from check_library_names import files_of  # noqa: E402

SUFFIXES = (".h", ".hh", ".hpp", ".hxx", ".cc", ".cpp", ".cxx", ".ipp",
            ".tpp", ".inl")
ENCLOSING = ([], ["tadah"], ["tadah", "core"])

# A number with digit separators (1'000), kept, so that it opens no character
# literal; a raw string, a comment, a string or a character literal, and a
# preprocessor line with its continuations: blanked.
SKIPPED = re.compile(
    r"(?P<keep>\b\d[\w.]*(?:'\w+)+)"
    r'|R"([^()\\\s]{0,16})\(.*?\)\2"|//[^\n]*|/\*.*?\*/'
    r'|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    r'|^[ \t]*#(?:\\\n|[^\n])*', re.S | re.M)
PLACE = re.compile(
    r"\bnamespace(?P<name>[\s\w:]*)\{"
    r"|(?P<open>\{)|(?P<close>\})"
    r"|(?P<definition>\btemplate\s*<\s*>[^;{}=]*\bRegistry\s*<[^;{}=]*>"
    r"\s*::\s*registry\b)")


def blank(match):
    if match.group("keep"):
        return match.group(0)
    return " " + "\n" * match.group(0).count("\n")


def check_text(text):
    """(definitions, problems) of a source: a problem is (line, what)."""
    text = SKIPPED.sub(blank, text)
    scopes, definitions, problems, balanced = [], 0, [], True
    for match in PLACE.finditer(text):
        if match.group("name") is not None:
            names = re.split(r"\s*::\s*", match.group("name").strip())
            scopes.append([name or "(unnamed)" for name in names])
        elif match.group("open"):
            scopes.append(["{...}"])
        elif match.group("close"):
            balanced = balanced and bool(scopes)
            del scopes[-1:]
        else:
            definitions += 1
            path = [name for scope in scopes for name in scope]
            if path not in ENCLOSING:
                line = text.count("\n", 0, match.start()) + 1
                problems.append((line, "in the namespace " + "::".join(path)))
    if definitions and (scopes or not balanced):
        problems.append((1, "its braces do not match: not checked"))
    return definitions, problems


def check(root, git):
    """(problems, definitions) of the tree at `root`."""
    problems, total = [], 0
    for name in files_of(root, git)[0]:
        path = os.path.join(root, name)
        if (not name.endswith(SUFFIXES) or not os.path.isfile(path)
                or any(folder == "external" or folder.startswith(".")
                       for folder in name.split("/")[:-1])):
            continue
        with open(path, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        if "Registry" not in text:
            continue
        definitions, found = check_text(text)
        total += definitions
        problems += ["%s:%d: %s" % (name, line, what) for line, what in found]
    return problems, total


DEFINITION = ("template<>\ncore::Registry<A, B&>::Map&\n"
              "core::Registry<A, B&>::registry =\n"
              "  core::Registry<A, B&>::instance();\n")
# The self-test's tree: path -> content, and what it must report.
TREE = {
    "global.cpp": DEFINITION,
    "enclosing.cpp": "namespace tadah {\n" + DEFINITION
                     + "namespace models { int f() { return 1'000; } }\n"
                     + "namespace core {\n" + DEFINITION + "}\n}\n",
    "nested.cpp": "namespace tadah {\nnamespace models {\n\n" + DEFINITION
                  + "}\n}\n",
    "joined.h": "namespace tadah::mlip {\n" + DEFINITION + "}\n",
    "unnamed.cpp": "namespace {\n" + DEFINITION + "}\n",
    "reopened.cpp": "namespace tadah {\nnamespace md {\n}  // }\n"
                    + DEFINITION + 'const char* s = "{";\n}\n',
    "use.cpp": "namespace tadah { namespace md {\n// "
               + DEFINITION.replace("\n", " ")
               + "\nvoid f() { for (auto c : core::Registry<A>::registry) {} }\n"
               + "}}\n",
    "unmatched.cpp": "namespace tadah {\n" + DEFINITION,
    "external/other.cpp": "namespace other {\n" + DEFINITION + "}\n",
    # Two build trees inside the source tree: by its name, by its cache.
    "build/ci/tests/planted.cpp": "namespace other {\n" + DEFINITION + "}\n",
    "other/CMakeCache.txt": "",
    "other/tests/planted.cpp": "namespace other {\n" + DEFINITION + "}\n",
}
DEFINITIONS = 8
EXPECTED = [
    "joined.h:2: in the namespace tadah::mlip",
    "nested.cpp:4: in the namespace tadah::models",
    "unmatched.cpp:1: its braces do not match: not checked",
    "unnamed.cpp:2: in the namespace (unnamed)",
]


def self_test(scratch, git):
    shutil.rmtree(scratch, ignore_errors=True)
    for name, content in TREE.items():
        path = os.path.join(scratch, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(content)
    for used in ["", git] if git else [""]:
        if used:
            subprocess.run([used, "-C", scratch, "init", "-q"], check=True)
        problems, total = check(scratch, used)
        if problems != EXPECTED or total != DEFINITIONS:
            print("with git:" if used else "without git:")
            print("expected %d definitions and:" % DEFINITIONS, *EXPECTED,
                  sep="\n  ")
            print("found %d and:" % total, *problems, sep="\n  ")
            return 1
    print("self-test: the %d planted places reported" % len(EXPECTED))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    what = parser.add_mutually_exclusive_group(required=True)
    what.add_argument("--source")
    what.add_argument("--self-test")
    parser.add_argument("--git", default="")
    args = parser.parse_args()
    if args.self_test:
        return self_test(os.path.abspath(args.self_test), args.git)
    problems, total = check(os.path.abspath(args.source), args.git)
    for problem in problems:
        print(problem)
    if not total:
        print("no definition of a registry found: nothing was checked")
        return 1
    if problems:
        print("A definition of tadah::core::Registry<...>::registry may stand "
              "only in the global namespace, tadah or tadah::core.")
        return 1
    print("%d definitions of a registry, each in an enclosing namespace" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
