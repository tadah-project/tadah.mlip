#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No directory, file, path, namespace, build target, identifier, test
name or test label of the repository bears the earlier name of the
optional module.

    check_internal_names.py --source DIR [--git GIT]

The optional module of nested fitting is the directory solvers, its
library is the build target tadah.solvers, its namespace tadah::solvers
and its include path tadah/solvers/; the nested fit it runs is NFP. The
earlier name of the module (OLD, written in pieces so that this file names
it in no word) is refused, in any letter case:

- DIRECTORY: as a directory: no file lies in a directory of that name;
- FILE: in the name of a file or directory of the repository, but as the
  extension .OLD of a file of the retired format of the target file (and
  of a file named after one, <stem>.OLD.dump, <stem>.OLD_2.dump), the
  extension that the pages of earlier releases gave it;
- PATH: in a path that a line of a text file names: a path through a
  directory of that name (OLD followed by a slash), the include path
  tadah/OLD/ among them, a path that ends at such a directory (/OLD before
  a quote, a bracket or the end of the line), a component of a
  path that a script joins ("tadah" / "OLD"), and a link to a directory of
  that name beside the file's own (../OLD);
- NAMESPACE: as a namespace, on a line of a text file (a source, or a
  script that writes one): `namespace OLD`, tadah::OLD and a name
  qualified by OLD::, with or without spaces around the colons;
- TARGET: in a build target: no add_library(), add_executable() or
  add_custom_target() of a build file (CMakeLists.txt, *.cmake and their
  .in templates) gives a target a name that holds it;
- WORD: in a word of a line of a text file that holds it with other
  letters, digits or underscores (a class, a function, a variable, a file,
  a test, a header guard, a CMake variable: OLDTargets, test_OLD_x.cpp),
  or that a hyphen joins to a word of small letters (OLD-data,
  --OLD-run), but the words that ALLOWED keeps, each with its reason;
- NAME: as a word alone that names something: in the code of a C, C++,
  Python or CMake source, outside its comments and string literals (a
  variable, an attribute, an #include of OLD.h); a Catch2 tag [OLD] in a
  string literal; a CTest label (LABELS, ctest -L).

What a user reads keeps the word, and ALLOWED says why for each: the
retired command `tadah OLD` and its key and option, which the refusals
name; the lines of the header of a potential that a nested fit writes; the
pages and anchors of earlier releases, which redirect; the retired build
names and output files; the messages of the program, which this check
does not change; and the inputs of the tests of the wording rules. The
word alone in prose, in a comment or in a message, names no internal
name and is not refused.

The files: with GIT, when DIR is the top of a git work tree, those git
tracks or would track (git ls-files --cached --others --exclude-standard);
otherwise every file under DIR. Of these, none in a build tree inside DIR:
a directory .git or _deps, or one whose name starts with build or
cmake-build-. A file that holds a NUL byte is binary and is not read.

Before the change: fails, naming 126 files and directories of the
repository and 9025 lines of 440 files: the classes, functions and
variables, the header guards, the build and test variables, the CTest
names, tags and label, the sources, scripts and corpus directories.
Before the directory was renamed: fails, naming the directory of the
module and its include directory, 80 lines of 36 files that name a path
into it and 8 build targets. Before the namespace and the include path
were renamed: fails, naming the include directory, and 3839 lines of 349
files that name the namespace or the include path.
"""
import argparse
import fnmatch
import io
import os
import re
import subprocess
import sys
import tokenize

OLD = "h" "po"
_OLD = "".join("[%s%s]" % (c, c.upper()) for c in OLD)

# The words that keep the earlier name: (the word, as a regular expression
# of the whole word or of its context on the line; the files, a glob, or
# None for any file; why). A hit is kept when a rule's pattern matches the
# line at the hit.
_RETIRED_COMMAND = ("the retired command, its key and its option, which "
                    "its refusals and the configuration writer name")
_POTENTIAL = ("a line of the header of a potential that a nested fit "
              "writes: output")
_PAGES = ("a page or an anchor of an earlier release, which the site "
          "redirects (docs/tools/legacy_routes.toml)")
_OUTPUT = ("a file that the retired command wrote, named where the change "
           "is recorded or where a test holds that it is gone")
_WORDING = "an input of a test of the wording rules"
U = OLD.upper()
ALLOWED = [
    (r"(?:\\n)?" + U + "TARGET", None, _RETIRED_COMMAND),
    ("--" + OLD + "target", None, _RETIRED_COMMAND),
    # The option in the blueprint of the commands and in its tests.
    (r"(?:ALLOWED_KEYS|keys)\." + OLD + "target", None, _RETIRED_COMMAND),
    (r"[\"']" + OLD + r"target[\"']", None, _RETIRED_COMMAND),
    (U + r"_(?:BEST|SOURCE)_\w*", None, _POTENTIAL),
    (r"TADAH_" + U + r"_MPI(?:_SKIP_LIB_CHECK)?", None,
     "a retired build option, which the configure step refuses"),
    (r"TADAH_" + U + r"_BAD_POT_ERMSE_\w+", None,
     "a retired environment variable, named where its replacement is"),
    (OLD + r"(?:_examples|fileout)", None, _PAGES),
    (r"cli_" + OLD + r"|" + OLD + r"_(?:fixweight|knot_rcut|load_transforms"
     r"|optimizer)", "docs/*", _PAGES),
    (r"[\w-]*" + OLD + r"[\w-]*", "docs/tools/*legacy_routes*", _PAGES),
    (OLD + r"_run\.log|" + OLD + r"_\w*\.(?:tsv|csv|" + OLD + ")|" + OLD
     + r"_(?:search_space|optim_resolved|step_scales)", None, _OUTPUT),
    (r"\\\\?b" + OLD + r"\w*|(?:nfp_)?training_" + OLD + r"|" + U + r"_X", None,
     _WORDING),
    (r"\|" + OLD + r"target\b", "tests/retired_names/check_message_terms.py",
     "a retired term of a rule of the wording of messages"),
    (r"refit\w*\." + OLD + r"target", "tests/test_tadah_cli_exit_status.cpp",
     "a file that a retired command wrote, which the test holds is not "
     "written"),
    (r".*", "tests/retired_names/check_build_names.py",
     "the retired build names, in pieces, and the near misses of its rule"),
    (OLD + r"_regenerate_registries", "solvers/tests/test_gen_nfptarget.py",
     "a build target of an earlier release, which the test holds that a "
     "generated header does not name"),
    (r"tadah_" + OLD + r"_XXXXXX", "mlip/src/retired_command.cpp",
     "the scratch directory of the refusal of the retired command"),
    (r"\"\$\{EXE\}\"\s+" + OLD, "tests/*.cmake", _RETIRED_COMMAND),
    (r"the " + OLD + r"target file (?:with --" + OLD + r"target|is given with)",
     None, "a message of an earlier release, which a comment quotes"),
    (r"\"" + U + r"Engine\"", "tests/test_tadah_cli_exit_status.cpp",
     "a message of an earlier release, which the test holds is not "
     "printed"),
]

# A path through a directory of that name, one that ends at it, a
# component of a path joined by a script, and a link beside the file.
PATH = re.compile(
    r"(?<![\w.-])%s/|(?<=/)%s(?=[\"')>\]]|$)|/\s*[\"']%s[\"']"
    r"|[\"']%s[\"']\s*/|\.\./%s(?![\w.-])" % ((OLD,) * 5))

# The namespace: its declaration and a name it qualifies.
NAMESPACE = re.compile(r"\bnamespace\s+%s\b|\btadah\s*::\s*%s\b|(?<!\w)%s\s*::"
                       % (OLD, OLD, OLD))

# The name a build file gives a target.
TARGET = re.compile(
    r"\badd_(?:library|executable|custom_target)\s*\(\s*([^\s)$]+)",
    re.IGNORECASE)

# A word that holds the earlier name with other word characters, and a word
# of small letters that a hyphen joins to it (word_hits() leaves out the
# extension of a file of the retired format, .OLD_2).
WORD = re.compile(r"(?<!\w)\w*%s\w*(?!\w)" % _OLD)
JOINED = re.compile(r"(?<![\w-])-*(?:[a-z0-9_]+-)*[a-z0-9_]*%s[a-z0-9_]*"
                    r"(?:-[a-z0-9_]+)*(?![\w-])" % OLD)

# The word alone.
ALONE = re.compile(r"(?<![\w])%s(?![\w])" % _OLD)
TAG = re.compile(r"\[\.?%s\]" % _OLD)
LABEL = re.compile(r"\bLABELS\s+\"?[^\")]*(?<![\w.-])%s(?![\w.-])|"
                   r"(?:-L|--label-regex)\s+[\"']?\^?%s\b" % (_OLD, _OLD))

# A file of the retired format, by its name: <stem>.OLD, or named after
# one (<stem>.OLD.dump, <stem>.OLD_2.stdout).
RETIRED_FILE = re.compile(r"^(.+?)\.%s(?:_\d+)?(?:\.\w+)?$" % OLD)

_BUILD_FILE = re.compile(r"(^|/)(CMakeLists\.txt|[^/]*\.cmake)(\.in)?$")
_CPP = re.compile(r"\.(c|cc|cpp|cxx|h|hh|hpp|hxx|ipp|inl|inc)$")
_SKIP_DIR = re.compile(r"^(\.git|_deps|build.*|cmake-build-.*)$")
_CPP_RAW = re.compile(r'(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(')
_CMAKE_BRACKET = re.compile(r"\[(=*)\[")


def allowed(path, line, start, end):
    """Whether a rule of ALLOWED keeps the hit at START:END of LINE."""
    for pattern, files, _ in ALLOWED:
        if files and not fnmatch.fnmatch(path, files):
            continue
        for m in re.finditer(pattern, line):
            if m.start() <= start and end <= m.end():
                return True
    return False


def _blank(chunk):
    return re.sub(r"[^\n]", " ", chunk)


def cpp_code(text):
    """C/C++ TEXT with its comments and its string and character literals
    blanked (newlines kept), but the path of an #include, and the string
    literals as (line, text)."""
    out, strings = [], []
    i, n, line, prev = 0, len(text), 1, ""
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(_blank(text[i:j]))
            line += text.count("\n", i, j)
            i = j
            continue
        m = (_CPP_RAW.match(text, i)
             if c in "uULR" and not (prev.isalnum() or prev == "_") else None)
        if m:
            end = ")" + m.group(1) + '"'
            j = text.find(end, m.end())
            j = n if j < 0 else j + len(end)
            strings.append((line, text[m.end():max(m.end(), j - len(end))]))
            out.append(_blank(text[i:j]))
            line += text.count("\n", i, j)
            i, prev = j, '"'
            continue
        if c == '"' or c == "'" and not (prev.isalnum() or prev == "_"):
            j = i + 1
            while j < n and text[j] != c and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            if c == '"':
                strings.append((line, text[i + 1:j - 1]))
            out.append(" " * (j - i))
            i, prev = j, c
            continue
        if c == "\n":
            line += 1
        out.append(c)
        prev = c
        i += 1
    code = "".join(out)
    # The path of an #include "...": a name of the code, as that of an
    # #include <...> is.
    lines = code.split("\n")
    for number, line in enumerate(text.split("\n")):
        m = re.match(r'(\s*#\s*include\s*)"([^"]*)"', line)
        if m:
            lines[number] = line[:m.end()] + lines[number][m.end():]
    return "\n".join(lines), strings


def python_code(text):
    """Python TEXT with all but its names blanked (newlines kept), and its
    string literals as (line, text); None for a file that is not Python
    the tokenizer reads."""
    lines = text.split("\n")
    code = [[" "] * len(l) for l in lines]
    strings = []
    try:
        toks = list(tokenize.generate_tokens(io.StringIO(text).readline))
    except (tokenize.TokenError, SyntaxError):
        return None, []
    for tok in toks:
        if tok.type == tokenize.NAME:
            (r, c), (_, e) = tok.start, tok.end
            code[r - 1][c:e] = list(tok.string)
        elif tok.type == tokenize.STRING or tok.type == getattr(
                tokenize, "FSTRING_MIDDLE", -1):
            strings.append((tok.start[0], tok.string))
    return "\n".join("".join(l) for l in code), strings


def cmake_code(text):
    """CMake TEXT with its comments and quoted and bracket arguments
    blanked (newlines kept), and those arguments as (line, text)."""
    out, strings = [], []
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == "#":
            m = _CMAKE_BRACKET.match(text, i + 1)
            if m:
                close = "]" + m.group(1) + "]"
                j = text.find(close, m.end())
                j = n if j < 0 else j + len(close)
            else:
                j = text.find("\n", i)
                j = n if j < 0 else j
            out.append(_blank(text[i:j]))
            line += text.count("\n", i, j)
            i = j
            continue
        m = _CMAKE_BRACKET.match(text, i) if c == "[" else None
        if m and (i == 0 or text[i - 1] in " \t\n("):
            close = "]" + m.group(1) + "]"
            j = text.find(close, m.end())
            j = n if j < 0 else j + len(close)
            strings.append((line, text[m.end():max(m.end(), j - len(close))]))
            out.append(_blank(text[i:j]))
            line += text.count("\n", i, j)
            i = j
            continue
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            strings.append((line, text[i + 1:j - 1]))
            out.append(_blank(text[i:j]))
            line += text.count("\n", i, j)
            i = j
            continue
        if c == "\n":
            line += 1
        out.append(c)
        i += 1
    return "".join(out), strings


def code_of(path, text):
    """(code, strings) of a source PATH, or (None, []) for another file."""
    if _CPP.search(path):
        return cpp_code(text)
    if path.endswith(".py"):
        return python_code(text)
    if _BUILD_FILE.search(path):
        return cmake_code(text)
    return None, []


def word_hits(line):
    """The words of LINE that hold the earlier name: (start, end, word)."""
    out = {}
    for m in WORD.finditer(line):
        w = m.group(0)
        if w.lower() == OLD:
            continue
        # The extension of a file of the retired format: .OLD_2
        if line[m.start() - 1:m.start()] == "." and re.match(
                r"%s_\d+$" % OLD, w):
            continue
        out[m.span()] = w
    for m in JOINED.finditer(line):
        w = m.group(0).lstrip("-")
        if "-" in w:
            out[(m.end() - len(w), m.end())] = w
    return [(s, e, w) for (s, e), w in sorted(out.items())]


def line_hits(path, line, build_file):
    """The hits of the rules PATH, NAMESPACE, TARGET, WORD and the label
    rule of NAME on LINE: (start, end, what)."""
    hits = [(m.start(), m.end(), "path " + m.group(0))
            for m in PATH.finditer(line)]
    hits += [(m.start(), m.end(), "namespace " + m.group(0))
             for m in NAMESPACE.finditer(line)]
    if build_file:
        hits += [(m.start(1), m.end(1), "target " + m.group(1))
                 for m in TARGET.finditer(line)
                 if OLD in m.group(1).lower()]
    hits += [(s, e, "word " + w) for s, e, w in word_hits(line)]
    hits += [(m.start(), m.end(), "label " + m.group(0).strip())
             for m in LABEL.finditer(line)]
    return hits


def name_hits(path, text):
    """The hits of NAME in the code and the strings of a source:
    (line number, start, end, what)."""
    code, strings = code_of(path, text)
    out = []
    cmake = bool(_BUILD_FILE.search(path))
    if code is not None:
        for number, line in enumerate(code.split("\n"), 1):
            for m in ALONE.finditer(line):
                # In a build file, .OLD is the extension of a file.
                if cmake and line[m.start() - 1:m.start()] == ".":
                    continue
                out.append((number, m.start(), m.end(), "name " + m.group(0)))
    for number, s in strings:
        for m in TAG.finditer(s):
            out.append((number, -1, -1, "tag " + m.group(0)))
    return out


def file_hits(path):
    """The components of PATH that hold the earlier name: none for the
    extension of the name of a file of the retired format."""
    out = []
    parts = path.split("/")
    for i, part in enumerate(parts):
        if OLD not in part.lower():
            continue
        m = RETIRED_FILE.match(part) if i == len(parts) - 1 else None
        if m and OLD not in m.group(1).lower():
            continue
        out.append("/".join(parts[:i + 1]))
    return out


def directory_hits(paths):
    """The directories of the earlier name that hold a file of PATHS,
    each once, sorted."""
    found = set()
    for path in paths:
        parts = path.split("/")[:-1]
        for i, part in enumerate(parts):
            if part.lower() == OLD:
                found.add("/".join(parts[:i + 1]))
    return sorted(found)


def check_text(path, text):
    """The hits of the rules on the lines of TEXT, a file PATH, that
    ALLOWED does not keep: (line number, what, line)."""
    lines = text.split("\n")
    build_file = bool(_BUILD_FILE.search(path))
    out = []
    for number, line in enumerate(lines, 1):
        if OLD not in line.lower():
            continue
        for s, e, what in line_hits(path, line, build_file):
            if not allowed(path, line, s, e):
                out.append((number, what, line))
    for number, s, e, what in name_hits(path, text):
        line = lines[number - 1] if number <= len(lines) else ""
        if s >= 0 and allowed(path, line, s, e):
            continue
        out.append((number, what, line))
    return sorted(set(out))


def self_test():
    """The rules on cases that break them and cases that do not."""
    bad = []
    O, U = OLD, OLD.upper()

    def hits(path, text):
        return check_text(path, text)

    named = [  # (file, line): one hit each
        ("a.txt", O + "/src/a.cpp"), ("a.txt", "(" + O + "/CMakeLists.txt)"),
        ("a.txt", "${PROJECT_SOURCE_DIR}/" + O + "/tests/a.py"),
        ("a.md", "[`m`](../" + O + ")"), ("a.txt", "#include <tadah/" + O + "/a.h>"),
        ("a.cmake", "set(d ${W}/include/tadah/" + O + ")"),
        ("a.txt", 'p = root / "tadah" / "' + O + '"'),
        ("a.txt", "  " + O + "::Targets t;"), ("a.txt", "namespace tadah::" + O + " {"),
        ("a.cmake", "add_library(tadah." + O + "x ${SRC})"),
        ("a.h", "class " + U + "Targets;"), ("a.h", "#ifndef TADAH_" + U + "_A_H"),
        ("a.txt", "test_" + O + "_check.cpp"), ("a.txt", O + "target_corpus"),
        ("a.txt", "trees/" + O + "-data/ta"), ("a.txt", "--" + O + "-run DIR"),
        ("a.cmake", 'LABELS "' + O + ';e2e"'), ("a.md", "ctest -L " + O),
        ("a.cpp", 'TEST_CASE("x", "[' + U + '][a]") {}'),
        ("a.cpp", "#include <tadah/solvers/" + O + ".h>"),
        ("a.cpp", "fs::path " + O + " = d / name;"),
        ("a.py", "args." + O + " = 1"), ("a.cmake", "foreach(c " + O + " b)"),
        ("a.txt", "k" + O.capitalize() + "Retired"),
        ("a.cpp", '#include "' + O + '.h"'),
        ("a.txt", "the in-" + O + " pot"),
    ]
    for path, line in named:
        if not hits(path, line + "\n"):
            bad.append("named %s: %r -> %r" % (path, line, hits(path, line + "\n")))
    unnamed = [
        ("a.cpp", 'w("tadah ' + O + ' is retired");'),
        ("a.cpp", "// the " + U + " run, a comment"), ("a.txt", "tadah " + O + " -c config.train"),
        ("a.txt", "config." + O), ("a.txt", "expected/a/config." + O + "_2.dump"),
        ("a.cpp", 'f("--' + O + 'target", "' + U + 'TARGET");'),
        ("a.txt", "# " + U + "_BEST_LOSS 0.5"), ("a.txt", "old/" + O + ".html"),
        ("a.toml", '"' + O + '_examples.html"'), ("a.txt", "<workdir>/nfp"),
        ("a.txt", "solvers/src/nfp.cpp"), ("a.txt", "the non-" + U + " path"),
        ("a.cmake", 'message(STATUS "Tadah.' + U + ' version")'),
        ("a.py", "x = '" + O + "'  # " + O), ("a.cpp", 'r("' + O + '");'),
        ("a.txt", "differs from train/predict/" + O + " on that file"),
        ("tests/a.cmake", 'COMMAND "${EXE}" ' + O + ' -c a.train --' + O
         + 'target a.' + O),
        ("a.txt", O + "_run.log"), ("a.txt", r"r'\b" + O + r"\b'"), ("", ""),
    ]
    for path, line in unnamed:
        if hits(path, line + "\n"):
            bad.append("unnamed %s: %r -> %r" % (path, line, hits(path, line + "\n")))
    files = [("solvers/src/" + O + ".cpp", 1), ("a/" + O + "target_x/b.txt", 1),
             ("a/" + O + "-data/x." + O, 1), ("t/anneal." + O, 0),
             ("e/ta_anneal." + O + ".dump", 0), ("e/config." + O + "_2.stdout", 0),
             ("e/x_" + O + "_y." + O + ".dump", 1), ("docs/a.png", 0)]
    for path, n in files:
        if len(file_hits(path)) != n:
            bad.append("file %r -> %r" % (path, file_hits(path)))
    dirs = directory_hits([O + "/src/a.cpp", "a/" + O + "/b.txt",
                           "solvers/include/tadah/" + O + "/a.h",
                           "solvers/tests/" + O + "-data/a", O, U + "/x"])
    if dirs != [U, "a/" + O, O, "solvers/include/tadah/" + O]:
        bad.append("directories: %r" % dirs)
    for case in bad:
        print("check_internal_names.py: the rule misreads %s" % case)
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
    paths = [p for p in files_of(root, args.git)
             if os.path.isfile(os.path.join(root, p))]
    hits = 0
    for directory in directory_hits(paths):
        hits += 1
        print("%s/: a directory of the earlier name of the module"
              % directory)
    named = sorted(set(h for p in paths for h in file_hits(p))
                   - set(directory_hits(paths)))
    for name in named:
        hits += 1
        print("%s: a file or directory whose name holds the earlier name "
              "of the module" % name)
    read = files = 0
    for path in paths:
        with open(os.path.join(root, path), "rb") as f:
            data = f.read()
        if b"\0" in data:
            continue
        read += 1
        found = check_text(path, data.decode("utf-8", "replace"))
        if found:
            files += 1
        for number, what, line in found:
            hits += 1
            print("%s:%d: %s: %s" % (path, number, what, line.strip()[:160]))
    if hits:
        print("%d name(s) and line(s) hold the earlier name of the module "
              "(of %d files read; %d files)" % (hits, read, files))
        return 1
    print("no directory, file, path, namespace, build target, word, name, "
          "tag or label of the earlier name of the module in %d files"
          % read)
    return 0


if __name__ == "__main__":
    sys.exit(main())
