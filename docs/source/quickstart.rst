.. _quickstart:

Quick Start
===========

This page trains a potential on example data with the program ``tadah``,
checks it with ``tadah predict`` and runs it in LAMMPS through
``pair_style tadah``, which the LAMMPS package ML-TADAH adds.
:ref:`installation` gives the installation of both, and
:ref:`cli_examples` more examples of the command line.

For Tadah! as a C++ library, the recommended order is this Quick-Start guide first, for the basics, then the :ref:`api_examples` and the full API reference.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Overview
--------

Training a model requires a training configuration (:ref:`config_file`) and a dataset (:ref:`dataset`).

For prediction, a potential (trained model) and a dataset are required. The potential file is an output of the training process. It is an ASCII text file containing key-value pairs that fully determine the potential.

Built-in help
-------------

``tadah`` and each of its commands print their help
(:ref:`Command Line Interface <cli_help>`).

.. _training:

Training
--------

The following command trains a model, on one thread for each core that it
may use or on as many as ``OMP_NUM_THREADS`` sets (:ref:`gofasterstripe`):

.. code-block:: bash

    tadah train -c config.train -v 2

- ``-v 2``: Enables verbosity INFO level, resulting in detailed output being printed to the screen during the training process.

The example ``config.train`` below fits energies and stresses (its ``STRESS true`` line). A ``FORCE true`` line beside it also fits forces. Each changes the fitted potential (the effect of the stresses is shown below).

``config.train`` is a training configuration (:ref:`config_file`). It sets the training datasets, descriptors, cutoffs, model and all other parameters. The output of this command is a trained model as a ``pot_single.tadah`` file.

:download:`Here <quickstart/config.train>` is the ``config.train`` file of this example:

.. literalinclude:: quickstart/config.train
   :language: ini

An example dataset can be downloaded from :download:`here <quickstart/db.train>`. The data are bcc Ta configurations from LAMMPS molecular dynamics with the Ta1_Ravelo_2013 EAM potential: energies in eV, forces in eV/Å and the virial (configurational) Cauchy stress in eV/Å³, positive under tension. All 500 structures are 54-atom cells at one volume (lattice constant 3.322 Å). The prediction dataset below holds 100 other structures of the same set. Both datasets are distributed under the licence of Tadah! (see :ref:`licence`).

The lines before ``FITMODE`` set the descriptors and the model. The ``FITMODE`` block holds the fit: the dataset in its ``DATA`` block, and what the fit minimises in the ``OBJECTIVE`` block of its stage, ``STAGE1``. The keys of the file:

- :ref:`DBFILE` specifies the dataset to be used for training. The path can be either absolute or relative, and the relative path is resolved with respect to the working directory.
- :ref:`STRESS <stress>` ``true``, in the ``OBJECTIVE`` block, fits the stresses as well as the energies (as described below). The fit divides their residuals by the default :term:`error scales <error scale>`, 1 meV/atom for the energy per atom and 0.5 GPa for the stress (:ref:`ESIGMA`, :ref:`SSIGMA`; :ref:`fit_objective` describes the sum a fit minimises).
- The two-body (pair) block: :ref:`INIT2B` turns it on; :ref:`TYPE2B`, :ref:`RCUT2B` and :ref:`RCTYPE2B` set the descriptor (``D2_Blip5``: 20 quintic B-spline, or blip, radial functions), its cutoff distance and its cutoff function; :ref:`SGRID2B` and :ref:`CGRID2B` set the inverse widths and the centres of the blips (:ref:`descriptors`). Each blip is 1 Å wide, and the last one ends at the cutoff distance, so the cutoff function ``Cut_Dummy``, a step at that distance, cuts no blip.
- The many-body block: the ``DESCRIPTOR`` block of ``DM_Embed`` (:ref:`dm_embed`) gives each atom an energy :math:`F(\rho)` of a pair density :math:`\rho` summed over its neighbours. Its ``DENSITY`` block builds the density from a broad Gaussian under the cutoff function ``Cut_Poly7``, and its ``EMBEDDING`` block builds :math:`F` from five quintic blips, with :math:`F(0) = 0` (``REFERENCE ZERO``). :ref:`WATOM` scales the density of the crystal of this dataset to 1. :ref:`cli_example_3` explains how such a block is chosen.
- The energy of both blocks has continuous first, second and third derivatives at every distance and density, the cutoff distances included (:ref:`cutoffs`): the forces and the elastic constants change without a jump or a kink as a neighbour crosses a cutoff in molecular dynamics.
- :ref:`MODEL` selects Kernel Ridge Regression with a linear kernel, so the energy is linear in the descriptors, and :ref:`LAMBDA`, in the ``OBJECTIVE`` block, sets its regularisation.

:ref:`ConfigSection` explains every key in detail and discusses the configuration files in general.

Training takes about two seconds. On the prediction dataset below (``tadah predict -F -S -A``) the potential has an energy RMSE of 0.027 meV/atom, a force RMSE of 0.0027 eV/Å and a stress RMSE of 0.0046 GPa.

The run prints a hint on ``REFERENCE ZERO``: under it, and without :ref:`ESHIFT` or :ref:`BIAS`, an isolated atom has energy 0. That is the energy reference of ``db.train``, whose energies are cohesive, so the hint asks for no change here.

**Why the stresses.** All structures of ``db.train`` have one volume, so their energies say little about how the energy changes with volume; the stresses are its derivative with respect to strain. With ``STRESS true`` the bcc lattice constant of the potential (where the stress is zero, at 0 K) is 3.303 Å, that of the EAM potential that generated the data, 3.304 Å, to 0.001 Å, and fitted to energies, forces and stresses (this file with a ``FORCE true`` line) it is 3.303 Å too. Fitted to energies only it is 3.296 Å, and to energies and forces 3.295 Å.

.. _prediction:

Prediction
----------

The following command predicts energies on the :download:`prediction dataset <quickstart/db.predict>` with an existing ``pot_single.tadah`` model:

.. code-block:: bash

    tadah predict -p pot_single.tadah -d db.predict -v 2 -A

- ``-v 2``: Enables verbosity INFO level, resulting in detailed output being printed to the screen.
- ``-A``: Provides some basic analysis of the prediction, such as the RMSE (Root Mean Square Error) between true and predicted values.

The ``-F`` flag also predicts forces, and the ``-S`` flag stresses.
With several datasets after ``-d``, the ``-A`` table has a column ``All``,
of the datasets together, then one column per dataset; lines under the
table name the file of each column.

``tadah predict`` applies the ``ESHIFT`` and ``LSCALE`` of the potential, the energy reference and the length scale of its training, to the data it predicts (:ref:`cli_predict`).

The output of the ``predict`` command includes three files:

- ``energy.pred``: Three columns where the first column is an index, second is dataset energy/atom and the third column lists predicted energy/atom. The ordering follows the order of the datasets given with ``-d``; the structures given with ``-s`` come last, as one dataset. Two blank lines separate one dataset from the next, in the three files. With ``--std``, a fourth column holds the standard deviation of each predicted energy per atom (:ref:`cli_predict`).
- ``forces.pred``: Similar idea as above, but now forces are listed. The first row is the force on the first atom in the x-direction from the first dataset, the second row is the force on the first atom in the y-direction, and so on.
- ``stress.pred``: The first six rows list components of the stress tensor from the first structure, followed by six components from the second structure, and so on. The ordering is xx, xy, xz, yy, yz, zz.

.. _quickstart_lammps:

Tadah! and LAMMPS
-----------------

Once trained, a potential file runs in LAMMPS like any other pair
potential. The example script loads it with these two lines
(:ref:`lammps_usage`):

.. literalinclude:: quickstart/in.ml
   :language: none
   :lines: 18-19

:download:`in.ml <quickstart/in.ml>` is an example LAMMPS script, and
:download:`pot.tadah <quickstart/pot.tadah>` is the potential it uses.
The command below runs it in the directory of the two files:

.. code-block:: bash

    lmp -in in.ml

With an MPI build of LAMMPS (:ref:`lammps_usage`), this command runs the
same script on four MPI ranks:

.. code-block:: bash

    mpirun -np 4 lmp -in in.ml

What to expect
~~~~~~~~~~~~~~

``in.ml`` builds 250 Ta atoms (5×5×5 bcc cells) at a lattice constant of 3.30 Å,
gives them random velocities for 1000 K and runs 1000 steps of 3 fs at constant
energy (NVE), printing every 100 steps. With the shipped ``pot.tadah``:

- the total energy (``TotEng``) stays constant to about 0.1 meV/atom (it
  moves by up to 0.08 meV/atom from its initial value in the printed rows);
- the temperature falls from 1000 K to about 430 K: started from perfect
  lattice positions, about half of the initial kinetic energy goes into the
  potential energy;
- the pressure starts at about 1.3 GPa;
- the crystal stays bcc.

The lattice constant in ``in.ml`` must match the potential. This potential's own
bcc lattice constant is 3.303 Å (at 0 K); at 3.5 Å the same run starts at
−22 GPa. A crystal far from the potential's lattice can tear apart at the
fixed volume of an NVE run and turn the released energy into heat.

Hot systems need a smaller timestep: started at 10000 K, the total energy
of ``in.ml`` wanders by 1.06 meV/atom at 3 fs and by 0.12 meV/atom at 1 fs.
The example potential is a small model for learning the tools, not a
production Ta potential: its pair term is zero below 1.5 Å, and the energy
of bcc Ta falls under compression below a lattice constant of 2.57 Å.

Support for multi-species systems
---------------------------------

A potential of several elements is fitted with the keys :ref:`ATOM` (its
elements), :ref:`TYPE2B` and :ref:`TYPEMB` (the element pairs of each
descriptor; :ref:`composite_descriptors`) and :ref:`BIAS` (a constant
energy per element). In LAMMPS, ``pair_coeff`` names its elements
(:ref:`lammps_usage`).
