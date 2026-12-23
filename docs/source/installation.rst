.. _installation:

Installation
============

This page builds the program ``tadah`` with nested fitting (``STRATEGY NFP``),
and LAMMPS with ``pair_style tadah``, which the LAMMPS package ML-TADAH
adds. The two are separate builds from one clone of the Tadah! repository.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _requirements:

Requirements
------------

- Linux, with the GNU C library (glibc) or musl.
- A C++17 compiler whose standard library has floating-point
  ``std::to_chars``: GCC 11 or later, or Clang, with which the build is
  checked at version 18 with libstdc++ 14. The build of ``tadah`` also
  needs a C compiler and OpenMP, which Clang takes from ``libomp``.
- CMake 3.20 or later, ``make`` and ``git``.
- LAPACK and BLAS, and the development files of libcurl, with which
  ``tadah`` reads structures from online databases (AFLOW, Materials
  Project, COD, NOMAD).
- Network access for the clone and for the configure step of ``tadah``
  (:ref:`installation_no_network` describes a build machine without it).

On Debian and Ubuntu these are the packages ``g++``, ``make``, ``cmake``,
``git``, ``libblas-dev``, ``liblapack-dev`` and ``libcurl4-openssl-dev``.
The build of LAMMPS with ML-TADAH needs neither LAPACK nor libcurl, and
downloads nothing.

.. _building_tadah:

Tadah!
------

The commands below, run in the home directory, clone the repository into
``~/tadah.mlip``, then build ``tadah`` and install it:

.. code-block:: bash

    git clone --depth 1 https://github.com/tadah-project/tadah.mlip.git
    cd tadah.mlip
    cmake -S . -B build
    cmake --build build --parallel 4
    cmake --install build

- The clone above is of the default branch. A release is cloned by its tag:

  .. code-block:: bash

      # or the 2.0.0-beta.1 release
      git clone --depth 1 -b v2.0.0-beta.1 \
        https://github.com/tadah-project/tadah.mlip.git

- The configure step downloads the LAMMPS release that the build names
  (about 150 MB) and four libraries, and checks each archive against its
  checksum. The build compiles from them a LAMMPS library with
  ``pair_style tadah``, which a nested fit runs, and links it into
  ``tadah``. The build step downloads nothing.
- ``--parallel 4`` runs four compiler processes at once. A larger number
  is faster where the machine has the cores and the memory; without a
  number, ``make`` compiles every source at once.
- The install writes ``tadah`` into ``~/.local/bin``, and the C++ library
  into ``~/.local/lib`` and ``~/.local/include``
  (:ref:`compiling_and_linking`). When ``~/.local/bin`` is not on
  ``PATH``, the configure and the install each print a warning with the
  line that adds it.

The installed program prints its version:

.. code-block:: bash

    tadah --version

The :doc:`quickstart` trains a first potential with it. The subsections
below change the build: each adds one option to the configure line, in
the clone, or changes the install line.

.. _installation_prefix:

Another install directory
~~~~~~~~~~~~~~~~~~~~~~~~~

The install line names another directory, without a second configure:

.. code-block:: bash

    cmake --install build --prefix ~/apps/tadah

``tadah`` is then ``~/apps/tadah/bin/tadah``.

.. _installation_nfp:

Nested fitting
~~~~~~~~~~~~~~

The default build has nested fitting, ``STRATEGY NFP`` (:ref:`nested_fitting`).
For it the build compiles the LAMMPS library and the libraries dlib and
NLopt. The LAMMPS library has the package MOLECULE; a LAMMPS package option
on the configure line, such as ``-DPKG_MANYBODY=ON``, adds another package.

A build without nested fitting is quicker and downloads two small
libraries only:

.. code-block:: bash

    cmake -S . -B build -DTADAH_ENABLE_SOLVERS=OFF

Its ``tadah train`` refuses ``STRATEGY NFP``, at its line.

.. _installation_solvers_mpi:

MPI
~~~

With ``TADAH_SOLVERS_MPI`` the solvers :fit:algo:`TADAH:ANNEAL_PT` and
:fit:algo:`TADAH:ANNEAL_PA` of a nested fit spread their replicas over the
ranks of MPI (Message Passing Interface), so that one nested fit uses several
nodes. Training and the other commands run in one process, with OpenMP
threads (:ref:`gofasterstripe`). The LAMMPS library of this build is an
MPI one:

.. code-block:: bash

    cmake -S . -B build -DTADAH_SOLVERS_MPI=ON

The build needs an MPI library with ``MPI_THREAD_MULTIPLE``. ``tadah`` is
started with ``srun``, or with the ``mpirun`` of the MPI library that
CMake found: the one beside the ``mpicxx`` that ``build/CMakeCache.txt``
names as ``MPI_CXX_COMPILER``. The ``mpirun`` of another MPI starts
independent runs of one rank each, which write the same files. Without
``mpirun``, ``tadah`` runs as one rank.

.. _installation_lammps_dir:

LAMMPS sources of another release
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``TADAH_LAMMPS_DIR`` names LAMMPS sources, the directory that holds
``cmake`` and ``src``: another release, or LAMMPS already on the machine.
The build compiles its LAMMPS library from them, in place of the release
it downloads, with the patches of ML-TADAH applied to copies:

.. code-block:: bash

    cmake -S . -B build -DTADAH_LAMMPS_DIR=$HOME/lammps

.. _installation_lammps_lib:

A LAMMPS library built separately
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``TADAH_LAMMPS_LIB`` names a LAMMPS library built with ML-TADAH
(:ref:`installation_lammps`), such as a site installation with other
packages or compilers. The build links it in place of the one it compiles,
and ``TADAH_LAMMPS_DIR`` names the sources it was built from. The commands
below, run in the clone after those of :ref:`installation_lammps`, build
from ``~/lammps`` a library without MPI, for the default ``tadah``, and
then ``tadah`` with it:

.. code-block:: bash

    T=$HOME/tadah.mlip/lammps
    cmake -S ~/lammps/cmake -B ~/lammps/build-serial -DBUILD_MPI=OFF \
      -DPKG_ML-TADAH=ON \
      -DCMAKE_PROJECT_INCLUDE=$T/integration/TadahLAMMPSProjectInclude.cmake \
      -DTADAH_LAMMPS_SOURCE_DIR=$T
    cmake --build ~/lammps/build-serial --target lammps --parallel 4
    cmake -S . -B build -DTADAH_LAMMPS_DIR=$HOME/lammps \
      -DTADAH_LAMMPS_LIB=$HOME/lammps/build-serial/liblammps.a
    cmake --build build --parallel 4

The two builds must fit together, or the link of ``tadah`` fails. The
configure step stops on MPI, OpenMP or ML-TADAH that does not fit, by the
``CMakeCache.txt`` beside the library in the LAMMPS build directory:

- The library is the static one (``liblammps.a``, the default of a LAMMPS
  build), built with ML-TADAH from the same clone of Tadah!.
- MPI agrees. LAMMPS builds with MPI when it finds an MPI library:
  ``-DBUILD_MPI=OFF`` on the LAMMPS configure line gives the library of
  the default ``tadah``. An MPI library goes with ``-DTADAH_SOLVERS_MPI=ON``;
  without the ``CMakeCache.txt``, its file name holds ``mpi``
  (``liblammps_mpi.a`` of ``-DLAMMPS_MACHINE=mpi``).
- OpenMP agrees. LAMMPS builds with OpenMP when it finds it, and
  ``tadah`` has OpenMP (:ref:`gofasterstripe`).
- LAMMPS builds with JPEG and PNG support when it finds libjpeg, and
  libpng with zlib; its library then needs them at the link, and the
  build of ``tadah`` takes them from the ``CMakeCache.txt``.
- ``TADAH_LAMMPS_LIBS``, a CMake list such as ``"-lz;-lzstd"``, names the
  libraries that LAMMPS packages use, and those three for a library
  copied out of its build directory.

.. _installation_no_network:

A build machine without network
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

On a cluster whose compute nodes have no network, the configure step runs
on a login node and the build step on a compute node that sees the same
files. Otherwise a directory of the sources is filled on a machine with
network, by the first command below in the clone, and copied to the build
machine, where ``TADAH_SOURCES_DIR`` names it at the configure step:

.. code-block:: bash

    cmake -D TADAH_SOURCES_DIR=$HOME/tadah-sources -P cmake/fetch_sources.cmake
    cmake -S . -B build -DTADAH_SOURCES_DIR=$HOME/tadah-sources

The directory holds the source trees of the LAMMPS release and of the four
libraries, each with the checksum of its archive. The configure step takes
every source from it and downloads nothing; a tree of another release
stops it with a message that names the command.

.. _gofasterstripe:

OpenMP threads
~~~~~~~~~~~~~~

``tadah`` runs on OpenMP threads, one for each core that the process may
use, which on a shared machine can be every core; ``OMP_NUM_THREADS`` sets
their number. It does not set the workers that run the evaluations of a
nested fit: :fit:key:`WORKERS` does (:ref:`nfp_optimizer_block_threads`).
A compiler without OpenMP stops the configure step with a message, and
``-DTADAH_ENABLE_OPENMP=OFF`` builds ``tadah`` without threads.

.. _configuration_options:

Other options
~~~~~~~~~~~~~

Each of these options goes on the configure line:

- ``-DTADAH_MARCH_NATIVE=ON`` compiles Tadah!, and the LAMMPS library that
  the build compiles, for the processor of the build machine
  (``-march=native``); the programs may not run on another processor.
  Their results may differ from those of a build without the option in
  the last bits, and a nested fit can then end elsewhere.
- ``-DTADAH_ENABLE_FAST_MATH=ON`` compiles the same sources with fast
  floating-point math (``-ffast-math -fno-finite-math-only`` of GCC and
  Clang), in which NaN and infinity keep their meaning. Results may differ
  in the last bits from those of a build without the option, and a nested
  fit can then end elsewhere. A compiler without the two
  flags builds without them.
  :ref:`installation_lammps_fast_math` describes LAMMPS with ML-TADAH
  compiled with fast math.
- ``-DBLA_VENDOR=OpenBLAS``, an option of CMake, chooses the LAPACK and
  BLAS libraries where the machine has several; CMake otherwise takes the
  first it finds.
- ``-DCMAKE_BUILD_TYPE=Debug`` builds for a debugger; without it the
  build is a ``Release`` build.

.. _installation_distribution:

A build for distribution
~~~~~~~~~~~~~~~~~~~~~~~~

A ``tadah`` copied to other machines carries the licences of the libraries
it links. The configure step can avoid two of them. NLopt's Luksan
solvers are the part of NLopt under the GNU Lesser General Public License;
the rest of NLopt is under the MIT licence and similar permissive licences,
such as the BSD-style licence of its SLSQP solver. Intel's MKL, which CMake
can find as LAPACK and BLAS, is proprietary. The line below builds without
the Luksan solvers and with the reference LAPACK and BLAS:

.. code-block:: bash

    cmake -S . -B build -DNLOPT_LUKSAN=OFF -DBLA_VENDOR=Generic

- ``-DBLA_VENDOR=OpenBLAS`` takes OpenBLAS in their place. On Debian and
  Ubuntu, ``libblas.so`` and ``liblapack.so`` are links that another
  package, such as OpenBLAS or MKL, can point at its own library.
- The configure step says that the build is without the Luksan solvers.
  A nested fit of that build refuses the solvers that run them,
  :fit:algo:`NLOPT:LD_LBFGS`, :fit:algo:`NLOPT:LD_VAR1`,
  :fit:algo:`NLOPT:LD_VAR2` and the four forms of
  :fit:algo:`NLOPT:LD_TNEWTON`, with a message that names the replacements.

.. _installation_lammps:

LAMMPS with ML-TADAH
--------------------

ML-TADAH, the package of ``pair_style tadah``, is not part of the LAMMPS
distribution: it is the directory ``lammps`` of the Tadah! clone. LAMMPS
is built with it as the LAMMPS documentation describes
(https://docs.lammps.org/Build_cmake.html), with three more options on
the configure line. The commands below, run in the home directory, clone
the LAMMPS release that the Tadah! build compiles, build LAMMPS with
ML-TADAH, and check that ``lmp`` lists the pair style:

.. code-block:: bash

    git clone --depth 1 -b stable_22Jul2025_update3 \
      https://github.com/lammps/lammps.git
    cd lammps
    T=$HOME/tadah.mlip/lammps
    cmake -S cmake -B build -DPKG_ML-TADAH=ON \
      -DCMAKE_PROJECT_INCLUDE=$T/integration/TadahLAMMPSProjectInclude.cmake \
      -DTADAH_LAMMPS_SOURCE_DIR=$T
    cmake --build build --parallel 4
    build/lmp -h | grep tadah

- The program is ``build/lmp``, and the LAMMPS library ``build/liblammps.a``.
  ``-DTADAH_LAMMPS_QUIET=OFF`` shows what the configure step does for
  ML-TADAH.
- ML-TADAH builds with LAMMPS ``stable_22Jul2025_update3`` and the later
  releases its patches (``lammps/integration/patches``) apply to, and reads
  every potential that the ``tadah`` of the same Tadah! sources writes.
- A ``DIMER`` potential (*Tadah!N2*, :ref:`mlips`) needs an atom style with
  bonds, such as ``bond``, from the LAMMPS package MOLECULE:
  ``-DPKG_MOLECULE=ON`` on the configure line.

.. _installation_lammps_mpi:

On several MPI ranks
~~~~~~~~~~~~~~~~~~~~

LAMMPS builds with MPI when it finds an MPI library, and ``-DBUILD_MPI=ON``
requires it. Such an ``lmp`` is started with ``srun`` or with the
``mpirun`` of that MPI.

.. _installation_lammps_fast_math:

pair_style tadah in a LAMMPS compiled with fast math
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A LAMMPS compiled with fast floating-point math (``-ffast-math`` or
``-Ofast`` of GCC or Clang in ``CMAKE_CXX_FLAGS``) gives the energies,
forces and virials of a build without it up to round-off. Fast math lets
the compiler reorder sums and fuse a multiplication with an addition, so
the last bits differ; a result that depends on them is a defect.

This is checked for one potential of each kind that the pair style
reads: linear and non-linear models, many-body descriptors with and
without the faster kernel of :ref:`EAMFAST`, a pair potential, two
species, and the published *Tadah!Kr2* and *Tadah!N2* (:ref:`mlips`).
LAMMPS is built twice with GCC on x86-64, with ``-O3`` and with
``-O3 -ffast-math``, and each potential runs on one configuration of 250
to 1024 atoms in both builds. They agree to a relative difference of 1e-9
in the energy, in the forces (to the largest force component) and in the
virial (to its largest diagonal component).

Intel's compilers, which compile with a fast floating-point model by
default, are not tested.

.. _compiling_and_linking:

C++ library
-----------

The install writes the static libraries ``libtadah.core``,
``libtadah.models`` and ``libtadah.mlip`` into ``~/.local/lib``, their
headers into ``~/.local/include/tadah``, and the headers of toml11, which
those of ``libtadah.core`` include, into ``~/.local/include``. A program
is compiled with C++17 and linked with the three libraries, LAPACK, BLAS
and OpenMP. The commands below, run in the clone, compile the first C++
example of the repository:

.. code-block:: bash

    cd examples/API/ex_1
    g++ -std=c++17 -O2 -fopenmp ex1.cpp -o ex1 \
      -I$HOME/.local/include -L$HOME/.local/lib \
      -ltadah.mlip -ltadah.models -ltadah.core -llapack -lblas

``./ex1`` then trains a potential on ``tdata.db`` and predicts with it
(:ref:`api_examples`). The libraries of nested fitting are not installed:
``tadah`` holds their code.

.. _troubleshooting:

Troubleshooting
---------------

The configure step stops on a download
   The machine has no network: :ref:`installation_no_network`.

Undefined references at the link of ``tadah`` with ``TADAH_LAMMPS_LIB``
   The two builds do not fit together (:ref:`installation_lammps_lib`).
   ``MPI_Allreduce`` and other MPI names: an MPI LAMMPS library with a
   ``tadah`` without MPI. ``GOMP_parallel`` or ``omp_get_num_threads``:
   a LAMMPS library with OpenMP and a ``tadah`` built without it.
   ``gzflush``, ``compressBound`` or ``ZSTD_createCCtx``: zlib or libzstd
   missing from ``TADAH_LAMMPS_LIBS``. ``jpeg_std_error`` or
   ``png_write_info``: a library outside its LAMMPS build directory, with
   ``"-ljpeg;-lpng;-lz"`` missing from ``TADAH_LAMMPS_LIBS``.

An MPI ``lmp`` or ``tadah`` does not start, even with ``-h``
   Open MPI waits for an X display through the GL component of hwloc.
   ``export HWLOC_COMPONENTS=-gl`` leaves that component out.

Other problems
   The issue tracker (:ref:`contact`) takes reports, with the output of
   ``tadah --version`` and of the failing command.
