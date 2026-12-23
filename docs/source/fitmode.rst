.. _fitmode:

The FITMODE Block
=================

This page shows how the ``FITMODE`` block of a training configuration says
how a fit gives the parameters of a potential their values: its
:term:`strategy` and :term:`stages <stage>`, what a stage fits and what it
holds fixed, its settings and their defaults, and the start report that
shows them. It assumes :ref:`training_page`; :ref:`fitmode_keys` gives
every key of the block.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _fitmode_strategy:

Strategy and stages
-------------------

The :fit:key:`STRATEGY <FITMODE.STRATEGY>` line of the block names one
arrangement of stages:

- :fit:key:`SINGLE <STRATEGY.SINGLE>`, the default, a :term:`plain fit`:
  ``STAGE1`` fits the :term:`linear parameters <linear parameter>` of the
  model to the :term:`training data` with a closed-form algorithm;
- :fit:key:`NFP <STRATEGY.NFP>`, a :term:`nested fit`: ``STAGE2`` fits the
  values that its ``FIT`` lines name, and each of its :term:`evaluations
  <evaluation>` runs ``STAGE1`` (:ref:`nested_fitting`).

A stage is a block ``STAGE<n>`` … ``ENDSTAGE<n>`` (:fit:block:`STAGE`):
what it fits and holds fixed, the :term:`data blocks <data block>` it
reads (:ref:`fit_data`),
and its :fit:block:`OBJECTIVE` and :fit:block:`SOLVER` blocks. A stage
that the strategy does not have, such as ``STAGE2`` in a plain fit, is
refused. The ``DATA`` blocks stand directly in ``FITMODE``, beside the
stages.

A plain fit is the recommended start: a nested fit costs one fit for each
evaluation, and pays off for settings that a fit does not determine
(:ref:`nested_fitting`). A stage block is written only to change what the
stage does by default (:ref:`fitmode_defaults`). The shortest plain fit is
one data block, here the lines of the ``FITMODE`` block of the Quick Start
without its stage:

.. literalinclude:: quickstart/config.train
   :language: ini
   :lines: 36-39,46

.. _fitmode_fit_fix:

What a stage fits
-----------------

A parameter of the architecture and a setting of the block keep the value
of their line, or their default, unless a ``FIT`` line
(:fit:key:`FIT <STAGE.FIT>`) of a stage names them:

- ``FIT LINEAR``: the linear parameters (:ref:`WEIGHTS`) that no ``FIX``
  line holds. ``STAGE1`` fits them without the line too;
- ``FIT LAMBDA``: the :fit:key:`LAMBDA <OBJECTIVE.LAMBDA>` of the stage,
  by the evidence approximation or by cross-validation
  (:ref:`fit_objective`), with the algorithm
  :fit:algo:`TADAH:SVD_EVIDENCE`, which the line selects;
- ``FIT`` with a key and :term:`bounds`, such as ``FIT RCUT2B (1) 4.0
  6.5``: values of the architecture, or a setting of another stage or of a
  data block, which ``STAGE2`` of a nested fit fits between the bounds
  (:ref:`nfp_search_space`). ``STAGE1`` refuses such a line.

The start report gives each parameter its class: the parameters of
``WEIGHTS`` are linear, and every other parameter, such as a cutoff, is a
:term:`nonlinear parameter`.

A ``FIX`` line (:fit:key:`FIX <STAGE.FIX>`) holds linear parameters at
given values, ``FIX WEIGHTS (1-3) 0.1 0.2 0.3``, and the fit solves the
others. Without values, ``FIX WEIGHTS`` holds the linear parameters of the
potential that the configuration includes (:ref:`retrain_from_potential`),
and ``FIX LINEAR`` holds every one of them, so that the stage fits none.
:ref:`nfp_search_space_coefficients` fits a held linear parameter in a
nested fit.

.. _fitmode_settings:

Settings
--------

Every key of the block but ``STRATEGY`` and the lines of a stage is a
setting, and the place where it stands is its kind:

- a :term:`run setting <setting>` stands directly in ``FITMODE`` and holds
  for the whole run, such as :fit:key:`VERBOSE <FITMODE.VERBOSE>` or
  :fit:key:`OUTFILE <FITMODE.OUTFILE>`;
- a :term:`data setting <setting>` stands in a ``DATA`` block and holds
  for its datasets (:ref:`fit_data`);
- an objective setting stands in the ``OBJECTIVE`` block of a stage, such
  as an error scale or ``LAMBDA`` (:ref:`fit_objective`);
- a solver setting stands in the ``SOLVER`` block of a stage: the
  algorithm, ``LIB`` and ``ALGO``, and the settings it reads, such as
  :fit:key:`RANK_TOL <SOLVER.RANK_TOL>` (those of an iterative algorithm:
  :ref:`nfp_optimizer_block`).

The options ``-o`` and ``-v`` of the command take the place of the lines
``OUTFILE`` and ``VERBOSE`` (:ref:`cli_train`). Six run settings set the
output files of the evaluations of a nested fit, such as
:fit:key:`DUMP <FITMODE.DUMP>`. A stage may give one of them a line of its
own, or ``DUMP NONE`` for the default; a line of one where no stage makes
evaluations is refused (:ref:`nfp_output_files`).

.. _fitmode_defaults:

Defaults
--------

Every key has its default, whether its block is written or not: a written
``OBJECTIVE`` or ``SOLVER`` block changes the keys it holds and no other.
The Quick Start writes the two objective settings of its fit that are not
at their default:

.. literalinclude:: quickstart/config.train
   :language: ini
   :lines: 40-45
   :dedent: 4

The other settings of its stage keep their defaults, such as the error
scale of the energies, 1 meV/atom, and the algorithm :fit:algo:`TADAH:SVD`.
A configuration that states only what differs from the defaults is the
recommended form: the start report shows every other value.

Some defaults are sets, which hold until the block states one member: the
loss terms of ``STAGE2`` of a nested fit hold while its ``OBJECTIVE``
block has no line of a loss term, and the algorithm of a stage while its
``SOLVER`` block has no ``LIB`` and ``ALGO`` lines (:ref:`cli_train`).

.. _fitmode_start_report:

The start report
----------------

``tadah train`` prints the start report before its first stage, and
``--dry-run`` prints it alone (:ref:`training_dry_run`). It shows the
values of the run, in this order:

#. the file of ``-c``, the strategy and the potential that the
   configuration includes;
#. each data block: its files, the structures that its filters keep, the
   stages that read it and every line of the block;
#. the transforms of the data (:ref:`load_transforms`);
#. the parameters: for ``WEIGHTS`` and each key of the architecture that
   holds parameters, the number of its values, its class and, for each
   stage, whether the stage fits it or holds it fixed;
#. each stage, with every setting that it reads;
#. the design matrix of the fit of stage 1: its rows of each kind, its
   columns and the memory of the matrix and of the copy that the fit
   keeps; in a nested fit, those of one evaluation, which every evaluation
   that runs at the same time holds;
#. the run settings, then the warnings and hints of the run.

Each value carries its source in brackets: ``[line 13]`` for a line of the
file of ``-c``, ``[line 4 of ta.arch]`` for a line of a file that it
includes, ``[pot.tadah]`` for a line of an included potential,
``[default]``, ``[implied by FIT LAMBDA]`` or ``[option -o]``. A setting
that the run does not read is left out, such as ``FSIGMA`` under
``FORCE false``. The :ref:`training record <training_record>` of the
potential holds the block as the run resolved it.
