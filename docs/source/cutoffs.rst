.. _cutoffs:

Cutoff Functions
================

This page lists the cutoff functions that the training keys :ref:`RCTYPE2B`
and :ref:`RCTYPEMB` accept for the descriptors (see :doc:`descriptors`).
A cutoff function multiplies every radial term and brings it to 0 at the
cutoff radius. In the training configuration, the value of ``RCTYPE2B``
or ``RCTYPEMB`` is the name in the section heading below (for example
``Cut_Cos``). Each entry gives f(0), f(r\ :sub:`cut`) and the order of
the function at r\ :sub:`cut` (:term:`C^3`); the functions that are C^3
there come first.

No cutoff function is the default. ``Cut_Poly7`` is the recommended choice:
it reaches 0 with continuous first, second and third derivatives (C^3), so
the forces, and the second derivatives of the energy such as the elastic
constants, change without a kink as a neighbour crosses the cutoff radius.
``Cut_PT``, whose derivatives of every order are 0 at r\ :sub:`cut`, is
slower to evaluate.

``Cut_Poly7``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^3 at r\ :sub:`cut`. 7th-order
   polynomial; first, second and third derivatives zero there. The
   recommended cutoff function.

``Cut_PT``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^∞ at r\ :sub:`cut`. Normalised tanh
   switch with a flat tail.

``Cut_Poly``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^2 at r\ :sub:`cut`. 5th-order
   polynomial; first and second derivatives zero at r\ :sub:`cut`.

``Cut_PolyS``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^2 at r\ :sub:`cut`. Polynomial with a
   flat inner plateau up to r\ :sub:`cut` - 1 Å, where it is C^2.

``Cut_Tanh``
   f(0) = tanh(1)^3, f(r\ :sub:`cut`) = 0, C^2 at r\ :sub:`cut`.
   tanh\ :sup:`3` taper; Behler (2011).

``Cut_Cos``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^1 at r\ :sub:`cut`. Cosine taper;
   Behler–Parrinello (2007) standard.

``Cut_CosS``
   f(0) = 1, f(r\ :sub:`cut`) = 0, C^1 at r\ :sub:`cut`. Cosine taper with
   a flat inner plateau up to r\ :sub:`cut` - 1 Å, where it is C^1.

``Cut_Dummy``
   f(0) = 1, f(r\ :sub:`cut`) = 0, discontinuous at r\ :sub:`cut`. Sharp
   step; suitable when each compact radial basis function ends within the
   radius.

``RCTYPE2B`` and ``RCTYPEMB`` refuse ``Cut_SinInv``, the envelope of
``DM_mBlipEnv`` (:ref:`dm_mead_variants`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _cutoffs_order:

Order at the cutoff radius
--------------------------

The order of a radial term T(r) f(r), a basis function T times the cutoff
function f, at r\ :sub:`cut` depends on where T ends:

- before r\ :sub:`cut`: C^∞ there, whatever the cutoff function;
- past r\ :sub:`cut`, or nowhere (a Gaussian, the pair term of
  ``D2_LJ``): the order of f;
- at r\ :sub:`cut`: above the order of f when that is finite, as the zeros
  of T and f there add up.

At the inner end of the plateau of ``Cut_CosS`` and ``Cut_PolyS`` a term
that is not 0 on both sides takes the order of f there. Within the radius
the term keeps the order of its basis (:ref:`descriptors_c3`).

Spatial cutoffs — f(r\ :sub:`cut`) = 0
---------------------------------------------------

``Cut_Tanh`` has f(0) = tanh(1)^3 (approximately 0.442), rather than 1.

Cut_Poly7
.........

.. doxygenclass:: tadah::models::Cut_Poly7

Cut_PT
......

.. doxygenclass:: tadah::models::Cut_PT

Cut_Poly
........

.. doxygenclass:: tadah::models::Cut_Poly

Cut_PolyS
.........

.. doxygenclass:: tadah::models::Cut_PolyS

Cut_Tanh
........

.. doxygenclass:: tadah::models::Cut_Tanh

Cut_Cos
.......

.. doxygenclass:: tadah::models::Cut_Cos

Cut_CosS
........

.. doxygenclass:: tadah::models::Cut_CosS

Cut_Dummy (discontinuous)
.........................

.. doxygenclass:: tadah::models::Cut_Dummy

.. _cutoffs_knot_blip:

The cutoff of knot and blip descriptors
---------------------------------------

A knot function, :math:`(t - r)_+^k`, is zero beyond its knot :math:`t`.
The cutoff of a knot descriptor, ``D2_Knot5`` or a ``DM_REAM`` density of
knots, is therefore its largest knot (``CGRID2B``, ``CGRIDMB``). On a line
of one knot descriptor, ``tadah train``, in every evaluation of a nested
fit too, ``tadah predict`` and ``tadah analysis check_bounds`` set
:ref:`RCUT2B` or :ref:`RCUTMB` to the largest knot. A stated value that
differs is replaced, with a WARNING when the difference exceeds
:math:`10^{-9}` relative or the cutoff function is not ``Cut_Dummy``. On a
``D2_mJoin`` or ``DM_mJoin`` line a fit sets the entry of each knot
descriptor, and ``tadah predict`` keeps the cutoffs that a potential
states: its linear parameters were fitted with them.

``pair_style tadah`` reads the stated cutoff of a potential and does not
derive it. On a line of one knot descriptor under a cutoff function other
than ``Cut_Dummy``, which enters every pair term, LAMMPS and ``tadah predict``
therefore differ on a potential whose stated cutoff is not its largest
knot, until ``tadah train`` writes it again. On a
``D2_mJoin`` or ``DM_mJoin`` line the two agree. Under ``Cut_Dummy`` every
cutoff at or beyond the largest knot gives the same energies and forces.

Under ``Cut_Dummy`` the cutoff of a ``D2_Blip5`` descriptor is the end of
its last support, the largest :math:`c + 3/\eta` over its centres
(``CGRID2B``) and widths (``SGRID2B``), where every bump vanishes.
``tadah train``, in every evaluation of a nested fit too, and ``tadah
analysis check_bounds`` set :ref:`RCUT2B` to it, also for such a
descriptor on a ``D2_mJoin`` line, with a WARNING when a stated value
differs by more than :math:`10^{-9}` relative; a ``FIT`` line of that
cutoff has no effect. ``tadah predict`` keeps the cutoff that a potential
states.

The cutoff of any other blip descriptor, ``D2_Blip``, ``D2_Blip5`` under a
cutoff function other than ``Cut_Dummy`` or a ``DM_REAM`` density of blips,
is the stated one, which no command changes. A fit refuses a blip whose
support reaches past a cutoff below C^3 at its radius; a prediction cuts
it there.
