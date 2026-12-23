.. _nfp_unit_1:

Unit 1: A First Nested Fit
==========================

This unit runs a first :term:`nested fit` and explains each value of its
files. ``tadah train`` fits one :term:`fitted value`, the pair cutoff of a Ta
potential trained on energies. The :term:`solver` tries the values of a grid,
and the run keeps the potential with the smallest validation energy error.
It needs a :ref:`Nested Fitting build <installation_nfp>` and
:ref:`the Ta data <nfp_ta_data>`. The :ref:`nfp_quickstart` runs the same files.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Files
-----

The files lie under ``files/`` of the :ref:`archive <nfp_tutorial_files>`: the
two input files in ``tutorial/unit1``, the datasets in ``data``. The unit
fits the equation-of-state data :download:`ta_eos_train.tadahdb
<../files/data/ta_eos_train.tadahdb>` and validates on
:download:`ta_eos_val.tadahdb <../files/data/ta_eos_val.tadahdb>`.

The :term:`architecture` sets the descriptor and the model (keys in
:ref:`ConfigSection`). It has a pair term of quintic blip functions
(:ref:`descriptors`) under the taper ``Cut_PT`` (:ref:`cutoffs`) and a linear
model:

:download:`ta.arch <../files/tutorial/unit1/ta.arch>`:

.. literalinclude:: ../files/tutorial/unit1/ta.arch
   :language: ini

Its value of :ref:`RCUT2B` is the solver's start. Every other value is the
same in every :term:`evaluation` (:ref:`nfp_search_space_parameters`).

The :term:`training configuration` includes it and holds the ``FITMODE``
block of the nested fit (:ref:`nfp_configuration`). Its two data blocks are
the training data of ``STAGE1`` and the :term:`validation data` of
``STAGE2``, which are never fitted but score every candidate
(:ref:`fit_data_roles`). ``STAGE2`` states the values it fits, how it scores
each evaluation and which solver it runs:

:download:`config.train <../files/tutorial/unit1/config.train>`:

.. literalinclude:: ../files/tutorial/unit1/config.train
   :language: ini

The :fit:key:`FIT` line makes the first value of :ref:`RCUT2B`, index
``(1)``, a fitted value with :term:`bounds` of 4.5 and 7.0 Å
(:ref:`nfp_search_space_parameters`). The :fit:key:`PC_ERMSE` line is a
:term:`loss term`: the energy RMSE on the validation data, with target 0 and a
:term:`loss-term weight` of 1. The :fit:key:`PC_LAMMPS` line runs
``elastic.in`` with each candidate in a cell of the DFT lattice constant
(:fit:key:`--invar <PC_LAMMPS.--invar>`). Its :fit:key:`--varloss` term
compares :math:`C_{44}` with the DFT value at weight 0, and
:fit:key:`--outvar <PC_LAMMPS.--outvar>` records
:math:`C' = (C_{11} - C_{12})/2`. The :fit:block:`SOLVER` block selects
:fit:algo:`TADAH:GRID`, which evaluates the start, then :fit:param:`GRID_POINTS`
values spread evenly between the bounds. :fit:key:`WORKERS` 1 gives the run
one worker, as the grid asks for one point at a time
(:ref:`nfp_optimizer_block_threads`).

Running the nested fit
----------------------

The commands run in ``tutorial/unit1``.

The commands take a few seconds on one processor core.

#. ``tadah train --dry-run`` reads the files and makes the checks that start a
   run, without evaluating a candidate (:ref:`training_dry_run`):

   .. code-block:: bash

      tadah train -c config.train --dry-run

   It prints, shortened:

   .. output: unit1 stdout command=1

   .. code-block:: text

      [stage 2] the INIT chain of the solver (METHOD CONFIG, by default) gives
          1 starting point
      ...
      tadah train --dry-run: config.train passed the checks before a run.
      No stage was executed and no file was written.

   The first line, which a run prints too, counts the starting points of the
   :fit:block:`INIT` block, or of the configuration without one
   (:ref:`nfp_optimizer_block_initialisation`).

#. The nested fit is started with:

   .. code-block:: bash

      tadah train -c config.train

   The terminal shows a few progress lines and the :term:`balance table` of the
   best potential: its errors on the training data (:ref:`fit_balance`). The
   run writes its journal ``train.log``, its history files and the
   :term:`best potential` ``pot_nfp.tadah`` (:ref:`nfp_output_files`). Part
   of the ``DIAGNOSTICS`` section of the journal:

   .. output: unit1 train.log

   .. code-block:: text

      -- DIAGNOSTICS ---------------------------------------------------------
      ...
        [ok] Final best sits away from every bound (edge 2% of width).

#. The best potential predicts the validation data; ``-A`` prints its errors
   (:ref:`prediction`):

   .. code-block:: bash

      tadah predict -p pot_nfp.tadah -d ../../data/ta_eos_val.tadahdb -A

Expected result
---------------

The run gives the values of :download:`expected.csv
<../files/tutorial/unit1/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit1/expected.csv
   :header-rows: 1
   :widths: 60 40

Reading the result
------------------

The loss of an evaluation is the mean of its loss terms
(:ref:`nfp_targets_mean`), here of the :fit:key:`PC_ERMSE` term and the
:math:`C_{44}` term, which at weight 0 adds nothing but counts in the mean.
Under the default loss function :fit:key:`L2`, with target 0 and weight 1, the
first term is the squared validation energy RMSE in meV/atom
(:ref:`nfp_targets_losses`). The square root of twice the best loss is thus the
``Best ERMSE`` of the journal and the energy RMSE that ``tadah predict -A``
prints.

``stage2_params.tadah`` holds the cutoff of every evaluation, and
``stage2_outvar.tadah`` its validation energy RMSE, :math:`C_{44}` and
:math:`C'`, row by row
(:ref:`nfp_output_histories`). The first row is the start; the rows after it
follow the grid from the lower bound to the upper one and trace the error over
the whole span between them. ``stage2_best_params.tadah`` and
``stage2_best_loss.tadah`` hold one row per improvement of the best loss.

The best cutoff, 5.0 Å, lies inside the bounds, as the ``[ok]`` line of the
journal states (:ref:`nfp_search_space_bounds`). ``pot_nfp.tadah`` holds it
in its key lines and records the run in its header (:ref:`nfp_output_best`).

How the values were chosen
--------------------------

**Energies only.** The equation-of-state data show how the energy of the
crystal changes with its volume, and the cutoff decides which neighbours the
pair term sees. :ref:`FORCE <force>` and :ref:`STRESS <stress>` keep their
default, off, so the fit uses the energies alone. :ref:`Unit 2 <nfp_unit_2>`
adds forces and stresses.

**The bounds.** Physics sets them (:ref:`nfp_search_space_bounds`). The
lower bound, 4.5 Å, is the outermost blip centre, the last value of
:ref:`CGRID2B`. The upper bound, 7.0 Å, lies beyond the end of every blip
(6.5 Å, as the pair term below shows), where a longer cutoff changes only the
taper.

**The pair term.** The 17 blip centres run from below the shortest bond of the
data to 4.5 Å, 0.16 Å apart. The blips share one fixed width, :ref:`SGRID2B`
1.5 per Å: each is 6/1.5 = 4 Å wide (:ref:`descriptors`), so the outermost
one, centred at 4.5 Å, ends at 6.5 Å. Quintic blips have continuous
derivatives to the fourth order, and ``Cut_PT`` falls to zero with all its
derivatives (:ref:`cutoffs`). Every cutoff of the grid thus gives a potential
with continuous derivatives to the third order, also where a blip reaches
past it.

**The shear check.** The :math:`C_{44}` term has a weight of 0: the energies
choose the cutoff, and they cannot select shear stability, as the
:ref:`nfp_quickstart` shows with :math:`C'` and :math:`C_{44}` of the best
potential and the start.

**The grid.** One fitted value and a cheap fit of energies alone suit
:fit:algo:`TADAH:GRID` (:ref:`nfp_choosing_baselines`). It costs the start
plus :fit:param:`GRID_POINTS` evaluations and shows the whole curve. Between
these bounds, :fit:param:`!GRID_POINTS` 11 puts the points 0.25 Å apart.

**The loss term.** :fit:key:`PC_ERMSE` follows the accuracy rule of
:ref:`nfp_targets_losses`: a weight of :math:`1/a^2` for an accuracy
:math:`a`. An accuracy of 1 meV/atom, the default :ref:`ESIGMA` of the fit,
gives the weight 1, and the loss reads as the squared RMSE in meV/atom. With a
single term, the weight sets the scale of the loss, not which cutoff is best.

**The start.** The value of :ref:`RCUT2B` in ``ta.arch`` lies between the
bounds. A grid visits the same points from any start; the start matters to the
local solvers of the later units (:ref:`nfp_search_space_parameters`).

What to try next
----------------

A finer grid, such as ``PARAM GRID_POINTS 26`` for points 0.1 Å apart, costs
more evaluations and traces the curve around the best cutoff in more detail.

A local solver can replace the sweep: a :fit:block:`SOLVER` block with
:fit:algo:`NLOPT:LN_BOBYQA`, the recommended local algorithm for a smooth
loss, and a :fit:key:`MAXEVAL <SOLVER.MAXEVAL>` stop
(:ref:`nfp_optimizer_block_budgets`) moves from the start towards lower losses
and traces no curve (:ref:`nfp_choosing_local`).

An upper bound below the best cutoff puts the best point on that bound, and
the ``DIAGNOSTICS`` section of the journal lists :ref:`RCUT2B` as ``HI``. The
start in ``ta.arch`` must then lie inside the narrower bounds.

Next: :ref:`nfp_unit_2`.
