.. _nfp_example_warm_start:

Warm Start from an Earlier Nested Fit
=====================================

A warm start suits a :term:`nested fit` of a problem that an earlier nested
fit has solved, changed a little: it starts at the :term:`best potential`
of that nested fit. This example starts a nested fit of a finer model at
the best potential of the nested fit of :ref:`nfp_unit_2`, and compares it
with a nested fit of the same model from its
:term:`training configuration`. It builds on :ref:`nfp_unit_2` and uses its
files; :ref:`nfp_optimizer_block_initialisation` covers the choice of
starting points.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When a warm start applies
-------------------------

The change can be a finer or larger model, more data of the same kind, or
another accuracy, with :term:`fitted values <fitted value>` that keep their
meaning. Here the pair term of :ref:`nfp_unit_2` gets twice the resolution
over the same range of distances, and the three fitted values stay those of
Unit 2.

The recommended start is then the best potential of the earlier nested
fit, read by :fit:key:`WARM <METHOD.WARM>` in an :fit:block:`INIT` block,
with a small first step and a small budget. The reason: the earlier best
values lie near those of the changed problem. A local :term:`solver` from
the values of the training configuration has to find that region again,
and can end elsewhere at a higher loss.

A start from the training configuration, or a global solver
(:ref:`nfp_choosing_global`), suits a change that can move the best values
far from the earlier ones, such as other kinds of
:term:`loss terms <loss term>`.

Files
-----

The example reuses the data blocks, ``STAGE1`` and ``STAGE2`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`, in
:download:`unit2.train <../files/examples/warm_start/unit2.train>`, with
their :ref:`datasets <nfp_unit_2>`. Every nested fit of the example scores
its candidates on the validation data of Unit 2.

The :term:`architecture` of the finer model changes :ref:`TYPE2B`,
:ref:`CGRID2B` and :ref:`SGRID2B` of :download:`Unit 2's
<../files/tutorial/unit2/ta.arch>` and keeps every other key.

:download:`ta.arch <../files/examples/warm_start/ta.arch>`:

.. literalinclude:: ../files/examples/warm_start/ta.arch
   :language: ini

``config.train`` keeps the :term:`bounds` and the loss terms of Unit 2 and
starts the solver at the best potential of the run before it.

:download:`config.train <../files/examples/warm_start/config.train>`:

.. literalinclude:: ../files/examples/warm_start/config.train
   :language: ini

Running the nested fits
-----------------------

The seed is the best potential of :ref:`nfp_unit_2`, which the run of that
unit leaves in ``tutorial/unit2``; that run comes first. The commands below
run in ``examples/warm_start`` (:ref:`layout of the files
<nfp_tutorial_files>`). The first fits the finer model as Unit 2 fits its
own model: with ``STAGE2`` of Unit 2, from the values of the architecture.

.. code-block:: bash

   tadah train -c unit2.train

The second fits the finer model from the seed:

.. code-block:: bash

   tadah train -c config.train

The two runs take about two minutes in all on one processor core. The
second writes its best potential in ``examples/warm_start``, so the seed
stays in ``tutorial/unit2`` and the second run can start from it again.

Expected result
---------------

:download:`expected.csv <../files/examples/warm_start/expected.csv>`:

.. csv-table::
   :file: ../files/examples/warm_start/expected.csv
   :header-rows: 1
   :widths: 60 40

The rows marked ``run 1`` belong to the first run, those marked
``config.train`` to the second.

With a budget of 75 evaluations, the run from the training configuration
ends at a best loss of 20.75, at an :ref:`RCUT2B` of 6.5 Å, a density
cutoff of 4.5 Å and a density ``ETA`` of 0.13 Å⁻².

The warm-started run begins at the best values of Unit 2, the ``Start``
rows. Its first evaluation has a loss of 19.81, below the 21.52 of Unit 2
at those values: the finer pair term predicts the validation data better.
With 20 evaluations it reaches 19.68, at an :ref:`RCUT2B` of 6.5 Å, a
density cutoff of 4.3 Å and a density ``ETA`` of 0.14 Å⁻², close to the
seed.

The journal of the second run, ``train.log``, shows that the seed holds
every fitted value:

.. output: warm_start train.log search=config.train

.. code-block:: text

   INFO      WARM: the starting point is read from
       ../../tutorial/unit2/pot_nfp.tadah, which gives the starting value of 3
       fitted values

``stage2_bounds.tsv`` of the second run gives the seed as the start of
each fitted value (:ref:`nfp_output_files`), and ``stage2_params.tadah``
holds it in its first row.

As in :ref:`nfp_unit_2`, the best potential of ``config.train`` has no
repulsive core: two isolated atoms 0.1 Å apart have an energy of -7.8 eV.

How the values were chosen
--------------------------

The pair grid of the training configuration:

.. literalinclude:: ../files/examples/warm_start/ta.arch
   :language: ini
   :lines: 4-11

- 33 blips over the range of Unit 2, 2.0 to 6.0 Å, put one every
  0.125 Å, half the spacing of Unit 2. Their width keeps eight grid
  spacings within the support of each blip, as in Unit 2. Each evaluation
  costs more than in Unit 2.
- The centres keep the range of Unit 2, so the last centre stays at the
  lower bound of :ref:`RCUT2B`, and all the bounds of Unit 2 keep their
  meaning.
- Every other key is that of Unit 2: the example changes one thing, so
  the seed stays a good start. In this file the values of
  :ref:`RCUT2B` and of the cutoff and ``ETA`` of the density, the start of
  Unit 2, serve the first run only; the second takes its start from the
  seed.

The :fit:block:`INIT` block of ``config.train``:

.. literalinclude:: ../files/examples/warm_start/config.train
   :language: ini
   :lines: 47,53-58
   :dedent: 12

- :fit:key:`WARM <METHOD.WARM>` takes only the fitted values from the
  seed (:ref:`nfp_optimizer_block_initialisation`), so a seed with 17 pair
  blips starts a nested fit with 33.
- :fit:key:`WARM_ON_MISMATCH` ``error`` makes the solver start exactly at
  the seed or not at all. The seed lies between the bounds of Unit 2, more
  than one step from each bound (:ref:`nfp_choosing_step`).

The solver settings:

.. literalinclude:: ../files/examples/warm_start/config.train
   :language: ini
   :lines: 59-62,65
   :dedent: 12

- :fit:algo:`NLOPT:LN_BOBYQA` is the solver of Unit 2. It starts from one
  point, the seed (:ref:`nfp_choosing_local`).
- :fit:key:`STEP <SOLVER.STEP>` ``0.05`` keeps the first evaluations
  near a trusted start, at 5 % of the width between the bounds of each
  fitted value (:ref:`nfp_choosing_step`). Unit 2 takes a quarter from a
  guessed start.
- :fit:key:`MAXEVAL <SOLVER.MAXEVAL>` ``20`` gives
  :fit:algo:`!NLOPT:LN_BOBYQA` 2\ *n* + 1 = 7 evaluations for its first
  model of the loss (*n* = 3 fitted values) and 13 to refine it
  (:ref:`nfp_choosing_budget`). Unit 2 spends 25 per fitted value from
  a guessed start.
- Neither :fit:algo:`!NLOPT:LN_BOBYQA` nor :fit:key:`!WARM <METHOD.WARM>`
  draws random numbers, so the :fit:block:`SOLVER` block sets no seed.

Variations
----------

:fit:key:`STEP <SOLVER.STEP>` ``0.25``, the step of Unit 2, with the
same budget places the first evaluations a quarter of the width between
the bounds away from the seed. The solver then spends its first model on a
region that a trusted start does not need.

Narrower bounds that leave the seed outside, such as a lower bound of the
density cutoff above 4.3 Å, take :fit:key:`WARM_ON_MISMATCH` ``warn``: the
solver then starts from the value of the seed moved to the bound.
