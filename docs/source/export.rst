.. _export:

Writing an EAM File
===================

``tadah export`` writes a potential of Tadah! as a setfl file, the file
that LAMMPS reads with ``pair_style eam/alloy`` or ``pair_style eam/fs``,
for every element of the potential. It needs a potential of the EAM form,
below; the options are listed in :ref:`cli_export`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Potentials of the EAM form
--------------------------

A potential has the EAM form when its model is linear (``BF_Linear`` or
``Kern_Linear``), ``DIMER`` is false, and it has a pair term and at most
one many-body term of the EAM form: one ``DM_Embed`` block
(:ref:`dm_embed`) or ``DM_REAM`` (:ref:`dm_ream`). Its energy is then

.. math::

   E = \sum_i F_i(\bar\rho_i)
       + \frac{1}{2}\sum_i \sum_{j\ne i} \phi_{ij}(r_{ij}),
   \qquad
   \bar\rho_i = \sum_{j\ne i} \rho_{ij}(r_{ij}),

for atoms :math:`i` and :math:`j` of the elements of ``ATOM``:
:math:`\phi_{ij}` is the pair term, :math:`\rho_{ij}` the density at an
atom of the element of :math:`i` from a neighbour of the element of
:math:`j`, with its :ref:`WATOM` weight, and :math:`F_i` the embedding
function plus the ``BIAS`` energy of the element of :math:`i`, which an
atom has at every density. ``NORM`` does not change these functions.

Running the command
-------------------

The command below writes the potential ``pot.tadah`` of tantalum and
tungsten for ``pair_style eam/alloy``:

.. code-block:: bash

   tadah export -p pot.tadah -o TaW.eam.alloy

A LAMMPS script takes the file as any setfl file:

.. code-block:: none

   pair_style eam/alloy
   pair_coeff * * TaW.eam.alloy Ta W

The file lists the elements in the order of ``ATOM``. Its header names the
potential and the grids. Each element line gives the mass of the element
and the lattice of ``--lattice``, or ``0 none`` without it.

eam/alloy or eam/fs
~~~~~~~~~~~~~~~~~~~

``--style alloy``, the default, writes one density per element of the
neighbour, the same at an atom of every element. It holds the potential
when :math:`\rho_{ij}(r) = c_i\,\rho_j(r)` for every pair of elements, as
with a ``WATOM`` weight per element; the file then holds
:math:`F_i(c_i\bar\rho)` for each element. A ``WATOM`` weight per element
pair does not factor so, as a rule. ``--style fs`` writes the density of
each pair of elements.

The grids
---------

The r grid has ``--nr`` nodes, by default 10000, from 0 to the largest
cutoff of the potential. The density grid has ``--nrho`` nodes, by default
10000, from 0 to ``--rhomax``. Without ``--rhomax`` it ends at the density
from which every embedding function is constant: the largest end of the
supports of its basis functions, for the ``Blip``, ``Blip5``,
``WendlandC2`` and ``WendlandC4`` bases of ``DM_Embed`` and the ``Blip``
and ``Blip5`` bases of ``DM_REAM``. Under ``--style alloy`` this end is
divided by the smallest factor :math:`c_i`. An embedding function of a
``Gaussian`` or ``Knot5`` basis is constant above no density, and
``--rhomax`` gives the end of its grid.

Beyond the last density, LAMMPS continues :math:`F_i` linearly with its
slope there. A ``--rhomax`` below the end of the support therefore changes
the energy of an atom of a larger density.

A potential without a many-body term has densities of 0 and an
:math:`F_i` of its ``BIAS`` energy alone, on a density grid that ends
at 1.

Accuracy
--------

Between the nodes, LAMMPS interpolates each table with cubic polynomials.
The report of the command gives, for each function written, the largest
error of its derivative relative to the largest magnitude of that
derivative: of :math:`\phi_{ij}` and :math:`\rho_{ij}` from a quarter of
the cutoff to the cutoff, and of :math:`F_i` from the third node of the
density grid to its end. The first two segments of :math:`F_i`, which only
nearly isolated atoms reach, have an error of their own in the report:
the interpolation is least accurate there.

On a displaced bcc crystal, the forces of the files of four potentials,
of Ta and of Ta and W, agree with those of ``pair_style tadah`` within
1e-8 eV/Å at the default grids.
