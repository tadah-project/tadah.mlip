.. _nfp_unit_6:

Unit 6: Annealing
=================

This unit fits the three :term:`fitted values <fitted value>` of
:ref:`nfp_unit_2` with annealing. Its recipe: a short :term:`run` measures
the hottest temperature once, and the next run fixes it, with the moves it
was measured with. It follows :ref:`nfp_unit_5`; :ref:`nfp_annealing`
describes these :term:`solvers <solver>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

What this unit adds
-------------------

- A short calibration run that measures the hottest temperature,
  :fit:param:`T_HOT`, of :fit:algo:`TADAH:ANNEAL_PT` with four replicas.
- A run of that solver with :fit:param:`!T_HOT` and the moves fixed
  (:ref:`nfp_annealing_recipe`).
- Before them, a cooling run with :fit:algo:`TADAH:ANNEAL`, which
  sets its own starting temperature (:ref:`nfp_annealing_choice`).

Files
-----

The :term:`nested fits <nested fit>` reuse :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`. The configurations below keep the
:term:`bounds` and loss terms of Unit 2.

:download:`anneal.train <../files/tutorial/unit6/anneal.train>`:

.. literalinclude:: ../files/tutorial/unit6/anneal.train
   :language: ini

:download:`anneal_pt_calibrate.train
<../files/tutorial/unit6/anneal_pt_calibrate.train>`:

.. literalinclude:: ../files/tutorial/unit6/anneal_pt_calibrate.train
   :language: ini

:download:`anneal_pt.train <../files/tutorial/unit6/anneal_pt.train>`:

.. literalinclude:: ../files/tutorial/unit6/anneal_pt.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``tutorial/unit6``, one directory for the three runs
(:ref:`nfp_tutorial_files`), and take about eight minutes in all on two
processor cores.

#. The solver of the first run cools a single chain from a temperature that
   it measures from the loss (:ref:`nfp_annealing_temperatures`):

   .. code-block:: bash

      tadah train -c anneal.train

#. The calibration run measures :fit:param:`T_HOT` for the moves of the
   run after it:

   .. code-block:: bash

      tadah train -c anneal_pt_calibrate.train

   The journal, ``train.log``, reports the measured value:

   .. output: unit6,unit6_short train.log search=anneal_pt_calibrate.train tol=calibrated_t_hot
   .. code-block:: text

      INFO      ANNEAL_PT calibration pass 2: T_HOT=2.078e-01 from probes with the
          proposal scales of the hottest slot after the step warm-up, which stopped at
          its budget (pass 1 used the STEP_FRAC scales; T_HOT of pass 2 / pass 1 =
          0.42); the ladder is rebuilt

   ``stage2_step_scales.tsv`` records the moves of that measurement, as
   fractions of the width between the bounds of each fitted value
   (``sigma/width``).

#. The last run fixes that temperature and those moves:

   .. code-block:: bash

      tadah train -c anneal_pt.train

   It spends no evaluations on measurements. The journal ends with the share
   of accepted exchanges of each pair of neighbouring slots
   (:ref:`nfp_annealing_replicas`):

   .. output: unit6 train.log search=anneal_pt.train
   .. code-block:: text

      INFO      ANNEAL_PT swap acceptance per pair (cold->hot):  1:18%  2:33%  3:3%

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit6/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit6/expected.csv
   :header-rows: 1
   :widths: 60 40

Reading the result
------------------

``anneal.train`` and ``anneal_pt.train`` both end below the best loss of
Unit 2, 21.52: ``anneal.train`` at 20.59 and ``anneal_pt.train`` at 20.37.
The run of ``anneal_pt.train`` ends in another region than the local solver
of Unit 2: :ref:`RCUT2B` 6.54 Å, a density cutoff of 4.01 Å, next to its
lower bound, and a density that decays more slowly, with an ``ETA`` of
0.0833 Å⁻². Losses this close at such different points suggest a loss with
several minima or a long flat valley, along which an annealer can move.

The calibration run ends at 22.41: most of its budget measures the
temperatures and the moves, not the loss. In the last run every pair of
neighbouring slots exchanges, the hottest pair least often.

As in :ref:`nfp_unit_2`, the best potential has no repulsive core: two
isolated atoms 0.1 Å apart have an energy of 0.2 eV. The energy of bcc Ta
rises under compression only down to a lattice constant of 2.75 Å.

How the values were chosen
--------------------------

A temperature belongs to the moves it was measured with
(:ref:`nfp_annealing_steps`). ``anneal_pt.train`` therefore fixes both:
:fit:param:`T_HOT` at the measured 0.208, and :fit:param:`STEP_MODE`
``FIXED`` with the :fit:param:`STEP_FRAC` that the ``sigma/width`` column of
``stage2_step_scales.tsv`` holds.

The temperatures are in units of the loss. :fit:param:`T_MIN` of
``anneal.train`` and :fit:param:`T_COLD` of ``anneal_pt.train`` are both 0.01,
the smallest rise of the loss worth resolving.

Both parallel-tempering files set :fit:param:`REPLICAS` to 4, so that a
change of :fit:key:`WORKERS` changes the speed of the run, not its result
(:ref:`nfp_annealing_replicas`).

What to try next
----------------

- Another :fit:key:`SEED <SOLVER.SEED>`: a second run on other random
  numbers shows how much the result depends on them.
- :fit:param:`CORANA` ``ON`` and a larger :fit:key:`MAXEVAL` in ``anneal.train``,
  for moves adapted to each fitted value (:ref:`nfp_annealing_steps`).
- A local solver started from the best point of ``anneal_pt.train``
  (:ref:`nfp_optimizer_block_initialisation`).

Next: :ref:`nfp_unit_7`.
