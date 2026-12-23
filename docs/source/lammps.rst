.. _lammps_usage:

Running a Potential in LAMMPS
=============================

``pair_style tadah`` runs a potential that ``tadah`` writes. It works in
serial and MPI builds of LAMMPS with the package ML-TADAH
(:ref:`installation_lammps`).

Loading a potential
-------------------

.. code-block:: none

    pair_style      tadah
    pair_coeff      * * pot.tadah ELEMENT1 ELEMENT2

The elements after the file name map the LAMMPS atom types, in order, to
elements of the potential (``NULL`` leaves a type out). The pair style
takes the positions as they are, without the potential's ``LSCALE``
(:ref:`load_transforms`).

.. _lammps_tables:

Tables
~~~~~~

.. code-block:: none

    pair_style      tadah table cubic

A potential that :ref:`EAMFAST` covers is evaluated from tables of its
pair function, density and embedding function. By default the tables are
septic polynomials, smooth to the third derivative at every node, so they
add no jump to the second and third derivatives of the energy, such as the
pressure derivative of the bulk modulus. ``table cubic`` takes cubic
polynomials on more nodes, smooth to the first derivative: force calls are
faster and energies and forces meet the same tolerance, but the second
derivative jumps at every node.

A potential that :ref:`EAMFAST` does not cover, such as a nonlinear model or
one with another many-body descriptor, evaluates the radial functions of the
descriptors that :ref:`RADTABLES` names from septic tables when that key is
true; a :ref:`DIMER` potential is evaluated analytically whatever its value.

.. _lammps_dimer:

DIMER potentials
~~~~~~~~~~~~~~~~

A potential of rigid diatomic molecules (:ref:`DIMER`) loads with the same
two lines. Its molecules are two atoms each, found from their bond or their
molecule ID, so the atom style needs bonds or molecule IDs
(``atom_style bond``, for example). Each molecule is kept within 0.1 Å of
the bond length of the ``DIMER`` key.

.. _lammps_compare_predict:

Comparison with tadah predict
-----------------------------

``tadah data write -f lammps`` writes a structure as a LAMMPS data file
with a general triclinic box, in the orientation of the dataset
(:ref:`cli_data_write`). LAMMPS rotates a cell that is not in its own
orientation (the first vector along +x, the second in the xy-plane with a
positive y component), and the atoms with it. The energy and the pressure
do not change; the positions, forces and pressure tensor that LAMMPS
writes are in the rotated frame.

A dump writes the positions and forces in the frame of the dataset, the
frame of ``tadah predict``, with the ``dump_modify`` line below. The
pressure tensor of the thermo output (``pxx`` to ``pyz``) is in the frame
of the dataset with ``thermo_modify triclinic/general yes`` in LAMMPS
releases from 30 Sep 2026 on. In earlier releases it stays in the rotated
frame, also with that line.

.. code-block:: none

    dump            forces all custom 1 forces.dump id x y z fx fy fz
    dump_modify     forces triclinic/general yes
