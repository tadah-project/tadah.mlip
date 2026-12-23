.. _nfp_asa:

Adaptive Simulated Annealing
============================

This guide shows when Adaptive Simulated Annealing (ASA,
:fit:algo:`ASA:ASA`) suits a :term:`nested fit`, and how its schedule, its
batches of evaluations and its stop are chosen. It builds on
:ref:`nfp_choosing`; :ref:`nfp_optimizer_block` describes the block that
holds these settings. The :ref:`nfp_example_asa` example runs ASA twice with
the training configuration of :ref:`nfp_unit_2`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_asa_when:

When ASA suits a nested fit
---------------------------

ASA is a gradient-free global :term:`solver`. It draws each new point around
the last accepted one, within a width set by a temperature of each
:term:`fitted value`. It accepts a worse point with a probability set by a
temperature of the loss. Both temperatures fall as ASA goes on, and at
periodic tests ASA rescales the temperature of each fitted value to the
sensitivity of the loss along it.

ASA suits a loss with several minima or jumps, starting points that
are guesses, and fitted values that change the loss by very different
amounts. Each fitted value gets its own step width, and there is no
:fit:key:`STEP` to choose. Like every global solver, it needs a larger budget
than a local one (:ref:`nfp_choosing_budget`).

The alternatives:

- a smooth loss and a trusted start: a local solver
  (:ref:`nfp_choosing_local`), with a fraction of the budget;
- many workers, or a run on several MPI ranks: :fit:algo:`TADAH:ANNEAL_PT`
  (:ref:`nfp_annealing`). ASA evaluates points concurrently only in batches
  (:ref:`nfp_asa_batches`), and runs on one MPI rank only
  (:fit:topic:`RULE.multi_rank_optimiser`).

For a loss whose evaluations often fail, ASA replaces a failed point that it
drew by another one, but a failure at one of its probes ends ASA;
:ref:`nfp_asa_probes` gives the setting that avoids it.

ASA runs from a single start: alone, or beside an :fit:block:`EXPLORE` block
as the exploration or as the refinement of the best candidate
(:fit:key:`TOPK <SOLVER.TOPK>` 1), not with
:fit:key:`N_STARTS <SOLVER.N_STARTS>`.

.. _nfp_asa_minimal:

A minimal block
---------------

The block below, from the :ref:`nfp_example_asa` example, sets the
algorithm, a budget, a seed and a :fit:param:`Generated_Frequency_Modulus`
that brings the periodic tests within the budget (:ref:`nfp_asa_tuning`).

.. literalinclude:: ../files/examples/asa/config.train
   :language: ini
   :lines: 52-57,64-65
   :dedent: 8

:fit:key:`MAXEVAL` is the recommended stop (:ref:`nfp_asa_stopping`).
:fit:key:`SEED <SOLVER.SEED>` makes the random numbers of a run repeat
(:ref:`nfp_optimizer_block_threads`).

ASA starts at the first starting point of the :fit:block:`INIT` block, and
without one at the values of the configuration
(:ref:`nfp_search_space_parameters`). Before the start it evaluates a sample
of points (:fit:param:`Number_Cost_Samples`), drawn at the initial
temperatures, so they can lie anywhere between the :term:`bounds`. Their
losses set the initial temperature of the loss. The first rows of
``stage2_loss.tadah`` are these samples, and the start follows them.

A failed start does not stop ASA: the first point it generates with a usable
loss becomes its best. The :fit:key:`FAILSCORE_GRADING` entry gives the loss
at which ASA takes a point for a failed one.

.. _nfp_asa_tuning:

Choosing the schedule
---------------------

The default schedule is the recommended choice for a first run. Without
reannealing, the temperature of each fitted value falls with the number
of generated points: :fit:param:`Temperature_Ratio_Scale` is the ratio of
that temperature to its initial value after
:fit:param:`Temperature_Anneal_Scale` generated points. A larger ratio
cools more slowly. Past that point, the temperatures fall more slowly the
more fitted values there are (formula in the
:fit:param:`!Temperature_Ratio_Scale` entry).

The chance of a long step falls only logarithmically with the temperature:
far below its initial value, a temperature still gives occasional long jumps.

When ASA stagnates, or ends far from a point known to be better, the
ASA documentation recommends changing one schedule at a time, in order:

#. The schedule of the fitted values, through
   :fit:param:`!Temperature_Ratio_Scale`, for the middle of the annealing.
   With many fitted values, the ASA documentation advises a value larger than
   the default, which cools more slowly. :fit:param:`User_Temperature_Ratio`
   multiplies its logarithm for one fitted value: above 1 that value cools
   faster, below 1 more slowly. The documentation also advises, at first, a
   :fit:param:`!Temperature_Anneal_Scale` above the number of fitted values;
   this setting has less effect than :fit:param:`!Temperature_Ratio_Scale`.
#. The schedule of the loss, through :fit:param:`Cost_Parameter_Scale_Ratio`.
   ASA accepts a worse point with the probability exp(-r/T), with r the rise of
   the loss and T this temperature; T works best on the scale of the difference
   between the best loss and the loss of the last accepted point.
#. Quenching, for the end of the annealing.
   :fit:param:`User_Quench_Param_Scale` above 1 cools the fitted values faster
   once :fit:param:`!Temperature_Anneal_Scale` points have been generated, and
   gives up ASA's statistical guarantee of finding the global minimum: it
   suits a solver known to be near the best minimum.
   :fit:param:`User_Quench_Cost_Scale` quenches the temperature of the loss
   and keeps that guarantee.

ASA adapts its temperatures at periodic tests: after every
:fit:param:`Acceptance_Frequency_Modulus` accepted points, every
:fit:param:`Generated_Frequency_Modulus` generated points, and whenever the
recent share of accepted points falls below
:fit:param:`Accepted_To_Generated_Ratio`. Each test multiplies the temperature
of each fitted value by the ratio of the largest slope of the loss to the
slope along it. The most sensitive fitted value keeps its temperature; the
others are heated, at most to their initial temperature, so ASA keeps
exploring the less sensitive directions. A fitted value at 0 (its lower bound
under :fit:key:`SCALE` ``AUTO``) keeps its temperature: the probe step is
relative, so its probe is the best point itself and measures no slope.
:fit:param:`Reanneal_Cost` (on by default) also lowers the initial
temperature of the loss to the size of the current losses when they are
smaller, and keeps the current one at or below it.

At the default :fit:param:`!Accepted_To_Generated_Ratio`, ASA makes no
periodic test, and never adapts its temperatures, when in all it accepts
fewer points than :fit:param:`!Acceptance_Frequency_Modulus` and generates
fewer than :fit:param:`!Generated_Frequency_Modulus`. A smaller
:fit:param:`!Generated_Frequency_Modulus` brings the tests within the budget;
the :ref:`nfp_example_asa` example sets one for that reason. Each test has a
cost in evaluations (:ref:`nfp_asa_probes`).

.. _nfp_asa_probes:

Probes and the bounds
---------------------

At a periodic test, ASA measures the slope of the loss along each fitted
value at the best point. It evaluates the best point again, then one probe
per fitted value, a small relative step away (:fit:param:`Delta_X`). So,
at the default settings, a test costs one evaluation more than the number of
fitted values. These evaluations count against :fit:key:`MAXEVAL`, and
their rows in ``stage2_loss.tadah`` lie between those of the generated points.

When ASA ends by its limits, its temperatures or its plateau test
(:ref:`nfp_asa_stopping`), it measures the slopes once more. The recommended
:fit:param:`Curvature_0` is the default, which skips curvatures. 0 adds them
at the end, and -1 also at every periodic test, each time at a cost that grows
with the square of the number of fitted values.

Every probe lies between the bounds of the :fit:key:`FIT` lines: next to a
bound, a probe steps the other way. The :fit:param:`!Delta_X` entry gives the
steps that fit; the default fits between the bounds of every fitted value
under :fit:key:`SCALE` ``AUTO``.

Under the default :fit:key:`FAILSCORE_GRADING` ``OFF``, ASA treats a failed
evaluation (:ref:`nfp_targets_failures`) of a sample or a generated point as
an invalid point and draws another one
(:fit:param:`Limit_Invalid_Generated_States`). At a probe it has no
alternative: a failure ends ASA, which keeps its best point. For a
loss whose evaluations can fail, such as one with a LAMMPS script that does
not always converge, :fit:param:`Reanneal_Parameters` 0 removes the probes of
the periodic tests. ASA then gives up the adaptation of its step widths, and
makes no probe at all when it ends at :fit:key:`!MAXEVAL`,
:fit:key:`MAXTIME <SOLVER.MAXTIME>` or :fit:key:`STOPVAL`. Under ``ON``, with
a :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>` that ASA accepts (the
:fit:key:`!FAILSCORE_GRADING` entry), a failure has a graded loss, which ASA
takes as any other.

.. _nfp_asa_batches:

Evaluating batches
------------------

By default ASA generates and evaluates one point at a time.
:fit:key:`WORKERS` alone then gives it no concurrent evaluations: the workers
serve only the work inside each evaluation
(:ref:`nfp_optimizer_block_threads`).

:fit:param:`Gener_Block` above 1 makes ASA generate a batch of points from
the same current point. It evaluates them on up to :fit:key:`!WORKERS`
workers at once and tests them in order of their losses. The recommended
setting is :fit:param:`!Gener_Block` equal to :fit:key:`!WORKERS`, with
:fit:param:`Gener_Mov_Avr` 0, as in the example below. ASA otherwise resizes
the batch at its periodic tests and can shrink it to one point, which leaves
workers idle.

.. literalinclude:: ../files/examples/asa/threads.train
   :language: ini
   :lines: 8,43-47,59-61
   :dedent: 4

A batch runs on at most :fit:param:`Gener_Block_Max` workers, which is
:fit:param:`!Gener_Block` by default. A run with batches follows another
sequence of points than a serial run with the same
:fit:key:`SEED <SOLVER.SEED>`, so its result differs; the
:ref:`nfp_example_asa` example runs both. For a given batch size, the result
does not depend on :fit:key:`!WORKERS`, and the run numbers and records the
evaluations of a batch in the order of the batch (:ref:`nfp_output_numbers`),
so the records match too.

.. _nfp_asa_stopping:

Choosing a stop
---------------

:fit:key:`MAXEVAL` is the recommended stop. It counts every evaluation: the
samples of the initial temperature of the loss, the start, the generated
points and the probes. ASA ends exactly there, also in the middle of a
batch. :fit:key:`MAXTIME <SOLVER.MAXTIME>` and :fit:key:`STOPVAL` end ASA
too; with batches they act after the batch, whose evaluations all complete.
The stagnation stop of a :fit:block:`RESTART` block ends ASA as any other
solver (:ref:`nfp_optimizer_block_restart`).

ASA also ends by tests of its own, each with a reference entry:

- the limits :fit:param:`Limit_Acceptances` and :fit:param:`Limit_Generated`;
- the temperature of a fitted value, or of the loss, below the
  smallest temperature ASA distinguishes from zero;
- the plateau test: the last and the best losses within
  :fit:param:`Cost_Precision` of each other at
  :fit:param:`Maximum_Cost_Repeat` periodic tests in a row;
- :fit:param:`Limit_Invalid_Generated_States` failed evaluations in a row.

Without :fit:key:`!MAXEVAL` or another stop, only these tests end ASA. With
several fitted values the temperatures fall slowly (:ref:`nfp_asa_tuning`):
these stops come after far more evaluations than a nested fit usually has.

The journal line ``ASA stopped:`` names the stop and the number of
evaluations, ``ASA summary:`` the counts of generated and accepted points
(both quoted in :ref:`nfp_example_asa`); ASA writes a file of its own too
(:ref:`nfp_output`).
