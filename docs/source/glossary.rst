.. _glossary:

Glossary and Abbreviations
==========================

.. glossary::

   Command Line Interface
      A way to interact with the program by typing commands into a terminal or console.

   Nested fitting
      The procedure that chooses values of a potential that a fit does not
      determine, such as the :term:`nonlinear parameters <nonlinear
      parameter>`: a :term:`solver` proposes them, and each
      :term:`evaluation` fits the :term:`linear parameters <linear
      parameter>` and scores the potential with a loss; a :term:`nested
      fit` runs it (:ref:`nested_fitting`).

   Plain fit
      A run of ``tadah train`` under ``STRATEGY SINGLE``, the default: one
      :term:`stage` fits the linear parameters to the :term:`training data`
      (:ref:`training_plain_fit`).

   Nested fit
      A run of ``tadah train`` under ``STRATEGY NFP``: each
      :term:`evaluation` of ``STAGE2`` runs ``STAGE1``
      (:ref:`fitmode_strategy`).

   Linear parameter
      A coefficient of the model, which a :term:`stage` fits, one value of
      the key :ref:`WEIGHTS` of a potential; a ``FIX`` line holds one at a
      value (:ref:`fitmode_fit_fix`).

   Nonlinear parameter
      A parameter of the :term:`architecture` that is not linear, such as a
      cutoff or the width of a basis function. A plain fit keeps its value,
      and a nested fit can fit it (:ref:`fitmode_fit_fix`).

   Fitted value
      A value that a :term:`stage` fits: a parameter, or a :term:`setting`
      that a ``FIT`` line names. ``STAGE2`` of a nested fit fits each value
      of its ``FIT`` lines between its :term:`bounds`
      (:ref:`nfp_search_space`); a value that no stage fits is fixed.

   Bounds
      The lower and the upper value between which ``STAGE2`` of a nested
      fit fits a value, written on its ``FIT`` line
      (:ref:`nfp_search_space_bounds`).

   Solver
      How a :term:`stage` minimises its objective: its ``SOLVER`` block,
      one algorithm (``LIB`` and ``ALGO``) with its settings. ``STAGE1``
      has a closed-form solver, ``STAGE2`` of a nested fit an iterative one
      (:ref:`nfp_choosing`).

   Candidate
      One set of the :term:`fitted values <fitted value>` that the solver of
      ``STAGE2`` proposes; an :term:`evaluation` scores it.

   Training configuration
      The ``-c`` file of ``tadah train``: the :term:`architecture` and the
      ``FITMODE`` block (format: :ref:`config_file`; keys:
      :ref:`ConfigSection` and :ref:`fitmode_keys`).

   Architecture
      The lines of a :term:`training configuration` outside its
      ``FITMODE`` block, which say what the potential is: its elements,
      descriptors and model, its ``LSCALE`` and ``ESHIFT``. A potential
      holds them (:ref:`training_configuration`).

   Strategy
      The arrangement of the :term:`stages <stage>` of a run, the value of
      ``STRATEGY`` in the ``FITMODE`` block: ``SINGLE`` or ``NFP``
      (:ref:`fitmode_strategy`).

   Stage
      A block ``STAGE1``, ``STAGE2`` of the ``FITMODE`` block: what it fits
      and holds fixed, the :term:`data blocks <data block>` it reads, and
      its ``OBJECTIVE`` and ``SOLVER`` blocks (:ref:`fitmode_strategy`).

   Setting
      A key of the ``FITMODE`` block other than ``STRATEGY`` and the lines
      of a :term:`stage`. Its kind is where it stands: a run setting
      directly in ``FITMODE``, a data setting in a ``DATA`` block, an
      objective setting in an ``OBJECTIVE`` block, a solver setting in a
      ``SOLVER`` block (:ref:`fitmode_settings`).

   Data block
      A ``DATA`` block of the ``FITMODE`` block: datasets with the
      :term:`settings <setting>` that apply to them (:ref:`fit_data`).

   Training data
      The :term:`data blocks <data block>` that a :term:`stage` names on its
      ``TRAINING`` line, whose residuals its fit minimises
      (:ref:`fit_data_roles`).

   Validation data
      The :term:`data blocks <data block>` that a :term:`stage` names on its
      ``VALIDATION`` line, which a :term:`nested fit` predicts to score each
      :term:`evaluation` and never fits (:ref:`fit_data_roles`).

   Block
      The lines from a line that opens with a name, such as ``FITMODE``,
      to the line of ``END`` and that name, such as ``ENDFITMODE``
      (:ref:`config_file`).

   Evaluation
      The scoring of one :term:`candidate`: as a rule the training of one
      potential and its loss. A candidate that a check rejects before
      training (:ref:`nfp_search_space_feasibility`) scores as a failed
      evaluation without a potential (:ref:`nfp_targets_failures`).

   Run
      One invocation of ``tadah train``.

   Loss term
      One contribution to the loss of an :term:`evaluation`: a validation
      metric, a :fit:key:`--varloss <PC_LAMMPS.--varloss>` variable of a
      :fit:key:`PC_LAMMPS` line or a :fit:key:`PC_OBSERVABLE` line
      (:ref:`nfp_targets_mean`).

   Loss-term weight
      The number that multiplies the loss function of a measured value and
      its target in a :term:`loss term` of a :term:`nested fit`; a metric with
      per-dataset targets has one for each validation dataset. It is
      neither an :term:`error scale` nor a :term:`priority`
      (:ref:`nfp_targets_losses`).

   Best potential
      The potential of the :term:`evaluation` with the smallest loss of a
      run among those that did not fail (:ref:`nfp_output_best`).

   Error scale
      The scale that divides the residual of an observation in the sum a
      fit minimises, in the unit of the metric that measures it, set by
      :ref:`ESIGMA` (meV/atom; meV per √atom under :ref:`ENORM`
      ``SQRT``), :ref:`FSIGMA` (eV/Å) and :ref:`SSIGMA` (GPa)
      (:ref:`fit_objective`).

   Priority
      A number >= 0 that multiplies the cost of an observation in a fit: the
      ``eweight``, ``fweight`` or ``sweight`` of a structure times the
      :ref:`WDBFILE <WDBFILE>` value of its dataset (:ref:`fit_objective`).

   Balance table
      The table of a fit that gives, per quantity and dataset, the
      observations, the residuals, the share of the minimised sum and the
      effective parameters of each (:ref:`fit_balance`).

   Effective parameters
      How many of the linear parameters a quantity, a dataset or the prior
      determines (:ref:`fit_balance`).

   Batch
      The evaluations that :fit:algo:`TADAH:ANNEAL_PT`,
      :fit:algo:`TADAH:ANNEAL_PA` or :fit:algo:`ASA:ASA` (with
      :fit:param:`Gener_Block_Max <PARAM.ASA:ASA.Gener_Block_Max>`
      above 1) propose together, one sequence per slot
      (:ref:`nfp_annealing_terms`), such as an epoch of
      :fit:algo:`!TADAH:ANNEAL_PT`. Up to :fit:key:`WORKERS` workers run them
      at the same time, one at a time under ``WORKERS 1``
      (:ref:`nfp_output_numbers`).

   C^3
      Of a function at a point: it and its first three derivatives are
      continuous there. Likewise C^k for k derivatives and C^∞ for all; a
      function whose value jumps is discontinuous. The order of a form is
      the largest such k, and a potential needs C^3 forms
      (:ref:`descriptors_c3`).

Abbreviations
-------------

.. glossary::

   API
      Application Programming Interface

   CLI
      Command Line Interface

   NFP
      Nested Fitting Procedure

   HPO
      Hyperparameter Optimisation, a term of the machine-learning
      literature; in Tadah! the values that a fit does not determine are
      chosen by :term:`nested fitting`.
