#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The installed headers of a library compile against the installed tree.

    check_installed_headers.py --cmake <cmake> --build-dir <build>
        --cxx <compiler> --work-dir <scratch> [--config <configuration>]
        <module>...

A program that uses the libraries sees the install prefix alone: the headers
under <prefix>/include, not the source tree. The check installs the build to
<scratch>/prefix (`cmake --install <build> --prefix <scratch>/prefix`), writes
one source file that includes every header under
<prefix>/include/tadah/<module> of each module named, and compiles it (syntax
only, C++17) with <prefix>/include as the one include directory.

An installed header that includes a file the install does not provide stops
the compiler ("fatal error: <file>: No such file or directory"); the check
prints the compiler's errors and exits 1. It exits 1 as well when the install
step fails or a module named has no installed header. The installed tree is
removed when the check passes and kept when it fails.
"""

import argparse
import os
import shutil
import subprocess
import sys


def run(command):
    done = subprocess.run(command, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, universal_newlines=True)
    return done.returncode, done.stdout


def main():
    parser = argparse.ArgumentParser()
    for name in ("--cmake", "--build-dir", "--cxx", "--work-dir"):
        parser.add_argument(name, required=True)
    parser.add_argument("--config", default="")
    parser.add_argument("modules", nargs="+")
    args = parser.parse_args()

    prefix = os.path.join(args.work_dir, "prefix")
    shutil.rmtree(args.work_dir, ignore_errors=True)
    os.makedirs(args.work_dir)

    install = [args.cmake, "--install", args.build_dir, "--prefix", prefix]
    if args.config:
        install += ["--config", args.config]
    status, output = run(install)
    if status != 0:
        print("FAIL: the install step failed (%s, exit %d):\n%s"
              % (" ".join(install), status, output[-4000:]))
        return 1

    include = os.path.join(prefix, "include")
    headers = []
    for module in args.modules:
        top = os.path.join(include, "tadah", module)
        found = []
        for directory, _, files in os.walk(top):
            for name in files:
                if name.endswith((".h", ".hpp")):
                    path = os.path.join(directory, name)
                    found.append(os.path.relpath(path, include).replace(os.sep, "/"))
        if not found:
            print("FAIL: the install wrote no header under %s" % top)
            return 1
        headers += sorted(found)

    source = os.path.join(args.work_dir, "all_headers.cpp")
    with open(source, "w") as out:
        for header in headers:
            out.write("#include <%s>\n" % header)
        out.write("int main() { return 0; }\n")

    compile_ = [args.cxx, "-std=c++17", "-fsyntax-only", "-I", include, source]
    status, output = run(compile_)
    if status != 0:
        errors = [line for line in output.splitlines() if "error" in line]
        print("FAIL: the installed headers do not compile against the "
              "installed tree (%s, exit %d):\n%s"
              % (" ".join(compile_), status, "\n".join(errors[:40]) or output[-4000:]))
        return 1

    shutil.rmtree(prefix, ignore_errors=True)
    print("%d installed headers of %s compile against the installed tree"
          % (len(headers), ", ".join(args.modules)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
