.. _nfp_targets:

Targets and Losses
==================

This guide shows how to choose what a :term:`nested fit` scores. It covers
the validation data, the targets and weights of the loss terms, the loss
function, properties from LAMMPS or ``tadah`` itself, and failed
evaluations. It builds on the :ref:`nfp_quickstart`; :ref:`fit_objective`
describes what each fit inside the nested fit minimises.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_targets_mean:

How the loss is computed
------------------------

Each :term:`evaluation` trains one potential and scores it with the
:term:`loss terms <loss term>` of the :fit:block:`OBJECTIVE` block of
``STAGE2``. A term is its
:term:`weight <loss-term weight>` times the loss function of a measured value
and its target. Each validation metric gives one term, whatever the number of
its lines; each :fit:key:`--varloss` one, and each :fit:key:`PC_OBSERVABLE`
line one.

The loss of the evaluation is the mean of its terms; a term of weight 0 adds
nothing but still counts in the mean. Scaling every weight by one positive
factor scales every usable loss and keeps their order; a setting in loss units,
such as :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>`, needs the same factor. Losses of
objectives with different terms cannot be compared. ``stage2_loss.tadah``
holds every term of every evaluation and the loss of the evaluation
(:ref:`nfp_output_histories`).

The block holds the loss terms with their settings. Each of
:fit:key:`LOSS <OBJECTIVE.LOSS>`, :fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>`
and :fit:key:`PC_SCRIPT_TIMEOUT <OBJECTIVE.PC_SCRIPT_TIMEOUT>` is given
once in the block and holds for every line of it, wherever it stands. A
line that needs another value gives its own: a :fit:key:`!--varloss` term
or a :fit:key:`!PC_OBSERVABLE` line its loss function, a
:fit:key:`PC_LAMMPS` line :fit:key:`--failscore <PC_LAMMPS.--failscore>`
and :fit:key:`--maxtime <PC_LAMMPS.--maxtime>`.

.. _nfp_targets_validation:

Choosing validation data
------------------------

The :term:`validation data` are the data blocks of the ``VALIDATION``
line of ``STAGE2`` (:ref:`fit_data_roles`; data format in
:ref:`dataset`). They are never fitted, but they decide which potential is
best and so take part in the fitting; a test set that no loss term reads
measures the best potential (:ref:`nfp_overview_loss_data`).

The recommended validation data are structures that the training data do
not contain, from the conditions the potential is meant for. One dataset
per kind of structure is the recommended layout, as in Unit 3's
:download:`config.train <files/tutorial/unit3/config.train>`:

.. literalinclude:: files/tutorial/unit3/config.train
   :language: ini
   :lines: 14-22
   :dedent: 4

``stage2_stats.tadah`` reports each metric for every dataset
(:ref:`nfp_output_histories`), and per-dataset targets can weigh them
(:ref:`nfp_targets_datasets`). A metric line without an index
list scores the mean of the per-dataset values, so a small dataset counts as
much as a large one: structures that belong together go into one file.
The run predicts the forces of the validation data whenever the block
has a :fit:key:`PC_FRMSE` line, and their stresses whenever it has a
:fit:key:`PC_SRMSE_GPA` line, whatever ``FORCE`` and ``STRESS`` say for
the fit of ``STAGE1``.

.. _nfp_targets_losses:

Choosing loss terms
-------------------

The recommended target of an error metric is 0. Under the default loss
function :fit:key:`L2`, its weight is :math:`1/a^2`, where :math:`a` is the
accuracy chosen for that quantity, a fixed number of the block. The term
is then the squared ratio of the error to the accuracy: a term of 1 is an error
equal to it, and terms of different units can be compared. The same rule sets
the weight of a property: the target is the reference value, such as a DFT
value (:ref:`nfp_ta_reference`), and :math:`a` is in the unit of the property.
The terms compete: a larger weight for one lowers its error at the cost of the
others.

The recommended metrics are :fit:key:`PC_ERMSE`, :fit:key:`PC_FRMSE` and
:fit:key:`PC_SRMSE_GPA`, one for each quantity of the fit. They measure
the energy per atom in meV/atom, the force components in eV/Å and the
stress tensors in GPa. These are the units of the
:term:`error scales <error scale>` of the training configuration (under
the default :ref:`ENORM`), and the error scale of each quantity, or its
default, is the usual accuracy. Unit 2 takes them as its accuracies:

.. literalinclude:: files/tutorial/unit2/config.train
   :language: ini
   :start-at: PC_ERMSE
   :end-at: PC_SRMSE_GPA
   :dedent: 12

Only these three metrics take per-dataset targets. :fit:key:`PC_EMAE` is less
sensitive to a few large energy errors. :fit:key:`PC_ErRMSE` measures energy
errors relative to the energies. :fit:key:`PC_ERSQ` scores how much of the
spread of the energies the potential reproduces (:ref:`nfp_ref_pc_options`).

.. _nfp_targets_datasets:

Per-dataset targets
~~~~~~~~~~~~~~~~~~~

When the validation datasets deserve different accuracies, an index list
gives each one its own target and weight; the indices count the dataset
files of the :ref:`DBFILE <dbfile>` lines in order, from 1. Unit 3 sets a
coarser energy accuracy for the compressed crystals than for the others:

.. literalinclude:: files/tutorial/unit3/config.train
   :language: ini
   :start-at: PC_ERMSE
   :end-at: PC_ERMSE   (3)
   :dedent: 12

Every dataset then needs a target and a weight, 0 for one without the
quantity, and the term is the mean of the losses of the datasets. Under
:fit:key:`!L2` this mean penalises one poor dataset more than the loss of
the mean error does, so a good average cannot hide it.

.. _nfp_targets_function:

Choosing the loss function
--------------------------

:fit:key:`LOSS <OBJECTIVE.LOSS>` sets the loss function. The default,
:fit:key:`L2`, is the recommended choice: it is smooth, which suits the local
:term:`solvers <solver>`, and it gives the accuracy rule above. The
:fit:key:`!LOSS <OBJECTIVE.LOSS>` line of the :fit:block:`OBJECTIVE` block
sets the function of every term (:ref:`nfp_targets_mean`).

Other functions suit terms far from their targets for most
:term:`candidates <candidate>`: under :fit:key:`!L2` the squared
differences would decide the mean. :fit:key:`HUBER`, :fit:key:`L1` and
:fit:key:`LOG_COSH` grow linearly for large differences. :fit:key:`TUKEY`
is bounded by the weight of its term, so a term far off stops steering the
solver. :fit:key:`MAPE` divides by the target, for properties of different
units. :fit:key:`RMSLE` compares logarithms, for positive values that span
orders of magnitude.

The accuracy rule holds for :fit:key:`!L2` only; the parameters of
:fit:key:`!HUBER` and :fit:key:`!TUKEY` are in the unit of the difference. A
:fit:key:`--varloss` term and a :fit:key:`!PC_OBSERVABLE` line can name their
own function, for example one that limits large differences of a single
property while the metrics stay under :fit:key:`!L2`.

.. _nfp_targets_scripts:

Properties from LAMMPS
----------------------

A :fit:key:`PC_LAMMPS` line adds properties that the validation data do
not hold, such as the cohesive energy, lattice constant, vacancy formation
energy and elastic constants of :ref:`nfp_unit_4`. Each evaluation runs
its LAMMPS script with the candidate potential and reads equal-style
variables of the script: a :fit:key:`--varloss` adds a term, a
:fit:key:`--outvar` only records a value. :fit:topic:`LAMMPS_SCRIPT`
describes what a script provides, and :ref:`nfp_ref_pc_options` lists the
options of the line.

.. literalinclude:: files/tutorial/unit4/config.train
   :language: ini
   :lines: 60,78-80
   :dedent: 12

A :fit:key:`--hotvar <PC_LAMMPS.--hotvar>` value, here the relaxed lattice
constant, passes to the next evaluation as its start and to the other scripts
that read it. A value outside its range fails the evaluation, so the range also
checks the candidate. :fit:key:`PC_SCRIPT_TIMEOUT <OBJECTIVE.PC_SCRIPT_TIMEOUT>`
limits the wall-clock time of each section, up to and after each ``clear``, of
the scripts of every line of the :fit:block:`OBJECTIVE` block
(:ref:`nfp_targets_mean`); a section that reaches it fails the evaluation.

LAMMPS results have no gradient: a nested fit with a :fit:key:`!PC_LAMMPS`
or :fit:key:`PC_FAILPROBE` line takes a gradient-free solver
(:fit:topic:`RULE.PC_LAMMPS_gradient_free`). Unit 4 uses
:fit:algo:`NLOPT:LN_BOBYQA`, and :ref:`nfp_choosing` gives the alternatives.

.. _nfp_targets_observables:

Built-in observables
--------------------

A :fit:key:`PC_OBSERVABLE` line adds a property that ``tadah`` computes
itself, without LAMMPS. The one kind, :fit:key:`cohesive_energy`, is the
cohesive energy of a body-centred cubic (bcc) crystal of one element,
relaxed at zero pressure. The term has an analytical gradient, so a
gradient-based solver such as :fit:algo:`DLIB:BFGS` can refine the fitted
values with it (:ref:`nfp_example_gradient_observable`). The default
analytical gradient needs the settings that :fit:key:`GRADIENT` lists,
such as ``STRESS false``, a fixed :ref:`LAMBDA` and no
:fit:key:`PC_SRMSE_GPA` line (:ref:`nfp_choosing_gradients`).

:fit:key:`!PC_OBSERVABLE` is the choice for the cohesive energy of a
one-element bcc crystal under a gradient-based solver; :fit:key:`PC_LAMMPS`
covers every other property. An :fit:block:`OBJECTIVE` block holds
:fit:key:`!PC_OBSERVABLE` lines or :fit:key:`!PC_LAMMPS` and
:fit:key:`PC_FAILPROBE` lines, not both
(:fit:topic:`RULE.PC_OBSERVABLE_excludes_PC_LAMMPS`).

.. _nfp_targets_failures:

Failed evaluations
------------------

An evaluation fails when it gives no usable loss. For example, a script
fails or reaches its time limit, a :fit:key:`--hotvar <PC_LAMMPS.--hotvar>`
value leaves its range, a :fit:key:`--failvar` value is above 0, or the loss is
not finite. A fit of ``STAGE1`` that fails for a candidate fails its
evaluation too, while a setting of ``STAGE1`` that every fit refuses stops
the run before its first evaluation (:ref:`training_dry_run`).

The loss of a failed evaluation is :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>`, and it
never becomes the best potential; a loss at or above 0.999 times
:fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>` counts as a failure too. A value well
above the losses of useful candidates is recommended, as in
:ref:`nfp_example_failure_grading`: one that is too low turns poor but usable
candidates into failures. Unset, it is the largest
floating-point number, and the records show losses of that size.

:fit:key:`FAILSCORE_GRADING` ``ON`` gives a failed evaluation a loss
slightly below :fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>` that grows with the size
of the failure, such as the distance of a
:fit:key:`!--hotvar <PC_LAMMPS.--hotvar>` value from its range. A solver
then finds a slope towards candidates that do not fail, instead of a flat
plateau; it suits a nested fit in which failures are frequent. A
:fit:key:`PC_FAILPROBE` script starts before the other scripts and checks the
candidate: a probe value above
:fit:key:`--gate` fails the evaluation, and its scripts that have not
started do not run. :ref:`nfp_example_failure_grading` combines both:

.. literalinclude:: files/examples/failure_grading/config.train
   :language: ini
   :start-at: FAILSCORE_GRADING ON
   :end-at: --s0
   :dedent: 12

.. _nfp_targets_rejection:

Rejecting candidates early
~~~~~~~~~~~~~~~~~~~~~~~~~~

A :fit:key:`--skip-above` cap on a metric line, in the unit of the metric,
rejects a candidate whose metric exceeds it: the candidate skips its
:fit:key:`PC_LAMMPS` and :fit:key:`PC_OBSERVABLE` terms and fails. A cap
saves the property scripts of candidates that are poor already on the
validation data. An absolute cap is the recommended form, because
:fit:key:`--skip-rel` compares with the smallest value of the metric so
far: two evaluations of one point can then score differently.
:fit:key:`PC_ERSQ` takes neither option. ``DIAGNOSTICS`` of the journal
counts every rejection (:ref:`nfp_output_histories`).
