.. _nfp_quickstart:

Quick Start
===========

This quick start runs a first :term:`nested fit`: ``tadah train`` fits
the pair cutoff of a Ta potential on a grid and keeps the potential with
the smallest validation energy error. It needs a
:ref:`Nested Fitting build <installation_nfp>`; the data are those of
:ref:`the Ta data <nfp_ta_data>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Files
-----

The commands expect the layout of the :download:`files archive
<nfp-files.zip>` (:ref:`nfp_tutorial_files`). The potential is fitted to the
energies of
:download:`ta_eos_train.tadahdb <files/data/ta_eos_train.tadahdb>` and
validated on those of :download:`ta_eos_val.tadahdb
<files/data/ta_eos_val.tadahdb>`: body-centred cubic cells over a range of
lattice constants.

The :term:`architecture` names the pair term and the model
(:ref:`training_configuration`). Its value of :ref:`RCUT2B` is the
starting point of the :term:`solver` (:ref:`nfp_search_space_parameters`).

:download:`ta.arch <files/tutorial/unit1/ta.arch>`:

.. literalinclude:: files/tutorial/unit1/ta.arch
   :language: ini

The :term:`training configuration` includes it with :ref:`CONFIG`, and its
``FITMODE`` block holds the rest (:ref:`nfp_configuration`). Its two
:term:`data blocks <data block>` are the training data of ``STAGE1`` and
the validation data of ``STAGE2`` (:ref:`fit_data`). ``STAGE2`` makes
:ref:`RCUT2B` a :term:`fitted value` (:fit:key:`FIT`), scores each
:term:`candidate` by its validation energy RMSE (:fit:key:`PC_ERMSE`) and
fits it on a grid (:fit:algo:`TADAH:GRID`). Its :fit:key:`PC_LAMMPS` line
runs :download:`elastic.in <files/lammps/elastic.in>` with each candidate
and records the shear constants of bcc Ta, :math:`C_{44}` and
:math:`C' = (C_{11} - C_{12})/2`, with a :term:`loss-term weight` of 0.

:download:`config.train <files/tutorial/unit1/config.train>`:

.. literalinclude:: files/tutorial/unit1/config.train
   :language: ini

Running the nested fit
----------------------

The commands run in ``files/tutorial/unit1``. The first runs the nested
fit; the second predicts the validation data with the
:term:`best potential` and, with ``-A``, prints its energy errors on them
(:ref:`prediction`; options in :ref:`cli_predict`):

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_nfp.tadah -d ../../data/ta_eos_val.tadahdb -A

The two commands take a few seconds on one processor core.

The run prints a few progress lines and why its solver stopped, and ends
with the :term:`balance table` of the best potential: its errors on the
training data (:ref:`fit_balance`). The last progress lines and the first
rows of the table:

.. output: quickstart stdout tol=1e-2

.. code-block:: text

   ...
   [stage 2] TADAH:GRID   dim=1
   [stage 2] GRID: 11 points in each dimension (PARAM GRID_POINTS; spacing =
       width/10), 1 dimension.
   [stage 2] TADAH:GRID finished: the INIT point and all 11 grid points evaluated
   Stage 2: the solver stopped (TADAH:GRID: all grid points evaluated)
   [stage 2] pot_nfp.tadah:
   Fit balance: LAMBDA 0; 17 coefficients, rank 14
     error scales: ESIGMA 1 meV/atom
     quantity  dataset   n     RMSE  unit      r/sigma  share  gamma
     energy    all      40  0.03090  meV/atom  0.03090  1.000  14.00

Expected result
---------------

:download:`expected.csv <files/tutorial/unit1/expected.csv>`:

.. csv-table::
   :file: files/tutorial/unit1/expected.csv
   :header-rows: 1
   :widths: 60 40

The best loss, 0.00053371, is half the square of the validation energy RMSE
in meV/atom: the mean of the :fit:key:`PC_ERMSE` term and the
:math:`C_{44}` term of weight 0 (:ref:`nfp_unit_1`). It is reached at an
:ref:`RCUT2B` of 5.0 Å, the value of the :ref:`RCUT2B` line of
``pot_nfp.tadah``.

The ``RESULT`` section of ``train.log`` gives the status of the
solver, the best loss and its evaluation, the validation energy RMSE of
the best potential and the file that holds it:

.. output: quickstart train.log tol=best_loss

.. code-block:: text

   -- RESULT --------------------------------------------------------------
     Solver status           : TADAH:GRID: all grid points evaluated
     Best total loss         : 5.3371e-04  (eval 4)
     Best ERMSE              : 0.03 meV/atom
     Best potential saved    : pot_nfp.tadah

``tadah predict -A`` prints the same validation energy RMSE, in meV/atom:

.. output: quickstart stdout command=2 tol=1e-2

.. code-block:: text

   Metric                               All
   ...
   Energy RMSE (meV/atom)      3.267145e-02

Shear stability
---------------

``Best C44`` and ``Best Cp`` of ``expected.csv`` are the shear constants
:math:`C_{44}` and :math:`C'` of the best potential, at the DFT lattice
constant. Both are positive, so the potential keeps bcc Ta stable against
shear. DFT gives 74.8 and 51.35 GPa
(:download:`dft_reference.csv <files/dft_reference.csv>`,
:ref:`nfp_ta_reference`).

Energies of the equation of state cannot select shear stability: they
measure a change of volume alone, and a potential that also fits them closely
can have a negative :math:`C'` or :math:`C_{44}`. The start, at an
:ref:`RCUT2B` of 5.3 Å, has a :math:`C_{44}` of -105.9 GPa (``Start C44``).
``stage2_outvar.tadah`` holds both constants of every evaluation
(:ref:`nfp_output_histories`).

Where to look
-------------

The run writes its files into ``files/tutorial/unit1``
(:ref:`nfp_output_files`):

``pot_nfp.tadah``
   The best potential, for ``tadah predict`` (:ref:`prediction`) and for
   LAMMPS with the element ``Ta`` (:ref:`lammps_usage`); its header records
   the run (:ref:`nfp_output_best`).
``train.log``
   The journal: the settings, each improvement of the best loss and the
   result (:ref:`nfp_output_histories`).
``stage2_loss.tadah``
   The loss of every evaluation; ``stage2_params.tadah`` holds the cutoff of
   each (:ref:`nfp_output_histories`).

Next: :ref:`nfp_unit_1`, which runs the same input files and explains each
of their values.
