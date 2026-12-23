.. _fit_data:

The Data of a Fit
=================

This page shows how a training configuration names the data of a fit: its
:term:`data blocks <data block>`, the :term:`training data` and
:term:`validation data` of each :term:`stage`, and the transforms that the
run applies to the data once it has read them. It assumes
:ref:`fitmode`; the format of a dataset is in :ref:`dataset`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _fit_data_blocks:

Data blocks
-----------

A ``DATA`` block of the ``FITMODE`` block (:fit:block:`DATA`) lists
datasets on :fit:key:`DBFILE <DATA.DBFILE>` lines, with the
:term:`data settings <setting>` that apply to them: the priorities of
the datasets (:fit:key:`WDBFILE <DATA.WDBFILE>`), the outlier filters
(:fit:key:`EFILTER <DATA.EFILTER>`, :fit:key:`FFILTER <DATA.FFILTER>`)
and :fit:key:`ZERO_COM_FORCE <DATA.ZERO_COM_FORCE>`. Several ``DBFILE``
entries add up, in the order of the file, and each entry is one dataset.

A plain fit of one block needs nothing more: that block is the training
data of ``STAGE1``. A ``FITMODE`` block of two data blocks or more gives
each an :fit:key:`ID <DATA.ID>`, by which the stages name the blocks they
read. The two blocks of :ref:`nfp_unit_1` keep the training and the
validation data apart:

.. literalinclude:: nfp/files/tutorial/unit1/config.train
   :language: ini
   :lines: 7-8,10-13,16-17
   :dedent: 4

One block for each role is the recommended layout: the settings of a block
then hold for one role, and a block that no stage reads is refused.

.. _fit_data_roles:

Training and validation data
----------------------------

A stage reads data blocks in one of two roles. The blocks of its
:fit:key:`TRAINING <STAGE.TRAINING>` line are its training data: its fit
minimises their residuals (:ref:`fit_objective`). The blocks of its
:fit:key:`VALIDATION <STAGE.VALIDATION>` line are its validation data: the
run predicts them to score each :term:`evaluation` of a nested fit, and
never fits them. A line of several IDs joins their blocks in its order,
which numbers the datasets for a loss term of one dataset, such as
``PC_ERMSE (2)`` (:ref:`nfp_targets_datasets`).

``STAGE1`` reads training data, unless its line is ``TRAINING NONE``.
Without a ``TRAINING`` line it reads the one data block of a ``FITMODE``
block that holds one; with two blocks or more the line is required.
``STAGE2`` of a nested fit reads validation data when its loss measures
them: its default loss terms and a validation metric, such as
``PC_ERMSE``, need its ``VALIDATION`` line. A loss of
:fit:key:`PC_LAMMPS` and :fit:key:`PC_OBSERVABLE` lines alone needs none
(:ref:`nfp_targets_scripts`). The ``STAGE2`` of :ref:`nfp_unit_1` reads
the block ``val``:

.. literalinclude:: nfp/files/tutorial/unit1/config.train
   :language: ini
   :lines: 18-22
   :dedent: 4

A file has one role in a nested fit: a dataset that is training data of
``STAGE1`` and validation data of ``STAGE2`` is refused, even from two
blocks. ``WDBFILE`` and ``ZERO_COM_FORCE`` act on training data alone, and
a block that only a ``VALIDATION`` line reads refuses them; its filters
apply. :ref:`nfp_targets_validation` describes how to choose the
validation data.

.. _load_transforms:

Load-time data transforms
-------------------------

The run reads its data once, when it starts, and prepares them in this
order: the outlier filters of each data block, the length rescale
:ref:`LSCALE`, the energy shift (below) and the ``ZERO_COM_FORCE`` of each
block of training data. The filters therefore compare the energies and
forces of the data as written, before ``LSCALE`` and the energy shift.

``LSCALE`` and the energy shift belong to the model, its length scale and
its energy reference: they are key lines of the potential, which
``tadah predict`` applies to the data it predicts (:ref:`prediction`). The
run applies both to every block it reads, its validation data too, and
determines the energy shift once, from all its training data. The filters
and ``ZERO_COM_FORCE`` prepare only the data of the run: the potential
lists them in its :ref:`training record <training_record>`, and no other
run takes them from it.

Every evaluation of a nested fit fits the data so prepared. A key of these
transforms therefore keeps one value in every evaluation, and a ``FIT``
line that names one is refused.

Energy reference
~~~~~~~~~~~~~~~~

The energy shift subtracts a reference energy of each element from the
energies of the data, so that the potential fits the energies relative to
it. One of three keys gives it, and the data decide which:

- **isolated-atom energies in the data:**
  :fit:key:`ESHIFT_ATOM <FITMODE.ESHIFT_ATOM>`, so that the potential fits
  cohesive energies;
- **several compositions, no isolated atoms:**
  :fit:key:`ESHIFT_DBATOM <FITMODE.ESHIFT_DBATOM>`, which fits one energy
  per element to the energies of the structures;
- **known reference energies:** :ref:`ESHIFT`, one value after the name of
  each element (``ESHIFT Nb -10.2 Ta -11.9``).
