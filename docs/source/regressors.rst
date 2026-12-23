.. _regressors:

Regressors
==========

This page shows how to choose the model that a training configuration fits
to the descriptors (:ref:`descriptors`): the :ref:`MODEL` key selects a
regressor and its kernel or basis function, and further keys configure it
(:ref:`ConfigSection`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _regressors_choosing:

Choosing a model
----------------

A linear model is the recommended start: ``MODEL M_BLR BF_Linear`` fits one
:term:`linear parameter` per descriptor component. It has the fewest, so
its fit and its energies are the fastest to compute. Only a linear model
can run on the fast kernel of ``pair_style tadah``; :ref:`EAMFAST <EAMFAST>`
gives every condition.

A non-linear model is the next step when a linear one leaves errors too
large. ``M_BLR BF_Expand`` with ``MPARAMS 2`` adds the square of each
descriptor component: a curvature in every component, fitted in closed form
like a linear model. It has :math:`2D - N` linear parameters for :math:`D`
components, :math:`N` of them the intercept columns of ``BIAS true``
(:ref:`bias_term`), which get no square. Its energy grows with the square of
a component outside the range of the training data, faster than that of a
linear model.

``M_BLR BF_Polynomial2`` fits the products of pairs of descriptor
components, :math:`D(D+1)/2` linear parameters for :math:`D` components.
``M_KRR`` with a kernel such as ``Kern_RBF`` fits one linear parameter per basis
vector (:ref:`SBASIS`). A larger basis gives a more flexible model, and the
fit and every energy cost more: the kernel is evaluated against every basis
vector.

Syntax
------

.. code-block:: ini

   MODEL  <Regressor>  <Kernel | BasisF>

* ``<Regressor>`` – one of the names under **Regressors** below
  (``M_KRR``, ``M_BLR``).
* ``<Kernel>`` – required for kernel methods (one of the *Kernels*
  subsection).
* ``<BasisF>`` – required for linear / basis-function methods (one of
  the *Basis Functions* subsection).
* An ``M_KRR`` model is fitted by the sum of :ref:`fit_objective`; the
  objective :fit:key:`FORM KERNEL <FORM.KERNEL>` of ``STAGE1`` fits it to
  energies alone, by its kernel system.
* Further keys such as :ref:`MPARAMS` and :ref:`SBASIS` configure the
  model and are listed in each regressor's entry.

The names are case-sensitive. Kernel ridge regression with an RBF kernel:

.. code-block:: ini

   MODEL     M_KRR  Kern_RBF
   MPARAMS   1.0        # sigma: K(b, x) = exp(-|x - b|^2 / (2 sigma^2))
   SBASIS    100        # basis vectors: e0 and 99 training descriptors

Bayesian linear regression with each descriptor component and its square:

.. code-block:: ini

   MODEL     M_BLR  BF_Expand
   MPARAMS   2          # K: x and x^2 of each component

Bayesian linear regression with the second order polynomial basis function:

.. code-block:: ini

   MODEL     M_BLR  BF_Polynomial2

.. _nonlinear_models:

Non-linear models
-----------------

``M_KRR`` with ``Kern_RBF``, ``Kern_Polynomial``, ``Kern_Quadratic``,
``Kern_LQ`` or ``Kern_Sigmoid``, and ``M_BLR`` with ``BF_Expand`` or
``BF_Polynomial2``, are non-linear in the descriptor. They are trained,
predicted, used by a nested fit and run in LAMMPS like the linear ones.

**Kernel parameters** (``MPARAMS``): ``Kern_RBF`` takes
:math:`\sigma`, :math:`K(\mathbf{b},\mathbf{x}) = \exp(-|\mathbf{x}-\mathbf{b}|^2/(2\sigma^2))`
(:math:`\gamma = 1/\sigma^2`); ``Kern_Polynomial`` takes ``d gamma c``,
:math:`(\gamma\,\mathbf{b}\cdot\mathbf{x} + c)^d`; ``Kern_Sigmoid`` takes
``gamma c``, :math:`\tanh(\gamma\,\mathbf{b}\cdot\mathbf{x} + c)`.
``Kern_Quadratic`` (:math:`(\mathbf{b}\cdot\mathbf{x})^2`) and ``Kern_LQ``
(:math:`(\mathbf{b}\cdot\mathbf{x})^2 + \mathbf{b}\cdot\mathbf{x}`) take
none, nor do ``Kern_Linear``, ``BF_Linear`` and ``BF_Polynomial2``.
``BF_Expand`` takes ``K``, the number of terms of each component, and
refuses a value other than 2. The degree ``d`` is an integer: ``2``,
``2.0`` or ``2e0`` is read as 2, and a value that is not an integer
(``2.7``) is refused naming ``MPARAMS (1)``.
``Kern_RBF`` refuses :math:`\sigma = 0`; a negative
:math:`\sigma` is the kernel of :math:`|\sigma|`.

**The basis of a kernel** (``SBASIS``, required). The atomic energy is
:math:`E_i = \sum_j w_j K(\mathbf{b}_j, \mathbf{x}_i)` over ``SBASIS``
basis vectors, one linear parameter each. The first :math:`n` are the intercept
("bias") vectors :math:`e_0, \dots, e_{n-1}` (:math:`e_k` is 1 in component
:math:`k`, 0 elsewhere): with ``BIAS true`` one per ``ATOM`` species, the
species' intercept columns of the descriptor; with ``BIAS false``
:math:`n = 1`, the bias vector :math:`e_0 = (1, 0, \dots, 0)`. The other
``SBASIS-n`` are atomic energy descriptors of the training set (with
``NORM true``, standardised), chosen by a fixed pseudo-random draw: the same
training set and ``SBASIS`` give the same basis on every run and platform.
``SBASIS`` must be at least :math:`n + 1` (2 with one species or
``BIAS false``) and at most the number of training atoms plus :math:`n`.
The potential records ``SBASIS`` and the basis vectors (``BASIS``) with the
linear parameters; ``tadah predict`` and ``pair_style tadah`` refuse,
naming the keys, a potential without them, with a number of linear
parameters other than ``SBASIS``, or with basis vectors of another length than the
descriptor's. Training draws the basis anew and reads neither ``WEIGHTS`` nor ``BASIS``, so a
potential retrains with any ``SBASIS`` (:ref:`retrain_from_potential`).

**Conditioning.** The fit is a least-squares problem in ``SBASIS`` (or
:math:`D(D+1)/2`) columns. Basis vectors close to each other, or a kernel
width far from the spread of the descriptors, make the columns nearly
collinear, and the default algorithm, :fit:algo:`TADAH:SVD`, then drops
the singular values below its :fit:key:`RANK_TOL <SOLVER.RANK_TOL>`. The recommended ``MPARAMS`` match the scale of the descriptors;
``NORM true`` standardises the descriptor components first.

**The scale of the descriptors.** Unless ``-v 0`` is given, a
:term:`plain fit` of ``Kern_RBF``, ``Kern_Polynomial`` or ``Kern_Sigmoid``
prints that scale before its design matrix: the median and the middle 90%
of the distances :math:`|\mathbf{x}-\mathbf{b}|` (``Kern_RBF``) or of the
products :math:`\mathbf{b}\cdot\mathbf{x}` of the training descriptors
:math:`\mathbf{x}`, standardised under ``NORM true``, and the basis vectors
:math:`\mathbf{b}` other than the intercept vectors. Of more than 100000
pairs it takes a fixed draw of 100000. Under
:fit:key:`FORM KERNEL <FORM.KERNEL>` the pairs are of two basis vectors.

**FIX lines** with a kernel hold linear parameters of the basis vectors
(1 to :math:`n` belong to the intercept vectors, the others to vectors
drawn from the training data, :ref:`fitmode_fit_fix`): the fit reads
training data, also when every linear parameter is held.

**Fitting MPARAMS.** A kernel reads ``MPARAMS`` when it is built, and a
nested fit builds the model of every evaluation from that evaluation's
candidate, so ``FIT MPARAMS`` fits the kernel's parameters. When it
starts, a nested fit refuses ``FIT MPARAMS (i)`` on a function that
reads fewer than *i* values (``Kern_Linear``, ``Kern_Quadratic``,
``Kern_LQ``, ``BF_Linear`` and ``BF_Polynomial2`` read none), on the
degree of ``Kern_Polynomial`` and the ``K`` of ``BF_Expand`` (integers)
and on the :math:`\sigma` of
``Kern_RBF`` with bounds that are not positive.

.. _bias_term:

The bias term
-------------

``BIAS true`` gives the model one constant energy per species: every atom's
descriptor starts with :math:`N` one-hot intercept columns, one per
``ATOM`` species in ``ATOM`` order (1 in the column of the atom's species,
0 in the others), followed by the two-body and the many-body descriptors.

.. code-block:: ini

   ATOM  Nb Ta
   BIAS  true      # descriptor: [Nb, Ta, two-body ..., many-body ...]

Only energies determine the constants, so the compositions of the training
structures whose energies the fit observes must determine them: a fixed
stoichiometry does not (:ref:`BIAS`). :ref:`LAMBDA` does not penalise the
intercept linear parameters; the entry of :ref:`FIXINDEX` gives their
numbers for each model, which ``FIX WEIGHTS`` lines use.

.. rubric:: Regressors

Each entry below gives a short description and the mathematical form, the
kernel or basis function it takes, and the keys it reads (a kernel's
``MPARAMS`` line, the bold key names of a regressor).

M_KRR
-----

.. doxygenclass:: tadah::mlip::M_KRR

Kernels
.......

Kern_Linear
~~~~~~~~~~~

.. doxygenclass:: tadah::models::Kern_Linear

Kern_LQ
~~~~~~~

.. doxygenclass:: tadah::models::Kern_LQ

Kern_Polynomial
~~~~~~~~~~~~~~~

.. doxygenclass:: tadah::models::Kern_Polynomial

Kern_Quadratic
~~~~~~~~~~~~~~

.. doxygenclass:: tadah::models::Kern_Quadratic

Kern_RBF
~~~~~~~~

.. doxygenclass:: tadah::models::Kern_RBF

Kern_Sigmoid
~~~~~~~~~~~~

.. doxygenclass:: tadah::models::Kern_Sigmoid

M_BLR
-----

.. doxygenclass:: tadah::mlip::M_BLR

Basis Functions
...............

BF_Linear
~~~~~~~~~

.. doxygenstruct:: tadah::models::BF_Linear

BF_Expand
~~~~~~~~~

.. doxygenstruct:: tadah::models::BF_Expand

BF_Polynomial2
~~~~~~~~~~~~~~

.. doxygenstruct:: tadah::models::BF_Polynomial2
