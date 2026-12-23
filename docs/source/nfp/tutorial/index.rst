.. _nfp_tutorial:

Tutorial
========

The tutorial builds :term:`nested fits <nested fit>` of a tantalum (Ta)
potential step by step, each unit with one decision of a nested fit. It
needs a :ref:`Nested Fitting build <installation_nfp>` and the format of the
:term:`training configuration` (:ref:`config_file`); the
:ref:`nfp_quickstart` runs the nested fit of Unit 1. :ref:`nfp_ta_data`
describes the DFT data that every unit fits.

The units
---------

:ref:`nfp_unit_1`
   One :term:`fitted value` on a grid: a sweep that shows the loss over
   the whole span between its :term:`bounds`.
:ref:`nfp_unit_2`
   One accuracy per quantity sets both the error scales of the fit and the
   :term:`loss-term weights <loss-term weight>`; the number of fitted
   values sets the budget of a local :term:`solver`.
:ref:`nfp_unit_3`
   An accuracy per validation dataset, and a test set that no stage reads.
:ref:`nfp_unit_4`
   Properties of the crystal, computed by LAMMPS, as loss terms.
:ref:`nfp_unit_5`
   A global solver when no starting point is trusted, compared with a
   random baseline of the same cost.
:ref:`nfp_unit_6`
   Annealing: the hottest temperature measured once, then fixed.
:ref:`nfp_unit_7`
   Training data outside the intended use, with a lower priority and loss
   terms of their own.

.. toctree::
   :maxdepth: 1
   :hidden:

   unit1
   unit2
   unit3
   unit4
   unit5
   unit6
   unit7
   ta_data

.. _nfp_tutorial_files:

The files
---------

The :download:`files archive <../nfp-files.zip>` holds every file of the
tutorial and of the :ref:`nfp_examples`. It extracts into ``files/``, with
``tutorial/``, ``examples/``, ``data/`` and ``lammps/`` beneath it. Each
unit runs in ``files/tutorial/unitN`` (``N`` is the unit number), with the
other directories in place, and states its working directory. The paths in
its commands and files are relative to that directory; the directories its
text names are relative to ``files/``. Each unit page also offers its own
files for download.

A page with several nested fits runs them in one directory. Each
:term:`run` writes its journal, its history files and ``pot_nfp.tadah`` over
those of the run before it (:ref:`nfp_output_files`). The results of a run
are therefore read, or the directory copied, before the next run of the
page starts.

A variation of a unit runs in a copy of the unit's directory beside it, such
as ``tutorial/unit2-sbplx``. The relative paths still hold, the unit's own run
keeps its files for comparison, and later units that read the unit's files,
such as :ref:`nfp_unit_7`, read them unchanged.
