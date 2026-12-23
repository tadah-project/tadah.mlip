.. _nfp_choosing:

Choosing a Solver
=================

This guide shows how to choose the :term:`solver` of a :term:`nested fit`,
its first step and its budget. It builds on the :ref:`nfp_quickstart`;
:ref:`nfp_optimizer_block` describes the block that holds these settings,
and :ref:`nfp_ref_optimisers` lists every solver with what it reads.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_choosing_factors:

What the choice depends on
--------------------------

``STAGE2`` repeats one step: its solver proposes a :term:`candidate`, a
value for each :term:`fitted value`, and the run trains a potential with it
and computes its loss. Solvers differ in how they spend these
:term:`evaluations <evaluation>`. Five properties of the nested fit decide
which one spends them best:

Number of fitted values
   A grid grows as a power of it, a finite-difference gradient with it.
Cost of an evaluation
   Expensive evaluations favour a solver that learns from each one.
Noise and failures
   Both favour gradient-free solvers over gradient-based ones.
Gradients
   An analytical gradient is cheap; a :fit:key:`PC_LAMMPS` or
   :fit:key:`PC_FAILPROBE` line allows none.
Several minima
   A local solver ends in the minimum nearest its start.

A noisy loss (:ref:`nfp_optimizer_block_noise`) comes from the loss terms,
failed evaluations (:ref:`nfp_targets_failures`) also from candidates that
cannot be trained. The first row that matches the nested fit gives the
recommended first choice; :fit:algo:`TADAH:RANDOM` with the same budget
shows whether it pays off.

.. list-table::
   :header-rows: 1
   :widths: 55 45

   * - Nested fit
     - Recommended first choice
   * - One or two fitted values, cheap evaluations
     - :fit:algo:`TADAH:GRID`
   * - A noisy loss, or LAMMPS properties in the loss
     - :fit:algo:`NLOPT:LN_SBPLX`
   * - Analytical gradients, a smooth loss and a start near the minimum
     - :fit:algo:`DLIB:BFGS`
   * - A rugged loss with failures, and a large budget
     - An annealer (:ref:`nfp_choosing_annealing`) or :fit:algo:`ASA:ASA`
   * - Several minima, or wide :term:`bounds` around a guessed start
     - An :fit:block:`EXPLORE` block: global, then local
   * - A smooth loss and a reasonable start
     - :fit:algo:`NLOPT:LN_BOBYQA`

.. _nfp_choosing_baselines:

Grid and random baselines
-------------------------

:fit:algo:`TADAH:GRID` evaluates the start, then every node of a grid that is
regular in the coordinates of the solver (:ref:`nfp_search_space_transforms`),
with :fit:param:`GRID_POINTS` values per fitted value. It shows the whole
loss curve of one fitted value, as in :ref:`nfp_unit_1`, or the surface of
two; each further one multiplies the cost by :fit:param:`!GRID_POINTS`.

:fit:algo:`TADAH:RANDOM` evaluates the start, then points drawn uniformly
between the bounds, in the coordinates of the solver. It is the recommended
baseline: a solver earns its place only if it beats
:fit:algo:`!TADAH:RANDOM` with the same budget, as in :ref:`nfp_unit_5`. It
needs a stop, usually :fit:key:`SOLVER.MAXEVAL`, and :fit:key:`SOLVER.SEED`
repeats its points.

.. _nfp_choosing_local:

Local gradient-free solvers
---------------------------

:fit:algo:`NLOPT:LN_BOBYQA` is the recommended local solver for a smooth loss.
It evaluates the start and one step on each side of it along every fitted
value. It fits a quadratic model of the loss to these evaluations and moves
towards the minimum of the model between the bounds. It uses every
evaluation, so it suits expensive evaluations and a start near a minimum.
:ref:`nfp_unit_2` runs it:

.. literalinclude:: ../files/tutorial/unit2/config.train
   :language: ini
   :start-at: SOLVER
   :end-at: ENDSOLVER
   :dedent: 8

:fit:algo:`NLOPT:LN_SBPLX` suits a noisy loss better. It compares the losses
at the corners of a simplex instead of fitting a model to them, so it
tolerates small random changes in the loss. :ref:`nfp_example_restart`
restarts it when it stagnates. Several starts
(:ref:`nfp_example_multistart`) cover more of the region between the bounds
than one.

.. _nfp_choosing_global:

Global solvers
--------------

A global solver spreads its evaluations over the whole region between the
bounds and concentrates them where the loss is low. It needs no good start,
but more evaluations than a local solver, and most global solvers need a
stop such as :fit:key:`SOLVER.MAXEVAL`.

- :fit:algo:`DLIB:GFS` suits expensive evaluations among the global solvers.
  It chooses each point from a lower bound of the loss fitted to every earlier
  evaluation, and alternates with a local refinement around the best point.
  Its one :fit:key:`PARAM <SOLVER.PARAM>` key, :fit:param:`EVALS_AT_ONCE`,
  sets how many points it evaluates at once, by default
  :fit:key:`WORKERS`. Its random numbers come from a fixed
  internal seed, so with one point at a time it repeats its points. An
  :fit:block:`INIT` block gives its first evaluations, as in
  :ref:`nfp_example_gfs_descriptor`.
- :fit:algo:`NLOPT:GN_DIRECT_L` divides the region between the bounds into
  rectangles from its centre, draws no random numbers and never evaluates its
  start.
- :fit:algo:`NLOPT:GN_CRS2_LM`, :fit:algo:`NLOPT:GN_ISRES` and
  :fit:algo:`NLOPT:GN_ESCH` evolve a population of random points that
  includes the start; they read :fit:key:`SOLVER.SEED` and suit a large
  budget.

.. _nfp_choosing_staged:

Global, then local
~~~~~~~~~~~~~~~~~~

An :fit:block:`EXPLORE` block runs a global exploration, then local
refinements from its best points (:ref:`nfp_optimizer_block_strategies`). It
is the recommended choice when the loss may have several minima and a large
budget for a global solver alone costs too much. :ref:`nfp_unit_5` explores
with :fit:algo:`!NLOPT:GN_DIRECT_L`, then refines with
:fit:algo:`NLOPT:LN_BOBYQA`.

.. _nfp_choosing_inner:

Choosing an inner solver
~~~~~~~~~~~~~~~~~~~~~~~~

An NLopt multi-level single-linkage (MLSL) algorithm starts local solvers
from points it samples; an augmented Lagrangian (AUGLAG) algorithm runs one.
An :fit:block:`INNER` block names that local solver, :fit:key:`LIB` NLOPT
and a local :fit:key:`ALGO`; without one, NLopt runs a default local solver
where it has one (:fit:topic:`RULE.inner_block_required`).

An :fit:block:`!INNER` block is recommended wherever it is allowed: it states
the local solver and its stops, which the default leaves implicit. Its solver
follows the advice for local solvers (:ref:`nfp_choosing_local`,
:ref:`nfp_choosing_gradients`). Its :fit:key:`MAXEVAL` limits each local
solver; that of the enclosing block limits the enclosing solver, its local
solvers included, and each local solver too. Its tolerances, such as
:fit:key:`FTOL_REL`, are written in it. The seed, the kind of gradient and
the target loss belong to the enclosing block, the workers to the
``FITMODE`` block.

.. _nfp_choosing_annealing:

Annealing and ASA
~~~~~~~~~~~~~~~~~

The annealers (:fit:algo:`TADAH:ANNEAL`, :fit:algo:`TADAH:ANNEAL_PT`,
:fit:algo:`TADAH:ANNEAL_PA`) and :fit:algo:`ASA:ASA` accept a worse point from
time to time, so the solver can leave a local minimum. They suit a rugged loss
with several minima or failures, and a large budget:

.. toctree::
   :maxdepth: 1

   annealing
   asa

.. _nfp_choosing_gradients:

Gradient-based solvers
----------------------

A gradient-based solver follows the slope of the loss. It pays off for
a smooth loss, a start near the minimum and a cheap gradient.
:fit:algo:`DLIB:BFGS`, the recommended one, is a quasi-Newton solver that
keeps each fitted value between its bounds
(:ref:`nfp_example_gradient_observable`). :fit:key:`GRADIENT` decides what a
gradient costs:

- ``NUMERICAL``, the default without :fit:key:`PC_OBSERVABLE`, which needs no
  setting of the analytical gradient: finite differences, two evaluations per
  fitted value, or one with :fit:param:`PARAM.FD.diff_method` 1 (forward
  differences), so its gradient is cheap only for few fitted values;
- ``ANALYTICAL``, the default with :fit:key:`!PC_OBSERVABLE`: the
  derivative of the loss through the fit, one evaluation
  whatever the number of fitted values; it needs the settings that the
  :fit:key:`!GRADIENT` entry lists, and a derivative with respect to every
  fitted value;
- ``HYBRID``: the analytical derivative where one exists
  (:ref:`descriptor_analytical_derivatives`), finite differences for the
  other fitted values.

Near failed evaluations a gradient-based solver can end early: a finite
difference never mixes a usable loss with a failed one.
:fit:algo:`NLOPT:LD_LBFGS` also keeps to the bounds. An NLopt MLSL algorithm
ends on any error of a local solver, such as a failure of an
:fit:block:`INNER` :fit:algo:`!NLOPT:LD_LBFGS`,
:fit:algo:`NLOPT:LD_TNEWTON` form, :fit:algo:`NLOPT:LD_VAR1` or
:fit:algo:`NLOPT:LD_VAR2` next to failed evaluations.

With a :fit:key:`PC_LAMMPS` or :fit:key:`PC_FAILPROBE` line, every solver
:fit:topic:`runs without gradients <RULE.PC_LAMMPS_gradient_free>`: the
results of a LAMMPS script have no gradient. Such a configuration takes a
gradient-free solver; a gradient-based one, :fit:algo:`!DLIB:BFGS` included,
is refused.

.. _descriptor_analytical_derivatives:

Analytical derivatives of the descriptors
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The analytical gradient (``ANALYTICAL`` or ``HYBRID``) differentiates the
parameters of the descriptors below, in the energy and the force rows unless
the table says otherwise. A key of the fit, such as :ref:`LAMBDA`, has none.
:ref:`RCUT2B` and :ref:`RCUTMB` act through the cutoff function, and
``Cut_Dummy`` gives no derivative with respect to them.

.. list-table::
   :header-rows: 1
   :widths: 32 68

   * - Descriptor
     - Fitted values with an analytical derivative
   * - ``D2_Blip5``, ``D2_BP``, ``D2_Blip``
     - :ref:`CGRID2B`, :ref:`SGRID2B`, :ref:`RCUT2B`, :ref:`WATOM`
   * - ``D2_Knot5``
     - :ref:`CGRID2B`, :ref:`RCUT2B`, :ref:`WATOM`
   * - ``D2_LJ``, ``D2_MIE``, ``D2_ZBL``
     - :ref:`RCUT2B`, :ref:`WATOM`
   * - ``DESCRIPTOR`` blocks (``DM_Embed``)
     - the paths of their parameters (:ref:`dm_embed_parameters`), not
       :ref:`WATOM`
   * - ``DM_EAD``, ``DM_Blip``, ``DM_mRLR``, ``DM_mSQRT``
     - :ref:`CGRIDMB`, :ref:`SGRIDMB`, :ref:`RCUTMB`, :ref:`WATOM`, in
       the energy rows only
   * - ``DM_mBlip``
     - :ref:`CGRIDMB`, :ref:`SGRIDMB`, :ref:`RCUTMB`, :ref:`WATOM`,
       :ref:`CEMBFUNC`, :ref:`SEMBFUNC`
   * - ``DM_mBlipEnv``
     - those of ``DM_mBlip`` and :ref:`RCUTENV`
   * - ``DM_mJoin``
     - the paths of the parameters of its ``DM_Embed`` children
   * - ``D2_mJoin`` and every other descriptor
     - none

A fitted value has an analytical derivative only in the rows that
every descriptor that depends on it differentiates: one differentiated in
the energy rows alone has it only in a run without force rows
(:ref:`FORCE` false and no :fit:key:`PC_FRMSE <OBJECTIVE.PC_FRMSE>`). A flat
many-body key of a ``DM_mJoin``, such as :ref:`CGRIDMB`, indexes the joined
lists, which no child reads against its own grid, so it has none.

Both descriptors of a configuration usually depend on :ref:`WATOM`.
``DESCRIPTOR`` blocks, ``DM_REAM``, the ``DM_Poly`` descriptors,
``DM_mJoin`` and ``D2_mJoin`` depend on it and give no derivative with
respect to it, so a ``WATOM`` value that weighs their pairs has none,
whatever the other descriptor gives.

.. _nfp_choosing_step:

Choosing the first step
-----------------------

:fit:key:`SOLVER.STEP` sets the first step of the NLopt local solvers that
read one, as a fraction of the distance between the bounds of each fitted
value, in the coordinates of the solver. For a log-scaled fitted value
(:ref:`nfp_search_space_transforms`) a step multiplies the value by the ratio
of the bounds to the power of the fraction. :fit:algo:`NLOPT:LN_BOBYQA` takes
it as the radius of its first trust region, :fit:algo:`NLOPT:LN_SBPLX` as the
edges of its first simplex.

The recommended step follows from the trust in the start. A large step suits
a guess, as in :ref:`nfp_unit_2`. A small one suits a start that an earlier
run found, as in :ref:`nfp_unit_5` and :ref:`nfp_example_warm_start`. A
:fit:key:`!SOLVER.STEP` line that names a key of a :fit:key:`FIT <STAGE.FIT>`
line overrides the block-wide step for it.

:fit:algo:`!NLOPT:LN_BOBYQA` moves a start within one step of a bound by at
most half a step. With :fit:key:`!SOLVER.STEP` set,
:fit:algo:`!NLOPT:LN_SBPLX` and :fit:algo:`NLOPT:LN_NELDERMEAD` turn the first
step inward from a start within one step of the upper bound and not of the
lower one. For a solver that reads no :fit:key:`!SOLVER.STEP`, its entry in
:ref:`nfp_ref_optimisers` says what sets its first step.

.. _nfp_choosing_budget:

Choosing the budget
-------------------

:fit:key:`SOLVER.MAXEVAL` limits the evaluations of a solver,
finite-difference ones included. The budget follows from the number of
fitted values, *n*, and from what the solver spends before it
improves on the start:

- :fit:algo:`TADAH:GRID`: the start, then :fit:param:`GRID_POINTS` to the
  power *n*; a smaller budget stops the sweep in grid order.
- :fit:algo:`NLOPT:LN_BOBYQA`: 2\ *n* + 1 evaluations before its first model
  step, so a budget of several times that, fewer from a trusted start
  (:ref:`nfp_example_warm_start`).
- A gradient-based solver: the start and one gradient before its first step.
- A global solver: more than a local one, and more with each fitted value.
- An :fit:block:`EXPLORE` block and :fit:key:`N_STARTS <SOLVER.N_STARTS>`
  split a run into several solver starts, each with a budget of its own or a
  share of one
  (:ref:`nfp_optimizer_block_budgets`, which also covers the other stops).

The tutorial gives first budgets per fitted value for a local solver
(:ref:`nfp_unit_2`) and for an :fit:block:`!EXPLORE` block
(:ref:`nfp_unit_5`).
Whether a budget sufficed shows after the run (:ref:`nfp_output_judging`).
Solvers that draw random numbers are compared over a few seeds.
