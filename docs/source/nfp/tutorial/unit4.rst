.. _nfp_unit_4:

Unit 4: Properties from LAMMPS
==============================

This unit adds six properties of the body-centred cubic (bcc) crystal to the
loss of :ref:`nfp_unit_3`; LAMMPS computes them for every candidate potential.
For C44 and the vacancy formation energy to reach their DFT values, the unit
also adds strained crystals and relaxed vacancy cells to the training data and
gives the pair term a finer grid; compressed crystals and a fixed core make the
energy rise as atoms come closer. It uses :ref:`the Ta data <nfp_ta_data>` and
needs a :ref:`Nested Fitting build <installation_nfp>`, which includes LAMMPS.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

What this unit adds
-------------------

The validation data of Unit 3, snapshots of MD and compressed crystals, do
not measure the vacancy formation energy (Evf) or the elastic constants. The
unit therefore adds six properties to the loss: the cohesive energy (Ecoh),
the lattice constant (a0), Evf, C11, C12 and C44. Compared with Unit 3,
``STAGE2`` adds:

- :fit:key:`PC_LAMMPS` lines: a LAMMPS script with the candidate potential per
  line, a :term:`loss term` per property (:ref:`nfp_targets_scripts`);
- a time limit for each section of a script,
  :fit:key:`PC_SCRIPT_TIMEOUT <OBJECTIVE.PC_SCRIPT_TIMEOUT>`.

A loss term moves a property only as far as the :term:`fitted values
<fitted value>` can move it. The linear parameters, and with them C44, follow
from the training data. The MD cells keep their cubic shape: they hold no
shear of the crystal near equilibrium. The vacancy-MD cells do hold the
vacancy, but a fit of Unit 3's form to their forces leaves Evf about 2 eV
below DFT. Three changes give the fit that information and the freedom to use
it:

- the elastic-response cells (:ref:`nfp_ta_data`) in the training data, with
  a :term:`priority` of 6000 (:fit:key:`WDBFILE <DATA.WDBFILE>`);
- the relaxed vacancy cells, the calculations of the DFT Evf, with a priority
  of 300;
- 25 pair blips 3/16 Å apart in place of Unit 3's 17 blips 0.25 Å apart.

Compressed bcc cells at priority 1e-4 and a fixed core (:ref:`CORE`) give
the potential an energy that rises as atoms come closer
(:ref:`nfp_unit_4_short_range`).

The starting point, the potential of this training configuration at the start
values, has an Evf of 2.794 eV against the DFT 2.9873 eV and a C44 of
76.3 GPa against 74.8 GPa (``Start`` rows below).

Files
-----

The :term:`architecture` is Unit 3's with the finer pair grid and the core, and
the same start values:

:download:`ta.arch <../files/tutorial/unit4/ta.arch>`:

.. literalinclude:: ../files/tutorial/unit4/ta.arch
   :language: ini

The :term:`nested fit` reuses the validation data and ``STAGE1`` of
:download:`Unit 3's configuration <../files/tutorial/unit3/config.train>`;
:ref:`Unit 3 <nfp_unit_3>` links their datasets. The training data add
:download:`ta_elastic.tadahdb <../files/data/ta_elastic.tadahdb>`,
:download:`ta_vac_relax.tadahdb <../files/data/ta_vac_relax.tadahdb>` and
:download:`ta_eos_short.tadahdb <../files/data/ta_eos_short.tadahdb>`.
``STAGE2`` is Unit 3's, with the lines of the properties:

:download:`config.train <../files/tutorial/unit4/config.train>`:

.. literalinclude:: ../files/tutorial/unit4/config.train
   :language: ini

The scripts in ``lammps`` (:fit:topic:`LAMMPS_SCRIPT`) compute each property as
the DFT value was computed (:ref:`nfp_ta_reference`).

:download:`ecoh_a0.in <../files/lammps/ecoh_a0.in>`:

.. literalinclude:: ../files/lammps/ecoh_a0.in
   :language: none

:download:`vacancy.in <../files/lammps/vacancy.in>`:

.. literalinclude:: ../files/lammps/vacancy.in
   :language: none

:download:`elastic.in <../files/lammps/elastic.in>`:

.. literalinclude:: ../files/lammps/elastic.in
   :language: none

Running the nested fit and prediction
-------------------------------------

The commands run in ``tutorial/unit4``.

1. The nested fit takes about two minutes on one processor core:

   .. code-block:: bash

      tadah train -c config.train

2. The best potential is tested on the MD snapshots of ``ta_md_test.tadahdb``,
   as in :ref:`nfp_unit_3`:

   .. code-block:: bash

      tadah predict -p pot_nfp.tadah -d ../../data/ta_md_test.tadahdb -F -S -A

Expected result
---------------

:download:`expected.csv <../files/tutorial/unit4/expected.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit4/expected.csv
   :header-rows: 1
   :widths: 60 40

The loss falls from 12.801 at the start to 10.893. All six properties lie
within their accuracies: Evf at 2.752 eV, 0.24 eV below DFT; C11, C12 and
C44 at 262.3, 162.0 and 75.6 GPa; Ecoh and a0 at their DFT values. RCUT2B
ends on its lower bound, 6.0 Å. The test errors are 18.0 meV/atom,
0.402 eV/Å and 0.987 GPa.

The validation terms now make up most of the loss. The journal's last
``BEST`` entry names the five largest terms with their parts of the loss and
shares:

.. output: unit4 train.log tol=1e-2
.. code-block:: text

   BEST       top: ERMSE[1]=5.18e+00(47.6%)
       SRMSE_GPA_global=1.68e+00(15.4%)  ERMSE[2]=1.49e+00(13.7%)
       ERMSE[3]=1.02e+00(9.3%)  FRMSE[2]=8.05e-01(7.4%)

Reading the result
------------------

``stage2_outvar.tadah`` holds the properties of every evaluation, the start
first (:ref:`nfp_output_histories`). The ``RESULT`` part of the header of
``pot_nfp.tadah`` gives each property of the best potential with its loss term
(:ref:`nfp_output_best`), and ``stage2_hotvar.tadah`` its relaxed a0
(:ref:`nfp_output_files`).

``pair_style tadah`` evaluates a potential of one ``DM_Embed`` term from
tables (:ref:`EAMFAST`, :ref:`lammps_tables`). MD of 2000 atoms with this
potential takes 1.23 µs per atom and step on one core of an AMD Zen 2
processor; without its ``CORE`` line it takes the same time.

.. _nfp_unit_4_short_range:

Short range
~~~~~~~~~~~

No MD or vacancy cell of the training data holds a pair of atoms closer than
2.13 Å. The compressed bcc cells hold pairs from 1.73 Å: the potential is
fitted down to that distance. The core is the screened nuclear repulsion of
:ref:`CORE`, whole below 1.2 Å and switched off between 1.2 and 2.1 Å; the
fit leaves it as it is and fits the model to the data less the core. The core
makes the energy rise below 1.73 Å, where no data hold the model. The
compressed cells fill the hole that the model leaves between 1.5 and 2.3 Å:
with the core and without these cells, two atoms have an energy of -108 eV at
1.54 Å, and the bcc energy falls again below a = 2.26 Å.

The table gives the two curves of the best potential, from ``tadah predict``
on grids of 0.02 Å: the energy of two atoms at a distance r, and that of bcc
Ta per atom at a lattice constant a. Each rises at every step below its
minimum, down to r = 1.0 Å and a = 2.0 Å, where DFT gives 70.40 eV/atom.

:download:`short_range.csv <../files/tutorial/unit4/short_range.csv>`:

.. csv-table::
   :file: ../files/tutorial/unit4/short_range.csv
   :header-rows: 1
   :widths: 60 40

How the values were chosen
--------------------------

Each :fit:key:`--varloss` names a variable of its script, its target (the DFT
value) and its :term:`loss-term weight`, :math:`1/a^2` for an accuracy
:math:`a` in the unit of the property (:ref:`nfp_targets_losses`). The
accuracies are 0.1 eV/atom for Ecoh, 0.01 Å for a0, 1/√10 eV (about 0.32 eV)
for Evf and 10 GPa for each elastic constant.

The accuracies of Ecoh and a0 are 1.2 % and 0.3 % of their DFT values: their
terms stay small for a crystal near DFT and grow for one whose energy or volume
drifts. Evf is a difference of two cell energies. Two cell energies off by 2
meV/atom each, the energy accuracy of the validation, can shift Evf by up to
0.212 eV. The accuracy of Evf lies above that, so its term asks no more of the
energies than the validation does.

The elastic constants keep the solver away from an unstable crystal: a
potential with C11 equal to C12, or with C44 at 0, adds more than 50 in these
terms, against 1 for a constant at its accuracy.

The elastic-response cells are 29 cells of 2 atoms, few beside the 128 MD
cells of 53 and 54 atoms: a high priority lets their stresses weigh in the
fit. The finer pair grid lets the pair function bend differently at the first
two bcc shells, 2.88 and 3.32 Å at a0. Through a pair term, the first shell
adds to C44 but not to C' = (C11 - C12)/2, the second to C11 but not to C44.

The forces of the hot and compressed MD cells set most of the fit, and they
leave the vacancy energy low. The 9 relaxed vacancy cells at priority 300
bring Evf within its accuracy; they pull C11 down, which priority 6000 for
the elastic cells restores.

The compressed bcc cells lie 31 to 79 eV/atom above the crystal: at priority
1e-4 their energies shape the model at short range and leave the properties
and the test errors near those of the fit without them; at 1e-3 the end of the
fit depends on the rounding of the processor. The core is switched off by
2.1 Å, inside the closest pair of the other training cells, so that the model
alone fits their energies and forces. With the switch from 0.8 to 1.6 Å both
curves rise and the properties hold; from 1.2 Å the loss is near its lowest
and the test stress error the lowest.

The relaxed a0 is a :fit:key:`--hotvar <PC_LAMMPS.--hotvar>` value with the
range 3.1-3.5 Å, about 6 % either side of DFT. ``vacancy.in`` takes the DFT
lattice constant (:fit:key:`--invar <PC_LAMMPS.--invar>`), so all candidates
relax the same cell.

The bounds, :fit:algo:`NLOPT:LN_BOBYQA`, :fit:key:`MAXEVAL <SOLVER.MAXEVAL>`
and :fit:key:`STEP <SOLVER.STEP>` are those of Unit 3. LAMMPS results have no
gradient; :fit:algo:`!NLOPT:LN_BOBYQA` needs none (:ref:`nfp_choosing_local`).

What to try next
----------------

- :ref:`ESIGMA` as a fourth fitted value, a :fit:key:`FIT` line with
  :fit:key:`LOG` bounds below its value, lets the fit give the cell energies
  more weight, and moves Evf (:ref:`nfp_example_anneal_pt_full`).
- A larger :fit:key:`MAXEVAL <SOLVER.MAXEVAL>` gives the local solver more
  evaluations to refine its best point (:ref:`nfp_choosing_budget`).
- Priority 1 for the elastic-response cells, or Unit 3's architecture, shows
  how far C44 lies from its DFT value without that change; priority 0 for the
  relaxed vacancy cells shows how far Evf falls without them.
- Weight 0 for C11, C12 and C44, to see in ``stage2_outvar.tadah`` which the
  other terms leave unprotected.
- :fit:algo:`NLOPT:LN_SBPLX` in place of :fit:algo:`!NLOPT:LN_BOBYQA`
  tolerates the small changes of the loss that the relaxation from the last
  a0 brings (:ref:`nfp_choosing_local`).

Next: :ref:`nfp_unit_5`.
