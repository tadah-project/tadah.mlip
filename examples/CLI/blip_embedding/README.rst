A Many-Body Term with a Blip Embedding
======================================

The many-body descriptor ``DM_Embed`` fitted to the energies of 50 Ta
structures. The commands run in this directory:

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_single.tadah -d tdata.db -A

The page of the example gives the expected result and how the values were
chosen: https://tadah.readthedocs.io/latest/examples/blip_embedding.html
