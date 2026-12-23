.. _nfp_example_gradient_observable:

Gradient Refinement with a Built-in Observable
==============================================

A gradient-based refinement suits a start close to a minimum and a smooth
loss whose every term has a derivative. This example refines the best point
of an earlier :term:`run` with the gradient-based :term:`solver`
:fit:algo:`DLIB:BFGS`, with the cohesive energy of the relaxed crystal in the
loss. It builds on :ref:`nfp_unit_2`; :ref:`nfp_choosing_gradients` covers
the choice of the solver and what a gradient costs.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

Here the start is the best point of an earlier run. The analytical
gradient costs one :term:`evaluation`, whatever the number of
:term:`fitted values <fitted value>`
(:ref:`nfp_choosing_gradients`). Every :term:`loss term` needs a
derivative: the energy and force metrics of this example have one, and so
does the cohesive energy of :fit:key:`PC_OBSERVABLE`
(:ref:`nfp_targets_observables`). The fit also has to do without the
stresses (`Variations`_).

With a guessed start, a global solver comes first
(:ref:`nfp_choosing_global`); with a property computed by LAMMPS, a
gradient-free local solver (:ref:`nfp_choosing_local`).

Files
-----

The example reuses the data blocks of :download:`Unit 2's configuration
<../files/tutorial/unit2/config.train>`. The datasets are
:download:`ta_md_train.tadahdb <../files/data/ta_md_train.tadahdb>`,
:download:`ta_strain_max20.tadahdb <../files/data/ta_strain_max20.tadahdb>`
and :download:`ta_md_val.tadahdb <../files/data/ta_md_val.tadahdb>` from
:ref:`the Ta data <nfp_ta_data>`.

The :term:`architecture` is that of Unit 2, at the best values of its
run:

:download:`ta.arch <../files/examples/gradient_observable/ta.arch>`:

.. literalinclude:: ../files/examples/gradient_observable/ta.arch
   :language: ini

The configuration gives ``STAGE1`` the settings of the analytical
gradient. Its ``STAGE2`` keeps the fitted values and :term:`bounds` of
Unit 2 and its energy and force terms, adds the cohesive energy and
replaces the solver:

:download:`config.train <../files/examples/gradient_observable/config.train>`:

.. literalinclude:: ../files/examples/gradient_observable/config.train
   :language: ini

Running the nested fit
----------------------

The command runs in ``examples/gradient_observable`` (:ref:`layout of the files
<nfp_tutorial_files>`):

.. code-block:: bash

   tadah train -c config.train

The run takes under a minute on one processor core.

Important lines
---------------

The fit leaves the stresses out:

.. literalinclude:: ../files/examples/gradient_observable/config.train
   :language: ini
   :start-at: # The analytical gradient does not
   :end-at: STRESS
   :dedent: 12

Unit 2 fits with ``FIT LAMBDA``, the evidence approximation. The analytical
gradient differentiates the normal equations at a fixed penalty, so
``STAGE1`` here sets a fixed :fit:key:`LAMBDA <OBJECTIVE.LAMBDA>` and solves
with :fit:algo:`TADAH:CHOLESKY`:

.. literalinclude:: ../files/examples/gradient_observable/config.train
   :language: ini
   :lines: 28,30-37
   :dedent: 8

The :fit:key:`GRADIENT` entry lists every setting the analytical
gradient needs, in both files.

The cohesive energy enters the loss through a built-in observable:

.. literalinclude:: ../files/examples/gradient_observable/config.train
   :language: ini
   :start-at: PC_OBSERVABLE cohesive_energy
   :end-at: --hotvar a0
   :dedent: 12

The pressure tolerance of :fit:key:`cohesive_energy`,
:fit:key:`--ptol <PC_OBSERVABLE.cohesive_energy.--ptol>`, keeps its default:
the residual pressure is then small, so the cohesive energy depends very
little on the lattice constant at which a relaxation starts.

The :fit:block:`SOLVER` block sets no :fit:key:`!GRADIENT`:

.. literalinclude:: ../files/examples/gradient_observable/config.train
   :language: ini
   :start-at: LIB      DLIB
   :end-at: MAXEVAL
   :dedent: 12

Its default is ``NUMERICAL``, but beside a :fit:key:`PC_OBSERVABLE` line
a gradient-based solver takes the analytical gradient
(:fit:topic:`RULE.PC_OBSERVABLE_GRAD_STRATEGY`). :fit:algo:`DLIB:BFGS`
draws no random numbers, so the run repeats without a seed.

The journal, ``train.log``, records the choice. At the first
evaluation, its gradient diagnostic counts the fitted values with an
analytical derivative: all three.

.. output: gradient_observable train.log

.. code-block:: text

   Library / algo        : DLIB / BFGS
   Fitted values         : 3
   GRADIENT              : ANALYTICAL (resolved for PC_OBSERVABLE)
   ...
   INFO      Gradient diagnostic (first evaluation): GRADIENT ANALYTICAL |
       fitted values 3 | analytical 3 | finite differences 0

Expected result
---------------

:download:`expected.csv <../files/examples/gradient_observable/expected.csv>`:

.. csv-table::
   :file: ../files/examples/gradient_observable/expected.csv
   :header-rows: 1
   :widths: 60 40

The best loss is 20.17. The density cutoff ends on its lower bound,
4.0 Å, which the journal lists (:ref:`nfp_search_space_bounds`); the two
other fitted values end away from their bounds. Stopping
tolerances can stop the solver before :fit:key:`SOLVER.MAXEVAL`. Here
the change of the loss from one iteration to the next falls below
:fit:key:`FTOL_ABS`, at its default, and the journal records that stop:

.. output: gradient_observable train.log

.. code-block:: text

   Solver status           : DLIB:BFGS: FTOL_ABS reached

The iteration at which the change falls below :fit:key:`!FTOL_ABS`, and
with it the count of evaluations, depends on the rounding of the build: the
status is the same. The journal's stop line counts each analytical gradient
as an evaluation, as :fit:key:`!MAXEVAL` does; ``Total evaluations`` counts
the losses alone.

The header of ``pot_nfp.tadah`` lists every loss term with its value and
loss, the cohesive energy included (:ref:`nfp_output_best`).
``stage2_outvar.tadah`` holds the cohesive energy of every evaluation.

As in :ref:`nfp_unit_2`, the best potential has no repulsive core: two
isolated atoms 0.1 Å apart have an energy of -1.0 eV.

How the values were chosen
--------------------------

The start is the best point of Unit 2: a refinement starts where an earlier
run ended. The bounds are those of Unit 2, set by the physics of the
descriptors (:ref:`nfp_search_space_bounds`). They are not narrowed
around the start: the best ``ETA`` of the density lies a factor of 2.2
below the starting point.

The error scales and the loss-term weights of the energy and force metrics
are those of Unit 2. The cohesive energy is a target here, not only a guard
against a broken crystal: its loss-term weight comes from the accuracy of
the energies, in eV/atom, by the rule of :ref:`nfp_targets_losses`. The DFT value
(:ref:`nfp_ta_reference`) is the target, and its lattice constant the
start of the first relaxation.

The penalty is small and positive: some embedding functions see no density
in the training data, so without a penalty the normal equations of the start
have no unique solution.

The budget leaves room for the gradients and for the loss evaluations of
each line search.

Variations
----------

:fit:key:`GRADIENT` ``HYBRID`` gives the same run here, because
the descriptors differentiate every fitted value. It matters when a
fitted value has no analytical derivative, as :ref:`LAMBDA` has none
when ``STAGE2`` fits it: ``HYBRID`` takes finite differences for that
value alone (:ref:`nfp_choosing_gradients`).

Keeping the stresses, with :ref:`STRESS <stress>` true and a
:fit:key:`PC_SRMSE_GPA` term, needs ``HYBRID`` here: every gradient comes
from finite differences, two loss evaluations per fitted value. The
fit then uses the stresses of the data, at the cost of a dearer gradient.

:fit:algo:`NLOPT:LN_BOBYQA` refines the same start without gradients, with
or without the stresses (:ref:`nfp_choosing_local`).

The cohesive energy can also come from a LAMMPS script, as in
:ref:`nfp_unit_4`, with a gradient-free solver in place of
:fit:algo:`DLIB:BFGS`: a :fit:key:`PC_LAMMPS` line gives no gradient
(:fit:topic:`RULE.PC_LAMMPS_gradient_free`).
