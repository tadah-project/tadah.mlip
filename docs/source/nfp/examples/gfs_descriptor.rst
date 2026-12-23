.. _nfp_example_gfs_descriptor:

A Global Solver Without Tuning
==============================

:fit:algo:`DLIB:GFS`, a global :term:`solver`, suits a first :term:`run` when
no starting point is trusted and no setting is to be tuned: it needs only the
:term:`bounds`, a budget and its starting points. This example fits the three
descriptor parameters of :ref:`Unit 5 <nfp_unit_5>` with it, from two sets of
starting points. It builds on Unit 5 and uses the configurations of
:ref:`Unit 2 <nfp_unit_2>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

A global solver suits a :term:`nested fit` in which no starting point is
trusted (:ref:`nfp_choosing_global`). The run of :ref:`Unit 5 <nfp_unit_5>`
with an :fit:block:`EXPLORE` block has more settings to choose than
:fit:algo:`DLIB:GFS`: the split of the budget between its exploration and its
local refinements, the number of local refinements and their step.

The same model on the same data has several minima along :ref:`RCUT2B` and
the density cutoff (:ref:`nfp_example_multistart_minima`);
:ref:`nfp_choosing_staged` gives when an :fit:block:`!EXPLORE` block is the
recommended choice for such a loss. This example shows what a solver
without tuning gives on the same loss, and how its result depends on its
starting points.

Files
-----

The runs reuse :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`.

:download:`config.train <../files/examples/gfs_descriptor/config.train>` has
the :term:`fitted values <fitted value>`, bounds and loss terms of Unit 5:

.. literalinclude:: ../files/examples/gfs_descriptor/config.train
   :language: ini

:download:`seed2.train <../files/examples/gfs_descriptor/seed2.train>` is the
same nested fit from other starting points:

.. literalinclude:: ../files/examples/gfs_descriptor/seed2.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``examples/gfs_descriptor`` (:ref:`layout of the files
<nfp_tutorial_files>`), the run of ``seed2.train`` first:

.. code-block:: bash

   tadah train -c seed2.train

The journal of each run, ``train.log``, records the number of starting
points, the end at :fit:key:`MAXEVAL` and the number of evaluations. For
``seed2.train``:

.. output: gfs_descriptor,gfs_descriptor_short train.log search=seed2.train

.. code-block:: text

   INFO      DLIB:GFS seeding with 8 starting points
   ...
   INFO      DLIB:GFS stopped: MAXEVAL reached after 180 evaluation(s)
   ...
     Total evaluations       : 180

The run of ``config.train`` follows in the same directory
(:ref:`nfp_tutorial_files`):

.. code-block:: bash

   tadah train -c config.train

The two runs take about five minutes in all on one processor core.

The starting points
-------------------

The :fit:block:`INIT` block of ``config.train`` takes the place of a single
starting point:

.. literalinclude:: ../files/examples/gfs_descriptor/config.train
   :language: ini
   :lines: 52,56,60-61
   :dedent: 12

:fit:key:`METHOD <INIT.METHOD>` :fit:key:`SOBOL` draws eight points spread
out between the bounds; the values of the training configuration are not
among them (:ref:`nfp_optimizer_block_initialisation`). The eight points are
evaluations of the solver, so :fit:key:`MAXEVAL` counts them.

Expected result
---------------

:download:`expected.csv <../files/examples/gfs_descriptor/expected.csv>`:

.. csv-table::
   :file: ../files/examples/gfs_descriptor/expected.csv
   :header-rows: 1
   :widths: 60 40

Each run makes 180 evaluations, its whole budget. They end at different
points and losses: ``seed2.train`` at 19.67 with the density cutoff at
3.77 Å, ``config.train`` at 21.53 with it at 3.96 Å. ``config.train`` finds
its best at its last evaluation, so a larger budget would lower its loss
further. :fit:algo:`DLIB:GFS` chooses each
point from the losses of the points before it, so other starting points lead
it along another path and, here, to another end point. A result of
:fit:algo:`!DLIB:GFS` is therefore checked with a second set of starting
points: a second :fit:key:`SEED <INIT.SEED>` in the :fit:block:`INIT` block.

The losses are comparable with those of :ref:`Unit 5 <nfp_unit_5>`, whose
runs have the same fitted values and bounds, loss terms and number of
evaluations. ``seed2.train`` ends lower than both runs of Unit 5, 20.27
for the random baseline and 20.20 with an :fit:block:`EXPLORE` block;
``config.train`` ends higher than both.

As in :ref:`nfp_unit_2`, the best potentials of both runs have no repulsive
core: two isolated atoms 0.1 Å apart have an energy of -1.8 eV
(``config.train``) and -1.7 eV (``seed2.train``).

How the values were chosen
--------------------------

- The fitted values, their bounds and the loss-term weights are those of
  :ref:`Unit 5 <nfp_unit_5>`, line for line, so that the losses are
  comparable; the comments of Unit 5's configuration give their reasons.
  The architecture, the data and ``STAGE1`` are those of
  :ref:`Unit 2 <nfp_unit_2>`, as in Unit 5.
- :fit:key:`MAXEVAL` 180 is the number of evaluations of each of Unit 5's
  runs, 60 per fitted value. The eight starting points use under
  5 % of it.
- :fit:key:`METHOD <INIT.METHOD>` :fit:key:`SOBOL` 8 spreads the starting
  points out between the bounds, as no starting point is trusted. Eight is
  a power of two; the :fit:key:`!SOBOL` entry gives how such a block covers
  each fitted value between its bounds.
- :fit:key:`SEED <INIT.SEED>` 1 and 2 select the points that
  :fit:key:`!SOBOL` draws. They are two consecutive values, not chosen for
  their results, and the two blocks share no point.
- :fit:key:`WORKERS` 1 makes each run repeat for the same files on the
  same build. With more workers :fit:algo:`DLIB:GFS` chooses each point from
  the evaluations that have ended by then, which depends on their timing, so
  a run does not repeat (the :fit:key:`!WORKERS` entry).

Variations
----------

A third :fit:key:`SEED <INIT.SEED>` in the :fit:block:`INIT` block draws a
third set of starting points, and so checks once more where
:fit:algo:`DLIB:GFS` ends on this loss.

A :fit:key:`METHOD <INIT.METHOD>` :fit:key:`CONFIG` line after the
:fit:key:`SOBOL` line adds the values of the training configuration to the
eight starting points, which suits values from an earlier run. Without an
:fit:block:`!INIT` block the solver starts from those values alone, and
:fit:algo:`!DLIB:GFS` chooses every other point.

A larger :fit:key:`MAXEVAL` gives :fit:algo:`!DLIB:GFS` more points to
choose; the evaluations of this run come first, in the same order.
