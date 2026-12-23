#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The install of a shared build finds its own libraries.

    check_shared_install.py paths|plain|solvers
        --preset FILE --work DIR --cmake EXE --generator NAME
        [--lammps DIR] [--jobs N]

Every configure here starts from the initial cache FILE (the compilers,
hints and dependency sources of the build that runs the check; nothing is
downloaded) less the entries of NOT_TAKEN, and every install goes to a
directory under DIR.

paths (needs --lammps; configures, builds nothing): a shared Tadah! build
with nested fitting and a shared LAMMPS library (an empty file) is
configured in DIR/paths, and the run path that its install scripts give
tadah, the libraries of core, models, mlip, md and nested fitting, and NLopt
is read. It fails unless each run path
  - starts with $ORIGIN/../lib and $ORIGIN and names no directory under the
    install prefix, after the first configure, after a second one (NLopt's
    build file leaves a run path in the cache), and in a build directory
    configured as a static build first;
  - is the same in a build directory whose cache holds
    CMAKE_INSTALL_LIBDIR=lib64 from its first configure (GNUInstallDirs, which
    the dependencies include, puts it there on some systems, and NLopt takes
    its own NLOPT_INSTALL_LIBDIR from it), after either configure;
  - starts with $ORIGIN/../own, and holds no $ORIGIN/../lib, with
    -DCMAKE_INSTALL_RPATH=$ORIGIN/../own, after the first configure and
    after a second one;
  - names no directory twice and, for tadah and the library of nested fitting,
    names the directory of the LAMMPS library, in each of these and with the
    build and the LAMMPS library inside the source tree (DIR/clone, whose
    entries are links to those of the repository), where the directory of a
    second shared library, of TADAH_LAMMPS_LIBS, is named too, and where a
    CMAKE_INSTALL_RPATH that names the directory of LAMMPS itself comes first;
and unless every library of Tadah! and NLopt goes to lib in each of these,
and, with CMAKE_INSTALL_LIBDIR=lib64 in the cache, in a static build and in a
LAMMPS build with the pair style (static, and shared with the run path above;
it installs the libraries of core and models, and a shared one that of md,
which liblammps loads too).

plain: a shared build without nested fitting is compiled in DIR/plain/build,
installed into the prefix of its configure and into another directory (cmake
--install --prefix), with CMAKE_INSTALL_LIBDIR=lib64 in its cache, which
changes nothing. The build directory is then moved. It fails
unless `tadah --version` of each install prints the version, and again once
the installed directory is moved, and unless the libraries it loads (ldd)
that the install wrote are all taken from that directory. LD_LIBRARY_PATH is
unset; where the environment of the check sets it, the directories in it that
hold no library of Tadah! or NLopt stay (an environment module names there the
directory of its LAPACK, which CMake puts in no run path when the module gives
it to the compiler too).

solvers (needs --lammps): the same with nested fitting, in DIR/solvers. A
shared LAMMPS library with the pair style is compiled first, in
DIR/solvers/lammps, where it stays. Then that LAMMPS build is installed into
DIR/solvers/lammps_installed and its build directory moved: it fails unless the
installed lmp takes every library of Tadah! that it loads from that install and
computes the energy of a crystal with `pair_style tadah`, with the directories
of the installed libraries in LD_LIBRARY_PATH (LAMMPS gives its installed
files no run path by default).
"""

import argparse
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "lammps_library"))
import check_lammps_library as common  # noqa: E402

fail = common.fail
run = common.run
NOT_TAKEN = common.NOT_TAKEN + (
    "|CMAKE_INSTALL_RPATH|CMAKE_INSTALL_RPATH_USE_LINK_PATH"
    "|CMAKE_INSTALL_LIBDIR|NLOPT_INSTALL_.*")
PLAIN = ("tadah.core", "tadah.models", "tadah.mlip")
SOLVERS = PLAIN + ("tadah.md", "tadah.solvers", "nlopt")


# ---------------------------------------------------------------- paths

def run_paths(build):
    """{installed file: its run path, a list}, with the file relative to
    the prefix, from the install scripts (cmake_install.cmake) of `build`."""
    found = {}
    for folder, _, files in os.walk(build):
        if "cmake_install.cmake" not in files:
            continue
        with open(os.path.join(folder, "cmake_install.cmake")) as f:
            text = f.read()
        # A library with a version is a list of names in ${file}.
        for m in re.finditer(
                r'file\(RPATH_CHECK\s+FILE "([^"]*)"\s+RPATH "([^"]*)"\)',
                text):
            names = [m.group(1)]
            if names == ["${file}"]:
                start = text.rfind("foreach(file", 0, m.start())
                names = re.findall(r'"([^"]*)"', text[start:m.start()])
            for name in names:
                name = name.split("${CMAKE_INSTALL_PREFIX}/")[-1]
                found[name] = m.group(2).replace("\\$", "$").split(":")
    return found


def destinations(build):
    """{library: its directory under the prefix} of the libraries that the
    install scripts of `build` install, each by its name without lib and
    suffix."""
    found = {}
    for folder, _, files in os.walk(build):
        if "cmake_install.cmake" not in files:
            continue
        with open(os.path.join(folder, "cmake_install.cmake")) as f:
            text = f.read()
        for m in re.finditer(
                r'file\(INSTALL DESTINATION "([^"]*)" '
                r'TYPE (?:STATIC|SHARED)_LIBRARY([^)]*)\)', text):
            folder_of = m.group(1).split("${CMAKE_INSTALL_PREFIX}/")[-1]
            for name in re.findall(r'/lib([^/"]+?)\.(?:a|so)[0-9.]*"',
                                   m.group(2)):
                found[name] = folder_of
    return found


def expect_destinations(case, build, libraries):
    """The install of `build` writes each of `libraries`, and no other
    library of Tadah! or NLopt, to lib."""
    expected = {name: "lib" for name in libraries}
    found = {name: folder for name, folder in destinations(build).items()
             if name.startswith("tadah") or name == "nlopt"}
    if found != expected:
        fail("%s: the install writes the libraries to %s, expected %s"
             % (case, found, expected))
    print("%s: read where %d libraries go" % (case, len(found)), flush=True)


def expect_run_paths(case, build, first, prefix, program=True,
                     libraries=SOLVERS, linked=()):
    """The run path of tadah (with `program`) and of each of `libraries`,
    which the install writes into lib, starts with `first`, and it holds no
    other relative directory, none under `prefix` and none twice; that of
    tadah and of the library of nested fitting holds each directory of
    `linked`."""
    found = run_paths(build)
    files = ["bin/tadah"] if program else []
    files += ["lib/lib%s.so" % n for n in libraries]
    for name in files:
        # A library with a version is libnlopt.so.1.2.3 in the script.
        given = [p for f, p in found.items()
                 if f == name or f.startswith(name + ".")]
        if not given:
            fail("%s: the install writes no %s with a run path; it writes %s"
                 % (case, name, sorted(found)))
        for path in given:
            rest = path[len(first):]
            if path[:len(first)] != first or \
                    any("$ORIGIN" in p or p == prefix
                        or p.startswith(prefix + "/") for p in rest):
                fail("%s: the run path of %s is %s, expected %s first and "
                     "then directories outside the install alone"
                     % (case, name, path, first))
            if len(set(path)) != len(path):
                fail("%s: the run path of %s names a directory twice: %s"
                     % (case, name, path))
            missing = [d for d in linked if d not in path]
            if missing and name in ("bin/tadah", "lib/libtadah.solvers.so"):
                fail("%s: the run path of %s is %s, without %s, the "
                     "directory of a shared library that it links"
                     % (case, name, path, " and ".join(missing)))
    print("%s: read the run paths of %d installed files"
          % (case, len(found)), flush=True)


def check_paths(args):
    work = os.path.realpath(args.work)
    prefix = os.path.join(work, "prefix")
    folder = common.new_directory(os.path.join(work, "shared_lammps"))
    shared_lammps = os.path.join(folder, "liblammps.so")
    open(shared_lammps, "w").close()
    base = ["-DTADAH_ENABLE_SOLVERS=ON", "-DCMAKE_INSTALL_PREFIX=" + prefix,
            "-DTADAH_LAMMPS_DIR=" + os.path.realpath(args.lammps)]
    shared = base + ["-DBUILD_SHARED_LIBS=ON",
                     "-DTADAH_LAMMPS_LIB=" + shared_lammps]
    default = ["$ORIGIN/../lib", "$ORIGIN"]

    build = common.new_directory(os.path.join(work, "paths"))
    common.configure(args, common.REPOSITORY, build, shared)
    expect_run_paths("first configure", build, default, prefix,
                     linked=[folder])
    common.configure_again(args, build)
    expect_run_paths("second configure", build, default, prefix,
                     linked=[folder])
    expect_destinations("second configure", build, SOLVERS)

    lib64 = ["-DCMAKE_INSTALL_LIBDIR=lib64"]
    build = common.new_directory(os.path.join(work, "cached_lib64"))
    common.configure(args, common.REPOSITORY, build, shared + lib64)
    entries = common.cache(build)
    for name in ("CMAKE_INSTALL_LIBDIR", "NLOPT_INSTALL_LIBDIR"):
        if entries.get(name) != "lib64":
            fail("cached lib64: the cache holds %s=%r, so the case checks "
                 "nothing" % (name, entries.get(name)))
    expect_run_paths("cached lib64", build, default, prefix,
                     linked=[folder])
    expect_destinations("cached lib64", build, SOLVERS)
    common.configure_again(args, build)
    expect_run_paths("cached lib64, second configure", build, default, prefix,
                     linked=[folder])
    expect_destinations("cached lib64, second configure", build, SOLVERS)

    build = common.new_directory(os.path.join(work, "static_lib64"))
    common.configure(args, common.REPOSITORY, build,
                     base + ["-DBUILD_SHARED_LIBS=OFF"] + lib64)
    expect_destinations("static, cached lib64", build, PLAIN)

    in_lammps = ("tadah.core", "tadah.models")
    for kind, switch in (("static", "OFF"), ("shared", "ON")):
        case = "a %s LAMMPS build, cached lib64" % kind
        if kind == "shared":
            in_lammps += ("tadah.md",)
        build = common.new_directory(os.path.join(work, "lammps_" + kind))
        common.configure(
            args, os.path.join(args.lammps, "cmake"), build,
            ["-DBUILD_SHARED_LIBS=" + switch, "-DBUILD_MPI=OFF",
             "-DCMAKE_INSTALL_PREFIX=" + prefix]
            + common.ML_TADAH_OPTIONS + lib64)
        expect_destinations(case, build, in_lammps)
        if kind == "shared":
            expect_run_paths(case, build, default, prefix, program=False,
                             libraries=in_lammps)

    build = common.new_directory(os.path.join(work, "static_first"))
    common.configure(args, common.REPOSITORY, build,
                     base + ["-DBUILD_SHARED_LIBS=OFF"])
    common.configure(args, common.REPOSITORY, build, shared)
    expect_run_paths("static first", build, default, prefix,
                     linked=[folder])

    build = common.new_directory(os.path.join(work, "own"))
    own = "$ORIGIN/../own"
    common.configure(args, common.REPOSITORY, build,
                     shared + ["-DCMAKE_INSTALL_RPATH=" + own])
    expect_run_paths("own run path", build, [own], prefix,
                     linked=[folder])
    common.configure_again(args, build)
    expect_run_paths("own run path, second configure", build, [own],
                     prefix, linked=[folder])

    # The build and the LAMMPS library inside the source tree.
    clone = common.new_directory(os.path.join(work, "clone"))
    for name in os.listdir(common.REPOSITORY):
        if name != ".git" and not name.startswith("build"):
            os.symlink(os.path.join(common.REPOSITORY, name),
                       os.path.join(clone, name))
    linked = []
    for name in ("lammps", "extra"):
        linked.append(common.new_directory(os.path.join(clone, "build", name)))
        open(os.path.join(linked[-1], "lib%s.so" % name), "w").close()
    inside = base + [
        "-DBUILD_SHARED_LIBS=ON",
        "-DTADAH_LAMMPS_LIB=" + os.path.join(linked[0], "liblammps.so"),
        "-DTADAH_LAMMPS_LIBS=-lz;" + os.path.join(linked[1], "libextra.so")]
    build = os.path.join(clone, "build", "default")
    common.configure(args, clone, build, inside)
    expect_run_paths("inside the source tree", build, default, prefix,
                     linked=linked)
    build = os.path.join(clone, "build", "own")
    common.configure(args, clone, build, inside + [
        "-DCMAKE_INSTALL_RPATH=%s;%s" % (own, linked[0])])
    expect_run_paths("inside the source tree, own run path", build,
                     [own, linked[0]], prefix, linked=linked)


# ---------------------------------------------------------------- installs

def must(command, what):
    status, out = run(command)
    if status != 0:
        sys.exit("%s failed (exit %d): %s\n%s"
                 % (what, status, " ".join(command), out[-8000:]))
    return out


def compile_shared_lammps(args, work):
    """A shared LAMMPS library with the pair style, and lmp with it,
    compiled in `work`/lammps; the path of the library."""
    build = os.path.join(work, "lammps")
    must([args.cmake, "-S", os.path.join(args.lammps, "cmake"), "-B", build,
          "-G", args.generator, "-C", args.preset_file,
          "-DBUILD_SHARED_LIBS=ON", "-DBUILD_MPI=OFF", "-DBUILD_OMP=OFF",
          "-DCMAKE_BUILD_TYPE=Debug", "-DBUILD_TESTING=OFF",
          "-DCMAKE_INSTALL_PREFIX=" + os.path.join(work, "lammps_prefix")]
         + common.ML_TADAH_OPTIONS, "the configure of LAMMPS")
    must([args.cmake, "--build", build, "--target", "lmp", "--parallel",
          str(args.jobs)], "the build of LAMMPS")
    return os.path.join(build, "liblammps.so")


def loader_environment():
    """The environment, with those directories of LD_LIBRARY_PATH alone that
    hold no library of Tadah! or NLopt; without the variable when none is
    left."""
    env = dict(os.environ)
    kept = [d for d in env.pop("LD_LIBRARY_PATH", "").split(":")
            if os.path.isdir(d)
            and not any(f.startswith(("libtadah", "libnlopt"))
                        for f in os.listdir(d))]
    if kept:
        env["LD_LIBRARY_PATH"] = ":".join(kept)
    return env


def expect_version(case, prefix, libraries):
    """`tadah --version` of the install `prefix` runs, with the installed
    libraries of that prefix, in loader_environment()."""
    env = loader_environment()
    program = os.path.join(prefix, "bin", "tadah")
    for name in libraries:
        if not os.path.exists(os.path.join(prefix, "lib",
                                           "lib%s.so" % name)):
            fail("%s: the install wrote no lib/lib%s.so" % (case, name))
    status, out = run([program, "--version"], env=env)
    if status != 0 or not re.search(r"\d+\.\d+\.\d+", out):
        fail("%s: tadah --version printed no version (exit %d): %s"
             % (case, status, out))
        return
    _, loaded = run(["ldd", program], env=env)
    for name in libraries:
        m = re.search(r"^\s*lib%s\.so\S* => (\S+)" % re.escape(name),
                      loaded, re.M)
        folder = os.path.realpath(os.path.join(prefix, "lib"))
        if not m or os.path.dirname(os.path.realpath(m.group(1))) != folder:
            fail("%s: lib%s.so is not taken from %s:\n%s"
                 % (case, name, folder, loaded))
    print("%s: %s" % (case, out.strip().splitlines()[0]), flush=True)


LAMMPS_INPUT = """\
units metal
atom_style atomic
lattice bcc 3.3
region box block 0 3 0 3 0 3
create_box 1 box
create_atoms 1 box
mass 1 180.95
pair_style tadah
pair_coeff * * %s Ta
run 0
variable energy equal pe
print "energy of the crystal: ${energy}"
"""


def check_lammps_install(args, work):
    """The LAMMPS build `work`/lammps, installed and its directory moved: lmp
    runs a potential with the libraries of Tadah! of its own install."""
    case = "the install of LAMMPS"
    build = os.path.join(work, "lammps")
    prefix = os.path.join(work, "lammps_installed")
    must([args.cmake, "--install", build, "--prefix", prefix], case)
    os.rename(build, build + "_moved")
    env = loader_environment()
    folders = [os.path.join(prefix, d) for d in ("lib", "lib64")]
    env["LD_LIBRARY_PATH"] = ":".join(
        folders + [d for d in [env.get("LD_LIBRARY_PATH")] if d])
    program = os.path.join(prefix, "bin", "lmp")
    _, loaded = run(["ldd", program], env=env)
    found = re.findall(r"^\s*lib(tadah\.\w+)\.so\S* => (.*)$", loaded, re.M)
    if not found:
        fail("%s: lmp loads no library of Tadah!:\n%s" % (case, loaded))
    for name, path in found:
        if not path.startswith(prefix + os.sep):
            fail("%s: lib%s.so is not taken from %s: %s"
                 % (case, name, prefix, path))
    script = os.path.join(work, "crystal.in")
    with open(script, "w") as f:
        f.write(LAMMPS_INPUT % os.path.join(
            common.REPOSITORY, "lammps", "tests", "tests_data", "pots",
            "ta_quickstart_blip_env.tadah"))
    status, out = run([program, "-in", script, "-log", "none"], env=env,
                      cwd=work)
    m = re.search(r"^energy of the crystal: (-?[0-9.]+(?:e[-+]?\d+)?)\s*$",
                  out, re.M)
    if status != 0 or not m or float(m.group(1)) == 0:
        fail("%s: lmp computed no energy with pair_style tadah (exit %d): %s"
             % (case, status, out[-3000:]))
    else:
        print("%s: %s" % (case, m.group(0)), flush=True)


def check_install(args, solvers):
    work = common.new_directory(
        os.path.join(os.path.realpath(args.work), args.case))
    build = os.path.join(work, "build")
    prefix = os.path.join(work, "prefix")
    other = os.path.join(work, "other")
    options = ["-DBUILD_SHARED_LIBS=ON", "-DCMAKE_BUILD_TYPE=Debug",
               "-DTADAH_ENABLE_OPENMP=OFF", "-DCMAKE_INSTALL_LIBDIR=lib64",
               "-DCMAKE_INSTALL_PREFIX=" + prefix]
    if solvers:
        options += ["-DTADAH_ENABLE_SOLVERS=ON",
                    "-DTADAH_LAMMPS_DIR=" + os.path.realpath(args.lammps),
                    "-DTADAH_LAMMPS_LIB=" + compile_shared_lammps(args, work)]
    else:
        options.append("-DTADAH_ENABLE_SOLVERS=OFF")
    common.configure(args, common.REPOSITORY, build, options)
    must([args.cmake, "--build", build, "--parallel", str(args.jobs)],
         "the build")
    must([args.cmake, "--install", build], "the install")
    must([args.cmake, "--install", build, "--prefix", other],
         "the install into another directory")
    os.rename(build, build + "_moved")

    libraries = SOLVERS if solvers else PLAIN
    for case, folder in (("the prefix of the configure", prefix),
                         ("--prefix", other)):
        expect_version(case, folder, libraries)
        os.rename(folder, folder + "_moved")
        expect_version(case + ", moved", folder + "_moved", libraries)
    if solvers:
        check_lammps_install(args, work)
    if not common.failures:
        shutil.rmtree(work, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("case", choices=("paths", "plain", "solvers"))
    parser.add_argument("--preset", required=True)
    parser.add_argument("--lammps")
    parser.add_argument("--work", required=True)
    parser.add_argument("--cmake", required=True)
    parser.add_argument("--generator", required=True)
    parser.add_argument("--jobs", type=int, default=1)
    args = parser.parse_args()
    if args.case != "plain" and not args.lammps:
        sys.exit("the case %s needs --lammps" % args.case)
    os.makedirs(args.work, exist_ok=True)
    args.preset_file = common.write_preset(args, not_taken=NOT_TAKEN)
    if args.case == "paths":
        check_paths(args)
    else:
        check_install(args, args.case == "solvers")
    if common.failures:
        sys.exit("%d check(s) failed" % len(common.failures))
    print("passed", flush=True)


if __name__ == "__main__":
    main()
