.. _nfp_example_anneal_pt_full:

A Full Ta Potential with Parallel Tempering
===========================================

Fitting the :term:`error scales <error scale>` of ``STAGE1`` in ``STAGE2``
suits a loss of properties that depend on the balance of the fit, such as
the vacancy formation energy, a difference of cell energies
(:ref:`nfp_unit_4`). This example scores a Ta potential on the validation
errors and the six crystal properties of Unit 4, and fits the energy and
stress error scales of ``STAGE1`` with the three descriptor parameters.
:fit:algo:`TADAH:ANNEAL_PT` fits the five
:term:`fitted values <fitted value>` on four replicas, with the recipe of
:ref:`nfp_unit_6`. It needs a :ref:`Nested Fitting build <installation_nfp>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

A potential for production use has to meet several kinds of target at once:
validation errors on the structures it is meant for, and properties that no
dataset holds. In :ref:`nfp_unit_4` a local :term:`solver` fits three
:term:`nonlinear parameters <nonlinear parameter>`, and relaxed vacancy cells
in the training data bring the vacancy formation energy within its
accuracy. Here, on the data and the potential of Unit 3, the solver also
fits the energy and stress error scales of the fit inside each
:term:`evaluation` (:ref:`nfp_search_space_parameters`), so that energies
and stresses get the share of the fit that suits this loss.

:fit:algo:`TADAH:ANNEAL_PT` suits a loss with several basins and spare cores
(:ref:`nfp_annealing_choice`).

Files
-----

The example reuses :download:`Unit 3's architecture
<../files/tutorial/unit3/ta.arch>`, the data blocks and ``STAGE1`` of
:download:`Unit 3's configuration <../files/tutorial/unit3/config.train>`,
and the scripts of :ref:`nfp_unit_4`, which describes them.

:download:`config.train <../files/examples/anneal_pt_full/config.train>` is the
configuration of the main :term:`run`:

.. literalinclude:: ../files/examples/anneal_pt_full/config.train
   :language: ini

:download:`calibrate.train <../files/examples/anneal_pt_full/calibrate.train>`
measures the hottest temperature. Above its :fit:block:`SOLVER` block it has
the lines of ``config.train`` without their comments: the calibration measures
the loss of the main run. Its keys after :fit:key:`ALGO <EXPLORE.ALGO>` are:

.. literalinclude:: ../files/examples/anneal_pt_full/calibrate.train
   :language: ini
   :lines: 58-60,63-64,66-67
   :dedent: 12

Running the nested fits
-----------------------

The commands run in ``examples/anneal_pt_full`` (:ref:`layout of the files
<nfp_tutorial_files>`). The calibration runs first:

.. code-block:: bash

   tadah train -c calibrate.train

The calibration takes a few seconds on four processor cores.

Its journal, ``train.log``, gives the temperature T0 that the probes measure
(:ref:`nfp_annealing_temperatures`):

.. output: anneal_pt_full_short train.log tol=calibrated_t_hot

.. code-block:: text

   INFO      ANNEAL_PT: T0=4.573e+01 from 20 probes: median rise of the loss
       1.370e+02 over the 14 probes that raised it, T0 = median rise /
       ln(1/T0_ACCEPT) with T0_ACCEPT=5.000e-02  loss range=[1.792e+01, 3.263e+02]
       std=1.167e+02  anchor=seed

:fit:param:`T_HOT` in ``config.train`` is that T0. The main run follows in the
same directory (:ref:`nfp_tutorial_files`) and evaluates the four replicas at
once on four workers (:fit:key:`WORKERS`):

.. code-block:: bash

   tadah train -c config.train

The main run takes about five minutes on four processor cores.

Expected result
---------------

:download:`expected.csv <../files/examples/anneal_pt_full/expected.csv>`:

.. csv-table::
   :file: ../files/examples/anneal_pt_full/expected.csv
   :header-rows: 1
   :widths: 60 40

The best loss of the calibration belongs to one of its probes. The main run
starts again from the values of the training configuration, both error
scales on their upper :term:`bounds`, and lowers the loss from 44.93 to
7.755. The journal warns when a replica sits near a :fit:key:`FIT` bound
(:ref:`nfp_annealing_steps`): :ref:`SSIGMA` first, later :ref:`RCUT2B`,
each in some of the four slots:

.. output: anneal_pt_full train.log search=config.train tol=best_ta.density.cutoff.radius
.. code-block:: text

   WARNING       dim                       side  bound        gap        tol
       slots   observed for
   WARNING       SSIGMA (ln)               HI    0.5          1.7e-02    5.0e-02
       1/4     1 epoch
   ...
   WARNING       RCUT2B                    HI    7.5          4.6e-02    5.0e-02
       2/4     7 epochs

The best values sit away from every bound, as the ``DIAGNOSTICS`` section
of the journal reports (:ref:`nfp_search_space_bounds`). No candidate fails
in this run: every one relaxes to a lattice constant within the range of
:fit:key:`--hotvar <PC_LAMMPS.--hotvar>`. A candidate that relaxes outside
it fails (:ref:`nfp_targets_failures`), and the replica that proposed it
stays where it was.

Ecoh, a0, C11 and C44 of the best potential lie within the accuracies of
their terms, 0.1 eV/atom, 0.01 Å and 10 GPa; C12, 19 GPa above the DFT value,
does not. Nor does the vacancy formation energy Evf: at 2.26 eV it lies
0.73 eV below the DFT value, well outside its accuracy of about 0.3 eV; its
term is the largest of the property terms (:ref:`nfp_targets_losses`).

Both error scales end well below their starting values of 2 meV/atom and
0.5 GPa: :ref:`ESIGMA` at 0.120 meV/atom and :ref:`SSIGMA` at 0.047 GPa. The
best fit weighs energies and stresses more heavily against the forces than
that of Unit 3. In ``stage2_outvar.tadah`` (:ref:`nfp_output_histories`), from
the first evaluation to the best, the validation energy, force and stress
errors all rise (table above): they pay for the properties.

Over the whole run, every pair of neighbouring slots exchanges, the middle
pair least often, walkers cross the ladder three times each way, and the
coldest slot has held three of the four walkers
(:ref:`nfp_annealing_replicas`):

.. output: anneal_pt_full train.log search=config.train

.. code-block:: text

   INFO      ANNEAL_PT swap acceptance per pair (cold->hot):  1:12%  2:7%  3:64%
   ...
   INFO      ANNEAL_PT ladder flow: traversals cold->hot=3  hot->cold=3  (~3
       round trip(s) completed)
   INFO      * ANNEAL_PT distinct walkers per slot over the whole run (4 = fully
       mixed):
   INFO        [1-4]          3          4          4          4

As in :ref:`nfp_unit_2`, the best potential has no repulsive core: two
isolated atoms attract down to 0.85 Å and have an energy of -11.6 eV
0.1 Å apart.

How the values were chosen
--------------------------

The loss terms
~~~~~~~~~~~~~~

The loss terms are those of :ref:`nfp_unit_4`, with two differences in the
validation terms of the compressed crystals, dataset (3):

.. literalinclude:: ../files/examples/anneal_pt_full/config.train
   :language: ini
   :lines: 58-67
   :dedent: 12

Their energy accuracy, 20 meV/atom, is coarser than in Unit 4: the elastic
constants constrain the crystal near equilibrium, and dataset (3) guards the
behaviour under strong compression. Their stresses take an accuracy of their
own, 3 GPa, through an index list (:ref:`nfp_targets_datasets`).

The fitted error scales
~~~~~~~~~~~~~~~~~~~~~~~

The training configuration fits with the error scales of :ref:`nfp_unit_2`.
The properties are energy differences (Ecoh, Evf) and stress responses (the
elastic constants), so energies and stresses may need a larger share:

.. literalinclude:: ../files/examples/anneal_pt_full/config.train
   :language: ini
   :lines: 44-51
   :dedent: 8

The ratios of the error scales set the balance of the fit
(:ref:`fit_objective`), so :ref:`FSIGMA` stays fixed and the two others move
against it. The bounds of each reach down from the value of the training
configuration by a factor of :math:`\sqrt{1000}`, which multiplies the
contribution of the energies (or stresses) to the fit by up to 1000. The
loss-term weights stay fixed (:ref:`nfp_targets_losses`).

The ladder
~~~~~~~~~~

Both files use the same moves, :fit:param:`STEP_MODE` ``FIXED`` with a
:fit:param:`STEP_FRAC` of 0.05, as the recipe of :ref:`nfp_unit_6` asks: the
calibration measures :fit:param:`T_HOT` for these moves, and the main run
fixes both. :fit:param:`T_COLD` 0.2 resolves loss differences of about 3 % of
the best loss (:ref:`nfp_annealing_temperatures`) and keeps every pair
exchanging. :fit:key:`MAXEVAL` 1200 gives each of the five fitted values 240
evaluations (:ref:`nfp_choosing_budget`). :fit:key:`SEED <SOLVER.SEED>`
fixes the starts of the other replicas, the moves and the exchanges, so the
run repeats (:ref:`nfp_optimizer_block_threads`).

Variations
----------

:fit:key:`WORKERS` 1 or 2 in ``config.train`` gives the same evaluations, the
same history files and the same best potential, apart from the times they
record. The run takes longer: the replicas then share fewer workers.

A lower :fit:param:`T_COLD`, such as 0.02, resolves smaller loss differences at
the cold end; its coldest pair of slots then exchanges less often, which the
journal's swap acceptance and ladder flow show (:ref:`nfp_annealing_replicas`).

Without the two :fit:key:`FIT` lines of :ref:`ESIGMA` and :ref:`SSIGMA` in
both files, the fit keeps the balance of Unit 3, and the solver moves the
three descriptor parameters only. Each move then changes three fitted
values, not five, so ``calibrate.train`` measures :fit:param:`T_HOT` again
first (:ref:`nfp_annealing_steps`). The best loss of that run, set against
7.755, measures what the fitted error scales add for the properties.
