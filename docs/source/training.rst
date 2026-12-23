.. _training_page:

Training
========

This page shows how ``tadah train`` fits a potential: the two parts of its
:term:`training configuration`, the steps of a :term:`plain fit`, the check
of a configuration before a run, how a configuration is written in the
current form, what the run prints and how a fit starts from a potential. It
assumes the first run of :ref:`training`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _training_configuration:

The training configuration
--------------------------

.. code-block:: bash

   tadah train -c config.train

The run reads one training configuration (``-c``; its format in
:ref:`config_file`, the options in :ref:`cli_train`). It has two parts:

- the :term:`architecture`: the lines outside the ``FITMODE`` block, which
  say what the potential is: its elements, its descriptors, its model, and
  its ``LSCALE`` and ``ESHIFT`` (keys in :ref:`ConfigSection`). The
  potential that the run writes holds them (:ref:`potential_file`);
- the ``FITMODE`` block, which says how the fit gives the parameters their
  values: its strategy, its data and its stages (:ref:`fitmode`).

Configurations that fit one architecture are best given it as a file of
its own, which each includes with :ref:`CONFIG`: a change of a descriptor
then reaches every fit. The configurations of nested fitting are written
so, with ``ta.arch`` (:ref:`nfp_quickstart`).

.. _training_plain_fit:

A plain fit
-----------

Under ``STRATEGY SINGLE``, the default, the run is a plain fit, with these
steps in this order:

#. loading the datasets of its data blocks (:ref:`fit_data`), and the
   load-time data transforms (:ref:`load_transforms`);
#. the start report (:ref:`fitmode_start_report`);
#. the check of the descriptors against the data, when
   :fit:key:`AUDIT <FITMODE.AUDIT>` asks for it;
#. the fit of ``STAGE1``, which minimises the sum of :ref:`fit_objective`;
#. writing the potential, ``pot_single.tadah`` or the file that ``-o``
   or ``OUTFILE`` names (:ref:`potential_file`).

Under ``STRATEGY NFP`` the run is a :term:`nested fit`, which also chooses
values that a fit does not determine, such as a cutoff
(:ref:`nested_fitting`).

.. _training_dry_run:

Checking a configuration
------------------------

With ``--dry-run`` the run reads the configuration and its data, makes
every check that it makes before its first stage and prints the start
report, then stops: it executes no stage and writes no file
(:ref:`cli_train`). The checks of a nested fit include those that the fit
of each evaluation would make, so that no evaluation is spent on a
configuration that every fit refuses. A configuration is best checked this
way before a long run; in its directory, the command below checks
``config.train``:

.. code-block:: bash

   tadah train -c config.train --dry-run

.. _config_upgrade:

Upgrading a configuration
-------------------------

``tadah upgrade --config`` (:ref:`cli_upgrade`) writes a training
configuration with each deprecated and retired item replaced where a rule
converts it. In the directory of ``old.train``, the command below writes
``config.train``:

.. code-block:: bash

   tadah upgrade --config old.train -o config.train

The lines of ``config.train`` are those of ``old.train``, byte for byte,
comments included, except the lines of the items converted, which the
report of the command names. An item that the command does not convert is
kept as it is, and the command lists it with its conversion or the reason.
The files that ``old.train`` includes with :ref:`CONFIG` are not changed:
each is upgraded by a command of its own.

.. _train_outputs:

What the run prints
-------------------

Before its first stage the run prints the start report, which ``-v 0``
leaves out. After the fit it prints the :term:`balance table` of the fit
(:ref:`fit_balance`). Its ``r/sigma`` column shows whether each quantity
reaches the accuracy that its :term:`error scale` states. The table gives
the errors on the training data; ``tadah predict -A`` on a dataset that
the fit has not seen gives the errors of the potential on other data
(:ref:`prediction`).

.. _retrain_from_potential:

Retraining from a potential
---------------------------

A potential holds the architecture alone: no potential that ``tadah``
writes has a ``FITMODE`` block. A configuration that includes the
potential with :ref:`CONFIG` and holds a ``FITMODE`` block trains the same
model on other data, and leaves the potential unchanged.
:download:`retrain.train <quickstart/retrain.train>` is such a file for
the Quick Start's ``pot.tadah`` (:ref:`quickstart_lammps`), ``db.train``
(:ref:`training`) and ``db.predict`` (:ref:`prediction`):

.. literalinclude:: quickstart/retrain.train
   :language: ini

In the directory of the potential and the datasets, the command below
retrains it:

.. code-block:: bash

   tadah train -c retrain.train -o pot2.tadah

A key of the architecture, such as :ref:`BIAS` or :ref:`RCUT2B`, is
changed by editing its line in a copy of the potential, which the
configuration includes in its place.

A retrain keeps the architecture of the potential: its descriptors, its
``LSCALE`` and its ``ESHIFT`` (:ref:`ESHIFT` says how a retrain derives
another). It fits its own linear parameters (:ref:`WEIGHTS`), unless ``FIX``
lines hold those of the potential (:ref:`fitmode_fit_fix`). The settings
of the run that wrote the potential are in its training record, from which
no key is read (:ref:`training_record`). The block of the configuration
states the settings of the retrain, and a setting that it does not state
is at its default: ``retrain.train`` states the two settings of the Quick
Start fit that are not, ``LAMBDA`` and ``STRESS``.

A nested fit starts from a potential in the same way: the key lines of
the potential give the architecture and the start of the solver of
``STAGE2`` (:ref:`nfp_search_space`). ``METHOD WARM`` of an ``INIT`` block
takes the :term:`fitted values <fitted value>` from a potential, not its
architecture
(:ref:`nfp_optimizer_block_initialisation`).
