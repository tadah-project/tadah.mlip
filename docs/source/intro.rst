.. _introduction:

Introduction
============

Tadah! is a modular C++17 framework for developing and deploying machine
learning interatomic potentials (MLIPs). It ships:

- a command-line driver, ``tadah``, for training (nested fitting
  included), prediction and dataset manipulation; and
- a LAMMPS pair style, ``pair_style tadah``, that runs trained
  potentials in MD without a Python or Tadah! runtime dependency.

Both pieces are held by one repository: the program ``tadah`` and the pair
style (the directory ``lammps``) share the ``pot.tadah`` potential file format.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

From data to a simulation
-------------------------

A potential is made and used in five steps:

1. a dataset of structures with their energies, forces and stresses, for
   example from DFT (:ref:`dataset`);
2. a training configuration: the datasets, the descriptors and the model
   (:ref:`config_file`);
3. the fit, ``tadah train`` (:ref:`training_page`);
4. a check with ``tadah predict -A`` on data left out of the fit
   (:ref:`prediction`);
5. molecular dynamics in LAMMPS with ``pair_style tadah``
   (:ref:`lammps_usage`).

When the potential must reproduce properties, such as elastic constants,
nested fitting (``STRATEGY NFP`` of ``tadah train``) chooses the settings of step 2 from the
properties of the potentials it trains (:ref:`nested_fitting`).
:ref:`quickstart` runs steps 3 to 5 on example data.

Key features
------------

- **Pluggable descriptors and regressors** — descriptor families
  (2-body, many-body, embedded-atom-method style) combine with linear or
  kernel regressors.
- **Nested fitting** — an outer solver drives the training loop
  and scores trial potentials against physics-informed constraints
  (elastic constants, equilibrium volume, surface energies, …;
  :ref:`nested_fitting`).
  The default build has nested fitting, and ``-DTADAH_ENABLE_SOLVERS=OFF``
  leaves it out (:ref:`installation_nfp`).
- **LAMMPS interface** — every descriptor and model exposed through
  ``pair_style tadah``.
- **OpenMP build** — desktop parallelism via ``OMP_NUM_THREADS``.
  The default build has OpenMP, and ``-DTADAH_ENABLE_OPENMP=OFF`` leaves
  it out (:ref:`gofasterstripe`).
  An MPI (Message Passing Interface) build (``TADAH_SOLVERS_MPI``) spreads the
  parallel annealing solvers of a nested fit over several nodes
  (:ref:`installation_solvers_mpi`); training itself runs in one process.
- **C++ API** — ``libtadah.mlip`` / ``libtadah.core`` link into other
  programs for embedded use (:ref:`compiling_and_linking`).

Commands
--------

:doc:`cli/cli` lists every command of the program ``tadah``, with its
subcommands and options.

.. _obtaining_tadah:

Obtaining Tadah!
----------------

The source is one repository:

    https://github.com/tadah-project/tadah.mlip

The releases with major version 1 are in
`a separate repository <https://git.ecdf.ed.ac.uk/tadah/legacy>`_.

:ref:`installation` gives the build instructions. Selected published
potentials produced with Tadah! by |gja_link| are listed in
:ref:`mlips`.

.. |gja_link| raw:: html

   <a href="https://www.ph.ed.ac.uk/people/graeme-ackland" target="_blank" style="text-decoration:none;">
       <span style="vertical-align:middle;">Prof. Ackland's group</span>
   </a>
