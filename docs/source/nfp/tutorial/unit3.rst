.. _nfp_unit_3:

Unit 3: Several Validation Datasets
===================================

This unit gives each validation dataset an accuracy of its own and tests
the :term:`best potential` on data that neither the fit nor ``STAGE2`` saw.
Every candidate is scored on three validation datasets, with an energy and a
force target and :term:`loss-term weight` for each. The model, its error
scales and the :term:`fitted values <fitted value>` are those of
:ref:`nfp_unit_2`; the unit uses :ref:`the Ta data <nfp_ta_data>`.

This :term:`nested fit` takes about two minutes on one processor core.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Files
-----

The datasets are :download:`ta_md_train.tadahdb
<../files/data/ta_md_train.tadahdb>`, :download:`ta_vac_train.tadahdb
<../files/data/ta_vac_train.tadahdb>`, :download:`ta_md_val.tadahdb
<../files/data/ta_md_val.tadahdb>`, :download:`ta_vac_val.tadahdb
<../files/data/ta_vac_val.tadahdb>`, :download:`ta_strain_max20.tadahdb
<../files/data/ta_strain_max20.tadahdb>` and :download:`ta_md_test.tadahdb
<../files/data/ta_md_test.tadahdb>`; ``data`` lies beside ``tutorial``.

The :term:`architecture` is Unit 2's, with Unit 2's best values as the
start. The :term:`training configuration` adds the vacancy MD to the
training data, on a second :fit:key:`DBFILE <DATA.DBFILE>` line.

:download:`ta.arch <../files/tutorial/unit3/ta.arch>`:

.. literalinclude:: ../files/tutorial/unit3/ta.arch
   :language: ini

The validation data are solid MD (index 1), vacancy MD (2) and crystals
compressed along one axis (3), a deformation the MD lacks.

.. literalinclude:: ../files/tutorial/unit3/config.train
   :language: ini
   :lines: 14-22
   :dedent: 4

:download:`config.train <../files/tutorial/unit3/config.train>`:

.. literalinclude:: ../files/tutorial/unit3/config.train
   :language: ini

Running the nested fit and prediction
-------------------------------------

The commands run in ``tutorial/unit3`` (:ref:`nfp_tutorial_files`).

1. The nested fit is started with:

   .. code-block:: bash

      tadah train -c config.train

2. The best potential is tested on the MD snapshots of ``ta_md_test.tadahdb``,
   at pressures absent from the MD of the training and validation data
   (:ref:`nfp_ta_data`). The prediction reports energy, force and stress errors
   (:ref:`prediction`; options in :ref:`cli_predict`):

   .. code-block:: bash

      tadah predict -p pot_nfp.tadah -d ../../data/ta_md_test.tadahdb -F -S -A

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit3/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit3/expected.csv
   :header-rows: 1
   :widths: 60 40

The best pair cutoff lies on its upper :term:`bound <bounds>`, 8.0 Å, so
the minimum may lie beyond it (:ref:`nfp_search_space_bounds`).

Reading the result
------------------

The ``RESULT`` part of the header of ``pot_nfp.tadah`` gives each metric on
each validation dataset with its loss (:ref:`nfp_output_best`):

.. output: unit3 pot_nfp.tadah tol=5e-2
.. code-block:: text

   #   ERMSE  (meV/at)[1]      1.811622e+01    8.204937e+01
   #   ERMSE  (meV/at)[2]      1.904534e+01    9.068120e+01
   #   ERMSE  (meV/at)[3]      6.253874e+01    3.911094e+01
   ...
   #   FRMSE  (eV/A)[1]        3.332773e-01    1.110737e+01
   ...
   #   SRMSE  (GPa)[1]         7.452108e-01    2.221356e+00

A loss of 1 is an error equal to the accuracy of its dataset
(:ref:`nfp_targets_losses`). The MD and vacancy snapshots, at about
18 and 19 meV/atom against 2 meV/atom, lie furthest from their accuracy; the
compressed crystals, at 63 meV/atom against 10 meV/atom, less far.

The test-set rows of the table, set beside the errors on validation dataset 1,
show how the potential carries over to pressures absent from its training
data: 22.1 against 18.1 meV/atom, 0.313 against 0.333 eV/Å and 1.55 against
0.75 GPa.

As in Unit 2, the potential has no repulsive core: two isolated atoms
attract down to about 2.2 Å and repel only weakly closer, with 3.5 eV at
0.1 Å. The energy of bcc Ta rises under compression down to a lattice
constant of 2.70 Å and falls below it.

How the values were chosen
--------------------------

Each :fit:key:`PC_ERMSE` line sets the accuracy of its dataset, and its weight
is the inverse square of that accuracy (:ref:`nfp_targets_losses`). The MD and
vacancy snapshots take 2 meV/atom, the :ref:`ESIGMA` of the fit. The
compressed crystals, a deformation the MD lacks, take 10 meV/atom, about 1 %
of the energy that the largest compression, 20 %, adds.
:fit:key:`PC_FRMSE` takes 0.1 eV/Å, the :ref:`FSIGMA`, and a weight of 0 for
the compressed crystals, whose forces are zero by symmetry. The energy and
force terms are each the mean over the three datasets
(:ref:`nfp_targets_datasets`). :fit:key:`PC_SRMSE_GPA` has no index list: it
scores the mean stress error, at the 0.5 GPa of :ref:`SSIGMA`.

No stage reads the test set, ``ta_md_test.tadahdb``, so its errors measure
the potential and not the choice of it.

The vacancy snapshots of the validation data need vacancies in the fit, so
the training configuration adds them. The start takes all the digits of
Unit 2's best values, so the :term:`solver` continues where Unit 2 ended.

The cutoffs take explicit bounds (:ref:`nfp_search_space_bounds`). Every pair
blip ends 1.0 Å past its centre, so by 7.0 Å; above that, a larger
:ref:`RCUT2B` only flattens the ``Cut_Poly7`` taper. The upper bound 8.0 Å,
above Unit 2's 7.5 Å, lets the solver also try flatter tapers. The lower
bound of the density cutoff, 3.35 Å, lies more than one first step below
Unit 2's best, so that the first evaluation is Unit 2's best potential
(:ref:`nfp_choosing_step`). The density's ``ETA`` takes bounds a factor of 2
either side of its start (:fit:key:`AUTO <FIT.AUTO>`), as suits a start from
an earlier run.

:fit:key:`MAXEVAL` ``75`` keeps Unit 2's 25 evaluations per fitted value.
The vacancy and compressed-crystal data move the best values, so
:fit:key:`STEP` keeps Unit 2's ``0.25`` (:ref:`nfp_choosing_step`).

What to try next
----------------

- The index list ``(1-3)`` on the :fit:key:`PC_SRMSE_GPA` line gives the
  stress error of each dataset a loss of its own, so one poor dataset weighs
  more (:ref:`nfp_targets_datasets`). Its loss belongs to another objective
  and cannot be compared with this one.
- A cap on the energy error of the vacancy snapshots rejects a candidate that
  cannot place the energy of a vacancy (:ref:`nfp_example_failure_grading`).
- With an upper bound of 7.5 Å for :ref:`RCUT2B`, as in Unit 2, the local
  solver takes another path (:ref:`nfp_search_space_bounds`). A global solver
  (:ref:`nfp_unit_5`) explores wider bounds of the density's cutoff and
  ``ETA``.

Next: :ref:`nfp_unit_4`.
