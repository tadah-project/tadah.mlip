Training and Prediction
=======================

A two-body potential fitted to the energies of 1,000 Ta structures and
checked with ``tadah predict``. The commands run in this directory:

.. code-block:: bash

   tadah train -c config.train
   tadah predict -p pot_single.tadah -d tdata.db -A

The page of the example gives the expected result and how the values were
chosen: https://tadah.readthedocs.io/latest/examples/train_predict.html
