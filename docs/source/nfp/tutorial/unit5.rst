.. _nfp_unit_5:

Unit 5: A Global Solver
=======================

This unit fits the three :term:`fitted values <fitted value>` of
:ref:`nfp_unit_2` between wider :term:`bounds`, without a trusted starting
point. A global exploration finds the region of low loss, and local
refinements from its best points finish it. A random baseline with the same
number of evaluations shows whether the exploration pays off. The unit follows
:ref:`nfp_unit_4`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

What this unit adds
-------------------

- An exploration in an :fit:block:`EXPLORE` block of the :fit:block:`SOLVER`
  block, then local refinements from its :fit:key:`TOPK <SOLVER.TOPK>` best
  points with the algorithm of the :fit:block:`!SOLVER` block
  (:ref:`nfp_optimizer_block_strategies`).
- A global :term:`solver`, :fit:algo:`NLOPT:GN_DIRECT_L`, which needs no
  starting point (:ref:`nfp_choosing_global`).
- A random baseline, :fit:algo:`TADAH:RANDOM`, with a
  :fit:key:`SEED <SOLVER.SEED>` (:ref:`nfp_choosing_baselines`).
- Two runs of ``tadah train``, one after the other in one directory
  (:ref:`nfp_tutorial_files`).

Files
-----

The :term:`nested fit` reuses :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`. The two configurations below have
the same fitted values, bounds and loss terms; only their
:fit:block:`SOLVER` blocks differ.

:download:`random.train <../files/tutorial/unit5/random.train>`, the baseline:

.. literalinclude:: ../files/tutorial/unit5/random.train
   :language: ini

:download:`config.train <../files/tutorial/unit5/config.train>`, the global
solver:

.. literalinclude:: ../files/tutorial/unit5/config.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``tutorial/unit5``.

1. The random baseline is started with:

   .. code-block:: bash

      tadah train -c random.train

   It evaluates the values of the training configuration first, then
   random points between the bounds (:ref:`nfp_choosing_baselines`).

2. The global solver is started with:

   .. code-block:: bash

      tadah train -c config.train

   The exploration evaluates the centre of the bounds first, then divides
   the region between them into rectangles (:ref:`nfp_choosing_global`);
   the three local refinements follow.

The two runs take about five minutes in all on one processor core.

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit5/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit5/expected.csv
   :header-rows: 1
   :widths: 60 40

Both runs make 180 evaluations. The global solver ends at a loss of
20.20, the random baseline at 20.27. With as many evaluations, the
exploration and its local refinements find a lower loss than the random
points of this seed. The best density cutoff, 3.97 Å, lies below the lower
bound of Unit 2, where the solver of Unit 2 could not go. The best
:ref:`RCUT2B` lies on its upper bound, 8.0 Å; ``train.log`` lists it, as in
:ref:`nfp_unit_3` (:ref:`nfp_search_space_bounds`), and gives why the global
solver stopped and the validation errors of its best potential:

.. output: unit5,unit5_short train.log search=config.train tol=2e-2
.. code-block:: text

   RCUT2B                  HI    8.0000e+00    8.0000e+00    0.00e+00   29
   ...
   Solver status           : MAXEVAL_REACHED -- maximum evaluations exhausted
   Best total loss         : 2.0202e+01  (eval 146)
   Best ERMSE              : 13.79 meV/atom
   Best FRMSE              : 0.3269 eV/Ang
   Best SRMSE              : 0.7719 GPa

Reading the result
------------------

``train.log`` of the global solver reports the exploration, then each
local refinement (:ref:`nfp_output_histories`). After the exploration it
lists the losses of the points handed to the refinements. Each refinement has
30 calls of its solver.

The first call asks for its starting point, a point of the exploration. Each
of the three lies within half a step of the upper bound of :ref:`RCUT2B`, so
the solver moves it onto the bound (:ref:`nfp_choosing_step`) and the run
evaluates it anew; a start the run had evaluated would be answered from its
record (:ref:`nfp_optimizer_block_budgets`). Each refinement thus spends its
share, and the run makes 180 evaluations in all. The journal ends each
refinement with its evaluations and whether it improved the best loss of the
run:

.. output: unit5,unit5_short train.log search=config.train tol=best_loss
.. code-block:: text

   INFO      REFINEMENT start 1/3 done: 30 evaluation(s) consumed, improved global
       best 2.0559e+01 -> 2.0329e+01
   ...
   INFO      REFINEMENT start 2/3 done: 30 evaluation(s) consumed, improved global
       best 2.0329e+01 -> 2.0202e+01
   ...
   INFO      REFINEMENT start 3/3 done: 30 evaluation(s) consumed, no global
       improvement (best stays at 2.0202e+01)

``stage2_params.tadah`` and ``stage2_loss.tadah`` give every evaluation in
order: the exploration first, then each local refinement
(:ref:`nfp_output_histories`). Here the three starts lie in one valley
(:fit:key:`TOPK <SOLVER.TOPK>` drops only near-copies): the second refinement
finds a slightly lower loss, and the third none.

Points far from the valley of low loss give large losses. The largest come
from a density ``ETA`` near 0.46 Å⁻²: the density decays so fast that the
atoms of the data have densities below 0.7, less than one spacing of the
embedding functions, and the many-body term adds little to the pair term.
Such a point is a valid evaluation with a high loss, expected between bounds
this wide.

The best potential has no repulsive core, as in :ref:`nfp_unit_2`: two
isolated atoms attract down to about 2.2 Å and repel only weakly closer, and
their energy stays below zero at every distance below 3.6 Å. The energy of
bcc Ta rises under compression only down to a lattice constant of 2.75 Å.

How the values were chosen
--------------------------

The architecture, the data and ``STAGE1`` are those of Unit 2, unchanged:
the unit is about the solver, not the model. The fitted values are Unit 2's
three, so the results are comparable. The bounds come from the model and the
physics, not from a starting point, as the comments of the :fit:key:`FIT`
lines explain (:ref:`nfp_search_space_bounds`). Those of the density cutoff
reach below Unit 2's, and those of its ``ETA`` span a larger ratio.

:fit:algo:`NLOPT:GN_DIRECT_L` explores; it draws no random numbers, so the run
repeats without a seed (:ref:`nfp_choosing_global`). It needs a stop: 90
evaluations, 30 per fitted value. It evaluates no starting point, so
``config.train`` has no :fit:block:`INIT` block: the local refinements start
from the points of the exploration (:ref:`nfp_optimizer_block_strategies`).

:fit:key:`TOPK <SOLVER.TOPK>` 3 starts three local refinements. The best point
of the exploration may lie in a shallower valley than the second or the third;
one refinement per point guards against that. The :fit:key:`MAXEVAL` of the
:fit:block:`SOLVER` block, 90, is shared among them: 30 each, or 10 per fitted
value (:ref:`nfp_optimizer_block_budgets`). That covers the first model of
:fit:algo:`NLOPT:LN_BOBYQA` and several steps after it
(:ref:`nfp_choosing_budget`). :fit:key:`STEP <SOLVER.STEP>` 0.05 keeps the
first steps short: each refinement starts at a good point, where Unit 2
starts from a guess (:ref:`nfp_choosing_step`).

The baseline draws random numbers, so it has a
:fit:key:`SEED <SOLVER.SEED>`: every run evaluates the same points. Its
:fit:key:`!MAXEVAL` equals the evaluations of the global solver, so the two
are compared at the same cost. It runs first, so that the directory ends with
the best potential of the global solver.

What to try next
----------------

- Another :fit:key:`SEED <SOLVER.SEED>` in ``random.train``: the random
  baseline ends at another loss with each seed, so a fair comparison takes a
  few seeds (:ref:`nfp_choosing_budget`).
- :fit:key:`TOPK <SOLVER.TOPK>` 1, with the whole :fit:key:`MAXEVAL` of the
  :fit:block:`SOLVER` block for one local refinement.
- Another split of the budget: a longer exploration and shorter local
  refinements, or the reverse, with the same total.
- :fit:algo:`NLOPT:GN_CRS2_LM` in the :fit:block:`EXPLORE` block. It evolves
  a population of random points, so a :fit:key:`!SEED <SOLVER.SEED>` in
  the :fit:block:`!EXPLORE` or :fit:block:`!SOLVER` block makes the run
  repeat (:ref:`nfp_optimizer_block_threads`).

Next: :ref:`nfp_unit_6`.
