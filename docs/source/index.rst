Welcome to the Tadah! Website
=============================

.. image:: images/tadah_cli.png
   :align: center

.. admonition:: Tadah! |release|
   :class: note

   A pre-release: commands, configuration keys and file formats may still
   change before the final release.
   `Issue reports <report any issues_>`_ are welcome.

   .. _report any issues: https://github.com/tadah-project/tadah.mlip/issues


This is the home of Tadah!, software for developing and deploying machine learning interatomic potentials. This website provides documentation with examples to help users quickly get up to speed.

This site also publishes selected interatomic potentials developed by |gja_link| with Tadah!, listed in :ref:`mlips`.

.. |gja_link| raw:: html

   <a href="https://www.ph.ed.ac.uk/people/graeme-ackland" target="_blank" style="text-decoration:none;">
       <span style="vertical-align:middle;">Prof. Ackland's group</span>
   </a>


.. toctree::
   :maxdepth: 2
   :caption: General Information
   :hidden:

   intro.rst
   installation.rst
   mlips.rst
   contribute.md
   glossary.rst
   changelog.md
   LICENSE.rst

.. toctree::
   :maxdepth: 2
   :caption: How to Use Tadah!
   :hidden:

   quickstart.rst
   cli/cli.rst
   tutorials.rst
   examples.rst
   datasets.rst
   config/config_keys.rst
   config/fitmode_keys.rst
   training.rst
   fitmode.rst
   fit_data.rst
   potential_file.rst
   fit_objective.rst
   fit_balance.rst
   regressors.rst
   descriptors.rst
   dm_embed.rst
   dm_ream.rst
   cutoffs.rst
   expand.rst
   export.rst
   lammps.rst

.. toctree::
   :maxdepth: 2
   :caption: Nested Fitting
   :titlesonly:
   :hidden:

   nfp/overview.rst
   nfp/quickstart.rst
   nfp/tutorial/index.rst
   nfp/search_space.rst
   nfp/targets_losses.rst
   nfp/choosing/index.rst
   nfp/optimizer_block.rst
   nfp/output_files.rst
   nfp/examples/index.rst
   nfp/reference/index.rst

.. toctree::
   :maxdepth: 2
   :caption: API
   :hidden:

   API_quickstart.rst
   API_examples.rst

.. toctree::
   :maxdepth: 2
   :caption: API Reference
   :hidden:

   API/atom.rst
   API/basisfunctions.rst
   API/config.rst
   API/cutoffs.rst
   API/descriptors.rst
   API/descriptors_calc.rst
   API/design_matrix.rst
   API/func_base.rst
   API/kernels.rst
   API/models.rst
   API/nn_finder.rst
   API/structure.rst
   API/structure_db.rst
   API/st_descriptors.rst
   API/st_descriptors_db.rst
