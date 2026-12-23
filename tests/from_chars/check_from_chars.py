#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Every source compiles where std::from_chars reads no floating-point number.

    check_from_chars.py <source directory> <build directory>
    check_from_chars.py --self-test <scratch directory> <C++ compiler>

libc++ has the floating-point std::from_chars since version 20 only. A
source may call it where the macro __cpp_lib_to_chars says that the library
has it, as core::parse_decimal_finite does.

Checked: every C++ source of the repository, outside external/, that the
build compiles and that names from_chars outside a comment. It is compiled
again (its syntax alone, no object is written) with the command of
<build directory>/compile_commands.json and, before its first line,
integer_from_chars.h of this directory, in which the floating-point
from_chars is deleted. A header that names from_chars is compiled on its
own with the command of a source of its module. The exit status is 1, with
the output of the compiler, when one does not compile, and when there is
none to check. The compiler is GCC or Clang.

--self-test does so on a small tree and fails unless exactly the planted
calls are reported.
"""

import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys

SHIM = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                    "integer_from_chars.h")
SOURCES = (".cpp", ".cc", ".cxx")
JOBS = 4   # PROCESSORS of tadah_from_chars
HEADERS = (".h", ".hpp")
COMMENT_OR_STRING = re.compile(
    r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)
NAME = re.compile(r"\bfrom_chars\b")


def names_from_chars(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    return bool(NAME.search(text) and
                NAME.search(COMMENT_OR_STRING.sub(" ", text)))


def compile_commands(root, build):
    """{source: (directory, arguments)} of the sources of the repository.

    A source that a test compiles as well keeps the command of its library:
    a test may compile it with other headers."""
    with open(os.path.join(build, "compile_commands.json"),
              encoding="utf-8") as f:
        entries = json.load(f)
    found = {}
    for entry in entries:
        path = os.path.realpath(os.path.join(entry["directory"],
                                             entry["file"]))
        parts = os.path.relpath(path, root).split(os.sep)
        if parts[0] == os.pardir or "external" in parts:
            continue
        args = entry.get("arguments") or shlex.split(entry["command"])
        output = args[args.index("-o") + 1] if "-o" in args else ""
        directory = os.path.relpath(
            os.path.join(entry["directory"], output), build)
        of_test = "tests" in directory.split(os.sep)
        if path not in found or (found[path][0] and not of_test):
            found[path] = (of_test, entry["directory"], args, entry["file"])
    return {p: (d, [a for a in args if a != file])
            for p, (_, d, args, file) in found.items()}


def syntax_only(args):
    """The command without what it writes."""
    kept = []
    skip = False
    for a in args:
        if skip:
            skip = False
        elif a in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
        elif a not in ("-c", "-MD", "-MMD"):
            kept.append(a)
    return kept + ["-fsyntax-only", "-include", SHIM]


def headers(root, commands):
    """{header: command} of the headers beside the sources of a module."""
    modules = {}
    for path in sorted(commands):
        parts = os.path.relpath(path, root).split(os.sep)
        if "tests" not in parts:
            modules.setdefault(parts[0], commands[path])
    found = {}
    if "src" in modules:   # the program: src/ and include/ at the root
        modules["include"] = modules["src"]
    for module, command in modules.items():
        for folder, below, files in os.walk(os.path.join(root, module)):
            below[:] = [d for d in below if d not in ("external", "tests")]
            for name in files:
                if name.endswith(HEADERS):
                    found[os.path.join(folder, name)] = command
    return found


def check(root, build):
    """The files checked, and the output of the compiler for each refused."""
    root = os.path.realpath(root)
    build = os.path.realpath(build)
    commands = compile_commands(root, build)
    todo = {p: c for p, c in commands.items()
            if p.endswith(SOURCES) and names_from_chars(p)}
    todo.update({p: c for p, c in headers(root, commands).items()
                 if names_from_chars(p)})

    def compile_one(path):
        directory, args = todo[path]
        done = subprocess.run(syntax_only(args) + ["-x", "c++", path],
                              cwd=directory, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True,
                              errors="replace")
        return os.path.relpath(path, root), done.returncode, done.stdout

    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        results = list(pool.map(compile_one, sorted(todo)))
    return ([r[0] for r in results],
            {name: out for name, status, out in results if status != 0})


def self_test(scratch, compiler):
    shutil.rmtree(scratch, ignore_errors=True)
    root = os.path.join(scratch, "source")
    build = os.path.join(scratch, "build")
    call = ("#include <charconv>\n"
            "inline bool read(const char *b, const char *e, %s &v) {\n"
            "  return std::from_chars(b, e, v).ec == std::errc();\n}\n")
    tree = {
        "m/src/integer.cpp": call % "long",
        "m/src/double.cpp": call % "double",
        "m/src/guarded.cpp": "#include <charconv>\n"
                             "#if defined(__cpp_lib_to_chars)\n" +
                             call % "double" + "#endif\n",
        "m/src/comment.cpp": "// std::from_chars\n#error not compiled\n",
        "m/include/integer.h": call % "int",
        "m/include/float.h": call % "float",
        "m/external/double.cpp": call % "double",
    }
    entries = []
    for name, text in tree.items():
        path = os.path.join(root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        if name.endswith(".cpp"):
            entries.append({"directory": build, "file": path,
                            "arguments": [compiler, "-std=c++17", "-o",
                                          "m/x.o", "-c", path]})
    os.makedirs(build)
    with open(os.path.join(build, "compile_commands.json"), "w",
              encoding="utf-8") as f:
        json.dump(entries, f)
    checked, refused = check(root, build)
    for name, out in refused.items():
        print("%s:\n%s" % (name, out))
    want_checked = ["m/include/float.h", "m/include/integer.h",
                    "m/src/double.cpp", "m/src/guarded.cpp",
                    "m/src/integer.cpp"]
    want_refused = ["m/include/float.h", "m/src/double.cpp"]
    ok = (checked == want_checked and sorted(refused) == want_refused and
          all("from_chars_of_integers" in out for out in refused.values()))
    print("checked %s, refused %s: %s" % (checked, sorted(refused),
                                          "as planted" if ok else "WRONG"))
    return 0 if ok else 1


def main(argv):
    if len(argv) == 4 and argv[1] == "--self-test":
        return self_test(os.path.abspath(argv[2]), argv[3])
    if len(argv) != 3:
        sys.exit(__doc__)
    checked, refused = check(argv[1], argv[2])
    for name, out in refused.items():
        print("%s does not compile without the floating-point "
              "std::from_chars:\n%s" % (name, out))
    print("%d files name from_chars, %d refused: %s"
          % (len(checked), len(refused), ", ".join(checked)))
    return 1 if refused or not checked else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
