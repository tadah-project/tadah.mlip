.. _nfp_optimizer_block:

The SOLVER Block
================

This guide shows how the :fit:block:`SOLVER` block of ``STAGE2`` in a
:term:`nested fit` organises the work of its :term:`solver`: how the
solver runs, from which starting points, on which budget and with how
many workers. It builds on the :ref:`nfp_quickstart`;
:ref:`nfp_choosing` covers the solver itself.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_optimizer_block_strategies:

Choosing the starts
-------------------

A :fit:block:`SOLVER` block runs its solver in one of three ways: once,
as a local solver from each of several starts, or as a global exploration
followed by local refinements.

A block without :fit:key:`N_STARTS <SOLVER.N_STARTS>` and without an
:fit:block:`EXPLORE` block, the default, runs the solver once. It suits a
first nested fit and a global solver, as in :ref:`nfp_unit_2`:

.. literalinclude:: files/tutorial/unit2/config.train
   :language: ini
   :start-at: SOLVER
   :end-at: ENDSOLVER
   :dedent: 8

:fit:key:`!N_STARTS <SOLVER.N_STARTS>` runs a local solver once from each
of that many starting points, which suits a loss with several minima. The
:fit:block:`INIT` block supplies at least :fit:key:`!N_STARTS <SOLVER.N_STARTS>`
points. An
:ref:`example <nfp_example_multistart>` runs six starts:

.. literalinclude:: files/examples/multistart/multistart.train
   :language: ini
   :lines: 49,60-63,67
   :dedent: 8

An :fit:block:`!EXPLORE` block explores with a solver of its own, then the
solver of the :fit:block:`!SOLVER` block refines the
:fit:key:`TOPK <SOLVER.TOPK>` best points it found. The exploration chooses
the region, the refinement the point.
:ref:`nfp_unit_5` explores with :fit:algo:`NLOPT:GN_DIRECT_L` and refines with
:fit:algo:`NLOPT:LN_BOBYQA`:

.. literalinclude:: files/tutorial/unit5/config.train
   :language: ini
   :lines: 52,55,58-60,62-64,67
   :dedent: 8

The :term:`solver settings <setting>` name the algorithm (:fit:key:`LIB`,
:fit:key:`ALGO`) and set its stops and the rest of its behaviour. Those of
the :fit:block:`!SOLVER` block set its solver, and each is written once;
those of an :fit:block:`!EXPLORE` block set the solver of the exploration.
The :fit:block:`RESTART` and :fit:block:`INNER` blocks stand in the
:fit:block:`!SOLVER` block too. The entry of each block gives the blocks it
opens in.

.. _nfp_optimizer_block_initialisation:

Choosing starting points
------------------------

Without an :fit:block:`INIT` block the solver starts from the values of the
training configuration (:fit:key:`CONFIG`). A first nested fit keeps this
default, with values chosen from physics, as in :ref:`nfp_unit_2`.

Each :fit:key:`METHOD <INIT.METHOD>` line adds points to a chain, in the order
of the file. :fit:key:`RANDOM <METHOD.RANDOM>`, :fit:key:`LHS` and
:fit:key:`SOBOL` draw them between the :term:`bounds` of the
:fit:key:`FIT` lines. :fit:key:`!LHS` (Latin hypercube sampling),
recommended for a few points, cuts the interval between the bounds of each
:term:`fitted value` into as many equal slices as it draws points, of
equal ratios under :fit:key:`LOG`, and puts one point in each. A chain
gives the points of its lines only, so a :fit:key:`!CONFIG` line keeps the
start of the training configuration:

.. literalinclude:: files/examples/multistart/multistart.train
   :language: ini
   :start-at: INIT
   :end-at: ENDINIT
   :dedent: 12

A local solver that runs once starts from the first point, one under
:fit:key:`N_STARTS <SOLVER.N_STARTS>` from each, and :fit:algo:`DLIB:GFS`
takes all of them. An :fit:block:`EXPLORE` block with a
:fit:key:`!METHOD <INIT.METHOD>` line in its :fit:block:`!INIT` block has a
chain of its own; otherwise it takes this one.

:fit:key:`WARM` reads one starting point, a value for each fitted value,
from a potential file such as the ``pot_nfp.tadah`` of an earlier run. The
new run starts there, with its training configuration for every other
setting. A fitted value that is a setting, such as an error scale or a
priority, has no key line in a potential, so the file gives it no value.
:fit:key:`WARM_ON_MISMATCH` error, recommended when the solver must start
there, stops the run when a value is missing or outside its bounds.
:fit:key:`!WARM` reads its file at startup.

The LAMMPS scripts of the run start from the values of ``stage2_hotvar.tadah``
in the directory of the file, when one run wrote both (:ref:`nfp_output_files`,
:ref:`nfp_example_warm_start`). Otherwise each
:fit:key:`--hotvar <PC_LAMMPS.--hotvar>` variable starts as in a run without
:fit:key:`!WARM`.

.. _nfp_optimizer_block_restart:

Restarting the solver
---------------------

A local solver can stagnate in a shallow minimum long before its budget is
spent. A :fit:block:`RESTART` block inside :fit:block:`SOLVER` restarts it.
The solver stops after :fit:key:`AFTER_STAGNATION` calls of the loss without
a new best loss of the run. The remaining starts of
:fit:key:`N_STARTS <SOLVER.N_STARTS>` still run. When a solver other than
that of an :fit:block:`EXPLORE` block has stagnated, the whole block then
runs again from new starting points, at most :fit:key:`MAX` times. A
stagnating exploration hands its points to the refinement and restarts
nothing by itself (:ref:`nfp_example_restart`):

.. literalinclude:: files/examples/restart/config.train
   :language: ini
   :lines: 51,56,59-60,62-63
   :dedent: 12

The :fit:key:`METHOD <INIT.METHOD>` lines of the block draw the points of
each restart, with :fit:key:`N_STARTS <SOLVER.N_STARTS>` at least that many
of them, and a :fit:key:`WARM` line reads its file again at each; the first
round starts from the :fit:block:`INIT` points. Without them every restart
starts from the values of the training configuration, and a solver that
draws no random numbers then retraces an earlier round. Drawn points with a
:fit:key:`SEED <INIT.SEED>` are recommended: each round starts elsewhere,
and the run can be repeated.

Only stagnation restarts the solver: a round without stagnation ends the
run, so :fit:key:`!AFTER_STAGNATION` stays well below the evaluations the
solver needs to reach its stop.

.. _nfp_optimizer_block_noise:

Accounting for noise
--------------------

A loss is noisy when the same point gives slightly different losses, as
when a LAMMPS script starts from the state an earlier evaluation left. A
gain below the spread of the loss may be noise. With a tolerance on the
loss below that spread, such gains keep the solver going until another
stop, usually :fit:key:`MAXEVAL`.

:fit:key:`CALIBRATION` in a :fit:block:`NOISE` block, directly inside
:fit:block:`SOLVER`, evaluates the first starting point that many times
before the solver starts, on top of :fit:key:`!MAXEVAL`. The
``NOISE CALIBRATION`` section of ``train.log`` lists the losses, their
relative spread, ``(max - min)/|mean|``, and a suggested
:fit:key:`FTOL_REL` of ten times that spread, at least 1e-6. The
suggestion is not applied: a short run with a small :fit:key:`!MAXEVAL`
gives it for the long run. A loss with :fit:key:`PC_LAMMPS` lines calls
for a calibration before an :fit:key:`!FTOL_REL` is set; a solver that
:fit:key:`!MAXEVAL` alone stops, as in :ref:`nfp_unit_4`, needs none.

The best potential has the lowest single loss (:ref:`nfp_output_best`), which
with a noisy loss may be a low draw: a gain over the start below the absolute
spread of the calibration is within the noise. A low draw is also harder to
beat, so the stagnation of a :fit:block:`RESTART` block comes sooner.

:fit:key:`AUTO <NOISE.AUTO>` in the same block sets the finite-difference
step of the solver of the :fit:block:`!SOLVER` block
(:ref:`nfp_choosing_gradients`) from the bounds of the fitted values;
:fit:param:`fd_step <PARAM.FD.fd_step>` sets it by hand.

.. _nfp_optimizer_block_budgets:

Setting budgets and stops
-------------------------

:fit:key:`MAXEVAL` limits the evaluations of the solver. It is the
recommended stop: the cost of a run follows from the file, whatever the machine
load; :ref:`nfp_choosing_budget` says what a budget must cover. The starts of
:fit:key:`N_STARTS <SOLVER.N_STARTS>` share :fit:key:`!MAXEVAL`, each share
rounded up; :fit:key:`BUDGET_PER_START <SOLVER.BUDGET_PER_START>` sets each
start's budget instead. An :fit:block:`EXPLORE` block has its own
:fit:key:`!MAXEVAL`, and the refinements share that of the
:fit:block:`SOLVER` block.
Each :fit:block:`RESTART` round, at most :fit:key:`MAX` after the first, has
the whole :fit:key:`!MAXEVAL`; :fit:key:`CALIBRATION` evaluations come on top.

When an NLopt algorithm or :fit:algo:`DLIB:BFGS` asks again for a point with a
usable loss, the run answers from its record without an evaluation, unless a
term such as a :fit:key:`PC_LAMMPS` line can give that point another loss.
NLopt counts such a call against its :fit:key:`!MAXEVAL` all the same.

Other stops can end the solver earlier: :fit:key:`MAXTIME <SOLVER.MAXTIME>`
(seconds), :fit:key:`STOPVAL` (a target loss) and the tolerances, such as
:fit:key:`FTOL_REL` and :fit:key:`XTOL_REL`. An algorithm accepts the stops it
reads only (:ref:`nfp_ref_optimisers`), and one with no end of its own, such as
:fit:algo:`TADAH:RANDOM`, needs a stop. :fit:key:`!MAXTIME <SOLVER.MAXTIME>`
is not the time limit of a script, :fit:key:`PC_SCRIPT_TIMEOUT
<OBJECTIVE.PC_SCRIPT_TIMEOUT>`.
:ref:`nfp_output_end` covers how a run ends.

.. _nfp_optimizer_block_threads:

Threads and reproducibility
---------------------------

:fit:key:`WORKERS` sets the workers that run the LAMMPS scripts and the
training and prediction of each evaluation.
:fit:algo:`DLIB:GFS`, :fit:algo:`TADAH:ANNEAL_PT`, :fit:algo:`TADAH:ANNEAL_PA` and
:fit:algo:`ASA:ASA` with batches (:ref:`nfp_asa_batches`) run several evaluations
at once on these workers (:ref:`nfp_unit_6`). When one of them explores in an
:fit:block:`EXPLORE` block, a key of its algorithm there sets how many it asks
for at once. The starts of :fit:key:`N_STARTS <SOLVER.N_STARTS>` and the
refinements after an exploration run in turn.

:fit:key:`SEED <SOLVER.SEED>` in a :fit:block:`SOLVER` or
:fit:block:`!EXPLORE` block seeds the random numbers of its solver; that of
:fit:block:`!SOLVER` also seeds an :fit:block:`!EXPLORE` block without a
seed of its own. :fit:key:`SEED <INIT.SEED>` in an :fit:block:`INIT` or
:fit:block:`RESTART` block seeds the points its lines draw; that of
:fit:block:`!INIT` also seeds an NLopt algorithm without a seed of its own.
Without a seed, the run draws one and names it on the terminal and in the
journal.

Setting every seed is recommended: the run can then be repeated, and two
runs compared on the same random numbers. A seeded run gives the same
results at any :fit:key:`!WORKERS` when three conditions hold:
:fit:param:`REPLICAS` of :fit:algo:`!TADAH:ANNEAL_PT` and
:fit:key:`POPULATION <SOLVER.POPULATION>` of :fit:algo:`!TADAH:ANNEAL_PA`
are given, as their defaults follow :fit:key:`!WORKERS`; no LAMMPS script
reads what an earlier script left in its LAMMPS instance; and the
algorithm is not :fit:algo:`!DLIB:GFS`, whose next candidates depend on the
timing of its evaluations. A run on several MPI ranks takes only
:fit:algo:`!TADAH:ANNEAL_PT` or :fit:algo:`!TADAH:ANNEAL_PA`, which it runs
once (:fit:topic:`RULE.multi_rank_optimiser`).
