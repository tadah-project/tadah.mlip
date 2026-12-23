.. _nfp_example_pinned_coefficients:

Fixed Linear Parameters
=======================

Fixed :term:`linear parameters <linear parameter>` suit a potential that
may meet environments denser than its training data hold, without
describing them accurately. This example fixes the linear parameters that
the training data hardly reach to chosen values. Its ``STAGE2`` fits one of them
against hot and high-pressure validation snapshots while the fit sets all
the others. It builds on the :term:`training configuration` of
:ref:`nfp_unit_2`; :ref:`nfp_search_space_coefficients` introduces the keys
it uses.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When fixing applies
-------------------

The many-body term of Unit 2's architecture has an embedding function F of
the density of an atom: a sum of blips along the density (the ``EMBEDDING``
block, :ref:`dm_embed`). A blip that no training density reaches has a
linear parameter that the training data do not determine, and one that they
reach only with its tail, a linear parameter that they barely determine.
The fit gives the first zero and the second a value that the data hardly
constrain, so above the densities of the data F follows from these values,
not from the physics. In ``examples/pinned_coefficients``
(:ref:`layout of the files <nfp_tutorial_files>`), the command below fits
:download:`Unit 2's architecture and training data
<../files/examples/pinned_coefficients/unpinned.train>` without the ``FIX``
line:

.. code-block:: bash

   tadah train -c unpinned.train -o unpinned.tadah

Its :term:`balance table` counts the linear parameters that the data do not
determine out of the rank:

.. output: pinned_coefficients stdout command=1
.. code-block:: text

   28 coefficients, rank 26

Fixing is the recommended choice for these linear parameters. A ``FIX``
line (:ref:`fitmode_fit_fix`) sets them to values from a physical argument,
here a straight continuation of the fitted linear parameters. Training rows
reach them only through the tail of one blip, so the fit of the other linear
parameters barely changes. ``STAGE2`` then fits those of them that validation
data reach.

Training on snapshots of the denser environments is the alternative when
the potential is meant to describe them (see the variations below).

Which blips the data reach depends on the densities, and so on the
many-body descriptor. The example keeps the descriptor of Unit 2's
architecture as written, not the best values of the :term:`nested fit` of
Unit 2.

Files
-----

The configuration includes :download:`Unit 2's architecture
<../files/tutorial/unit2/ta.arch>` with :ref:`CONFIG`, and its ``STAGE1``
fixes linear parameters 26 to 28 with a ``FIX`` line.
The datasets are :download:`ta_md_train.tadahdb
<../files/data/ta_md_train.tadahdb>`, :download:`ta_strain_max20.tadahdb
<../files/data/ta_strain_max20.tadahdb>`, :download:`ta_md_val.tadahdb
<../files/data/ta_md_val.tadahdb>`, :download:`ta_md_ext_train.tadahdb
<../files/data/ta_md_ext_train.tadahdb>` and :download:`ta_md_ext_val.tadahdb
<../files/data/ta_md_ext_val.tadahdb>` from :ref:`the Ta data <nfp_ta_data>`.

:download:`config.train <../files/examples/pinned_coefficients/config.train>`:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini

Its data block ``val`` holds the :term:`validation data`:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 14-21
   :dedent: 4

Its ``STAGE2`` block fits linear parameter 26:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 56-63
   :dedent: 4

Running the nested fit and prediction
-------------------------------------

The commands run in ``examples/pinned_coefficients``. The nested fit runs
first. ``tadah predict`` then measures its :term:`best potential` on the
solid validation snapshots and on ``ta_md_ext_train``: other steps of the MD
runs of ``config.train``, which the nested fit never sees. The prediction
reports energy, force and stress errors on both datasets (:ref:`prediction`;
options in :ref:`cli_predict`):

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_nfp.tadah -F -S -A -d ../../data/ta_md_val.tadahdb \
       ../../data/ta_md_ext_train.tadahdb

The three commands take a few seconds on one processor core.

The :term:`solver` runs to the budget of its :fit:key:`MAXEVAL`. The
``RESULT`` section of the journal, ``train.log`` (:ref:`nfp_output`), gives
the status, the best loss with its evaluation, and the errors of the best
potential on the snapshots of ``config.train``. Three evaluations reach the
best loss to six digits, so the evaluation it names depends on the rounding
of the build:

.. output: pinned_coefficients train.log tol=stress_rmse
.. code-block:: text

   -- RESULT --------------------------------------------------------------
     Solver status           : MAXEVAL_REACHED -- maximum evaluations exhausted
   ...
     Best ERMSE              : 197.10 meV/atom
     Best FRMSE              : 2.1105 eV/Ang
     Best SRMSE              : 25.9036 GPa

Expected result
---------------

:download:`expected.csv <../files/examples/pinned_coefficients/expected.csv>`:

.. csv-table::
   :file: ../files/examples/pinned_coefficients/expected.csv
   :header-rows: 1
   :widths: 60 40

The first five rows are linear parameters of ``unpinned.tadah``, the fit
without the ``FIX`` line (`When fixing applies`_): 20 and 25, at rho 2 and
7, which the fixed values continue, 26, which that fit sets far below its
neighbours, and 27 and 28, which it sets to zero. The best loss is 4281, at
a linear parameter 26 of -5.06 eV, between its :term:`bounds`. The :ref:`WEIGHTS` line of ``pot_nfp.tadah`` holds this
value as linear parameter 26, and the ``FIX WEIGHTS`` line of its training
record holds it with the two other fixed values (:ref:`nfp_output_best`).
The ``DIAGNOSTICS`` section of the journal reports the best value away from
the bounds (:ref:`nfp_search_space_bounds`).

With linear parameters 26 to 28 fixed, the fit of an :term:`evaluation` of
this example has no undetermined direction left. The balance table of the
best potential, which ends the run of ``tadah train``, counts the fixed
linear parameters apart, and its rank equals the number of the others
(:ref:`fit_balance`):

.. output: pinned_coefficients stdout tol=1e-2
.. code-block:: text

   [stage 2] pot_nfp.tadah:
   Fit balance: FIT LAMBDA (evidence approximation: 0.349583);
       25 coefficients (3 more fixed), rank 25

The table of ``tadah predict -A`` (:ref:`prediction`) gives the errors on
``ta_md_val``, inside the training range: 15.2 meV/atom, 0.333 eV/Å and
0.89 GPa. Training densities reach only the tail of blip 8, so these errors
are within 2 % of those of the fit of Unit 2's architecture without the
``FIX`` line, as the comment of ``config.train`` states.

On ``ta_md_ext_train`` the errors are 196 meV/atom, 2.25 eV/Å and
30.3 GPa. They are of the size of the errors that the nested fit measured
on its own snapshots (the ``RESULT`` section above): the value of linear
parameter 26 is not tuned to the steps of ``config.train``. They remain far
above the errors on the solid. ``STAGE2`` fits only one linear parameter of
F above the training densities, and the training data hold none of the
extended MD snapshots (:ref:`nfp_ta_data`). The fixed values give F a defined
course where no data reach; they do not make the potential accurate there.

As in :ref:`nfp_unit_2`, the best potential has no repulsive core: two
isolated atoms 0.1 Å apart have an energy of 2.4 eV.

How the values were chosen
--------------------------

**Which linear parameters.** The comment of ``config.train`` numbers the
linear parameters: the pair term first, then the blips of F. Blips 9 and 10
lie above the training densities and blip 8 holds them only in its tail, so
the ``FIX`` line holds their linear parameters:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 26-33,47
   :dedent: 8

Of blips 8 to 10, the densities of the 400 GPa snapshots reach the central
part of blip 8 only, so ``STAGE2`` fits linear parameter 26. Linear
parameters 27 and 28 keep their fixed values.

**Fixed values.** The values of the ``FIX`` line continue the fitted
linear parameters in a straight line:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 34-39,47
   :dedent: 8

The fixed linear parameters continue the mean increase of the fitted ones.
F of the start therefore keeps rising at about its slope over the training
densities, until the end of the grid bends it over. A straight continuation
is the choice that assumes least.

The best value of linear parameter 26 lies below its start and below the
fitted linear parameter of the blip at rho 7. The best F therefore dips
above the training densities before it rises again.

**The fitted value.** The start of the :term:`fitted value` is the fixed
value of the configuration (:ref:`nfp_search_space_parameters`):

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 58-63
   :dedent: 8

The index names the linear parameter as the ``FIX`` line numbers it
(:ref:`nfp_search_space_coefficients`). The bounds leave the start near the
middle between them, about ten increments of the fitted linear parameters
either side.

**Loss terms.** The :term:`loss-term weights <loss-term weight>` of
:fit:key:`PC_ERMSE`, :fit:key:`PC_FRMSE` and :fit:key:`PC_SRMSE_GPA` come
from the accuracies of Unit 2 (:ref:`nfp_targets_losses`). The loss then
measures the errors on the snapshots against the accuracies that the error
scales of the fit express (:ref:`fit_objective`).

**Solver and budget.** :fit:algo:`NLOPT:LN_BOBYQA` builds a quadratic
model of the loss from its first evaluations (:ref:`nfp_choosing_local`).
The loss is close to a parabola in linear parameter 26, so the model is
nearly exact:

.. literalinclude:: ../files/examples/pinned_coefficients/config.train
   :language: ini
   :lines: 74-82
   :dedent: 12

:fit:key:`STEP <SOLVER.STEP>` 0.25 suits a start that is a guess
(:ref:`nfp_choosing_step`). :fit:algo:`!NLOPT:LN_BOBYQA` draws no random
numbers, so the :fit:block:`SOLVER` block sets no seed
(:ref:`nfp_optimizer_block_threads`).

Variations
----------

``FIT WEIGHTS (26,27) -20 20``, with a larger :fit:key:`MAXEVAL`, fits
linear parameter 27 as well. The snapshots reach only the flank of blip 9,
so they constrain that linear parameter weakly, and its fixed value is the
safer choice.

Fixing a linear parameter whose blip the training densities reach, such as
that of the blip at rho 4, changes the whole potential. The free linear
parameters compensate for the fixed value inside the training range, and
fitting it in ``STAGE2`` moves the fit of every other linear parameter.

Training on ``ta_md_ext_train`` as well determines from data the linear
parameters of the blips that its densities reach. With the descriptor as
written, these are all blips except blip 10. The fit to the solid then
changes; :ref:`nfp_unit_7` shows that trade-off with the same datasets.

With other descriptor values, such as the best values of the nested fit of
Unit 2, the densities of the data change, and with them the blips that no
training density reaches. A ``tadah train`` of that configuration counts
them in the same way, without naming them.
