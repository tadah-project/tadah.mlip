.. _nfp_unit_2:

Unit 2: Forces, Stresses and Several Fitted Values
==================================================

This unit fits a potential with a pair term and a many-body term to the
energies, forces and stresses of solid MD snapshots. A local :term:`solver`
varies three :term:`fitted values <fitted value>` at once. The unit
builds on :ref:`nfp_unit_1` and uses the solid MD data and the compressed
crystals of :ref:`the Ta data <nfp_ta_data>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

What this unit adds
-------------------

The rule of this unit: one accuracy per quantity sets both the fit of each
:term:`evaluation` and the loss of ``STAGE2``. The unit chooses 2 meV/atom
for the energy per atom, 0.1 eV/Å for a force component and 0.5 GPa for the
stress. Each is the error acceptable in the intended use of the potential,
MD of the solid: a choice, not a property of the data. An MD potential needs
accurate forces, and the stresses tie it to the pressure of each cell.

The ``OBJECTIVE`` block of ``STAGE1`` gives these accuracies as the error
scales of the fit, :ref:`ESIGMA`, :ref:`FSIGMA` and :ref:`SSIGMA`
(:ref:`fit_objective`). That of ``STAGE2`` scores the validation errors with
the same accuracies: the :term:`loss-term weight` of each term is one over
the square of its accuracy (:ref:`nfp_targets_losses`), 0.25 for
:fit:key:`PC_ERMSE`, 100 for :fit:key:`PC_FRMSE` and 4 for
:fit:key:`PC_SRMSE_GPA`. A change of an accuracy therefore changes both
blocks.

Compared with :ref:`nfp_unit_1`:

- the fit includes forces and stresses (:ref:`FORCE <force>`,
  :ref:`STRESS <stress>`), each quantity with its
  :term:`error scale` (:ref:`fit_objective`);
- a many-body term, a ``DM_Embed`` block (:ref:`dm_embed`);
- ``FIT LAMBDA`` in ``STAGE1``, the evidence approximation
  (:ref:`fitmode_fit_fix`);
- three :fit:key:`FIT` lines, one of them tagged :fit:key:`LOG`;
- three :term:`loss terms <loss term>`, :fit:key:`PC_ERMSE`,
  :fit:key:`PC_FRMSE` and :fit:key:`PC_SRMSE_GPA`, one per quantity;
- a local solver, :fit:algo:`NLOPT:LN_BOBYQA`, with a budget
  (:fit:key:`MAXEVAL`) and a first step (:fit:key:`STEP`).

Files
-----

The files lie under ``files/`` of the :ref:`archive <nfp_tutorial_files>`: the
two input files in ``tutorial/unit2``, the datasets
:download:`ta_md_train.tadahdb <../files/data/ta_md_train.tadahdb>`,
:download:`ta_strain_max20.tadahdb <../files/data/ta_strain_max20.tadahdb>`
and :download:`ta_md_val.tadahdb <../files/data/ta_md_val.tadahdb>` in
``data``.

:download:`ta.arch <../files/tutorial/unit2/ta.arch>`:

.. literalinclude:: ../files/tutorial/unit2/ta.arch
   :language: ini

The training configuration includes the :term:`architecture` above. Its
training data are the MD snapshots and the compressed crystals. Its
validation data are snapshots of the pressure and temperature groups of the
MD, at other MD steps. Its ``STAGE2`` fits the two cutoffs and the
``ETA`` of the density (:ref:`dm_embed_parameters`).

:download:`config.train <../files/tutorial/unit2/config.train>`:

.. literalinclude:: ../files/tutorial/unit2/config.train
   :language: ini

Running the nested fit
----------------------

#. The :term:`nested fit` is started in ``tutorial/unit2`` with:

   .. code-block:: bash

      tadah train -c config.train

The run takes under a minute on one processor core.

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit2/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit2/expected.csv
   :header-rows: 1
   :widths: 60 40

Each best value lies inside its :term:`bounds`. Compared with the training
configuration, the solver lengthens the pair cutoff, shortens the density
cutoff and lowers the density's ``ETA``, so that the density decays more
slowly with distance. The ``RESULT`` section
that ends ``train.log`` gives the validation errors of the best potential:

.. output: unit2 train.log tol=1e-2
.. code-block:: text

   Best ERMSE              : 14.30 meV/atom
   Best FRMSE              : 0.3292 eV/Ang
   Best SRMSE              : 0.8053 GPa

Reading the result
------------------

The loss of an evaluation is the mean of its three terms
(:ref:`nfp_targets_mean`). Each term compares a validation error with its
accuracy, a term of 1 being an error equal to it (:ref:`nfp_targets_losses`).
The ``RESULT`` part of the header of ``pot_nfp.tadah`` gives each error of the
:term:`best potential` and its term (:ref:`nfp_output_best`);
``stage2_loss.tadah`` holds the terms of every evaluation. The largest term,
here the energy's, names the quantity that limits the potential. The
:term:`balance table` that ends the run shows how the fit of the best potential
shares its sum over the training data among the quantities and datasets,
dataset 2 being the compressed crystals (:ref:`fit_balance`):

.. output: unit2 stdout tol=1e-2
.. code-block:: text

   quantity  dataset      n      RMSE  unit       r/sigma     share     gamma
   energy    all        121     20.79  meV/atom     10.39   0.07157     5.520
   energy    1           88     19.38  meV/atom     9.692   0.04524     3.471
   energy    2           33     24.14  meV/atom     12.07   0.02632     2.050
   force     all      14652    0.3309  eV/Å         3.309    0.8780     13.56
   ...
   stress    all        627     1.430  GPa          2.861   0.04878     5.922
   stress    1          528    0.8196  GPa          1.639   0.01165     3.432
   stress    2           99     2.390  GPa          4.779   0.03713     2.491

``stage2_params.tadah`` holds the fitted values of every evaluation
(:ref:`nfp_output_histories`). Its first row is the training configuration as
written. The next three take one :fit:key:`STEP` up along each fitted value
in turn, and the three after them one :fit:key:`!STEP` down in the same order.
:fit:algo:`NLOPT:LN_BOBYQA` builds its first model of the loss from these seven
rows (:ref:`nfp_choosing_local`), and the later rows follow the model.

The ``RESULT`` section also names the evaluation that gave the best loss, near
the end of the budget; which one depends on the rounding of the build. The
solver stops at :fit:key:`MAXEVAL` while it still lowers the loss by small
amounts, so it has not finished (:ref:`nfp_choosing_budget`). :ref:`nfp_unit_3`
starts a nested fit with more data from these values.

The data hold no pair of atoms closer than 2.15 Å, and below that distance
the potential follows no data. Two isolated atoms attract down to about
2.1 Å and repel only weakly closer, so the potential has no repulsive core.
The energy of bcc Ta rises under compression down to a lattice constant of
2.60 Å. A potential for close collisions needs data at short distances.

How the values were chosen
--------------------------

The accuracies are those of the rule above. The fit sums over observations,
14652 force components against 121 energies, and the loss gives each
quantity one term. The forces take most of the fit's sum, the energy most
of the loss (:ref:`nfp_targets_mean`).

Every evaluation fits the :term:`linear parameters <linear parameter>`
(:ref:`nested_fitting`); ``STAGE2`` covers values that no fit sets. The three
fitted values are the pair cutoff, :ref:`RCUT2B`, and the cutoff radius and
``ETA`` of the density. The grids of the blips stay fixed, and so does
:ref:`WATOM`: each further fitted value adds a dimension and its share of
the budget.

The blips and cutoffs of both terms keep the energy smooth to its third
derivative (:ref:`cutoffs`), so the elastic constants change without a jump
as a neighbour crosses a cutoff. The forms, the data and the bounds were
chosen by comparing nested fits of variants on what no loss term reads: the
test snapshots of :ref:`nfp_unit_3`, at pressures absent from the data
here, the shear constants :math:`C'` and :math:`C_{44}`, and the bulk
modulus along a volume scan of bcc Ta. Without the compressed crystals, the
test error of the energy is twice as large and that of the stress three
times. With them, both shear constants are positive and the bulk modulus
has no kink for lattice constants from 2.81 to 3.32 Å.

The bounds come from the geometry of the basis functions and of the
body-centred cubic crystal, as the comments of ``config.train`` state
(:ref:`nfp_search_space_bounds`). Those of the density's ``ETA`` span a
factor of 20, so it takes the :fit:key:`LOG` tag
(:ref:`nfp_search_space_transforms`).

The loss has no LAMMPS property, so :fit:algo:`NLOPT:LN_BOBYQA` suits it
(:ref:`nfp_choosing_local`): it finds the minimum nearest the training
configuration with few evaluations. The start is a guess, so a global solver
first is safer (:ref:`nfp_choosing_factors`), as in :ref:`nfp_unit_5`. This
solver draws no random numbers, so the :fit:block:`SOLVER` block sets no
:fit:key:`SOLVER.SEED`.

:fit:key:`MAXEVAL` ``75``, 25 per fitted value, leaves most of the budget
to the model steps after the first seven rows (:ref:`nfp_choosing_budget`). The
start is a guess, so :fit:key:`STEP` stays at its default, ``0.25``
(:ref:`nfp_choosing_step`).

What to try next
----------------

Each variation runs in a copy of ``tutorial/unit2`` (:ref:`nfp_tutorial_files`).

- A smaller :fit:key:`STEP`, such as ``0.1``, keeps the first evaluations
  closer to the start, as suits a start from an earlier run.
- :fit:algo:`NLOPT:LN_SBPLX` in place of :fit:algo:`NLOPT:LN_BOBYQA`, with the
  same budget, compares a simplex method with a model-based one on the same
  loss (:ref:`nfp_choosing_local`).
- :ref:`WATOM` as a fourth fitted value, a :fit:key:`FIT` line with
  :fit:key:`LOG` bounds around its value, needs a larger budget: a
  :fit:key:`MAXEVAL` of 100 keeps 25 evaluations per fitted value.
- A smaller energy accuracy, 1 meV/atom, changes both blocks: :ref:`ESIGMA`
  ``1`` in ``STAGE1`` and a loss-term weight of 1 on the
  :fit:key:`PC_ERMSE` line of ``STAGE2``. Both stages then favour the
  energies.

Next: :ref:`nfp_unit_3`.
