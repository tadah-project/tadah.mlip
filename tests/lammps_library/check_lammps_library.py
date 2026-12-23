#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The LAMMPS library that a build with nested fitting compiles itself.

    check_lammps_library.py
        configure|build|refusals|shared|needs|fragments|fits|sources|release|
        release_sources|sources_dir
        --preset FILE --lammps DIR --work DIR --cmake EXE --generator NAME
        [--jobs N] [--tree NAME=DIR ...]

A configure with nested fitting and without TADAH_LAMMPS_LIB compiles a
static LAMMPS library, with the pair style tadah and the package MOLECULE,
from the LAMMPS sources of TADAH_LAMMPS_DIR, or, when it names none, from
the LAMMPS release that the configure step downloads, inside the same build
(solvers/cmake/solvers_lammps_library.cmake, solvers/cmake/solvers_lammps_sources.cmake), or
from its source tree in the directory of TADAH_SOURCES_DIR
(cmake/TadahSources.cmake).
Every configure here starts from the initial cache FILE (the compilers,
hints and dependency sources of the build that runs the check; nothing is
downloaded but where a case says so), less what the check sets itself: the
LAMMPS options, the build type, the install prefix, the shared libraries,
link-time optimisation, the sanitizer, the profiling options,
TADAH_MARCH_NATIVE and TADAH_ENABLE_FAST_MATH (which reach the LAMMPS
library; tested by tadah_default_build_configure).

configure: the repository is configured in DIR/a, as a user does, with
-DTADAH_LAMMPS_DIR=<--lammps>, -DTADAH_ENABLE_OPENMP=OFF and -DPKG_ORIENT=ON,
and again (the second configure of a build tree reads what the first left in
the cache). Two references are configured beside it: DIR/b, the same with
TADAH_LAMMPS_LIB naming a library file (an empty one: nothing is linked),
which compiles no LAMMPS; and DIR/c, the LAMMPS sources alone with LAMMPS'
build file, BUILD_MPI and BUILD_OMP OFF, MOLECULE and ORIENT on, the build
type of DIR/a. It fails unless, after either configure of DIR/a:
  - the cache holds the build type and the install prefix of DIR/b, and the
    entry CMAKE_POSITION_INDEPENDENT_CODE of DIR/b (none): LAMMPS' build file
    sets the prefix ~/.local and that entry, ON, when it is the top-level
    project;
  - every source of Tadah! is compiled with the options of DIR/b (include
    directories and definitions aside: those of the LAMMPS library reach the
    sources that include LAMMPS' headers);
  - every source of LAMMPS is compiled with the options and the definitions
    of DIR/c, and DIR/a compiles the same LAMMPS sources as DIR/c (those of
    MOLECULE and ORIENT among them; a file of src/ that the integration
    patches as its patched copy alone): Tadah!'s compile options do not reach
    them, BUILD_MPI and BUILD_OMP follow TADAH_SOLVERS_MPI and
    TADAH_ENABLE_OPENMP (LAMMPS alone switches both on when it finds them),
    and a package option on the configure line reaches LAMMPS;
and unless the first configure prints one line of the tests' command, that
of the table of Tadah! (`ctest --test-dir`), and no `make test` (the table
of the module of the pair style). Two more configures
compare their sources of LAMMPS with those of LAMMPS' own build: HPO's
directory configured alone, which declares no TADAH_ENABLE_OPENMP (the
LAMMPS library has no OpenMP, as the modules of Tadah!), and, with --mpi
(the machine has MPI), the repository with TADAH_SOLVERS_MPI=ON against LAMMPS
alone with BUILD_MPI ON.

build: as configure, with -DTADAH_ENABLE_OPENMP=ON (BUILD_OMP ON in DIR/c),
then DIR/a is built on N processes and checked:
  - the LAMMPS library is built, and no `lmp`;
  - `tadah train` runs a nested fit (search/config.train) whose stage 2
    searches a grid of two points with a loss that holds variables that
    LAMMPS computes with `pair_style tadah` (the cohesive energy and the
    lattice constant of bcc Ta, from the files of the Nested Fitting
    tutorial) and writes pot_nfp.tadah;
  - `cmake --install` into DIR/install writes `tadah` and nothing of LAMMPS
    (no `lmp`, LAMMPS library, header, manual page, potential or package
    file).

refusals: three configures that must stop with their message, each before
a dependency is fetched: a shared Tadah! build without TADAH_LAMMPS_LIB (this
build compiles a static LAMMPS library only), a static one with a shared
LAMMPS library (TADAH_LAMMPS_LIB=.../liblammps.so; every run of such a
program aborted at exit, "double free or corruption"), and a shared one with
a static LAMMPS library.

shared: a shared Tadah! build (-DBUILD_SHARED_LIBS=ON) with a shared LAMMPS
library (TADAH_LAMMPS_LIB=DIR/shared_lammps/liblammps.so, an empty file:
nothing is linked) is configured in DIR/shared. It fails unless the run path
on the link line of `tadah` (the code model of CMake's file API) holds the
directory of that library: without it `tadah` found the library only
through LD_LIBRARY_PATH; and unless the install scripts of that build
install the library of nested fitting as libtadah.solvers.so, and no
library named after hpo; and unless every source of the static libraries
that a shared library of that build links (boost_iostream in libtadah.mlip,
among others) is compiled with -fPIC (the same code model).
Before boost_iostream was: fails; with GCC 15 a Debug build stopped at the
link of libtadah.mlip.so ("recompile with -fPIC"). And unless, on Linux, the
link line of libtadah.solvers names the libraries of core, models and md
between --no-as-needed and --pop-state: liblammps loads them, and what
libtadah.solvers does not name comes from the build directory of LAMMPS.
Before they were there: fails; with GCC 15 on Ubuntu the installed tadah loaded
libtadah.md from there.

needs: the libraries of LAMMPS' JPEG and PNG support, for a static LAMMPS
library that TADAH_LAMMPS_LIB names (solvers/cmake/solvers_lammps_library_needs.cmake).
LAMMPS switches both on when it finds libjpeg, and libpng with zlib; its
static library then calls them, and the CMakeCache.txt beside it, in its
build directory, holds the two switches (WITH_JPEG, WITH_PNG) and the
library files found. A static Tadah! build is configured in DIR/needs with
TADAH_LAMMPS_LIB=DIR/needs_lammps/liblammps.a (an empty file: nothing is
linked) and -DTADAH_LAMMPS_LIBS=-lpackage, and configured again for each
cache written beside that library, in the form in which CMake writes one
(with BUILD_MPI and BUILD_OMP OFF and PKG_ML-TADAH ON, which fit that
build: the case fits).
The link line of `tadah` is that of the code model of CMake's file API. It
fails unless
  - with both switches ON, the JPEG library found (JPEG_LIBRARY_RELEASE),
    the PNG library of LAMMPS' configure line (PNG_LIBRARY, with another
    file in PNG_LIBRARY_RELEASE) and zlib (ZLIB_LIBRARY_RELEASE) are on the
    link line, after the LAMMPS library and after -lpackage, the PNG
    library before zlib, and the configure step names the three;
  - with WITH_JPEG OFF and the same files in the cache (LAMMPS found the
    library and its configure line switched the support off), the JPEG
    library is not on the link line, and the other two are;
  - with both OFF, none of the three is, and -lpackage is;
  - with WITH_JPEG ON and no JPEG library in the cache, the configure step
    passes with a warning that names TADAH_LAMMPS_LIBS and -ljpeg;
  - with no CMakeCache.txt beside the library, none of the three is on the
    link line, and the configure step says that it found none and names
    -DTADAH_LAMMPS_LIBS="-ljpeg;-lpng;-lz".
Then the LAMMPS sources are configured alone in DIR/needs_lammps_build, as
the Installation page configures them for such a library (-DBUILD_MPI=OFF
and the three options of ML-TADAH; with PKG_GRAPHICS=ON where the sources
have that package, which holds the two switches in later releases), an
empty liblammps.a is put beside the
cache, and DIR/needs is configured with it. It fails unless every JPEG, PNG
and zlib library on the link line of LAMMPS' own program `lmp` is on that
of `tadah`; on a machine where LAMMPS finds none, the check says so.
Before the fix: fails, the link line of `tadah` holds none of the three
(on a machine with libjpeg and libpng, the link of `tadah` with the
library of the Installation page's commands ended in undefined references:
jpeg_std_error, png_write_info).

fragments: the reading of the link line, without a configure. CMake 3.20
writes the files of the code model that lie under the build's top directory
relative to the build directory ('../needs_lammps/liblammps.a'), later
versions write them absolute. A reply of the file API is written here in
both forms; it fails unless link_fragments() gives the same absolute paths
for both (also for a file with a space in its name), leaves an absolute path
elsewhere as it is, and the run path is read from either. Before the fix:
fails for the relative form, which is the form that the oldest supported
CMake writes (the cases needs and shared are checked with the CMake of the
build that runs them).

fits: a static LAMMPS library, TADAH_LAMMPS_LIB=DIR/fits_lammps/liblammps.a
(an empty file: nothing is linked), whose CMakeCache.txt beside it, written
in the form in which CMake writes one, holds what a LAMMPS build switches
on when it finds it, MPI (BUILD_MPI) and OpenMP (BUILD_OMP), and the option
of the pair style (PKG_ML-TADAH, a BOOL entry that the integration
declares; lammps/integration) (solvers/cmake/solvers_lammps_library_fits.cmake).
Each configure of a library that does not fit, in DIR/fits_refusal<n>,
fails unless it stops before a dependency is fetched, with one message that
names the entry of the cache and the options that resolve it:
  - BUILD_MPI=ON and a tadah without MPI: -DTADAH_SOLVERS_MPI=ON and
    -DBUILD_MPI=OFF;
  - BUILD_MPI=OFF and -DTADAH_SOLVERS_MPI=ON: -DTADAH_SOLVERS_MPI=OFF and
    -DBUILD_MPI=ON;
  - BUILD_OMP=ON and -DTADAH_ENABLE_OPENMP=OFF: -DTADAH_ENABLE_OPENMP=ON
    and -DBUILD_OMP=OFF;
  - no PKG_ML-TADAH, PKG_ML-TADAH=OFF, and PKG_ML-TADAH=ON from the
    configure line alone (an UNINITIALIZED entry: LAMMPS configured without
    the integration): -DPKG_ML-TADAH=ON, -DCMAKE_PROJECT_INCLUDE and
    -DTADAH_LAMMPS_SOURCE_DIR;
  - the three at once: every option of the three, in one message.
These configures pass, in DIR/fits_static and DIR/fits_shared, and fail
unless the configure step says what it found:
  - no CMakeCache.txt beside the library, and a cache without BUILD_MPI and
    BUILD_OMP (not that of a LAMMPS build): it says that it cannot check
    the library;
  - BUILD_MPI=OFF, BUILD_OMP=ON and PKG_ML-TADAH=ON with OpenMP: it says
    that they fit;
  - a shared library (DIR/fits_lammps/liblammps.so) with BUILD_OMP=ON and
    a shared tadah without OpenMP (the shared library loads the OpenMP
    runtime itself);
  - with --mpi, BUILD_MPI=ON and -DTADAH_SOLVERS_MPI=ON: the cache decides, and
    the name of the library, which lacks "mpi", does not stop the
    configure step.
Before the check: fails, every configure of a library that does not fit
passes but the one with -DTADAH_SOLVERS_MPI=ON, which stops on the name of the
library and names neither BUILD_MPI nor -DTADAH_SOLVERS_MPI=OFF (with the
library of an MPI build of LAMMPS, the default tadah compiled for minutes
and its link ended in thousands of undefined references: MPI_Allreduce,
ompi_mpi_double), and the one of an MPI library named liblammps.a with
-DTADAH_SOLVERS_MPI=ON stops on its name.

sources: what the build files name, and four configures with nested
fitting that name no LAMMPS (neither TADAH_LAMMPS_DIR nor TADAH_LAMMPS_LIB),
each with the network forbidden, in DIR/sources<n>. It fails unless
  - the five sources, the release and the four other libraries, are named
    in one place, cmake/TadahSources.cmake, each with its version, the
    address of its .tar.gz archive (which holds the version) and a SHA256
    checksum; no other build file names the release, an address of an
    archive or a SHA256 checksum, or declares a dependency itself
    (FetchContent_Declare, URL_HASH, GIT_REPOSITORY), and each module
    declares its libraries once from that place (tadah_declare_source());
  - TADAH_LAMMPS_DIR, TADAH_LAMMPS_LIB and TADAH_SOURCES_DIR are declared
    once in the build files, and the help text of TADAH_LAMMPS_DIR in the
    cache names a source tree, not an install prefix;
  - each configure stops with one message (one "CMake Error") that names
    -DTADAH_LAMMPS_DIR=, before any dependency is fetched, and leaves no
    archive and no sources of LAMMPS in its build tree:
      * downloads off (FETCHCONTENT_FULLY_DISCONNECTED=ON, as the initial
        cache has it): the message names that option too;
      * downloads on, with every proxy variable of the environment naming a
        closed port of this machine, so a download cannot connect: the
        message names the address of the archive;
      * as the one before, with a file of other content where the configure
        step keeps the archive: the message names the checksum of the file
        and the checksum named beside the release, and that the next
        configure step downloads the archive again;
      * that file with downloads off: the message names the two checksums
        and -DFETCHCONTENT_FULLY_DISCONNECTED=OFF as the way to download the
        archive again, and does not say that the next configure step
        downloads it.
The build files are the CMakeLists.txt and *.cmake files of the repository
but those of its tests, its third-party code, its initial-cache presets and
any build tree inside it (a directory that holds CMakeCache.txt: what a
build generated and downloaded there). Their checks above also run on a
copy of them with a build tree made up inside it, as `cmake -S . -B build`
with the release downloaded leaves one: in DIR/copy/build its cache, a
generated build file that names the sources of the release, and those
sources. Before build trees were left out, a build tree inside the
repository failed the check: its generated build files named the release.

sources_dir: the build without network. DIR/tadah-sources is made as
cmake/fetch_sources.cmake leaves it: for each of the five sources of
cmake/TadahSources.cmake, <name> its source tree (a link to the tree of
this build: --tree NAME=DIR for the four libraries, --lammps for LAMMPS)
and <name>.sha256 the checksum named for it. Every command below runs with
every proxy variable of the environment naming a proxy of this check, on a
port of this machine, that refuses each request and records it. It fails
unless
  - the command, run on the directory (-D TADAH_SOURCES_DIR=<it>), passes,
    says of each source that its tree is there, and leaves the directory as
    it was; without TADAH_SOURCES_DIR it stops with one message that names
    the option, and writes nothing into its working directory;
  - a configure with nested fitting, from the initial cache less
    every source it names (FETCHCONTENT_SOURCE_DIR_*, TADAH_LAMMPS_DIR,
    TADAH_SOURCES_DIR), with downloads on
    (FETCHCONTENT_FULLY_DISCONNECTED=OFF) and
    -DTADAH_SOURCES_DIR=DIR/tadah-sources, passes, in DIR/sources_dir; it
    says of each library that it takes the tree of the directory, compiles
    the LAMMPS library from DIR/tadah-sources/lammps, and populates nothing
    under its FETCHCONTENT_BASE_DIR (no <name>-src or <name>-subbuild, no
    archive of LAMMPS);
  - the same configure stops with one message when the checksum file of
    gemmi names another archive (the message names both checksums, the
    directory and the command), and when the tree of nlopt is not there
    (the message names the tree and the command), in a new build tree and
    again in DIR/sources_dir, whose cache holds the trees that the first
    configure named; with the checksum file restored, that build tree
    configures again from the directory;
  - a configure of DIR/sources_dir with -DTADAH_SOURCES_DIR naming another
    such directory passes and takes each source from that one;
  - the proxy received no request: nothing tried to download.
Before the option: fails; the command does not exist ("Not a file:
.../cmake/fetch_sources.cmake"), and the configure step leaves
TADAH_SOURCES_DIR unused and tries to download the LAMMPS release: the
proxy records the request, and the configure stops at "The LAMMPS release
... was not downloaded". Before the trees named at an earlier configure were
checked again: fails, the configure of DIR/sources_dir with another
release of gemmi passes, the one without the tree of nlopt stops with
FetchContent's own message, and none of DIR/sources_dir says that it takes
a library from the directory (each keeps the tree that the first configure
named, kept in the cache by FetchContent).

release (labels slow and network; it downloads the archive of the release,
about 150 MB, when DIR/build does not hold it from an earlier run): a
configure with nested fitting that names no LAMMPS, with downloads on, in
DIR/build, from nothing but the download of the release. It fails unless
the configure step passes and compiles the LAMMPS library from the sources
of that download alone (every source of the target lammps outside this
repository is under DIR/build/_deps/lammps-<release>/src), and the version
of those sources (src/version.h) is the release that the build files name:
stable_22Jul2025_update3 is LAMMPS_VERSION "22 Jul 2025" and
LAMMPS_UPDATE "Update 3". The files of src/ that the integration patches
are compiled from <build>/ml-tadah-patched/src/<file>; such a copy counts as
src/<file> of the release (lammps_sources()).

release_sources: the classification of the compiled files that the case
release makes, without a configure or a download, on compile commands
written by the check and a release tree of three files: a patched copy takes
the place of its release file and the pair style is no LAMMPS source (it
passes); a file outside the release, a patched copy beside the release file
it replaces, a patched copy of a file that the release lacks, and a copy
that is not in the build tree each fail. Before the fix of the case release
(a patched copy was a file outside the release): fails, the first case
reports the copy.
"""

import argparse
import collections
import contextlib
import hashlib
import io
import json
import math
import os
import re
import shlex
import shutil
import socket
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.realpath(os.path.dirname(os.path.dirname(HERE)))
TUTORIAL = os.path.join(REPOSITORY, "docs", "source", "nfp", "files")
SOURCES_FILE = os.path.join(REPOSITORY, "cmake", "TadahSources.cmake")
FILL_COMMAND = os.path.join(REPOSITORY, "cmake", "fetch_sources.cmake")
SOURCE_NAMES = ("lammps", "gemmi", "json", "dlib", "nlopt")
# The four other libraries: the build file that declares each.
LIBRARIES = {"gemmi": "mlip", "json": "mlip", "dlib": "solvers", "nlopt": "solvers"}
PROXY_VARIABLES = ("http_proxy", "https_proxy", "ftp_proxy", "all_proxy",
                   "HTTP_PROXY", "HTTPS_PROXY", "FTP_PROXY", "ALL_PROXY")

# Cache entries of the initial cache that the check sets itself, or that a
# build of LAMMPS has (the initial cache of a build that compiled LAMMPS).
NOT_TAKEN = (
    "TADAH_LAMMPS_LIB|TADAH_LAMMPS_LIBS|TADAH_LAMMPS_DIR|TADAH_LAMMPS_BUILD_DIR|"
    "TADAH_SOURCES_DIR|"
    "TADAH_LAMMPS_SOURCE_DIR|TADAH_ENABLE_SOLVERS|TADAH_ENABLE_OPENMP|TADAH_SOLVERS_MPI|"
    "TADAH_ENABLE_ASAN|TADAH_USE_ASAN|TADAH_ENABLE_PROFILING|TADAH_MARCH_NATIVE|"
    "TADAH_ENABLE_FAST_MATH|"
    "BUILD_SHARED_LIBS|"
    "BUILD_TESTING|CMAKE_BUILD_TYPE|CMAKE_INSTALL_PREFIX|"
    "CMAKE_POSITION_INDEPENDENT_CODE|CMAKE_INTERPROCEDURAL_OPTIMIZATION|"
    "BUILD_MPI|BUILD_OMP|PKG_.*|LAMMPS_.*|DOWNLOAD_.*|WITH_.*")

failures = []


def fail(text):
    failures.append(text)
    print("FAIL: " + text, flush=True)


def run(command, **kwargs):
    """(exit status, output) of `command`."""
    done = subprocess.run(command, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)
    return done.returncode, done.stdout.decode("utf-8", "replace")


def new_directory(path):
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


def write_preset(args, name="preset.cmake", not_taken=NOT_TAKEN):
    path = os.path.join(args.work, name)
    with open(path, "w") as out:
        out.write(
            "include([==[%s]==])\n"
            "get_cmake_property(_names CACHE_VARIABLES)\n"
            "foreach(_name IN LISTS _names)\n"
            "  if(_name MATCHES \"^(%s)$\")\n"
            "    unset(${_name} CACHE)\n"
            "  endif()\n"
            "endforeach()\n" % (os.path.abspath(args.preset), not_taken))
    return path


def configure(args, source, build, options, must_pass=True):
    command = [args.cmake, "-S", source, "-B", build, "-G", args.generator,
               "-C", args.preset_file] + options
    status, out = run(command)
    if must_pass and status != 0:
        sys.exit("the configure step failed (exit %d): %s\n%s"
                 % (status, " ".join(command), out))
    return status, out


def configure_again(args, build):
    status, out = run([args.cmake, build])
    if status != 0:
        sys.exit("the second configure of %s failed (exit %d):\n%s"
                 % (build, status, out))
    return out


def cache(build):
    """The cache of `build`: name -> value."""
    entries = {}
    with open(os.path.join(build, "CMakeCache.txt"), errors="replace") as f:
        for line in f:
            m = re.match(r"^([^#/][^:=]*):[A-Z]+=(.*)$", line.rstrip("\n"))
            if m:
                entries[m.group(1)] = m.group(2)
    return entries


def options_of(command, keep_definitions):
    """The options of a compile command, sorted: without the compiler, the
    source, the object file and the include directories, and without the
    definitions unless `keep_definitions`."""
    words = shlex.split(command)[1:]
    kept = []
    skip = False
    for word in words:
        if skip:
            skip = False
            continue
        if word in ("-o", "-c", "-isystem", "-iquote", "-idirafter", "-I",
                    "-MF", "-MT", "-MQ"):
            skip = True
            continue
        if word.startswith("-I") or (word.startswith("-D")
                                     and not keep_definitions):
            continue
        kept.append(word)
    return sorted(kept)


def compile_commands(build):
    """(source, target) -> command of the build's compile_commands.json."""
    path = os.path.join(build, "compile_commands.json")
    with open(path) as f:
        entries = json.load(f)
    commands = {}
    for entry in entries:
        command = entry.get("command")
        if command is None:
            command = " ".join(shlex.quote(a) for a in entry["arguments"])
        source = os.path.realpath(os.path.join(entry["directory"],
                                               entry["file"]))
        m = re.search(r"CMakeFiles/([^/ ]+)\.dir/", command)
        target = m.group(1) if m else "?"
        commands[(source, target)] = command
    return commands


def inside(path, root):
    return path == root or path.startswith(root.rstrip("/") + "/")


def tadah_sources(commands, work, lammps):
    """The compile commands of sources of the repository: not under a
    directory `external`, the scratch directory or the LAMMPS sources, and
    not compiled into the LAMMPS library (the sources of ML-TADAH)."""
    found = {}
    for (source, target), command in commands.items():
        if (inside(source, REPOSITORY) and not inside(source, work)
                and not inside(source, lammps)
                and "/external/" not in source[len(REPOSITORY):]
                and target != "lammps"):
            found[(source, target)] = command
    return found


# The directory of the build tree in which the integration writes the files
# of src/ that it patches (lammps/integration/TadahLAMMPSProjectInclude.cmake).
PATCHED = "/ml-tadah-patched/src/"


def lammps_sources(commands, lammps):
    """The compile commands of the LAMMPS sources. A patched copy,
    <build>/ml-tadah-patched/src/<file>, counts as src/<file> of the LAMMPS
    sources, which it takes the place of: compiling both fails."""
    found = {}
    for (source, target), command in commands.items():
        at = source.find(PATCHED)
        if at >= 0:
            original = os.path.join(lammps, "src", source[at + len(PATCHED):])
            if (original, target) in commands:
                fail("%s (%s) is compiled, and its patched copy %s too"
                     % (original, target, source))
            found[(original, target)] = command
        elif inside(source, lammps):
            found[(source, target)] = command
    return found


def compare(name, built, reference, keep_definitions, what):
    """Every command of `reference` has one in `built` with its options."""
    missing = sorted(set(reference) - set(built))
    extra = sorted(set(built) - set(reference))
    for source, target in missing[:3]:
        fail("%s: %s (%s) is compiled in %s, not in %s"
             % (name, source, target, what, name))
    for source, target in extra[:3]:
        fail("%s: %s (%s) is compiled, not in %s" % (name, source, target, what))
    wrong = 0
    for key in sorted(set(reference) & set(built)):
        a = options_of(built[key], keep_definitions)
        b = options_of(reference[key], keep_definitions)
        if a != b:
            wrong += 1
            if wrong <= 3:
                only_a = sorted((collections.Counter(a) - collections.Counter(b)).elements())
                only_b = sorted((collections.Counter(b) - collections.Counter(a)).elements())
                fail("%s: %s (%s) is compiled with other options than in %s: "
                     "%s added, %s missing\n  %s"
                     % (name, key[0], key[1], what, only_a, only_b, built[key]))
    if wrong > 3:
        fail("%s: ... and %d more such sources" % (name, wrong - 3))
    return len(set(reference) & set(built))


def check_configure(args, openmp):
    lammps = os.path.realpath(args.lammps)
    work = os.path.realpath(args.work)
    dummy = new_directory(os.path.join(work, "dummy"))
    library = os.path.join(dummy, "liblammps.a")
    open(library, "w").close()
    common = ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_LAMMPS_DIR=" + lammps,
              "-DTADAH_ENABLE_OPENMP=" + openmp, "-DTADAH_SOLVERS_MPI=OFF",
              "-DPKG_ORIENT=ON", "-DBUILD_TESTING=OFF",
              "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"]
    a = os.path.join(work, "a")
    b = os.path.join(work, "b")
    c = os.path.join(work, "c")
    for d in (a, b, c):
        shutil.rmtree(d, ignore_errors=True)

    _, out = configure(args, REPOSITORY, a, common)
    make_test = [line for line in out.splitlines()
                 if "make test" in line or "ctest --test-dir" in line]
    if len(make_test) != 1 or "make test" in make_test[0]:
        fail("the configure step printed %d lines with 'make test' or "
             "'ctest --test-dir', expected one, the latter (the table of "
             "Tadah!):\n  %s" % (len(make_test), "\n  ".join(make_test)))
    first = compile_commands(a)
    first_cache = cache(a)
    configure_again(args, a)
    second = compile_commands(a)
    second_cache = cache(a)

    configure(args, REPOSITORY, b, common + ["-DTADAH_LAMMPS_LIB=" + library])
    b_cache = cache(b)
    b_commands = compile_commands(b)
    if any(inside(key[0], lammps) for key in b_commands):
        sys.exit("the reference build %s compiles LAMMPS sources" % b)

    configure(args, os.path.join(lammps, "cmake"), c,
              ["-DCMAKE_BUILD_TYPE=" + first_cache.get("CMAKE_BUILD_TYPE", ""),
               "-DBUILD_MPI=OFF", "-DBUILD_OMP=" + openmp,
               "-DPKG_MOLECULE=ON", "-DPKG_ORIENT=ON",
               "-DDOWNLOAD_POTENTIALS=OFF",
               "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"])
    c_commands = lammps_sources(compile_commands(c), lammps)

    for name, entries, commands in (("the first configure", first_cache, first),
                                     ("the second configure", second_cache,
                                      second)):
        for entry in ("CMAKE_BUILD_TYPE", "CMAKE_INSTALL_PREFIX",
                      "CMAKE_POSITION_INDEPENDENT_CODE"):
            if entries.get(entry) != b_cache.get(entry):
                fail("%s: the cache holds %s=%r, a build without LAMMPS %r"
                     % (name, entry, entries.get(entry), b_cache.get(entry)))
        ntadah = compare(name, tadah_sources(commands, work, lammps),
                         tadah_sources(b_commands, work, lammps), False,
                         "a build that compiles no LAMMPS (%s)" % b)
        nlammps = compare(name, lammps_sources(commands, lammps), c_commands,
                          True, "LAMMPS' own build (%s)" % c)
        print("%s: %d sources of Tadah! and %d of LAMMPS compared"
              % (name, ntadah, nlammps), flush=True)
        if ntadah == 0 or nlammps == 0:
            fail("%s: nothing to compare" % name)
        for package in ("MOLECULE", "ORIENT"):
            folder = os.path.join(lammps, "src", package)
            if not any(inside(key[0], folder) for key in commands):
                fail("%s: no source of the package %s is compiled"
                     % (name, package))
    if openmp == "OFF":
        check_other_configures(args, common, c_commands, first_cache)
    return a


def check_other_configures(args, common, c_commands, first_cache):
    """HPO configured alone, which declares no TADAH_ENABLE_OPENMP, and a
    configure with TADAH_SOLVERS_MPI=ON (where the machine has MPI): the
    sources of LAMMPS keep the options and definitions of LAMMPS' own
    build with OpenMP off, and MPI off or on."""
    lammps = os.path.realpath(args.lammps)
    work = os.path.realpath(args.work)
    alone = os.path.join(work, "solvers_alone")
    shutil.rmtree(alone, ignore_errors=True)
    configure(args, os.path.join(REPOSITORY, "solvers"), alone,
              [o for o in common if not o.startswith("-DTADAH_ENABLE_")])
    n = compare("HPO configured alone", lammps_sources(compile_commands(alone),
                                                       lammps),
                c_commands, True, "LAMMPS' own build with OpenMP off")
    print("HPO configured alone: %d sources of LAMMPS compared" % n,
          flush=True)
    if not args.mpi:
        print("the configure with TADAH_SOLVERS_MPI=ON is not run: the build "
              "that runs the check found no MPI", flush=True)
        return
    mpi = os.path.join(work, "mpi")
    mpi_c = os.path.join(work, "mpi_c")
    for d in (mpi, mpi_c):
        shutil.rmtree(d, ignore_errors=True)
    configure(args, REPOSITORY, mpi,
              [o for o in common if o != "-DTADAH_SOLVERS_MPI=OFF"]
              + ["-DTADAH_SOLVERS_MPI=ON"])
    configure(args, os.path.join(lammps, "cmake"), mpi_c,
              ["-DCMAKE_BUILD_TYPE=" + first_cache.get("CMAKE_BUILD_TYPE", ""),
               "-DBUILD_MPI=ON", "-DBUILD_OMP=OFF",
               "-DPKG_MOLECULE=ON", "-DPKG_ORIENT=ON",
               "-DDOWNLOAD_POTENTIALS=OFF",
               "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"])
    n = compare("TADAH_SOLVERS_MPI=ON", lammps_sources(compile_commands(mpi), lammps),
                lammps_sources(compile_commands(mpi_c), lammps), True,
                "LAMMPS' own build with MPI on (%s)" % mpi_c)
    print("TADAH_SOLVERS_MPI=ON: %d sources of LAMMPS compared" % n, flush=True)


def check_build(args, a):
    jobs = str(args.jobs)
    status, out = run([args.cmake, "--build", a, "--parallel", jobs])
    if status != 0:
        sys.exit("the build failed (exit %d):\n%s" % (status, out[-20000:]))
    names = []
    for folder, _, files in os.walk(a):
        names.extend(os.path.join(folder, f) for f in files)
    if not any(re.match(r"liblammps.*\.a$", os.path.basename(n)) for n in names):
        fail("the build tree holds no LAMMPS library (liblammps*.a)")
    lmp = [n for n in names if re.match(r"lmp(_.*)?$", os.path.basename(n))]
    if lmp:
        fail("the build made lmp: %s" % lmp)

    tadah = os.path.join(a, "tadah")
    search = new_directory(os.path.join(args.work, "search"))
    shutil.copy(os.path.join(TUTORIAL, "data", "ta_eos_train.tadahdb"), search)
    shutil.copy(os.path.join(TUTORIAL, "lammps", "ecoh_a0.in"), search)
    shutil.copy(os.path.join(HERE, "search", "config.train"), search)
    environment = dict(os.environ, OMP_NUM_THREADS="1")
    status, out = run([tadah, "train", "--config", "config.train"],
                      cwd=search, env=environment, timeout=600)
    if status != 0:
        fail("the nested fit of tadah train exited with %d:\n%s"
             % (status, out[-5000:]))
    if not os.path.isfile(os.path.join(search, "pot_nfp.tadah")):
        fail("the nested fit of tadah train wrote no pot_nfp.tadah")
    rows = read_table(os.path.join(search, "stage2_outvar.tadah"))
    if len(rows) < 2:
        fail("stage2_outvar.tadah holds %d rows, expected an evaluation of each "
             "grid point" % len(rows))
    # Ecoh (eV/atom) and the relaxed a0 (Å, inside the --hotvar range).
    for row in rows:
        for column, low, high in (("Ecoh", 1.0, 20.0), ("a0", 3.1, 3.5)):
            value = row.get(column, "missing")
            try:
                number = float(value)
            except ValueError:
                number = math.nan
            if not (math.isfinite(number) and low <= number <= high):
                fail("stage2_outvar.tadah: %s is %r, not a value of bcc Ta that "
                     "LAMMPS computed" % (column, value))

    prefix = new_directory(os.path.join(args.work, "install"))
    status, out = run([args.cmake, "--install", a, "--prefix", prefix])
    if status != 0:
        fail("cmake --install failed (exit %d):\n%s" % (status, out[-5000:]))
    installed = []
    for folder, _, files in os.walk(prefix):
        installed.extend(os.path.relpath(os.path.join(folder, f), prefix)
                         for f in files)
    if "bin/tadah" not in installed:
        fail("the install holds no bin/tadah")
    of_lammps = re.compile(r"(?i)^(lmp([_.].*)?|liblammps.*|lammps)$")
    for path in sorted(installed):
        if any(of_lammps.match(part) for part in path.split(os.sep)):
            fail("the install holds a file of LAMMPS: %s" % path)
    print("built; the nested fit ran %d evaluations with LAMMPS; %d files "
          "installed" % (len(rows), len(installed)), flush=True)


def read_table(path):
    """The rows of a history file: dictionaries by the names of the header
    (its last line that starts with '#')."""
    if not os.path.isfile(path):
        fail("%s was not written" % path)
        return []
    header, rows = None, []
    with open(path) as f:
        for line in f:
            if line.startswith("#"):
                header = line.lstrip("#").split()
            elif line.strip() and header:
                rows.append(dict(zip(header, line.split())))
    return rows


def check_refusals(args):
    work = os.path.realpath(args.work)
    lammps = os.path.realpath(args.lammps)
    dummy = new_directory(os.path.join(work, "dummy"))
    for name in ("liblammps.a", "liblammps.so"):
        open(os.path.join(dummy, name), "w").close()
    cases = (
        ("shared, no library", ["-DBUILD_SHARED_LIBS=ON"],
         "this build compiles a static LAMMPS library only"),
        ("static, shared library",
         ["-DBUILD_SHARED_LIBS=OFF",
          "-DTADAH_LAMMPS_LIB=" + os.path.join(dummy, "liblammps.so")],
         "a static Tadah! build does not link"),
        ("shared, static library",
         ["-DBUILD_SHARED_LIBS=ON",
          "-DTADAH_LAMMPS_LIB=" + os.path.join(dummy, "liblammps.a")],
         "The static LAMMPS library is not compatible with a shared Tadah! build"),
    )
    for index, (name, options, expected) in enumerate(cases):
        build = os.path.join(work, "refusal%d" % index)
        shutil.rmtree(build, ignore_errors=True)
        status, out = configure(
            args, REPOSITORY, build,
            ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_LAMMPS_DIR=" + lammps] + options,
            must_pass=False)
        flat = " ".join(out.split())
        if status == 0:
            fail("%s: the configure step passed" % name)
        elif expected not in flat:
            fail("%s: the configure step stopped without '%s':\n%s"
                 % (name, expected, out[-3000:]))
        elif "Fetching dlib" in out:
            fail("%s: the refusal came after the dependencies were fetched"
                 % name)
        else:
            print("%s: refused" % name, flush=True)


def configure_shared(args, name, options):
    """A shared Tadah! build, DIR/`name`, with nested fitting and a shared
    LAMMPS library: an empty file, DIR/shared_lammps/liblammps.so, of which
    the configure step reads the name alone. The file API is asked for the
    code model. Returns the build directory and that of the library."""
    lammps = os.path.realpath(args.lammps)
    work = os.path.realpath(args.work)
    folder = new_directory(os.path.join(work, "shared_lammps"))
    library = os.path.join(folder, "liblammps.so")
    open(library, "w").close()
    build = os.path.join(work, name)
    shutil.rmtree(build, ignore_errors=True)
    ask_code_model(build)
    configure(args, REPOSITORY, build,
              ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_LAMMPS_DIR=" + lammps,
               "-DBUILD_SHARED_LIBS=ON", "-DTADAH_LAMMPS_LIB=" + library,
               "-DBUILD_TESTING=OFF"] + options)
    return build, folder


def ask_code_model(build):
    """Asks the file API for the code model at the next configure of
    `build`."""
    query = os.path.join(build, ".cmake", "api", "v1", "query")
    os.makedirs(query, exist_ok=True)
    open(os.path.join(query, "codemodel-v2"), "w").close()


def resolved(fragment, build):
    """`fragment` with each file it names read against `build`: CMake 3.20
    writes the files under the top directory of the build relative to the
    build directory ('../needs_lammps/liblammps.a'), later versions write
    them absolute. A word is a file when it holds a '/' and does not start
    with '-' (an option) or '$' (a run path variable)."""
    words = shlex.split(fragment)
    files = [w for w in words if "/" in w and w[0] not in "-$"]
    if not files:
        return fragment
    return shlex.join(
        os.path.normpath(os.path.join(build, w)) if w in files else w
        for w in words)


def code_model_targets(build):
    """{name: description} of the targets of `build`, from the code model of
    the file API."""
    reply = os.path.join(build, ".cmake", "api", "v1", "reply")
    indexes = sorted(f for f in os.listdir(reply) if f.startswith("index-"))
    if not indexes:
        sys.exit("the configure of %s wrote no reply of the file API" % build)
    with open(os.path.join(reply, indexes[-1])) as f:
        index = json.load(f)
    models = [o for o in index["objects"] if o["kind"] == "codemodel"]
    if not models:
        sys.exit("the file API of %s gave no code model" % build)
    with open(os.path.join(reply, models[0]["jsonFile"])) as f:
        model = json.load(f)
    targets = {}
    for target in model["configurations"][0]["targets"]:
        with open(os.path.join(reply, target["jsonFile"])) as f:
            targets[target["name"]] = json.load(f)
    return targets


def link_fragments(build, name):
    """The fragments of the link line of the target `name`, in its order,
    from the code model of the file API in `build`; each file in them is
    absolute."""
    targets = code_model_targets(build)
    if name not in targets:
        sys.exit("the build %s has no target %s" % (build, name))
    link = targets[name].get("link", {})
    return [resolved(f["fragment"], build)
            for f in link.get("commandFragments", [])]


def run_path(build, name):
    """The directories of the run path on the link line of the target
    `name`, from the code model of the file API in `build`."""
    folders = []
    for fragment in link_fragments(build, name):
        for m in re.finditer(r"-rpath[,=]([^ ,]+)", fragment):
            folders.extend(p for p in m.group(1).split(":") if p)
    return folders


def check_position_independent(build):
    """Every source of the static libraries that a shared library of `build`
    links, also through another static one, is compiled with -fPIC."""
    targets = {t["id"]: t for t in code_model_targets(build).values()}
    objects = ("STATIC_LIBRARY", "OBJECT_LIBRARY")
    taken = {}
    for target in targets.values():
        if target["type"] != "SHARED_LIBRARY":
            continue
        ids = [d["id"] for d in target.get("dependencies", [])]
        seen = set()
        while ids:
            other = targets.get(ids.pop())
            if other and other["type"] in objects and other["id"] not in seen:
                seen.add(other["id"])
                taken.setdefault(other["name"], (other, target["name"]))
                ids += [d["id"] for d in other.get("dependencies", [])]
    if "boost_iostream" not in taken:
        fail("no shared library links boost_iostream, so the check of the "
             "static libraries reads the wrong targets: %s" % sorted(taken))
    for name, (target, shared) in sorted(taken.items()):
        for group in target.get("compileGroups", []):
            flags = " ".join(f["fragment"] for f in
                             group.get("compileCommandFragments", []))
            if "-fPIC" not in flags.split():
                fail("the static library %s, which the shared library %s "
                     "links, is compiled without -fPIC: %s"
                     % (name, shared, flags))
    print("read the options of the static libraries in shared ones: %s"
          % ", ".join(sorted(taken)), flush=True)


def check_named_libraries(build):
    """The link line of libtadah.solvers names the libraries of Tadah! that
    liblammps loads whether it uses a symbol of them or not."""
    line = shlex.split(" ".join(link_fragments(build, "tadah.solvers")))
    words = [w for word in line for w in
             (word[4:].split(",") if word.startswith("-Wl,") else [word])]
    named, keeps = set(), [False]
    for word in words:
        if word == "--push-state":
            keeps.append(keeps[-1])
        elif word == "--pop-state":
            keeps.pop()
        elif word in ("--no-as-needed", "--as-needed"):
            keeps[-1] = word == "--no-as-needed"
        elif keeps[-1]:
            named.add(os.path.basename(word))
    for name in ("core", "models", "md"):
        if "libtadah.%s.so" % name not in named:
            fail("the link line of libtadah.solvers does not name "
                 "libtadah.%s.so after --no-as-needed: %s"
                 % (name, " ".join(line)))
    print("libtadah.solvers names, used or not: %s"
          % ", ".join(sorted(named)), flush=True)


def check_shared(args):
    build, folder = configure_shared(args, "shared", [])
    folders = run_path(build, "tadah")
    if os.path.realpath(folder) not in [os.path.realpath(p) for p in folders]:
        fail("the run path of tadah does not hold %s, the directory of the "
             "shared LAMMPS library; it holds: %s" % (folder, folders))
    else:
        print("the run path of tadah holds the directory of the shared "
              "LAMMPS library", flush=True)
    installed = installed_libraries(build)
    if "libtadah.solvers.so" not in installed:
        fail("the install of the shared build writes no libtadah.solvers.so;"
             " it writes: %s" % installed)
    earlier_names = [n for n in installed if "hpo" in n.lower()]
    if earlier_names:
        fail("the install of the shared build writes %s" % earlier_names)
    if "libtadah.solvers.so" in installed and not earlier_names:
        print("the install writes libtadah.solvers.so", flush=True)
    check_position_independent(build)
    if sys.platform.startswith("linux"):
        check_named_libraries(build)


def installed_libraries(build):
    """The file names of the libraries lib*.so that the install scripts
    (cmake_install.cmake) of `build` install, sorted."""
    names = set()
    for folder, _, files in os.walk(build):
        if "cmake_install.cmake" in files:
            with open(os.path.join(folder, "cmake_install.cmake")) as f:
                text = f.read()
            names.update(re.findall(r"(lib[A-Za-z0-9_.+-]*?\.so)\b", text))
    return sorted(names)


# A JPEG, PNG or zlib library as a link line names it (libpng16.so, -lz).
SUPPORT_LIBRARY = re.compile(r"(^|/)lib(jpeg|png[0-9]*|z)\.[^/]*$"
                             r"|^-l(jpeg|png[0-9]*|z)$")


def write_lammps_cache(folder, entries):
    """CMakeCache.txt of `folder` with `entries` (name, type, value), as
    CMake writes a cache; with None, no cache."""
    path = os.path.join(folder, "CMakeCache.txt")
    if entries is None:
        if os.path.exists(path):
            os.remove(path)
        return
    with open(path, "w") as out:
        out.write("# This is the CMakeCache file.\n"
                  "# For build in directory: %s\n\n"
                  "########################\n# EXTERNAL cache entries\n"
                  "########################\n\n" % folder)
        for name, kind, value in entries:
            out.write("//An entry of the check\n%s:%s=%s\n\n"
                      % (name, kind, value))
        out.write("########################\n# INTERNAL cache entries\n"
                  "########################\n\n"
                  "CMAKE_CACHEFILE_DIR:INTERNAL=%s\n" % folder)


# What the cache of a LAMMPS build holds of MPI, OpenMP and the pair style,
# for a library that fits a static Tadah! build with OpenMP and without MPI.
LAMMPS_FITS = [("BUILD_MPI", "BOOL", "OFF"), ("BUILD_OMP", "BOOL", "OFF"),
               ("PKG_ML-TADAH", "BOOL", "ON")]

# The options that give a LAMMPS build the pair style (the Installation
# page, "LAMMPS with ML-TADAH").
ML_TADAH_OPTIONS = [
    "-DPKG_ML-TADAH=ON",
    "-DCMAKE_PROJECT_INCLUDE=" + os.path.join(
        REPOSITORY, "lammps", "integration",
        "TadahLAMMPSProjectInclude.cmake"),
    "-DTADAH_LAMMPS_SOURCE_DIR=" + os.path.join(REPOSITORY, "lammps")]


def position(fragments, word):
    """The index of the first fragment that holds `word` as one of its
    words, or -1."""
    for index, fragment in enumerate(fragments):
        if word in shlex.split(fragment):
            return index
    return -1


def check_needs(args):
    lammps = os.path.realpath(args.lammps)
    work = os.path.realpath(args.work)
    folder = new_directory(os.path.join(work, "needs_lammps"))
    library = os.path.join(folder, "liblammps.a")
    open(library, "w").close()
    files = new_directory(os.path.join(work, "needs_files"))
    # Static names: CMake links a shared library file in which it reads no
    # name (an empty file) by -l<name>, not by its path.
    jpeg = os.path.join(files, "libjpeg.a")
    png = os.path.join(files, "libpng16.a")
    other_png = os.path.join(files, "libpng.a")
    zlib = os.path.join(files, "libz.a")
    for path in (jpeg, png, other_png, zlib):
        open(path, "w").close()
    build = os.path.join(work, "needs")
    shutil.rmtree(build, ignore_errors=True)
    ask_code_model(build)
    options = ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_LAMMPS_DIR=" + lammps,
               "-DBUILD_SHARED_LIBS=OFF", "-DTADAH_LAMMPS_LIBS=-lpackage",
               "-DBUILD_TESTING=OFF"]

    def found(switches):
        return LAMMPS_FITS + [("WITH_JPEG", "BOOL", switches[0]),
                ("WITH_PNG", "BOOL", switches[1]),
                ("WITH_GZIP", "BOOL", "ON"),
                ("JPEG_LIBRARY_DEBUG", "FILEPATH", "JPEG_LIBRARY_DEBUG-NOTFOUND"),
                ("JPEG_LIBRARY_RELEASE", "FILEPATH", jpeg),
                ("PNG_LIBRARY", "FILEPATH", png),
                ("PNG_LIBRARY_DEBUG", "FILEPATH", "PNG_LIBRARY_DEBUG-NOTFOUND"),
                ("PNG_LIBRARY_RELEASE", "FILEPATH", other_png),
                ("ZLIB_LIBRARY_DEBUG", "FILEPATH", "ZLIB_LIBRARY_DEBUG-NOTFOUND"),
                ("ZLIB_LIBRARY_RELEASE", "FILEPATH", zlib)]

    no_jpeg_file = [e for e in found(("ON", "OFF"))
                    if e[0] != "JPEG_LIBRARY_RELEASE"]
    # (name, the cache beside the library, the files expected on the link
    # line in their order, what the configure step says)
    cases = (
        ("JPEG and PNG support", found(("ON", "ON")), [jpeg, png, zlib],
         [jpeg, png, zlib]),
        ("PNG support alone", found(("OFF", "ON")), [png, zlib], []),
        ("neither", found(("OFF", "OFF")), [], []),
        ("JPEG support, no library file in the cache", no_jpeg_file, [],
         ["CMake Warning", "WITH_JPEG=ON", "TADAH_LAMMPS_LIBS", "-ljpeg"]),
        ("no CMakeCache.txt beside the library", None, [],
         ["no CMakeCache.txt beside it",
          '-DTADAH_LAMMPS_LIBS="-ljpeg;-lpng;-lz"']),
    )
    for name, entries, expected, said in cases:
        write_lammps_cache(folder, entries)
        _, out = configure(args, REPOSITORY, build,
                           options + ["-DTADAH_LAMMPS_LIB=" + library])
        flat = " ".join(out.split())
        fragments = link_fragments(build, "tadah")
        at = position(fragments, library)
        package = position(fragments, "-lpackage")
        if at < 0 or package < at:
            sys.exit("%s: the link line of tadah does not hold the LAMMPS "
                     "library and then -lpackage:\n%s" % (name, fragments))
        places = [position(fragments, path) for path in expected]
        if -1 in places or places != sorted(places) or (
                places and places[0] < package):
            fail("%s: the link line of tadah does not hold %s in this "
                 "order after the LAMMPS library and -lpackage (positions "
                 "%s, the library at %d):\n  %s"
                 % (name, expected, places, at, "\n  ".join(fragments)))
        for path in (jpeg, png, other_png, zlib):
            if path not in expected and position(fragments, path) >= 0:
                fail("%s: the link line of tadah holds %s, which this "
                     "LAMMPS library does not call" % (name, path))
        for text in said:
            if text not in flat:
                fail("%s: the configure step does not print '%s':\n%s"
                     % (name, text, out[-3000:]))
        if "CMake Warning" not in said and "TADAH_LAMMPS_LIBS (such as" in flat:
            fail("%s: the configure step warns of a library that the cache "
                 "names:\n%s" % (name, out[-3000:]))
        print("%s: the link line of tadah holds %s"
              % (name, expected or "none of the three"), flush=True)

    # LAMMPS' own configure, as the Installation page writes it for a
    # library built separately.
    own = os.path.join(work, "needs_lammps_build")
    shutil.rmtree(own, ignore_errors=True)
    ask_code_model(own)
    own_options = ["-DBUILD_MPI=OFF", "-DDOWNLOAD_POTENTIALS=OFF"] \
        + ML_TADAH_OPTIONS
    if os.path.isfile(os.path.join(lammps, "cmake", "Modules", "Packages",
                                   "GRAPHICS.cmake")):
        own_options.append("-DPKG_GRAPHICS=ON")
    configure(args, os.path.join(lammps, "cmake"), own, own_options)
    wanted = [word for fragment in link_fragments(own, "lmp")
              for word in shlex.split(fragment) if SUPPORT_LIBRARY.search(word)]
    open(os.path.join(own, "liblammps.a"), "w").close()
    configure(args, REPOSITORY, build,
              options + ["-DTADAH_LAMMPS_LIB="
                         + os.path.join(own, "liblammps.a")])
    fragments = link_fragments(build, "tadah")
    for word in wanted:
        if position(fragments, word) < 0:
            fail("LAMMPS' own program lmp links %s, and the link line of "
                 "tadah with the library of that build does not hold it:"
                 "\n  %s" % (word, "\n  ".join(fragments)))
    if wanted:
        print("the link line of tadah holds what LAMMPS' own program links "
              "of JPEG, PNG and zlib: %s" % wanted, flush=True)
    else:
        print("LAMMPS found no JPEG and no PNG library on this machine: its "
              "own configure is not compared", flush=True)


def check_fragments(args):
    """The link line of a code model that holds its files relative to the
    build directory, as CMake 3.20 writes it, is read as one that holds them
    absolute: a reply of the file API written here, in both forms."""
    work = os.path.realpath(args.work)
    for form in ("absolute", "relative"):
        top = os.path.join(work, form)
        build = os.path.join(top, "build")
        library = os.path.join(top, "needs_lammps", "liblammps.a")
        with_space = os.path.join(top, "files", "lib png.a")
        shared = os.path.join(top, "shared_lammps")
        fragments = ["-O3 -DNDEBUG", "-Wl,-rpath," + shared, library,
                     "-ldl", "-lpackage", "/usr/lib/libjpeg.a",
                     shlex.quote(with_space)]
        if form == "relative":
            fragments[2] = "../needs_lammps/liblammps.a"
            fragments[6] = "'../files/lib png.a'"
        reply = os.path.join(build, ".cmake", "api", "v1", "reply")
        shutil.rmtree(top, ignore_errors=True)
        os.makedirs(reply)
        # The index, the code model and the target, as the file API
        # writes them (only the members that the check reads).
        files = {
            "index-1.json": {"objects": [
                {"kind": "codemodel", "jsonFile": "codemodel-v2-1.json"}]},
            "codemodel-v2-1.json": {"configurations": [{"targets": [
                {"name": "tadah", "jsonFile": "target-tadah-1.json"}]}]},
            "target-tadah-1.json": {"link": {"commandFragments": [
                {"fragment": f, "role": "libraries"} for f in fragments]}},
        }
        for name, content in files.items():
            with open(os.path.join(reply, name), "w") as out:
                json.dump(content, out)
        found = link_fragments(build, "tadah")
        at = position(found, library)
        package = position(found, "-lpackage")
        if at < 0 or package < at:
            fail("the %s form: the link line does not hold %s and then "
                 "-lpackage:\n  %s" % (form, library, "\n  ".join(found)))
        if position(found, with_space) < 0:
            fail("the %s form: the link line does not hold the file with a "
                 "space in its name:\n  %s" % (form, "\n  ".join(found)))
        if position(found, "/usr/lib/libjpeg.a") < 0:
            fail("the %s form: the link line does not hold an absolute path "
                 "as it is:\n  %s" % (form, "\n  ".join(found)))
        if run_path(build, "tadah") != [shared]:
            fail("the %s form: the run path is %s, not [%r]"
                 % (form, run_path(build, "tadah"), shared))
        print("the %s form: the link line of tadah holds the files by their "
              "absolute paths" % form, flush=True)


def lammps_cache(mpi, omp, pkg):
    """The entries BUILD_MPI, BUILD_OMP and PKG_ML-TADAH of the cache of a
    LAMMPS build. `pkg`: "ON" or "OFF" (the option of the integration),
    "UNINITIALIZED" (ON from a configure line, and nothing declared it), or
    None (no entry)."""
    entries = [("BUILD_MPI", "BOOL", mpi), ("BUILD_OMP", "BOOL", omp)]
    if pkg == "UNINITIALIZED":
        entries.append(("PKG_ML-TADAH", "UNINITIALIZED", "ON"))
    elif pkg is not None:
        entries.append(("PKG_ML-TADAH", "BOOL", pkg))
    return entries


def check_fits(args):
    lammps = os.path.realpath(args.lammps)
    work = os.path.realpath(args.work)
    folder = new_directory(os.path.join(work, "fits_lammps"))
    static = os.path.join(folder, "liblammps.a")
    shared = os.path.join(folder, "liblammps.so")
    for path in (static, shared):
        open(path, "w").close()
    common = ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_LAMMPS_DIR=" + lammps,
              "-DBUILD_TESTING=OFF"]
    static_options = common + ["-DBUILD_SHARED_LIBS=OFF",
                               "-DTADAH_LAMMPS_LIB=" + static]
    pkg_named = ["-DPKG_ML-TADAH=ON", "-DCMAKE_PROJECT_INCLUDE",
                 "-DTADAH_LAMMPS_SOURCE_DIR"]

    # (name, the cache beside the library, options, what the message names)
    refusals = (
        ("MPI library, tadah without MPI", lammps_cache("ON", "OFF", "ON"),
         ["-DTADAH_SOLVERS_MPI=OFF"],
         ["BUILD_MPI=ON", "-DTADAH_SOLVERS_MPI=ON", "-DBUILD_MPI=OFF"]),
        ("library without MPI, tadah with MPI",
         lammps_cache("OFF", "OFF", "ON"), ["-DTADAH_SOLVERS_MPI=ON"],
         ["BUILD_MPI=OFF", "-DTADAH_SOLVERS_MPI=OFF", "-DBUILD_MPI=ON"]),
        ("OpenMP library, tadah without OpenMP",
         lammps_cache("OFF", "ON", "ON"), ["-DTADAH_ENABLE_OPENMP=OFF"],
         ["BUILD_OMP=ON", "-DTADAH_ENABLE_OPENMP=ON", "-DBUILD_OMP=OFF"]),
        ("no PKG_ML-TADAH", lammps_cache("OFF", "OFF", None), [], pkg_named),
        ("PKG_ML-TADAH OFF", lammps_cache("OFF", "OFF", "OFF"), [],
         pkg_named),
        ("PKG_ML-TADAH from the configure line alone",
         lammps_cache("OFF", "OFF", "UNINITIALIZED"), [], pkg_named),
        ("MPI, OpenMP and no PKG_ML-TADAH", lammps_cache("ON", "ON", None),
         ["-DTADAH_SOLVERS_MPI=OFF", "-DTADAH_ENABLE_OPENMP=OFF"],
         ["-DTADAH_SOLVERS_MPI=ON", "-DTADAH_ENABLE_OPENMP=ON"] + pkg_named),
    )
    for index, (name, entries, options, named) in enumerate(refusals):
        write_lammps_cache(folder, entries)
        build = os.path.join(work, "fits_refusal%d" % index)
        shutil.rmtree(build, ignore_errors=True)
        status, out = configure(args, REPOSITORY, build,
                                static_options + options, must_pass=False)
        flat = " ".join(out.split())
        if status == 0:
            fail("%s: the configure step passed" % name)
            continue
        missing = [text for text in named if text not in flat]
        if out.count("CMake Error") != 1 or missing:
            fail("%s: the configure step stopped without one message that "
                 "names %s (%d messages, without %s):\n%s"
                 % (name, named, out.count("CMake Error"), missing,
                    out[-3000:]))
        elif "Fetching dlib" in out:
            fail("%s: the refusal came after the dependencies were fetched"
                 % name)
        else:
            print("%s: refused, with %s" % (name, named), flush=True)

    # (name, the cache beside the library, options, what the configure
    # step says)
    cannot = "cannot check that its MPI, OpenMP and pair style fit"
    passes = [
        ("no CMakeCache.txt beside the library", None,
         static_options + ["-DTADAH_SOLVERS_MPI=OFF"], [cannot]),
        ("a cache without BUILD_MPI and BUILD_OMP",
         [("CMAKE_PROJECT_NAME", "STATIC", "other")],
         static_options + ["-DTADAH_SOLVERS_MPI=OFF"], [cannot]),
        ("a library that fits", lammps_cache("OFF", "ON", "ON"),
         static_options + ["-DTADAH_SOLVERS_MPI=OFF",
                           "-DTADAH_ENABLE_OPENMP=ON"],
         ["BUILD_MPI=OFF, BUILD_OMP=ON and PKG_ML-TADAH=ON in the "
          "CMakeCache.txt beside it fit this build"]),
        ("a shared library with OpenMP, tadah without OpenMP",
         lammps_cache("OFF", "ON", "ON"),
         common + ["-DBUILD_SHARED_LIBS=ON", "-DTADAH_LAMMPS_LIB=" + shared,
                   "-DTADAH_ENABLE_OPENMP=OFF"],
         ["fit this build"]),
    ]
    if args.mpi:
        # The library is liblammps.a, the name of an MPI build of LAMMPS
        # too: its cache decides, not its name.
        passes.append(
            ("an MPI library named liblammps.a, tadah with MPI",
             lammps_cache("ON", "OFF", "ON"),
             static_options + ["-DTADAH_SOLVERS_MPI=ON"], ["fit this build"]))
    for kind in ("static", "shared"):
        shutil.rmtree(os.path.join(work, "fits_" + kind), ignore_errors=True)
    for name, entries, options, said in passes:
        write_lammps_cache(folder, entries)
        kind = "shared" if "-DBUILD_SHARED_LIBS=ON" in options else "static"
        build = os.path.join(work, "fits_" + kind)
        status, out = configure(args, REPOSITORY, build, options,
                                must_pass=False)
        flat = " ".join(out.split())
        if status != 0:
            fail("%s: the configure step failed:\n%s" % (name, out[-3000:]))
            continue
        missing = [text for text in said if text not in flat]
        if missing:
            fail("%s: the configure step does not print %s:\n%s"
                 % (name, missing, out[-3000:]))
        else:
            print("%s: the configure step passes and says %s"
                  % (name, said), flush=True)


def build_files(root=REPOSITORY):
    """The build files of the repository `root`: every CMakeLists.txt and
    *.cmake outside the directories of tests, of third-party code
    (external), of the initial-cache presets (cmake/presets) and of build
    trees (a directory that holds CMakeCache.txt)."""
    found = []
    for folder, dirs, files in os.walk(root):
        rel = os.path.relpath(folder, root)
        parts = [] if rel == "." else rel.split(os.sep)
        if (parts and parts[0] in (".git", "docs")) or "tests" in parts \
                or "external" in parts or rel == os.path.join("cmake", "presets") \
                or (parts and "CMakeCache.txt" in files):
            dirs[:] = []
            continue
        for name in files:
            if name == "CMakeLists.txt" or name.endswith(".cmake"):
                found.append(os.path.join(folder, name))
    return sorted(found)


def sources_named():
    """name -> (version, address, checksum) of each line of the table of
    cmake/TadahSources.cmake, in its order."""
    with open(SOURCES_FILE) as f:
        text = f.read()
    found = re.findall(
        r"^tadah_source\(\s*(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*\)", text, re.M)
    sources = collections.OrderedDict()
    for name, version, url, checksum in found:
        if name in sources:
            sys.exit("%s names %s twice" % (SOURCES_FILE, name))
        sources[name] = (version, url, checksum)
    if tuple(sources) != SOURCE_NAMES:
        sys.exit("%s names the sources %s, expected %s"
                 % (SOURCES_FILE, list(sources), list(SOURCE_NAMES)))
    return sources


def release_named():
    """(release, address, checksum) as the build files name them."""
    return sources_named()["lammps"]


def check_build_files(release, url, checksum, root=REPOSITORY):
    """The build files of the repository `root`, or of a copy of them."""
    for name, (version, address, sha) in sources_named().items():
        if not re.fullmatch(r"[0-9a-f]{64}", sha):
            fail("the checksum named for %s is not a SHA256 checksum: %r"
                 % (name, sha))
        if not address.startswith("https://") \
                or not address.endswith(".tar.gz") or version not in address:
            fail("the address of the archive of %s is not that of the "
                 ".tar.gz archive of its release %s: %s"
                 % (name, version, address))
    files = build_files(root)
    sources_file = os.path.join(root, os.path.relpath(SOURCES_FILE, REPOSITORY))
    named = [path for path in files if release in open(path).read()]
    if named != [sources_file]:
        fail("the build files that name the release %s: %s, expected %s "
             "alone" % (release, named, sources_file))
    # No other build file names an archive, a checksum or a dependency.
    elsewhere = re.compile(
        r"\b[0-9a-f]{64}\b"
        r"|https?://\S+\.(?:tar\.gz|tgz|tar\.xz|tar\.bz2|zip)\b"
        r"|\bFetchContent_Declare\s*\(|\bURL_HASH\b|\bGIT_REPOSITORY\b")
    for path in files:
        if path == sources_file:
            continue
        with open(path) as f:
            for m in elsewhere.finditer(f.read()):
                fail("%s names a source itself (%s); the sources are named "
                     "in %s alone" % (path, m.group(0), sources_file))
    for library, module in sorted(LIBRARIES.items()):
        path = os.path.join(root, module, "CMakeLists.txt")
        with open(path) as f:
            text = f.read()
        declared = re.findall(
            r"\btadah_declare_source\(\s*%s\s*\)" % re.escape(library), text)
        if len(declared) != 1:
            fail("%s declares %s %d times from %s, expected once "
                 "(tadah_declare_source(%s))"
                 % (path, library, len(declared), sources_file, library))
    for option in ("TADAH_LAMMPS_DIR", "TADAH_LAMMPS_LIB",
                   "TADAH_SOURCES_DIR"):
        pattern = re.compile(
            r"\boption\(\s*%s\b|\bset\(\s*%s\s[^)]*\bCACHE\b" % (option, option))
        where = []
        for path in files:
            with open(path) as f:
                where += [path] * len(pattern.findall(f.read()))
        if len(where) != 1:
            fail("%s is declared %d times in the build files (%s), expected "
                 "once" % (option, len(where), where))


def check_build_tree_inside(work, release, url, checksum):
    """check_build_files() on a copy of the build files with a build tree
    made up inside it, as one with the release downloaded."""
    copy = os.path.join(work, "copy")
    shutil.rmtree(copy, ignore_errors=True)
    for path in build_files():
        target = os.path.join(copy, os.path.relpath(path, REPOSITORY))
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(path, target)
    tree = os.path.join(copy, "build")
    unpacked = os.path.join(tree, "_deps", "lammps-%s" % release)
    made = {
        os.path.join(tree, "CMakeCache.txt"):
            "CMAKE_HOME_DIRECTORY:INTERNAL=%s\n" % copy,
        os.path.join(tree, "CMakeFiles", "Makefile.cmake"):
            'set(CMAKE_MAKEFILE_DEPENDS\n  "%s/cmake/CMakeLists.txt"\n  )\n'
            % unpacked,
        os.path.join(unpacked, "cmake", "CMakeLists.txt"):
            "project(lammps CXX)\n",
    }
    for path, text in made.items():
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)
    check_build_files(release, url, checksum, copy)


def closed_port():
    """A port of this machine on which nothing listens."""
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def proxy_environment(proxy):
    """The environment with every proxy variable naming `proxy`."""
    environment = dict(os.environ)
    for name in ("no_proxy", "NO_PROXY"):
        environment.pop(name, None)
    for name in PROXY_VARIABLES:
        environment[name] = proxy
    return environment


def no_network():
    """The environment with every proxy variable naming a closed port, so
    no download can connect."""
    return proxy_environment("http://127.0.0.1:%d" % closed_port())


class RecordingProxy:
    """A proxy on a port of this machine that refuses every request (403)
    and records its first line: a download through it fails at once, and
    the check sees that it was tried."""

    def __enter__(self):
        self.requests = []
        self._stop = threading.Event()
        self._socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._socket.bind(("127.0.0.1", 0))
        self._socket.listen(16)
        self._socket.settimeout(0.2)
        self.port = self._socket.getsockname()[1]
        self._thread = threading.Thread(target=self._serve, daemon=True)
        self._thread.start()
        return self

    def __exit__(self, *exc):
        self._stop.set()
        self._thread.join()
        self._socket.close()

    def _serve(self):
        while not self._stop.is_set():
            try:
                conn, _ = self._socket.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            with conn:
                conn.settimeout(5)
                data = b""
                try:
                    while b"\r\n" not in data and len(data) < 4096:
                        chunk = conn.recv(1024)
                        if not chunk:
                            break
                        data += chunk
                except OSError:
                    pass
                line = data.split(b"\r\n")[0].decode("latin-1").strip()
                self.requests.append(line or "a connection without a request")
                try:
                    conn.sendall(b"HTTP/1.1 403 Forbidden\r\n"
                                 b"Content-Length: 0\r\n"
                                 b"Connection: close\r\n\r\n")
                except OSError:
                    pass

    def environment(self):
        return proxy_environment("http://127.0.0.1:%d" % self.port)


def check_sources_dir(args):
    sources = sources_named()
    trees = {"lammps": os.path.realpath(args.lammps)}
    for item in args.tree:
        name, _, path = item.partition("=")
        trees[name.lower()] = os.path.realpath(path)
    for name in sources:
        if name not in trees or not os.path.isdir(trees[name]):
            sys.exit("no source tree of %s is given (--tree %s=DIR)"
                     % (name, name))
    work = os.path.realpath(args.work)

    # The directory as the command leaves it.
    directory = new_directory(os.path.join(work, "tadah-sources"))
    for name, (version, url, checksum) in sources.items():
        os.symlink(trees[name], os.path.join(directory, name))
        with open(os.path.join(directory, name + ".sha256"), "w") as f:
            f.write(checksum + "\n")
    before = sorted(os.listdir(directory))
    preset = write_preset(args, "preset_sources_dir.cmake",
                          NOT_TAKEN + "|FETCHCONTENT_SOURCE_DIR_.*")

    def configure_from(build_name, expect_pass, what, again=False,
                       sources_dir=directory):
        """A configure in DIR/<build_name> with -DTADAH_SOURCES_DIR=
        <sources_dir>: of a new build tree, or `again` of the one there
        (its cache as an earlier configure left it)."""
        build = os.path.join(work, build_name)
        if again:
            command = [args.cmake, "-S", REPOSITORY, "-B", build]
        else:
            shutil.rmtree(build, ignore_errors=True)
            command = [args.cmake, "-S", REPOSITORY, "-B", build,
                       "-G", args.generator, "-C", preset,
                       "-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_ENABLE_OPENMP=OFF",
                       "-DTADAH_SOLVERS_MPI=OFF", "-DBUILD_TESTING=OFF",
                       "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF",
                       "-DFETCHCONTENT_BASE_DIR="
                       + os.path.join(build, "_deps")]
        command.append("-DTADAH_SOURCES_DIR=" + sources_dir)
        status, out = run(command, env=environment)
        if expect_pass and status != 0:
            fail("%s: the configure step from the directory failed (exit "
                 "%d):\n%s" % (what, status, out[-5000:]))
        elif not expect_pass and status == 0:
            fail("%s: the configure step passed" % what)
        return build, status, " ".join(out.split()), out

    def took_all(what, flat, out, sources_dir):
        """The configure step says it takes each source from sources_dir."""
        for name, (version, _, _) in sources.items():
            tree = os.path.join(sources_dir, name)
            if name == "lammps":
                text = "from the LAMMPS release %s in %s" % (version, tree)
            else:
                text = "%s %s: the source tree %s (TADAH_SOURCES_DIR)" \
                    % (name, version, tree)
            if text not in flat:
                fail("%s: the configure step does not say '%s':\n%s"
                     % (what, text, out[-5000:]))

    def stopped(what, build_name, expected, again=False):
        _, status, flat, out = configure_from(build_name, False, what, again)
        if status == 0:
            return
        errors = out.count("CMake Error")
        if errors != 1:
            fail("%s: the configure step stopped with %d messages, expected "
                 "one:\n%s" % (what, errors, out[-5000:]))
        for text in expected:
            if text not in flat:
                fail("%s: the message does not name '%s':\n%s"
                     % (what, text, out[-5000:]))
        print("%s: stopped with its message" % what, flush=True)

    with RecordingProxy() as proxy:
        environment = proxy.environment()

        # The command finds every tree there and changes nothing.
        status, out = run([args.cmake, "-D", "TADAH_SOURCES_DIR=" + directory,
                           "-P", FILL_COMMAND], env=environment)
        if status != 0:
            fail("the command failed on the filled directory (exit %d):\n%s"
                 % (status, out[-5000:]))
        for name, (version, _, _) in sources.items():
            text = "%s %s: %s is there" % (name, version,
                                          os.path.join(directory, name))
            if text not in out:
                fail("the command does not say '%s':\n%s" % (text, out))
        if sorted(os.listdir(directory)) != before:
            fail("the command changed the filled directory: %s, expected %s"
                 % (sorted(os.listdir(directory)), before))
        # Without TADAH_SOURCES_DIR it stops and writes nothing.
        empty = new_directory(os.path.join(work, "command_without_dir"))
        status, out = run([args.cmake, "-P", FILL_COMMAND], env=environment,
                          cwd=empty)
        if status == 0 or out.count("CMake Error") != 1 \
                or "-D TADAH_SOURCES_DIR=<directory>" not in " ".join(out.split()) \
                or os.listdir(empty):
            fail("without TADAH_SOURCES_DIR the command does not stop with "
                 "one message that names it, or writes into the working "
                 "directory (exit %d, %s):\n%s"
                 % (status, os.listdir(empty), out))

        # The configure step takes every source from the directory.
        build, status, flat, out = configure_from("sources_dir", True,
                                                  "first configure")
        if status == 0:
            took_all("first configure", flat, out, directory)
            deps = os.path.join(build, "_deps")
            populated = sorted(
                entry for entry in os.listdir(deps)
                if entry.endswith(("-src", "-subbuild"))
                or entry.startswith("lammps-")) if os.path.isdir(deps) else []
            if populated:
                fail("the configure step populated %s under %s"
                     % (populated, deps))
            print("configured from the directory", flush=True)

        # A tree of another release, and a tree that is not there: in a new
        # build tree and again in that of the configure that passed.
        gemmi = sources["gemmi"]
        stamp = os.path.join(directory, "gemmi.sha256")
        other = hashlib.sha256(b"another archive of gemmi\n").hexdigest()
        with open(stamp, "w") as f:
            f.write(other + "\n")
        expected = ["TADAH_SOURCES_DIR (%s)" % directory, other, gemmi[2],
                    gemmi[0], "fetch_sources.cmake"]
        stopped("another release", "sources_dir_other", expected)
        stopped("another release, again", "sources_dir", expected, True)
        with open(stamp, "w") as f:
            f.write(gemmi[2] + "\n")
        _, status, flat, out = configure_from(
            "sources_dir", True, "the release restored, again", True)
        if status == 0:
            took_all("the release restored, again", flat, out, directory)
        nlopt = os.path.join(directory, "nlopt")
        os.remove(nlopt)
        expected = ["holds no source tree of nlopt", nlopt,
                    "fetch_sources.cmake"]
        stopped("no tree", "sources_dir_missing", expected)
        stopped("no tree, again", "sources_dir", expected, True)
        os.symlink(trees["nlopt"], nlopt)

        # Another directory, named at the next configure of that build
        # tree: every source follows it.
        moved = new_directory(os.path.join(work, "tadah-sources-moved"))
        for name, (_, _, checksum) in sources.items():
            os.symlink(trees[name], os.path.join(moved, name))
            with open(os.path.join(moved, name + ".sha256"), "w") as f:
                f.write(checksum + "\n")
        _, status, flat, out = configure_from(
            "sources_dir", True, "another directory, again", True, moved)
        if status == 0:
            took_all("another directory, again", flat, out, moved)
            print("configured again from another directory", flush=True)

    for request in proxy.requests:
        fail("a download was tried through the proxy: %s" % request)


def check_sources(args):
    release, url, checksum = release_named()
    check_build_files(release, url, checksum)
    work = os.path.realpath(args.work)
    check_build_tree_inside(work, release, url, checksum)
    common = ["-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_ENABLE_OPENMP=OFF",
              "-DTADAH_SOLVERS_MPI=OFF", "-DBUILD_TESTING=OFF"]
    other = b"not the archive of the LAMMPS release\n"
    other_sum = hashlib.sha256(other).hexdigest()
    again = "the next configure step downloads it again"
    # (name, options, environment, archive content, texts the message
    # holds, texts it does not hold)
    cases = (
        ("downloads off", [], None, None,
         ["FETCHCONTENT_FULLY_DISCONNECTED=ON"], []),
        ("no network", ["-DFETCHCONTENT_FULLY_DISCONNECTED=OFF"], no_network(),
         None, [url, "was not downloaded"], []),
        ("another archive", ["-DFETCHCONTENT_FULLY_DISCONNECTED=OFF"],
         no_network(), other,
         [checksum, other_sum, "is not the LAMMPS release", again], []),
        ("downloads off, another archive", [], no_network(), other,
         [checksum, other_sum, "is not the LAMMPS release",
          "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF lets it download"], [again]),
    )
    for index, (name, options, environment, content, expected, absent) in \
            enumerate(cases):
        build = os.path.join(work, "sources%d" % index)
        shutil.rmtree(build, ignore_errors=True)
        deps = os.path.join(build, "_deps")
        archive = os.path.join(deps, "lammps-%s.tar.gz" % release)
        unpacked = os.path.join(deps, "lammps-%s" % release)
        if content is not None:
            os.makedirs(deps)
            with open(archive, "wb") as f:
                f.write(content)
        command = [args.cmake, "-S", REPOSITORY, "-B", build,
                   "-G", args.generator, "-C", args.preset_file] + common \
            + ["-DFETCHCONTENT_BASE_DIR=" + deps] + options
        status, out = run(command, env=environment)
        flat = " ".join(out.split())
        errors = out.count("CMake Error")
        if status == 0:
            fail("%s: the configure step passed" % name)
            continue
        if errors != 1:
            fail("%s: the configure step stopped with %d messages, expected "
                 "one:\n%s" % (name, errors, out[-5000:]))
        for text in ["-DTADAH_LAMMPS_DIR=/path/to/lammps"] + expected:
            if text not in flat:
                fail("%s: the message does not name '%s':\n%s"
                     % (name, text, out[-5000:]))
        for text in absent:
            if text in flat:
                fail("%s: the message says '%s', which this configure "
                     "does not do:\n%s" % (name, text, out[-5000:]))
        if "Fetching" in out:
            fail("%s: the configure step stopped after a dependency was "
                 "fetched" % name)
        for path in (archive, archive + ".part", unpacked):
            if os.path.exists(path):
                fail("%s: the configure step left %s" % (name, path))
        if index == 0:
            check_help_text(build)
        print("%s: stopped with its message" % name, flush=True)


def check_help_text(build):
    """The help text of TADAH_LAMMPS_DIR in the cache of `build`."""
    path = os.path.join(build, "CMakeCache.txt")
    if not os.path.isfile(path):
        fail("the configure step wrote no cache: %s" % path)
        return
    help_lines = []
    with open(path, errors="replace") as f:
        for line in f:
            if line.startswith("//"):
                help_lines.append(line[2:].strip())
            elif line.startswith("TADAH_LAMMPS_DIR:"):
                text = " ".join(help_lines)
                if "source tree" not in text or "install" in text:
                    fail("the help text of TADAH_LAMMPS_DIR names no source "
                         "tree, or an install prefix: %r" % text)
                return
            else:
                help_lines = []
    fail("the cache %s holds no TADAH_LAMMPS_DIR" % path)


def release_sources(commands, build, sources, work):
    """The compile commands of the sources of LAMMPS in `commands`: those of
    the target lammps that are not files of this repository (the pair style;
    a build tree may lie inside it, under `work`), as (file of the release,
    target) -> command. A file that is not under `sources`/src fails, but
    for a patched copy, <build>/ml-tadah-patched/src/<file>, which counts as
    src/<file> of the release (a file that the release has) and fails when
    that file is compiled too."""
    release = os.path.join(sources, "src")
    found = {}
    reported = 0
    for key, command in sorted(commands.items()):
        source, target = key
        if target != "lammps" or (inside(source, REPOSITORY)
                                  and not inside(source, work)):
            continue
        if inside(source, build) and PATCHED in source:
            original = os.path.join(release,
                                    source[source.find(PATCHED) + len(PATCHED):])
            if not os.path.isfile(original):
                reported += 1
                if reported <= 3:
                    fail("the LAMMPS library compiles %s, a patched copy of "
                         "%s, which is not a file of the release in %s"
                         % (source, original, sources))
                continue
        elif not inside(source, release):
            reported += 1
            if reported <= 3:
                fail("the LAMMPS library compiles %s, which is not a source "
                     "of the release in %s" % (source, sources))
            continue
        found[key] = command
    return lammps_sources(found, sources)


def check_release_sources(args):
    """The classification of the sources that the case release reads from
    the compile commands, on commands written here (no configure, no
    download): a patched copy counts as its release file."""
    work = new_directory(os.path.realpath(args.work))
    sources = os.path.join(work, "build", "_deps", "lammps-release")
    build = os.path.join(work, "build")
    patched = os.path.join(build, "lammps", "ml-tadah-patched", "src")
    for name in ("atom.cpp", "atom_vec.cpp", "version.h"):
        os.makedirs(os.path.join(sources, "src"), exist_ok=True)
        open(os.path.join(sources, "src", name), "w").close()
    os.makedirs(patched)
    open(os.path.join(patched, "atom_vec.cpp"), "w").close()
    open(os.path.join(patched, "other.cpp"), "w").close()
    release = lambda name: os.path.join(sources, "src", name)
    copy = lambda name: os.path.join(patched, name)
    outside = os.path.join(work, "elsewhere", "src", "atom.cpp")
    fake = os.path.join(work, "elsewhere", "ml-tadah-patched", "src", "atom.cpp")
    pair_style = os.path.join(REPOSITORY, "lammps", "pair_tadah.cpp")

    def sources_of(files):
        """The sources that the case reads from the compile commands of
        `files` ((file, target) pairs), and the failures it reports."""
        commands = {(f, t): "c++ -c " + f for f, t in files}
        mark = len(failures)
        with contextlib.redirect_stdout(io.StringIO()):
            found = release_sources(commands, build, sources, work)
        reported = failures[mark:]
        del failures[mark:]
        return found, reported

    cases = [
        ("a patched copy takes the place of its release file",
         [(release("atom.cpp"), "lammps"), (copy("atom_vec.cpp"), "lammps"),
          (pair_style, "lammps")],
         [release("atom.cpp"), release("atom_vec.cpp")], []),
        ("a file of the release and one outside it",
         [(release("atom.cpp"), "lammps"), (outside, "lammps")],
         [release("atom.cpp")], [outside]),
        ("a patched copy and its release file",
         [(release("atom_vec.cpp"), "lammps"), (copy("atom_vec.cpp"), "lammps")],
         None, [release("atom_vec.cpp")]),
        ("a patched copy of a file that the release does not have",
         [(copy("other.cpp"), "lammps")], [], [copy("other.cpp")]),
        ("a copy that is not in the build tree",
         [(fake, "lammps")], [], [fake]),
    ]
    for what, files, expected, named in cases:
        found, reported = sources_of(files)
        text = "\n".join(reported)
        if expected is not None and \
                sorted(key[0] for key in found) != sorted(expected):
            fail("%s: the sources are %s, not %s"
                 % (what, sorted(key[0] for key in found), sorted(expected)))
        if bool(reported) != bool(named) or any(n not in text for n in named):
            fail("%s: the failures are %r, expected one that names %s"
                 % (what, reported, named))
        else:
            print("%s: %s" % (what, "fails" if reported else "passes"),
                  flush=True)


def check_release(args):
    release = release_named()[0]
    m = re.fullmatch(r"stable_(\d{1,2})([A-Z][a-z]{2})(\d{4})(?:_update(\d+))?",
                     release)
    if not m:
        sys.exit("the release %s is not named as a stable release of LAMMPS "
                 "(stable_<day><month><year>[_update<n>])" % release)
    version = "%d %s %s" % (int(m.group(1)), m.group(2), m.group(3))
    update = "Update %s" % m.group(4) if m.group(4) else None

    work = os.path.realpath(args.work)
    build = os.path.join(work, "build")
    deps = os.path.join(build, "_deps")
    # The download of the release is kept from an earlier run; everything
    # else is configured from nothing.
    if os.path.isdir(build):
        for name in os.listdir(build):
            if name != "_deps":
                path = os.path.join(build, name)
                if os.path.isdir(path) and not os.path.islink(path):
                    shutil.rmtree(path)
                else:
                    os.remove(path)
    if os.path.isdir(deps):
        for name in os.listdir(deps):
            if not name.startswith("lammps-%s" % release):
                path = os.path.join(deps, name)
                if os.path.isdir(path) and not os.path.islink(path):
                    shutil.rmtree(path)
                else:
                    os.remove(path)
    status, out = run([args.cmake, "-S", REPOSITORY, "-B", build,
                       "-G", args.generator, "-C", args.preset_file,
                       "-DTADAH_ENABLE_SOLVERS=ON", "-DTADAH_ENABLE_OPENMP=OFF",
                       "-DTADAH_SOLVERS_MPI=OFF", "-DBUILD_TESTING=OFF",
                       "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                       "-DFETCHCONTENT_FULLY_DISCONNECTED=OFF",
                       "-DFETCHCONTENT_BASE_DIR=" + deps])
    if status != 0:
        sys.exit("the configure step that names no LAMMPS failed (exit %d):"
                 "\n%s" % (status, out[-5000:]))
    sources = os.path.join(deps, "lammps-%s" % release)
    compiled = release_sources(compile_commands(build), build, sources, work)
    if not compiled:
        fail("the configure step compiles no LAMMPS source")
    header = os.path.join(sources, "src", "version.h")
    defined = {}
    if os.path.isfile(header):
        with open(header) as f:
            for name, value in re.findall(r'#define\s+(LAMMPS_\w+)\s+"([^"]*)"',
                                          f.read()):
                defined[name] = value
    if defined.get("LAMMPS_VERSION") != version:
        fail("%s: LAMMPS_VERSION is %r, and the release %s is %r"
             % (header, defined.get("LAMMPS_VERSION"), release, version))
    if update and defined.get("LAMMPS_UPDATE") != update:
        fail("%s: LAMMPS_UPDATE is %r, and the release %s is %r"
             % (header, defined.get("LAMMPS_UPDATE"), release, update))
    print("the LAMMPS library is compiled from %d sources of the release %s "
          "(%s%s)" % (len(compiled), release, version,
                      ", " + update if update else ""), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("case", choices=("configure", "build", "refusals",
                                         "shared", "needs", "fragments",
                                         "fits", "sources", "release",
                                         "release_sources", "sources_dir"))
    parser.add_argument("--preset", required=True)
    parser.add_argument("--lammps", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--generator", required=True)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--mpi", action="store_true",
                        help="the machine has MPI: configure with "
                             "TADAH_SOLVERS_MPI=ON too (configure, fits)")
    parser.add_argument("--tree", action="append", default=[],
                        metavar="NAME=DIR",
                        help="the source tree of the library NAME of this "
                             "build (sources_dir)")
    args = parser.parse_args()
    if not os.path.isfile(os.path.join(args.lammps, "cmake", "CMakeLists.txt")):
        sys.exit("--lammps %s holds no LAMMPS sources" % args.lammps)
    os.makedirs(args.work, exist_ok=True)
    args.preset_file = write_preset(args)
    if args.case == "refusals":
        check_refusals(args)
    elif args.case == "shared":
        check_shared(args)
    elif args.case == "needs":
        check_needs(args)
    elif args.case == "fragments":
        check_fragments(args)
    elif args.case == "fits":
        check_fits(args)
    elif args.case == "sources":
        check_sources(args)
    elif args.case == "release":
        check_release(args)
    elif args.case == "release_sources":
        check_release_sources(args)
    elif args.case == "sources_dir":
        check_sources_dir(args)
    elif args.case == "configure":
        check_configure(args, "OFF")
    else:
        a = check_configure(args, "ON")
        if not failures:
            check_build(args, a)
    if failures:
        sys.exit("%d check(s) failed" % len(failures))
    print("passed", flush=True)


if __name__ == "__main__":
    main()
