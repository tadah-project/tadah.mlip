.. _dm_ream:

DM_REAM Descriptor
==================

``DM_REAM`` is a many-body descriptor of the embedded atom method (EAM)
form. This page shows when it applies and which embedding reference and
density form a potential declares; it assumes :ref:`descriptors`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

``DM_REAM`` serves existing potentials. A potential built from scratch takes
:ref:`DM_Embed <dm_embed>`, the recommended EAM-form term: its components
choose the bases of the density and of the embedding independently, and
``tadah expand`` writes it from a tabulated EAM potential (:ref:`expand`).

The pair density and the embedding function are

.. math::

   \rho(r) = W f_c(r) \sum_n a_n T_n(r), \qquad
   F(\rho) = \sum_m w_m \tilde g_m(\rho).

:math:`W` is the :ref:`WATOM` pair weight, :math:`f_c` the many-body cutoff
:ref:`RCTYPEMB`, and :math:`T_n` a basis function whose meaning the density
form sets (below). The centres, widths and amplitudes :math:`a_n` of the
density are :ref:`CGRIDMB`, :ref:`SGRIDMB` and :ref:`AMPGRIDMB`; the centres
and widths of the embedding are :ref:`CEMBFUNC` and :ref:`SEMBFUNC`. The
fit finds the linear parameters :math:`w_m` and keeps the amplitudes,
which a nested fit can fit (:ref:`nfp_search_space_components`). The basis code
after ``DM_REAM`` on the ``TYPEMB`` line selects one basis for the density
and the embedding. The codes, with the order of each basis
(:term:`C^3`), those of C^3 first:

- 3 ``Blip5``: C^4 at its knots;
- 2 ``Knot5``: C^4 at its knots of degree 5, the default, and C^2 at those
  of degree 3 (:ref:`KDEGMB`, :ref:`KDEGEMB`);
- 1 ``Gaussian``: C^∞;
- 0 ``Blip``: C^2 at its knots.

Embedding reference, EMBF0
--------------------------

Under ``EMBF0 ZERO``, the default, every embedding basis function is 0 at
zero density; ``EMBF0 FREE`` fits the raw embedding basis. :ref:`EMBF0`
gives the reference energy that a fit to absolute energies then needs, and
what changes between the two values for the same linear parameters.

.. _dm_ream_rhoform:

Density form, RHOFORM
---------------------

``RHOFORM`` is required in every ``DM_REAM`` configuration and potential;
it has no default, and one form holds for every ``DM_REAM`` block, those
inside a ``DM_mJoin`` included. A potential keeps the form it was fitted
in. For a density fitted anew a positive form is the recommended choice: a
negative density has no physical meaning, and the embedding is then
evaluated where no training density lies. ``NONNEG`` suits the knot basis,
whose non-negative density already falls with :math:`r`; ``MONOTONE`` suits
a bump basis. :ref:`RHOFORM` defines the forms:

``SIGNED``
   :math:`T_n = \psi_n`, the basis function of centre :math:`n`, with
   amplitudes of any sign: the density can be negative.
``NONNEG``
   :math:`T_n = \psi_n` with every :math:`a_n \ge 0` and :math:`f_c`
   taken as :math:`\max(f_c, 0)`: the density is not negative.
``MONOTONE``
   :math:`T_n = S_n`, the integral of :math:`\psi_n` from :math:`r`
   outwards over its whole integral, with every :math:`a_n \ge 0` and
   :math:`f_c` taken as :math:`\max(f_c, 0)`: the density is not negative
   and does not rise with :math:`r`. Bump bases only.

Under ``MONOTONE`` an amplitude is the height of a step: how much the
density drops across bump :math:`n`. A change of an outer amplitude shifts
the density by that amount (times :math:`W f_c`) all the way in to the
core, which matters when the bounds of ``FIT AMPGRIDMB`` lines are sized.

Changing the form of a potential keeps its density only from ``SIGNED`` to
``NONNEG``, when every amplitude is already :math:`\ge 0` and every pair
weight above 0. ``MONOTONE`` reads the same amplitudes as step heights, a
different density.

.. _dm_ream_only_keys:

RHOFORM and EMBF0 without a DM_REAM block
-----------------------------------------

Both keys apply only to a ``DM_REAM`` block, bare or inside a
``DM_mJoin``. Without one, a fit refuses them, and a potential that has
one loads and ignores it (:ref:`RHOFORM`, :ref:`EMBF0`).
