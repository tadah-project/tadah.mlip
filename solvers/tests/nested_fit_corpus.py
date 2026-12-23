#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The frozen corpus of nested fits: the inputs of the corpus of the writer
(tests/data/nfptarget_corpus, the target files of today with their training
configurations), each written by the writer of a configuration as one
configuration with a FITMODE block, and what the parser of STAGE2 of
`tadah train` gives for it, rewritten from what the corpus of the writer
holds for the input (tests/data/nested_fit_corpus).

    nested_fit_corpus.py write OUT --writer WRITER [--corpus DIR]
    nested_fit_corpus.py check --writer WRITER [--corpus DIR] [--frozen DIR]
                               [--no-luksan]

WRITER is the program of the test tree that writes a configuration,
tadah_write_fitmode (tests/fitmode_writer/write_fitmode.cpp), with its
option --map. --corpus names the corpus of the writer (default: this
file's tests/data/nfptarget_corpus), --frozen the frozen corpus of nested
fits (default: tests/data/nested_fit_corpus).

`write` converts the corpus of the writer into OUT, replaced whole (a
directory that is not empty and holds no corpus.toml is refused): each
input but those of the pages (source docs, which the pages still run with
`tadah hpo`) and those that the parser of `tadah hpo` refuses (an .error,
which the writer refuses with the same message: no configuration exists for
it) is written by the writer, in a copy of the files it is read with, and
its expected output and what it printed are rewritten by the rules below.
No parser runs: the expected outputs are those of the corpus of the writer,
rewritten; tests/test_nested_fit_corpus.cpp reads each configuration with
the parser of STAGE2 and compares. `check` converts the corpus again into a
directory of its own and exits 1 when the frozen corpus differs from it,
naming each file: a change of the writer, of the rules or of the corpus of
the writer shows there, and the corpus is written again with `write`.

--no-luksan: the build has no NLopt Luksan solvers (-DNLOPT_LUKSAN=OFF),
and the frozen corpus, written in a build with them, is checked against
this build: an input whose target file names an NLopt algorithm that runs
one in an ALGO line (LD_LBFGS, LD_VAR1, LD_VAR2, the LD_TNEWTON forms) must
be refused by the writer with the refusal of the missing solvers, as such a
build refuses it; its entry of corpus.toml is written and compared as
before, and its configuration and expected files, which this build cannot
write, must be in the frozen corpus and are not compared. Without the
option such an input is written and compared as every other, and a refusal
of it is a problem. `write` does not take the option: the corpus is written
in a build with the solvers.

The inputs
----------
An input of corpus.toml keeps the id and the origin of the corpus of the
writer, its tree (without its target files, *.hpo, which the configurations
hold), its working directory (cwd), the files it copies and the environment
it sets, and the name of its files, `name`, that of the corpus of the
writer: its configuration is configurations/<name>.train, the description
expected/<name>.dump, and what the read printed expected/<name>.stdout and
expected/<name>.stderr, where `stdout` or `stderr` is true. The
configuration is the text that the writer writes from the training
configuration of the input (with the keys that it drops and adds,
config_drop and config_add) and its target file, read in the directory of
the input with none of the environment overrides of the registry that it
does not set; it is written in the working directory of the input as the
name of the target file with `.train` for `.hpo` (written_as; target.train,
without the field, for a target file given as text).

The rules
---------
The description of a parse names lines of the target file, its name and the
blocks of today's grammar; the configuration holds those lines elsewhere,
under its own name and in the blocks of the current grammar, and stage 1
gives the fit its context. Each field of the description is rewritten so,
and every other field is kept as the corpus of the writer holds it:

 1. the line map: each line number (a field `line`, `number` or `<X>_line`)
    of a line of the target file is the number of the line of the
    configuration that the writer wrote from it (its map,
    WrittenLine::from; 0 stays 0; a line that the map does not hold stops
    the script, since no rule rewrites it), and each text of a line (a
    field `text`, `line_text` or `<X>_text`) is the text of that line of
    the configuration as the lexer gives a logical line (without its
    comment and the blanks at its end, with the lines it continues), the
    line of a block (block_line_text, the line_text of an INIT or RESTART
    block) without the blanks before it; in what the parse printed, each
    "line <n>" is that line's number;
 2. the file: the name of the target file is the name of the configuration;
 3. the renames of the current grammar: a key of the solver stands in the
    SOLVER block (key_lines[...].block OPTIMIZER, STRATEGY and REFINE), a
    starting point of an INIT or RESTART block is a METHOD line (a STRATEGY
    line in them), and in what the parse printed the OPTIMIZER and STRATEGY
    blocks are the SOLVER block, the STRATEGY-level optimiser and the
    PRESTAGE refinement are the solver, the PRESTAGE exploration (EXPLORE
    block) is the exploration (EXPLORE block), each MULTISTART start each
    start of N_STARTS and the MULTISTART search the starts of N_STARTS
    (PHASES);
 4. the script timeout: the top level holds no MAXTIME line (MAXTIME_line
    0), and a PC line that takes its timeout from a line (maxtime_source
    "<KEY> on line <n>") names the key and the number of that line of the
    configuration (MAXTIME there is PC_SCRIPT_TIMEOUT of the OBJECTIVE
    block);
 5. a loss function of a line above: a PC line that took its loss function
    from a LOSS line above it, not the last, holds it in the configuration
    as the loss function of its --varloss term, which the writer added to
    its line, and reads it as its own (reads_default_loss false). Any other
    change of a PC line by the writer (a word that is no loss function of
    the registry, as --failscore or --maxtime) stops the script: no input
    of the corpus of the writer has one;
 6. the context of stage 1 (context.size and context[...]): the keys of the
    training configuration, and at its default each key that it does not
    give of those that the completed FITMODE block copies into the context
    (context "copy" in mlip/blueprint/fitmode.toml), OUTFILE among them at
    the default of NFP, pot_nfp.tadah, but ALPHA and BETA, read with FIT
    LAMBDA alone; ESHIFT_ATOM and ESHIFT_DBATOM, which tadah train gives the
    loader (the defaults of the same file); and LSCALE, at the default of
    --lscale (core/blueprint/blueprint_tadah.toml). Beside a FIX WEIGHTS
    line, FIXINDEX is the indices of today's FIXINDEX one by one and
    FIXWEIGHT the values of today's FIXWEIGHT as the line writes them (a
    line whose indices or values are other ones stops the script), and
    NORM, which the resolver reads then, is at its default when no line
    gives it; under FORM KERNEL there is no OALGO, which the kernel system
    does not read; a DESCRIPTOR block (@BLOCKS) stands at its line of the
    configuration, in the file of the configuration.

Every value comes from the description of the corpus of the writer, the
written configuration and its map, and the registries named, never from a
parse.
"""

from __future__ import annotations

import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
from dataclasses import dataclass, field

HERE = pathlib.Path(__file__).resolve().parent
DEFAULT_CORPUS = HERE / "data" / "nfptarget_corpus"
DEFAULT_FROZEN = HERE / "data" / "nested_fit_corpus"
# The sources of the corpus of the writer that are not converted: the
# pages run their target files with `tadah hpo` until they are converted.
KEPT_SOURCES = ("docs",)

HEADER = """\
# The frozen corpus of nested fits: each input of the corpus of the writer
# (tests/data/nfptarget_corpus) but those of the pages and those that the
# parser of `tadah hpo` refuses, written by the writer as one configuration
# with a FITMODE block (configurations/<name>.train), and what the parser of
# STAGE2 of `tadah train` gives for it (expected/: <name>.dump the
# description of the parse, <name>.stdout and <name>.stderr what the read
# printed, where stdout or stderr is true), rewritten from what the corpus
# of the writer holds. tests/test_nested_fit_corpus.cpp reads every input
# and compares. Written by `tests/nested_fit_corpus.py write` (its docstring
# gives the fields and the rules); it is never written from a parse.
"""


# ------------------------------------------------------------ registry ----

def target_registry():
    """The registry of the target file (blueprint/nfptarget*.toml)."""
    sys.path.insert(0, str(HERE.parent / "blueprint"))
    import nfptarget_registry as hr  # noqa: E402
    return hr.load(HERE.parent / "blueprint")


def registry_envs() -> set[str]:
    """The names of the environment overrides of the registry."""
    return {e.name for e in target_registry().envs}


def loss_names() -> set[str]:
    """The names of the loss functions of the registry."""
    return {f.name for f in target_registry().loss_functions}


# --------------------------------------------------------------- input ----

@dataclass
class Written:
    text: str
    # For each line of the text, from 1: the (file, first, last) lines of
    # today's files it holds or converts.
    map: list[list[tuple[str, int, int]]] = field(default_factory=list)


def read_map(text: str) -> list[list[tuple[str, int, int]]]:
    out = []
    for n, raw in enumerate(text.splitlines(), 1):
        f = raw.split("\t")
        if int(f[0]) != n:
            raise ValueError(f"the map names line {f[0]} as line {n}")
        out.append([(f[i], int(f[i + 1]), int(f[i + 2]))
                    for i in range(1, len(f), 3)])
    return out


def words(line: str) -> list[str]:
    return line.split("#", 1)[0].split()


def training_text(entry: dict, corpus: pathlib.Path, cwd: pathlib.Path
                  ) -> str | None:
    """The text of the training configuration of an input with the keys it
    drops and adds; None when it is read in place as it stands."""
    drop = entry.get("config_drop", [])
    add = entry.get("config_add", {})
    if "config" in entry:
        text = (corpus / entry["config"]).read_text(encoding="utf-8")
    elif drop or add:
        text = (cwd / entry["config_file"]).read_text(encoding="utf-8")
    else:
        return None
    out = [ln for ln in text.splitlines(keepends=True)
           if not (words(ln) and words(ln)[0] in drop)]
    if out and not out[-1].endswith("\n"):
        out[-1] += "\n"
    for k, vs in add.items():
        out.append(" ".join([k, *vs]) + "\n")
    return "".join(out)


# The name of the configuration of a target file given as text.
TEXT_NAME = "target.train"


# An ALGO line of an NLopt algorithm that runs a Luksan solver, and the
# clause of the refusal of a build without them (optimizer_caps.cpp; the
# same as luksan_tests.h and check_nfptarget_generated.py).
LUKSAN_ALGO = re.compile(
    r"(^|\n)[ \t]*ALGO[ \t]+(LD_LBFGS|LD_VAR1|LD_VAR2|LD_TNEWTON)"
    r"(_RESTART|_PRECOND|_PRECOND_RESTART)?[ \t]*(\r?\n|$)", re.IGNORECASE)
LUKSAN_REFUSAL = "NLopt's Luksan solvers, which run LD_LBFGS"


def written_name(entry: dict) -> str:
    target = entry.get("target_file", "target.hpo")
    name = pathlib.PurePosixPath(target).name
    return (name[:-4] if name.endswith(".hpo") else name) + ".train"


def prepare(entry: dict, corpus: pathlib.Path, work: pathlib.Path
            ) -> tuple[pathlib.Path, str, str]:
    """The directory of the input under `work` (its tree, cwd and copies,
    the target file given as text), its working directory, and the training
    configuration and the target file as the writer reads them there."""
    if "tree" in entry:
        shutil.copytree(corpus / entry["tree"], work, dirs_exist_ok=True)
    else:
        work.mkdir(parents=True, exist_ok=True)
    cwd = work / entry.get("cwd", "")
    for c in entry.get("copies", []):
        shutil.copyfile(cwd / c["from"], cwd / c["to"])
    target = entry.get("target_file", "target.hpo")
    if "target" in entry:
        (cwd / target).write_bytes((corpus / entry["target"]).read_bytes())
    config = training_text(entry, corpus, cwd)
    if config is None:
        config_name = entry["config_file"]
    else:
        config_name = "training_configuration.train"
        (cwd / config_name).write_text(config, encoding="utf-8")
    return cwd, config_name, target


def write_input(entry: dict, corpus: pathlib.Path, writer: pathlib.Path,
                work: pathlib.Path, overrides: set[str],
                no_luksan: bool = False
                ) -> tuple[Written, str, str] | None:
    """The configuration that the writer writes for the input `entry`, in
    the directory `work`, and the names of its target file and its training
    configuration there. With no_luksan (a build without NLopt's Luksan
    solvers), an input whose target file names one in an ALGO line must be
    refused with their refusal, and is None."""
    cwd, config, target = prepare(entry, corpus, work)
    luksan = no_luksan and (cwd / target).is_file() and bool(
        LUKSAN_ALGO.search((cwd / target).read_text(encoding="utf-8")))
    out = written_name(entry)
    if (cwd / out).exists():
        raise RuntimeError(f"{entry['id']}: its directory holds {out} "
                           "already")
    env = {k: v for k, v in os.environ.items() if k not in overrides}
    env.update(entry.get("env", {}))
    proc = subprocess.run([str(writer), "--map", "written.map", config, out,
                           target], cwd=cwd, env=env, capture_output=True,
                          text=True)
    said = (proc.stdout + proc.stderr).strip()
    if proc.returncode != 0:
        if luksan and LUKSAN_REFUSAL in said:
            return None
        raise RuntimeError(f"{entry['id']}: the writer refused it: {said}")
    if luksan:
        raise RuntimeError(f"{entry['id']}: its target file names an NLopt "
                           "algorithm that runs a Luksan solver, which a "
                           "build without them refuses; the writer wrote it")
    w = Written((cwd / out).read_text(encoding="utf-8"),
                read_map((cwd / "written.map").read_text(encoding="utf-8")))
    if len(w.map) != len(w.text.splitlines()):
        raise RuntimeError(f"{entry['id']}: the map has {len(w.map)} lines, "
                           f"the configuration {len(w.text.splitlines())}")
    if config == "training_configuration.train" and any(
            words(ln)[:2] == ["CONFIG", config]
            for ln in w.text.splitlines() if words(ln)):
        raise RuntimeError(f"{entry['id']}: the configuration includes the "
                           "training configuration that this script wrote")
    return w, target, config


# ---------------------------------------------------------------- rules ----

def last_part(path: str) -> str:
    return path.rsplit(".", 1)[-1]


def is_line_field(path: str) -> bool:
    p = last_part(path)
    return p in ("line", "number") or (len(p) > 5 and p.endswith("_line"))


def line_field_of_text(path: str) -> list[str]:
    """The line fields of the text field `path` (X.text: X.line or
    X.number; X.line_text: X.line; X_text: X_line; X_line_text: X_line)."""
    p = last_part(path)
    head = path[:len(path) - len(p)]
    if p == "text":
        return [head + "line", head + "number"]
    if p == "line_text":
        return [head + "line"]
    if len(p) > 5 and p.endswith("_text"):
        stem = p[:-5]
        return [head + stem + ("" if stem.endswith("_line") else "_line")]
    return []


def quoted(text: str) -> str:
    """A text as describe_parse quotes it."""
    out = ['"']
    for ch in text:
        o = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        elif ch == "\r":
            out.append("\\r")
        elif o < 0x20:
            out.append(f"\\u{o:04x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def logical_text(lines: list[str], n: int) -> str:
    """The text of the logical line that ends on line `n` of `lines` (from
    1), as the lexer of a configuration gives it (core::logical_lines): each
    physical line without its comment and the blanks at its end, a line
    that ends with a backslash continued by the next."""
    def cut(t: str) -> str:
        return t.split("#", 1)[0].rstrip(" \t")
    first = n
    while first > 1 and cut(lines[first - 2]).endswith("\\"):
        first -= 1
    text = cut(lines[first - 1])
    for k in range(first, n):
        text = text[:-1] + cut(lines[k])
    return text.rstrip(" \t")


class LineMap:
    """Rule 1: the line of the configuration that the writer wrote from
    each line of a file of today (the target file, and for rule 6 the
    training configuration), and the lines of the configuration."""

    def __init__(self, written: Written, target: str):
        self.lines = written.text.splitlines()
        self.target = target
        self.of: dict[tuple[str, int], int] = {}
        for n, origins in enumerate(written.map, 1):
            for f, first, last in origins:
                for k in range(first, last + 1):
                    self.of.setdefault((f, k), n)

    def number(self, old: int, file: str | None = None) -> int:
        """The line of the configuration of line `old` of `file` (the
        target file by default), 0 for 0; a line that the map does not
        hold, which no rule rewrites, stops the script."""
        key = (self.target if file is None else file, old)
        if old == 0:
            return 0
        if key not in self.of:
            raise RuntimeError(f"line {old} of {key[0]} gives no line of "
                               "the configuration, which no rule rewrites")
        return self.of[key]

    def text(self, new: int, block: bool = False) -> str:
        """The text of line `new` of the configuration as the parser of
        STAGE2 names it: the logical line that ends there, and for the line
        of a block its words without the blanks before them."""
        if not 0 < new <= len(self.lines):
            return ""
        t = logical_text(self.lines, new)
        return t.lstrip(" \t") if block else t

    def written_words(self) -> list[list[str]]:
        return [words(ln) for ln in self.lines]


def fields_of(dump: str) -> list[tuple[str, str | None]]:
    out = []
    for ln in dump.split("\n"):
        at = ln.find(" = ")
        out.append((ln, None) if at < 0 else (ln[:at], ln[at + 3:]))
    return out


# The text fields that name the line of a block (its opening or closing
# line), which the parser of STAGE2 gives as the words of the line.
BLOCK_TEXT = re.compile(
    r"(^|\.)(block_line_text|"
    r"(init_strategy_spec|init_strategy|restart)\.line_text)$")


def unquoted(v: str) -> str:
    out, i = [], 1
    while i < len(v) - 1:
        c = v[i]
        if c == "\\" and i + 2 < len(v):
            e = v[i + 1]
            out.append({"n": "\n", "t": "\t", "r": "\r"}.get(e, e))
            i += 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def pc_lines(fields: dict[str, str]) -> list[str]:
    """The prefixes of the PC lines of a description (LS[i])."""
    return [f"LS[{i}]" for i in range(int(fields.get("LS.size", "0")))]


def blueprint_default(key: str) -> list[str]:
    """The default of a key of the blueprint of the core
    (core/blueprint/blueprint_tadah.toml), through its INHERIT entries."""
    bp = tomllib.loads((HERE.parents[1] / "core" / "blueprint" /
                        "blueprint_tadah.toml").read_text(encoding="utf-8"))
    entry = bp["ALLOWED_KEYS"][key]
    while "default_value" not in entry:
        section, name = entry["INHERIT"][0].split(".", 1)
        entry = bp[section][name]
    return entry["default_value"]


def stage_defaults() -> dict[str, list[str]]:
    """Rule 6: the keys that the context of stage 1 holds at their default
    when no line gives them, each with that default: the settings that the
    completed block copies into it (context "copy" in
    mlip/blueprint/fitmode.toml), OUTFILE with the name of the strategy NFP
    in its default (pot_nfp.tadah), but ALPHA and BETA, read with FIT
    LAMBDA alone, and a key without a default (POSTERIOR), which the
    context holds only when a line gives it; the run settings of the loader, ESHIFT_ATOM and
    ESHIFT_DBATOM; and LSCALE, which tadah train gives the fit, at the
    default of --lscale."""
    reg = tomllib.loads((HERE.parents[1] / "mlip" / "blueprint" /
                         "fitmode.toml").read_text(encoding="utf-8"))
    out = {}
    for k in reg["key"]:
        copied = (k.get("context") == "copy" and "read_with" not in k
                  and "default" in k)
        if copied or k["name"] in ("ESHIFT_ATOM", "ESHIFT_DBATOM"):
            out[k["name"]] = [v.replace("{strategy}", "nfp")
                              for v in k["default"]]
    out["LSCALE"] = blueprint_default("lscale")
    return out


def context_values(v: str) -> list[str]:
    """The values of a context key of a description, ["a", "b"]."""
    return [unquoted('"' + x + '"')
            for x in re.findall(r'"((?:[^"\\]|\\.)*)"', v)]


def context_text(values: list[str]) -> str:
    return "[" + ", ".join(quoted(x) for x in values) + "]"


def written_indices(text: str) -> list[int]:
    """The indices of a FIX WEIGHTS line or a FIXINDEX value, "(1-3,5)"
    or "1-3,5": 1, 2, 3, 5."""
    out = []
    for part in text.strip("()").split(","):
        a, _, b = part.partition("-")
        out += list(range(int(a), int(b or a) + 1))
    return out


def rewrite_context(context: dict[str, list[str]], m: LineMap, config: str,
                    new_name: str, defaults: dict[str, list[str]]
                    ) -> dict[str, list[str]]:
    """Rule 6: the context of stage 1 from that of the training
    configuration."""
    out = dict(context)
    lines = m.written_words()
    fix = [w for w in lines if w[:2] == ["FIX", "WEIGHTS"]]
    for k, v in defaults.items():
        out.setdefault(k, v)
    if fix:
        # FIXINDEX is its indices one by one, and FIXWEIGHT its values as
        # the FIX WEIGHTS line of the configuration writes them, each the
        # number that the training configuration gives; the fit of a stage
        # with the line reads NORM, at its default without a line.
        (w,) = fix
        indices = [str(x) for item in context["FIXINDEX"]
                   for x in written_indices(item)]
        values = w[3:]
        if [str(x) for x in written_indices(w[2])] != indices or \
                [float(x) for x in values] != \
                [float(x) for x in context["FIXWEIGHT"]]:
            raise RuntimeError(f"the line {' '.join(w)} is not FIXINDEX "
                               f"{context['FIXINDEX']} with FIXWEIGHT "
                               f"{context['FIXWEIGHT']}")
        out["FIXINDEX"] = indices
        out["FIXWEIGHT"] = values
        out.setdefault("NORM", blueprint_default("NORM"))
    if any(w[:2] == ["FORM", "KERNEL"] for w in lines):
        # The kernel system reads no OALGO.
        out.pop("OALGO", None)
    if "@BLOCKS" in out:
        # A DESCRIPTOR block at its line of the configuration.
        blocks = []
        for item in out["@BLOCKS"]:
            name, file, line, text = item.split(":")
            n = m.number(int(line), config)
            blocks.append(f"{name}:{new_name.encode().hex()}:{n}:{text}")
        out["@BLOCKS"] = blocks
    return out


def rewrite_dump(dump: str, m: LineMap, old_name: str, new_name: str,
                 config: str, defaults: dict[str, list[str]],
                 losses: set[str]) -> str:
    f = fields_of(dump)
    value = {k: v for k, v in f if v is not None}
    new_number: dict[str, int] = {}
    # Rule 5: a PC line that took its loss function from a LOSS line above
    # it, not the last, which the writer gave the loss function as its own.
    own_loss = set()
    for p in pc_lines(value):
        n = m.number(int(value[p + ".line"]))
        old = words(unquoted(value[p + ".line_text"]))
        new = m.text(n).split()
        if new == old:
            continue
        added = [w for w in new if w not in old]
        if value[p + ".reads_default_loss"] != "true" or not added or \
                not set(added) <= losses:
            raise RuntimeError(f"{p}: the writer gave the line {added}, "
                               "which rule 5 does not rewrite")
        own_loss.add(p)
    context: dict[str, list[str]] = {}
    out = []
    for k, v in f:
        if v is None:
            out.append(k)
            continue
        p = last_part(k)
        if k.startswith("context["):
            context[k[len("context["):-1]] = context_values(v)
            continue
        if k == "context.size":
            continue
        if is_line_field(k) and re.fullmatch(r"[0-9]+", v):
            n = m.number(int(v))
            if k == "MAXTIME_line":          # rule 4
                n = 0
            new_number[k] = n
            v = str(n)
        elif line_field_of_text(k) and v.startswith('"'):
            for lf in line_field_of_text(k):
                if lf in new_number:
                    n = new_number[lf]
                    v = quoted(m.text(n, bool(BLOCK_TEXT.search(k))))
                    break
        elif v == quoted(old_name):           # rule 2
            v = quoted(new_name)
        if ".key_lines[" in k and p == "block" and v in (
                '"OPTIMIZER"', '"STRATEGY"', '"REFINE"'):   # rule 3
            v = '"SOLVER"'
        if ".chain[" in k and p == "key" and v == '"STRATEGY"':
            v = '"METHOD"'
        if p == "maxtime_source":
            mo = re.fullmatch(r'"[A-Z_]+ on line ([0-9]+)"', v)
            if mo:
                # The line of the script timeout, by its key in the
                # configuration (MAXTIME is PC_SCRIPT_TIMEOUT there).
                n = m.number(int(mo.group(1)))
                v = quoted(f"{m.written_words()[n - 1][0]} on line {n}")
        if p == "reads_default_loss" and k[:-len(".reads_default_loss")] \
                in own_loss:
            v = "false"
        out.append(f"{k} = {v}")
    if context:
        ctx = rewrite_context(context, m, config, new_name, defaults)
        # The context closes the description, before its last line break.
        tail = out[-1] if out and out[-1] == "" else None
        if tail is not None:
            out.pop()
        out.append(f"context.size = {len(ctx)}")
        for key in sorted(ctx):
            out.append(f"context[{key}] = {context_text(ctx[key])}")
        if tail is not None:
            out.append(tail)
    return "\n".join(out)


# The phases of the optimiser of a target file, and their names in a SOLVER
# block (rule 3).
PHASES = (("the STRATEGY-level optimiser", "the solver"),
          ("the PRESTAGE refinement", "the solver"),
          ("the PRESTAGE exploration (EXPLORE block)",
           "the exploration (EXPLORE block)"),
          ("each MULTISTART start", "each start of N_STARTS"),
          ("the MULTISTART search", "the starts of N_STARTS"))


def rewrite_printed(text: str, m: LineMap, old_name: str, new_name: str
                    ) -> str:
    def line(mo: re.Match) -> str:
        return f"{mo.group(1)}{m.number(int(mo.group(2)))}"
    text = re.sub(r"(\bline )([0-9]+)", line, text)
    text = text.replace(old_name, new_name)
    for old, new in PHASES:
        text = text.replace(old, new)
    return re.sub(r"\bthe (OPTIMIZER|STRATEGY) block\b", "the SOLVER block",
                  text)


# -------------------------------------------------------------- corpus ----

def read_corpus(corpus: pathlib.Path) -> list[dict]:
    doc = tomllib.loads((corpus / "corpus.toml").read_text(encoding="utf-8"))
    return doc.get("input", [])


def toml_string(s: str) -> str:
    out = ['"']
    for ch in s:
        o = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\t":
            out.append("\\t")
        elif o < 0x20 or o == 0x7f:
            out.append(f"\\u{o:04x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def toml_value(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, str):
        return toml_string(v)
    if isinstance(v, list):
        return "[" + ", ".join(toml_value(x) for x in v) + "]"
    if isinstance(v, dict):
        return "{ " + ", ".join(f"{toml_string(k)} = {toml_value(x)}"
                                for k, x in sorted(v.items())) + " }"
    raise TypeError(type(v))


def convert(corpus: pathlib.Path, writer: pathlib.Path, out: pathlib.Path,
            no_luksan: bool = False) -> tuple[list[str], list[str]]:
    """Writes the frozen corpus of nested fits of the corpus of the writer
    `corpus` into the empty directory `out`; the problems that stopped it,
    and the files of the inputs that a build without NLopt's Luksan solvers
    (no_luksan) refuses, which are not written."""
    overrides = registry_envs()
    defaults = stage_defaults()
    losses = loss_names()
    problems: list[str] = []
    refused: list[str] = []
    entries = []
    trees: set[str] = set()
    with tempfile.TemporaryDirectory() as tmp:
        for k, e in enumerate(read_corpus(corpus)):
            source = e["id"].split(":", 1)[0]
            if source in KEPT_SOURCES or not e["expected"].endswith(".dump"):
                continue
            try:
                written = write_input(e, corpus, writer,
                                      pathlib.Path(tmp) / str(k), overrides,
                                      no_luksan)
            except (RuntimeError, ValueError) as err:
                problems.append(str(err))
                continue
            stem = e["expected"][len("expected/"):-len(".dump")]
            new_name = written_name(e)
            entry = {"id": e["id"], "origin": e["origin"], "name": stem}
            if new_name != TEXT_NAME:
                entry["written_as"] = new_name
            if "tree" in e:
                entry["tree"] = e["tree"]
                trees.add(e["tree"])
            for key in ("cwd", "copies", "env"):
                if key in e:
                    entry[key] = e[key]
            if written is None:
                # Refused by a build without NLopt's Luksan solvers: its
                # entry as a build with them writes it, without its files.
                streams = [s for s in ("stdout", "stderr") if s in e]
                entry.update({s: True for s in streams})
                entry["files"] = {}
                refused += [f"configurations/{stem}.train",
                            f"expected/{stem}.dump",
                            *(f"expected/{stem}.{s}" for s in streams)]
                entries.append(entry)
                continue
            w, target, config = written
            m = LineMap(w, target)
            files = {f"configurations/{stem}.train": w.text}
            dump = (corpus / e["expected"]).read_text(encoding="utf-8")
            try:
                files[f"expected/{stem}.dump"] = rewrite_dump(
                    dump, m, target, new_name, config, defaults, losses)
                for stream in ("stdout", "stderr"):
                    if stream in e:
                        text = (corpus / e[stream]).read_text(
                            encoding="utf-8")
                        entry[stream] = True
                        files[f"expected/{stem}.{stream}"] = \
                            rewrite_printed(text, m, target, new_name)
            except RuntimeError as err:
                problems.append(f"{e['id']}: {err}")
                continue
            entry["files"] = files
            entries.append(entry)
    if problems:
        return problems, refused
    out.mkdir(parents=True, exist_ok=True)
    for t in sorted(trees):
        # Without the target files, which the configurations hold.
        shutil.copytree(corpus / t, out / t,
                        ignore=shutil.ignore_patterns("*.hpo"))
    lines = [HEADER]
    for e in entries:
        for rel, text in e.pop("files").items():
            p = out / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(text.encode("utf-8"))
        lines.append("[[input]]")
        for key in ("id", "origin", "name", "written_as", "tree", "cwd",
                    "copies", "env", "stdout", "stderr"):
            if key in e:
                lines.append(f"{key} = {toml_value(e[key])}")
        lines.append("")
    (out / "corpus.toml").write_text("\n".join(lines), encoding="utf-8")
    return [], refused


def all_files(root: pathlib.Path) -> dict[str, bytes]:
    return {p.relative_to(root).as_posix(): p.read_bytes()
            for p in sorted(root.rglob("*")) if p.is_file()}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("command", choices=("write", "check"))
    ap.add_argument("out", nargs="?", type=pathlib.Path)
    ap.add_argument("--writer", type=pathlib.Path, required=True)
    ap.add_argument("--corpus", type=pathlib.Path, default=DEFAULT_CORPUS)
    ap.add_argument("--frozen", type=pathlib.Path, default=DEFAULT_FROZEN)
    ap.add_argument("--no-luksan", action="store_true",
                    help="the build has no NLopt Luksan solvers (check)")
    a = ap.parse_args(argv)
    a.writer = a.writer.resolve()
    if a.command == "write":
        if a.out is None:
            ap.error("write needs the directory of the corpus")
        if a.no_luksan:
            ap.error("write takes no --no-luksan: the corpus is written in "
                     "a build with NLopt's Luksan solvers")
        if a.out.exists() and any(a.out.iterdir()) and \
                not (a.out / "corpus.toml").exists():
            print(f"{a.out}: a directory that is not empty and holds no "
                  "corpus.toml is not replaced")
            return 1
        with tempfile.TemporaryDirectory(dir=a.out.parent) as tmp:
            staged = pathlib.Path(tmp) / "corpus"
            problems, _ = convert(a.corpus, a.writer, staged)
            for p in problems:
                print(p)
            if problems:
                print(f"nested_fit_corpus.py: {len(problems)} problem(s); "
                      f"{a.out} is not written")
                return 1
            if a.out.exists():
                shutil.rmtree(a.out)
            shutil.move(str(staged), str(a.out))
        n = len(read_corpus(a.out))
        print(f"nested_fit_corpus.py: wrote {a.out}: {n} inputs")
        return 0
    if a.command == "check":
        with tempfile.TemporaryDirectory() as tmp:
            staged = pathlib.Path(tmp) / "corpus"
            problems, refused = convert(a.corpus, a.writer, staged,
                                        a.no_luksan)
            if not problems:
                if not (a.frozen / "corpus.toml").exists():
                    problems.append(f"{a.frozen}: no corpus.toml")
                else:
                    want, have = all_files(staged), all_files(a.frozen)
                    for rel in sorted(set(want) | set(have) | set(refused)):
                        if rel in refused:
                            if rel not in have:
                                problems.append(
                                    f"{rel}: not in the frozen corpus (an "
                                    "input that a build without NLopt's "
                                    "Luksan solvers refuses; a build with "
                                    "them writes it)")
                        elif rel not in have:
                            problems.append(f"{rel}: not in the frozen "
                                            "corpus")
                        elif rel not in want:
                            problems.append(f"{rel}: in the frozen corpus, "
                                            "not written by the conversion")
                        elif want[rel] != have[rel]:
                            problems.append(f"{rel}: differs from what the "
                                            "conversion writes")
        for p in problems:
            print(p)
        if problems:
            print(f"nested_fit_corpus.py: {len(problems)} problem(s); "
                  f"`nested_fit_corpus.py write {a.frozen} --writer "
                  "<tadah_write_fitmode>` writes the corpus again, and its "
                  "diff shows what changed")
            return 1
        n = sum(rel.endswith(".dump") for rel in refused)
        print(f"nested_fit_corpus.py: OK: {len(read_corpus(a.frozen))} "
              "inputs" + (f", {n} of them refused as a build without NLopt's "
                          "Luksan solvers refuses them (their files are not "
                          "compared)" if n else ""))
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main())
