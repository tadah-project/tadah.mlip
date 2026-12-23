.. _fit_objective:

What a Fit Minimises
====================

This page describes the sum that every fit of Tadah! minimises: which
observations it counts, the :term:`error scales <error scale>` and
:term:`priorities <priority>` that weight them, and how a line of a
retired key is converted. It applies to every fit of ``tadah train``
(:ref:`training_page`), that of each evaluation of a nested fit too, and
to the C++ API.
The keys are listed in :ref:`ConfigSection`; the :term:`balance table` of
a fit shows how it shares the sum (:ref:`fit_balance`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

The sum a fit minimises
-----------------------

A fit finds the :term:`linear parameters <linear parameter>` :math:`w`
(the ``WEIGHTS`` of the potential) that minimise

.. math::

   \sum_i p_i\, m_i \left(\frac{r_i}{\sigma_i}\right)^2
   + \lambda \sum_j w_j^2

over the observations :math:`i` of the training data. Each observation has
its residual :math:`r_i` (reference value minus prediction), its error
scale :math:`\sigma_i` and its priority :math:`p_i`.
:math:`\lambda` is :ref:`LAMBDA`, and the penalty runs over every
linear parameter but the intercepts of :ref:`BIAS <BIAS>`. The observations are:

- the energy of each structure, with :ref:`ENERGY` ``true`` (the default).
  Its residual is that of the total energy divided by :math:`N`, the
  number of atoms of the structure (:ref:`ENORM` ``ATOM``, the default), or
  by :math:`\sqrt N` (``ENORM SQRT``);
- each Cartesian force component, with :ref:`FORCE <FORCE>` ``true``;
- the stress tensor of each structure, with :ref:`STRESS <STRESS>`
  ``true``: its six independent entries, the off-diagonal ones (xy, xz, yz)
  with :math:`m_i = 2`. The sum over a tensor is then that over its nine
  entries, the squared Frobenius norm of the residual tensor, the same in
  every orientation of the cell. :math:`m_i = 1` for every other
  observation.

The costs are summed; nothing is averaged per structure, per dataset or
per quantity. A 54-atom cell gives one energy and 162 force components, a
2-atom cell one energy and 6 force components. A row of priority 0 is not
an observation, and neither is a force component that is zero by symmetry
(to rounding), as the y and z forces of a dimer along x. A rigid
translation of the atoms changes neither the count nor the fit, and
neither does a dataset of priority 0.

Error scales
------------

Each error scale is given in the unit of the metric that measures its
quantity: meV/atom for energies (:ref:`ESIGMA`, default 1), eV/Å for forces
(:ref:`FSIGMA`, default 0.1) and GPa for stresses (:ref:`SSIGMA`, default
0.5; 1 GPa = 6.241509074e-3 eV/Å³). The data files keep eV, Å and eV/Å³.

``FSIGMA a b`` and ``SSIGMA a b`` take a second value, the relative part
:math:`b` (default 0). The error scale of the forces of a structure is then

.. math::

   \sigma_s = \sqrt{a^2 + (b\, M_s)^2},

with :math:`M_s` the root mean square of the structure's own reference force
components (for stresses, of the nine entries of its reference stress).
:math:`a` must be above 0, so a structure with small forces keeps a finite
error scale.

Only the ratios of the error scales and :ref:`LAMBDA` shape the fit: every
error scale multiplied by :math:`c` fits as ``LAMBDA`` multiplied by
:math:`c^2`. A smaller ``ESIGMA`` pulls the fit towards the energies. At
``-v 2`` every fit names its error scales and which are defaults, for
example::

   INFO: Fit error scales: ESIGMA 1 meV/atom (default), ENORM ATOM
   (default), ENERGY true (default), FSIGMA 0.1 0 eV/Å (default; FORCE
   false), SSIGMA 0.5 0 GPa (default).

A potential keeps the error scales of its fit in its
:ref:`training record <training_record>`.

Energy per atom or per square root of the atoms
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``ENORM ATOM``, the default, is the recommended choice: ``ESIGMA`` then
means the same accuracy for a 2-atom and for a 250-atom cell, as the energy
RMSE of ``tadah predict -A`` does. A cell repeated :math:`k` times in a
supercell fits as the cell with each force priority multiplied by
:math:`k`: its energy per atom and its stress are those of the cell, its
force components :math:`k` times as many.

``ENORM SQRT`` divides the energy residual by :math:`\sqrt N`, the rule of
independent errors of the atoms, and ``ESIGMA`` is then in meV per
:math:`\sqrt{\text{atom}}`. At the same ``ESIGMA`` the energy of a 54-atom
cell costs 54 times what it costs under ``ENORM ATOM``, an error scale per
atom of :math:`\text{ESIGMA}/\sqrt{54}` (0.14 meV/atom for ``ESIGMA 1``).

Quantities left out of a fit
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``ENERGY``, ``FORCE`` and ``STRESS`` choose the quantities a fit observes
(``FORCE`` and ``STRESS`` are ``false`` by default, as a dataset may hold
placeholder forces or stresses). A fit refuses an error scale other than its
default for a quantity it leaves out, which would change nothing:
``ESIGMA`` or ``ENORM SQRT`` with ``ENERGY false``, ``FSIGMA`` with
``FORCE false``, ``SSIGMA`` with ``STRESS false``. It refuses all three
``false``. ``tadah predict`` does not check them: a potential trained with
``FORCE true`` predicts without ``-F``.

Priorities
----------

The priority of an observation is the product of two numbers, each >= 0:

- the ``eweight``, ``fweight`` or ``sweight`` of the structure, the second
  line of its entry in the data file (:ref:`dataset`);
- the :ref:`WDBFILE <WDBFILE>` value of its dataset (1 without ``WDBFILE``).

A per-structure value of 0 means that the structure has no such label.
Its energy (forces, stress) is left out of the fit, of the metrics of
``tadah predict -A`` and of a nested fit, and of the data statistics. An
energy whose ``eweight`` is 0 takes no part in the derived ``ESHIFT``.
``WDBFILE 0`` leaves a dataset out of the fit only: its structures still
count for the energy shift, the filters and the data statistics. A negative or non-finite value
is refused.

Priorities say which structures and datasets matter more; the error
scales set the balance between energies, forces and stresses.

LAMBDA and the linear parameters
--------------------------------

:ref:`LAMBDA` is the prior precision of the linear parameters against the
sum above: a larger ``LAMBDA`` pulls them towards 0. Because the
sum counts every observation, ``LAMBDA`` acts more weakly on a fit of more
data. The line ``FIT LAMBDA`` finds it by the evidence approximation
(:ref:`fitmode_fit_fix`).

Under ``FIT LAMBDA``, the line :fit:key:`LAMBDA_CRITERION` in the
``SOLVER`` block of the stage chooses ``LAMBDA`` by cross-validation in
place of the evidence approximation: ``GCV`` at the minimum of the
generalised cross-validation error, ``LOO`` at that of the leave-one-out
error. Both errors leave out one observation at a time: a force component
is left out while the other observations of its structure stay in, so the
error is optimistic. The balance table gives the chosen ``LAMBDA``
(:ref:`fit_balance`).

Under ``FIT LAMBDA``, the line ``POSTERIOR true`` in the ``SOLVER`` block
of the stage writes the posterior of the linear parameters into the
potential (:fit:key:`POSTERIOR`), from which ``tadah predict --std`` gives
the standard deviation of each predicted energy (:ref:`cli_predict`). The
fit estimates one noise level for all its residuals over their error
scales: the standard deviation of an energy holds only when the error
scales stand in the ratio of the errors that the model makes.

.. _fit_objective_wide_range:

Data that spans a wide range
----------------------------

A training set that holds hot, liquid or strongly compressed structures
beside near-equilibrium ones has larger residuals on the hot and
compressed structures. With one absolute error scale they take most of the
sum, and the accuracy near equilibrium drops.

The recommended remedy is a dataset priority: a ``WDBFILE`` value below 1
for the datasets of large residuals (``WDBFILE 1 0.1`` gives the second
dataset a tenth of the priority of the first). It is explicit, and it keeps
the meaning of the error scales.

The relative part of ``FSIGMA`` and ``SSIGMA`` suits a dataset whose
structures differ widely in force (or stress) magnitude. With ``FSIGMA 0.1
0.2``, the error scale of a structure of RMS force well above 0.5 eV/Å is
about 20 % of that RMS force. That of a structure of small forces stays
near 0.1 eV/Å. The default, ``b`` 0, gives every force component the
same error scale.

Neither adds capacity to the model: priorities and error scales move
accuracy between data. A nested fit can fit ``ESIGMA``, ``FSIGMA``,
``SSIGMA`` and ``WDBFILE`` against the validation metrics and properties of
a run (:fit:key:`FIT.TARGET.ESIGMA`). Its loss-term weights are the
multipliers of the terms of its loss, not of the observations of a fit
(:ref:`nfp_targets_losses`).

.. _fit_objective_conversion:

Converting the retired keys
---------------------------

``EWEIGHT``, ``FWEIGHT``, ``SWEIGHT``, ``WDBFILE_AUTO`` and
``EWEIGHT_TEMP`` are retired. Every reader of a potential refuses a
potential that has a line of one of them, and ``tadah upgrade`` leaves the
line out (:ref:`potential_upgrade`).

Every fit refuses a configuration that has one of these lines. The message
names each line and its conversion, and marks each line whose conversion is
to delete it. The ``SIGMA`` line of an ``OALGO 3`` potential is
refused as well (:ref:`SIGMA`). So is a line of the
retired ``UNCERTAINTY``, until it is deleted (:ref:`UNCERTAINTY`).

The conversions:

.. list-table::
   :header-rows: 1
   :widths: 35 65

   * - Retired line
     - Replacement
   * - ``EWEIGHT w``
     - ``ESIGMA`` = 1000 / (N √w) meV/atom for cells of N atoms. For cells
       of different sizes, ``ESIGMA`` = 1000 / √w with each structure's
       ``eweight`` multiplied by N² gives the sum of the retired line: w
       times the squared residual of each total energy.
   * - ``EWEIGHT 0``
     - ``ENERGY false``
   * - ``FWEIGHT w``
     - ``FSIGMA`` = 1 / √w eV/Å; with ``FORCE false``, the line deleted
       (``FSIGMA`` keeps its default)
   * - ``FWEIGHT 0``
     - ``FORCE false``
   * - ``SWEIGHT w``
     - ``SSIGMA`` = 160.2 / √w GPa, exact for the diagonal entries only (a
       fit counts each off-diagonal entry twice); with ``STRESS false``,
       the line deleted (``SSIGMA`` keeps its default)
   * - ``SWEIGHT 0``
     - ``STRESS false``
   * - ``WDBFILE_AUTO a``
     - each ``WDBFILE`` value (1 for every dataset without ``WDBFILE``)
       multiplied by :math:`n_d^{-a}`, :math:`n_d` the number of structures
       of dataset d after ``EFILTER`` and ``FFILTER``
   * - ``WDBFILE_AUTO 0``
     - the line deleted (``WDBFILE`` as it is)
   * - ``EWEIGHT_TEMP T``
     - no key: ``WDBFILE`` and the ``eweight`` of each structure
   * - any of them in a fit of :fit:key:`FORM KERNEL <FORM.KERNEL>`
     - the line deleted, with ``ESIGMA 1000`` (or ``LAMBDA`` × 10⁶ with
       ``ESIGMA 1``): the solve is then :math:`(K + \lambda I)\,w = t` on
       the energies per atom in eV, which no priority enters
