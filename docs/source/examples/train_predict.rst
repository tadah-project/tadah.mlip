.. _cli_example_1:

Training and Prediction
=======================

This example fits a two-body potential to the energies of 1,000 Ta
structures with ``tadah train`` and checks it with ``tadah predict``. It
needs the format of the training configuration (:ref:`config_file`) and of
the dataset (:ref:`dataset`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

The example applies to a first fit of a large dataset: the energies
alone, with a small two-body basis. Its error is the baseline that forces,
stresses or a many-body term are measured against.

Files
-----

The files are in the example's directory, ``examples/CLI/train_predict``
of the repository. The dataset ``tdata.db`` (6.4 MB) holds 1,000 cells of
the Ta data of the examples (:ref:`cli_examples`): every tenth cell of a
set of 10,001, from the third. The training
configuration, :download:`config.train
<../../../examples/CLI/train_predict/config.train>`, fits their energies:

.. literalinclude:: ../../../examples/CLI/train_predict/config.train
   :language: ini

Running the example
-------------------

The fit and the prediction run in the example's directory, each in a few
seconds on one core:

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_single.tadah -d tdata.db -A

The files each command writes are in its help (:ref:`cli_train`,
:ref:`cli_predict`).

Expected result
---------------

The balance table of the fit is that of :download:`pot_single.balance.txt
<../../../examples/CLI/train_predict/pot_single.balance.txt>`, within two units
of the last digit printed:

.. literalinclude:: ../../../examples/CLI/train_predict/pot_single.balance.txt
   :language: text

The RMSE of the energies is 0.44 meV/atom, and ``tadah predict -A`` prints
the same on the dataset. All five :term:`linear parameters <linear
parameter>` are determined by the energies (their ``gamma`` is 5), and the
share of the prior is negligible.
The columns of the table are explained in :ref:`fit_balance`.

How the values were chosen
--------------------------

The energies alone are fitted: the forces would add 162,000 force
components to the fit and make the run much longer. Four quintic blips
(``D2_Blip5 4 4``) with centres from 1 Å to the cutoff of 5.0 Å cover the
first three neighbour shells of bcc Ta with four linear parameters. Their
inverse widths, 0.15 to 1.5 per Å, make them 40 to 4 Å wide (6/η), so each
reaches past the cutoff, where ``Cut_Poly7`` takes it to zero with
continuous first, second and third derivatives (:ref:`cutoffs`).
:ref:`BIAS <BIAS>` ``true`` adds a constant energy per atom, so the blips
need not carry the cohesive energy. :ref:`LAMBDA <LAMBDA>` ``1e-7`` is a
small ridge that leaves the fit to the data.

Variations
----------

A :ref:`FORCE <FORCE>` ``true`` line in the ``OBJECTIVE`` block fits the
forces too, at a much longer run. ``tadah data split`` divides the
dataset into two files, so that one trains the potential and ``tadah
predict -A`` measures its error on structures outside the fit
(:ref:`cli_data_split`). A many-body term (:ref:`cli_example_3`) beside the
two-body one gives the form of the Quick Start potential.
