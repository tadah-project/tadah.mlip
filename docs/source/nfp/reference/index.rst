.. _nfp_reference:

Reference
=========

The pages below list every key and block of the ``FITMODE`` block that the
optional module of the iterative solvers reads, every algorithm of the
module and every :fit:key:`SOLVER.PARAM` key, as ``tadah train`` reads
them. The entry of a key gives its syntax and values and, where they apply,
its default, where it may appear, its repeat rule, its rules, the messages
of the checks made on it and examples.
The entry of an algorithm says what it is, what it reads and how it
proposes candidates. The keys that every build reads
are on :ref:`fitmode_keys`; the :ref:`nested_fitting` page introduces
nested fitting.

.. toctree::
   :maxdepth: 1

   target_keys
   optimizer_keys
   pc_options
   optimisers
   anneal_params
   asa_params
