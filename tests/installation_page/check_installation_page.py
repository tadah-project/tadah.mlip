#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The command blocks of the Installation page, run as the page writes them.

    check_installation_page.py blocks
    check_installation_page.py arguments [the options of run]
    check_installation_page.py run --work DIR --cmake EXE --lammps DIR
        --tree NAME=DIR ... [--cc EXE] [--cxx EXE] [--c-launcher EXE]
        [--cxx-launcher EXE] [--mpi]

Every ``.. code-block:: bash`` of docs/source/installation.rst belongs to
the section or subsection of the label above it, and RUNS below says where
the blocks of each label run, and in which order: in the home directory,
in the clone that the first block makes (~/tadah.mlip), or in an empty
directory. A block that sets up a build of its own (a variant of the
default) runs as an alternative to the default build: the build
directories that its configure lines name (-B DIR) are removed first.

blocks: the page and RUNS agree, without running anything. It fails
unless every block of the page is in exactly one run and every run names
blocks of the page; the blocks are those that tests/doc_commands reads;
the clone of Tadah! names the repository at its default branch or at the
release tag of the version of the blueprint (v<version>); and the clone of
LAMMPS names the LAMMPS release of cmake/TadahSources.cmake, the one that
the build of tadah compiles; and a configure line with TADAH_LAMMPS_LIB is
followed in its block by `cmake --build` of its build directory, since a
library that does not fit is refused only at the link. Before that rule:
the variant with a LAMMPS library built separately was a configure line
alone, which passed on a machine with MPI, where the page's LAMMPS block
gives an MPI library that the default tadah does not link.

arguments: only the options are read, so that a build that passes one
this script refuses fails in a test that runs with the others.

run: every run, in the order of RUNS, each by bash with -e and pipefail,
the blocks of a run one after the other. HOME is DIR/home, and PATH starts
with DIR/shims and then ~/.local/bin, as the line that the install's
warning gives puts it. What the network would give comes from this build,
and nothing else is changed:
  - DIR/shims/git: `git clone` of the two addresses of the page makes the
    directory of the clone, the files of this repository (those git
    tracks, and those it does not ignore) or of the LAMMPS sources of
    --lammps, linked one by one; the reference a clone names is checked as
    under `blocks`. Any other git command is git's own; a clone of another
    address fails.
  - ~/tadah-sources is the directory that cmake/fetch_sources.cmake fills,
    as it leaves it: for each source of cmake/TadahSources.cmake its tree
    (--tree, --lammps) and its checksum. DIR/shims/cmake adds
    -DTADAH_SOURCES_DIR=~/tadah-sources in front of the options of a
    configure of Tadah! (a source directory that holds
    cmake/TadahSources.cmake), so a -DTADAH_SOURCES_DIR of the page's own
    line takes its place; any other command is CMake's own.
  - The compilers of this build (CC, CXX) and its compiler launchers
    (CMAKE_<LANG>_COMPILER_LAUNCHER, read by CMake from the environment);
    the variables that would put the headers or libraries of another
    installation in front of those of the page (CPATH, C_INCLUDE_PATH,
    CPLUS_INCLUDE_PATH, LIBRARY_PATH), and those of a calling make
    (MAKEFLAGS, MFLAGS, MAKELEVEL) or of CMake's defaults (CMAKE_GENERATOR,
    CMAKE_BUILD_PARALLEL_LEVEL), are removed. HWLOC_COMPONENTS is -gl:
    an MPI lmp (LAMMPS builds with MPI where it finds it) whose Open MPI
    waits at the start for an X display through hwloc's GL component
    stops there, and `lmp -h` never ends (Troubleshooting of the page).
  - Every proxy variable names a proxy of this check that refuses each
    request and records it.
It fails unless every block exits with status 0, the default block installs
~/.local/bin/tadah, `tadah --version` prints the version of the blueprint,
and the proxy receives no request: nothing of the page downloads. The run
of a label in NEEDS_MPI (the MPI build) needs an MPI library: without
--mpi (the build that runs the check found none) it is not run, and the
check says so.

Before the page was rewritten: fails, a block of the page belongs to no
run (the page ran `cmake ..` and `make install`, a block of the build
types, the MPI build with a LAMMPS library built by hand), and the clone
of LAMMPS named the branch stable.
"""

import argparse
import json
import os
import re
import shlex
import shutil
import stat
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.realpath(os.path.dirname(os.path.dirname(HERE)))
PAGE = os.path.join(REPOSITORY, "docs", "source", "installation.rst")
sys.path.insert(0, os.path.join(REPOSITORY, "tests", "doc_commands"))
sys.path.insert(0, os.path.join(REPOSITORY, "tests", "lammps_library"))
sys.path.insert(0, os.path.join(REPOSITORY, "docs", "source", "config"))
import doc_commands  # noqa: E402
import check_lammps_library as lammps_library  # noqa: E402
import blueprint_source  # noqa: E402

TADAH_URL = "https://github.com/tadah-project/tadah.mlip.git"
LAMMPS_URL = "https://github.com/lammps/lammps.git"
CLONE = "tadah.mlip"

# (label, numbers of its blocks or None for all, where they start, whether
# the build directories they configure are removed first), in the order of
# the runs. "home": the home directory; "clone": ~/tadah.mlip; "empty": an
# empty directory.
RUNS = (
    ("building_tadah", (0,), "home", False),       # clone, build, install
    ("building_tadah", (1,), "empty", False),      # the release's clone
    ("building_tadah", (2,), "clone", False),      # tadah --version
    ("installation_prefix", None, "clone", False),
    ("compiling_and_linking", None, "clone", False),
    ("installation_lammps", None, "home", False),
    ("installation_nfp", None, "clone", True),
    ("installation_solvers_mpi", None, "clone", True),
    ("installation_lammps_dir", None, "clone", True),
    ("installation_lammps_lib", None, "clone", True),
    ("installation_no_network", None, "clone", True),
    ("installation_distribution", None, "clone", True),
)
NEEDS_MPI = ("installation_solvers_mpi",)

DIRECTIVE = re.compile(r"^(\s*)\.\. code-block::\s*bash\s*$")
OPTION = re.compile(r"^\s*:[\w-]+:")
LABEL = re.compile(r"^\.\. _([A-Za-z0-9_-]+):\s*$")
REMOVED_ENVIRONMENT = ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH",
                       "LIBRARY_PATH", "MAKEFLAGS", "MFLAGS", "MAKELEVEL",
                       "CMAKE_GENERATOR", "CMAKE_BUILD_PARALLEL_LEVEL")

failures = []


def fail(text):
    failures.append(text)
    print("FAIL: " + text, flush=True)


def page_blocks(path=PAGE):
    """[(label, line, text)] of the bash blocks of the page: the label
    above the block, the line of its directive and its content, without
    the indentation of the directive's content."""
    with open(path, encoding="utf-8") as fh:
        lines = fh.read().splitlines()
    found = []
    label = None
    i = 0
    while i < len(lines):
        m = LABEL.match(lines[i])
        if m:
            label = m.group(1)
        m = DIRECTIVE.match(lines[i])
        i += 1
        if not m:
            continue
        line, indent = i, len(m.group(1))
        while (i < len(lines) and lines[i].strip() and
               len(lines[i]) - len(lines[i].lstrip()) > indent and
               OPTION.match(lines[i])):
            i += 1
        content = []
        while i < len(lines):
            text = lines[i]
            if text.strip() and len(text) - len(text.lstrip()) <= indent:
                break
            content.append(text)
            i += 1
        while content and not content[-1].strip():
            content.pop()
        while content and not content[0].strip():
            content.pop(0)
        cut = min(len(t) - len(t.lstrip()) for t in content if t.strip())
        found.append((label, line, "\n".join(t[cut:] for t in content)))
    return found


def by_label(blocks):
    labels = {}
    for label, line, text in blocks:
        labels.setdefault(label, []).append((line, text))
    return labels


def version():
    return blueprint_source.read_version(
        os.path.join(REPOSITORY, "core", blueprint_source.BLUEPRINT_REL))


def lammps_release():
    return lammps_library.sources_named()["lammps"][0]


def allowed_refs():
    """The references that a clone of each address may name."""
    return {TADAH_URL: [None, "v" + version()],
            LAMMPS_URL: [lammps_release()]}


def parse_clone(argv):
    """(address, reference or None, directory or None) of the words of a
    `git clone` command after `clone`; ValueError for an option this check
    does not know."""
    ref, positional = None, []
    i = 0
    while i < len(argv):
        word = argv[i]
        if word in ("--depth", "-b", "--branch"):
            if i + 1 == len(argv):
                raise ValueError("%s without a value" % word)
            if word != "--depth":
                ref = argv[i + 1]
            i += 2
            continue
        if word.startswith("--depth="):
            i += 1
            continue
        if word.startswith("--branch="):
            ref = word.split("=", 1)[1]
            i += 1
            continue
        if word.startswith("-"):
            raise ValueError("an option the check does not know: %s" % word)
        positional.append(word)
        i += 1
    if not 1 <= len(positional) <= 2:
        raise ValueError("expected an address and a directory at most: %s"
                         % positional)
    return positional[0], ref, (positional[1] if len(positional) == 2
                                else None)


def check_blocks():
    blocks = page_blocks(PAGE)
    read = [b.line for b in doc_commands.bash_blocks(PAGE)]
    if [line for _, line, _ in blocks] != read:
        fail("the blocks read here (lines %s) are not those that "
             "tests/doc_commands reads (lines %s)"
             % ([line for _, line, _ in blocks], read))
    labels = by_label(blocks)
    covered = {}
    for label, numbers, start, fresh in RUNS:
        if label not in labels:
            fail("RUNS names the label %s, which has no bash block on the "
                 "page" % label)
            continue
        for n in (numbers if numbers is not None
                  else range(len(labels[label]))):
            if n >= len(labels[label]):
                fail("RUNS names block %d of %s, which has %d"
                     % (n, label, len(labels[label])))
                continue
            covered.setdefault((label, n), []).append(start)
    for label, items in labels.items():
        for n, (line, _) in enumerate(items):
            runs = len(covered.get((label, n), []))
            if runs != 1:
                fail("the bash block at line %d (section %s) is in %d runs "
                     "of RUNS, expected one" % (line, label, runs))
    refs = allowed_refs()
    clones = 0
    for label, line, text in blocks:
        joined = text.replace("\\\n", " ")
        for row in joined.splitlines():
            words = shlex.split(row, comments=True)
            if words[:2] != ["git", "clone"]:
                continue
            clones += 1
            try:
                url, ref, _ = parse_clone(words[2:])
            except ValueError as error:
                fail("line %d: %s" % (line, error))
                continue
            if url not in refs:
                fail("line %d: a clone of %s, for which the check has no "
                     "sources" % (line, url))
            elif ref not in refs[url]:
                fail("line %d: the clone of %s names %s, expected one of %s"
                     % (line, url, ref, refs[url]))
    if clones != 3:
        fail("the page has %d clone commands, expected three (Tadah! at "
             "the default branch and at the release, and LAMMPS)" % clones)
    # A LAMMPS library that does not fit is refused only at the link: the
    # configure step accepts any static library file.
    for label, line, text in blocks:
        rows = [shlex.split(row, comments=True)
                for row in text.replace("\\\n", " ").splitlines()]
        built = {words[2] for words in rows
                 if words[:2] == ["cmake", "--build"] and len(words) > 2}
        for words in rows:
            if (words[:1] == ["cmake"] and "-B" in words[:-1] and
                    any(w.startswith("-DTADAH_LAMMPS_LIB=") for w in words)):
                directory = words[words.index("-B") + 1]
                if directory not in built:
                    fail("line %d: the configure with TADAH_LAMMPS_LIB of %s "
                         "is not followed by `cmake --build %s` in its "
                         "block: the link is what shows that the library "
                         "fits" % (line, directory, directory))
    print("%d bash blocks in %d runs" % (len(blocks), len(RUNS)), flush=True)
    return labels


# ------------------------------------------------------------------- run

GIT_SHIM = r'''#!%(python)s
"""git of the Installation page's check: a clone of the page's addresses
links the files of the sources that stand for them; any other command is
git's own."""
import json
import os
import sys
CONF = json.loads(%(conf)r)
sys.path.insert(0, CONF["here"])
from check_installation_page import parse_clone

argv = sys.argv[1:]
if argv[:1] != ["clone"]:
    os.execv(CONF["git"], [CONF["git"]] + argv)
try:
    url, ref, dest = parse_clone(argv[1:])
except ValueError as error:
    sys.exit("git clone (the check): %%s" %% error)
if url not in CONF["roots"]:
    sys.exit("git clone (the check): no sources stand for %%s" %% url)
if ref not in CONF["refs"][url]:
    sys.exit("git clone (the check): %%s names %%s, expected one of %%s"
             %% (url, ref, CONF["refs"][url]))
if dest is None:
    dest = os.path.basename(url)
    if dest.endswith(".git"):
        dest = dest[:-4]
if os.path.exists(dest):
    sys.exit("fatal: destination path '%%s' already exists" %% dest)
root = CONF["roots"][url]
with open(CONF["lists"][url], encoding="utf-8") as fh:
    files = [f for f in fh.read().split("\0") if f]
for rel in files:
    target = os.path.join(root, rel)
    if not os.path.lexists(target):
        continue
    path = os.path.join(dest, rel)
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    os.symlink(target, path)
print("Cloning into '%%s'... (the check: %%d files of %%s)"
      %% (dest, len(files), root), flush=True)
'''

CMAKE_SHIM = r'''#!%(python)s
"""cmake of the Installation page's check: a configure of Tadah! gets
-DTADAH_SOURCES_DIR=<the directory of the sources> before its own options;
any other command is CMake's own."""
import json
import os
import sys
CONF = json.loads(%(conf)r)
argv = sys.argv[1:]
source = None
for i, word in enumerate(argv):
    if word == "-S" and i + 1 < len(argv):
        source = argv[i + 1]
    elif word.startswith("-S") and len(word) > 2:
        source = word[2:]
if source is not None and os.path.isfile(
        os.path.join(os.path.abspath(source), "cmake", "TadahSources.cmake")):
    argv = ["-DTADAH_SOURCES_DIR=" + CONF["sources_dir"]] + argv
os.execv(CONF["cmake"], [CONF["cmake"]] + argv)
'''


def write_shim(path, template, conf):
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(template % {"python": sys.executable,
                             "conf": json.dumps(conf)})
    os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR | stat.S_IXGRP)


def file_list(path, root):
    with open(path, "w", encoding="utf-8") as fh:
        if root == REPOSITORY:
            out = subprocess.run(
                ["git", "-C", REPOSITORY, "ls-files", "-z", "--cached",
                 "--others", "--exclude-standard"],
                check=True, stdout=subprocess.PIPE).stdout.decode()
            fh.write(out)
            return
        for folder, dirs, files in os.walk(root):
            dirs[:] = sorted(d for d in dirs if d != ".git")
            for name in sorted(files):
                fh.write(os.path.relpath(os.path.join(folder, name), root)
                         + "\0")


def fill_sources(directory, trees):
    """The directory as cmake/fetch_sources.cmake leaves it."""
    os.makedirs(directory)
    for name, (_, _, checksum) in lammps_library.sources_named().items():
        os.symlink(trees[name], os.path.join(directory, name))
        with open(os.path.join(directory, name + ".sha256"), "w") as fh:
            fh.write(checksum + "\n")


def build_directories(texts, start, home):
    """The build directories (-B DIR) that the configure lines name: DIR
    relative to `start`, or under `home` when it starts with ~/, $HOME/ or
    ${HOME}/."""
    found = []
    for text in texts:
        for words in (shlex.split(row, comments=True)
                      for row in text.replace("\\\n", " ").splitlines()):
            for i, word in enumerate(words[:-1]):
                if word == "-B":
                    path = re.sub(r"^(~|\$HOME|\$\{HOME\})(?=/)", home,
                                  words[i + 1])
                    found.append(os.path.join(start, path))
    return found


def run_blocks(texts, cwd, environment):
    script = "set -e -o pipefail -x\n" + "\n".join(texts) + "\n"
    began = time.time()
    done = subprocess.run(["bash", "-c", script], cwd=cwd, env=environment,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = done.stdout.decode("utf-8", "replace")
    print(out, flush=True)
    return done.returncode, out, time.time() - began


def check_run(args, labels):
    work = os.path.realpath(args.work)
    shutil.rmtree(work, ignore_errors=True)
    home = os.path.join(work, "home")
    shims = os.path.join(work, "shims")
    os.makedirs(home)
    os.makedirs(shims)

    trees = {"lammps": os.path.realpath(args.lammps)}
    for item in args.tree:
        name, _, path = item.partition("=")
        trees[name.lower()] = os.path.realpath(path)
    for name in lammps_library.sources_named():
        if name not in trees or not os.path.isdir(trees[name]):
            sys.exit("no source tree of %s is given (--tree %s=DIR)"
                     % (name, name))
    sources_dir = os.path.join(home, "tadah-sources")
    fill_sources(sources_dir, trees)

    roots = {TADAH_URL: REPOSITORY, LAMMPS_URL: trees["lammps"]}
    lists = {}
    for url, root in roots.items():
        lists[url] = os.path.join(work, "files-%d" % len(lists))
        file_list(lists[url], root)
    git = shutil.which("git")
    if git is None:
        sys.exit("no git on PATH")
    write_shim(os.path.join(shims, "git"), GIT_SHIM,
               {"here": HERE, "git": git, "roots": roots, "lists": lists,
                "refs": allowed_refs()})
    write_shim(os.path.join(shims, "cmake"), CMAKE_SHIM,
               {"cmake": os.path.realpath(args.cmake),
                "sources_dir": sources_dir})

    with lammps_library.RecordingProxy() as proxy:
        environment = proxy.environment()
        for name in REMOVED_ENVIRONMENT:
            environment.pop(name, None)
        environment["HOME"] = home
        environment["HWLOC_COMPONENTS"] = "-gl"
        environment["PATH"] = os.pathsep.join(
            [shims, os.path.join(home, ".local", "bin"),
             os.environ.get("PATH", "")])
        for name, value in (("CC", args.cc), ("CXX", args.cxx),
                            ("CMAKE_C_COMPILER_LAUNCHER", args.c_launcher),
                            ("CMAKE_CXX_COMPILER_LAUNCHER",
                             args.cxx_launcher)):
            if value:
                environment[name] = value

        clone = os.path.join(home, CLONE)
        for label, numbers, start, fresh in RUNS:
            items = labels[label]
            chosen = [items[n] for n in (numbers if numbers is not None
                                         else range(len(items)))]
            lines = ", ".join(str(line) for line, _ in chosen)
            texts = [text for _, text in chosen]
            if label in NEEDS_MPI and not args.mpi:
                print("== %s (line %s): not run, the build that runs the "
                      "check found no MPI" % (label, lines), flush=True)
                continue
            if start == "home":
                cwd = home
            elif start == "clone":
                cwd = clone
            else:
                cwd = os.path.join(work, "empty-%d" % chosen[0][0])
                os.makedirs(cwd)
            if not os.path.isdir(cwd):
                fail("%s (line %s): %s, where the blocks run, does not exist"
                     % (label, lines, cwd))
                break
            if fresh:
                for directory in build_directories(texts, cwd, home):
                    shutil.rmtree(directory, ignore_errors=True)
            print("== %s (line %s), in %s" % (label, lines, cwd), flush=True)
            status, out, seconds = run_blocks(texts, cwd, environment)
            print("== %s (line %s): exit %d after %.0f s"
                  % (label, lines, status, seconds), flush=True)
            if status != 0:
                fail("%s: the blocks at line %s exit with %d"
                     % (label, lines, status))
                break
            if (label, numbers) == ("building_tadah", (0,)):
                tadah = os.path.join(home, ".local", "bin", "tadah")
                if not os.access(tadah, os.X_OK):
                    fail("the default block installed no %s" % tadah)
                    break
            if (label, numbers) == ("building_tadah", (2,)):
                if version() not in out:
                    fail("tadah --version does not print %s" % version())
        for request in proxy.requests:
            fail("a download was tried through the proxy: %s" % request)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("case", choices=("blocks", "run", "arguments"))
    parser.add_argument("--work")
    parser.add_argument("--cmake")
    parser.add_argument("--lammps")
    parser.add_argument("--tree", action="append", default=[],
                        metavar="NAME=DIR")
    parser.add_argument("--cc")
    parser.add_argument("--cxx")
    parser.add_argument("--c-launcher")
    parser.add_argument("--cxx-launcher")
    parser.add_argument("--mpi", action="store_true")
    args = parser.parse_args()
    if args.case == "arguments":
        print("passed", flush=True)
        return
    labels = check_blocks()
    if args.case == "run" and not failures:
        for option in ("work", "cmake", "lammps"):
            if not getattr(args, option):
                sys.exit("run needs --%s" % option)
        check_run(args, labels)
    if failures:
        sys.exit("%d check(s) failed" % len(failures))
    print("passed", flush=True)


if __name__ == "__main__":
    main()
