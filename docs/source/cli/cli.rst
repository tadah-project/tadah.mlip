.. _cli:

Command Line Interface
======================

This page gives the conventions of the ``tadah`` command line, its help,
and the help of every command with its options. It needs an installed
``tadah`` (:ref:`installation`).

.. contents::
   :local:
   :depth: 1
   :backlinks: none

Basic invocation
----------------

.. code-block:: console

   tadah <command> [<subcommand>] [OPTIONS]

* *command* – one of the top-level verbs listed in the map below
  (``analysis``, ``data`` …).
* *subcommand* – some commands are families that expose specialist
  sub-tools, e.g. ``analysis bfunc`` or ``data dedup``.  Commands
  without children omit this level.
* *OPTIONS* – long keys start with ``--``; single-letter aliases start
  with ``-``.  Boolean switches are always written in **CAPS** for
  their short form (``-F``, ``-S``, ``-A`` …).

One command per invocation
--------------------------

Each ``tadah`` invocation runs one command; a series of commands runs as a
shell script of ``tadah`` invocations.

.. _cli_help:

Help
----

The first line below lists the commands of ``tadah``, and the second
prints the help of one command, ``train``, which is also its section in
:ref:`cli_commands`:

.. code-block:: bash

   tadah --help
   tadah train --help

``tadah explain`` prints the help of an option or a key as well
(:ref:`cli_explain`).

Short-hand rules
----------------

* Boolean flags never take a value on the CLI: the flag is ``--force``,
  not ``--force true``.
* Lists accept space-separated tokens **or**
  comma/range syntax (``1,3-5,10-20:2``).
* Mutually exclusive options are flagged in the help (``Excludes``);
  ``tadah`` aborts if they are combined.
* Any multi-value option can be repeated:
  ``--dbfile file1 file2`` or ``--dbfile file1 --dbfile file2``.

Top-level command map
---------------------

.. include:: cli_map_auto_gen.rst

.. _cli_commands:

Commands reference
------------------

.. include:: cli_auto_gen.rst
