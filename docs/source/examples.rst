.. _cli_examples:

Examples
========

Each example trains a potential with ``tadah`` on a dataset of bcc Ta
cells of 54 atoms from LAMMPS molecular dynamics with the Ta1_Ravelo_2013
EAM potential, and explains the values it chooses. The datasets are
distributed under the licence of Tadah! (see :ref:`licence`). The examples
need a working installation (:ref:`installation`) and the format of the
training configuration (:ref:`config_file`). Nested fitting
(``STRATEGY NFP``) has a chapter of its own, from its :ref:`nfp_quickstart` to
its :ref:`nfp_examples`.

.. toctree::
   :maxdepth: 1

   examples/train_predict
   examples/blip_embedding
   examples/balance_table
