.. _cli_example_3:

A Many-Body Term with a Blip Embedding
======================================

This example fits the energies of 50 Ta structures with the many-body
descriptor ``DM_Embed`` alone and explains how its density and its
embedding were chosen. It needs the format of the training configuration
(:ref:`config_file`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

When it applies
---------------

The example applies when a fit needs a many-body term of the form of the
Embedded Atom Method, an energy :math:`F(\rho)` of each atom's density
:math:`\rho`, with the shape of :math:`F` fitted rather than fixed: the
embedding of ``DM_Embed`` builds :math:`F` from blips in :math:`\rho`
(:ref:`dm_embed`).

Files
-----

The files are in the example's directory, ``examples/CLI/blip_embedding``
of the repository. The dataset, :download:`tdata.db
<../../../examples/CLI/blip_embedding/tdata.db>`, holds 50 cells of the Ta
data of the examples (:ref:`cli_examples`). The training configuration,
:download:`config.train
<../../../examples/CLI/blip_embedding/config.train>`, fits their energies:

.. literalinclude:: ../../../examples/CLI/blip_embedding/config.train
   :language: ini

Its ``DESCRIPTOR`` block (:ref:`dm_embed`) declares a density of one
Gaussian and an embedding of five quintic blips, so the fit has five
:term:`linear parameters <linear parameter>`.

Running the example
-------------------

The fit and the prediction run in the example's directory, each in under a
second:

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_single.tadah -d tdata.db -A

Expected result
---------------

The balance table of the fit is that of :download:`pot_single.balance.txt
<../../../examples/CLI/blip_embedding/pot_single.balance.txt>`, within two units
of the last digit printed:

.. literalinclude:: ../../../examples/CLI/blip_embedding/pot_single.balance.txt
   :language: text

The RMSE of the energies is 4.0 meV/atom, and ``tadah predict -A`` prints
the same on the dataset. The cells are thermal snapshots of one crystal,
so the dataset samples densities near 1 alone: the shape of :math:`F` far
from 1 follows from the wide blips and the prior, not from data.
Structures of other densities (surfaces, vacancies, compressed cells) are
needed to fit it there. The columns of the table are explained
in :ref:`fit_balance`.

How the values were chosen
--------------------------

The Gaussian is centred at 2.88 Å, the first neighbour shell of bcc Ta.
``Cut_Poly7`` takes the density of a pair to zero at 5.0 Å with
continuous first, second and third derivatives (:ref:`cutoffs`), as a
Gaussian density needs a smooth cutoff function (:ref:`dm_embed`).
:ref:`WATOM` ``0.341`` scales the density of the crystal of this dataset
to 1, so that the blips can be placed without knowing the absolute
density.

``ETA 3.0`` gives each blip a support of width 2 in :math:`\rho` (6/η), so
every blip centred between 0.5 and 1.5 overlaps the densities of the data,
and its linear parameter is fitted. The lower blips reach :math:`\rho = 0`,
so :math:`F` has no range below the data where it is zero. Narrow blips at
low density would overlap no data, and the prior would set their linear
parameters to zero.

The wide blips are not zero at :math:`\rho = 0`. ``REFERENCE ZERO``
subtracts their values there, so :math:`F(0) = 0` whatever the fit, and
the fit where the data lie is that of the blips themselves.

Variations
----------

More blips (more values of ``CENTRES`` and ``ETA`` in the ``EMBEDDING``
block) give :math:`F` more freedom, at the risk of fitting the noise of 50
energies. A two-body term beside this one, as in the Quick
Start potential, completes the form of the Embedded Atom Method: a pair
energy and an embedding energy. A :ref:`FORCE <FORCE>` ``true`` line in
the ``OBJECTIVE`` block fits the forces too.
