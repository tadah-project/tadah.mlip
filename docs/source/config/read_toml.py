# SPDX-License-Identifier: LGPL-2.1-or-later
'''
This script generates documentation in rst format from
the TOML dictionary.

It will generate complete config/config_keys.rst file.
Run it from docs/source (conf.py does); importing it has no side effects.

'''
import os
import shutil
import sys

import pytomlpp as p

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blueprint_source import locate_blueprint
from source_locator import SourceNotFound

header = '''
.. This file, including introduction, is auto-generated from the TOML blueprint file. Do not edit it directly.

.. _ConfigSection:

Configuration File
==================

.. note:: This page is auto-generated from the blueprint TOML on every docs build. Reports of any mismatch between this reference and runtime behaviour are welcome on the `Tadah! issue tracker <https://github.com/tadah-project/tadah.mlip/issues>`_.

This section describes the format of the configuration file used by ``tadah``.

A training configuration of ``tadah train`` holds a ``FITMODE`` block, which says how the potential is fitted (:ref:`training_configuration`); its keys are on :ref:`fitmode_keys`.

For example, the configuration file can control the training process, specifying one or more datasets for use during the training stage. It defines cutoff functions and corresponding radii along with the regression model and descriptor choices.

.. important::

   Indexing of items that take *positional indices* (e.g., ``INDEX 1``, CLI flag
   ``--index 1``) starts from **1**, not 0.

.. contents::
   :local:
   :depth: 1
   :backlinks: none

.. _config_file:

Format of a configuration file
------------------------------

A configuration file is read by the commands that take it with ``-c``
(``--config``; :ref:`cli_commands`). Outside a block, each line holds one
key and its values, the key first. The format of the values depends on
the key (:ref:`SupportedKEYS`).

- A key is read in any letter case. Indentation has no meaning, but at the
  start of a continued line.
- Comments start with ``#`` and run to the end of the line, on a line of
  their own or after the values.
- A line that ends with ``\\`` continues on the next line. The two are
  joined without a separator: a blank before the ``\\`` or at the start
  of the next line keeps two values apart. A comment may follow the
  ``\\``, and a blank line or a comment line after it ends the line.
- Boolean values are written in lowercase: ``true``, ``false``.
- ``DESCRIPTOR`` opens a block of lines, closed by a line of
  ``ENDDESCRIPTOR`` (:ref:`dm_embed`).
- ``FITMODE`` opens the block of the fit, closed by ``ENDFITMODE``
  (:ref:`fitmode`). Each block inside it opens on a line of its name
  alone and closes on ``END`` and that name, such as ``DATA`` and
  ``ENDDATA``.
- A relative path, in the file or in a file that it includes, is read
  from the working directory of the run, not from the directory of the
  file.
- ``CONFIG other.cfg`` reads the lines of ``other.cfg`` in place of its
  line, so several configuration files can share settings
  (:ref:`CONFIG <CONFIG>`).
- A key that has an option of the command line, such as ``VERBOSE``
  (``-v``), is set by either, and the option overrides the line of the
  file.
- An error of a line names the line and the file, for example:

  .. code-block:: text

     Invalid key FOOBAR on line 3 of config.train (closest key: FORMAT)

Common Usage
------------

A model needs only some of the keys: many keys have a default value. A key that a command needs and that has no default must be set. The datasets of a fit are such a case: a :ref:`DBFILE` line in a ``DATA`` block of the ``FITMODE`` block names them. A :file:`config.train` without the block describes no fit, and the command below stops with exit status 1:

.. code-block:: bash

   tadah train -c config.train

Its error begins:

.. code-block:: text

   ERROR: tadah train: config.train has no FITMODE block: ...

A ``FITMODE`` block whose ``DATA`` block names the datasets to fit, added to :file:`config.train`, resolves it (:ref:`training_page`).

Key Specifics
-------------

The meaning of some keys can vary with the chosen command. The documentation of that command, model or descriptor states which keys are required and how they are interpreted. Key meanings are kept consistent across Tadah! where possible, but occasional differences may still occur.

Key Values and Formats
----------------------

Some KEYS can have multiple values, specified in one of two ways:

- Single line:

  .. code-block:: bash

     KEY VALUE1 VALUE2 VALUE3

- Multiple lines:

  .. code-block:: bash

     KEY VALUE1
     KEY VALUE2
     KEY VALUE3

Values are separated by blanks (spaces or tabs). A comma or a ``+`` does not
separate them: ``SGRID2B 0.1,0.2`` and ``MPARAMS 1.0+2.0`` are refused,
naming the line, the key and the separator, and the line to write
(``SGRID2B 0.1 0.2``). A word that holds a comma or a ``+`` stays one value
where the key takes a path or an option string (``DBFILE a,b.tadah``). A name
holds neither: in the keys whose values are names (:ref:`ATOM`, :ref:`TYPE2B`,
:ref:`TYPEMB`, :ref:`RCTYPE2B`, :ref:`RCTYPEMB`, :ref:`MODEL`, :ref:`WATOM`,
:ref:`WNOISE`) ``ATOM Ta,Nb`` and ``TYPE2B D2_Blip 4 4 Fe+Fe`` are refused
the same way. A ``+`` is a sign in a number (``+2``, ``1e+5``).

Value Limits
------------

The number of values a key takes is checked as the file is read, and the error names the key and the line:

* **Too many values**: more values than the key takes are refused at the line that exceeds the number, whether they are on one line or on several lines of the key.
* **Too few values**: a line that gives fewer values than a format of the key takes, or none, is refused.

For a key that takes a list of any length, such as a grid, that number is 2147483647, so this check does not limit the list. Where the length of such a list depends on other keys, the model or the fit checks it: a configuration with values that nothing reads is refused, naming the key and its values. This holds for the lists of the descriptors (the cutoffs, the grids and the other values of a :ref:`TYPE2B` or :ref:`TYPEMB` line), for :ref:`MPARAMS` (the parameters of the kernel) and for :ref:`WDBFILE` (one priority per dataset).

.. _SupportedKEYS:

Supported KEYS
--------------

This section contains the keys that Tadah! reads outside the ``FITMODE``
block; :ref:`fitmode_keys` holds those of the block. The entry here of a key
of the block links to its entry there.

A key or a value marked **Deprecated** is accepted, as is a deprecated name
of a descriptor, cutoff function, model, basis function or kernel. A read
of a configuration or a potential that uses deprecated items gives one
warning on standard error after the read, whatever VERBOSE is; that of a
configuration given with ``-c`` also lists the deprecated options of the
command line. The warning gives the number of items (``WARNING: 2
deprecated items:``), then one line per item: the item, its first line and
file, what replaces it and, when its entry sets it, the release that drops
it. Each item is listed once per run.
``tadah info deprecated`` lists every deprecated and retired item, and
``tadah explain`` gives the reason of one. A deprecated key whose entry says
that its value is ignored has no effect: a potential holds no line of it
(:ref:`POTENTIAL_FORMAT`).

A key without effect, :ref:`EMBF0 and RHOFORM without a DM_REAM block
<dm_ream_only_keys>` and a :ref:`WATOM` that no descriptor reads, gets one
warning per key and process on standard error (``WARNING: Key EMBF0 is
ignored: ...``), whatever VERBOSE is and however many lines, files included
with CONFIG or reads of the file contain it.

``pair_style tadah`` writes these warnings of a potential as LAMMPS warnings
on rank 0 instead, in ``log.lammps`` and on the screen, each time
``pair_coeff`` loads the potential (``WARNING: pair tadah: potential
'pot.tadah': ...``).

Every fit (``tadah train``, the fits of nested fitting, a program's own
training) refuses a configuration that has a line of a key without effect,
deprecated or not, naming the
key, its line and its file (``tadah train: the configuration has a line
that changes nothing a fit gives, and a fit refuses it: MBLOCK 64 (line 18
of config.train): ...``). With retired keys as well, one refusal names
every line.

A key marked **Retired** has no effect: its entry gives the reason, what
replaces it and its conversion (:ref:`fit_objective_conversion` lists those
of ``EWEIGHT``, ``FWEIGHT``, ``SWEIGHT``, ``WDBFILE_AUTO`` and
``EWEIGHT_TEMP``).
A command that fits nothing reads a configuration that has it: Tadah!
checks its value, ignores it and writes one notice per read that lists the
retired keys of the file (``WARNING: Retired keys EWEIGHT (line 8 of
config.train) and ... are ignored ...``). Every fit (``tadah train``, the
fits of nested fitting, a program's own training) refuses a configuration
that has one, with its conversion; ``tadah explain <KEY>`` gives the
conversion too. A potential holds no line of a retired key
(:ref:`POTENTIAL_FORMAT`).

A key marked **Command key** is one that only some commands read: an option
of their command line, such as ``ANALYTICS`` (``-A`` of ``tadah predict``),
or a key of their configuration file, such as ``SCAN`` (``tadah
expand``). Its entry names the commands, and shows an example line only when
one of them reads a configuration file. A configuration file of another
command, or of a command whose ``-c`` needs the key's option, refuses its
line. A potential holds no such line (:ref:`POTENTIAL_FORMAT`).

'''

def _deepcopy(obj):
    """Tiny helper because we cannot import copy in the RTD sandbox."""
    if isinstance(obj, dict):
        return {k: _deepcopy(v) for k, v in obj.items()}
    elif isinstance(obj, list):
        return [_deepcopy(v) for v in obj]
    return obj


def _merge_missing(base: dict, parent: dict) -> dict:
    """
    Return *base* with all keys that are missing in *base* but exist in *parent*.
    base takes precedence.
    """
    merged = _deepcopy(parent)
    merged.update(base)          # base wins
    return merged


def _resolve_inheritance(entry: dict, types_tbl: dict) -> dict:
    """
    If the entry contains
        INHERIT = ["TYPES.SOMETHING", "TYPES.OTHER"]
    merge those TYPE-blocks into *entry*, giving precedence to the fields
    that *entry* already defines.
    """
    if not entry or 'INHERIT' not in entry:
        return entry

    merged = _deepcopy(entry)
    for target in entry.get('INHERIT', []):
        try:
            scope, name = target.split('.', 1)
        except ValueError:
            # malformed entry – ignore
            continue

        if scope != 'TYPES':
            continue
        parent = types_tbl.get(name, {})
        merged = _merge_missing(merged, parent)
    return merged


def commands_reading(blueprint: dict) -> dict:
    """Map each key (upper case) to the commands, as typed ("tadah data
    print"), whose [TASKS.*] table lists it: among its options (an INHERIT
    of ALLOWED_KEYS.<key>, or a key written out) or the keys of its option
    groups, sorted. A command whose table writes the key out as retired
    (an option it refuses with the reason) does not read it, as CORE's
    commands_reading_key has it."""
    readers = {}

    def note(command, keys_table):
        if not isinstance(keys_table, dict):
            return
        names = [ref.split('.', 1)[1] for ref in keys_table.get('INHERIT', [])
                 if ref.startswith('ALLOWED_KEYS.')]
        names += [k for k, v in keys_table.items() if isinstance(v, dict)]
        retired = {k.upper() for k, v in keys_table.items()
                   if isinstance(v, dict) and v.get('retired')}
        for name in names:
            if name.upper() not in retired:
                readers.setdefault(name.upper(), set()).add(command)

    def walk(prefix, table):
        for name, sub in table.items():
            if not isinstance(sub, dict) or name in ('keys', 'groups'):
                continue
            command = prefix + ' ' + name.lower()
            note(command, sub.get('keys'))
            for group in (sub.get('groups') or {}).values():
                if isinstance(group, dict):
                    note(command, group.get('keys'))
            walk(command, sub)

    walk('tadah', blueprint.get('TASKS', {}))
    return {k: sorted(v) for k, v in readers.items()}


def _listed(items):
    """"a", "a and b", "a, b and c"."""
    if len(items) < 2:
        return ''.join(items)
    return ', '.join(items[:-1]) + ' and ' + items[-1]


def render_key(key_name: str, entry: dict, readers=None,
               config_commands=()) -> str:
    """Return the rst section of one ALLOWED_KEYS entry (inheritance resolved).
    @p readers: the commands that read the key (commands_reading()), for a
    key that only commands read (blueprint field `command_only`);
    @p config_commands: the commands that read a configuration file (those
    that read CONFIG, the key of -c)."""
    out = []
    # A key is read whatever its letter case; the page shows its name in
    # upper case, as a file writes it, also where its blueprint table has a
    # lower-case name (bias). The label keeps the table's name.
    name = key_name.upper()

    # ---------------------------------------------------------------------
    # Start a new labelled section
    # ---------------------------------------------------------------------
    out.append(f".. _{key_name}:\n\n")
    out.append(f"{name}\n")
    out.append(f"{'^' * len(name)}\n")

    # ---------------------------------------------------------------------
    # Deprecated key (blueprint table `deprecated`: reason, replacement,
    # removed_in, ignored) and deprecated values (`deprecated_values`): a
    # read that uses one lists it in its warning. The release that drops an
    # item is the warning's and tadah info deprecated's alone: the page
    # names no version.
    # ---------------------------------------------------------------------
    def status(head, record):
        reason = str(record.get('reason', '')).strip().replace('\n', '\n   ')
        text = f"\n.. warning::\n\n   {head} {reason}\n\n"
        replacement = ' '.join(str(record.get('replacement', '')).split())
        if replacement:
            text += f"   Replaced by: {replacement}\n\n"
        return text

    deprecated = entry.get('deprecated') or {}
    if deprecated:
        out.append(status('**Deprecated.**', deprecated))
    # A deprecated value: a paragraph of the entry (one admonition per
    # section, the key's own).
    for value, record in sorted((entry.get('deprecated_values') or {}).items()):
        reason = ' '.join(str(record.get('reason', '')).split())
        replacement = ' '.join(str(record.get('replacement', '')).split())
        out.append(f"\n*Deprecated value* ``{value}``: {reason}" +
                   (f" Replaced by: {replacement}." if replacement else "") +
                   "\n\n")

    # ---------------------------------------------------------------------
    # Retired key (blueprint field `retired`: reason, replacement and
    # conversion): a configuration that has it is read with a notice, a fit
    # refuses it with the conversion, and a reader of a potential refuses
    # it. Its section and label stay, for the pages that cite it.
    # ---------------------------------------------------------------------
    retired = entry.get('retired') or {}
    if retired:
        def one(field):
            return ' '.join(str(retired.get(field, '')).split())
        out.append("\n.. warning::\n\n"
                   f"   **Retired.** {one('reason')}\n\n"
                   f"   Replaced by: {one('replacement')}\n\n"
                   f"   Conversion: {one('conversion')}\n\n")

    # ---------------------------------------------------------------------
    # VALUE TYPE + FORMAT
    # ---------------------------------------------------------------------
    value_types   = entry.get('value_type',   [])
    value_formats = entry.get('value_format', [])

    if value_types and value_formats:
        joined = []
        # zip-longest so that differing lengths are still handled
        for idx in range(max(len(value_types), len(value_formats))):
            vtype = value_types[idx]   if idx < len(value_types)   else ""
            vfmt  = value_formats[idx] if idx < len(value_formats) else ""
            joined.append(f"[*{vtype}*] {vfmt}".strip())
        out.append(", ".join(joined) + "\n")

    # ---------------------------------------------------------------------
    # Maximum number of values
    # ---------------------------------------------------------------------
    if 'value_N' in entry and entry['value_N']:
        vals = " / ".join(str(abs(v)) for v in entry['value_N'])
        out.append(f"   *Max number of values*: {vals}\n")

    # ---------------------------------------------------------------------
    # Written exactly into a potential (blueprint field `exact_in_potential`):
    # a load checks the key's numbers exactly, so CORE writes them exactly
    # whatever NUMERIC is.
    # ---------------------------------------------------------------------
    if entry.get('exact_in_potential'):
        out.append("   *In a potential file*: written exactly, whatever "
                   "NUMERIC is (a load checks it exactly)\n")

    # ---------------------------------------------------------------------
    # A key that only commands read (blueprint field `command_only`, CORE):
    # an option of their command line, their positional argument (a
    # cli_long_flag that does not start with "-") or a key of their
    # configuration file, named as CORE's messages name it
    # (command_key_role). The rule of such a key is on the page the note
    # links to; the note is a paragraph of its own.
    # ---------------------------------------------------------------------
    if entry.get('command_only'):
        commands = _listed(['``%s``' % c for c in (readers or [])])
        flag = entry.get('cli_long_flag', '')
        if not commands:
            role = ('read by no command; every configuration file refuses '
                    'its line')
        elif flag.startswith('-'):
            short = entry.get('cli_short_flag', '')
            role = 'the option ``%s``%s of %s' % (
                flag, ' (``%s``)' % short if short else '', commands)
        elif flag:
            role = 'the argument of %s' % commands
        else:
            role = 'a key of %s' % commands
        out.append("\n   *Command key* (:ref:`SupportedKEYS`): %s.\n\n" % role)

    # ---------------------------------------------------------------------
    # Allowed values (blueprint field `allowed_values`): the only values of
    # a string key, matched without regard to case; CORE rejects any other
    # at its line.
    # ---------------------------------------------------------------------
    if entry.get('allowed_values'):
        allowed = " / ".join(str(v) for v in entry['allowed_values'])
        out.append(f"   *Allowed values*: {allowed} (any case; any other "
                   "value is an error)\n")

    # ---------------------------------------------------------------------
    # Default value(s)
    # ---------------------------------------------------------------------
    if 'default_value' in entry and entry['default_value']:
        defaults = []
        for v in entry['default_value']:
            if isinstance(v, bool):
                defaults.append(str(v).lower())
            else:
                defaults.append(str(v))
        out.append(f"   *Default*: {' / '.join(defaults)}\n")

    # ---------------------------------------------------------------------
    # Short description
    # ---------------------------------------------------------------------
    if entry.get('description', ""):
        out.append("\n   *Description*:\n\n")
        # Re-indent every line of the description so wrapped sentences
        # don't break out of the literal block / definition body.
        desc = entry['description'].replace('\n', '\n   ')
        out.append(f"   {desc}\n")

    # ---------------------------------------------------------------------
    # Long description (optional)
    # ---------------------------------------------------------------------
    if entry.get('long_description', ""):
        # A paragraph of its own after the description, which says what
        # the key does: without the blank line RST joins the two.
        if entry.get('description', ""):
            out.append("\n")
        # Preserve original indentation (strip first newline if present)
        long_desc = entry['long_description'].lstrip("\n")
        in_top_level_list = False
        previous_blank = True
        for line in long_desc.splitlines():
            # A blueprint description is plain text shared with CLI help, so
            # authors reasonably write ``Heading:\n- item``.  RST requires a
            # blank line before that top-level list (and after it if the source
            # omitted one); add only those structural blanks while preserving
            # all author-supplied wrapping and nested indentation.
            if line.startswith(("- ", "* ", "+ ")):
                if not in_top_level_list and not previous_blank:
                    out.append("   \n")
                in_top_level_list = True
            elif not line.strip():
                in_top_level_list = False
            elif in_top_level_list and not line[0].isspace():
                out.append("   \n")
                in_top_level_list = False
            out.append(f"   {line}\n")
            previous_blank = not line.strip()
        out.append("\n")

    # ---------------------------------------------------------------------
    # Examples: each is a value of the key (CORE's rule for the blueprint),
    # one of several lines one value per line; each line is shown as a line
    # of the key, as CoreUserConfigParser lists the examples of a refused
    # value. A command key that no command reading a configuration file
    # reads has no such line (every configuration file refuses it): its
    # entry shows no example, and the reference of the command-line options
    # gives its examples.
    # ---------------------------------------------------------------------
    examples = entry.get('examples', [])
    if entry.get('command_only') and not any(
            c in config_commands for c in (readers or [])):
        examples = []
    for idx, example in enumerate(examples, start=1):
        out.append(f"   *Example* {idx}::\n\n")
        for line in example.splitlines():
            if line.strip():
                out.append(f"       {name}   {line.strip()}\n")
        out.append("\n")

    # Blank line between keys
    out.append("\n")
    return "".join(out)


def fitmode_homes(fitmode: dict) -> dict:
    """{key name: id of its entry on fitmode_keys.rst} of the keys of the
    FITMODE block whose text is that of the blueprint's key of the name
    (text = "blueprint" in MLIP's fitmode.toml): the blueprint's key and
    the key of the block are one key."""
    return {k['name']: f"{k['blocks'][0]}.{k['name']}"
            for k in fitmode.get('key', []) if k.get('text') == 'blueprint'}


def render_fitmode_key(key_name: str, ident: str) -> str:
    """The entry of a key of the FITMODE block: its label and heading, and a
    link to its entry on fitmode_keys.rst."""
    name = key_name.upper()
    return (f".. _{key_name}:\n\n{name}\n{'^' * len(name)}\n\n"
            f"   A key of the ``FITMODE`` block: :fit:key:`{ident}`.\n\n\n")


def render(blueprint: dict, fitmode: dict) -> str:
    """Return the whole config_keys.rst page for a parsed blueprint and the
    registry of the FITMODE block (MLIP's fitmode.toml)."""
    allowed_keys = blueprint.get('ALLOWED_KEYS', {})
    types_table = blueprint.get('TYPES', {})
    readers = commands_reading(blueprint)
    config_commands = set(readers.get('CONFIG', []))
    homes = fitmode_homes(fitmode)
    parts = [header]
    for key_name, raw_entry in allowed_keys.items():
        if key_name.upper() in homes:
            parts.append(render_fitmode_key(key_name,
                                            homes[key_name.upper()]))
            continue
        parts.append(render_key(key_name,
                                _resolve_inheritance(raw_entry, types_table),
                                readers.get(key_name.upper(), []),
                                config_commands))
    return "".join(parts)


def main():
    # Copy CORE's blueprint next to the generated pages (generate_cli.py
    # reads it).
    try:
        src = locate_blueprint()
    except SourceNotFound as err:
        sys.exit(f"read_toml.py: {err}")
    shutil.copy(src, "config/blueprint_tadah.toml")
    print(f"Using blueprint {src}")
    d = p.load("config/blueprint_tadah.toml", 'r')
    import fitmode_registry
    try:
        fitmode = fitmode_registry.load_every_build(
            fitmode_registry.locate_mlip())
    except (SourceNotFound, fitmode_registry.RegistryError) as err:
        sys.exit(f"read_toml.py: {err}")
    with open("config/config_keys.rst", "w") as f:
        f.write(render(d, fitmode))


if __name__ == '__main__':
    main()
