.. _dm_embed:

DM_Embed Descriptor
===================

``DM_Embed`` is the recommended many-body descriptor of the embedded atom
method (EAM) form (:ref:`descriptors_choosing`). This page shows how a
``DESCRIPTOR`` block of the training configuration declares its density and
its embedding, each with its own basis, cutoff and envelope, and how a
nested fit fits them; it assumes :ref:`descriptors`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

A DESCRIPTOR block
------------------

The block below declares a Ta density of three quintic bumps and an
embedding of four Gaussians. The :ref:`WATOM` line after it sets the pair
weight for which the density lies within the range of the embedding's
centres:

.. code-block:: ini

   DESCRIPTOR ta DM_Embed      # the ID ta names the block's paths
     PAIRS Ta Ta               # the pairs whose density it sums
     DENSITY
       BASIS Blip5             # quintic bumps
       FORM NONNEG             # every amplitude >= 0: density >= 0
       CENTRES 1.0 2.5 4.0
       ETA 1.5 1.5 1.5         # inverse widths
       AMPLITUDES 0.4 0.2 0.1  # fixed in a plain fit, fitted in a nested fit
       CUTOFF
         TYPE Cut_Poly7        # spatial cutoff
         RADIUS 6.0
       ENDCUTOFF
     ENDDENSITY
     EMBEDDING
       BASIS Gaussian
       CENTRES 0.0 0.5 1.0 1.5 # in units of the density
       WIDTHS 0.5 0.5 0.5 0.5  # physical widths instead of ETA
       REFERENCE ZERO          # F(0) = 0: embedding 0 at zero density
       ENVELOPE
         TYPE Smoothstep4      # rises from 0 to 1 up to the density 2.0
         CUTOFF 2.0
       ENDENVELOPE
     ENDEMBEDDING
   ENDDESCRIPTOR
   WATOM 1.0                   # the density of bcc Ta is then about 1

The block gives the density :math:`\rho_i` of atom :math:`i` and the
descriptor components :math:`X_{im}`:

.. math::

   \rho_i=\sum_{j\ne i}W_{Z_iZ_j}f_c(r_{ij})\sum_n a_n T_n(r_{ij}),
   \qquad X_{im}=g_m(\rho_i)E(\rho_i)-g_m(0)E(0).

Here :math:`W_{Z_iZ_j}` is the :ref:`WATOM` pair weight of the two species,
:math:`f_c` the spatial cutoff, :math:`T_n` the density basis functions
with amplitudes :math:`a_n`, :math:`g_m` the embedding basis functions and
:math:`E` the envelope. The last term applies under ``REFERENCE ZERO``, the
default; under ``FREE`` the raw embedding is used. The fitted linear
parameters multiply the components :math:`X_{im}`; the amplitudes are
fixed in a plain fit and fitted by a nested fit
(:ref:`dm_embed_parameters`).

Configuration
-------------

Blocks activate the many-body term; an explicitly disabled ``INITMB`` is an
error. IDs are unique without regard to case. Without ``TYPEMB``, blocks compose
in declaration order. A ``TYPEMB @ta`` line among the other ``TYPEMB``
declarations places that block at its position, ordering blocks together with
the other descriptors. With ``TYPEMB``, each declared ID must appear exactly
once; any other count is an error. The flat cutoff and grid lists apply
only to the descriptors that ``TYPEMB`` names by type, never to a block: a block
takes its cutoff and grids from its own fields. ``CONFIG`` includes preserve block order,
boundaries and source locations: the blocks of an included file stand at the
``CONFIG`` line that includes it, after the blocks above that line.

``FORM`` is required in each density: ``SIGNED`` permits signed amplitudes,
and so densities below 0, at which an enabled envelope is 0
(:ref:`dm_embed_envelopes`);
``NONNEG`` requires nonnegative amplitudes and positive pair weights;
``MONOTONE`` uses normalised integrated bumps with nonnegative amplitudes and
positive weights. Knot densities use ``NONNEG`` for their naturally decreasing
left-active powers; ``MONOTONE`` requires a bump family. ``REFERENCE`` defaults
to ``ZERO`` and an absent envelope defaults to ``OFF``. Duplicate, unknown,
inactive and nonfinite fields, mismatched arrays, and invalid scales are errors.
Numeric arrays accept the established ``LIN n lo hi`` and ``GEOM n lo hi`` grids.

Bases and coordinates
---------------------

With :math:`x=\eta(q-\mu)` for compact bumps, and :math:`u=|x|`, the
bases and their orders (:term:`C^3`) are, those of C^3 first:

.. list-table::
   :header-rows: 1

   * - Basis
     - Definition / support / order
   * - ``Blip5``
     - Peak-normalised quintic B-spline, :math:`|x|<3`; C^4
   * - ``WendlandC4``
     - :math:`(1-u)_+^6(1+6u+35u^2/3)`; C^4
   * - ``Knot5``
     - Density :math:`(\mu-q)_+^k`; embedding :math:`(q-\mu)_+^k`;
       C^4 of degree 5, C^2 of degree 3
   * - ``Gaussian``
     - :math:`\exp[-\eta(q-\mu)^2]`, noncompact; C^∞
   * - ``Poly4``
     - Density only: the functions of ``D2_Poly4``, from ``INNER`` - 0.3 Å
       to ``RADIUS``; C^3
   * - ``Bessel``
     - Density only: the functions of ``D2_Bessel``, to ``RADIUS``; C^3
   * - ``Blip``
     - Peak-normalised cubic B-spline, :math:`|x|<2`; C^2
   * - ``WendlandC2``
     - :math:`(1-u)_+^4(1+4u)`; C^2 at its centre

``Knot5`` accepts optional ``DEGREES`` entries 3 or 5, including mixed lists;
without the field all degrees are 5. It accepts neither ETA nor WIDTHS. The
embedding knots remain right-active at arbitrarily high density.

A ``Poly4`` density takes ``INNER``, the inner radius of its functions in Å,
and no ``CENTRES``, ``ETA`` or ``WIDTHS``. Its functions are those of
:ref:`D2_Poly4 <descriptors_d2_poly4>` with ``RADIUS`` in the place of the
cutoff, one per entry of ``AMPLITUDES``; they are 0 at and below
``INNER`` - 0.3 Å. It requires ``FORM SIGNED``, as the functions change sign,
and ``CUTOFF TYPE NONE``, as they end at ``RADIUS`` by themselves. Its
amplitudes are its only nonlinear parameters.

A ``Bessel`` density takes no ``CENTRES``, ``ETA`` or ``WIDTHS``. Its
functions are those of ``D2_Bessel`` (:ref:`descriptors`) with ``RADIUS``
in the place of the cutoff, one per entry of ``AMPLITUDES``. ``PENV``, a
whole number from 1 to 16, is the exponent of their envelope, 6 without
the field. With ``INNER`` they are 0 at and below ``INNER`` - 0.3 Å, as
those of a ``Poly4`` density; without it they have no inner switch. It
requires ``FORM SIGNED`` and ``CUTOFF TYPE NONE``, as a ``Poly4`` density
does; its amplitudes are its only nonlinear parameters.

``ETA`` is an inverse scale and the default coordinate system.
Alternatively, ``WIDTHS`` stores physical scales :math:`w`:
compact bumps use :math:`\eta=1/w`, Gaussians use :math:`\eta=1/w^2`. A Gaussian
therefore means :math:`\exp[-((q-\mu)/w)^2]`, with no factor of two. A blip's
support half-width is 2w or 3w; a Wendland's is w. ETA and WIDTHS are mutually
exclusive within each component.

For monotone densities, :math:`T_n=S_n` is the integral of the bump from q to
infinity, divided by its full one-dimensional area. Thus S is 1 below support,
1/2 at its centre, and 0 above support. It is one order smoother than its
bump: the step of a ``Blip`` is C^3. The areas in x coordinates are 3/2,
20/11, 2/3 and 16/27 for Blip, Blip5, WendlandC2 and WendlandC4. The Gaussian
step is :math:`\tfrac12\operatorname{erfc}(\sqrt\eta(q-\mu))`.
For the Wendland steps, with :math:`t=1-x`, :math:`0\le x\le1`, the normalised
upper tails are :math:`S_{C2}(x)=t^5(3/2-t)` and
:math:`S_{C4}(x)=t^7(72-99t+35t^2)/16`. They extend by
:math:`S(-x)=1-S(x)`, with values 1 and 0 below and above support.

.. _dm_embed_envelopes:

Cutoffs and envelopes
---------------------

Spatial cutoffs are, those C^3 at RADIUS first, ``Cut_Poly7``, ``Cut_PT``,
``Cut_Poly``, ``Cut_PolyS``, ``Cut_Tanh``, ``Cut_Cos``, ``Cut_CosS`` and
``NONE``, a step (:ref:`cutoffs`). A Gaussian density always requires a cutoff
other than NONE, even if its evaluated tail underflows. With NONE, the radius
is the end of the last density support: the largest of the centre plus
support half-width over all centres, each half-width set by the ETA or
WIDTHS of its centre, or the largest knot. ``tadah train``, in every
evaluation of a nested fit too, sets RADIUS to it, with a WARNING when the
stated RADIUS differs by more than :math:`10^{-9}` relative; a RADIUS below
that end is refused, and the radius cannot be fitted. ``tadah predict``
keeps the RADIUS that a potential states. With another cutoff,
centres, knot positions and radius remain independent. Envelope cutoffs have
density units and never contribute to spatial neighbour ranges.

Every embedding family supports ``OFF``, ``Smoothstep4``, ``Smoothstep2`` or
``SinInv``; products of envelopes are not accepted. For t = rho/C from 0 to 1,
these are respectively 1, :math:`126t^5-420t^6+540t^7-315t^8+70t^9`,
:math:`10t^3-15t^4+6t^5`, and sin(pi t/2); above 1 they equal 1. At C,
Smoothstep4 is C^4, Smoothstep2 C^2 and SinInv C^1; a fit refuses the
last two (:ref:`descriptors_c3`). There is no high-density cutoff on the
embedding basis.

An enabled envelope is 0 at every density below 0, which ``FORM SIGNED``
permits: the components :math:`X_{im}` of an atom with such a density, and
their derivatives, are 0. At a density of 0, Smoothstep4 is C^4, Smoothstep2
C^2 and SinInv C^0. ``OFF`` is 1 at densities below 0 too.

.. _dm_embed_parameters:

Named nonlinear parameters
--------------------------

A nested fit fits the parameters of a block through paths that start
with the block's ID, on the ``FIT`` lines of its ``STAGE2``
(:ref:`nfp_search_space`):

.. code-block:: ini

   FIT ta.density.centres (1-3) AUTO FRAC 0.1 FLOOR 0.02
   FIT ta.density.eta (1-3) AUTO RATIO 1.2
   FIT ta.density.amplitudes (1-3) 0.0 1.0
   FIT ta.density.cutoff.radius (1) 5.5 6.5
   FIT ta.embedding.centres (1-4) AUTO FRAC 0.1 FLOOR 0.02
   FIT ta.embedding.widths (1-4) AUTO RATIO 1.2
   FIT ta.embedding.envelope.cutoff (1) 1.0 3.0

The bounds of a path are in the coordinates the block declares: only the
path of its ``ETA`` or of its ``WIDTHS`` exists. Knot degrees, basis
choices, reference modes, forms and envelope types cannot be fitted. The
analytical derivatives of the paths are listed in
:ref:`descriptor_analytical_derivatives`.

.. _dm_embed_analysis:

Analysis
--------

``analysis bfunc --type MB DENSITY`` (or ``MB``) and ``MB EMBEDDING`` print
component curves with the meaning of the radial curves: the bare functions;
``--rescale`` tapers the density functions by the spatial cutoff (the product
rule under ``--derivative``) and is refused for the embedding, which has no
spatial cutoff; ``MB Y`` prints the bare density functions and then a block
with the cutoff (its derivative under ``--derivative``), in the fixed
``NUMERIC`` format of the two-body curves. A DM_REAM potential's density and
embedding are printed the same way, in the declared density form (the steps of
a ``MONOTONE`` density) and embedding reference.
