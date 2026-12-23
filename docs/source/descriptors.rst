.. _descriptors:

Descriptors
===========

This page shows how a training configuration (format: :ref:`config_file`;
keys: :ref:`ConfigSection`) selects its two-body (``D2_*``) and many-body
(``DM_*``) descriptors, and lists every descriptor; ``DM_Embed`` and
``DM_REAM`` have pages of their own (:ref:`dm_embed`, :ref:`dm_ream`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _descriptors_choosing:

Choosing a descriptor
---------------------

The recommended start is a two-body term plus a many-body term: the many-body
term gives the effect of the environment of an atom on its bonds, which a pair
term misses. A ``D2_ZBL`` term (:ref:`composite_descriptors`) adds the screened
nuclear repulsion as one component whose coefficient the fit sets from the
data, so it does not by itself keep close atoms apart
(:ref:`descriptors_d2_zbl`); a fixed core (:ref:`CORE`) does.
For a many-body term of the embedded atom method (EAM) form,
:ref:`DM_Embed <dm_embed>` is the recommended one.

.. _descriptors_c3:

Smoothness order
~~~~~~~~~~~~~~~~

A potential is :term:`C^3` in the atomic positions when each of its
functions is: the basis functions at their knots, the functions of a
density, the envelopes, and each radial term at its cutoff radius
(:ref:`cutoffs_order`). The forces, and the second derivatives of the
energy such as the elastic constants, then change without a kink. The
tables below list first the descriptors that are C^3 within the cutoff
radius, and give the order of each there. A fit refuses a part below C^3.

Descriptor key syntax
---------------------

``INIT2B`` and ``INITMB`` switch the two-body and the many-body term on; at
least one of them is ``true``, unless a ``DESCRIPTOR`` block
(:ref:`dm_embed`) gives the many-body term:

.. code-block:: ini

   INIT2B  true      # two-body term
   INITMB  false     # no many-body term

Each descriptor has exactly one line. Two-body::

   TYPE2B  D2_<Name>   [param ...]   <EL1> <EL2> ...

Many-body::

   TYPEMB  DM_<Name>  L  N_C  N_S  [N_CE  N_SE]  <EL1> <EL2> ...

where

* ``<Name>`` is a label of a Two-Body or a Many-Body table below
  (case-sensitive).
* ``[param …]`` are the extra integers or numbers a descriptor takes (its
  entry gives them, and so does ``tadah explain`` of its label).
* ``<EL1> <EL2>`` are element symbols (``*`` stands for any element).
  Several pairs are allowed, e.g. ``DM_EAD 1 4 4 Ti Ti Ti Nb``; the pairs of
  one line share its functions, and a pair with functions of its own takes
  a line of its own in a ``D2_mJoin`` or ``DM_mJoin``
  (:ref:`composite_descriptors`).
* ``L`` is the maximum angular momentum number of a DM descriptor.
* ``N_C``, ``N_S`` are the sizes of the *centre* and *width* grids
  (``CGRID*`` / ``SGRID*``).
* ``N_CE``, ``N_SE`` appear only with a non-linear embedding function
  (``CEMBFUNC`` / ``SEMBFUNC``).

Each descriptor reads matching keys:

=============  =========================================================
``RCTYPE2B``   cutoff function(s) (:ref:`cutoffs`), one per descriptor
``RCUT2B``     cutoff distance(s), one per descriptor
``CGRID2B``    centre grid(s), if the descriptor uses them
``SGRID2B``    width grid(s), the same length as the centres
``RIN2B``      inner radius of ``D2_Poly4`` and ``D2_Bessel``
=============  =========================================================

(and the ``*MB`` keys for many-body descriptors).

.. _composite_descriptors:

Composite Descriptors
---------------------

``D2_mJoin`` (two-body) and ``DM_mJoin`` (many-body) join several
descriptors of one family into one: ``TYPE2B D2_mJoin`` (or ``TYPEMB
DM_mJoin``) is followed by one **TYPE** line per constituent, in the order
of concatenation.

* Each constituent takes one ``RCTYPE*`` and one ``RCUT*`` value, in the
  order of the **TYPE** lines, and can target its own element pairs.
* The values of a list key (``CGRID*``, ``SGRID*``, ``C/SEMBFUNC`` and the
  other lists a descriptor takes) form one list, whatever lines they are
  written on. Each constituent takes as many values as its **TYPE** line
  asks for, in the order of the **TYPE** lines.
* A ``DM_Poly`` descriptor with the RLR or Blip embedding reads
  ``C/SEMBFUNC`` whole and cannot be a constituent; one with the SQRT
  embedding is joined with every ``SEMBFUNC`` value 1.

Quick examples
--------------

Single Lennard-Jones descriptor
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. code-block:: ini

   # -- simple monatomic model -----------------------------------------
   INIT2B     true
   TYPE2B     D2_LJ  Kr Kr    # no extra parameters
   RCTYPE2B   Cut_Poly7
   RCUT2B     6.0

2-body BP + many-body EAD
~~~~~~~~~~~~~~~~~~~~~~~~~~

.. code-block:: ini

   # ----- two-body Behler-Parrinello ----------------------------------
   INIT2B  true
   TYPE2B     D2_BP 10 10 Kr Kr    # 10 radial functions
   RCTYPE2B   Cut_Poly7
   RCUT2B     6.5
   CGRID2B    LIN 10 0.0 6.5       # matching grid of centres
   SGRID2B    GEOM 10 0.05 0.70    # matching grid of widths

   # ----- many-body embedded density ----------------------------------
   INITMB  true
   TYPEMB     DM_EAD 1 7 7 Kr Kr  # L 1, 7 centres, 7 widths
   RCTYPEMB   Cut_Poly7
   RCUTMB     6.5
   CGRIDMB    LIN 7 0.0 6.5
   SGRIDMB    GEOM 7 0.05 0.70

Composite 2-body terms with ``D2_mJoin``
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. code-block:: ini

   INIT2B  true
   TYPE2B     D2_mJoin                # meta descriptor
   TYPE2B     D2_MIE 12 6  Ti Ti      # --- component 1
   RCUT2B     5.0
   RCTYPE2B   Cut_Poly7

   TYPE2B     D2_Blip5 4 4  Ti Nb     # --- component 2
   RCUT2B     7.5
   RCTYPE2B   Cut_Poly7
   CGRID2B    LIN 4 0.0 7.5
   SGRID2B    GEOM 4 0.075 1.05

   TYPE2B     D2_Blip5 3 3  * *       # --- component 3
   RCUT2B     4.0
   RCTYPE2B   Cut_Poly7
   CGRID2B    LIN 3 0.0 3.5
   SGRID2B    GEOM 3 0.075 1.05

Two-Body
--------

.. list-table:: C^3
   :header-rows: 1
   :widths: 14 86

   * - Label
     - Description
   * - ``D2_Blip5``
     - Quintic B-spline radial basis; C^4 at its knots
   * - ``D2_Knot5``
     - One-sided knot-function radial basis; C^4 at its knots of degree 5, the default, and C^2 at those of degree 3 (:ref:`KDEG2B`)
   * - ``D2_Poly4``
     - Orthonormal polynomial radial basis, no grid; C^3, under ``Cut_Dummy`` too
   * - ``D2_Bessel``
     - ``TYPE2B D2_Bessel M``: M spherical Bessel functions sin(nπr/r_c)/r, n = 1 to M, r_c = ``RCUT2B``, times the envelope of DimeNet of exponent ``PENV2B``, no grid; C^3, under ``Cut_Dummy`` too
   * - ``D2_BP``
     - Behler–Parrinello Gaussian radial symmetry functions; C^∞
   * - ``D2_LJ``
     - Lennard-Jones 12-6 pair potential descriptor; C^∞
   * - ``D2_MIE``
     - Mie pair terms of two different exponents n and m, in either order; C^∞
   * - ``D2_ZBL``
     - Ziegler–Biersack–Littmark screened nuclear repulsion; C^∞

.. list-table:: The rest
   :header-rows: 1
   :widths: 14 86

   * - Label
     - Description
   * - ``D2_Blip``
     - Cubic B-spline (blip) radial basis; C^2 at its knots
   * - ``D2_EAM``
     - Pair function of the Embedded Atom Method, from the setfl file ``SETFL``; C^1 at the points of its table
   * - ``D2_Dummy``
     - No components: the two-body term adds nothing to the model
   * - ``D2_mJoin``
     - Concatenates multiple D2 descriptors into one vector; the lowest order of its descriptors

D2_Blip5
~~~~~~~~

.. doxygenclass:: tadah::models::D2_Blip5

D2_Knot5
~~~~~~~~

.. doxygenclass:: tadah::models::D2_Knot5

.. _descriptors_d2_poly4:

D2_Poly4
~~~~~~~~

.. doxygenclass:: tadah::models::D2_Poly4

D2_BP
~~~~~

.. doxygenclass:: tadah::models::D2_BP

D2_LJ
~~~~~

.. doxygenclass:: tadah::models::D2_LJ

D2_MIE
~~~~~~

.. doxygenclass:: tadah::models::D2_MIE

.. _descriptors_d2_zbl:

D2_ZBL
~~~~~~

.. doxygenclass:: tadah::models::D2_ZBL

D2_Blip
~~~~~~~

.. doxygenclass:: tadah::models::D2_Blip

D2_EAM
~~~~~~

.. doxygenclass:: tadah::models::D2_EAM

D2_Dummy
~~~~~~~~

.. doxygenclass:: tadah::models::D2_Dummy

D2_mJoin
~~~~~~~~

.. doxygenclass:: tadah::models::D2_mJoin

Many-Body
---------

.. list-table:: C^3
   :header-rows: 1
   :widths: 16 84

   * - Label
     - Description
   * - ``DM_Embed``
     - Scalar EAM-form density and embedding composed in a ``DESCRIPTOR`` block; C^3 or smoother with the bases and the envelope that :ref:`dm_embed` gives as such
   * - ``DM_REAM``
     - EAM form of existing potentials: density and embedding expansions; C^3 or smoother with the Blip5 or Gaussian basis or quintic knots (:ref:`dm_ream`)
   * - ``DM_EAD``
     - Embedded Atom Descriptor with Gaussian-type orbital basis; C^∞
   * - ``DM_GPS_SQ``, ``DM_GOW_SQ``
     - DM_Poly: Gaussian radial, spherical or orbital-wise, ρ² embedding; C^∞
   * - ``DM_P4PS_SQ``, ``DM_P4OW_SQ``, ``DM_BSPS_SQ``, ``DM_BSOW_SQ``
     - DM_Poly: polynomial or Bessel radial (those of ``D2_Poly4`` or ``D2_Bessel``), spherical or orbital-wise, ρ² embedding; C^3

.. list-table:: The rest
   :header-rows: 1
   :widths: 16 84

   * - Label
     - Description
   * - ``DM_Blip``
     - Angular-momentum-projected blip basis; EAM-style density accumulation; C^2 at its knots
   * - ``DM_EAM``
     - Many-body part of the Embedded Atom Method (density and embedding function), from the same ``SETFL`` file; C^1 at the points of its tables
   * - ``DM_mRLR``, ``DM_mSQRT``
     - mEAD with s·ρ·log(c·ρ) or s·√ρ embedding; C^0 at a density of 0
   * - ``DM_mBlip``
     - mEAD with blip-function embedding; C^2 at its embedding knots
   * - ``DM_mBlipEnv``
     - mEAD with blip-function embedding and a Sin-inverse envelope; C^2 at its embedding knots, C^1 at :ref:`RCUTENV` where a blip covers it
   * - ``DM_PS_SQ``, ``DM_OW_SQ``
     - DM_Poly: blip radial, spherical or orbital-wise, ρ² embedding; C^2 at its radial knots
   * - ``DM_PS_SQRT``, ``DM_OW_SQRT``, ``DM_PS_RLR``, ``DM_OW_RLR``
     - DM_Poly: blip radial, spherical or orbital-wise, √ρ or ρ·log(ρ) embedding; C^2 at its radial knots, C^0 at a density of 0
   * - ``DM_PS_Blip``, ``DM_OW_Blip``
     - DM_Poly: blip radial, spherical or orbital-wise, blip embedding; C^2 at its radial and embedding knots
   * - ``DM_GPS_SQRT``, ``DM_GOW_SQRT``, ``DM_P4PS_SQRT``, ``DM_P4OW_SQRT``, ``DM_BSPS_SQRT``, ``DM_BSOW_SQRT``
     - DM_Poly: Gaussian, polynomial or Bessel radial, spherical or orbital-wise, √ρ embedding; C^0 at a density of 0
   * - ``DM_GPS_RLR``, ``DM_GOW_RLR``, ``DM_P4PS_RLR``, ``DM_P4OW_RLR``, ``DM_BSPS_RLR``, ``DM_BSOW_RLR``
     - DM_Poly: Gaussian, polynomial or Bessel radial, spherical or orbital-wise, ρ·log(ρ) embedding; C^0 at a density of 0
   * - ``DM_GPS_Blip``, ``DM_GOW_Blip``, ``DM_P4PS_Blip``, ``DM_P4OW_Blip``, ``DM_BSPS_Blip``, ``DM_BSOW_Blip``
     - DM_Poly: Gaussian, polynomial or Bessel radial, spherical or orbital-wise, blip embedding; C^2 at its embedding knots
   * - ``DM_Dummy``
     - No components: the many-body term adds nothing to the model
   * - ``DM_mJoin``
     - Concatenates multiple DM descriptors into one vector; the lowest order of its descriptors

DM_REAM
~~~~~~~

The EAM-form descriptor of existing potentials; its page is
:ref:`dm_ream`.

DM_EAD
~~~~~~

.. doxygenclass:: tadah::models::DM_EAD

DM_Blip
~~~~~~~

.. doxygenclass:: tadah::models::DM_Blip

DM_EAM
~~~~~~

.. doxygenclass:: tadah::models::DM_EAM

.. _dm_mead_variants:

DM_mEAD variants
~~~~~~~~~~~~~~~~

These descriptors combine the mEAD density accumulation with a non-linear
embedding function **F** applied before the quadratic sum. The label
selects the embedding function; the Many-Body tables above give the form
of each.

.. doxygenclass:: tadah::models::DM_mEAD

The envelope of ``DM_mBlipEnv`` is the function ``Cut_SinInv`` of the
density, with :ref:`RCUTENV` in the place of the radius: it rises from 0 at
zero density to 1 at ``RCUTENV``, where it is C^1, and stays 1 beyond.

.. doxygenclass:: tadah::models::Cut_SinInv

Embedding functions
~~~~~~~~~~~~~~~~~~~

.. doxygenclass:: tadah::models::F_SQ

.. doxygenclass:: tadah::models::F_Blip

.. doxygenclass:: tadah::models::F_mEnv

.. doxygenclass:: tadah::models::F_RLR

.. doxygenclass:: tadah::models::F_SQRT

DM_Poly variants
~~~~~~~~~~~~~~~~

``DM_Poly`` is a generalised many-body descriptor with three independent
choices, which each of its 32 labels in the Many-Body tables above names:

* **Radial basis** – how the atomic density is expanded radially:
  blip (cubic B-spline), Gaussian, the orthonormal polynomials of
  ``D2_Poly4`` (``P4``) or the Bessel functions of ``D2_Bessel`` (``BS``).
* **Aggregation** – spherical (rotationally invariant sum) or
  orbital-wise (one channel per angular-momentum orbital).
* **Embedding function F** – applied per-channel before the invariant sum:
  ρ² (``SQ``), √ρ (``SQRT``), ρ·log(ρ) (``RLR``), or blip (``Blip``).

.. doxygenclass:: tadah::models::DM_Poly

DM_Dummy
~~~~~~~~

.. doxygenclass:: tadah::models::DM_Dummy

DM_mJoin
~~~~~~~~

.. doxygenclass:: tadah::models::DM_mJoin

