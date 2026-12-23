#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The default build: its options, its install prefix and what it installs.

    check_default_build.py configure --preset FILE --work DIR --cmake EXE
        --generator NAME
    check_default_build.py no_openmp --preset FILE --work DIR --cmake EXE
        --generator NAME --cxx COMPILER
    check_default_build.py docs_only --preset FILE --work DIR --cmake EXE
        --generator NAME
    check_default_build.py no_doxygen --preset FILE --work DIR --cmake EXE
        --generator NAME
    check_default_build.py retired --preset FILE --work DIR --cmake EXE
        --generator NAME
    check_default_build.py value_checks --preset FILE --work DIR --cmake EXE
        --generator NAME --ctest EXE [--cxx-flags FLAGS]
    check_default_build.py install --build-dir DIR --work DIR --cmake EXE
        [--config NAME]

Every configure here is made in a scratch directory under DIR, without
building, from the initial cache FILE (the compilers, hints and dependency
sources of the build that runs the check; nothing is downloaded) less the
options that the check is about: the Tadah! options, the install prefix,
the shared libraries and the options of the LAMMPS library. HOME is
DIR/home, and PATH is that of the environment (which holds no directory
under DIR), with the bin of the prefix under test in front where a case
says so.

configure (a build with nested fitting, whose initial cache names LAMMPS
sources): the repository is configured twice. It fails unless
  - without options, the cache holds TADAH_ENABLE_SOLVERS=ON,
    TADAH_ENABLE_OPENMP=ON, TADAH_SOLVERS_MPI=OFF, TADAH_MARCH_NATIVE=OFF and
    TADAH_ENABLE_FAST_MATH=OFF and CMAKE_INSTALL_PREFIX=$HOME/.local, no
    source is compiled with -march=native, -ffast-math,
    -fno-finite-math-only or the definition TADAH_MARCH_NATIVE or
    TADAH_FAST_MATH, no link line holds -ffast-math, every source of the
    LAMMPS library is compiled with the OpenMP flag of the cache and the
    MPI stubs of LAMMPS (src/STUBS), and the output holds one warning that
    $HOME/.local/bin is not on PATH, with the line that adds it, the
    commands of the Installation page with the build directory as seen
    from the source directory (cmake --build, cmake --install, ctest
    --test-dir, and, where Doxygen is found, cmake --build ... --target
    docs: without it, that the target needs it), and no `make install`,
    `make test` or `cmake ..`, and neither the output nor the help of
    TADAH_ENABLE_SOLVERS in the cache names the retired command `tadah hpo`
    (nested fitting is a FITMODE block of `tadah train`), and no other
    CMake warning (CMake Warning,
    CMake Warning (dev), CMake Deprecation Warning) at a file of the
    repository, such as that of CMake 3.31 and later for the CMake 3.5 that
    the CMakeLists.txt of toml11 asks for (which CMake 3.31 itself still
    prints: it has no CMAKE_POLICY_VERSION_MINIMUM);
  - with -DCMAKE_INSTALL_PREFIX=DIR/prefix, -DTADAH_MARCH_NATIVE=ON and
    -DTADAH_ENABLE_FAST_MATH=ON, and DIR/prefix/bin on PATH, the cache keeps
    that prefix, the output holds no such warning and no warning that
    TADAH_ENABLE_FAST_MATH is removed, every source of Tadah! (outside
    external/) is compiled with -march=native, -ffast-math,
    -fno-finite-math-only and the definitions TADAH_MARCH_NATIVE and
    TADAH_FAST_MATH (with which a test of exact results compares within a
    tolerance), every source of the LAMMPS library that the build compiles
    (the target lammps: those of LAMMPS and of the pair style) with
    -march=native, -ffast-math and -fno-finite-math-only, no other source
    with any of these flags, and no link line holds -ffast-math (a link
    with it adds, with GCC, a start file that flushes subnormal numbers to
    zero), and no CMake warning at a file of the repository. A test program compiled with -ffast-math on purpose (OWN_FAST_MATH,
    the property TADAH_OWN_FAST_MATH) has -ffast-math in both configures and
    neither -fno-finite-math-only nor TADAH_FAST_MATH in either.
    A compiler without -march=native, or without -ffast-math or
    -fno-finite-math-only (the cache entries TADAH_COMPILER_HAS_*), gets
    none of those flags.

no_openmp: COMPILER behind a wrapper that refuses every OpenMP flag (as a
compiler without OpenMP does). Without options the configure stops with one
error that names -DTADAH_ENABLE_OPENMP=OFF, before any module of Tadah! is
added; with -DTADAH_ENABLE_OPENMP=OFF (and -DTADAH_ENABLE_SOLVERS=OFF, which
needs no LAMMPS) the same compiler configures.

docs_only: the configure of the documentation host, -DTADAH_BUILD_DOCS_ONLY=ON
and nothing else, with downloads on (FETCHCONTENT_FULLY_DISCONNECTED=OFF),
every proxy variable naming a closed port of this machine, and neither the
sources of LAMMPS nor those of dlib and NLopt in the initial
cache: it passes, the cache holds TADAH_ENABLE_SOLVERS=ON (the default), and
the build tree holds nothing of LAMMPS or of the two libraries (no
_deps/<name>-* entry and no directory lammps). A configure that added one of
them would have to download it, and stop.

no_doxygen: two configures without Doxygen
(-DCMAKE_DISABLE_FIND_PACKAGE_Doxygen=TRUE, and no entry of Doxygen in the
initial cache), one of the programs
(-DTADAH_ENABLE_SOLVERS=OFF, which needs no LAMMPS) and one with
-DTADAH_BUILD_DOCS_ONLY=ON, pass. The closing table of each says that the
target docs needs Doxygen, which was not found, and does not name the command
that builds it; the target docs then fails with a message that says the same
and that the configure step must run again, and tries to run no program.

retired: each build option that another name replaced (RETIRED_OPTIONS),
given on the configure line, stops the configure step with one error that
names the option that replaces it, with the value given, and -U with the
old name, which removes it from the cache of a build directory configured
with it; no module of Tadah! is added before. The configure again in the
same build directory, with that -U and -DTADAH_ENABLE_SOLVERS=OFF (which
needs no LAMMPS), passes.

value_checks: which builds compare the values that tadah writes within a
tolerance. The repository is configured with its tests and without nested
fitting (no LAMMPS to configure), with FLAGS, the CMAKE_CXX_FLAGS of the
build that runs the check, less those that name a processor or fast math.
It fails unless every test that takes --inexact-build, as ctest
--show-only=json-v1 lists its command, has it OFF, the seven value checks
(VALUE_CHECKS) among them and the two tests that hold them exact
(EXACT_CHECKS) beside them; and unless the same configure with
-march=x86-64-v3, a baseline with FMA (left out for a compiler that does
not take it), and one with -ffast-math added to CMAKE_CXX_FLAGS has it ON
in every such test and neither of the two tests.

install: the build DIR is installed (cmake --install --prefix) into
DIR/prefix, empty, twice. It fails unless the first install, with
DIR/prefix/bin not on PATH, prints one warning that names that directory,
and the second, with it on PATH, none; and unless the prefix holds
bin/tadah, the libraries of core, models and mlip with their headers under
include/tadah/<module>, and the headers of toml11 (include/toml.hpp,
include/toml/), which those of core include, share/doc/tadah/LICENSE, a
copy of LICENSE, and share/doc/tadah/THIRD-PARTY-NOTICES.txt, and no other
file (a shared build also the shared libraries that tadah loads: those of
md and of nested fitting, libtadah.solvers, and of NLopt). The notices hold, of the entries of
cmake/third_party_notices.cmake, the name and the licence of each that
this build compiles (WHEN holds for the values of its cache) and the text
of each of its licence files (in the repository, or in the source tree
that the cache names), and the name of no other. And each third-party
file that the objects of this build were compiled from or include (their
dependency files; tests and benchmarks aside) and whose text asks a
binary copy for its notice (the BSD clause on binary forms, the MIT
clause on copies, Apache-2.0, an SPDX identifier of MIT, BSD or Apache)
has the holders of its copyright lines named in the notices.
"""

import argparse
import json
import os
import re
import shlex
import shutil
import socket
import stat
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.realpath(os.path.dirname(os.path.dirname(HERE)))
PROXY_VARIABLES = ("http_proxy", "https_proxy", "ftp_proxy", "all_proxy",
                   "HTTP_PROXY", "HTTPS_PROXY", "FTP_PROXY", "ALL_PROXY")
NOT_ON_PATH = "where the install puts tadah, is not on PATH"
NO_DOXYGEN = "The target docs needs Doxygen, which was not found"

# Cache entries of the initial cache that the configures here leave to
# the build files (their defaults are under test), or that a build of
# LAMMPS has.
NOT_TAKEN = (
    "TADAH_ENABLE_SOLVERS|TADAH_ENABLE_OPENMP|TADAH_SOLVERS_MPI|"
    "TADAH_MARCH_NATIVE|TADAH_ENABLE_FAST_MATH|TADAH_BUILD_DOCS_ONLY|TADAH_ENABLE_ASAN|"
    "TADAH_USE_ASAN|TADAH_ENABLE_PROFILING|TADAH_LAMMPS_LIB|TADAH_LAMMPS_LIBS|"
    "TADAH_LAMMPS_BUILD_DIR|TADAH_LAMMPS_SOURCE_DIR|BUILD_SHARED_LIBS|"
    "CMAKE_INSTALL_PREFIX|CMAKE_POSITION_INDEPENDENT_CODE|"
    "CMAKE_INTERPROCEDURAL_OPTIMIZATION|BUILD_MPI|BUILD_OMP|PKG_.*|LAMMPS_.*|"
    "DOWNLOAD_.*|WITH_.*")

# The flags and the definitions of TADAH_MARCH_NATIVE and
# TADAH_ENABLE_FAST_MATH.
OPTION_FLAGS = ["-march=native", "-ffast-math", "-fno-finite-math-only"]
OPTION_DEFINITIONS = ["-DTADAH_MARCH_NATIVE", "-DTADAH_FAST_MATH"]
# Test programs compiled with -ffast-math (finite math only) on purpose,
# with the property TADAH_OWN_FAST_MATH: TADAH_ENABLE_FAST_MATH leaves
# them, and they have -ffast-math with and without it.
OWN_FAST_MATH = ("test_tadah.lammps_fast_math",)

failures = []


def fail(text):
    failures.append(text)
    print("FAIL: " + text, flush=True)


def run(command, env=None):
    """(exit status, output) of `command`."""
    done = subprocess.run(command, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, env=env)
    return done.returncode, done.stdout.decode("utf-8", "replace")


def new_directory(path):
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


def write_preset(args, name, also_unset="", extra=""):
    """The initial cache FILE less NOT_TAKEN (and `also_unset`), then
    `extra`, written to DIR/<name>."""
    pattern = NOT_TAKEN + ("|" + also_unset if also_unset else "")
    path = os.path.join(args.work, name)
    with open(path, "w") as out:
        out.write(
            "include([==[%s]==])\n"
            "get_cmake_property(_names CACHE_VARIABLES)\n"
            "foreach(_name IN LISTS _names)\n"
            "  if(_name MATCHES \"^(%s)$\")\n"
            "    unset(${_name} CACHE)\n"
            "  endif()\n"
            "endforeach()\n%s"
            % (os.path.abspath(args.preset), pattern, extra))
    return path


def environment(args, path_first=None):
    """The environment of a configure or an install: HOME is DIR/home, and
    PATH that of this process, with `path_first` in front of it."""
    env = dict(os.environ,
               HOME=os.path.join(os.path.realpath(args.work), "home"))
    dirs = [d for d in env.get("PATH", "").split(os.pathsep) if d]
    if path_first:
        dirs.insert(0, path_first)
    env["PATH"] = os.pathsep.join(dirs)
    return env


def configure(args, build, options, env, preset, must_pass=True):
    command = [args.cmake, "-S", REPOSITORY, "-B", build, "-G",
               args.generator]
    if preset:
        command += ["-C", preset]
    command += options
    status, out = run(command, env=env)
    if must_pass and status != 0:
        sys.exit("the configure step failed (exit %d): %s\n%s"
                 % (status, " ".join(command), out))
    return status, out


def cache(build):
    """The cache of `build`: name -> value."""
    entries = {}
    with open(os.path.join(build, "CMakeCache.txt"), errors="replace") as f:
        for line in f:
            m = re.match(r"^([^#/][^:=]*):[A-Z]+=(.*)$", line.rstrip("\n"))
            if m:
                entries[m.group(1)] = m.group(2)
    return entries


def compile_commands(build):
    """[(source, target, command)] of the build's compile_commands.json."""
    with open(os.path.join(build, "compile_commands.json")) as f:
        entries = json.load(f)
    found = []
    for entry in entries:
        command = entry.get("command")
        if command is None:
            command = " ".join(shlex.quote(a) for a in entry["arguments"])
        source = os.path.realpath(os.path.join(entry["directory"],
                                               entry["file"]))
        m = re.search(r"CMakeFiles/([^/ ]+)\.dir/", command)
        found.append((source, m.group(1) if m else "?", command))
    return found


def link_commands(build):
    """[(target, command)] of the build's link steps: the link.txt of each
    target (Makefile generators) or the variables of each link statement
    of build.ninja (Ninja)."""
    found = []
    for root, _, files in os.walk(build):
        if "link.txt" in files and root.endswith(".dir"):
            with open(os.path.join(root, "link.txt"), errors="replace") as f:
                found.append((os.path.basename(root)[:-len(".dir")],
                              f.read()))
    ninja = os.path.join(build, "build.ninja")
    if os.path.exists(ninja):
        target = None
        lines = []
        with open(ninja, errors="replace") as f:
            for line in f:
                if line.startswith("build "):
                    if target is not None:
                        found.append((target, " ".join(lines)))
                    target = line if "LINKER__" in line else None
                    lines = [line.strip()]
                elif target is not None and line.startswith("  "):
                    lines.append(line.strip())
        if target is not None:
            found.append((target, " ".join(lines)))
    return found


def inside(path, root):
    return path == root or path.startswith(root.rstrip("/") + "/")


def words(command):
    return shlex.split(command)


def expect_cache(name, entries, expected):
    for entry, value in expected.items():
        if entries.get(entry) != value:
            fail("%s: the cache holds %s=%r, expected %r"
                 % (name, entry, entries.get(entry), value))


def flat(out):
    """`out` with each run of white space as one space: CMake wraps the
    text of a warning at about 77 columns, so a phrase of it can be split
    over two lines (where, depends on the length of a path before it)."""
    return " ".join(out.split())


def warnings_not_on_path(out):
    """The warnings that the bin of the install prefix is not on PATH."""
    return flat(out).count(NOT_ON_PATH)


def in_build_tree(path):
    """Whether a directory above `path` holds a CMakeCache.txt (a file of a
    build tree, such as a dependency's sources under _deps)."""
    directory = os.path.dirname(path)
    while True:
        if os.path.exists(os.path.join(directory, "CMakeCache.txt")):
            return True
        parent = os.path.dirname(directory)
        if parent == directory:
            return False
        directory = parent


def repository_warnings(out):
    """[(file, text)] of the CMake warnings in `out` (CMake Warning, CMake
    Warning (dev), CMake Deprecation Warning) at a file of the repository
    (a path relative to it, or one under it outside a build tree), but the
    warning that the bin of the install prefix is not on PATH. The text of
    a warning runs to the next line of CMake (`-- ` or `CMake `)."""
    found = []
    lines = out.splitlines()
    for i, line in enumerate(lines):
        m = re.match(r"^CMake (?:Deprecation )?Warning(?: \(dev\))? at "
                     r"(.+?):\d+ \(", line)
        if not m:
            continue
        path = m.group(1)
        if not os.path.isabs(path):
            path = os.path.join(REPOSITORY, path)
        path = os.path.realpath(path)
        if not inside(path, REPOSITORY) or in_build_tree(path):
            continue
        text = [line]
        for following in lines[i + 1:]:
            if following.startswith(("-- ", "CMake ")):
                break
            text.append(following)
        text = "\n".join(text).strip()
        if NOT_ON_PATH not in flat(text):
            found.append((os.path.relpath(path, REPOSITORY), text))
    return found


# The CMakeLists.txt of toml11 asks for CMake 3.5. CMake 3.31 and later
# print a deprecation warning for it; core/CMakeLists.txt sets
# CMAKE_POLICY_VERSION_MINIMUM for that directory, which CMake 4.0 and
# later read. CMake 3.31 still prints it: only an edit of toml11 removes it.
TOML11_MINIMUM = os.path.join("core", "external", "toml11", "CMakeLists.txt")


def cmake_version(args):
    """(major, minor) of the CMake that configures."""
    _, out = run([args.cmake, "--version"])
    m = re.search(r"version (\d+)\.(\d+)", out)
    if not m:
        sys.exit("%s --version does not name a version:\n%s"
                 % (args.cmake, out))
    return int(m.group(1)), int(m.group(2))


def expect_no_repository_warning(name, out, args):
    cmake_3_31 = (3, 31) <= cmake_version(args) < (4, 0)
    for path, text in repository_warnings(out):
        if (cmake_3_31 and path == TOML11_MINIMUM
                and "(cmake_minimum_required)" in text):
            continue
        fail("%s: the configure printed a warning at %s, a file of the "
             "repository:\n%s" % (name, path, text))


def expect_no_doxygen_table(name, out):
    """The closing table of a configure that did not find Doxygen."""
    text = flat(out.replace("\n--", "\n"))
    if NO_DOXYGEN not in text:
        fail("%s: the closing table does not say '%s':\n%s"
             % (name, NO_DOXYGEN, out[-3000:]))
    if "--target docs" in text:
        fail("%s: the closing table names the command of the target docs, "
             "which needs Doxygen:\n%s" % (name, out[-3000:]))


# ---------------------------------------------------------------- configure

def check_configure(args):
    work = os.path.realpath(args.work)
    home = os.path.join(work, "home")
    os.makedirs(home, exist_ok=True)
    preset = write_preset(args, "preset.cmake")

    # 1. without options
    a = os.path.join(work, "defaults")
    shutil.rmtree(a, ignore_errors=True)
    _, out = configure(args, a, [], environment(args), preset)
    entries = cache(a)
    prefix = os.path.join(home, ".local")
    expect_cache("without options", entries, {
        "TADAH_ENABLE_SOLVERS": "ON", "TADAH_ENABLE_OPENMP": "ON",
        "TADAH_SOLVERS_MPI": "OFF", "TADAH_MARCH_NATIVE": "OFF",
        "TADAH_ENABLE_FAST_MATH": "OFF", "CMAKE_INSTALL_PREFIX": prefix})

    lammps = os.path.realpath(entries.get("TADAH_LAMMPS_DIR", "") or "/-")
    openmp = entries.get("OpenMP_CXX_FLAGS", "")
    stubs = os.path.join(lammps, "src", "STUBS")
    nlammps = 0
    wrong = []
    for source, target, command in compile_commands(a):
        flags = words(command)
        if target in OWN_FAST_MATH:
            check_own_fast_math("without options", source, target, flags,
                                command, [])
            continue
        if set(flags) & set(OPTION_FLAGS + OPTION_DEFINITIONS):
            fail("without options: %s (%s) is compiled with an option of "
                 "TADAH_MARCH_NATIVE or TADAH_ENABLE_FAST_MATH:\n  %s"
                 % (source, target, command))
        if not inside(source, lammps) or target != "lammps":
            continue
        nlammps += 1
        if (not openmp or openmp not in flags
                or not any(f.endswith(stubs) for f in flags)):
            wrong.append((source, command))
    if nlammps == 0:
        fail("without options: no source of the LAMMPS library (target "
             "lammps, sources in %s) is compiled" % lammps)
    for source, command in wrong[:3]:
        fail("without options: %s of the LAMMPS library is not compiled with "
             "OpenMP (%r) and the MPI stubs (%s):\n  %s"
             % (source, openmp, stubs, command))
    if len(wrong) > 3:
        fail("... and %d more such sources" % (len(wrong) - 3))
    check_links("without options", a)

    bin_dir = os.path.join(prefix, "bin")
    n = warnings_not_on_path(out)
    if n != 1:
        fail("without options: the configure printed %d warnings that the "
             "bin of the prefix is not on PATH, expected one:\n%s"
             % (n, out[-3000:]))
    elif bin_dir not in out or ('export PATH="%s:$PATH"' % bin_dir) not in out:
        fail("without options: the warning does not name %s and the line "
             "export PATH=\"%s:$PATH\":\n%s" % (bin_dir, bin_dir, out[-3000:]))
    expect_no_repository_warning("without options", out, args)

    rel = os.path.relpath(a, REPOSITORY)
    commands = ["cmake --build %s --parallel" % rel,
                "cmake --install %s" % rel,
                "ctest --test-dir %s" % rel]
    doxygen = entries.get("DOXYGEN_EXECUTABLE", "")
    if doxygen and not doxygen.endswith("NOTFOUND"):
        commands.append("cmake --build %s --target docs" % rel)
    else:
        expect_no_doxygen_table("without options", out)
    for command in commands:
        if not re.search(r"(?m)^-- +%s$" % re.escape(command), out):
            fail("without options: the closing table does not name the "
                 "command '%s'" % command)
    for old in ("make install", "make test", "cmake .."):
        if old in out:
            fail("without options: the output names '%s'" % old)
    # The retired command: nested fitting is a FITMODE block of tadah train.
    if "tadah hpo" in out:
        fail("without options: the output names the retired command "
             "'tadah hpo':\n%s" % "\n".join(
                 line for line in out.splitlines() if "tadah hpo" in line))
    with open(os.path.join(a, "CMakeCache.txt")) as f:
        help_lines = re.findall(r"(?m)^((?://.*\n)+)TADAH_ENABLE_SOLVERS:",
                                f.read())
    if not help_lines or "tadah hpo" in help_lines[0]:
        fail("without options: the help of TADAH_ENABLE_SOLVERS in the cache "
             "names the retired command 'tadah hpo', or there is none: %s"
             % help_lines)
    print("without options: the cache holds the defaults, %d sources of the "
          "LAMMPS library compiled with OpenMP and the MPI stubs"
          % nlammps, flush=True)

    # 2. a prefix, -march=native and fast math
    b = os.path.join(work, "options")
    shutil.rmtree(b, ignore_errors=True)
    given = os.path.join(work, "prefix")
    _, out = configure(
        args, b, ["-DCMAKE_INSTALL_PREFIX=" + given,
                  "-DTADAH_MARCH_NATIVE=ON", "-DTADAH_ENABLE_FAST_MATH=ON"],
        environment(args, os.path.join(given, "bin")), preset)
    entries = cache(b)
    expect_cache("with options", entries, {
        "CMAKE_INSTALL_PREFIX": given, "TADAH_MARCH_NATIVE": "ON",
        "TADAH_ENABLE_FAST_MATH": "ON"})
    if warnings_not_on_path(out):
        fail("with options: the configure warned that the bin of the prefix "
             "is not on PATH, which holds it")
    expect_no_repository_warning("with options", out, args)
    native = entries.get("TADAH_COMPILER_HAS_MARCH_NATIVE") == "1"
    fast = (entries.get("TADAH_COMPILER_HAS_FAST_MATH") == "1" and
            entries.get("TADAH_COMPILER_HAS_NO_FINITE_MATH_ONLY") == "1")
    # The flags (and definitions) that a source of Tadah! and one of the
    # LAMMPS library built here must have, as this compiler allows.
    own = (["-march=native"] if native else []) + \
          (["-ffast-math", "-fno-finite-math-only"] if fast else [])
    own_definitions = (["-DTADAH_MARCH_NATIVE"] if native else []) + \
                      (["-DTADAH_FAST_MATH"] if fast else [])
    lammps = os.path.realpath(entries.get("TADAH_LAMMPS_DIR", "") or "/-")
    ntadah = 0
    nlammps = 0
    for source, target, command in compile_commands(b):
        flags = words(command)
        present = set(flags) & set(OPTION_FLAGS)
        if target in OWN_FAST_MATH:
            check_own_fast_math("with options", source, target, flags,
                                command, ["-march=native"] if native else [])
            continue
        if target == "lammps":
            nlammps += 1
            if present != set(own):
                fail("with options: %s of the LAMMPS library built here is "
                     "compiled with %s, expected %s:\n  %s"
                     % (source, sorted(present), own, command))
            continue
        if inside(source, lammps):
            if present:
                fail("with options: %s of LAMMPS (%s, not the library) is "
                     "compiled with %s" % (source, target, sorted(present)))
            continue
        if inside(source, work):
            continue  # generated in the build tree
        if (not inside(source, REPOSITORY)
                or "/external/" in source[len(REPOSITORY):]):
            if present:
                fail("with options: %s (%s), not a source of Tadah!, is "
                     "compiled with %s" % (source, target, sorted(present)))
            continue
        ntadah += 1
        missing = [f for f in own + own_definitions if f not in flags]
        extra = present - set(own)
        if missing or extra:
            fail("with options: %s (%s) is compiled without %s and with %s, "
                 "for this compiler:\n  %s"
                 % (source, target, missing, sorted(extra), command))
    if ntadah == 0 or nlammps == 0:
        fail("with options: %d sources of Tadah! and %d of the LAMMPS "
             "library are compiled" % (ntadah, nlammps))
    check_links("with options", b)
    if "TADAH_ENABLE_FAST_MATH is removed" in flat(out):
        fail("with options: the configure warned that "
             "TADAH_ENABLE_FAST_MATH is removed")
    print("with options: the prefix is kept, %d sources of Tadah! and %d of "
          "the LAMMPS library compiled with %s, no link line with -ffast-math"
          % (ntadah, nlammps, " ".join(own) or
             "none of them (the compiler has neither -march=native nor "
             "-ffast-math)"), flush=True)


def check_own_fast_math(name, source, target, flags, command, native):
    """A source of a target of OWN_FAST_MATH: compiled with -ffast-math
    and `native`, without -fno-finite-math-only and the definition
    TADAH_FAST_MATH (TADAH_ENABLE_FAST_MATH leaves it)."""
    present = set(flags) & set(OPTION_FLAGS + OPTION_DEFINITIONS)
    expected = set(["-ffast-math"] + native)
    if present != expected:
        fail("%s: %s (%s, compiled with -ffast-math on purpose) is compiled "
             "with %s, expected %s:\n  %s"
             % (name, source, target, sorted(present), sorted(expected),
                command))


def check_links(name, build):
    """No link line of `build` holds -ffast-math."""
    links = link_commands(build)
    if not links:
        fail("%s: no link step found in %s" % (name, build))
    for target, command in links:
        if "-ffast-math" in words(command):
            fail("%s: the link of %s holds -ffast-math:\n  %s"
                 % (name, target, command))


# ---------------------------------------------------------------- no_openmp

def check_no_openmp(args):
    work = os.path.realpath(args.work)
    os.makedirs(os.path.join(work, "home"), exist_ok=True)
    wrapper = os.path.join(work, "c++-without-openmp")
    with open(wrapper, "w") as out:
        out.write(
            "#!/bin/sh\n"
            "# A C++ compiler without OpenMP: refuses every OpenMP flag.\n"
            "for a in \"$@\"; do\n"
            "  case \"$a\" in\n"
            "    -fopenmp*|-qopenmp*|-openmp*|-xopenmp*|-mp)\n"
            "      echo \"c++: error: unrecognized option '$a'\" >&2\n"
            "      exit 1;;\n"
            "  esac\n"
            "done\n"
            "exec %s \"$@\"\n" % shlex.quote(args.cxx))
    os.chmod(wrapper, os.stat(wrapper).st_mode | stat.S_IXUSR)
    preset = write_preset(args, "preset.cmake",
                          "CMAKE_CXX_COMPILER|OpenMP_.*")

    a = os.path.join(work, "default")
    shutil.rmtree(a, ignore_errors=True)
    status, out = configure(args, a, ["-DCMAKE_CXX_COMPILER=" + wrapper],
                            environment(args), preset, must_pass=False)
    errors = out.count("CMake Error")
    if status == 0:
        fail("the configure passed with a compiler without OpenMP")
    elif errors != 1 or "-DTADAH_ENABLE_OPENMP=OFF" not in out:
        fail("the configure stopped with %d errors, expected one that names "
             "-DTADAH_ENABLE_OPENMP=OFF:\n%s" % (errors, out[-3000:]))
    if "Tadah! module" in out:
        fail("the configure added a module of Tadah! before it stopped:\n%s"
             % out[-3000:])

    b = os.path.join(work, "without_openmp")
    shutil.rmtree(b, ignore_errors=True)
    status, out = configure(args, b, ["-DCMAKE_CXX_COMPILER=" + wrapper,
                                      "-DTADAH_ENABLE_OPENMP=OFF",
                                      "-DTADAH_ENABLE_SOLVERS=OFF"],
                            environment(args), preset, must_pass=False)
    if status != 0:
        fail("with -DTADAH_ENABLE_OPENMP=OFF the configure failed (exit %d):"
             "\n%s" % (status, out[-3000:]))
    print("a compiler without OpenMP: one error naming "
          "-DTADAH_ENABLE_OPENMP=OFF; with it, the configure passes",
          flush=True)


# ---------------------------------------------------------------- docs_only

def closed_port():
    """A port of this machine on which nothing listens."""
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def check_docs_only(args):
    work = os.path.realpath(args.work)
    os.makedirs(os.path.join(work, "home"), exist_ok=True)
    preset = write_preset(
        args, "preset.cmake",
        "TADAH_LAMMPS_DIR|FETCHCONTENT_SOURCE_DIR_(DLIB|NLOPT)|"
        "FETCHCONTENT_FULLY_DISCONNECTED|NLopt_DIR|dlib_DIR",
        "set(FETCHCONTENT_FULLY_DISCONNECTED OFF CACHE BOOL \"\" FORCE)\n")
    env = environment(args)
    proxy = "http://127.0.0.1:%d" % closed_port()
    for name in PROXY_VARIABLES:
        env[name] = proxy
    env.pop("no_proxy", None)
    env.pop("NO_PROXY", None)

    a = os.path.join(work, "docs")
    shutil.rmtree(a, ignore_errors=True)
    status, out = configure(args, a, ["-DTADAH_BUILD_DOCS_ONLY=ON"], env,
                            preset, must_pass=False)
    if status != 0:
        fail("the configure for the documentation failed (exit %d):\n%s"
             % (status, out[-5000:]))
        return
    expect_cache("docs only", cache(a), {"TADAH_ENABLE_SOLVERS": "ON"})
    deps = os.path.join(a, "_deps")
    names = sorted(os.listdir(deps)) if os.path.isdir(deps) else []
    for name in names:
        if re.match(r"(?i)(lammps|dlib|nlopt)[-.]", name):
            fail("docs only: the build tree holds _deps/%s" % name)
    if os.path.exists(os.path.join(a, "lammps")):
        fail("docs only: the build tree holds the directory lammps")
    if "LAMMPS library:" in out:
        fail("docs only: the configure added a LAMMPS library")
    print("docs only: passed with downloads on and the network closed; "
          "_deps holds %s" % (", ".join(names) or "nothing"), flush=True)


# --------------------------------------------------------------- no_doxygen

def check_no_doxygen(args):
    work = os.path.realpath(args.work)
    os.makedirs(os.path.join(work, "home"), exist_ok=True)
    # The initial cache holds the Doxygen that the build found.
    preset = write_preset(args, "preset.cmake", "DOXYGEN_.*")
    env = environment(args)
    for name, option in (("programs", "-DTADAH_ENABLE_SOLVERS=OFF"),
                         ("docs", "-DTADAH_BUILD_DOCS_ONLY=ON")):
        build = os.path.join(work, name)
        before = len(failures)
        shutil.rmtree(build, ignore_errors=True)
        _, out = configure(
            args, build,
            [option, "-DCMAKE_DISABLE_FIND_PACKAGE_Doxygen=TRUE"], env,
            preset)
        expect_no_doxygen_table(option, out)
        status, out = run([args.cmake, "--build", build, "--target", "docs"],
                          env=env)
        if status == 0:
            fail("%s: the target docs passed without Doxygen:\n%s"
                 % (option, out))
        for text in (NO_DOXYGEN, "the configure step must run again"):
            if text not in flat(out):
                fail("%s: the target docs does not say '%s':\n%s"
                     % (option, text, out))
        for text in ("Permission denied", "NOTFOUND"):
            if text in out:
                fail("%s: the output of the target docs holds '%s':\n%s"
                     % (option, text, out))
        if len(failures) == before:
            print("%s without Doxygen: the configure passes, and the target "
                  "docs fails, naming Doxygen" % option, flush=True)


# ---------------------------------------------------------------- retired

# The build options that another name replaced: (old name, a value, the
# option that replaces it).
RETIRED_OPTIONS = (
    ("TADAH_ENABLE_NFP", "OFF", "TADAH_ENABLE_SOLVERS"),
    ("TADAH_HPO_MPI", "ON", "TADAH_SOLVERS_MPI"),
    ("TADAH_HPO_MPI_SKIP_LIB_CHECK", "ON",
     "TADAH_SOLVERS_MPI_SKIP_LIB_CHECK"),
)


def check_retired(args):
    work = os.path.realpath(args.work)
    os.makedirs(os.path.join(work, "home"), exist_ok=True)
    preset = write_preset(args, "preset.cmake")
    for old, value, new in RETIRED_OPTIONS:
        build = os.path.join(work, old.lower())
        shutil.rmtree(build, ignore_errors=True)
        given = "-D%s=%s" % (old, value)
        status, out = configure(args, build, [given], environment(args),
                                preset, must_pass=False)
        flat = " ".join(out.split())
        errors = out.count("CMake Error")
        if status == 0:
            fail("%s: the configure passed" % given)
            continue
        for words in ("-D%s=%s" % (new, value), "-U%s" % old):
            if errors != 1 or words not in flat:
                fail("%s: the configure stopped with %d errors, expected one "
                     "that names %s:\n%s" % (given, errors, words,
                                              out[-3000:]))
        if "Tadah! module" in out:
            fail("%s: the configure added a module of Tadah! before it "
                 "stopped:\n%s" % (given, out[-3000:]))
        status, out = configure(args, build,
                                ["-U%s" % old, "-DTADAH_ENABLE_SOLVERS=OFF"],
                                environment(args), preset, must_pass=False)
        if status != 0:
            fail("%s: the configure again with -U%s failed (exit %d):\n%s"
                 % (given, old, status, out[-3000:]))
        print("%s: one error naming -D%s=%s and -U%s; with that -U, the "
              "configure passes" % (given, new, value, old), flush=True)


# ---------------------------------------------------------------- value_checks

# The tests that compare what tadah predict writes with a reference set, and
# those of an exact build alone, which hold that they compare bit for bit.
VALUE_CHECKS = ["tadah_quickstart_values"] + [
    "tadah_legacy_potential_values_" + name
    for name in ("n2", "kr1", "kr2", "d2_eam", "dm_eam", "eam")]
EXACT_CHECKS = ["tadah_quickstart_values_sets",
                "tadah_legacy_potential_values_kr1_sets"]
# The flags that name a processor or fast math.
ARITHMETIC_FLAGS = re.compile(
    r"-march=.*|-mcpu=.*|-mfma|-mavx.*|-Ofast|-ffp-contract=.*|"
    r"-f(no-)?(fast-math|associative-math|reciprocal-math|signed-zeros|"
    r"unsafe-math-optimizations|finite-math-only)")


def test_commands(ctest, build):
    """{name: command} of the tests of `build`."""
    done = subprocess.run([ctest, "--show-only=json-v1"], cwd=build,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if done.returncode != 0:
        sys.exit("%s --show-only=json-v1 failed (exit %d): %s"
                 % (ctest, done.returncode,
                    done.stderr.decode("utf-8", "replace")))
    return {test["name"]: test.get("command", [])
            for test in json.loads(done.stdout.decode("utf-8"))["tests"]}


def takes_flag(args, flag):
    """Whether the C++ compiler takes `flag`."""
    source = os.path.join(args.work, "flag.cpp")
    with open(source, "w") as out:
        out.write("int main() { return 0; }\n")
    status, _ = run([args.cxx, flag, "-c", source, "-o",
                     os.path.join(args.work, "flag.o")])
    return status == 0


def check_value_checks(args):
    work = os.path.realpath(args.work)
    os.makedirs(os.path.join(work, "home"), exist_ok=True)
    preset = write_preset(args, "preset.cmake", "CMAKE_CXX_FLAGS.*")
    flags = [f for f in shlex.split(args.cxx_flags)
             if not ARITHMETIC_FLAGS.fullmatch(f)]
    cases = [("default", None, "OFF"), ("fma", "-march=x86-64-v3", "ON"),
             ("fast_math", "-ffast-math", "ON")]
    for name, flag, expected in cases:
        if flag and not takes_flag(args, flag):
            print("%s: the compiler does not take it, not checked" % flag,
                  flush=True)
            continue
        build = os.path.join(work, name)
        shutil.rmtree(build, ignore_errors=True)
        given = " ".join(shlex.quote(f)
                         for f in flags + ([flag] if flag else []))
        configure(args, build,
                  ["-DCMAKE_CXX_FLAGS=" + given, "-DBUILD_TESTING=ON",
                   "-DTADAH_ENABLE_SOLVERS=OFF"], environment(args), preset)
        commands = test_commands(args.ctest, build)
        what = "CMAKE_CXX_FLAGS='%s'" % given
        switches = {}
        for test, command in commands.items():
            if "--inexact-build" in command:
                at = command.index("--inexact-build") + 1
                switches[test] = command[at] if at < len(command) else None
        for test in VALUE_CHECKS:
            if test not in switches:
                fail("%s: no test %s with --inexact-build" % (what, test))
        for test, value in sorted(switches.items()):
            if value != expected:
                fail("%s: %s has --inexact-build %s, expected %s"
                     % (what, test, value, expected))
        for test in EXACT_CHECKS:
            if (test in commands) != (expected == "OFF"):
                fail("%s: the test %s is %s" % (
                    what, test, "added" if test in commands else "missing"))
        print("%s: %d tests with --inexact-build, expected %s"
              % (what, len(switches), expected), flush=True)


# ---------------------------------------------------------------- install

def check_install(args):
    work = os.path.realpath(args.work)
    prefix = new_directory(os.path.join(work, "prefix"))
    bin_dir = os.path.join(prefix, "bin")
    command = [args.cmake, "--install", args.build_dir, "--prefix", prefix]
    if args.config:
        command += ["--config", args.config]

    status, out = run(command, env=environment(args))
    if status != 0:
        sys.exit("the install failed (exit %d): %s\n%s"
                 % (status, " ".join(command), out[-5000:]))
    n = warnings_not_on_path(out)
    if n != 1 or bin_dir not in out:
        fail("the install printed %d warnings that %s is not on PATH, "
             "expected one:\n%s" % (n, bin_dir, out[-3000:]))

    shared = cache(args.build_dir).get("BUILD_SHARED_LIBS", "OFF").upper() \
        in ("ON", "1", "TRUE", "YES")
    so = r"\.so(\.[0-9]+)*"
    allowed = [r"bin/tadah",
               r"lib/libtadah\.(core|models|mlip)(\.a|%s)" % so,
               r"include/tadah/(core|models|mlip)/.+",
               r"include/toml\.hpp", r"include/toml/[^/]+\.hpp",
               r"share/doc/tadah/LICENSE",
               r"share/doc/tadah/THIRD-PARTY-NOTICES\.txt"]
    if shared:
        allowed.append(r"lib/lib(tadah\.md|tadah\.solvers|nlopt)%s" % so)
    installed = []
    for folder, _, files in os.walk(prefix):
        installed.extend(os.path.relpath(os.path.join(folder, f), prefix)
                         .replace(os.sep, "/") for f in files)
    installed.sort()
    other = [p for p in installed
             if not any(re.fullmatch(a, p) for a in allowed)]
    for path in other[:20]:
        fail("the install wrote %s, which is not in the list of what it "
             "provides" % path)
    if len(other) > 20:
        fail("... and %d more such files" % (len(other) - 20))
    for needed in (r"bin/tadah", r"lib/libtadah\.core\..*",
                   r"lib/libtadah\.models\..*", r"lib/libtadah\.mlip\..*",
                   r"include/tadah/core/.+\.h(pp)?",
                   r"include/tadah/models/.+\.h(pp)?",
                   r"include/tadah/mlip/.+\.h(pp)?", r"include/toml\.hpp",
                   r"share/doc/tadah/LICENSE",
                   r"share/doc/tadah/THIRD-PARTY-NOTICES\.txt"):
        if not any(re.fullmatch(needed, p) for p in installed):
            fail("the install wrote no file %s" % needed)
    check_notices(args.build_dir, os.path.join(prefix, "share", "doc", "tadah"))

    status, out = run(command, env=environment(args, bin_dir))
    if status != 0:
        fail("the second install failed (exit %d):\n%s"
             % (status, out[-5000:]))
    elif warnings_not_on_path(out):
        fail("the install warned that %s is not on PATH, which holds it"
             % bin_dir)
    print("%d files installed, each in the list; one warning without the "
          "bin on PATH, none with it" % len(installed), flush=True)
    if not failures:
        shutil.rmtree(prefix, ignore_errors=True)


# The words of a third-party file that ask a binary copy for its notice
# (BSD: the clause on binary forms; MIT: the clause on copies; Apache-2.0),
# and a line that names a holder: the word copyright, a mark (c), the
# years and the holder, or SPDX-FileCopyrightText, the years and the
# holder.
_ASKS_NOTICE = re.compile(
    r"in binary form must reproduce|permission notice shall be included|"
    r"Apache License|under the MIT licen[cs]e|"
    r"SPDX-License-Identifier: ?(MIT|BSD|Apache)", re.I)
_HOLDER = re.compile(
    r"(?:copyright\s*(?:\(c\)|\u00a9)?|SPDX-FileCopyrightText:)\s*\(?"
    r"((?:\d{4}\s*[-,\u2013]?\s*)+(?:present)?)\)?[,.]?\s*(?:by\s+)?(.*)",
    re.I)


def source_trees(build, values, rows, fetched, holds_all):
    """The source trees of the entries that this build compiles, by FROM:
    the directory of the repository, or the tree of a fetched source that
    the cache names (as the configure step takes it)."""
    with open(os.path.join(REPOSITORY, "cmake", "TadahSources.cmake"),
              encoding="utf-8") as handle:
        release = re.search(r"(?m)^tadah_source\(lammps\s+(\S+)",
                            handle.read()).group(1)
    base = values.get("FETCHCONTENT_BASE_DIR") or os.path.join(build, "_deps")
    given = values.get("TADAH_SOURCES_DIR", "")
    trees = {}
    for row in rows:
        name = row["FROM"]
        if not holds_all(row["WHEN"]):
            continue
        if name not in fetched:
            trees[name] = os.path.join(REPOSITORY, name)
        elif name == "lammps":
            trees[name] = (values.get("TADAH_LAMMPS_DIR")
                           or (given and os.path.join(given, "lammps"))
                           or os.path.join(base, "lammps-" + release))
        else:
            trees[name] = (values.get("FETCHCONTENT_SOURCE_DIR_"
                                      + name.upper())
                           or (given and os.path.join(given, name))
                           or os.path.join(base, name + "-src"))
    return trees


def compiled_files(build, roots):
    """The files under ROOTS (real paths) that the dependency files of the
    objects of BUILD name, but for those of tests and benchmarks."""
    found = set()
    for folder, dirs, files in os.walk(build):
        rel = os.path.relpath(folder, build).split(os.sep)
        if "tests" in rel or "bench" in rel or "Testing" in rel:
            dirs[:] = []
            continue
        for name in files:
            if not name.endswith(".o.d"):
                continue
            with open(os.path.join(folder, name), errors="replace") as f:
                words = f.read().replace("\\\n", " ").split()
            for word in words:
                if word.endswith(":"):
                    continue
                path = os.path.realpath(os.path.join(build, word))
                if any(path.startswith(root + os.sep) for root in roots):
                    found.add(path)
    return found


def check_notices(build, doc):
    """The licence and the notices that the install wrote into DOC."""
    licence = os.path.join(doc, "LICENSE")
    notices = os.path.join(doc, "THIRD-PARTY-NOTICES.txt")
    if not (os.path.isfile(licence) and os.path.isfile(notices)):
        return
    with open(licence, "rb") as one, \
            open(os.path.join(REPOSITORY, "LICENSE"), "rb") as two:
        if one.read() != two.read():
            fail("share/doc/tadah/LICENSE is not a copy of LICENSE")
    sys.path.insert(0, os.path.join(REPOSITORY, "tests", "notices"))
    import check_notices as table
    with open(notices, encoding="utf-8", newline="") as handle:
        text = handle.read()
    lines = text.splitlines()
    values = cache(build)

    def holds(condition):
        if condition in ("ALWAYS", "NEVER"):
            return condition == "ALWAYS"
        return values.get(condition, "OFF").upper() in ("ON", "1", "TRUE",
                                                         "YES", "Y")

    def holds_all(when):
        result, negate = True, False
        for condition in when:
            if condition == "NOT":
                negate = True
                continue
            if holds(condition) == negate:
                result = False
            negate = False
        return result

    with open(os.path.join(REPOSITORY, table.TABLE), encoding="utf-8") as f:
        rows = table.entries(f.read())
    with open(os.path.join(REPOSITORY, table.SOURCES), encoding="utf-8") as f:
        fetched = table.source_names(f.read())
    trees = source_trees(build, values, rows, fetched, holds_all)
    compiled = 0
    for row in rows:
        # A part's section: a line of "=", its name (with the version of
        # a release the build fetched), its licence.
        named = [i for i, line in enumerate(lines)
                 if i > 0 and lines[i - 1] == "=" * 70
                 and (line == row["name"]
                      or line.startswith(row["name"] + " "))]
        if not holds_all(row["WHEN"]):
            if named:
                fail("the notices name %s, which this build does not compile"
                     % row["name"])
            continue
        compiled += 1
        if len(named) != 1 or named[0] + 1 >= len(lines) \
                or lines[named[0] + 1] != "Licence: " + row["licence"]:
            fail("the notices do not name %s once, with the line 'Licence: "
                 "%s'" % (row["name"], row["licence"]))
        for item in row["FILES"]:
            notice = table.notice_text(trees[row["FROM"]], item)
            if notice is None or notice not in text:
                fail("the notices do not hold the text of %s of %s (%s)"
                     % (item, row["name"], trees[row["FROM"]]))

    # Each third-party file compiled into what the install writes whose
    # text asks a binary copy for its notice names its holders in them.
    roots = {os.path.realpath(path) for name, path in trees.items()
             if name in fetched}
    roots.update(os.path.realpath(os.path.join(REPOSITORY, d))
                 for d in table.third_party_dirs(
                     [name + "/" for name in trees if name not in fetched]))
    flat = " ".join(text.split()).lower()
    files = compiled_files(build, roots)
    for path in sorted(files):
        with open(path, errors="replace") as handle:
            body = handle.read()
        # The clauses run over lines: the comment marks and the line ends
        # between their words are left out.
        if not _ASKS_NOTICE.search(re.sub(r"[\s/*#!]+", " ", body)):
            continue
        for line in body.splitlines():
            match = _HOLDER.search(line)
            words = match.group(2).split()[:2] if match else []
            holder = re.sub(r"[.,;:]+$", "", " ".join(words))
            if holder and holder.lower() not in flat:
                fail("%s, compiled into what the install writes, asks for "
                     "its notice in a binary copy, and the notices do not "
                     "name its holder %s" % (path, holder))
    print("the notices name the %d parts of other software that this build "
          "compiles, and no other, with their texts; %d third-party files "
          "compiled, each with its holders named" % (compiled, len(files)),
          flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("case", choices=("configure", "no_openmp",
                                         "docs_only", "no_doxygen",
                                         "retired", "value_checks",
                                         "install"))
    parser.add_argument("--preset")
    parser.add_argument("--work", required=True)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--generator")
    parser.add_argument("--cxx")
    parser.add_argument("--cxx-flags", default="")
    parser.add_argument("--ctest")
    parser.add_argument("--build-dir")
    parser.add_argument("--config", default="")
    args = parser.parse_args()
    os.makedirs(args.work, exist_ok=True)
    {"configure": check_configure, "no_openmp": check_no_openmp,
     "docs_only": check_docs_only, "no_doxygen": check_no_doxygen,
     "retired": check_retired, "value_checks": check_value_checks,
     "install": check_install}[args.case](args)
    if failures:
        print("%d check(s) failed" % len(failures))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
