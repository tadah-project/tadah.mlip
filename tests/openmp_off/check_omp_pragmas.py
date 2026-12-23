#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Without OpenMP, no source or installed header warns about `#pragma omp`.

    check_omp_pragmas.py --cxx <compiler> --source <repository>
        --work-dir <scratch> [--include <directory>]... <module>...

A build with -DTADAH_ENABLE_OPENMP=OFF compiles without the OpenMP flag, so
the compiler does not know `#pragma omp`: GCC prints "ignoring #pragma omp"
(-Wunknown-pragmas, which -Wall turns on), Clang "unexpected '#pragma omp'"
(-Wsource-uses-openmp), once for each pragma in each source that holds it or
includes the header that holds it. A pragma of OpenMP is then written under
`#ifdef _OPENMP` (or `#if defined(TADAH_ENABLE_OPENMP)`).

The check compiles, syntax only (C++17), without the OpenMP flag and without
the definition TADAH_ENABLE_OPENMP, and with that warning made an error:
  - one source file that includes every header under
    <repository>/<module>/include/tadah/<module> of each module named (the
    installed headers: a program of a user that includes one is compiled
    so as well);
  - each source file under <repository>/<module>/src of each module named
    whose text holds a line `#pragma omp`.
The include path is the include directory of each module named and each
--include directory (that of the third-party headers the install writes
beside them).

Exit status: 0 when everything compiles; 1 when something does not (the
compiler's errors are printed) or a module named has no header; 77 (Skipped)
when the compiler has none of the two warnings for a `#pragma omp`. Which one
it has is tried, not read from a version: a planted loop under `#pragma omp
simd` must be refused with the name of the warning.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

WARNINGS = ("unknown-pragmas", "source-uses-openmp")
PLANTED = """\
int main() {
  int s = 0;
#pragma omp simd
  for (int i = 0; i < 4; ++i) s += i;
  return s;
}
"""
PRAGMA = re.compile(r"^\s*#\s*pragma\s+omp\b", re.M)


def run(command):
    done = subprocess.run(command, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, universal_newlines=True)
    return done.returncode, done.stdout


def main():
    parser = argparse.ArgumentParser()
    for name in ("--cxx", "--source", "--work-dir"):
        parser.add_argument(name, required=True)
    parser.add_argument("--include", action="append", default=[])
    parser.add_argument("modules", nargs="+")
    args = parser.parse_args()

    shutil.rmtree(args.work_dir, ignore_errors=True)
    os.makedirs(args.work_dir)

    planted = os.path.join(args.work_dir, "planted.cpp")
    with open(planted, "w") as out:
        out.write(PLANTED)
    warning, said = None, []
    for name in WARNINGS:
        status, output = run([args.cxx, "-std=c++17", "-fsyntax-only",
                              "-Werror=" + name, planted])
        said.append("-Werror=%s: %s" % (
            name, (output.strip().splitlines() or ["no message"])[0]))
        if status != 0 and re.search(r"\[-Werror[=,]-?W?%s\]" % name, output):
            warning = name
            break
    if warning is None:
        print("SKIP: not checked: %s refuses a loop under `#pragma omp simd`, "
              "compiled without OpenMP, with none of the warnings -W%s; it "
              "gave: %s" % (args.cxx, ", -W".join(WARNINGS), "; ".join(said)))
        return 77
    compile_ = [args.cxx, "-std=c++17", "-fsyntax-only", "-Werror=" + warning]

    paths, headers, sources = [], [], []
    for module in args.modules:
        include = os.path.join(args.source, module, "include")
        found = []
        for directory, _, files in os.walk(os.path.join(include, "tadah", module)):
            for name in files:
                if name.endswith((".h", ".hpp")):
                    path = os.path.join(directory, name)
                    found.append(os.path.relpath(path, include).replace(os.sep, "/"))
        if not found:
            print("FAIL: no header under %s"
                  % os.path.join(include, "tadah", module))
            return 1
        paths.append(include)
        headers += sorted(found)
        for directory, _, files in os.walk(os.path.join(args.source, module, "src")):
            for name in sorted(files):
                if name.endswith(".cpp"):
                    path = os.path.join(directory, name)
                    with open(path, errors="replace") as f:
                        if PRAGMA.search(f.read()):
                            sources.append(path)

    all_headers = os.path.join(args.work_dir, "all_headers.cpp")
    with open(all_headers, "w") as out:
        for header in headers:
            out.write("#include <%s>\n" % header)
        out.write("int main() { return 0; }\n")

    for path in paths + args.include:
        compile_ += ["-I", path]
    failed = 0
    for source in [all_headers] + sorted(sources):
        status, output = run(compile_ + [source])
        if status != 0:
            failed += 1
            errors = [line for line in output.splitlines() if "error" in line]
            print("FAIL: %s does not compile without OpenMP with -Werror=%s "
                  "(%s, exit %d):\n%s"
                  % (os.path.basename(source), warning,
                     " ".join(compile_ + [source]), status,
                     "\n".join(errors[:40]) or output[-4000:]))
    if failed:
        return 1

    print("%d headers of %s and %d sources with `#pragma omp` (%s): no "
          "warning -W%s without OpenMP"
          % (len(headers), ", ".join(args.modules), len(sources),
             ", ".join(os.path.relpath(s, args.source) for s in sorted(sources)),
             warning))
    return 0


if __name__ == "__main__":
    sys.exit(main())
