# SPDX-License-Identifier: LGPL-2.1-or-later
"""The registry of the FITMODE block, as the reference pages read it.

The block has two registries:

  every build    MLIP's blueprint/fitmode.toml: the strategies, the blocks
                 FITMODE, DATA, STAGE, OBJECTIVE and SOLVER, the keys of
                 every build, the forms of an objective and the closed-form
                 algorithms; read by MLIP's own loader, gen_fitmode.load,
                 which refuses a registry the program could not be built
                 from.
  the module     HPO's blueprint/nfptarget.toml with its part files, read
                 by HPO's loader (config/read_solvers_registry.py): the keys and
                 blocks of the optional module of the iterative solvers.

FITMODE takes the entries of the module's registry as the program adds
them to its registry (solvers/src/fitmode_entries.cpp): a key stands in the
blocks SOLVER, OBJECTIVE, INIT, NOISE, EXPLORE, INNER and RESTART where
the module's registry places it (a key of a group in the blocks of its
group), but in a block that refuses it, but THREADS and GRAD_STRATEGY,
which no stage takes, and but in a block where fitmode.toml has a key of
the name; the blocks INIT, NOISE, EXPLORE, INNER and RESTART open in the
blocks SOLVER and EXPLORE where the module's registry opens them.
ModuleView holds that view: where each key stands, the id of each entry
on the pages, the entries that FITMODE does not take and why, and the
names that it retires.

The id of a key's entry is the block of FITMODE it stands in and its
name, BLOCK.KEY: the first block, and the others as further ids of the
entry. A block is BLOCK.<name>. The other entries of the module keep the
ids of its registry, but those that name a place FITMODE does not have:
the forms, options and targets of OPTIM are those of FIT, and the group
OPTIMIZER is GROUP.SOLVER.
"""
from __future__ import annotations

import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import source_locator  # noqa: E402

#: The file of MLIP's checkout that holds the registry, and its loader.
FITMODE_TOML = os.path.join('blueprint', 'fitmode.toml')
LOADER = os.path.join('blueprint', 'gen_fitmode.py')

#: The blocks of FITMODE in which the module's keys stand, in the order of
#: solvers/src/fitmode_entries.cpp (kPlaces).
MODULE_PLACES = ('SOLVER', 'OBJECTIVE', 'INIT', 'NOISE', 'EXPLORE', 'INNER',
                 'RESTART')
#: The blocks of the module, and the blocks of FITMODE they open in.
MODULE_BLOCKS = ('INIT', 'NOISE', 'EXPLORE', 'INNER', 'RESTART')
MODULE_PARENTS = ('SOLVER', 'EXPLORE')
#: Keys of the module's registry that no stage takes (not_of_a_stage):
#: the workers of a run are WORKERS, the gradient of a solver GRADIENT.
NOT_OF_A_STAGE = ('THREADS', 'GRAD_STRATEGY')
#: The entries of the module's registry that describe how its own files
#: are read, which a configuration does not follow: its lines and blocks
#: are those of a configuration (config/config_keys.rst).
FILE_TOPICS = ('LEXING', 'STRUCTURE')
#: The names of the module's registry that FITMODE retires, as the program
#: refuses them inside FITMODE with the lines that replace them
#: (solvers/src/fitmode_entries.cpp, retired_names()); the registry's removed
#: names (removed_names()) and the types of TYPE are retired with them. A
#: name that FITMODE takes elsewhere stays a name of FITMODE (MAXTIME, a
#: key of a solver; STRATEGY, a key directly in FITMODE).
RETIRED_NAMES = ('THREADS', 'MAXTIME', 'OPTIM', 'OPTIM_SCALE',
                 'GRAD_STRATEGY', 'LOG_HP', 'OPTIMIZER', 'STRATEGY', 'TYPE',
                 'REFINE')
#: Why FITMODE does not take an entry of the module's registry.
RETIRED = 'retired'
EVERY_BUILD = 'an entry of every build'
OTHER_PLACE = 'the entry of the name in its block of FITMODE'
FILE_TOPIC = 'how a file of the module is read'
FORMS_OF_FIT = 'the grammar of OPTIM, which the forms of FIT give'
#: The hint of a role that names a retired name.
RETIRED_HINT = ('FITMODE does not take it, and tadah train refuses a line '
                'or a block of it with the lines that replace it')


class RegistryError(Exception):
    """The registry of FITMODE cannot be read; says why."""


def locate_mlip():
    """The MLIP checkout, which must hold the registry and its loader."""
    path = source_locator.locate_file('MLIP', LOADER)
    return os.path.dirname(os.path.dirname(path))


def load_every_build(mlip_root):
    """fitmode.toml of the MLIP checkout at *mlip_root*, checked by its own
    loader (gen_fitmode.load), as a dict of its tables."""
    path = os.path.join(mlip_root, LOADER)
    spec = importlib.util.spec_from_file_location('gen_fitmode', path)
    module = importlib.util.module_from_spec(spec)
    dont_write = sys.dont_write_bytecode
    sys.dont_write_bytecode = True
    try:
        spec.loader.exec_module(module)
        return module.load(module.pathlib.Path(mlip_root) / FITMODE_TOML)
    except SystemExit as err:
        raise RegistryError(f'{os.path.join(mlip_root, FITMODE_TOML)}: '
                            f'{err}') from None
    finally:
        sys.dont_write_bytecode = dont_write


def key_id(block, name):
    """The id of the entry of the key *name* that stands in *block*."""
    return f'{block}.{name}'


def every_build_places(data):
    """{(name, block)} of the keys of fitmode.toml."""
    return {(k['name'], b) for k in data.get('key', []) for b in k['blocks']}


def every_build_ids(data):
    """{id: (name, block)} of every BLOCK.KEY that a key of fitmode.toml
    stands in."""
    return {key_id(b, k['name']): (k['name'], b)
            for k in data.get('key', []) for b in k['blocks']}


class ModuleView:
    """The entries of the module's registry *reg* as FITMODE takes them,
    beside the keys of every build *data* (fitmode.toml)."""

    def __init__(self, reg, data):
        self.reg = reg
        by_id = reg.by_id()
        every_build = every_build_places(data)
        every_build_names = {k['name'] for k in data.get('key', [])}
        every_build_blocks = {b['name'] for b in data.get('block', [])}
        #: {key id of the registry: [blocks of FITMODE it stands in]}
        self.places = {}
        for k in reg.keys:
            where = (reg.groups[k.group].blocks if k.group in reg.groups
                     else k.blocks)
            places = []
            for p in MODULE_PLACES:
                if p not in where or k.name in NOT_OF_A_STAGE:
                    continue
                if (k.name, p) in every_build:
                    continue
                block = reg.block(p)
                if block is not None and k.name in {r.key for r in
                                                    block.refuse}:
                    continue
                places.append(p)
            if places:
                self.places[k.id] = places
        #: {block id of the registry: [blocks of FITMODE it opens in]}
        self.parents = {b.id: [p for p in MODULE_PARENTS if p in b.parents]
                        for b in reg.blocks if b.name in MODULE_BLOCKS}
        #: The names of the keys and blocks that FITMODE takes.
        taken = every_build_names | every_build_blocks
        taken |= {by_id[i].name for i in self.places}
        taken |= {by_id[i].name for i in self.parents}
        #: {registry id: why FITMODE does not take the entry}. An entry
        #: that FITMODE neither takes nor retires stops the reader: FITMODE
        #: refuses it as an unknown name, which no page can say.
        self.left_out = {}
        neither = []
        for b in reg.blocks:
            if b.id in self.parents:
                continue
            if b.name in every_build_blocks:
                self.left_out[b.id] = EVERY_BUILD
            elif b.name in RETIRED_NAMES:
                self.left_out[b.id] = RETIRED
            else:
                neither.append(b.id)
        for k in reg.keys:
            if k.id in self.places:
                continue
            if k.name in every_build_names:
                self.left_out[k.id] = EVERY_BUILD
            elif k.name in RETIRED_NAMES:
                self.left_out[k.id] = RETIRED
            elif k.name in taken:
                self.left_out[k.id] = OTHER_PLACE
            else:
                neither.append(k.id)
        if neither:
            raise RegistryError('entries of the registry of the module that '
                                'FITMODE neither takes nor retires '
                                '(fitmode_registry.py, '
                                'solvers/src/fitmode_entries.cpp): '
                                + ', '.join(neither))
        for t in reg.strategy_types:
            self.left_out[t.id] = RETIRED
        for r in reg.removed:
            self.left_out[r.id] = RETIRED
        for ident in FILE_TOPICS:
            self.left_out[ident] = FILE_TOPIC
        if reg.optim is not None:
            self.left_out[reg.optim.id] = FORMS_OF_FIT
        #: The names that FITMODE retires, in the order of the registry: a
        #: block's name, but that of a block FITMODE takes, and another
        #: name, but that of a key FITMODE takes (STRATEGY names a key of
        #: FITMODE and a retired block).
        taken_blocks = every_build_blocks | {by_id[i].name
                                             for i in self.parents}
        taken_keys = taken - every_build_blocks
        self.retired = []
        for ident, why in self.left_out.items():
            e = by_id[ident]
            block = type(e).__name__ == 'Block'
            if why != RETIRED or e.name in (taken_blocks if block
                                            else taken_keys):
                continue
            if e.name not in self.retired:
                self.retired.append(e.name)
        #: {registry id of a key FITMODE does not take: the page id of the
        #: entry that holds its name}: a key of every build by the block it
        #: stands in first, a block of every build, and a top-level key of
        #: the module by its key in OBJECTIVE, a key of its STRATEGY block
        #: by its key in SOLVER.
        first_block = {k['name']: k['blocks'][0] for k in data.get('key', [])}
        self.successors = {}
        for ident, why in self.left_out.items():
            e = by_id[ident]
            if why == EVERY_BUILD:
                self.successors[ident] = (
                    ident if type(e).__name__ == 'Block'
                    else key_id(first_block[e.name], e.name))
            elif why == OTHER_PLACE:
                scope = ident.split('.', 1)[0]
                home = {'ROOT': 'OBJECTIVE', 'STRATEGY': 'SOLVER'}.get(scope)
                if home and key_id(home, e.name) in self.places:
                    self.successors[ident] = key_id(home, e.name)

    def takes(self, ident):
        """Whether FITMODE takes the registry entry *ident*."""
        return ident not in self.left_out

    def entry_ids(self, ident):
        """(id, also) of the registry entry *ident* on the pages."""
        if ident in self.places:
            name = ident.rsplit('.', 1)[1]
            places = self.places[ident]
            return (key_id(places[0], name),
                    tuple(key_id(p, name) for p in places[1:]))
        return self.page_id(ident), ()

    def page_id(self, ident):
        """The id on the pages of a registry entry: that of a key the block
        it stands in first; the forms, options and targets of OPTIM those
        of FIT; the group OPTIMIZER GROUP.SOLVER; the others their id."""
        if ident in self.places:
            return key_id(self.places[ident][0], ident.rsplit('.', 1)[1])
        if ident.startswith('OPTIM.'):
            return 'FIT.' + ident[len('OPTIM.'):]
        if ident == 'GROUP.OPTIMIZER':
            return 'GROUP.SOLVER'
        return ident

    def key_ids(self):
        """{BLOCK.KEY: registry id} of every block of FITMODE that a key of
        the module stands in."""
        out = {}
        for ident, places in self.places.items():
            name = ident.rsplit('.', 1)[1]
            for p in places:
                out[key_id(p, name)] = ident
        return out
