.. _nfp_output:

Output Files
============

This guide describes the files of a :term:`nested fit`, how to read them,
how a run ends and how its result is judged. It builds on a first nested
fit, such as that of the :ref:`nfp_quickstart`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_output_files:

The files of a run
------------------

A run writes its files into the working directory, its potential to the
file that ``-o`` names (:ref:`cli_train`) and ``stage2_hotvar.tadah``, when
it writes one, beside the potential; ``--dry-run`` writes none. The run rewrites the journal as it starts, the history files once its
input is read, and the potential at its first improvement of the best loss. A
file of an earlier run stays until this run rewrites it.

Files of every run
~~~~~~~~~~~~~~~~~~

``train.log``
   The journal: the settings, the progress and the result of the run.
``stage2_loss.tadah``, ``stage2_params.tadah``, ``stage2_outvar.tadah``, ``stage2_stats.tadah``
   The history files: one row per evaluation.
``stage2_best_loss.tadah``, ``stage2_best_params.tadah``, ``stage2_best_outvar.tadah``, ``stage2_best_stats.tadah``
   The best history files: one row per improvement of the best loss.
``pot_nfp.tadah``, or the file of ``-o``
   The :term:`best potential` (:ref:`nfp_output_best`), once an evaluation
   has a usable loss.
``stage2_bounds.tsv``
   One row per :term:`fitted value`: its label, its :term:`bounds` and
   their origin (a :fit:key:`FIT` line or an :fit:key:`AUTO <FIT.AUTO>`
   rule), its starting value, its shape and its coordinates in the
   :term:`solver`. Comment lines at the top define the columns, which tabs
   separate.

Files of some settings
~~~~~~~~~~~~~~~~~~~~~~

``stage2_bounds.fit``
   Written when an :fit:key:`!AUTO <FIT.AUTO>` rule sets bounds: one
   :fit:key:`!FIT` line per fitted value, which names the value as its
   line in ``STAGE2`` does, with the exact bounds and the shape of the run.
   In place of the :fit:key:`!FIT` lines of ``STAGE2`` that select values,
   they fit the same values between the same bounds again
   (:ref:`nfp_search_space_bounds`).
The :fit:key:`DUMP` and :fit:key:`BDUMP` directories
   Archived potentials (:ref:`nfp_output_archives`).
``stage2_step_scales.tsv``, ``stage2_temperature_ladder.tsv``, ``stage2_init_jitter.tsv``, ``stage2_corana_acceptance.tsv``
   Tables of :fit:algo:`TADAH:ANNEAL_PT` (:ref:`nfp_annealing`): the steps of
   its warm-up, unless :fit:param:`STEP_MODE` is ``FIXED`` or
   :fit:param:`CORANA` is ``ON``; the measured displacements under
   :fit:param:`INIT_MODE` ``JITTER AUTO``; the ladder under
   :fit:param:`LADDER_ADAPT`; the acceptance under :fit:param:`!CORANA`.
``stage2_asa_out``
   The output file of the ASA library (:fit:algo:`ASA:ASA`, :ref:`nfp_asa`);
   a later ASA solver of the run writes ``stage2_asa_out.1``, and so on.
``stage2_phase_times.csv``, ``stage2_script_times.csv``
   Written when the environment variable ``TADAH_SOLVERS_BENCH`` is set and not
   ``0``: the times of the stages of every evaluation that runs to its end
   (training, prediction, LAMMPS) and of every :fit:key:`PC_LAMMPS` and
   :fit:key:`PC_FAILPROBE` script, in milliseconds.
``stage2_hotvar.tadah``
   Written with the potential, in its directory, when a
   :fit:key:`!PC_LAMMPS` line has a :fit:key:`--hotvar <PC_LAMMPS.--hotvar>`:
   the line ``RUN`` with the identity of the run, then a line ``<script>
   <name> <value>`` for each variable, its value at the evaluation of the
   potential. A :fit:key:`WARM <METHOD.WARM>` start from the potential reads
   it.

On several MPI ranks, each rank writes its own journal, history files, archives
and timing tables, named with ``.r<rank>`` at the end. ``pot_nfp.tadah`` is
the best of all ranks, and ``pot_nfp.tadah.r<rank>`` that of one rank.

.. _nfp_output_histories:

Reading the journal and history files
-------------------------------------

``train.log`` is written as the run goes: a header (version, start time,
working directory, journal name, process ID), then ``SETUP DIAGNOSTICS``
(notes of the startup, if any), ``FILES``, ``SOLVER``, ``BOUNDS``,
``POTENTIAL SETUP``, ``LOAD TRANSFORMS`` (if any, :ref:`load_transforms`),
``LOSS FUNCTION`` (the loss terms and :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>`),
``NOISE CALIBRATION`` (if :fit:key:`CALIBRATION <NOISE.CALIBRATION>` asks for
it), ``PROGRESS``, ``DIAGNOSTICS``, ``PERFORMANCE`` and ``RESULT``.
``PROGRESS`` has one line per event, with its time and a tag: ``INFO``,
``WARNING``, ``HINT`` or ``ERROR`` for a note; ``BEST`` for an improvement of
the best loss, with its evaluation, its loss and its validation errors, and a
``top:`` line of its largest :term:`loss terms <Loss term>` (at most five);
``SUMMARY`` at widening intervals. ``DIAGNOSTICS`` counts the evaluations, the
failed ones and the unusable losses, and says whether the best point lies at a
bound. ``RESULT`` gives why the run ended (:ref:`nfp_output_end`), the best
loss, its evaluation and the validation errors of the best potential.

A training configuration that holds a potential (its ``WEIGHTS``) of one
element which ``pair_style tadah`` evaluates from tables (:ref:`EAMFAST`)
adds two rows.
``LAMMPS tables, -c pot`` in ``POTENTIAL SETUP`` gives the range over which
each table of that potential is certified, and ``LAMMPS tables`` in
``RESULT`` the ranges of the best potential, as the LAMMPS log states them.
Each row names the order of the tables, ``septic`` or ``cubic``
(:ref:`lammps_tables`). It is ``cubic`` when every
:fit:key:`PC_LAMMPS` script with a ``pair_style tadah`` command ends on
``pair_style tadah table cubic``, and ``septic`` otherwise, also when the
scripts end on different orders.
A ``WARNING`` at the end of ``PROGRESS`` names each range of the best
potential that begins at a larger distance, where pairs are evaluated more
slowly, and says when the best potential has no tables.

Each history file starts with a line that names its columns. The first two are
``#ITERATION``, the number of the evaluation, and ``SLOT``;
``stage2_outvar.tadah`` has ``IT-TIME/ms``, the wall time of the evaluation in
milliseconds, between them. The other columns depend on the configuration:

``stage2_loss.tadah``
   The loss of each term. ``L(<metric>)[i]`` is the loss of the metric on
   validation dataset ``i``, and ``L(<metric>)[avg]`` the term the metric adds
   to the loss. ``L(<variable>)`` belongs to a
   :fit:key:`--varloss <PC_LAMMPS.--varloss>` variable, and ``L(<tag>)[k]`` to
   the ``k``-th :fit:key:`PC_OBSERVABLE` line (``L(Ecoh)[1]``). The last
   column, ``TOTAL_LOSS/N``, is the loss of the evaluation, with ``N`` the
   number of loss terms (:ref:`nfp_targets_mean`). An entry of the journal's
   ``top:`` line is a term over ``N`` with its share: ``<metric>_global`` for
   ``L(<metric>)[avg]``; ``<metric>[i]`` for dataset ``i`` of an indexed line,
   ``L(<metric>)[i]`` over the number of validation datasets.
``stage2_params.tadah``
   Each fitted value in the units of its key, not in the coordinates of
   the solver. The columns are the rows of ``stage2_bounds.tsv``, with
   their labels (``RCUT2B``, ``CGRIDMB[2]``).
``stage2_outvar.tadah``
   Each metric, averaged over the validation datasets
   (:ref:`nfp_targets_validation`), in its unit (:ref:`nfp_targets_losses`);
   each :fit:key:`!--varloss <PC_LAMMPS.--varloss>` variable and each
   :fit:key:`--outvar <PC_LAMMPS.--outvar>` variable (of :fit:key:`PC_FAILPROBE`
   too); the value ``<tag>[k]`` of each :fit:key:`!PC_OBSERVABLE` line.
``stage2_stats.tadah``
   Each metric on each validation dataset, ``<metric>[i]``, and their average,
   ``<metric>[avg]``. Without a metric the file holds its header and a comment
   line only.

A cell that the evaluation did not compute, such as a metric of a
:term:`candidate` refused before training, holds ``nan`` (``NaN`` in
``stage2_outvar.tadah``). Each ``stage2_best_`` file has the columns of its
history file, with ``#IMPROVEMENT``, the improvement number, and ``EVAL``,
its evaluation, in place of ``#ITERATION``.

Rows reach the files in groups of :fit:key:`QFLUSH` results, a few
evaluations behind the journal. :fit:key:`OUTPUT` and :fit:key:`BOUTPUT`
thin the rows of a long run; :fit:key:`DIGITS` sets the digits:

.. code-block:: none

   OUTPUT   10          # a history row for every tenth evaluation
   QFLUSH   1           # rows written as each evaluation ends
   DIGITS   10          # more digits in history files and potential headers

.. _nfp_output_numbers:

Evaluation numbers
~~~~~~~~~~~~~~~~~~

Evaluations are numbered in the order in which the solver proposes them;
those of a :term:`batch <Batch>` slot by slot (:ref:`nfp_annealing_terms`;
``SLOT``). Each is recorded once the lower-numbered ones have ended. A stop can
leave a number without a row, which the journal names. The ``SUMMARY`` lines
and ``DIAGNOSTICS`` of the journal count the evaluations made, not their
numbers.

Evaluations that :fit:algo:`DLIB:GFS` runs at once are the exception: the rows
do not wait for one that is still running 60 s after a later one has ended. The
journal names it, and its row follows, out of order, when it ends. A run that is
killed before that has no row for it. When every LAMMPS script has a time limit
(:fit:key:`PC_SCRIPT_TIMEOUT <OBJECTIVE.PC_SCRIPT_TIMEOUT>` or
:fit:key:`--maxtime <PC_LAMMPS.--maxtime>`), the rows wait longer, by the sum of
the limits of all sections of the scripts, and a slow evaluation keeps its
place. A section that a script repeats in a loop counts once in this sum.

.. _nfp_search_space_order:

Order of the fitted values
~~~~~~~~~~~~~~~~~~~~~~~~~~

The fitted values are sorted by key name (upper case, character by
character), then by index, whatever the order of the :fit:key:`FIT` lines.
The fitted :term:`linear parameters <linear parameter>`, labelled
``WEIGHTS[n]`` by their number, sort as ``FIXWEIGHT``, in the order of
their numbers on the ``FIX`` lines of ``STAGE1``. A fitted dataset
:term:`priority`, labelled ``<ID>.WDBFILE[n]`` by the ``ID`` of its
:term:`data block` and its number there, sorts as ``WDBFILE``, the blocks
in the order of the ``TRAINING`` line of ``STAGE1``. This order numbers
the columns of ``stage2_params.tadah``, the rows of ``stage2_bounds.tsv``
and the labels in the journal. It also orders the per-dimension ``PARAM``
keys of :fit:algo:`ASA:ASA` (:fit:param:`PARAM.ASA:ASA`) and the grid of
:fit:algo:`TADAH:GRID`.

.. _nfp_output_best:

The best potential
------------------

The potential, ``pot_nfp.tadah`` or the file of ``-o``, is that of the
evaluation with the lowest loss so far. The run replaces it in a single step at
each improvement of the best loss, whatever :fit:key:`OUTPUT`,
:fit:key:`QFLUSH`, :fit:key:`DUMP` and :fit:key:`BDUMP` say. It is thus a whole
potential at any time, also after the process is killed. A file of an earlier
run there stays as it is until the first improvement of the run replaces it,
whatever its loss: the run compares losses only with a potential of its own,
and the start report says when the file exists. It serves as any other
potential, in ``tadah predict`` (:ref:`prediction`) and in LAMMPS
(:ref:`lammps_usage`), and as the seed of a later nested fit
(:fit:key:`WARM <METHOD.WARM>`). Its header, comment lines that are not read
as keys, has these parts:

``# HPO_BEST_*`` and ``# HPO_SOURCE_*`` lines, and a banner
   For programs: the format version, the loss at full precision, the MPI
   rank, the slot, the evaluation and the identity of the run. For readers:
   the evaluation, the improvement, the loss and the time.
``LOSS FUNCTION``
   The loss function (:fit:key:`LOSS <OBJECTIVE.LOSS>`),
   :fit:key:`FAILSCORE <OBJECTIVE.FAILSCORE>` and every loss term with its target
   and weight; the term of a metric line, such as
   :fit:key:`PC_ERMSE`, is ``global (loss of average metric)``, or
   ``indexed (average of dataset losses)`` with a target and weight per dataset
   (:ref:`nfp_targets_datasets`). A :fit:key:`PC_LAMMPS` line lists its script
   and its variables; the ``k``-th :fit:key:`!PC_OBSERVABLE` line is named after
   its observable (``cohesive_energy[1]``).
``RESULT``
   The value and the loss of each metric on each validation dataset (``[i]``)
   and on average (``[avg]``, the term the metric adds to the loss), of each
   variable of the :fit:key:`!PC_LAMMPS` lines (an
   :fit:key:`!--outvar <PC_LAMMPS.--outvar>` variable has no loss) and of each
   :fit:key:`!PC_OBSERVABLE` line with its unit (``Ecoh (eV/atom)[1]``).
   ``Total loss / N``, the mean of the loss terms, is the loss of the potential.
``DATA``, ``LOAD TRANSFORMS``, ``SOLVER``
   The data; their transforms, if any; the solver with its stops and
   settings, and the bounds of every fitted value.
The training record
   The settings of the run that are not keys of the potential
   (:ref:`training record <training_record>`), ending with the
   :term:`balance table <Balance table>` of the fit (:ref:`fit_balance`). The
   key lines of the potential follow it.

.. _nfp_output_archives:

Saving potentials
-----------------

The potential keeps the last best only. :fit:key:`BDUMP` keeps the
potential of every ``n``-th improvement, :fit:key:`DUMP` that of every ``n``-th
evaluation. ``BDUMP 1`` is the recommended way to follow a nested fit, as
improvements are far fewer than evaluations. A small ``DUMP`` cadence suits
short runs only, as each archive is a whole potential:

.. code-block:: none

   DUMP     25 pots      # every 25th candidate, to compare them later
   BDUMP    1 best_pots  # the potential of every improvement

An archive has the key lines and training record of its potential,
without the balance table. Above them, ``best_pot_<i>.tadah``
names its improvement, evaluation, loss and time and has the ``RESULT``
table; ``pot_<i>.tadah`` names its evaluation, loss and time. The
:fit:key:`!DUMP` entry names the candidates whose archive has no potential.

.. _nfp_output_end:

How a run ends
--------------

The solver ends at one of its stops (:ref:`nfp_optimizer_block_budgets`)
or at the stagnation window of a :fit:block:`RESTART` block
(:ref:`nfp_optimizer_block_restart`). The run ends when its last solver
ends: the last start of :fit:key:`N_STARTS <SOLVER.N_STARTS>`, the
refinement after an :fit:block:`EXPLORE` block. It then writes the queued
rows and the last sections of the journal, and prints the balance table of
the potential (not under ``-v 0``, :ref:`cli_train`). The status at the
top of ``RESULT`` says why the last solver ended, here in the run of
``seed2.train`` (:ref:`nfp_example_gfs_descriptor`):

.. output: gfs_descriptor,gfs_descriptor_short train.log search=seed2.train
.. code-block:: text

   -- RESULT --------------------------------------------------------------
     Solver status           : DLIB:GFS: MAXEVAL reached

The exit status of ``tadah train`` tells how a nested fit ended:

``0``
   At a stop, with the potential written.
``1``
   On an error, or without a usable loss; the last best saved, if any, stays
   in the potential file.
128 plus the signal number
   On ``SIGINT`` (Ctrl-C), ``SIGTERM`` or ``SIGUSR2``. The first such signal
   ends the run as a stop does, once the evaluations in progress end, and the
   status names the signal.

A second ``SIGINT`` or ``SIGTERM`` ends the process at once, as ``SIGKILL``
does, and the files can then lack the queued rows and the ``RESULT`` section.

.. _nfp_output_judging:

Judging a finished run
----------------------

Four checks tell whether the nested fit has finished and whether the best
potential can be trusted:

The result status
   The status at the top of ``RESULT`` names the stop of the last solver
   (:ref:`nfp_output_end`). A budget stop, such as ``MAXEVAL_REACHED -- ...``
   of an NLopt algorithm or ``MAXEVAL reached`` of a DLIB or ASA algorithm,
   says that the evaluations ran out, not that the solver settled; a
   tolerance or a test of the algorithm itself says that it did. A
   :fit:key:`STOPVAL` stop says that the loss reached the value set,
   whether or not the solver had settled.
When the best came
   ``RESULT`` names the evaluation of the best loss, and each ``BEST`` line
   of ``PROGRESS`` an improvement. A best near the end of the budget means
   that the solver has not finished. It goes further in a run with a larger
   budget, or in a run that starts from the best potential with
   :fit:key:`WARM <METHOD.WARM>` (:ref:`nfp_optimizer_block_initialisation`).
Bound flags
   When the best value lies within 2 % of the interval between its bounds
   from one of them, measured in the coordinate of its shape (the logarithm
   under :fit:key:`LOG`), the minimum may lie beyond that bound.
   ``DIAGNOSTICS`` lists each such fitted value, as in
   :ref:`Unit 3 <nfp_unit_3>`, and marks with ``LO*`` a lower bound that
   cannot move, such as an amplitude at 0. Wider or re-centred bounds
   (:ref:`nfp_search_space_bounds`) let the next nested fit look beyond it.
A test-set prediction
   A test set that no loss term reads, predicted with the potential
   (:ref:`prediction`), measures the accuracy of the potential, which the
   validation errors that chose it do not (:ref:`nfp_overview_loss_data`);
   :ref:`nfp_unit_3` shows one.
