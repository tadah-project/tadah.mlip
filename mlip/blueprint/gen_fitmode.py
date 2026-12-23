#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Generate include/tadah/mlip/fit/fitmode_registry_gen.h from fitmode.toml,
and src/fitmode_texts_gen.cpp, the texts of FITMODE that `tadah explain`
prints, from fitmode.toml and the registry of the module.

fitmode.toml is the registry of the FITMODE block for the blocks and keys
that every build reads; its header comment describes its tables. The texts
are the doc fields of its strategies, blocks and keys, where each key's
text is (its text field), and, read from the registry of the optional
module (solvers/blueprint, by its loader nfptarget_registry.py), the keys and
blocks that only the module reads, each with the blocks of FITMODE it
stands in and its text, and the forms and options of its lines with their
texts: every build explains them. Both files are checked
in; the test tadah_fitmode_registry_sync runs `gen_fitmode.py --check`,
which fails when either differs from what the registries give.

Usage:
  gen_fitmode.py --header [--toml PATH] [-o PATH] [--texts PATH]
                                       write the header and the texts
  gen_fitmode.py --check  [--toml PATH] [-o PATH] [--texts PATH]
                                       exit 1 if either differs
"""

from __future__ import annotations

import argparse
import math
import pathlib
import re
import sys
import tomllib

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
DEFAULT_TOML = SCRIPT_DIR / "fitmode.toml"
DEFAULT_HEADER = (SCRIPT_DIR.parent / "include" / "tadah" / "mlip" / "fit" /
                  "fitmode_registry_gen.h")
DEFAULT_TEXTS = SCRIPT_DIR.parent / "src" / "fitmode_texts_gen.cpp"
MODULE_REGISTRY = SCRIPT_DIR.parent.parent / "solvers" / "blueprint"
VERSION = 1

TOP_TABLES = {"meta", "strategy", "block", "form", "algorithm", "key",
              "architecture"}
STRATEGY_FIELDS = {"name", "stages", "forms", "doc"}
BLOCK_FIELDS = {"name", "numbered", "parents", "repeat", "doc"}
FORM_FIELDS = {"name", "lib", "algo", "model", "oalgo", "training",
               "validation"}
ALGORITHM_FIELDS = {"lib", "name", "oalgo", "forms", "keys", "implied_by",
                    "values"}
KEY_FIELDS = {"name", "blocks", "kind", "values", "default", "default_per",
              "repeat", "restate", "fit", "training_only", "forms", "read_with",
              "module", "context", "doc", "text"}
VALUE_FIELDS = {"type", "min", "max", "min_open", "max_open", "excluded",
                "words", "case", "optional", "repeat"}

KINDS = {"run": "Run", "data": "Data", "objective": "Objective",
         "solver": "Solver"}
REPEATS = {"once": "Once", "add": "Add"}
MODULES = {"mlip": "Mlip", "solvers": "Solvers"}
CONTEXTS = {"copy": "Copy", "derived": "Derived", "none": "None"}
TEXT_HOMES = {"blueprint": "Blueprint", "module": "Module"}
VALUE_TYPES = {"integer": "Integer", "unsigned": "Unsigned",
               "digits": "Digits", "number": "Number", "decimal": "Decimal",
               "word": "Word", "bool": "Bool", "string": "String",
               "name": "Name", "tokens": "Tokens", "strategy": "Strategy",
               "form": "Form"}
WHOLE = ("integer", "unsigned", "digits")
BOUNDED = WHOLE + ("number", "decimal")
CASES = {"exact": "Exact", "any": "Any"}
NAME = re.compile(r"^[A-Z][A-Z0-9_]*$")


def fail(msg: str) -> None:
    raise SystemExit(f"gen_fitmode.py: error: {msg}")


def check_fields(where: str, table: dict, allowed: set[str]) -> None:
    unknown = sorted(set(table) - allowed)
    if unknown:
        fail(f"{where}: unknown fields {', '.join(unknown)}")


def need(where: str, table: dict, field: str, expected: type):
    if field not in table:
        fail(f"{where}: no field {field}")
    value = table[field]
    if not isinstance(value, expected) or (
            expected is int and isinstance(value, bool)):
        fail(f"{where}: {field} is not a {expected.__name__}")
    return value


def words(where: str, value) -> list[str]:
    if not isinstance(value, list) or not all(isinstance(v, str) for v in value):
        fail(f"{where}: not a list of strings")
    return value


def name_of(where: str, value: str) -> str:
    if not NAME.match(value):
        fail(f"{where}: {value!r} is not a name in upper case")
    return value


def cstr(text: str) -> str:
    """A C++ string literal of one word: the header holds no text a user
    reads, so a value with a blank is refused."""
    if not text or any(c.isspace() for c in text):
        fail(f"{text!r} is empty or holds a blank")
    if any(c in text for c in '"\\') or not text.isprintable():
        fail(f"{text!r} holds a character a literal would escape")
    return f'"{text}"'


def clist(items: list[str]) -> str:
    return "{" + ", ".join(cstr(i) for i in items) + "}"


def doc_of(where: str, table: dict) -> str:
    """The doc of a table: text of one line, without a blank at its ends."""
    doc = need(where, table, "doc", str)
    if not doc or doc != doc.strip() or "\n" in doc or not doc.isprintable():
        fail(f"{where}: doc is empty, holds a line break or a character "
             f"that is not printable, or begins or ends with a blank")
    return doc


def number_text(value) -> str:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        fail(f"{value!r} is not a number")
    value = float(value)
    if not math.isfinite(value):
        fail(f"{value!r} is not finite")
    text = repr(value)
    return text if ("." in text or "e" in text) else text + ".0"


def value_form(value: dict) -> str:
    """A ValueForm as an aggregate, its fields in the order of the struct:
    type, has_min, min, min_open, has_max, max, max_open, excluded, words,
    word_case, optional, repeat."""
    flag = lambda on: "true" if on else "false"
    excluded = ", ".join(number_text(v) for v in value.get("excluded", []))
    parts = [f"ValueType::{VALUE_TYPES[value['type']]}",
             flag("min" in value), number_text(value.get("min", 0)),
             flag(value.get("min_open")), flag("max" in value),
             number_text(value.get("max", 0)), flag(value.get("max_open")),
             "{" + excluded + "}",
             clist(value["words"]) if "words" in value else "{}",
             f"WordCase::{CASES[value.get('case', 'exact')]}",
             flag(value.get("optional")), flag(value.get("repeat"))]
    return "ValueForm{" + ", ".join(parts) + "}"


def check_values(where: str, values) -> None:
    """The values of a line: tables of [[key]] values (fitmode.toml)."""
    if not isinstance(values, list) or not values:
        fail(f"{where}: no values")
    for j, value in enumerate(values):
        vwhere = f"{where} value {j + 1}"
        if not isinstance(value, dict):
            fail(f"{vwhere}: not a table")
        check_fields(vwhere, value, VALUE_FIELDS)
        vtype = need(vwhere, value, "type", str)
        if vtype not in VALUE_TYPES:
            fail(f"{vwhere}: type is not one of {', '.join(VALUE_TYPES)}")
        if (vtype == "word") != ("words" in value):
            fail(f"{vwhere}: words belong to a word, and a word has them")
        if value.get("case", "exact") not in CASES:
            fail(f"{vwhere}: case is not one of {', '.join(CASES)}")
        bounds = {"min", "max", "min_open", "max_open", "excluded"}
        if bounds & set(value) and vtype not in BOUNDED:
            fail(f"{vwhere}: bounds belong to a whole number or a number")
        for field in ("min", "max"):
            if field in value and vtype in WHOLE and value[field] != int(
                    value[field]):
                fail(f"{vwhere}: {field} of a whole number is whole")
        if (value.get("min_open") and "min" not in value) or (
                value.get("max_open") and "max" not in value):
            fail(f"{vwhere}: an open bound needs the bound")
        for v in value.get("excluded", []):
            number_text(v)
        if (value.get("repeat") or vtype == "tokens") and j != len(values) - 1:
            fail(f"{vwhere}: a value that repeats ends the line")


def load(path: pathlib.Path) -> dict:
    with path.open("rb") as handle:
        data = tomllib.load(handle)
    check_fields(str(path), data, TOP_TABLES)
    meta = data.get("meta", {})
    if meta.get("version") != VERSION:
        fail(f"[meta] version is {meta.get('version')!r}, not {VERSION}")

    forms = data.get("form", [])
    form_names = []
    for i, form in enumerate(forms):
        where = f"[[form]] {i + 1}"
        check_fields(where, form, FORM_FIELDS)
        form_names.append(name_of(where, need(where, form, "name", str)))
        need(where, form, "lib", str)
        need(where, form, "algo", str)
        need(where, form, "model", int)
        for field in ("oalgo", "training", "validation"):
            need(where, form, field, bool)
    if len(set(form_names)) != len(form_names):
        fail("[[form]]: a name is given twice")

    strategies = data.get("strategy", [])
    strategy_names = []
    for i, strategy in enumerate(strategies):
        where = f"[[strategy]] {i + 1}"
        check_fields(where, strategy, STRATEGY_FIELDS)
        strategy_names.append(name_of(where, need(where, strategy, "name", str)))
        stages = need(where, strategy, "stages", int)
        stage_forms = words(where, need(where, strategy, "forms", list))
        if stages < 1 or len(stage_forms) != stages:
            fail(f"{where}: forms does not give one form for each of its "
                 f"{stages} stages")
        for form in stage_forms:
            if form not in form_names:
                fail(f"{where}: no [[form]] {form}")
        doc_of(where, strategy)
    if not strategies or len(set(strategy_names)) != len(strategy_names):
        fail("[[strategy]]: none, or a name given twice")

    blocks = data.get("block", [])
    block_names = [b.get("name") for b in blocks]
    for i, block in enumerate(blocks):
        where = f"[[block]] {i + 1}"
        check_fields(where, block, BLOCK_FIELDS)
        name_of(where, need(where, block, "name", str))
        for parent in words(where, need(where, block, "parents", list)):
            if parent != "ROOT" and parent not in block_names:
                fail(f"{where}: no [[block]] {parent}")
        if need(where, block, "repeat", str) not in REPEATS:
            fail(f"{where}: repeat is not one of {', '.join(REPEATS)}")
        if not isinstance(block.get("numbered", False), bool):
            fail(f"{where}: numbered is not a bool")
        doc_of(where, block)
    if len(set(block_names)) != len(block_names):
        fail("[[block]]: a name is given twice")

    keys = data.get("key", [])
    seen = set()
    for i, key in enumerate(keys):
        where = f"[[key]] {i + 1}"
        check_fields(where, key, KEY_FIELDS)
        name = name_of(where, need(where, key, "name", str))
        where = f"[[key]] {name}"
        if any(k is not key and k.get("name") == name for k in keys):
            fail(f"{where}: a second [[key]] of the name, whose text would "
                 f"be that of the first")
        if ("doc" in key) == ("text" in key):
            fail(f"{where}: a key has one of doc and text")
        if "doc" in key:
            doc_of(where, key)
        elif key["text"] not in TEXT_HOMES:
            fail(f"{where}: text is not one of {', '.join(TEXT_HOMES)}")
        places = words(where, need(where, key, "blocks", list))
        for block in places:
            if block not in block_names:
                fail(f"{where}: no [[block]] {block}")
            if (name, block) in seen:
                fail(f"{where}: given twice in {block}")
            seen.add((name, block))
        if key.get("kind", "none") not in KINDS and "kind" in key:
            fail(f"{where}: kind is not one of {', '.join(KINDS)}")
        if key.get("repeat", "once") not in REPEATS:
            fail(f"{where}: repeat is not one of {', '.join(REPEATS)}")
        if key.get("module", "mlip") not in MODULES:
            fail(f"{where}: module is not one of {', '.join(MODULES)}")
        if need(where, key, "context", str) not in CONTEXTS:
            fail(f"{where}: context is not one of {', '.join(CONTEXTS)}")
        for flag in ("restate", "fit", "training_only"):
            if not isinstance(key.get(flag, False), bool):
                fail(f"{where}: {flag} is not a bool")
        if key.get("restate", False) and set(places) != {"FITMODE", "STAGE"}:
            fail(f"{where}: a setting a stage restates stands in FITMODE "
                 f"and STAGE")
        for form in words(where, key.get("forms", [])):
            if form not in form_names:
                fail(f"{where}: no [[form]] {form}")
        check_values(where, key.get("values"))
        default = key.get("default", [])
        for value in words(where, default):
            cstr(value)
        per = key.get("default_per", "")
        if per and (len(default) != 1 or not any(
                k["name"] == per and set(places) <= set(k["blocks"])
                for k in keys)):
            fail(f"{where}: default_per names a key of its blocks, and the "
                 f"default is one value")
    implied = {a.get("implied_by", "") for a in data.get("algorithm", [])}
    for key in keys:
        read_with = key.get("read_with", "")
        if not isinstance(read_with, str) or (read_with and
                                              read_with not in implied):
            fail(f"[[key]] {key['name']}: read_with is the word of a line FIT "
                 f"that an [[algorithm]] is implied_by")
    solver_keys = {k["name"] for k in keys if "SOLVER" in k["blocks"]}
    for i, algorithm in enumerate(data.get("algorithm", [])):
        where = f"[[algorithm]] {i + 1}"
        check_fields(where, algorithm, ALGORITHM_FIELDS)
        name_of(where, need(where, algorithm, "lib", str))
        name_of(where, need(where, algorithm, "name", str))
        if need(where, algorithm, "oalgo", int) < 1:
            fail(f"{where}: oalgo of a closed-form algorithm is 1 or more")
        for form in words(where, need(where, algorithm, "forms", list)):
            if form not in form_names:
                fail(f"{where}: no [[form]] {form}")
        for key in words(where, need(where, algorithm, "keys", list)):
            if key not in solver_keys:
                fail(f"{where}: no SOLVER key {key}")
        need(where, algorithm, "implied_by", str)
        narrowed = algorithm.get("values", {})
        if not isinstance(narrowed, dict):
            fail(f"{where}: values is not a table of keys")
        for key, values in narrowed.items():
            if key not in algorithm["keys"]:
                fail(f"{where}: values of {key}, which is not one of its keys")
            check_values(f"{where} {key}", values)
    pairs = {(a["lib"], a["name"]) for a in data.get("algorithm", [])}
    for form in forms:
        if (form["lib"], form["algo"]) != ("", "") and (
                form["lib"], form["algo"]) not in pairs:
            fail(f"[[form]] {form['name']}: no [[algorithm]] "
                 f"{form['lib']}:{form['algo']}")

    architecture = words("[architecture] keys",
                         data.get("architecture", {}).get("keys", []))
    for key in architecture:
        name_of("[architecture] keys", key)
    if len(set(architecture)) != len(architecture):
        fail("[architecture] keys: a key is given twice")
    return data


def emit(data: dict) -> str:
    lines: list[str] = []
    out = lines.append
    out("// SPDX-License-Identifier: LGPL-2.1-or-later")
    out("// Generated by mlip/blueprint/gen_fitmode.py from")
    out("// mlip/blueprint/fitmode.toml; do not edit. After a change of the")
    out("// registry: python3 mlip/blueprint/gen_fitmode.py --header")
    out("#ifndef TADAH_MLIP_FIT_FITMODE_REGISTRY_GEN_H")
    out("#define TADAH_MLIP_FIT_FITMODE_REGISTRY_GEN_H")
    out("")
    out("#include <tadah/mlip/fit/fitmode_registry.h>")
    out("")
    out("namespace tadah {")
    out("namespace mlip {")
    out("namespace fit {")
    out("namespace generated {")
    out("")
    out("/** The entries of mlip/blueprint/fitmode.toml, in its order. */")
    out("inline Registry every_build_entries() {")
    out("  Registry r;")
    for strategy in data.get("strategy", []):
        out("  {")
        out("    StrategyEntry e;")
        out(f"    e.name = {cstr(strategy['name'])};")
        out(f"    e.stages = {strategy['stages']};")
        out(f"    e.forms = {clist(strategy['forms'])};")
        out("    r.strategies.push_back(e);")
        out("  }")
    for block in data.get("block", []):
        out("  {")
        out("    BlockEntry e;")
        out(f"    e.name = {cstr(block['name'])};")
        out(f"    e.numbered = {'true' if block.get('numbered') else 'false'};")
        out(f"    e.parents = {clist(block['parents'])};")
        out(f"    e.repeat = Repeat::{REPEATS[block['repeat']]};")
        out("    r.blocks.push_back(e);")
        out("  }")
    for form in data.get("form", []):
        out("  {")
        out("    FormEntry e;")
        out(f"    e.name = {cstr(form['name'])};")
        if form["lib"]:
            out(f"    e.lib = {cstr(form['lib'])};")
            out(f"    e.algo = {cstr(form['algo'])};")
        out(f"    e.model = {form['model']};")
        for field in ("oalgo", "training", "validation"):
            out(f"    e.{field} = {'true' if form[field] else 'false'};")
        out("    r.forms.push_back(e);")
        out("  }")
    for algorithm in data.get("algorithm", []):
        out("  {")
        out("    AlgorithmEntry e;")
        out(f"    e.lib = {cstr(algorithm['lib'])};")
        out(f"    e.name = {cstr(algorithm['name'])};")
        out(f"    e.oalgo = {algorithm['oalgo']};")
        out(f"    e.forms = {clist(algorithm['forms'])};")
        out(f"    e.keys = {clist(algorithm['keys'])};")
        if algorithm["implied_by"]:
            out(f"    e.implied_by = {cstr(algorithm['implied_by'])};")
        for key, values in algorithm.get("values", {}).items():
            for value in values:
                out(f"    e.values[{cstr(key)}].push_back({value_form(value)});")
        out("    r.algorithms.push_back(e);")
        out("  }")
    for key in data.get("key", []):
        out("  {")
        out("    KeyEntry e;")
        out(f"    e.name = {cstr(key['name'])};")
        out(f"    e.blocks = {clist(key['blocks'])};")
        if "kind" in key:
            out(f"    e.kind = SettingKind::{KINDS[key['kind']]};")
        for value in key["values"]:
            out(f"    e.values.push_back({value_form(value)});")
        if key.get("default"):
            out(f"    e.default_values = {clist(key['default'])};")
        if key.get("default_per"):
            out(f"    e.default_per = {cstr(key['default_per'])};")
        if key.get("repeat", "once") != "once":
            out(f"    e.repeat = Repeat::{REPEATS[key['repeat']]};")
        if key.get("restate"):
            out("    e.restate = true;")
        if key.get("fit"):
            out("    e.fit = true;")
        if key.get("training_only"):
            out("    e.training_only = true;")
        if key.get("forms"):
            out(f"    e.forms = {clist(key['forms'])};")
        if key.get("read_with"):
            out(f"    e.read_with = {cstr(key['read_with'])};")
        if key.get("module", "mlip") != "mlip":
            out(f"    e.module = Module::{MODULES[key['module']]};")
        out(f"    e.context = Lowering::{CONTEXTS[key['context']]};")
        out("    r.keys.push_back(e);")
        out("  }")
    architecture = data.get("architecture", {}).get("keys", [])
    out("  r.architecture = {")
    for i in range(0, len(architecture), 5):
        part = ", ".join(cstr(k) for k in architecture[i:i + 5])
        out(f"      {part}{',' if i + 5 < len(architecture) else ''}")
    out("  };")
    out("  return r;")
    out("}")
    out("")
    out("}  // namespace generated")
    out("}  // namespace fit")
    out("}  // namespace mlip")
    out("}  // namespace tadah")
    out("")
    out("#endif  // TADAH_MLIP_FIT_FITMODE_REGISTRY_GEN_H")
    out("")
    return "\n".join(lines)


# The blocks of FITMODE in which the module's lines of a stage stand, as
# its entries for the parser of a stage place them (solvers/src/
# fitmode_entries.cpp): the SOLVER and the OBJECTIVE of a stage, blocks of
# every build, and inside a SOLVER the blocks of the module, each in the
# SOLVER and EXPLORE blocks where its registry opens it. THREADS and
# GRAD_STRATEGY stand in no stage (WORKERS, GRADIENT), and a key that every
# build has in a block (LIB, ALGO in SOLVER) is the entry of fitmode.toml.
MODULE_PLACES = ["SOLVER", "OBJECTIVE", "INIT", "NOISE", "EXPLORE", "INNER",
                 "RESTART"]
MODULE_BLOCKS = ["INIT", "NOISE", "EXPLORE", "INNER", "RESTART"]
MODULE_PARENTS = ["SOLVER", "EXPLORE"]
NOT_OF_A_STAGE = {"THREADS", "GRAD_STRATEGY"}
# The lines of the module's registry whose grammar a key of every build
# reads, by that key: a FIT line with bounds reads the forms and the options
# of OPTIM (FIT <KEY> (<indices>) AUTO RATIO 2 LOG), which every build
# explains as those of FIT.
READ_BY = {"OPTIM": "FIT"}


def load_module(directory: pathlib.Path):
    """The registry of the module, read by its loader."""
    sys.path.insert(0, str(directory))
    try:
        import nfptarget_registry
    finally:
        sys.path.pop(0)
    try:
        return nfptarget_registry.load(directory)
    except nfptarget_registry.RegistryError as e:
        fail(f"the registry of the module in {directory}: {e}")


def module_text(entry) -> dict:
    """The text of a key or a block of the module's registry."""
    default = ""
    d = getattr(entry, "default", None)
    if d is not None:
        default = d.literal if d.literal is not None else (d.text or "")
    return {"synopsis": getattr(entry, "synopsis", ""), "doc": entry.doc,
            "long_doc": entry.long_doc, "default": default}


def module_entries(data: dict, reg) -> list[dict]:
    """The module's blocks, its keys of a stage and the texts of the
    top-level keys that fitmode.toml takes (text = "module"), in the order
    of its registry."""
    every_build = {(k["name"], b) for k in data.get("key", [])
                   for b in k["blocks"]}
    # The keys of a block are those valid in it but those it refuses (the
    # INNER block refuses SEED, GRADIENT and STOPVAL of its group).
    refused = {(r.key, b.name) for b in reg.blocks for r in b.refuse}
    out = []
    for name in MODULE_BLOCKS:
        b = reg.block(name)
        out.append({"name": name, "block": True,
                    "places": [p for p in MODULE_PARENTS if p in b.parents],
                    **module_text(b)})
    for k in reg.keys:
        where = (reg.groups[k.group].blocks if k.group in reg.groups
                 else k.blocks)
        places = [p for p in MODULE_PLACES
                  if p in where and k.name not in NOT_OF_A_STAGE and
                  (k.name, p) not in every_build and
                  (k.name, p) not in refused]
        if places:
            out.append({"name": k.name, "block": False, "places": places,
                        **module_text(k)})
    by_id = reg.by_id()
    for key in data.get("key", []):
        if key.get("text") != "module":
            continue
        entry = by_id.get("ROOT." + key["name"])
        if entry is None:
            fail(f"[[key]] {key['name']}: text is module, and the registry "
                 f"of the module has no top-level key {key['name']}")
        out.append({"name": key["name"], "block": False, "places": [],
                    **module_text(entry)})
    return out


def module_options(data: dict, reg, module: list[dict]) -> list[dict]:
    """The forms and the options of the module's lines of a stage in
    *module*, and of the lines whose grammar a key of every build reads
    (READ_BY): each form of such a line with a word (PC_OBSERVABLE
    cohesive_energy, FIT AUTO), then each option, in the order of the
    registry, with the lines that take it, by the name a stage writes; an
    option of a form names the line with the form's word."""
    keys = {k["name"] for k in data.get("key", [])}
    for line, key in READ_BY.items():
        if key not in keys:
            fail(f"READ_BY: {key}, which reads the grammar of {line}, is no "
                 f"[[key]] of the registry of FITMODE")
    lines = {m["name"]: m["name"] for m in module
             if not m["block"] and m["places"]}
    lines.update(READ_BY)
    forms = {f.id: f"{lines[f.line]} {f.word}" for f in reg.forms
             if f.line in lines and f.word}
    out = []
    for f in reg.forms:
        if f.id in forms:
            text = module_text(f)
            if text["synopsis"].startswith(f.line + " "):
                text["synopsis"] = (lines[f.line] +
                                    text["synopsis"][len(f.line):])
            out.append({"name": f.word, "lines": [lines[f.line]],
                        "form": True, "refused": bool(f.refused), **text})
    for o in reg.line_options:
        names = [forms.get(n) or lines[n] for n in o.lines
                 if n in lines or n in forms]
        if names:
            out.append({"name": o.option, "lines": names, "form": False,
                        "refused": bool(o.refused), **module_text(o)})
    return out


def text_literal(text: str, indent: str) -> str:
    """A C++ string literal of @p text, as adjacent literals of at most 72
    characters that end at a blank, one on a line after the first."""
    escaped = (text.replace("\\", "\\\\").replace('"', '\\"')
               .replace("\n", "\\n"))
    if not escaped:
        return '""'
    pieces, line = [], ""
    for word in re.split(r"(?<= )", escaped):
        if line and len(line) + len(word) > 72:
            pieces.append(line)
            line = ""
        line += word
    pieces.append(line)
    return f"\n{indent}".join(f'"{piece}"' for piece in pieces)


def emit_texts(data: dict, module: list[dict], options: list[dict]) -> str:
    lines: list[str] = []
    out = lines.append
    out("// SPDX-License-Identifier: LGPL-2.1-or-later")
    out("// Generated by mlip/blueprint/gen_fitmode.py from")
    out("// mlip/blueprint/fitmode.toml and the registry of the module,")
    out("// solvers/blueprint/nfptarget.toml with its parts; do not edit. After a")
    out("// change of either: python3 mlip/blueprint/gen_fitmode.py --header")
    out("#include <tadah/mlip/fit/fitmode_texts.h>")
    out("")
    out("namespace tadah {")
    out("namespace mlip {")
    out("namespace fit {")
    out("")
    out("const std::vector<EveryBuildText> &every_build_texts() {")
    out("  static const std::vector<EveryBuildText> texts = {")
    for of, table in (("Strategy", "strategy"), ("Block", "block"),
                      ("Key", "key")):
        for entry in data.get(table, []):
            home = TEXT_HOMES.get(entry.get("text", ""), "Own")
            head = (f"      {{EveryBuildText::Of::{of}, {cstr(entry['name'])}, "
                    f"TextHome::{home},")
            if "doc" in entry:
                out(head)
                out(f"       {text_literal(entry['doc'], '       ')}}},")
            else:
                out(f'{head} ""}},')
    out("  };")
    out("  return texts;")
    out("}")
    out("")
    out("const std::vector<ModuleText> &module_texts() {")
    out("  static const std::vector<ModuleText> texts = {")
    for entry in module:
        out(f"      {{{cstr(entry['name'])}, "
            f"{'true' if entry['block'] else 'false'}, "
            f"{{{', '.join(cstr(p) for p in entry['places'])}}},")
        for field in ("synopsis", "doc", "long_doc", "default"):
            end = "}," if field == "default" else ","
            out(f"       {text_literal(entry[field], '       ')}{end}")
    out("  };")
    out("  return texts;")
    out("}")
    out("")
    out("const std::vector<ModuleOption> &module_options() {")
    out("  static const std::vector<ModuleOption> options = {")
    for entry in options:
        # The lines as text literals, not cstr: the line of an option of a
        # form names the form after a blank (PC_OBSERVABLE cohesive_energy).
        out(f"      {{{cstr(entry['name'])},")
        out(f"       {{{', '.join(text_literal(n, '') for n in entry['lines'])}}},"
            f" {'true' if entry['form'] else 'false'},"
            f" {'true' if entry['refused'] else 'false'},")
        for field in ("synopsis", "doc", "long_doc", "default"):
            end = "}," if field == "default" else ","
            out(f"       {text_literal(entry[field], '       ')}{end}")
    out("  };")
    out("  return options;")
    out("}")
    out("")
    out("}  // namespace fit")
    out("}  // namespace mlip")
    out("}  // namespace tadah")
    out("")
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--header", action="store_true", help="write the header")
    mode.add_argument("--check", action="store_true",
                      help="fail if the checked-in header differs from the TOML")
    parser.add_argument("--toml", type=pathlib.Path, default=DEFAULT_TOML)
    parser.add_argument("-o", "--out", type=pathlib.Path, default=DEFAULT_HEADER)
    parser.add_argument("--texts", type=pathlib.Path, default=DEFAULT_TEXTS)
    parser.add_argument("--module-registry", type=pathlib.Path,
                        default=MODULE_REGISTRY)
    args = parser.parse_args()

    data = load(args.toml)
    reg = load_module(args.module_registry)
    module = module_entries(data, reg)
    files = [(args.out, emit(data)),
             (args.texts,
              emit_texts(data, module, module_options(data, reg, module)))]
    if args.header:
        for path, text in files:
            path.write_text(text)
            print(f"wrote {path}")
        return 0
    differ = 0
    for path, text in files:
        on_disk = path.read_text() if path.exists() else "<missing>"
        if on_disk != text:
            sys.stderr.write(
                f"gen_fitmode.py --check: {path} differs from what {args.toml} "
                f"and the registry of the module give; python3 "
                f"mlip/blueprint/gen_fitmode.py --header writes it\n")
            differ = 1
        else:
            print(f"{path} is in sync")
    return differ


if __name__ == "__main__":
    raise SystemExit(main())
