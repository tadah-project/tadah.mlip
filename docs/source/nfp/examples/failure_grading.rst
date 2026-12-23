.. _nfp_example_failure_grading:

Failed Evaluations and Their Grading
====================================

A failure check suits a property that decides whether a potential is usable
at all: a candidate that fails it is rejected, and the :term:`solver` goes on
among the others. This example adds such a check to the :term:`nested fit`
of :ref:`nfp_unit_2`: a candidate whose compressed crystal shows a negative
pressure fails. It uses the configurations and datasets of
:ref:`nfp_unit_2` and the cohesive-energy script of :ref:`nfp_unit_4`;
:ref:`nfp_targets_failures` describes failed
:term:`evaluations <evaluation>`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

The :term:`bounds` of :ref:`nfp_unit_2` can hold candidates that fit
the validation data well and still fail for a perfect crystal under
compression. The data of :ref:`nfp_unit_2` are molecular dynamics snapshots
of the solid at 0 to 250 GPa and crystals compressed along one axis. A
perfect crystal compressed into that range of pressures, or beyond it up to
the 395 GPa of the smallest cell of the check (:ref:`nfp_ta_data`), can
contract further on its own: its pressure is negative. The validation errors do not show it, and such a potential is
unusable for compression or shock simulations.

A property that only makes a potential worse, not unusable, belongs in the
loss as a term instead (:ref:`nfp_targets_scripts`).

Files
-----

The example reuses :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>`, and the data blocks and ``STAGE1`` of
:download:`Unit 2's configuration <../files/tutorial/unit2/config.train>`,
with their :ref:`datasets <nfp_unit_2>`.
The property script is :download:`ecoh_a0.in <../files/lammps/ecoh_a0.in>`
from :ref:`nfp_unit_4`.

:download:`config.train <../files/examples/failure_grading/config.train>`:

.. literalinclude:: ../files/examples/failure_grading/config.train
   :language: ini

:download:`failprobe.in <../files/lammps/failprobe.in>`:

.. literalinclude:: ../files/lammps/failprobe.in
   :language: none

Running the nested fit
----------------------

The command runs in ``examples/failure_grading`` (:ref:`layout of the files
<nfp_tutorial_files>`):

.. code-block:: bash

   tadah train -c config.train

The :term:`run` takes under a minute on one processor core.

The check
---------

``failprobe.in`` builds nine body-centred cubic (bcc) cells, with lattice
constants from 2.70 to 3.10 Å, and computes the pressure of each without
relaxing it. ``S`` adds up the magnitudes of the negative pressures, in GPa:

.. literalinclude:: ../files/lammps/failprobe.in
   :language: none
   :start-at: thermo_style
   :end-at: variable        S equal

``S`` is 0 when every cell pushes outwards, as the DFT cells of that range
do (:ref:`nfp_ta_data`). The upper end of the range is the lower bound of the
:fit:key:`--hotvar <PC_LAMMPS.--hotvar>` range of the ``ecoh_a0.in`` line,
so no cell is larger than the lattice constant of a potential that passes
that range.

The :fit:key:`PC_FAILPROBE` line runs the check first in each evaluation,
with ``S`` as its first :fit:key:`--outvar <PC_LAMMPS.--outvar>`:

.. literalinclude:: ../files/examples/failure_grading/config.train
   :language: ini
   :start-at: PC_FAILPROBE
   :end-at: --s0
   :dedent: 12

:fit:key:`--gate` ``0`` fails every evaluation whose ``S`` is above 0, that
is, with a negative pressure in any cell. ``ecoh_a0.in`` then does not run,
and the evaluation scores a failure loss. The line adds no loss term:
``S`` changes no loss of an evaluation that passes the check.

Expected result
---------------

:download:`expected.csv <../files/examples/failure_grading/expected.csv>`:

.. csv-table::
   :file: ../files/examples/failure_grading/expected.csv
   :header-rows: 1
   :widths: 60 40

The best potential, with a loss of 12.97, passes the check: none of
the nine cells has a negative pressure.

In this run the check rejects 2 candidates, the row ``Graded failures``.
The journal ``train.log`` warns of the first five rejections, each with
``S`` and the count so far; the first:

.. output: failure_grading train.log tol=1e-2

.. code-block:: text

   WARNING   eval 6: the PC_FAILPROBE value 2262.697661223702 is above its --gate
       0: the evaluation fails, and its other scripts stop (1 evaluation stopped by
       --gate so far)

The ``DIAGNOSTICS`` section of ``train.log`` counts every failed
evaluation, by kind. Both are of kind D, a potential rejected as unusable.
Kind A counts the rejections of the
:fit:key:`--hotvar <PC_LAMMPS.--hotvar>` range of the ``ecoh_a0.in`` line:
there are none.

.. output: failure_grading train.log

.. code-block:: text

     Graded failures         : 2  (2.7%)
       A=0 (a --hotvar value outside its range)
           B=0 (a script or PC_OBSERVABLE term failed)
           C=0 (a simulation did not finish)
           D=2 (a potential rejected as unusable)
     Unusable losses         : 2  (2.7%)

``stage2_outvar.tadah`` records ``S`` for every evaluation, and
:fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>` in place of ``Ecoh`` and ``a0`` for a
rejected one. The loss of a rejected evaluation, the last column of
``stage2_loss.tadah``, lies a little below
:fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>` and grows with ``S``
(:ref:`nfp_output`).

The loss is the mean of five terms here and of three in :ref:`nfp_unit_2`,
so the two best losses are not comparable (:ref:`nfp_targets_mean`). The
``RESULT`` section of each journal gives the validation errors of its best
potential, and those are comparable.

As in :ref:`nfp_unit_2`, the best potential has no repulsive core: two
isolated atoms 0.1 Å apart have an energy of 1.7 eV.

How the values were chosen
--------------------------

The :term:`fitted values <fitted value>` and their bounds, the accuracies of
the metrics, the solver, :fit:key:`MAXEVAL` and :fit:key:`STEP` are those of
:ref:`nfp_unit_2`, so the check, the failure handling and the two property
terms are the only changes.

:fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>` ``1e4`` lies far above the loss of any
usable candidate. Each term is the squared ratio of an error to its accuracy
(:ref:`nfp_targets_losses`), so a loss of ``1e4`` means errors about 100
times the chosen accuracies. Both script lines take its value, as every
line of the block does (:ref:`nfp_targets_mean`). On the
:fit:key:`PC_FAILPROBE` line it is the
:fit:key:`--failscore <PC_LAMMPS.--failscore>`: an ``S`` of 1e4 GPa or more
counts as a failed probe and gives the highest loss of a rejection.

A failed evaluation gives :fit:algo:`NLOPT:LN_BOBYQA` a finite stand-in for
its loss (the :fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>` entry). Once a usable
loss exists, the stand-in does not depend on the size of
:fit:key:`!FAILSCORE <OBJECTIVE.FAILSCORE>`, which sets which losses count as
failures and the losses the records show.

:fit:key:`FAILSCORE_GRADING` ``ON`` orders the evaluations that the check
rejects by ``S``: a candidate that misses by little scores lower than one
that misses by much. An ``a0`` outside the
:fit:key:`--hotvar <PC_LAMMPS.--hotvar>` range is graded by its distance to
the range instead. :fit:key:`--gate` rejects under ``ON`` and ``OFF``
alike.

:fit:key:`!--s0` ``400`` sets the scale of ``S`` in the graded loss: an
``S`` of 400 GPa gives a loss half-way between the lowest and the highest
loss the check gives. That is about the largest DFT pressure in the range of
the check. It spreads the losses of the rejected evaluations, and with them
the stand-ins the solver is given, so another :fit:key:`!--s0` can change
the path of the solver. The check itself does not depend on it.

:fit:key:`WORKERS` ``1`` runs the scripts one after the other, so the check
finishes before ``ecoh_a0.in`` starts and a rejection saves that script.

Variations
----------

Under :fit:key:`FAILSCORE_GRADING` ``OFF`` a candidate that the check
rejects still fails, with the loss :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>`, and
the solver is given stand-ins that do not tell such failures apart.

Without :fit:key:`--gate` the line records ``S`` in ``stage2_outvar.tadah`` and
fails an evaluation only when the probe itself fails (the
:fit:key:`PC_FAILPROBE` entry). Nothing then keeps a potential whose
compressed cells show a negative pressure from becoming the best potential.

A property script can report its own violation, such as an unstable
crystal after a relaxation, through :fit:key:`--failvar` on its
:fit:key:`PC_LAMMPS` line. A value above 0 fails the evaluation, and the
graded loss grows with it. A cap on a validation error rejects without a
script: ``--skip-above 40`` on the line ``PC_ERMSE (2) 0 0.25`` of
:ref:`nfp_unit_3` rejects a candidate whose energy error on the vacancy
snapshots is above 40 meV/atom (:fit:key:`--skip-above`). That error is
2.12 eV on a 53-atom cell, 71 % of the vacancy formation energy
(:ref:`nfp_ta_reference`): such a potential cannot place the energy of a
vacancy. With :fit:key:`!PC_LAMMPS` lines, the cap also skips their
scripts (:ref:`nfp_targets_rejection`).

With :fit:key:`WORKERS` ``2`` the check and ``ecoh_a0.in`` start together.
Under :fit:key:`PC_ISOLATION` ``PROCESS`` a rejection stops ``ecoh_a0.in``
if it is still running; under ``THREAD``, the only mode of the MPI build, it
runs to its end. A rejected evaluation can then record ``Ecoh`` and ``a0``,
and the solver can take another path; the evaluation fails all the same.
