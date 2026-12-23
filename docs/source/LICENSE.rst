.. _licence:

Licence
=======

Tadah! is distributed under the GNU Lesser General Public License, version
2.1 or any later version (LGPL-2.1-or-later). This page names the files with
other terms, states the terms of a trained potential and holds the texts of
the licences.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

The documentation and the examples are distributed under the same licence.
Every source file of Tadah! names its licence in a line that starts with
``SPDX-License-Identifier``.

Two files hold LAMMPS code: ``pair_tadah.cpp`` and ``pair_tadah.h`` in the
directory ``lammps/ML-TADAH``, which a LAMMPS build compiles for
``pair_style tadah``. So do the patches of LAMMPS in
``lammps/integration/patches``, which that build compiles as well. They are
distributed under the licence of LAMMPS, the GNU General Public License,
version 2 (GPL-2.0-only).

The third-party sources in the directories named ``external``, and the
Catch2 files in ``cmake/testing``, keep their own licences. The install
writes the licence of Tadah! and ``THIRD-PARTY-NOTICES.txt`` into
``share/doc/tadah`` under the install prefix. The notices name each part of
other software that the build compiles into ``tadah`` and its libraries,
with its licence, its sources and its licence texts.

.. _licence_potentials:

Potentials and their training data
----------------------------------

A potential that ``tadah`` trains is the user's output. The licence covers
the output of a program that uses Tadah! "only if its contents constitute a
work based on the Library (independent of the use of the Library in a tool
for writing it)" (section 0). The terms of the data that a potential is
trained on apply to the potential. The help of the option ``--structure``
(:ref:`structure`) names the terms of the data that each online database
gives.

GNU Lesser General Public License, version 2.1
----------------------------------------------

.. literalinclude:: ../../LICENSE
   :language: text

GNU General Public License, version 2
-------------------------------------

.. literalinclude:: ../../LICENSE.GPL-2.0
   :language: text
