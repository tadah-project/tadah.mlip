.. _nfp_unit_7:

Unit 7: Extending the Data
==========================

This unit adds hot, liquid and high-pressure snapshots to the solid data of
:ref:`nfp_unit_2` and compares the potentials found without and with them.
It shows how the training data, their :term:`priorities <priority>` and the
validation data shape a :term:`nested fit` and its :term:`best potential`.
It follows :ref:`nfp_unit_6` but returns to the model and :term:`solver` of
Unit 2, so that only the data, their priorities and the
:term:`loss terms <loss term>` change. Several validation datasets and a test
set are introduced in :ref:`nfp_unit_3`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

What this unit adds
-------------------

- A further training dataset, on a third ``DBFILE`` line of the data
  block of the training data (:ref:`fit_data_blocks`).
- A priority per training dataset with :ref:`WDBFILE`.
- Per-dataset targets for energies, forces and stresses alike, with the
  accuracies of the training data (:ref:`nfp_targets_datasets`).
- Two potentials compared by ``tadah predict`` on the same three datasets.

Files
-----

The baseline is :download:`Unit 2's configuration
<../files/tutorial/unit2/config.train>`, with its :download:`architecture
<../files/tutorial/unit2/ta.arch>`.
The datasets are :download:`ta_md_train.tadahdb
<../files/data/ta_md_train.tadahdb>`, :download:`ta_strain_max20.tadahdb
<../files/data/ta_strain_max20.tadahdb>`, :download:`ta_md_val.tadahdb
<../files/data/ta_md_val.tadahdb>`, :download:`ta_md_test.tadahdb
<../files/data/ta_md_test.tadahdb>`, :download:`ta_md_ext_train.tadahdb
<../files/data/ta_md_ext_train.tadahdb>` and :download:`ta_md_ext_val.tadahdb
<../files/data/ta_md_ext_val.tadahdb>` (:ref:`nfp_ta_data`).

:download:`config.train <../files/tutorial/unit7/config.train>`:

.. literalinclude:: ../files/tutorial/unit7/config.train
   :language: ini

The ``CONFIG`` line includes Unit 2's architecture (:ref:`CONFIG`), and
the third ``DBFILE`` line of the training data adds the extended snapshots
as a third training dataset (:fit:key:`DBFILE <DATA.DBFILE>`). The third
value of :fit:key:`WDBFILE <DATA.WDBFILE>` gives them a priority of 0.01
(:ref:`fit_objective`).

.. literalinclude:: ../files/tutorial/unit7/config.train
   :language: ini
   :lines: 20-27
   :dedent: 4

The order of the two ``DBFILE`` lines numbers the datasets in the index
lists of the :fit:key:`PC_ERMSE`, :fit:key:`PC_FRMSE` and
:fit:key:`PC_SRMSE_GPA` lines: ``(1)`` is the solid, ``(2)`` the added
snapshots.

.. literalinclude:: ../files/tutorial/unit7/config.train
   :language: ini
   :lines: 49-58
   :dedent: 12

The :term:`fitted values <fitted value>` and their :term:`bounds`,
:fit:algo:`NLOPT:LN_BOBYQA`, :fit:key:`MAXEVAL` and :fit:key:`STEP` are those
of Unit 2. :fit:key:`!PC_ERMSE`, :fit:key:`!PC_FRMSE` and
:fit:key:`!PC_SRMSE_GPA` each give the two datasets their own accuracy, and so
their own :term:`loss-term weight` (:ref:`nfp_targets_losses`).

Running the comparison
----------------------

The commands run in ``tutorial/unit7``, with the solid-data baseline first.

1. The first command repeats the nested fit of Unit 2 in this directory; its
   ``pot_nfp.tadah`` is the baseline. The second predicts with it on the
   solid validation snapshots, the solid test set at pressures absent from
   the training data, and the added validation snapshots:

   .. code-block:: bash

      tadah train -c ../unit2/config.train
      tadah predict -p pot_nfp.tadah -F -S -A -d ../../data/ta_md_val.tadahdb \
          ../../data/ta_md_test.tadahdb ../../data/ta_md_ext_val.tadahdb

2. The next commands use the extended data; the :term:`run` writes over the
   files of the first (:ref:`nfp_tutorial_files`). The prediction reads the
   ``pot_nfp.tadah`` of this run on the same three datasets:

   .. code-block:: bash

      tadah train -c config.train
      tadah predict -p pot_nfp.tadah -F -S -A -d ../../data/ta_md_val.tadahdb \
          ../../data/ta_md_test.tadahdb ../../data/ta_md_ext_val.tadahdb

The two runs take about three minutes in all on one processor core.

The ``tadah predict -A`` table has a column per ``-d`` dataset
(:ref:`prediction`). Each solver runs to its budget of evaluations. The
first ends with its status and the :term:`balance table` of the fit of its
best potential:

.. output: unit7,unit7_short stdout search=../unit2/config.train tol=3e-2
.. code-block:: text

   [stage 2] NLopt finished: MAXEVAL_REACHED -- maximum evaluations exhausted
       after 75 of MAXEVAL 75 evaluation(s)
   Stage 2: the solver stopped at MAXEVAL (MAXEVAL_REACHED -- maximum evaluations
       exhausted)
   [stage 2] pot_nfp.tadah:
   Fit balance: FIT LAMBDA (evidence approximation: 0.256703);
       28 coefficients, rank 26

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit7/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit7/expected.csv
   :header-rows: 1
   :widths: 60 40

Each row names the configuration of its run in its last brackets. The
RMSE rows come from the prediction after it, the others from the run's
output files (:ref:`nfp_output`).

Reading the result
------------------

The two best losses cannot be compared: they score different validation
data with different loss terms (:ref:`nfp_targets_mean`). The predictions
on the same three datasets compare the two potentials.

The baseline predicts the solid validation snapshots with errors of
14.3 meV/atom, 0.33 eV/Å and 0.81 GPa. On the added snapshots its energy
and stress errors are large, 930 meV/atom and 171 GPa, and its force error
is 1.4 eV/Å. These hot, liquid and strongly compressed states lie outside
its training data, and no term of its loss measured them.

The extended potential predicts the added snapshots with 89 meV/atom,
1.00 eV/Å and 4.5 GPa: forces and stresses within their chosen
accuracies, the energy above its own. On the solid validation snapshots its
energy and force errors, 14.8 meV/atom and 0.34 eV/Å, are about equal to
those of the baseline, and its stress error rises from 0.81 to 1.02 GPa. On
the test set, which neither run saw, its energy error rises from 18.1 to
20.7 meV/atom and its stress error falls from 1.44 to 1.03 GPa. Its force
error is about equal, 0.32 and 0.31 eV/Å.

The best values change with the data. The pair cutoff :ref:`RCUT2B`
shortens from 6.67 to 6.38 Å, still inside its bounds. The ``ETA`` of the
density rises from 0.139 to 0.163 Å\ :sup:`-2`: the many-body density
decays faster with distance. The density cutoff moves from 4.28 to 4.40 Å.

The added data hold pairs down to 1.8 Å, and the extended potential repels
more at short range than the baseline, 7.5 eV against 1.7 eV for two atoms
0.1 Å apart, but it still has no repulsive core. The energy of bcc Ta rises
under compression down to a lattice constant of 2.55 Å, against 2.60 Å for
the baseline.

How the values were chosen
--------------------------

The potential is meant for the solid MD of Units 2 to 6
(:ref:`nfp_ta_data`). The added snapshots extend its data to hotter states,
the liquid and a stronger compression than that of the solid MD. The
potential need not predict them as accurately, so their chosen accuracies
are ten times larger. A priority of 0.01 acts on each squared residual as an
error scale ten times larger (:ref:`fit_objective`). A dataset priority
below 1 is the recommended way to fit data of large residuals beside
near-equilibrium data (:ref:`fit_objective_wide_range`).

``STAGE2`` scores each validation dataset with the accuracies that the
matching training data have in the fit: those of the error scales for the
solid, ten times larger for the added snapshots.

The bounds, starting point, solver and budget are those of Unit 2. The lower
bound of the pair cutoff still reaches the seventh bcc shell of the most
compressed added cells, as the comment of the ``FIT`` lines explains. Only the
data, their priorities and the loss terms differ, so the predictions show what
the data change. The ``CONFIG`` line keeps the model of Unit 2 in one file.

What to try next
----------------

- Equal priorities, ``WDBFILE 1 1 1``, hold the added snapshots to the
  accuracy of the solid in the fit; the predictions on the three datasets
  show the effect on each.
- Unit 2's training data with this unit's validation data and ``STAGE2``
  lets the added snapshots choose the potential without being fitted: it
  tests whether validation data can replace training data.
- This unit's training data with Unit 2's validation data and ``STAGE2``
  fits the added snapshots but scores only the solid: it separates the
  effect of the training data from that of the loss terms.

Next: :ref:`nfp_examples`.
