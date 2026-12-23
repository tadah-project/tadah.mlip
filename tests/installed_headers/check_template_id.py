#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No installed header writes a constructor or destructor with a template-id.

    check_template_id.py --cxx <compiler> --source <repository>
        --work-dir <scratch> [--include <directory>]... <module>...

Inside `template <typename T> class Matrix`, a constructor written
`Matrix<T>()` in place of `Matrix()` is not valid C++20. GCC 14 and later
warn about it (-Wtemplate-id-cdtor, which -Wall turns on) in every source
that includes the header; the headers of the modules named are installed, so
a program that includes one gets the warning as well.

The check writes one source file that includes every header under
<repository>/<module>/include/tadah/<module> of each module named and compiles
it (syntax only, C++17) with -Werror=template-id-cdtor. The include path is
the include directory of each module named and each --include directory (that
of the third-party headers the install writes beside them).

Exit status: 0 when the source compiles; 1 when it does not (the compiler's
errors are printed) or a module named has no header; 77 (Skipped) when the
compiler does not have the warning. Whether it has is tried, not read from a
version: a planted class template with such a constructor and destructor must
be refused with the name of the warning.
"""

import argparse
import os
import shutil
import subprocess
import sys

WARNING = "template-id-cdtor"
PLANTED = """\
template <typename T>
struct Planted {
  Planted<T>() {}
  ~Planted<T>() {}
};
int main() { return 0; }
"""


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
    compile_ = [args.cxx, "-std=c++17", "-fsyntax-only", "-Werror=" + WARNING]

    planted = os.path.join(args.work_dir, "planted.cpp")
    with open(planted, "w") as out:
        out.write(PLANTED)
    status, output = run(compile_ + [planted])
    if status == 0 or "[-Werror=%s]" % WARNING not in output:
        said = output.strip().splitlines()
        print("SKIP: not checked: %s does not have the warning -W%s (GCC 14 "
              "and later have it); a constructor and a destructor written "
              "with a template-id gave: %s"
              % (args.cxx, WARNING, said[0] if said else "no message"))
        return 77

    paths, headers = [], []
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

    source = os.path.join(args.work_dir, "all_headers.cpp")
    with open(source, "w") as out:
        for header in headers:
            out.write("#include <%s>\n" % header)
        out.write("int main() { return 0; }\n")

    for path in paths + args.include:
        compile_ += ["-I", path]
    status, output = run(compile_ + [source])
    if status != 0:
        errors = [line for line in output.splitlines() if "error" in line]
        print("FAIL: the headers do not compile with -Werror=%s (%s, exit "
              "%d):\n%s" % (WARNING, " ".join(compile_ + [source]), status,
                            "\n".join(errors[:40]) or output[-4000:]))
        return 1

    print("%d headers of %s: no constructor or destructor written with a "
          "template-id" % (len(headers), ", ".join(args.modules)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
