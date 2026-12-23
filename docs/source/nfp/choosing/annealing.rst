.. _nfp_annealing:

Annealing Solvers
=================

This guide shows how to choose an annealing :term:`solver`, its temperatures,
moves, replicas, starting points and stop. It builds on :ref:`nfp_choosing`
and :ref:`nfp_optimizer_block`. :ref:`nfp_unit_6` runs the nested fits behind
the fragment; :ref:`nfp_ref_anneal_params` lists every annealing
:fit:key:`PARAM <SOLVER.PARAM>` key.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_annealing_choice:

Choosing an annealer
--------------------

An annealer evaluates a proposal near its current point, between the
:term:`bounds` of the :fit:key:`FIT` lines. A lower or equal loss is always
accepted, a higher one with a probability that falls as the rise grows
relative to the temperature. A high temperature lets the solver leave a
basin; a low one keeps it near its best point. A proposal scoring
:fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>` is never accepted; a graded
failure (:fit:key:`FAILSCORE_GRADING`) counts as a large loss, so the solver
can leave a failed region (:ref:`nfp_targets_failures`).

:fit:algo:`TADAH:ANNEAL` is the recommended first choice. It runs one chain,
measures its starting temperature and spreads :fit:key:`MAXEVAL` over its
cooling, so a first run sets only :fit:key:`!MAXEVAL`, and
:fit:key:`SOLVER.SEED` to repeat it. The replicas of
:fit:algo:`TADAH:ANNEAL_PT` (parallel tempering) run on a ladder of
temperatures that does not cool, and exchange their points. It suits several
cores and a loss with several deep basins, where one cooling chain settles in
the first.

:fit:algo:`TADAH:ANNEAL_PA` (population annealing) cools a population of
walkers: after each temperature step, walkers with a low loss are copied and
failed ones dropped. It suits a loss with failed regions and a large budget.
A fixed :fit:key:`POPULATION <SOLVER.POPULATION>`, the number of walkers, is
recommended, as for :fit:param:`REPLICAS` (:ref:`nfp_annealing_replicas`).

.. _nfp_annealing_recipe:

Setting up parallel tempering
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

:fit:algo:`TADAH:ANNEAL_PT` is set up in this order:

#. :fit:key:`MAXEVAL` as the run can afford; the journal's plan gives the
   epochs and exchange rounds left after the probes and the warm-up.
#. :fit:key:`WORKERS` up to the cores, :fit:param:`REPLICAS` fixed.
#. :fit:param:`T_HOT` from a first run, then it and :fit:param:`T_COLD` fixed.
#. :fit:param:`STEP_MODE` as :ref:`nfp_annealing_steps` recommends.
#. :fit:param:`LADDER_ADAPT` ``ON`` when the pairs exchange very unevenly.
#. :fit:key:`SOLVER.STOPVAL` or :fit:key:`FTOL_REL` as an extra stop.
#. The ladder flow in the journal (:ref:`nfp_annealing_replicas`) is read
   first, before any setting changes.

.. _nfp_annealing_temperatures:

Choosing temperatures
---------------------

A temperature has the unit of the loss (:ref:`nfp_targets_losses`): a rise much
smaller than it is almost always accepted, one much larger almost never.

The first temperature is :fit:param:`T_INIT` (:fit:param:`T_HOT` of the other
annealers) when the configuration sets it. Otherwise the annealer derives it from
the rises of :fit:param:`T0_PROBES` proposals around the starting point
(:fit:param:`T0_ACCEPT`); the :fit:param:`!T0_PROBES` entry gives what
follows a failed start or failed probes. The default :fit:param:`!T0_ACCEPT`
starts cold, near the starting point; a larger value starts hotter and
explores further.

:fit:algo:`TADAH:ANNEAL` cools by :fit:param:`RT` after each temperature step,
down to :fit:param:`T_MIN`. By default, :fit:param:`CHAIN_LENGTH`
(:fit:param:`NT` under the Corana kernel) spreads the evaluations left after
the probes over the steps of that schedule; with too few evaluations, the
solver ends above :fit:param:`!T_MIN`. The default :fit:param:`!T_MIN` lies
far below most loss differences that matter; at the smallest difference worth
resolving (``anneal.train`` of Unit 6), it shortens the schedule and gives
each temperature more proposals. When the schedule reaches
:fit:param:`!T_MIN` with evaluations left, :fit:param:`REANNEAL` starts it
again from the best point and a lower temperature.
:fit:algo:`TADAH:ANNEAL_PA` cools from :fit:param:`!T_HOT` to
:fit:param:`!T_MIN`, by steps that :fit:param:`ESS_TARGET` sizes from the
walkers' losses, never faster than :fit:param:`!RT`.

:fit:algo:`TADAH:ANNEAL_PT` keeps a ladder from :fit:param:`!T_HOT` down to
:fit:param:`T_COLD` (by default :fit:param:`!T_HOT` over
:fit:param:`LADDER_SPAN`). Under the default moves, a measured
:fit:param:`!T_HOT` takes two passes: with the :fit:param:`STEP_FRAC` moves,
then with those of the hottest slot after the step warm-up
(:ref:`nfp_annealing_steps`). The recommended practice fixes the ladder:
:fit:param:`!T_HOT` from the ``calibration pass 2`` line of a short run without
it, :fit:param:`!T_COLD` at the smallest loss difference worth resolving. Fixed
temperatures cost no probes and do not depend on :fit:key:`MAXEVAL`, as a
measured ladder does when the warm-up stops at its share of the budget. In
Unit 6, ``anneal_pt.train`` fixes the ladder after
``anneal_pt_calibrate.train``:

.. literalinclude:: ../files/tutorial/unit6/anneal_pt.train
   :language: ini
   :start-at: PARAM    T_HOT
   :end-at: PARAM    T_COLD
   :dedent: 12

.. _nfp_annealing_steps:

Choosing moves
--------------

Moves are made in the coordinates of the solver
(:ref:`nfp_search_space_transforms`). The default CLASSIC kernel changes every
:term:`fitted value` at once, by a Gaussian step of :fit:param:`STEP_FRAC`
times the distance between its bounds, not by :fit:key:`STEP`.
:fit:param:`CORANA` ``ON`` moves one fitted value at a time and adapts the
step of each from its acceptance (:fit:param:`NS`, :fit:param:`CORANA_C`). It
suits fitted values of very different sensitivity, with a budget for at least
:fit:param:`!NS` evaluations per fitted value at each temperature. The
CLASSIC kernel is the recommended first choice: each evaluation moves every
fitted value.

A move beyond a bound is folded back between the bounds by
:fit:param:`BOUNDARY_MODE` ``REFLECT``, the default and recommended choice.
``REDRAW`` draws the coordinate again: the moves are then not symmetric, and
the chain visits the region near a bound less often than it should.

At each ``SUMMARY`` report the journal warns when a chain or, on one MPI rank,
a replica or walker lies within one proposal step of a :fit:key:`FIT` bound
(under :fit:param:`!CORANA` ``ON``, once that step is at its
:fit:param:`V_FLOOR_FRAC` floor). A warning that persists suggests wider or
re-centred bounds (:ref:`nfp_search_space_bounds`).

Under the CLASSIC kernel, :fit:algo:`TADAH:ANNEAL_PT` sets the steps of each
slot by :fit:param:`STEP_MODE`. The recommended ``FROZEN`` measures them in a
warm-up, writes them to ``stage2_step_scales.tsv`` (:ref:`nfp_output_files`),
then keeps them. ``ADAPTIVE`` keeps adapting them, for a ladder that moves
(:fit:param:`LADDER_ADAPT`). ``FIXED`` applies one :fit:param:`!STEP_FRAC` to
every slot and fitted value, without a warm-up or a second temperature pass.

A fixed :fit:param:`T_HOT` belongs to the moves it was measured with. ``FROZEN``
measures the steps again at the fixed temperatures. ``FIXED`` keeps the moves of
a ``FIXED`` measuring run with the same :fit:param:`!STEP_FRAC`
(:ref:`nfp_example_anneal_pt_full`), or of a run whose
``stage2_step_scales.tsv`` holds one sigma/width value, set as
:fit:param:`!STEP_FRAC` (Unit 6).

.. _nfp_annealing_replicas:

Replicas and exchanges
----------------------

:fit:param:`REPLICAS` sets the number of temperatures, :fit:key:`WORKERS` the
workers that evaluate them; without :fit:key:`!WORKERS`, the replicas run one
at a time. The default of :fit:param:`!REPLICAS` follows :fit:key:`!WORKERS`
in the :fit:block:`SOLVER` block, not in an :fit:block:`EXPLORE` block; a
fixed value is recommended, so that a change of :fit:key:`!WORKERS` changes
the speed of the run, not its ladder (:ref:`nfp_optimizer_block_threads`).

Every :fit:param:`SWAP_EVERY` epochs, neighbouring slots try to exchange their
points. A lower loss always moves to the colder slot; a higher one moves with a
probability that falls with the loss difference and the gap between the
temperatures. An exchange costs no evaluation, and each slot keeps its steps.
The default, a round after every epoch, is recommended: frequent exchanges
carry what the hot replicas find to the cold end fastest. The ladder is
geometric by default (:fit:param:`LADDER_POWER`); :fit:param:`LADDER_ADAPT`
``ON`` moves the inner temperatures until every pair exchanges equally often;
:fit:param:`STEP_MODE` ``ADAPTIVE`` then keeps the steps of each slot matched
to its moving temperature.

In a run on one MPI rank, the journal reports, every window, the exchange rate
of each pair, the place of each walker and the ladder flow: how often a walker
has crossed the ladder from end to end, in each direction, and the round trips
this makes. The flow shows whether the method works: exchange rates can look
healthy while no walker crosses the ladder, and the replicas then run as
independent annealers. A WARNING reports a stretch of exchange rounds without
a crossing; under :fit:param:`SWAP_WINDOW` ``OFF`` the journal reports these
for the whole run, at the end, and gives no such WARNING.

A pair with a low rate has temperatures too far apart: more replicas, a
narrower ladder or :fit:param:`!LADDER_ADAPT` close the gap. Many exchanges
between equal losses usually mean failed evaluations on both sides.

.. _nfp_annealing_initialisation:

Choosing starting points
------------------------

An annealer starts at the point it is given
(:ref:`nfp_optimizer_block_initialisation`). :fit:algo:`TADAH:ANNEAL_PT`
starts its coldest slot there, :fit:algo:`TADAH:ANNEAL_PA` its first walker,
and :fit:param:`INIT_MODE` places the others, at one evaluation each.
``JITTER``, the default, places them around the start with the first
proposal steps, and suits a trusted start; ``JITTER <fraction>`` limits each
displacement to a fraction of the distance between the bounds. Under
:fit:algo:`!TADAH:ANNEAL_PT`, :fit:param:`INIT_JITTER_LADDER` by default
shrinks these displacements towards the cold end, so that colder replicas
start nearer the start. ``UNIFORM`` draws them between the bounds, for a
start that may lie in a narrow, untypical basin.

``JITTER AUTO <p>`` of :fit:algo:`!TADAH:ANNEAL_PT` measures, for each fitted
value, how far a displacement keeps the rise of the loss within a relative
tolerance *p*, a fraction of the starting loss. It suits fitted values of
very different sensitivity; :fit:param:`INIT_JITTER_SAMPLE` limits its cost
for many of them. Its probes are evaluations outside :fit:key:`MAXEVAL`: they
take time, and a probe with a better loss becomes the best potential. It
writes the measured displacements to ``stage2_init_jitter.tsv``
(:ref:`nfp_output_files`).

.. _nfp_annealing_stopping:

Choosing a stop
---------------

:fit:key:`MAXEVAL`, the recommended stop, counts the starting points, the
temperature probes, the step warm-up and every proposal. Without it,
:fit:algo:`TADAH:ANNEAL_PA` ends at :fit:param:`T_MIN`; :fit:algo:`TADAH:ANNEAL`
ends there once reannealing is spent, if :fit:param:`CHAIN_LENGTH` or
:fit:param:`NT` gives a number; :fit:algo:`TADAH:ANNEAL_PT` needs another stop.

:fit:key:`SOLVER.STOPVAL` ends the solver at a usable loss at or below a
known good-enough value. :fit:algo:`!TADAH:ANNEAL_PT` and
:fit:algo:`!TADAH:ANNEAL_PA` end after the epoch or temperature step in which
it is reached, so their end does not depend on the timing of the evaluations.
:fit:key:`FTOL_REL` or :fit:key:`FTOL_ABS` above 0 ends the solver when its
loss stops improving over :fit:param:`NEPS` temperature steps, or windows of
:fit:algo:`!TADAH:ANNEAL_PT`; it suits an open-ended
:fit:algo:`!TADAH:ANNEAL_PT` run. :fit:key:`SOLVER.MAXTIME` bounds the time.

.. _nfp_annealing_terms:

Terms of the journal
--------------------

The run journal (:ref:`nfp_output_histories`) counts work in these units:

proposal
   A point offered to the acceptance rule: one evaluation, accepted or not.
temperature step
   The work at one temperature: a ``rung`` of a chain, or
   :fit:param:`SWEEPS` rungs of each walker of :fit:algo:`!TADAH:ANNEAL_PA`.
replica, slot
   A chain of :fit:algo:`!TADAH:ANNEAL_PT`, and its place on the temperature
   ladder, numbered from the coldest. A walker of :fit:algo:`!TADAH:ANNEAL_PA`
   and a point of an :fit:algo:`ASA:ASA` batch also have a slot (``SLOT``).
sweep, epoch
   One step of a replica: one proposal, or one per fitted value under the
   Corana kernel. An epoch is one sweep of every replica.
exchange round
   Attempts to exchange the points of neighbouring slots (pairs); every
   other pair takes part, alternating from round to round.
walker, window
   A walker is a point followed through the exchanges, or a population member
   of :fit:algo:`!TADAH:ANNEAL_PA`. A window is :fit:param:`SWAP_WINDOW` epochs.
