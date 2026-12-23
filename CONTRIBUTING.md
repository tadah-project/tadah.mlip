# Contributing to Tadah!

## Questions and defects

Questions, defect reports and feature requests go to the
[issue tracker](https://github.com/tadah-project/tadah.mlip/issues). A report
with the output of `tadah --version`, the input files and the failing command
can be reproduced.

## Changes

A change is proposed as a pull request against `main`, and is merged on the
terms of the next section. A pull request is small and has one topic. It is
accepted when:

- a test fails without the change and passes with it;
- the whole test suite passes;
- `CHANGELOG.md` has a line for it, if a user would notice the change.

## Licence of contributions

Tadah! is distributed under LGPL-2.1-or-later; the licence section of
`README.md` names the holders of its copyright.

Code of another author is merged only under a contributor licence agreement,
signed once, before the first contribution is merged. The author keeps the
copyright in the contribution and grants the holders of the copyright in
Tadah!, and their successors, the right to use and distribute it under any
licence, a commercial one included.

The text of the agreement is not published. Until it is, no code of another
author is merged, and contributions are welcome as issues: defect reports,
feature requests and proposals of a change.

A source file added to the repository starts with a comment that holds
`SPDX-License-Identifier: LGPL-2.1-or-later` alone, after the `#!` line where
there is one, and has no copyright line of its own. The test
`tadah_licence_lines` holds every source file to it.

## Building and testing

```bash
cmake -S . -B build -DTADAH_DEVELOP=ON -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The [installation page](https://tadah.readthedocs.io/latest/installation.html)
gives the requirements and the options of a user's build. The options for
development:

- `BUILD_TESTING=ON` adds the tests. It needs Python 3, and Python 3.11 or
  later in a build with nested fitting, whose key-registry check reads TOML
  with `tomllib`.
- `TADAH_DEVELOP=ON` adds compiler warnings.
- `TADAH_ENABLE_ASAN=ON` adds the address sanitizer, and
  `TADAH_ENABLE_PROFILING=ON` compiles and links with `-pg`.
- `BUILD_SHARED_LIBS=ON` builds shared Tadah! libraries. With nested fitting
  it needs `TADAH_LAMMPS_LIB` naming a shared LAMMPS library built with the
  pair style; the configure step refuses the other combinations. The
  installed `tadah` finds the libraries by a run path relative to itself, so
  the installed directory can be moved; `CMAKE_INSTALL_RPATH` replaces that
  run path.
- `TADAH_BUILD_DOCS_ONLY=ON` configures for the `docs` target alone, without
  nested fitting, OpenMP or the libraries a build needs.

The comments at the head of `cmake/TadahTesting.cmake` and of the
files in `cmake/testing` say how tests are registered and discovered.

In a build with `-DTADAH_SOLVERS_MPI=ON` every test program is a one-rank MPI
job, and `ctest -L mpi` runs the multi-rank tests of nested fitting, on up to
4 ranks, through `MPIEXEC_EXECUTABLE`, the first `mpiexec` on `PATH` unless
`-DMPIEXEC_EXECUTABLE=...` names the launcher of the MPI library of the
build. `HWLOC_COMPONENTS=-gl` keeps Open MPI from waiting for an X display
while the tests are listed. The tests of `pair_style tadah` on several ranks
(`ctest -L lammps`) need an MPI `lmp` built with the pair style, named by
`-DTADAH_LMP_MPI=...`, and its launcher, `-DTADAH_LMP_MPIEXEC=...`; without
them they are skipped.

## Building the documentation

The pages are in `docs/source`, and `docs/requirements.txt` lists the Python
packages of the build, which needs Python 3.11 or later and Doxygen.

```bash
cmake --build build --target docs    # Doxygen XML of the API pages
sphinx-build -W --keep-going -b html docs/source build/html
```

The Sphinx build reads the Doxygen XML from `build/docs/xml`;
`TADAH_DOXYGEN_XML_DIR` names another directory, and `TADAH_CORE_SOURCE_DIR`
and `TADAH_SOLVERS_SOURCE_DIR` the `core` and `solvers` directories it reads.
