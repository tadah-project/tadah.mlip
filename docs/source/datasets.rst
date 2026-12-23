.. _dataset:

Datasets
========

A dataset is a text file of atomic structures. Each structure holds its
cell and the positions of its atoms, and its energy, forces and stress
tensor. This page gives the format of the file, its units and how a file
is made from the output of a DFT code. A command takes datasets with the
key :ref:`DBFILE` of its configuration file or with its option ``-d``.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

The format
----------

A dataset holds one structure after another, and a blank line separates
two structures. The number of atoms may differ from one structure to the
next. Each structure has the following lines:

.. code-block:: text

    Comment line
    eweight fweight sweight
    energy T
    cell vector a
    cell vector b
    cell vector c
    stress tensor row s_1
    stress tensor row s_2
    stress tensor row s_3
    Element px py pz fx fy fz
    ...
    <blank line>

- The first line is a comment line; it is used as a label for a structure.
  It must not be a blank line.
- ``eweight``, ``fweight`` and ``sweight`` are the :term:`priorities
  <priority>` of the structure's energy, forces and stress in a fit; without
  this line they are 1 1 1 (a blank line is not allowed in its place). A
  priority of 0 means that the structure has no such data, and the fit
  leaves it out (:ref:`fit_objective`).
- ``energy`` is the total energy of the structure, in eV, and ``T`` its
  temperature, in K. ``T`` may be left out.
- The three cell lines are the lattice vectors **a**, **b** and **c**, one
  vector per line, as Cartesian components in Å, in either handedness.
- The three stress lines are the rows of the **Cauchy stress** tensor in
  eV/Å³, **positive under tension**:
  :math:`\sigma = \frac{1}{V} \frac{\partial E}{\partial \varepsilon}`,
  without a kinetic (ideal-gas) part.
- Each atom has one line: its element symbol, such as Fe or Ti, the
  Cartesian coordinates of its position in Å and the components of the
  force on it in eV/Å. Fields after the seventh are ignored. An atom may lie
  outside the cell; positions need no wrapping.
- A structure with an energy line of more than two numbers, a cell or
  stress line of other than three numbers, an atom line of fewer than seven
  fields, or a value that is not a finite number (``nan``, ``inf``,
  ``1e309``) is refused, naming the file and the structure.

.. _units:

Units
-----

A dataset is in eV and Å: energies in eV, cell vectors and positions in Å,
forces in eV/Å and stresses in eV/Å³.

.. _dataset_convert:

Converting DFT output
---------------------

``tadah data convert`` writes a dataset from the output files of the DFT
codes it reads, and from extended XYZ files, in the format and the units
above. The commands below, run in the directory of a VASP run, convert its
OUTCAR or its ``vasprun.xml``:

.. code-block:: bash

    tadah data convert --dft-file OUTCAR -o run1.tadah
    tadah data convert --dft-file vasprun.xml -o run1.tadah

The command below converts the ``.md`` files of a CASTEP molecular dynamics
run whose continuations wrote files of their own into one dataset. The
files are given in the order of the run:

.. code-block:: bash

    tadah data convert --dft-file md_1.md md_2.md md_3.md -o md.tadah

The command below converts an extended XYZ file, such as one that ASE
writes, into one structure per frame:

.. code-block:: bash

    tadah data convert --dft-file salt.extxyz -o salt.tadah

:ref:`cli_data_convert` gives the formats it reads, the choice of the VASP
file, the keys of an extended XYZ file that it reads, what each structure
gets (its energy, stress and priorities), its options and its warnings.
