[![docs](https://readthedocs.org/projects/tadah/badge/?version=latest)](https://tadah.readthedocs.io/latest/)
[![license](https://img.shields.io/badge/license-LGPL--2.1--or--later-blue.svg)](LICENSE)
[![version](https://img.shields.io/badge/version-2.0.0--beta.1-blue.svg)](https://github.com/tadah-project/tadah.mlip/tags)

# Tadah!

Tadah! is a fast, modular C++ toolkit for **developing machine
learning interatomic potentials** (MLIPs). It provides the `tadah` CLI
for training, prediction, dataset wrangling, and nested fits that fold
physical-property targets (elastic constants, equation-of-state
points, surface energies, …) directly
into the loss. Trained potentials are deployable in LAMMPS through the
pair style `pair_style tadah`, which this repository holds in `lammps`.

It is built and maintained by [Prof. Ackland's group][group] at the
University of Edinburgh.

## Quick links

- [Documentation](https://tadah.readthedocs.io/latest/)
- [Changelog](CHANGELOG.md)
- [Contributing](CONTRIBUTING.md)

## Quickstart

The [installation guide](https://tadah.readthedocs.io/latest/installation.html) and the
[quick start](https://tadah.readthedocs.io/latest/quickstart.html) describe the build and a first run.

## Status

A pre-release of 2.0.0: commands, configuration keys and file formats may still change before 2.0.0.

The 1.x releases are in a separate repository: <https://git.ecdf.ed.ac.uk/tadah/legacy>

## Reporting issues & getting help

- File an issue: <https://github.com/tadah-project/tadah.mlip/issues>
- E-mail: marcin.kirsz@ed.ac.uk

A short reproducer (config files plus the failing command line) is
worth a thousand words.

## Contributing

Bug reports and feature requests are welcome.
[CONTRIBUTING.md](CONTRIBUTING.md) says how a change is proposed, built and
tested, and on which terms code is merged.

## Licence

Copyright (C) 2024–2026 Marcin Kirsz and Graeme J. Ackland

Tadah! is free software, distributed without any warranty under the GNU
Lesser General Public License, version 2.1 or any later version
(`LGPL-2.1-or-later`); its text is in [LICENSE](LICENSE).

The two files of the pair style, `lammps/ML-TADAH/pair_tadah.cpp` and
`lammps/ML-TADAH/pair_tadah.h`, and the patches of LAMMPS in
`lammps/integration/patches` hold LAMMPS code and are under the licence of
LAMMPS, the GNU General Public License, version 2 (`GPL-2.0-only`); its text
is in [LICENSE.GPL-2.0](LICENSE.GPL-2.0). The third-party sources in the
directories named `external` and the Catch2 files in `cmake/testing` keep
their own licences. Every source file of Tadah! names its licence in an
`SPDX-License-Identifier` line.

[group]:  https://www.ph.ed.ac.uk/people/graeme-ackland
