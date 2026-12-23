.. _mlips:

Trained MLIPs
=============

This page offers the published potentials for download, with the papers that describe them. The native Tadah! files run with ``tadah predict`` and, in LAMMPS, with ``pair_style tadah``, which needs a LAMMPS built with the package ML-TADAH (:ref:`installation_lammps`). With ``tadah predict``, Tadah!N2 takes a structure of exactly two molecules (four atoms), without periodic images, and gives its energy alone; its forces and stresses come from LAMMPS, in which a crystal of N₂ runs.

The native Tadah! files below (Tadah!N2, Tadah!Kr1 and Tadah!Kr2) hold the settings of their fit and of the run that wrote them in their :ref:`training record <training_record>`, a comment block from which no key is read. ``tadah predict`` and ``pair_style tadah`` load them without a notice of retired keys.

The three native potentials are below :term:`C^3`: they load with warnings, and give the published results unchanged. Tadah!N2 has a step in its energy where the centres of two molecules reach the cutoff less the bond length, and is C^2 at the knots of its blips and C^1 at its cutoff, 12 Å. Tadah!Kr1 and Tadah!Kr2 are C^2 at the cutoff of their ZBL term, and C^1 at their outer cutoffs, 11.2 Å and 12 Å.

N2
--

A machine-learned interatomic potential specifically designed to study the phase diagram of N₂ up to 10 GPa. The model uses ``pair_style tadah``, which requires a LAMMPS built with the package ML-TADAH (:ref:`installation_lammps`). Its performance above 10 GPa is unknown. At higher pressure, its predictions are expected to diverge gradually from experimental results. It won't support high-pressure polymerisation or bond breaking in general due to its rigid nature.

It describes rigid molecules, a ``DIMER`` model of bond length 1.1014 Å; the page :ref:`Running a Potential in LAMMPS <lammps_dimer>` gives the molecules that a LAMMPS run of it needs. Each pair of molecules whose centres of mass are within the cutoff less the bond length is evaluated as one cluster of four atoms; ``compute pe/atom`` gives each atom the sum of its energies in the clusters that contain its molecule, so the per-atom energies sum to the potential energy.

Like every ``DIMER`` potential, it is evaluated with every atom as Z = 1, so its descriptors name the element pairs ``* *`` (:ref:`DIMER`).

Tadah!N2 is the potential of the publication cited below, fitted to data computed by the authors of that publication.

:download:`Tadah!N2 <mlips/tadah.n2>`

`Understanding solid nitrogen through molecular dynamics simulations with a machine-learning potential <https://doi.org/10.1103/PhysRevB.110.184107>`_

Kr
--

A two-body interatomic potential that performs exceptionally well given its simplicity. Two versions are provided. The first model (``Tadah!Kr1``) was fitted to dimers computed with coupled-cluster theory with single, double and perturbative triple excitations (CCSD(T)). The energies of the second model (``Tadah!Kr2``) were corrected using equilateral Kr trimers. The latter model is recommended.

Tadah!Kr1 and Tadah!Kr2 are the two potentials of the publication cited below, written in the Tadah! format; they give the same energies. Each is fitted to data computed by the authors of that publication. Both potentials show very good agreement with experimental data for the equation of state, melting point, and neutron scattering of the fluid. They offer significant improvements over many empirical potentials at higher pressures while retaining applicability at ambient conditions.

Both potentials are optimised with :ref:`nested fitting <nested_fitting>`. They include the classical ZBL potential for energies above 1 keV, smoothly joined to the CCSD(T)-based model. In other words, the Tadah! potentials are stiffer in the core electron region, where the ZBL screening function is often inadequate.

- :download:`Tadah!Kr1 <mlips/Tadah.Kr1>`
- :download:`Tadah!Kr2 <mlips/Tadah.Kr2>`

The two original potentials of the publication cited below are in the file format of the program Ta-dah! (``pair_style tadah/tadah``, documented at `Ta-dah! <https://ta-dah.readthedocs.io/en/latest/>`_). Tadah! does not read this format.

- :download:`Ta-dah!Kr1 <mlips/ta-dah.kr1>`
- :download:`Ta-dah!Kr2 <mlips/ta-dah.kr2>`

`An Accurate Machine-Learned Potential for Krypton under Extreme Conditions <https://doi.org/10.1021/acs.jpclett.4c03272>`_
