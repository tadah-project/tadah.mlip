.. _cli_example_4:

Reading the Fit Balance Table
=============================

This example shows what the :term:`balance table` of a fit tells about the
balance between energies and forces, and what a smaller
:ref:`ESIGMA <ESIGMA>` changes. It fits the energies and forces of a Ta
dataset twice: with the default error scales, and with ``ESIGMA`` ten times
smaller.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

The example applies when a fit's energies, forces or stresses miss the
accuracy asked for, and when choosing ``ESIGMA``, :ref:`FSIGMA <FSIGMA>` and
:ref:`SSIGMA <SSIGMA>`.

Files
-----

The example reads the dataset :download:`tdata.db
<../../../examples/CLI/balance_table/tdata.db>` in the example's directory:
100 cells of the Ta data of the examples (:ref:`cli_examples`).

The first fit, :download:`config.train
<../../../examples/CLI/balance_table/config.train>`, fits energies and
forces with nine :term:`linear parameters <linear parameter>` and the
default error scales:

.. literalinclude:: ../../../examples/CLI/balance_table/config.train
   :language: ini

The second, :download:`esigma.train
<../../../examples/CLI/balance_table/esigma.train>`, is the first with
``ESIGMA 0.1``:

.. literalinclude:: ../../../examples/CLI/balance_table/esigma.train
   :language: ini

Running the example
-------------------

The two fits run in the example's directory, each in under a second:

.. code-block:: bash

   tadah train -c config.train -o default.tadah
   tadah train -c esigma.train -o esigma.tadah

Expected result
---------------

The tables are those of :download:`default.balance.txt
<../../../examples/CLI/balance_table/default.balance.txt>` and
:download:`esigma.balance.txt
<../../../examples/CLI/balance_table/esigma.balance.txt>`, within two units
of the last digit printed. :ref:`fit_balance` shows both tables and
describes how to read them.

How the values were chosen
--------------------------

The eight quintic blips (``D2_Blip5 8 8``) have centres from 1 Å to the
cutoff of 5.3 Å and inverse widths from 0.15 to 2.25 per Å, 40 to 2.7 Å
wide (6/η). Each reaches past the cutoff, where ``Cut_Poly7`` takes it to
zero with continuous first, second and third derivatives (:ref:`cutoffs`).
:ref:`LAMBDA <LAMBDA>` ``0`` leaves the prior out of the balance, so the
energies and the forces share the whole sum and every effective parameter.
:ref:`BIAS <BIAS>` ``true`` adds a constant energy per atom, a linear
parameter only the energies can determine: no force depends on it. ``ESIGMA 0.1``
asks for energies ten times as accurate as the default does, at the same
force error scale.

Variations
----------

A smaller ``FSIGMA`` moves the balance to the forces instead.
:ref:`STRESS <STRESS>` ``true`` adds a stress row with its own share and
:term:`effective parameters`. A second dataset in :ref:`DBFILE <DBFILE>`
adds a row per quantity and dataset; a :ref:`WDBFILE <WDBFILE>` value
below 1 for it lowers its share and its effective parameters.
