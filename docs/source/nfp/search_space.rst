.. _nfp_search_space:

Fitted Values and Bounds
========================

This guide shows how to choose the :term:`fitted values <fitted value>` of
a :term:`nested fit`, their :term:`bounds` and their coordinates. It builds
on the :ref:`nfp_quickstart`; the entry of :fit:key:`FIT` gives the syntax
of every :fit:key:`!FIT` line shown here.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _nfp_search_space_parameters:

Selecting fitted values
-----------------------

A :fit:key:`FIT` line of ``STAGE2`` selects values of a key of the
:term:`architecture`, or a setting of ``STAGE1`` or of a data block
(:ref:`fitmode_fit_fix`). Each selected value becomes a fitted value, one
dimension of the fit of ``STAGE2``. Its value in the configuration is the
starting point of the :term:`solver`, unless an :fit:block:`INIT` block
gives other starting points (:ref:`nfp_optimizer_block_initialisation`). A
:fit:key:`!FIT` line names :term:`linear parameters <linear parameter>`
``WEIGHTS`` that ``STAGE1`` holds fixed
(:ref:`nfp_search_space_coefficients`).

Every :term:`evaluation` trains the potential with the :term:`candidate`
values in place of those of the configuration. Every other value keeps its
value, also a value of a selected key at an index that no line selects. The
cutoffs of a knot descriptor are the exception: they follow its largest
knot in every evaluation (:ref:`cutoffs_knot_blip`). The potential of the
run holds the values of the best candidate, in its key lines or, for a
setting, in its training record (:ref:`nfp_output_best`).

The recommended first set of fitted values is small: those the loss
depends on most, such as the cutoffs and the many-body density width. The
budget of the solver grows with their number (:ref:`nfp_choosing_budget`).
:ref:`Unit 2 <nfp_unit_2>` selects the cutoffs and the density width:

.. literalinclude:: files/tutorial/unit2/config.train
   :language: ini
   :start-at: # The bounds of the pair cutoff begin
   :end-at: ta.density.eta (1)
   :dedent: 8

A line names a key of the training configuration (:ref:`ConfigSection`) and an
index list; the :fit:key:`!FIT` entry gives how the indices count. For a grid
written as a generator, such as ``CGRID2B LIN 17 2.0 6.0`` in Unit 2, the
indices select the values it generates.

Only continuous values can be fitted values. They include descriptor
parameters such as cutoffs, centres and widths, :ref:`WATOM`, the penalty
:ref:`LAMBDA` and the kernel parameters :ref:`MPARAMS`. The
:term:`error scales <error scale>` and dataset
:term:`priorities <priority>` of the fit (:ref:`fit_objective`) can be
fitted values too. Choices, integers, keys that prepare the data once
(:ref:`load_transforms`) and the linear parameters that ``STAGE1`` fits
cannot; the :fit:key:`!FIT` entry and its
:fit:key:`list of keys <FIT.TARGET.WEIGHTS>` give the others.

.. _nfp_search_space_bounds:

Choosing bounds
---------------

Each fitted value lies between its bounds. The bounds are written on the
line (:fit:key:`range <FIT.range>`), or :fit:key:`FIT.AUTO` derives them
from the value of the training configuration. They keep to the lower limit
of the key.

Explicit bounds are the recommended choice for a first nested fit, where
the values of the training configuration are guesses. Physics then sets
them: neighbour shells and the support of the blips for a cutoff, the
density ratio at two shells for a width, as the comments of
:ref:`Unit 2 <nfp_unit_2>` show.

:fit:key:`!FIT.AUTO` suits a fit around a trusted start, such as the result
of an earlier nested fit. :fit:key:`RATIO` gives geometric bounds and
:fit:key:`FRAC` linear ones; the :fit:key:`!FIT.AUTO` entry gives the
default for each key. :ref:`Unit 3 <nfp_unit_3>` fits the density width
within a factor either side of the result of :ref:`Unit 2 <nfp_unit_2>`:

.. literalinclude:: files/tutorial/unit3/config.train
   :language: ini
   :start-at: AUTO RATIO
   :end-at: AUTO RATIO
   :dedent: 8

A best value near a bound means that the minimum may lie beyond it; the
journal flags such a value after the run (:ref:`nfp_output_judging`).

Two commands help with the bounds of a descriptor: ``tadah analysis
suggest_bounds`` proposes :fit:key:`FIT` lines
(:ref:`cli_analysis_suggest_bounds`), and ``tadah analysis check_bounds``
checks the combinations of lower and upper bounds
(:ref:`cli_analysis_check_bounds`).

.. _nfp_search_space_transforms:

Choosing shapes
---------------

A tag at the end of a :fit:key:`FIT` line can set the shape of the
coordinate the solver moves along; the entries of :fit:key:`LIN`,
:fit:key:`LOG` and :fit:key:`ASINH` give each shape and the default.

:fit:key:`!LOG` is the recommended shape for a positive value whose bounds
span a large ratio, such as a width, an error scale or :ref:`LAMBDA`. Equal
steps then change the value by equal factors, so a step resolves the small
end of the interval as finely as the large end (:ref:`nfp_choosing_step`).

:fit:key:`!ASINH` suits a value whose bounds lie on either side of zero
and that spans orders of magnitude on each side. It is linear within
about ``c`` of zero and logarithmic beyond, so ``c`` is about the smallest
magnitude that matters.

:fit:key:`LOG_ABOVE` log-scales every untagged fitted value whose lower
bound is above zero and whose ratio of bounds reaches its value; a tag on
the line takes precedence, :fit:key:`!LIN` included. A tag on each line is
the recommended choice: the shape of each fitted value is then written
next to its bounds. :fit:key:`!LOG_ABOVE` suits a configuration of many
:fit:key:`!FIT` lines written by a tool.

.. _nfp_search_space_scaling:

Scaling the fitted values
-------------------------

:fit:key:`SCALE` sets the coordinates the solver works in. The default,
``AUTO``, maps the interval between the bounds of every fitted value, in
the coordinate its shape gives, onto the unit interval. A tolerance on the
fitted values or a finite-difference step then means the same fraction of
every interval: :fit:key:`XTOL_ABS` and :fit:param:`fd_step` hold for all
fitted values at once.

``AUTO`` is the recommended choice. ``NONE`` keeps each fitted value in
its own units (value, logarithm or ``asinh(x/c)``), for tolerances in
those units.

.. _nfp_search_space_coefficients:

Fitting held linear parameters
------------------------------

Linear parameters that the training data do not constrain, such as those
of embedding functions above the densities of the data, can be held fixed
in ``STAGE1`` instead of fitted, and fitted by ``STAGE2`` against the
validation data.

A :fit:key:`FIX WEIGHTS <STAGE.FIX>` line of ``STAGE1`` holds the linear
parameters (:ref:`fitmode_fit_fix`), and
:fit:key:`FIT WEIGHTS <STAGE.FIT>` of ``STAGE2`` fits their values. The
indices of both lines are numbers of linear parameters. The
:ref:`nfp_example_pinned_coefficients` example holds those of the
embedding blips above the training densities:

.. literalinclude:: files/examples/pinned_coefficients/config.train
   :language: ini
   :start-at: FIX        WEIGHTS
   :end-at: FIX        WEIGHTS
   :dedent: 8

and fits one of them:

.. literalinclude:: files/examples/pinned_coefficients/config.train
   :language: ini
   :start-at: FIT        WEIGHTS
   :end-at: FIT        WEIGHTS
   :dedent: 8

The fit solves the free linear parameters, and the other held ones stay
fixed. When the ``FIX`` lines hold every linear parameter, the line
``TRAINING NONE`` lets ``STAGE1`` read no training data
(:fit:key:`TRAINING <STAGE.TRAINING>`).

.. _nfp_search_space_components:

Fitting descriptors
-------------------

``STAGE2`` fits a :ref:`DM_Embed <dm_embed>` many-body term through the
paths of its parameters, not through flat many-body keys
(:ref:`dm_embed_parameters`). It fits the density of a
:ref:`DM_REAM <dm_ream>` term through :ref:`CGRIDMB`, :ref:`SGRIDMB`,
:ref:`AMPGRIDMB` and :ref:`RCUTMB`; its amplitudes are fitted values like
the others. Under ``NONNEG`` and ``MONOTONE``
(:ref:`density forms <dm_ream_rhoform>`) the bounds of every amplitude lie
at or above zero, and linear :fit:key:`FIT.AUTO` bounds are cut at zero.

.. _nfp_search_space_feasibility:

Checking feasibility
~~~~~~~~~~~~~~~~~~~~

Some candidates between the bounds give a potential that is not usable.
The checks below reject such a candidate before training; it costs no fit
and scores as a failed evaluation (:ref:`nfp_targets_failures`).

:fit:key:`BUMPGATE` acts on compact bump functions that reach past a
cutoff below :term:`C^3` at its radius, such as ``Cut_Dummy`` or
``Cut_Cos``.
``CANDIDATE``, the default, is the recommended choice: it rejects each
candidate with such a bump and lets the solver use every other candidate
between the bounds. ``STRICT`` instead allows no bounds that can give such
a bump.

:fit:key:`RHOGATE` and :fit:key:`RHOBARGATE` are off unless the
:fit:block:`OBJECTIVE` block of ``STAGE2`` sets them. They check the
density of a single ``DM_REAM`` term or a single ``DM_Embed`` component,
and need a fitted value of a density key other than :ref:`WATOM`
(:fit:topic:`RULE.density_key_arming`).

- :fit:key:`!RHOGATE` rejects a ``SIGNED`` density that falls below zero by
  more than a set fraction of its largest value.
- :fit:key:`!RHOBARGATE` rejects, under every form, a density whose sum over
  a perfect lattice does not fall as the lattice expands. Such a density lets
  an expanded and a compressed crystal share one embedding energy.
