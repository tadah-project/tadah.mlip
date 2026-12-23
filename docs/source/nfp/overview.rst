.. _nested_fitting:

Overview
========

Nested fitting chooses the
:term:`nonlinear parameters <nonlinear parameter>` of a potential, such
as its cutoffs, which a fit does not determine. This page explains how
it works, when it pays off, its configuration and the build it needs; it
assumes the fit of ``tadah train`` (:ref:`training`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

How nested fitting works
------------------------

A fit determines the :term:`linear parameters <linear parameter>` of a
potential from the training data for fixed nonlinear parameters: the
cutoffs, the descriptor widths and the others. Nested fitting puts that
fit inside a fit of the nonlinear parameters: it is the strategy ``NFP``
of ``tadah train``, a :term:`nested fit` (:ref:`fitmode_strategy`).

The fit is ``STAGE1``, the fit of a :term:`plain fit`: for one set of
values of the nonlinear parameters, regression determines the linear
parameters (:ref:`training_plain_fit`). No fit takes anything from an
earlier one: a ``FIT LAMBDA`` fit starts its evidence approximation from
the :fit:key:`ALPHA <OBJECTIVE.ALPHA>` and
:fit:key:`BETA <OBJECTIVE.BETA>` of ``STAGE1`` every time. ``STAGE2`` is
the fit around ``STAGE1``, run by a :term:`solver`. The solver proposes
values for the :term:`fitted values <fitted value>`, which the
:fit:key:`FIT` lines of ``STAGE2`` name, each with its :term:`bounds`
(:ref:`nfp_search_space`).

For each :term:`candidate`, one set of these values, the run as a rule
trains a potential and computes its loss: one :term:`evaluation`. The
loss is one number made of :term:`loss terms <loss term>`. Each loss term
measures validation errors, a result of a LAMMPS script
(:fit:key:`PC_LAMMPS`) or an observable that ``tadah`` computes itself
(:fit:key:`PC_OBSERVABLE`). :ref:`nfp_targets` describes the loss terms.
Most solvers use the losses so far to propose the next values; a grid or
random algorithm proposes them in a fixed order or at random
(:ref:`nfp_choosing`). The run keeps the potential with the smallest
loss, the :term:`best potential`.

.. figure:: ../images/nested_fitting.jpg
   :alt: A loop of descriptors, design matrix, regression and evaluation
         of the targets, driven by a solver that updates the fitted
         values, inside the workflow from DFT data to MD.
   :align: center
   :target: ../_images/nested_fitting.jpg

   Nested fitting in the workflow of a potential. The loop repeats the fit
   (descriptors, design matrix, regression) and the evaluation of the
   targets for each set of fitted values. The figure's HPs are the
   nonlinear parameters and settings that the nested fit fits, and its
   PCs (performance constraints) are the loss terms. The solver, here
   :fit:algo:`DLIB:GFS` (MaxLIPO+TR), proposes each set. The solver ends
   at one of its stops, such as a number of evaluations
   (:ref:`nfp_optimizer_block_budgets`); :fit:algo:`!DLIB:GFS` has no
   convergence test.

When to use it
--------------

Nested fitting suits a potential whose quality depends on several
nonlinear parameters that interact, such as the cutoffs and the width of
a many-body density. The solver tries combinations that a scan by hand
would leave out, and the journal of the run records how the values were
chosen.

It also suits a potential that has to reproduce properties the training
data do not hold directly, such as elastic constants or a vacancy
formation energy. A LAMMPS script computes such a property for each
trained potential, and its deviation from a reference value becomes a
loss term (:ref:`nfp_targets_scripts`; worked in :ref:`nfp_unit_4`).

Each evaluation costs one fit and the computation of its loss terms, such
as a prediction of the validation data or a LAMMPS run, and a nested fit
needs many evaluations. A nested fit cannot make up for training data
that miss the structures of interest. Its result also depends on the loss
terms and on the bounds of the fitted values.

.. _nfp_overview_loss_data:

Data read by the loss
---------------------

Every dataset that a loss term reads is part of the fitting: the nested
fit chooses the fitted values that make the potential good on it. A
nested fit that tries many candidates can fit the validation data, as a
fit can fit its training data.

The validation errors of the best potential are therefore no independent
measure of its accuracy. That measure comes from a test set that no loss
term reads, predicted with the best potential after the run
(:ref:`prediction`). :ref:`nfp_unit_3` tests the best potential on such
data.

.. _nfp_configuration:

The configuration
-----------------

A nested fit runs one :term:`training configuration`, whose ``FITMODE``
block has the line ``STRATEGY NFP`` (:ref:`fitmode`). Beside its
:term:`architecture`, the files of this chapter give it two
:term:`data blocks <data block>`: the :term:`training data` of
``STAGE1`` and the :term:`validation data` of ``STAGE2``
(:ref:`fit_data`). ``STAGE1`` states the settings of each fit that
differ from their defaults, as in a plain fit; ``STAGE2`` holds:

:fit:key:`FIT <STAGE.FIT>` lines
   The fitted values, each with its bounds, at least one
   (:ref:`nfp_search_space`).
:fit:block:`OBJECTIVE` block
   The loss terms and their settings (:ref:`nfp_targets`); without one,
   ``STAGE2`` scores the validation error of each quantity that
   ``STAGE1`` fits.
:fit:block:`SOLVER` block
   The solver and its stops (:ref:`nfp_optimizer_block`); without one,
   :fit:algo:`NLOPT:LN_BOBYQA`.

Its lines follow the format of every configuration (:ref:`config_file`),
and the numbers and words that the keys of ``STAGE2`` take are read as
:fit:topic:`READING` gives. The :ref:`nfp_quickstart` shows such a
configuration. ``tadah train --dry-run`` checks it before a run
(:ref:`training_dry_run`), and the command-line options are listed in the
:ref:`command reference <cli_train>`.

What a run produces
-------------------

A run writes the best potential to ``pot_nfp.tadah``; ``tadah predict``
(:ref:`prediction`) and LAMMPS (:ref:`lammps_usage`) use it as any other
potential. The journal, ``train.log``, and the history files record the run
and its evaluations.
:ref:`nfp_output` describes every file and how a run ends.

Requirements
------------

A nested fit runs only in a Tadah! build with Nested Fitting, which
needs a LAMMPS library (:ref:`installation_nfp`).

The :ref:`nfp_quickstart` runs a first nested fit.
