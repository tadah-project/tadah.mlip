.. _fit_balance:

The Balance Table
=================

The :term:`balance table` of a fit shows how the sum that the fit
minimises (:ref:`fit_objective`) is shared among its quantities and
datasets, and how many of the :term:`linear parameters <linear parameter>`
each of them determines. This
page describes where the table is, its columns and how to read it, with
the fits of :ref:`cli_example_4`.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Where the table is
------------------

A plain fit prints the table after its fit, and a nested fit prints that
of its best potential once, when the run ends; at ``-v 0`` neither prints
it. Every potential that ``tadah train`` writes keeps it at the end of its
:ref:`training record <training_record>`; the
:fit:key:`DUMP <FITMODE.DUMP>` and :fit:key:`!BDUMP <FITMODE.BDUMP>`
archives of a nested fit do not.

A fit of the kernel system (:fit:key:`FORM KERNEL <FORM.KERNEL>`), and one
whose ``FIX`` lines hold every linear parameter, have no table: the line
reads ``Fit balance: none``, with the reason.

The lines of the table
----------------------

The first fit of :ref:`cli_example_4` fits the energies and forces of 100
cells of 54 atoms with nine linear parameters and the default error scales:

.. literalinclude:: ../../examples/CLI/balance_table/default.balance.txt
   :language: text

The first line gives :ref:`LAMBDA <LAMBDA>`, the number of linear
parameters the solve fitted and its rank. The rank counts the directions
the solve keeps: the algorithms :fit:algo:`TADAH:QR` and
:fit:algo:`TADAH:CHOLESKY` keep all of them, :fit:algo:`TADAH:SVD` and
:fit:algo:`TADAH:SVD_EVIDENCE` those above their
:fit:key:`RANK_TOL <SOLVER.RANK_TOL>`. With ``FIT LAMBDA`` the first line
gives ``FIT LAMBDA`` in place of the value, with the lambda that the evidence
approximation found. With ``FIX``
lines it gives the number of linear parameters held, which the solve did
not fit. Under ``ENORM SQRT`` it says so
(:ref:`ENORM <ENORM>`).

Under :fit:key:`LAMBDA_CRITERION` ``GCV`` or ``LOO`` the first line gives
the lambda that the criterion chose and its cross-validation r/sigma: the
square root of the mean, over the observations, of
:math:`p_i m_i (r_i/\sigma_i)^2`, weighted as in the sum that the fit
minimises (:ref:`fit_objective`). Under ``LOO`` :math:`r_i` is the
residual of observation :math:`i` predicted by the fit without it; under
``GCV`` the residuals of the fit are scaled by :math:`N/(N - \gamma)`,
with :math:`N` observations and :math:`\gamma` effective parameters.

The criterion searches lambda until its error rises on both sides of
the minimum, between bounds where the penalty leaves the fit unchanged in
every direction the solve keeps, or leaves nothing of the data. A lambda
at either bound is said to be there: the error falls, or stays level,
up to that bound.

The error scales follow: :ref:`ESIGMA <ESIGMA>`, and :ref:`FSIGMA <FSIGMA>`
and :ref:`SSIGMA <SSIGMA>` with both values, a and b, each to 4 significant
digits.

One row follows per quantity over every dataset (``all``) and, with several
datasets, one per dataset (the k-th :ref:`DBFILE <DBFILE>` entry), then the
prior's row. The ``all`` row pools the entries of every dataset.

The rows are of the training data as the fit read it, after :ref:`EFILTER
<EFILTER>`, :ref:`FFILTER <FFILTER>` and :ref:`ZERO_COM_FORCE
<ZERO_COM_FORCE>`. A dataset of ``WDBFILE 0`` has no entry in them. In a
nested fit they are of its training data, not of the validation data that
its loss measures.

The columns
-----------

``n``
   The observations, as the sum counts them: one per structure for the
   energy, at most three per atom for the forces and at most six per stress
   tensor. An entry of priority 0 is not one, and neither is an entry zero
   by symmetry.
``RMSE``, ``unit``
   The root mean square residual over every entry of priority above 0,
   those zero by symmetry included. The unit is that of the quantity's
   metric: meV/atom for the energy per atom (under ``ENORM SQRT`` too), eV/Å
   for the force components, GPa for the nine entries of each stress
   tensor. The row of a dataset is the RMSE that ``tadah predict -A`` gives
   for it with the same filters, and the ``all`` row the RMSE in its column
   ``All``. The ``all`` row is not the mean over the datasets that the
   ``[avg]`` metrics of a nested fit give.
``r/sigma``
   The root mean square of residual over error scale, over the same
   entries. Below 1 the residuals are within their error scale on average,
   not each one. Under ``ENORM SQRT`` the energy's residual is per square
   root of the atoms, and ``ESIGMA`` is in meV per √atom. For cells of N
   atoms, ``r/sigma`` is then the RMSE times √N over ``ESIGMA``.
``share``
   The part of the minimised sum; that of the prior is the ``LAMBDA``
   penalty.
``gamma``
   The :term:`effective parameters`, :math:`\mathrm{tr}(H^{-1} H_q)`
   with :math:`H` the matrix of the sum and :math:`H_q` the part of the
   quantity's rows: how many linear parameters the quantity determines.

A row without an entry of priority above 0 has ``-`` for ``RMSE`` and
``r/sigma``. Such a row is that of a dataset of ``WDBFILE 0``, of a dataset
that the filters empty, or of a quantity whose every structure has
priority 0. Over the ``all`` rows and the prior's row, ``share`` sums to 1
and ``gamma`` to the rank. The ``n``, ``share`` and ``gamma`` of the rows of
the datasets sum to those of their ``all`` row.

Reading a quantity the others outweigh
--------------------------------------

A quantity with a small share and few effective parameters has its
linear parameters set by the other quantities, and its residuals are what
they leave. Above, the energies have 0.5 % of the sum and 1.055 effective
parameters. That is about the one linear parameter that only they determine,
the constant energy per atom of :ref:`BIAS <BIAS>` ``true``. The forces
determine the other eight.

The energies' ``r/sigma`` of 0.1270 shows that this costs nothing at the
stated accuracy: the linear parameters the forces set give energies well within
``ESIGMA`` 1 meV/atom. A quantity the others outweigh whose ``r/sigma`` is
above 1 misses the accuracy its error scale states. A smaller error scale
gives it more of the sum. The second fit of the example asks for energies
ten times as accurate, with ``ESIGMA 0.1``:

.. literalinclude:: ../../examples/CLI/balance_table/esigma.balance.txt
   :language: text

The energies have 32 % of the sum and 4.122 effective parameters. Their
RMSE falls from 0.1270 to 0.1199 meV/atom, and that of the forces rises
from 0.01363 to 0.01377 eV/Å. The energies' ``r/sigma`` of 1.199 shows
that the nine linear parameters do not reach 0.1 meV/atom. A third of the sum
buys 6 % in energy RMSE, and the forces pay for it: :ref:`an error scale
adds no capacity to the model <fit_objective_wide_range>`.
