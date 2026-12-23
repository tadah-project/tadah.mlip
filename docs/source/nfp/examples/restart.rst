.. _nfp_example_restart:

Restarting a Stagnating Solver
==============================

Restarts suit an unattended local :term:`solver` from a guessed start that
may stagnate far above the lowest loss: a :fit:block:`RESTART` block starts
the solver again from other points only once it stagnates. This example
runs a local solver once without restarts and once with them, on the same
budget, and compares the results. It uses the architecture, the data and
``STAGE1`` of :ref:`nfp_unit_2`; :ref:`nfp_optimizer_block_restart`
covers the restart settings.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When restarts help
------------------

A local solver can stagnate long before its budget is spent. Restarts do
not help a solver that keeps finding small gains: each new best starts the
window of :fit:key:`AFTER_STAGNATION` again
(:ref:`nfp_optimizer_block_restart`).

Restarts and :fit:key:`N_STARTS <SOLVER.N_STARTS>`
(:ref:`nfp_example_multistart`) both guard a local solver against a poor
start. :fit:key:`!N_STARTS <SOLVER.N_STARTS>` shares the budget
among its starts in advance, whether the first start succeeds or not.
Restarts cost evaluations only after the solver has stagnated, so they cost
little when the first start ends well. Restarts are the recommended choice
when one start often ends well; several starts, when the loss is known to
have several minima.

Files
-----

The example reuses :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`. Both configurations keep the
:term:`fitted values <fitted value>`, their :term:`bounds` and the
:term:`loss terms <loss term>` of :ref:`nfp_unit_2`.

:download:`single.train <../files/examples/restart/single.train>` runs
:fit:algo:`NLOPT:LN_SBPLX` once from the training configuration:

.. literalinclude:: ../files/examples/restart/single.train
   :language: ini

:download:`config.train <../files/examples/restart/config.train>` runs the same
solver with a :fit:block:`RESTART` block:

.. literalinclude:: ../files/examples/restart/config.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``examples/restart`` (:ref:`layout of the files
<nfp_tutorial_files>`):

.. code-block:: bash

   tadah train -c single.train

The second run follows it in the same directory
(:ref:`nfp_tutorial_files`):

.. code-block:: bash

   tadah train -c config.train

The two runs take about five minutes in all on one processor core.

Expected result
---------------

:download:`expected.csv <../files/examples/restart/expected.csv>`:

.. csv-table::
   :file: ../files/examples/restart/expected.csv
   :header-rows: 1
   :widths: 60 40

The run with restarts ends at a best loss of 20.50, the run without them at
22.89. The run with restarts makes about 150 evaluations, the run without
them 144, on the same budget of calls (below). A call at a point evaluated
before is answered from the run's record: it counts against the budget, but
it is not an evaluation (:ref:`nfp_optimizer_block_budgets`).

The journal of ``config.train`` counts the calls answered from the record
and gives the status of the run, a stop on stagnation after the three
restarts:

.. output: restart,restart_short train.log search=config.train tol=best_loss

.. code-block:: text

   Repeated points reused  : 5 (points the run had evaluated that the solver
       asked for again, answered with
   ...
   -- RESULT --------------------------------------------------------------
     Solver status           : STOPPED -- stagnation: no new best in 12 evaluations
         after 3 restart(s)

Reading the result
------------------

``stage2_params.tadah`` and ``stage2_loss.tadah`` of ``config.train`` hold the
first start and the three restarts one after the other. The first start
makes the same evaluations as ``single.train`` until its window fills, 12
calls after its best at eval 13. Each restart then starts at a point of a
Sobol sequence between the bounds. The first restart beats the best loss of
the first start within its window and runs on until it stagnates in turn;
the :term:`best potential` comes from it. The second and third
restarts beat nothing, so each one ends after one window.

The journal records where each window fills, with the calls in it that the
run's record answered, and each restart, with the method and the seed of
its points:

.. output: restart,restart_short train.log search=config.train

.. code-block:: text

   INFO      the stagnation stop at eval 25: no new best within AFTER_STAGNATION 12
       evaluations; the solver stops, and the loss of eval 25 is recorded
   INFO      RESTART 1/3: new starting points from SOBOL; seeds of this round:
       RESTART SEED + 1 = 1
   ...
   INFO      RESTART: no new best within the stagnation window, and the MAX of 3
       restart(s) is used: the run stops

``single.train`` goes on from where the window of ``config.train`` ended the
first start, with small gains to the end of its budget. ``config.train``
spends those calls on the restarts instead, and the first of them ends in a
lower minimum than ``single.train`` reaches.

Here the first start stagnates well above the loss that a restart reaches,
so a restart pays. A first start that ends at a low loss leaves each restart
above it when its window fills, and the restarts then cost three windows and
find nothing.

The best point of ``config.train`` lies on two bounds, the upper one of
:ref:`RCUT2B` and the lower one of the density cutoff. Its journal notes
each; the first row:

.. output: restart,restart_short train.log search=config.train tol=best_ta.density.cutoff.radius

.. code-block:: text

   dim                     side  value         bound         gap/width  since eval
   RCUT2B                  HI    7.5000e+00    7.5000e+00    0.00e+00   52

Both files keep the bounds of :ref:`nfp_unit_2`, so that the example
measures restarts on the nested fit of that unit;
:ref:`nfp_search_space_bounds` covers a best value on a bound.

As in :ref:`nfp_unit_2`, the best potential of ``config.train`` has no
repulsive core: two isolated atoms 0.1 Å apart have an energy of 0.1 eV.

How the values were chosen
--------------------------

The :fit:block:`RESTART` block stands inside :fit:block:`SOLVER`, beside
the solver settings:

.. literalinclude:: ../files/examples/restart/config.train
   :language: ini
   :lines: 43-50
   :dedent: 12

- :fit:algo:`NLOPT:LN_SBPLX` replaces :fit:algo:`NLOPT:LN_BOBYQA` of
  :ref:`nfp_unit_2` (:ref:`nfp_choosing_local`). On this loss
  :fit:algo:`!NLOPT:LN_BOBYQA` still finds a new best near the end of the 75
  evaluations of :ref:`nfp_unit_2`; :fit:algo:`!NLOPT:LN_SBPLX` stagnates
  within its budget.
- :fit:key:`MAXEVAL` leaves room for the first start to stagnate: a
  start or a restart that reaches it ends the run, restarts left or not
  (:ref:`nfp_optimizer_block_restart`).
- :fit:key:`STEP <SOLVER.STEP>` 0.25 suits a guessed start, as in
  :ref:`nfp_unit_2` (:ref:`nfp_choosing_step`).

The window and the number of restarts:

.. literalinclude:: ../files/examples/restart/config.train
   :language: ini
   :lines: 51-59
   :dedent: 12

- :fit:key:`AFTER_STAGNATION` is both the window of a stagnating solver
  and all that a restart gets to beat the best loss of the run. Its value
  comes from the pauses between new bests of ``single.train``: it is shorter
  than the first long pause, 14 evaluations after eval 13, which ends the
  first start far above the loss that ``single.train`` reaches later.
- :fit:key:`MAX` 3 bounds the extra cost. Restarts that beat nothing cost
  at most three windows; one that beats the best runs on until it stagnates
  or reaches :fit:key:`!MAXEVAL`.

The starting points of the restarts:

.. literalinclude:: ../files/examples/restart/config.train
   :language: ini
   :lines: 60-63
   :dedent: 12

- :fit:key:`SOBOL` 1 gives each restart one point, spread between the
  bounds (:ref:`nfp_optimizer_block_initialisation`).
- :fit:key:`SEED <INIT.SEED>` 0 fixes these points, so every run starts its
  restarts at the same three points and gives the same result.

The :fit:key:`!MAXEVAL` of ``single.train`` is set to the number of calls
that the run of ``config.train`` makes in all, so that both runs have the
same budget.

Variations
----------

Without the :fit:key:`METHOD <INIT.METHOD>` and
:fit:key:`SEED <INIT.SEED>` lines of the :fit:block:`RESTART` block, every
restart starts at the values of the training configuration
(:ref:`nfp_optimizer_block_restart`). :fit:algo:`NLOPT:LN_SBPLX` draws no
random numbers, so each restart retraces the first start, and the run
answers its calls from its record.

A longer window, such as :fit:key:`AFTER_STAGNATION` 30, lets the first
start run on with the small gains of ``single.train``. Once it reaches
:fit:key:`MAXEVAL`, the run ends without a restart
(:ref:`nfp_optimizer_block_restart`).

Without :fit:key:`!SEED <INIT.SEED>`, the restarts start at other points in
each run (:ref:`nfp_optimizer_block_threads`).
