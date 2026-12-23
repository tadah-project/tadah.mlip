.. _potential_file:

The Potential File
==================

This page describes the potential file: its key lines, its training record,
the precision of its numbers and how a file without the format line is
written in the current format.
:ref:`training_page` describes the run that writes it, and
:ref:`retrain_from_potential` how a copy of it trains the model again.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Key lines
---------

A potential is a plain text file. Its first line is the format line,
``POTENTIAL_FORMAT 1`` (:ref:`POTENTIAL_FORMAT`). Each key line has the
syntax of a line of the :term:`training configuration` (:ref:`config_file`),
and the key lines after the format line hold the :term:`architecture` of
the potential, of four kinds:

#. **the model**: the elements, the descriptors with their
   :term:`nonlinear parameters <nonlinear parameter>`, and the regression
   model;
#. **the linear parameters**: :ref:`WEIGHTS`, and what the fit derives
   from the data with them, such as the basis vectors of a non-linear
   kernel;
#. **the length scale and the energy reference**: :ref:`LSCALE` and the
   ``ESHIFT`` that the run resolved (:ref:`load_transforms`).
#. **the core**: the :ref:`CORE` lines of the configuration, a fixed
   repulsion at the shortest distances with no fitted parameter, which
   every reader of the potential adds to the model; it does not keep atoms
   apart at middle distances, where only data shape the model.

The key lines of the Quick Start potential, :download:`pot.tadah
<quickstart/pot.tadah>`, are an example. Its many-body term is a
``DESCRIPTOR`` block (:ref:`dm_embed`): the potential holds the block, with
every field of it, the defaults among them, before the key lines, and its
line ``TYPEMB @ta`` names the block.

.. _training_record:

Training record
---------------

The comment lines from ``# --- training record`` to
``# --- end of training record ---`` are the training record. That of a
potential that ``tadah train`` writes holds the ``FITMODE`` block as the
run resolved it: every setting of the fit with its value, the defaults
among them. The :term:`balance table` of the fit ends it
(:ref:`fit_balance`). The start of the record of the Quick Start fit, run
with ``-v 0``:

.. code-block:: ini

   # --- training record (no key is read from it) ---
   # FITMODE
   #     STRATEGY SINGLE
   #     VERBOSE 0
   #     NUMERIC 18
   #     OUTFILE pot_single.tadah
   #     ...

The settings of the fit, such as the error scales and ``LAMBDA``, stand
there alone: no key line holds one. Without the leading ``#`` of each line,
the block is the ``FITMODE`` block of a configuration of the same fit.

**No key is read from the record.** Every program that reads the keys of
the potential skips its comment lines, so the potential loads, predicts and
retrains as it would without the record.

.. _pot_number_format:

Number format
-------------

The numbers of the key lines are exact by default: the potential read back
is the one fitted. A value given as ``RCUT2B 5.3``, as in the Quick Start,
is written as ``RCUT2B 5.29999999999999982``, the double nearest to 5.3. A
:ref:`NUMERIC` below 17 rounds the numbers, and a WARNING says that the
potential written differs from the one fitted; the entry of ``NUMERIC``
lists the keys that are always written exactly.

.. _potential_upgrade:

Upgrading a potential
---------------------

``tadah upgrade`` (:ref:`cli_upgrade`) writes a potential file without the
format line, which every reader of a potential refuses
(:ref:`POTENTIAL_FORMAT`), in the current format. In the directory of
:file:`old.tadah`,
the command below writes :file:`pot.tadah`:

.. code-block:: bash

   tadah upgrade -p old.tadah -o pot.tadah

The key lines of :file:`pot.tadah` are those of the model of
:file:`old.tadah`, value for value, except the lines that the help of the
command lists: :file:`pot.tadah` gives the energies, forces and stresses of
the model of :file:`old.tadah`. A ``DM_REAM`` potential without
:ref:`RHOFORM` gets the line ``RHOFORM SIGNED``, the density form of its fit.

The training record of :file:`pot.tadah` holds the settings of the fit that
:file:`old.tadah` gives, as a ``FITMODE`` block marked as reconstructed, and
names what the file does not tell, such as stage 2 of a nested fit. The
report of the command names each line of :file:`old.tadah` that
:file:`pot.tadah` does not hold, and the reason.
