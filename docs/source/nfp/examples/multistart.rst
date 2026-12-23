.. _nfp_example_multistart:

A Local Solver from Several Starts
==================================

Several starts suit a local :term:`solver` on a loss with several minima
and a start that is a guess: the same solver runs from each start, with the
budget shared among them in advance. This example runs a local solver once
from the :term:`training configuration` and then from six starts, with the
same budget, and compares the results. Five of the six starts are spread
between the :term:`bounds` of the :term:`fitted values <fitted value>`. It
uses the training configuration of :ref:`nfp_unit_2`;
:ref:`nfp_optimizer_block` covers the starts, starting points and budgets
it uses, and :ref:`nfp_example_restart` the alternative of restarts.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_example_multistart_minima:

When several starts help
------------------------

The loss of this example has several minima, along :ref:`RCUT2B` and the
density cutoff; they belong to the model on these data, not to the solver. A
global solver is the alternative (:ref:`nfp_choosing_global`).

Files
-----

The example reuses :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`.

:download:`single.train <../files/examples/multistart/single.train>` runs
:fit:algo:`NLOPT:LN_BOBYQA` once from the training configuration:

.. literalinclude:: ../files/examples/multistart/single.train
   :language: ini

:download:`multistart.train <../files/examples/multistart/multistart.train>` runs
the same solver, with the same bounds and :term:`loss terms <loss term>`, from
six starts:

.. literalinclude:: ../files/examples/multistart/multistart.train
   :language: ini

Running the nested fits
-----------------------

The commands run in ``examples/multistart`` (:ref:`layout of the files
<nfp_tutorial_files>`). ``single.train`` runs first:

.. code-block:: bash

   tadah train -c single.train

The second run follows it in the same directory
(:ref:`nfp_tutorial_files`); the next section quotes the journal of
``single.train``:

.. code-block:: bash

   tadah train -c multistart.train

The two runs take about five minutes in all on one processor core.

Expected result
---------------

:download:`expected.csv <../files/examples/multistart/expected.csv>`:

.. csv-table::
   :file: ../files/examples/multistart/expected.csv
   :header-rows: 1
   :widths: 60 40

``single.train`` ends at a best loss of 22.46, with :ref:`RCUT2B` on its
upper bound, 7.5 Å, and a density cutoff of 4.74 Å. The six starts of
``multistart.train`` end lower, at 22.42, with :ref:`RCUT2B` 6.55 Å and the
same density cutoff. The solver of ``single.train`` stops before its budget
is spent; the six starts spend all 300 calls. A call for a point evaluated
before takes no evaluation (:ref:`nfp_optimizer_block_budgets`), so the run can
make a few evaluations fewer than 300. The journal of ``single.train`` gives
the status:

.. output: multistart,multistart_short train.log search=single.train
.. code-block:: text

   -- RESULT --------------------------------------------------------------
     Solver status           : STOPPED -- NLopt ended its run itself (nlopt
         roundoff-limited); the best evaluation so far is kept

The evaluation at which round-off stops the solver, and with it the count of
evaluations, depends on the rounding of the build: the status is the same.
How many calls of ``multistart.train`` repeat a point depends on that rounding
too.

Start 1 begins at the training configuration, the start of ``single.train``, so
its 50 calls are the first 50 of ``single.train``. Starts 2 and 3 end
in the same minimum, on the upper bound of :ref:`RCUT2B`. Starts 4 and 5 end
in a lower one, at an :ref:`RCUT2B` of 6.55 Å, the best of the run. Start 6
ends in a third, at a density cutoff of 5.27 Å and a loss of 23.47.

Here the training configuration leads the local solver to a minimum on a
bound, and two of the drawn starts reach a lower minimum between the bounds:
the six starts protect the run against that start.

The best :ref:`RCUT2B` of ``single.train`` lies on its upper bound, which its
journal notes:

.. output: multistart,multistart_short train.log search=single.train tol=best_rcut2b
.. code-block:: text

   dim                     side  value         bound         gap/width  since eval
   RCUT2B                  HI    7.5000e+00    7.5000e+00    0.00e+00   9
   (advisory: a best that rides a bound suggests bound pressure; a wider bound on
    that side and a rerun with INIT METHOD WARM test it; the run never changes
    bounds by itself)

``stage2_loss.tadah`` and ``stage2_params.tadah`` hold the starts one after the
other. The standard output and the journal give the evaluations of each start
and whether it improved the best loss of the run:

.. output: multistart train.log search=multistart.train tol=best_loss
.. code-block:: text

   INFO      N_STARTS start 4/6 done: 50 evaluation(s) consumed, improved global
       best 2.2456e+01 -> 2.2417e+01
   ...
   INFO      N_STARTS start 5/6 done: 50 evaluation(s) consumed, improved global
       best 2.2417e+01 -> 2.2417e+01

Start 5 improves on start 4 in the same minimum, by less than the printed
digits.

As in :ref:`nfp_unit_2`, the best potential of ``multistart.train`` has no
repulsive core: two isolated atoms 0.1 Å apart have an energy of 3.2 eV.

How the values were chosen
--------------------------

The bounds of :ref:`RCUT2B` and of the density cutoff are those of
:ref:`nfp_unit_2`, for the reasons the comments give. ``STAGE2`` does not fit
the ``ETA`` of the density. Every start is drawn from the whole range between
the bounds. At the ``ETA`` of the training configuration, 0.2 Å⁻², the
densities of the data stay on the embedding blips for every density cutoff
between its bounds. With ``ETA`` fitted as well, a drawn start can put the
densities beyond every blip, where the many-body term contributes nothing.

The :fit:block:`INIT` block gives the six starting points:

.. literalinclude:: ../files/examples/multistart/multistart.train
   :language: ini
   :lines: 51,56-57
   :dedent: 16

- :fit:key:`CONFIG <METHOD.CONFIG>` comes first, so start 1 is the start of
  ``single.train``.
- :fit:key:`LHS <METHOD.LHS>` 5 draws five more points between the bounds
  (:ref:`nfp_optimizer_block_initialisation`). With the
  :fit:key:`!CONFIG <METHOD.CONFIG>` point they make six starts of 50 in the
  budget of 300.
- :fit:key:`SEED <INIT.SEED>` in the :fit:block:`!INIT` block fixes the drawn
  points, so every run starts from the same six
  (:ref:`nfp_optimizer_block_threads`). :fit:algo:`NLOPT:LN_BOBYQA` draws no
  random numbers, so the drawn points are the only random part of the run.

The :fit:block:`SOLVER` block, with
:fit:key:`N_STARTS <SOLVER.N_STARTS>`, runs the local solver from each
point:

.. literalinclude:: ../files/examples/multistart/multistart.train
   :language: ini
   :lines: 60-61,66
   :dedent: 12

- :fit:key:`N_STARTS <SOLVER.N_STARTS>` 6 runs a start from every point of
  the chain.
- :fit:key:`BUDGET_PER_START <SOLVER.BUDGET_PER_START>` 50 gives each start
  25 evaluations per fitted value, the budget of :ref:`nfp_unit_2`.
  The run makes at most 300 evaluations in all
  (:ref:`nfp_optimizer_block_budgets`).
- :fit:key:`STEP <SOLVER.STEP>` 0.25 suits starts that are guesses, as in
  :ref:`nfp_unit_2` (:ref:`nfp_choosing_step`).

The journal of ``multistart.train`` names the fitted value and gives its
moved and its drawn value for each moved start, as for start 2:

.. output: multistart train.log search=multistart.train tol=abs:0.01
.. code-block:: text

   INFO      N_STARTS start 2/6: NLOPT:LN_BOBYQA
   INFO      NLOPT:LN_BOBYQA: RCUT2B starts at 7.125 instead of 7.27337324, one
       step from its upper bound: BOBYQA keeps its full first step only from a
       start on a bound or at least one step from it, and a start within half a
       step of a bound moves onto it

``single.train`` has :fit:key:`MAXEVAL <SOLVER.MAXEVAL>` 300, the most the
six starts can spend, so both runs have the same budget.

Variations
----------

Another :fit:key:`SEED <INIT.SEED>` draws other starts. They can end in other
minima, a lower one among them. With :fit:key:`CONFIG <METHOD.CONFIG>` in
the chain, the result is never worse than that of the first 50 calls of
``single.train``.

More starts, such as :fit:key:`LHS <METHOD.LHS>` 9 and
:fit:key:`N_STARTS <SOLVER.N_STARTS>` 10, lie more densely between the
bounds, at a cost that grows with the number of starts.
:fit:key:`MAXEVAL <SOLVER.MAXEVAL>` 500 in place of
:fit:key:`BUDGET_PER_START <SOLVER.BUDGET_PER_START>` gives each of the ten
starts the same share of 50 (:ref:`nfp_optimizer_block_budgets`).

:fit:algo:`DLIB:GFS`, a global solver, run once with
:fit:key:`!MAXEVAL <SOLVER.MAXEVAL>` 300 in place of
:fit:key:`!N_STARTS <SOLVER.N_STARTS>`,
:fit:key:`!BUDGET_PER_START <SOLVER.BUDGET_PER_START>` and
:fit:key:`STEP <SOLVER.STEP>`, takes all six points as its first evaluations
(:ref:`nfp_example_gfs_descriptor`).

A finer embedding basis (the ``CENTRES`` of the ``EMBEDDING`` line,
:ref:`dm_embed`) moves the minima and changes their depths; that is a change of the model in the
training configuration, not of the solver.
