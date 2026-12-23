.. _expand:

Expanding an EAM Table
======================

``tadah expand`` turns a tabulated embedded-atom (EAM) potential into a
potential of Tadah!, for ``tadah predict`` (:ref:`prediction`) and
``pair_style tadah`` (:ref:`lammps_usage`). It needs a single-element
setfl table, the file LAMMPS reads with ``pair_style eam/alloy`` or
``pair_style eam/fs``; the options are listed in :ref:`cli_expand`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

The expansion
-------------

An EAM potential has three functions: the pair function
:math:`\phi(r)`, the density :math:`\rho(r)` and the embedding function
:math:`F(\bar\rho)` of the host density
:math:`\bar\rho_i=\sum_{j\ne i}\rho(r_{ij})`. The command fits each of
them with a sum of uniform quintic B-splines:

- :math:`\phi` and :math:`\rho` on :math:`[0, r_\mathrm{cut}]`, the cutoff
  of the table; both end at the cutoff with four continuous derivatives;
- :math:`F` on :math:`[0, 1.5\,\rho_\mathrm{max}]`, with :math:`F(0)=0`;
  beyond, :math:`F` is constant.

The fit is a linear least-squares fit of the values and the derivatives of
the table's functions, as LAMMPS evaluates them, with no iterative
solver. The same table and options give the same potential on every
machine.

The potential holds the pair function in a ``D2_Blip5`` pair term and the
density and the embedding function in one ``DM_Embed`` block
(:ref:`dm_embed`). Its energies are relative to the isolated atom: they are
the energies of the table less the table's :math:`F(0)` per atom, which is
0 for most tables.

Running the command
-------------------

The command below expands a table of the ``potentials`` directory of
LAMMPS and writes ``pot.tadah``:

.. code-block:: bash

   tadah expand --eam Cu_zhou.eam.alloy -o pot.tadah

A run takes a few seconds at most. A funcfl table (``pair_style eam``) and
a setfl table of more than one element are refused.

The crystal
~~~~~~~~~~~

The fitted range comes from a lattice scan of the crystal of the table. The
element line of a setfl table, ``<Z> <mass> <a0> <lattice>``, gives the
lattice and its constant. A table whose line gives none of fcc, bcc and hcp,
or a lattice constant that is not positive, needs ``--lattice``:

.. code-block:: bash

   tadah expand --eam table.eam.alloy --lattice fcc 3.615

The command never assumes a crystal: without ``--lattice`` such a table is
refused. A table whose line gives a crystal refuses ``--lattice``. An hcp
crystal has the ideal ratio c/a.

The fitted range
----------------

``--scan`` gives the smallest and the largest a/a0 of the scan, by default
0.75 and 1.10. The pair function and the density are fitted from
:math:`r_\mathrm{min}`, the nearest-neighbour distance at the smallest
a/a0, to the cutoff. The embedding function is fitted up to
:math:`\rho_\mathrm{max}`, the largest host density of the scan. The table
has full weight from :math:`0.9\,r_\mathrm{min}` and up to
:math:`1.25\,\rho_\mathrm{max}`, so that the edges of the fitted range are
fitted as well as its middle. Past the last density of the table,
:math:`F` is fitted as LAMMPS continues it: linearly.

The default range suits structures from equilibrium to a compression of
the volume to about 40 %. A smaller first value of ``--scan`` reaches
shorter distances and larger densities, for strongly compressed structures
or collisions, at the cost of more basis functions for the same accuracy.

Outside the fitted range
------------------------

Outside the fitted range each function continues smoothly:

- below :math:`0.9\,r_\mathrm{min}`, :math:`\phi` and :math:`\rho` continue
  as their quadratic Taylor polynomials there (:math:`\rho` as its linear
  one when the quadratic would turn back up before :math:`r=0`);
- above :math:`1.25\,\rho_\mathrm{max}`, the slope of :math:`F` falls
  linearly to 0 at :math:`1.5\,\rho_\mathrm{max}`;
- below half the host density at the largest a/a0 of the scan, :math:`F` is
  the quadratic through :math:`F(0)=0` that meets the value and the slope
  of the table there.

The last rule keeps the energy of the isolated atom exact and fits tables
whose :math:`F` has an infinite slope at 0, such as
:math:`F=-A\sqrt{\bar\rho}`, without a cost to the densities the scan
visits.

The command checks the shape of the result and prints whether each check
held; a check that fails gives a WARNING:

- :math:`\rho\ge 0` from :math:`r_\mathrm{min}` to the cutoff, within the
  target of its value;
- below :math:`r_\mathrm{min}`, :math:`\phi` falls with :math:`r` and is
  convex;
- below :math:`r_\mathrm{min}`, :math:`\rho\ge 0` and is monotone;
- above :math:`\rho_\mathrm{max}`, :math:`F` is finite and its slope keeps
  one sign.

A table whose pair function is not repulsive at :math:`r_\mathrm{min}`
fails the second check; a smaller first value of ``--scan`` moves the
continuation to shorter distances.

Size and accuracy
-----------------

``--tolerance`` gives two accuracy targets: an energy, by default
1e-4 eV/atom, and a force, by default 1e-3 eV/Å. The command turns them
into a target for the value and one for the derivative of each function on
its fitted range.

At each size of the ladder 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, ... up
to ``--maxbasis`` (by default 512), the measure :math:`M` of a function is
the larger of the ratios of its largest value and derivative errors to
their targets, leaving out a ratio that no size up to ``--maxbasis`` meets;
when neither is met by any size, :math:`M` is the value ratio. The function
takes the smallest size with :math:`M \le 1`, else the size of the
smallest :math:`M`, the smaller of equal ones. A larger ``--maxbasis``
never turns a function that meets its targets into one that misses them,
and when no size meets either target, never gives a larger value error; a
smaller one gives a smaller potential, which ``pair_style tadah`` evaluates
faster.

The targets of the value and the derivative of each function assume that
every error adds up over the neighbours of an atom, so they are strict: a
potential can be accurate to the tolerances while a function misses its
own targets. The potential itself is held to the tolerances on the scan:
its energy per atom, and the force on one atom of the crystal displaced by
0.02 a. A WARNING names a potential that misses either, and the a/a0 of
the scan where its energy error exceeds the tolerance: a narrower
``--scan`` leaves them out.

Tables whose functions are cubic splines through a few knots have jumps of
the second derivative, which a uniform basis follows slowly. Such a table
can miss the targets of its derivatives at any ``--maxbasis``; the report
gives the errors it reaches.

The report
----------

At ``--verbose`` 1 and above the command prints:

Functions
   For each of ``phi``, ``rho`` and ``F``: the number of basis functions,
   the largest error of the value and of the derivative on its fitted
   range, each with its target and the ratio of the error to the target.
   A value or derivative whose error exceeds its target gets a line below:
   the smallest and the largest :math:`r` (Å), or density for ``F``, at
   which it does.

Scan
   The largest error of the energy (meV/atom), of a force component on one
   displaced atom (meV/Å) and of the pressure (GPa) of
   the crystal over the scan, against the table.

Checks of the shape
   Whether each check of `Outside the fitted range`_ held.

Using the potential
-------------------

The potential is used as a potential that ``tadah train`` writes:

.. code-block:: bash

   tadah predict -p pot.tadah -d data.tadah

In LAMMPS, ``pair_style tadah`` takes it with the element of the table:

.. code-block:: none

   pair_style tadah
   pair_coeff * * pot.tadah Cu
