#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Clang reads the sources that hold what GCC alone accepts.

    check_clang_reads.py --source DIR --build DIR --clang CLANG [--git GIT]
    check_clang_reads.py --self-test DIR --clang CLANG

Two forms of C++17 that GCC takes without a warning stop a build with Clang:

  - the definition of a registry (tadah::core::Registry<...>::registry) in a
    namespace that does not enclose the class template: every version;
  - a lambda that captures a structured binding, which C++20 allows: Clang 18
    with OpenMP; a later version warns, and the warning is an error here.

Checked: every C++ source of the repository, outside external/, tests/ and a
build tree (library_names/check_library_names.py lists the files, with GIT
those git tracks or would track), that the build compiles and that names a
registry or holds both a structured binding and a lambda with a capture.
Clang reads it (its syntax alone, no object is written) with the include
directories, definitions and language standard of its command in
compile_commands.json of the build directory, without OpenMP, whose header an
installed Clang may lack. The exit status is 1, with the errors of
Clang, when it refuses one, and when there is none to check.

--self-test does so on a small tree and fails unless exactly the planted
sources are refused.
"""

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "from_chars"))
sys.path.insert(0, os.path.join(HERE, "..", "library_names"))
from check_from_chars import compile_commands  # noqa: E402
from check_library_names import files_of  # noqa: E402

JOBS = 4   # PROCESSORS of tadah_clang_reads
REGISTRY = re.compile(r">\s*::\s*registry\b")
BINDING = re.compile(r"\bauto\s*&{0,2}\s*\[")
CAPTURE = re.compile(r"\[\s*[&=\w][^\]\n]*\]\s*(?:\(|\{|mutable\b)")
# With their value in the next argument or in the same one.
KEPT_PAIRS = ("-I", "-D", "-U", "-isystem", "-iquote", "-include")


def to_check(path):
    with open(path, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    return bool(REGISTRY.search(text)
                or (BINDING.search(text) and CAPTURE.search(text)))


def clang_options(args):
    """What the source means, of the command of any compiler."""
    kept, take_next = [], False
    for arg in args:
        if take_next or arg.startswith("-std="):
            kept.append(arg)
            take_next = False
        elif arg.startswith(KEPT_PAIRS):
            kept.append(arg)
            take_next = arg in KEPT_PAIRS
    return [a for a in kept if a != "-DTADAH_ENABLE_OPENMP"] + [
        "-fsyntax-only", "-Wno-everything", "-Werror=c++20-extensions"]


def check(root, build, clang, git):
    """(files read, {file: errors of Clang})."""
    root, build = os.path.realpath(root), os.path.realpath(build)
    project = {os.path.realpath(os.path.join(root, name))
               for name in files_of(root, git)[0]}
    commands = {path: command
                for path, command in compile_commands(root, build).items()
                if path in project
                and "tests" not in os.path.relpath(path, root).split(os.sep)
                and to_check(path)}

    def read(path):
        directory, args = commands[path]
        done = subprocess.run([clang] + clang_options(args) + [path],
                              cwd=directory, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True,
                              errors="replace")
        return os.path.relpath(path, root), done.returncode, done.stdout

    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        results = list(pool.map(read, sorted(commands)))
    return len(results), {name: out for name, status, out in results if status}


TREE = {
    "registry.h": "namespace t { namespace core {\n"
                  "template<class T> struct Registry {\n"
                  "  static int& instance() { static int i = 0; return i; }\n"
                  "  static int& registry;\n};\n}\nnamespace models {}\n}\n",
    "inner.cpp": '#include "registry.h"\nnamespace t { namespace models {\n'
                 "template<> int& core::Registry<int>::registry =\n"
                 "  core::Registry<int>::instance();\n}}\n",
    "outer.cpp": '#include "registry.h"\nnamespace t {\n'
                 "template<> int& core::Registry<int>::registry =\n"
                 "  core::Registry<int>::instance();\n}\n",
    "capture.cpp": "struct P { int a, b; };\nint f(P p) {\n"
                   "  const auto& [a, b] = p;\n"
                   "  auto g = [&](int x) { return a + x; };\n"
                   "  return g(b);\n}\n",
    "copy.cpp": "struct P { int a, b; };\nint f(P p) {\n"
                "  const auto& [a, b] = p;\n"
                "  auto g = [y = a](int x) { return y + x; };\n"
                "  return g(b);\n}\n",
    "neither.cpp": "int f() { return not_declared; }\n",
}
# A source that a build tree inside the source tree holds: not read.
TREE["build/ci/_deps/planted.cpp"] = TREE["inner.cpp"]
REFUSED = ["capture.cpp", "inner.cpp"]


def self_test(scratch, clang):
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    entries = []
    for name, content in TREE.items():
        path = os.path.join(scratch, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(content)
        if name.endswith(".cpp"):
            entries.append({"directory": scratch, "file": name, "arguments": [
                "g++", "-I", ".", "-fno-such-option", "-std=c++17", "-o",
                name + ".o", "-c", name]})
    with open(os.path.join(scratch, "compile_commands.json"), "w",
              encoding="utf-8") as f:
        json.dump(entries, f)
    n, refused = check(scratch, scratch, clang, "")
    if n != 4 or sorted(refused) != REFUSED:
        print("expected 4 sources read and refused:", REFUSED)
        print("found", n, "and:", sorted(refused), *refused.values(), sep="\n")
        return 1
    print("self-test: exactly the %d planted sources refused" % len(REFUSED))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    what = parser.add_mutually_exclusive_group(required=True)
    what.add_argument("--source")
    what.add_argument("--self-test")
    parser.add_argument("--build")
    parser.add_argument("--clang", required=True)
    parser.add_argument("--git", default="")
    args = parser.parse_args()
    if args.self_test:
        return self_test(os.path.abspath(args.self_test), args.clang)
    if not args.build:
        parser.error("--source needs --build")
    n, refused = check(args.source, args.build, args.clang, args.git)
    for name in sorted(refused):
        print("%s: Clang refuses it:\n%s" % (name, refused[name]))
    if not n:
        print("no source to check was found")
        return 1
    print("%d of %d sources refused by Clang" % (len(refused), n))
    return 1 if refused else 0


if __name__ == "__main__":
    sys.exit(main())
