.. _nfp_examples:

Examples
========

Each example applies one decision on the model or on the :term:`nested fit`
to the :ref:`Ta data <nfp_ta_data>` and explains the values it chooses. An
example builds on the units of the :ref:`tutorial <nfp_tutorial>` that it
names and needs a :ref:`Nested Fitting build <installation_nfp>`. The
:download:`files archive <../nfp-files.zip>` of the tutorial holds the files
of every example.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Starting points and restarts
----------------------------

:ref:`nfp_example_warm_start`
   A nested fit started at the best potential of an earlier one: for a
   problem changed a little, such as a finer model.
:ref:`nfp_example_multistart`
   One local :term:`solver` from several starts, sharing the budget in
   advance: for a loss with several minima and a start that is a guess.
:ref:`nfp_example_restart`
   New starts only once a local solver stagnates: for an unattended nested
   fit that may stop far above the lowest loss.

Global solvers
--------------

:ref:`nfp_example_gfs_descriptor`
   :fit:algo:`DLIB:GFS`, a global solver with no setting to tune: for a first
   nested fit without a trusted start.
:ref:`nfp_example_asa`
   Adaptive Simulated Annealing, serially and in batches: for a loss with
   jumps or many minima, and spare cores.
:ref:`nfp_example_anneal_pt_full`
   Parallel tempering on validation errors and crystal properties, with the
   error scales of the fit among the :term:`fitted values <fitted value>`:
   for a potential that has to meet both.

Loss and fit
------------

:ref:`nfp_example_failure_grading`
   A physical check that rejects unusable candidates, graded so that the
   solver tells a near miss from a far one: for a property that decides
   whether a potential is usable at all.
:ref:`nfp_example_pinned_coefficients`
   :term:`Linear parameters <linear parameter>` that no training data reach,
   set to chosen values: for a potential that may meet environments denser
   than its data.
:ref:`nfp_example_gradient_observable`
   A gradient-based refinement with a built-in observable in the loss: for a
   start close to a minimum and a smooth loss.

.. toctree::
   :maxdepth: 1
   :hidden:

   warm_start
   multistart
   restart
   gfs_descriptor
   asa
   anneal_pt_full
   failure_grading
   pinned_coefficients
   gradient_observable
