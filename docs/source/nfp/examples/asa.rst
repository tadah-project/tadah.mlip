.. _nfp_example_asa:

ASA, a Global Solver
====================

Adaptive Simulated Annealing (ASA, :fit:algo:`ASA:ASA`), a global
:term:`solver`, suits a loss with jumps or several minima, from starting
points that are guesses. This example fits four
:term:`nonlinear parameters <nonlinear parameter>` of the potential of
:ref:`nfp_unit_2` with it, serially and in batches of four. It reuses the
architecture, the data and ``STAGE1`` of Unit 2; :ref:`nfp_asa` covers the
settings of ASA.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

:ref:`nfp_asa_when` compares ASA with the other global solvers.
The example adds the centre of the Gaussian of the many-body density, its
``CENTRES`` (:ref:`dm_embed`), to the three :term:`fitted values <fitted
value>` of :ref:`nfp_unit_2`. The
:term:`training configuration` puts that centre at 0, its lower
:term:`bound <bounds>`: a guess, not a trusted start.

Files
-----

The example reuses :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`. The two configurations below have
the same fitted values, bounds, loss and budget; ``threads.train`` evaluates
the points in :term:`batches <Batch>` of four.

:download:`config.train <../files/examples/asa/config.train>`:

.. literalinclude:: ../files/examples/asa/config.train
   :language: ini

:download:`threads.train <../files/examples/asa/threads.train>`:

.. literalinclude:: ../files/examples/asa/threads.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``examples/asa`` (:ref:`layout of the files
<nfp_tutorial_files>`). The first runs ``config.train`` serially:

.. code-block:: bash

   tadah train -c config.train

The serial :term:`run` takes about four minutes on one processor core.

The second command runs ``threads.train`` in batches (`Four evaluations at
a time`_), in the same directory (:ref:`nfp_tutorial_files`):

.. code-block:: bash

   tadah train -c threads.train

The batch run takes about two minutes on four processor cores.

Expected result
---------------

:download:`expected.csv <../files/examples/asa/expected.csv>`:

.. csv-table::
   :file: ../files/examples/asa/expected.csv
   :header-rows: 1
   :widths: 60 40

The serial run ends at a loss of 17.91, with :ref:`RCUT2B` 6.58 Å and a
density cutoff of 5.67 Å. The batch run ends at 19.68, with 6.60 Å and
4.05 Å. Both losses lie below the 21.52 of :ref:`nfp_unit_2`, which fits the
same model with the centre at 0.

The two runs end at different centres and ``ETA`` of the density: 1.34 Å
and 0.97 Å⁻² for the serial run, 0.78 Å and 0.175 Å⁻² for the batch run.
With the same budget, the result of a global solver depends on the sequence
of points it tries.

The best ``ETA`` of the serial run, 0.97 Å⁻², lies next to its upper bound,
1.0 Å⁻². The journal of the serial run counts its 52 accepted points and
lists that ``ETA`` under the bound occupancy of the final best: the minimum
may lie outside the bounds (:ref:`nfp_search_space_bounds`).

.. output: asa train.log search=config.train tol=abs:0.02

.. code-block:: text

   INFO      ASA summary: generated=374 accepted=52 host_evals=400
       best=1.791211e+01 exit=IMMEDIATE_EXIT  (at-best: generated=370 accepted=51)
   ...
   Bound occupancy of the final best (eval 396) sits within 2% of a bound on 1
       dim(s) (gap = fraction of width):
   dim                     side  value         bound         gap/width  since eval
   TA.DENSITY.ETA          HI    9.6665e-01    1.0000e+00    1.13e-02   339

The first rows of ``stage2_loss.tadah`` are ASA's samples of the initial
temperature of the loss (:ref:`nfp_asa_minimal`). Both runs end at
:fit:key:`MAXEVAL`, the batch run with these lines of its journal:

.. output: asa,asa_short train.log search=threads.train tol=best_loss

.. code-block:: text

   INFO      ASA summary: generated=374 accepted=50 host_evals=400
       best=1.968273e+01 exit=IMMEDIATE_EXIT  (at-best: generated=345 accepted=50)
   INFO      ASA stopped: MAXEVAL reached after 400 evaluation(s) (asa exit:
       IMMEDIATE_EXIT)
   ...
   Solver status           : ASA: MAXEVAL reached

``host_evals`` counts every evaluation, the samples and the probes of the
periodic tests included (:ref:`nfp_asa_stopping`).

As in :ref:`nfp_unit_2`, the best potential of ``config.train`` has no
repulsive core: two isolated atoms 0.1 Å apart have an energy of -11.4 eV.

How the values were chosen
--------------------------

The fitted values and their bounds are those of :ref:`nfp_unit_2`, with
their reasons, plus the centre of the density, whose bounds lie below the
shortest distance in the training data:

.. literalinclude:: ../files/examples/asa/config.train
   :language: ini
   :start-at: # The radial factor
   :end-at: FIT        ta.density.centres
   :dedent: 8

The loss is that of :ref:`nfp_unit_2`, with the same accuracies.
The block of the solver sets the budget, the seed and the cadence of
ASA's periodic tests:

.. literalinclude:: ../files/examples/asa/config.train
   :language: ini
   :start-at: MAXEVAL
   :end-at: Generated_Frequency_Modulus
   :dedent: 12

- :fit:key:`MAXEVAL` gives ASA 100 :term:`evaluations <evaluation>` per
  fitted value, four times the budget per fitted value of the local
  solver of :ref:`nfp_unit_2`: a global solver needs more
  (:ref:`nfp_choosing_budget`).
- ASA draws random numbers: with :fit:key:`SEED <SOLVER.SEED>` the run
  repeats exactly.
- The default cadences of the periodic tests (:ref:`nfp_asa_tuning`),
  :fit:param:`Acceptance_Frequency_Modulus` and
  :fit:param:`Generated_Frequency_Modulus`, come later than this budget
  reaches. A test every 80 generated points brings the tests within the
  budget, at a cost of evaluations (:ref:`nfp_asa_probes`). The value sets
  when ASA adapts; the example claims no better result from it.

The schedule of the temperatures keeps its defaults, the recommended choice
for a first run; :ref:`nfp_asa_tuning` gives the order in which to change it
when the solver stagnates. ASA takes no :fit:key:`STEP`: its temperatures set
the width of its steps.

Four evaluations at a time
--------------------------

Three settings of the block of ``threads.train`` differ from ``config.train``:

.. literalinclude:: ../files/examples/asa/threads.train
   :language: ini
   :lines: 8,59-60
   :dedent: 4

:fit:param:`Gener_Block` makes ASA generate four points together, and
:fit:key:`WORKERS` evaluates them on four workers, one per point.
:fit:key:`!WORKERS` alone gives ASA
no concurrent evaluations, and :fit:param:`Gener_Mov_Avr` 0 keeps the
batches at four (:ref:`nfp_asa_batches`). With batches of four, each
multiple of 80 generated points falls at the end of a batch. The periodic
tests then come at the same counts as in ``config.train``.

The batch run takes less wall time when four cores are free. It follows
another sequence of points than the serial run, and so ends elsewhere
(the rows of ``threads.train`` in the table above). For a given batch size,
its result does not depend on :fit:key:`!WORKERS`
(:ref:`nfp_asa_batches`): the same file with ``WORKERS 1`` evaluates the same
points, one at a time.

Variations
----------

Another :fit:key:`SEED <SOLVER.SEED>` makes ASA try another sequence of
points, which can end at another point with another loss. The result of a
global solver with a budget is one sample; two or three seeds show its
spread.

A further run widens the upper bound of the density ``ETA``, where the best
of the serial run lies. That run can start from the best
potential of the serial run, in a copy of the directory made before the
second command (:ref:`nfp_example_warm_start`).

Without :fit:param:`Generated_Frequency_Modulus`, the run ends before
its first periodic test, and ASA never adapts its temperatures to the
loss.

A local solver from the same start, such as :fit:algo:`NLOPT:LN_BOBYQA` of
:ref:`nfp_unit_2` with the four fitted values of this example, gives the
baseline that shows what the global solver adds.
