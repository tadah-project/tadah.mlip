#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No message of the nested-fit module, and no text that `tadah explain`
prints for its keys, uses a retired term; no message of the other
modules names tadah hpo, the word hpo, its target file or a search
parameter or an optimiser.

    check_message_terms.py --source DIR [--git GIT]
    check_message_terms.py --self-test

One command trains every potential, `tadah train`, and its messages name
what a training configuration holds: a FITMODE block, its stages, the
solver of a stage (its SOLVER block, the algorithm LIB:ALGO), the
parameters a stage fits or fixes and the bounds of a fitted value. The
terms of the command and of the files it replaced are retired (TERMS, in
any letter case but OPTIMIZER, the name of a retired block, which its
refusals name): `tadah hpo`, the target file and --hpotarget, the
validation configuration and --validation, HPO, and search parameter,
search space, search (a run of the solver, not the local search or the
line search inside it), box, optimiser and top-level key. So are the keys
that a FITMODE block names otherwise, as a key is written: OPTIM (the FIT
line), OPTIM_SCALE (SCALE), OALGO (the algorithm of stage 1),
GRAD_STRATEGY (GRADIENT), THREADS (WORKERS) and LOG_HP (LOG_ABOVE); a
message takes the key of its block from the flag of the path.

A message is a string literal of the C++ sources of the module (SCOPE,
without the headers generated from its registry, *_gen.h), with the
literals next to it joined, that holds a space: a key, a file name or an
id is one word. Comments and #include lines are no messages. The texts
that `tadah explain` prints for the keys and blocks of FITMODE, those of
the module among them, are read alike: they are the literals of the file
that the registry of FITMODE and that of the module generate
(mlip/src/fitmode_texts_gen.cpp, in SCOPE).

The other modules (WIDE_SCOPE: mlip, core, models and the program) are
read for the terms of the retired command alone (FIVE): tadah hpo,
--hpotarget and HPOTARGET, the target file, the word hpo, a search
parameter and an optimiser for a solver, and so are the headers that the
registry of the module generates, whose messages no page needs to
print. The texts that keep one say why (EXEMPT): the refusal of an
HPOTARGET line beside a FITMODE block, the refusal of tadah
hpo in a build without the module, the header that a nested fit of an earlier release
wrote into a potential, and the registry texts that only a file without a
FITMODE block meets.

The internal errors of the code name its classes, functions and files by
the names the code has: a message that names one by its earlier name
(NAMES: the host class, the setup function and the registry file of the
module before it was renamed) is refused in every module read, as a term.
The configure messages (every mode of message()) of the module's CMake files (CMAKE_SCOPE:
solvers/CMakeLists.txt, its cmake directory and the Doxygen input of the
build) name the module as its CMake name does and so are read for FIVE
alone, which holds the word hpo; the refusals of the retired command that
EXEMPT keeps are exempt there too.

The module still runs a stage that a program gives it without a FITMODE
block, the retired path: its messages name the files and the keys of that
path, and are not read. The code says which they are, by the flags it
has for the path: `fitmode` (the run input of a FITMODE block) and
`solver_block` (the stage names its solver in a SOLVER block):
- the third operand of `FLAG ? a : b`;
- the statement of `if (!FLAG)`, the `else` of `if (FLAG)`, and the rest
  of the block after an `if (FLAG)` whose statement ends in a return, a
  throw, a break or a continue;
- the functions and the files that only the retired path calls
  (RETIRED_CODE), with the reason for each.

Before the change: fails, 353 terms in the messages of 38 files: the
target file, a search parameter, the search space, an OPTIM box, an
optimiser and a search, the warnings that name `tadah hpo`, and the keys
OPTIM, OPTIM_SCALE, OALGO, GRAD_STRATEGY, THREADS and LOG_HP in texts that
a SOLVER block reaches. Before the texts of `tadah explain` were
reworded: fails, 196 terms in them (the optimiser, the STRATEGY-level
optimiser, the OPTIM box, the search parameters, THREADS, GRAD_STRATEGY,
the target file and the validation configuration). Before the other
modules were read: fails, 6 terms in 3 of their files (the optimiser of
`tadah hpo` that `tadah explain RANDOM` names, the comment that
`tadah analysis suggest_bounds` writes and the target file of a refusal
of the reader of FIT lines).
"""
import argparse
import os
import re
import subprocess
import sys

# The directories and the files whose C++ sources are read, relative to
# DIR: those of the module, and the texts of FITMODE that tadah explain
# prints, which the registries generate.
SCOPE = ("solvers/src", "solvers/include", "mlip/src/fitmode_texts_gen.cpp")
# The other modules and the program, read for FIVE alone; a path of SCOPE
# is read as SCOPE says. The headers that the registry of the module
# generates (REGISTRY_TEXTS) are read for FIVE too: their messages are
# those of the registry, which no page needs to print.
WIDE_SCOPE = ("mlip/src", "mlip/include", "core/src", "core/include",
              "models/src", "models/include", "src")
REGISTRY_TEXTS = ("solvers/include",)
SOURCE_SUFFIXES = (".cpp", ".h", ".hpp")
# The CMake files whose configure messages are read for FIVE alone:
# those of the module and the build support that names it.
CMAKE_SCOPE = ("solvers/CMakeLists.txt", "solvers/cmake",
               "cmake/doxygen_input.cmake")
CMAKE_SUFFIXES = ("CMakeLists.txt", ".cmake")
GENERATED = re.compile(r"_gen\.h$")

# The names that the code had before the module was renamed, which an
# internal error must not use: the host class, the function that checks
# the setup and the registry file of the parameters.
# (Written in pieces: no word of this file bears the earlier name.)
_OLD = "hp" + "o"
NAMES = (r"\b" + _OLD.upper() + r"_Host\b|\bvalidate_" + _OLD + r"_setup\b|\b"
         + _OLD + r"target_params\b")

# The retired terms: any letter case, but OPTIMIZER, the retired block;
# the retired keys as a key is written, a word of its own (OPTIM is not
# OPTIMIZER, OPTIM_SCALE or OPTIM_INIT; THREADS is not "threads"), but in
# KEY[n], the label of a fitted value that the tables and the journal
# print and a program reads by name (OALGO[2], the RANK_TOL of stage 1).
TERMS = re.compile(
    r"(?i:\btadah\s+hpo\b|--hpotarget\b|\bhpotarget\b|\btarget\s+files?\b"
    r"|\bvalidation\s+configurations?\b|--validation\b|\bhpo\b"
    r"|\bsearch\s+parameters?\b|\bsearch\s+spaces?\b"
    r"|(?<!local )(?<!line )(?<!line-)\bsearch(?:es|ed|ing)?\b"
    r"|\bbox(?:es)?\b|\boptimisers?\b|\btop-level\s+keys?\b)"
    r"|\b[Oo]ptimizers?\b|" + NAMES +
    r"|\b(?:OPTIM|OPTIM_SCALE|OALGO|GRAD_STRATEGY|THREADS|LOG_HP)\b(?!\[)")

# The terms of the retired command and its file, which no message of
# another module uses: tadah hpo, --hpotarget and HPOTARGET, the target
# file, the word hpo, a search parameter and an optimiser (in any letter
# case, but the block OPTIMIZER).
FIVE = re.compile(
    r"(?i:\btadah\s+hpo\b|--hpotarget\b|\bhpotarget\b|\btarget\s+files?\b"
    r"|\bhpo\b|\bsearch\s+parameters?\b|\boptimisers?\b)"
    r"|\b[Oo]ptimizers?\b|" + NAMES)

# The texts of WIDE_SCOPE that keep a term of FIVE, by file: (the terms,
# the text in full or None for any text, why).
EXEMPT = {
    # tadah train refuses an HPOTARGET line beside a FITMODE block by its
    # name, with the lines that replace it.
    "mlip/src/fitmode_run.cpp": [
        (r"hpotarget", r"HPOTARGET is retired\. Replaced by:")],
    # A build without the module refuses the retired command by its name.
    "src/tadah_cli.cpp": [(r"tadah hpo", r"tadah hpo")],
    # The header that a nested fit of an earlier release wrote into the
    # training record of a potential, which an upgrade looks for.
    "mlip/src/potential_upgrade.cpp": [(r"tadah hpo", r"Tadah HPO")],
    # The texts of the registry that only a file without a FITMODE block
    # meets (a FITMODE block refuses the same lines with texts of its
    # own): the target file that cannot be opened, the OPTIMIZER block and
    # its rules, and the hints of the names it refuses as removed.
    "solvers/include/tadah/solvers/nfptarget_registry_gen.h": [
        (r"target file|--hpotarget",
         r"the target file \{file\} \(--hpotarget\) cannot be opened"),
        (r"optimiser", r"OPTIMIZER block given more than once .*"),
        (r"target file|optimiser", r"the target file has no OPTIMIZER block: .*"),
        (r"target file", r"\{name\} block given beside the \{open\} block .*"
         r"a target file holds an OPTIMIZER block or a SOLVER block, not both"),
        (r"optimiser", r"replaced by STRATEGY TYPE PRESTAGE: .*"),
        (r"search parameters", r"the values of the training configuration "
         r"for the search parameters are a starting point only when the "
         r"INIT block has a `METHOD CONFIG` line\."),
    ],
}

# The flags of the path: a choice on one of them says which text is the
# retired path's.
FLAGS = ("fitmode", "solver_block")

# The code that only the retired path runs, by file: None for the whole
# file, else the functions it defines there.
RETIRED_CODE = {
    # What a check without a FITMODE block prints: nfp_run writes it
    # only when the run has no FITMODE block (tadah train --dry-run
    # prints the notes of the start report).
    "solvers/src/check_summary.cpp": None,
    # Where the line of a retired environment variable stands in a stage
    # that a program gave without a FITMODE block; fitmode_place says
    # where it stands in a FITMODE block.
    "solvers/src/retired_environment.cpp": ("target_place",),
    # The reader of a validation configuration: the run reads one only
    # without a FITMODE block, and the writer of a configuration reads the
    # one of an earlier release to write its DATA block.
    "solvers/include/tadah/solvers/nfp_host_impl.hpp": ("validation_block",),
    # The checks of the value of --validation and of the datasets of the
    # validation configuration it names, for the same two readers.
    "solvers/src/startup_validation.cpp": (
        "validation_config_file", "require_distinct_validation_datasets"),
    # The refusals of the lines that a FITMODE block retires: each names
    # the retired line the configuration holds, and what replaces it.
    "solvers/src/fitmode_entries.cpp": ("explore_threads", "retired_names"),
}

_SKIP_DIR = re.compile(r"^(\.git|_deps|build.*|cmake-build-.*)$")
_OPERATORS = ("::", "->", "&&", "||", "==", "!=", "<=", ">=", "<<", ">>")
_ESCAPES = {"n": " ", "t": " ", "r": " "}


def tokens(text):
    """The tokens of C++ source TEXT: (kind, value, line, pieces), kind
    'str' (adjacent literals joined; pieces: (offset, line) of each),
    'id', 'num' or 'op'. Comments, character literals and #include lines
    give none."""
    out = []
    i, n, line = 0, len(text), 1
    at_line_start = True
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
            at_line_start = True
            continue
        if c in " \t\r\f\v":
            i += 1
            continue
        if at_line_start and c == "#":
            # A directive: an #include names a file, no message.
            end = text.find("\n", i)
            end = n if end < 0 else end
            if re.match(r"#\s*include\b", text[i:end]):
                i = end
                continue
        at_line_start = False
        if text.startswith("//", i):
            end = text.find("\n", i)
            i = n if end < 0 else end
            continue
        if text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            line += text.count("\n", i, end)
            i = end
            continue
        raw = re.match(r'(?:u8|u|U|L)?R"([^(\s]*)\(', text[i:])
        plain = re.match(r'(?:u8|u|U|L)?"', text[i:])
        if raw or plain:
            if raw:
                close = ")" + raw.group(1) + '"'
                end = text.find(close, i + raw.end())
                end = n if end < 0 else end
                value = text[i + raw.end():end]
                stop = end + len(close)
            else:
                j = i + plain.end()
                buf = []
                while j < n and text[j] != '"':
                    if text[j] == "\\" and j + 1 < n:
                        buf.append(_ESCAPES.get(text[j + 1], text[j + 1]))
                        j += 2
                        continue
                    buf.append(text[j])
                    j += 1
                value = "".join(buf)
                stop = j + 1
            if out and out[-1][0] == "str" and out[-1][4] == "adjacent":
                kind, joined, first, pieces, _ = out.pop()
                pieces = pieces + [(len(joined), line)]
                out.append(("str", joined + value, first, pieces, ""))
            else:
                out.append(("str", value, line, [(0, line)], ""))
            line += text.count("\n", i, stop)
            i = stop
            # The next literal joins this one when only space lies between.
            k = i
            while k < n and text[k] in " \t\r\n\f\v":
                k += 1
            if k < n and re.match(r'(?:u8|u|U|L)?R?"', text[k:]):
                out[-1] = out[-1][:4] + ("adjacent",)
            continue
        if c == "'":
            if i > 0 and (text[i - 1].isalnum() or text[i - 1] == "_"):
                i += 1  # a digit separator, 1'000
                continue
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            i = j + 1
            continue
        word = re.match(r"[A-Za-z_]\w*", text[i:])
        if word:
            out.append(("id", word.group(0), line, None, ""))
            i += word.end()
            continue
        number = re.match(r"\d[\w.']*", text[i:])
        if number:
            out.append(("num", number.group(0), line, None, ""))
            i += number.end()
            continue
        op = next((o for o in _OPERATORS if text.startswith(o, i)), c)
        out.append(("op", op, line, None, ""))
        i += len(op)
    return out


_OPEN = {"(": ")", "[": "]", "{": "}"}
_CLOSE = (")", "]", "}")


def matching(toks, i):
    """The index of the bracket that closes the one at I."""
    depth = 0
    for j in range(i, len(toks)):
        if toks[j][0] != "op":
            continue
        if toks[j][1] in _OPEN:
            depth += 1
        elif toks[j][1] in _CLOSE:
            depth -= 1
            if depth == 0:
                return j
    return len(toks) - 1


def third_operand(toks, q):
    """The range [start, end) of the third operand of the conditional
    whose '?' is at Q."""
    depth = nest = 0
    j = q + 1
    while j < len(toks):
        kind, value = toks[j][0], toks[j][1]
        if kind == "op" and value in _OPEN:
            j = matching(toks, j) + 1
            continue
        if kind == "op" and value in _CLOSE + (";", ","):
            return None
        if kind == "op" and value == "?":
            nest += 1
        elif kind == "op" and value == ":":
            if nest == 0:
                break
            nest -= 1
        j += 1
    start = j + 1
    j = start
    while j < len(toks):
        kind, value = toks[j][0], toks[j][1]
        if kind == "op" and value in _OPEN:
            j = matching(toks, j) + 1
            continue
        if kind == "op" and value in _CLOSE + (";", ","):
            break
        if kind == "op" and value == "?":
            depth += 1
        elif kind == "op" and value == ":":
            if depth == 0:
                break
            depth -= 1
        j += 1
    return start, j


def statement(toks, i):
    """The index past the statement that starts at I."""
    if i >= len(toks):
        return i
    if toks[i][:2] == ("op", "{"):
        return matching(toks, i) + 1
    if toks[i][:2] == ("id", "if"):
        j = matching(toks, i + 1) + 1
        j = statement(toks, j)
        if j < len(toks) and toks[j][:2] == ("id", "else"):
            j = statement(toks, j + 1)
        return j
    if toks[i][0] == "id" and toks[i][1] in ("for", "while", "switch") \
            and i + 1 < len(toks) and toks[i + 1][:2] == ("op", "("):
        return statement(toks, matching(toks, i + 1) + 1)
    if toks[i][:2] == ("id", "do"):
        j = statement(toks, i + 1)          # the body, then while (...);
        return statement(toks, j)
    if toks[i][:2] == ("id", "try"):
        j = statement(toks, i + 1)
        while j + 1 < len(toks) and toks[j][:2] == ("id", "catch"):
            j = statement(toks, matching(toks, j + 1) + 1)
        return j
    while i < len(toks):
        kind, value = toks[i][0], toks[i][1]
        if kind == "op" and value in _OPEN:
            i = matching(toks, i) + 1
            continue
        if kind == "op" and value == ";":
            return i + 1
        i += 1
    return i


def ends_in_a_jump(toks, start, end):
    """Whether the statement toks[start:end] ends in a return, a throw, a
    break or a continue: nothing after it in its block runs."""
    if toks[start][:2] == ("op", "{"):
        last, i = None, start + 1
        while i < end - 1:
            last, i = i, statement(toks, i)
        start = last
        if start is None:
            return False
    return toks[start][0] == "id" and \
        toks[start][1] in ("return", "throw", "break", "continue")


def block_end(toks, i):
    """The index of the '}' that closes the block holding token I."""
    depth = 0
    while i < len(toks):
        if toks[i][0] == "op" and toks[i][1] in _OPEN:
            depth += 1
        elif toks[i][0] == "op" and toks[i][1] in _CLOSE:
            if depth == 0:
                return i
            depth -= 1
        i += 1
    return i


def flag_condition(toks, start, end):
    """For the condition toks[start:end] of an if: True when it is a flag,
    False when it is the negation of one, None otherwise."""
    cond = [t[1] for t in toks[start:end]]
    negated = bool(cond) and cond[0] == "!"
    if negated:
        cond = cond[1:]
    if not cond or cond[-1] not in FLAGS:
        return None
    for k, value in enumerate(cond):
        if k % 2 == 0 and not re.match(r"[A-Za-z_]\w*$", value):
            return None
        if k % 2 == 1 and value not in (".", "->"):
            return None
    return not negated


def retired(toks, functions):
    """The indices of the tokens that only the retired path reaches."""
    out = set()
    for q, tok in enumerate(toks):
        if tok[:2] == ("op", "?") and q > 0 and toks[q - 1][0] == "id" \
                and toks[q - 1][1] in FLAGS:
            span = third_operand(toks, q)
            if span:
                out.update(range(*span))
        if tok[:2] == ("id", "if") and q + 1 < len(toks) \
                and toks[q + 1][:2] == ("op", "("):
            close = matching(toks, q + 1)
            flag = flag_condition(toks, q + 2, close)
            if flag is None:
                continue
            body_end = statement(toks, close + 1)
            if flag is False:
                out.update(range(close + 1, body_end))
            elif body_end < len(toks) and \
                    toks[body_end][:2] == ("id", "else"):
                out.update(range(body_end, statement(toks, body_end + 1)))
            elif ends_in_a_jump(toks, close + 1, body_end):
                out.update(range(body_end, block_end(toks, body_end)))
        if tok[0] == "id" and tok[1] in functions and q + 1 < len(toks) \
                and toks[q + 1][:2] == ("op", "("):
            j = matching(toks, q + 1) + 1
            while j < len(toks) and toks[j][0] == "id" and \
                    toks[j][1] in ("const", "noexcept", "override"):
                j += 1
            if j < len(toks) and toks[j][:2] == ("op", "{"):
                out.update(range(j, matching(toks, j) + 1))
    return out


def exempt(term, text, rules):
    """Whether RULES (EXEMPT of a file) let the message TEXT keep TERM."""
    return any(re.fullmatch(terms, " ".join(term.split()), re.I) and
               (whole is None or re.fullmatch(whole, text.strip()))
               for terms, whole in rules)


def violations(text, label, functions=(), terms=TERMS, rules=()):
    """The retired terms (TERMS, or FIVE) in the messages of TEXT, as
    lines, but those that RULES let a message keep."""
    toks = tokens(text)
    skip = retired(toks, functions)
    found = []
    for k, tok in enumerate(toks):
        if tok[0] != "str" or k in skip or not re.search(r"\s", tok[1]):
            continue
        for match in terms.finditer(tok[1]):
            if exempt(match.group(0), tok[1], rules):
                continue
            line = tok[2]
            for offset, piece_line in tok[3]:
                if offset <= match.start():
                    line = piece_line
            found.append('%s:%d: retired term "%s" in "%s"' % (
                label, line, " ".join(match.group(0).split()),
                tok[1].strip()[:120]))
    return found


def cmake_messages(text):
    """The messages of CMake TEXT: (line, words) of each message(MODE
    ...) call, the words of its quoted strings joined, ${...} references
    removed, comments no messages."""
    text = re.sub(r"(?m)^(\s*)#.*$", r"\1", text)
    out = []
    for m in re.finditer(r"\bmessage\s*\(\s*(?:STATUS|NOTICE|WARNING|AUTHOR_WARNING|SEND_ERROR|FATAL_ERROR|DEPRECATION|VERBOSE|DEBUG|TRACE|CHECK_\w+)\b", text):
        i, depth, quoted = m.end(), 1, False
        while i < len(text) and depth:
            c = text[i]
            if c == "\\" and quoted:
                i += 2
                continue
            if c == '"':
                quoted = not quoted
            elif not quoted and c == "(":
                depth += 1
            elif not quoted and c == ")":
                depth -= 1
            i += 1
        body = text[m.end():i - 1]
        strings = re.findall(r'"((?:[^"\\]|\\.)*)"', body, re.DOTALL)
        words = " ".join(re.sub(r"\$\{[^}]*\}", "", s) for s in strings)
        out.append((text.count("\n", 0, m.start()) + 1,
                    " ".join(words.split())))
    return out


def cmake_violations(text, label, rules=()):
    """The terms of FIVE in the messages of CMake TEXT, as lines, but
    those that RULES let a message keep."""
    found = []
    for line, words in cmake_messages(text):
        for match in FIVE.finditer(words):
            if exempt(match.group(0), words, rules):
                continue
            found.append('%s:%d: retired term "%s" in "%s"' % (
                label, line, " ".join(match.group(0).split()), words[:120]))
    return found


def self_test():
    """The rule on sources that use a retired term and on sources that do
    not; each case gives exactly its lines."""
    old = _OLD
    cases = [
        # Each term, in any case, and the line of each piece.
        ('throw std::runtime_error("the target file has no OPTIM box; "\n'
         '    "a Search Parameter " + x + " leaves the search space");\n'
         'w("the search ends; " "it searched");\n',
         [(1, "target file"), (1, "OPTIM"), (1, "box"),
          (2, "Search Parameter"), (2, "search space"), (3, "search"),
          (3, "searched")]),
        # The retired keys, as a key is written, and words that hold one.
        ('w("OPTIM_SCALE NONE, OALGO 3, GRAD_STRATEGY HYBRID");\n'
         'w("THREADS 4 and LOG_HP 10, " + n + " OPTIM lines");\n'
         'w("OPTIMIZER, OPTIM_INIT, optim, threads, THREADS_X, a FIT line");\n'
         'w("the label OALGO[2] of a fitted value");\n',
         [(1, "OPTIM_SCALE"), (1, "OALGO"), (1, "GRAD_STRATEGY"),
          (2, "THREADS"), (2, "LOG_HP"), (2, "OPTIM")]),
        ('log("tadah ' + old + ': the optimiser of " + n + " searches");\n'
         'w("--' + old + 'target and --validation, two optimisers");\n'
         'w("the validation configuration and a top-level key");\n'
         'w("an Optimizer, the ' + old.upper() + ' run, two boxes");\n',
         [(1, "tadah " + old), (1, "optimiser"), (1, "searches"),
          (2, "--" + old + "target"),
          (2, "--validation"), (2, "optimisers"),
          (3, "validation configuration"), (3, "top-level key"),
          (4, "Optimizer"), (4, old.upper()), (4, "boxes")]),
        # No message: one word, a comment, an #include, a character, the
        # name of the retired block.
        ('#include "' + old + 'target_parser.h"\n'
         '// the target file of an optimiser\n'
         '/* a search space */ ctx.get("' + old.upper() + 'TARGET");\n'
         'char q = \'"\'; f("optimiser_name");\n'
         'r("the OPTIMIZER block is retired; the bounds of FIT");\n'
         'r("the solver, the training data, a box_origin");\n'
         'r("a local search, its line search, a line-search method");\n',
         []),
        # The retired path, by its flags.
        ('a = s.solver_block ? "the solver" : "the STRATEGY-level '
         'optimiser";\n'
         'b = fitmode ? "tadah train" : "tadah ' + old + '";\n'
         'c = x ? (s.solver_block ? "FIT" : "the OPTIM box") : "a box";\n'
         'd = f(sp.solver_block ? "the bounds" : "OPTIM box", "box two");\n',
         [(3, "box"), (4, "box")]),
        ('if (!fitmode) { w("the target file"); }\n'
         'if (fitmode) w("the stage"); else w("tadah ' + old + ' --check");\n'
         'if (trg.solver_block) {\n  w("SOLVER");\n} else if (n) {\n'
         '  w("the OPTIM box");\n} else {\n  w("an optimiser");\n}\n'
         'w("an optimiser of both");\n'
         'if (fitmode && n) w("the target file");\n'
         'void f() {\n  if (n) {\n    if (fitmode) { w("a"); return; }\n'
         '    w("the target file");\n  }\n  w("a box");\n'
         '  if (s.solver_block) throw E("x");\n  w("an optimiser");\n}\n'
         'void g() {\n  if (fitmode) { w("a"); }\n  w("a box");\n}\n'
         'void h() {\n  if (fitmode) {\n    for (int i : v)\n'
         '      for (int j : v) { w("a"); }\n    throw E("b");\n  }\n'
         '  w("the OPTIM line");\n  while (n) { w("a box"); }\n}\n',
         [(10, "optimiser"), (11, "target file"), (17, "box"),
          (23, "box")]),
        # The names the code had before the module was renamed, in the
        # messages that name a class, a function or a file; the names it
        # has now, a header key of a potential and a one-word name are not.
        ('throw E("' + old.upper() + '_Host: a host built for the checks");\n'
         'w("(validate_' + old + '_setup and the rules refuse it)");\n'
         'w("has no entry (' + old + 'target_params.toml)");\n'
         'w("NFP_Host: a host; validate_nfp_setup; nfptarget_params.toml");\n'
         'w("' + old.upper() + '_Hosted ' + old + 'target_params_x");\n'
         'f("' + old.upper() + '_Host");\n',
         [(1, old.upper() + "_Host"), (2, "validate_" + old + "_setup"),
          (3, old + "target_params")]),
        # A function of the retired path, by its name; a call or another
        # function is read.
        ('std::string target_place(const T& t) {\n'
         '  return "the line in the target file"; }\n'
         'std::string other() { return target_place(t) + " in a box"; }\n',
         [(3, "box")]),
    ]
    # The five terms of another module, and the texts that keep one.
    wide = [
        ('w("tadah ' + old + ' --check and its target file, a box");\n'
         'w("an Optimizer, the optimisers, a search parameter, OALGO 3");\n'
         'w("--' + old + 'target names it; ' + old.upper() + 'TARGET too");\n'
         'w("the solver, the OPTIM line, a search");\n',
         [(1, "tadah " + old), (1, "target file"), (2, "Optimizer"),
          (2, "optimisers"), (2, "search parameter"),
          (3, "--" + old + "target"), (3, old.upper() + "TARGET")]),
        ('w("tadah ' + old + '"); w("the target file of check_bounds");\n'
         'w("tadah ' + old + ' is retired");\n',
         [(2, "tadah " + old)]),
        ('w("RCUT cannot be optimised by ' + old.upper() + '"); '
         'w("derived by train, predict and ' + old + '");\n'
         'w("the library entry ' + old + '_run"); w("' + old + '");\n',
         [(1, old.upper()), (1, old)]),
        ('w("the tadah-' + old + ' command, an ' + old.upper() + '-driven fit");\n'
         'w("tadah train/' + old + ' derive it, ' + old.upper() + '/NFP");\n',
         [(1, old), (1, old.upper()), (2, old), (2, old.upper())]),
    ]
    rules = [(r"target files?", None), (r"tadah hpo", r"tadah hpo")]
    # The status lines of CMake files: the word hpo in a message(STATUS),
    # whatever its quotes and lines; no other kind of message, no comment,
    # no word that holds the letters; the refusals that RULES keep.
    cmake = [
        ('message(STATUS "Tadah.' + old.upper() + ' version: ${V}")\n'
         '# message(STATUS "' + old + ' in a comment")\n'
         'message(STATUS "the API "\n'
         '               "(so ' + old.upper() + ' is out)")\n'
         'message(FATAL_ERROR "the module ' + old.upper() + ' is built")\n'
         'message(STATUS "Tadah.SOLVERS version: ${V}; ' + old + '_x")\n'
         'message(STATUS "tadah ' + old + ' is refused")\n',
         [(1, old.upper()), (3, old.upper()), (5, old.upper())]),
    ]
    for number, (text, expected) in enumerate(cmake, 1):
        got = [(int(v.split(":")[1]), v.split('"')[1])
               for v in cmake_violations(text, "case",
                                         [(r"tadah hpo", r"tadah hpo is refused")])]
        if got != expected:
            print("check_message_terms.py: self-test of the CMake status "
                  "lines, case %d gives %r, not %r" % (number, got, expected))
            return False
    good = True
    for number, (text, expected) in enumerate(wide, len(cases) + 1):
        got = [(int(v.split(":")[1]), v.split('"')[1])
               for v in violations(text, "case", (), FIVE,
                                   rules if number > len(cases) + 1 else ())]
        if got != expected:
            print("check_message_terms.py: self-test case %d gives %r, "
                  "not %r" % (number, got, expected))
            good = False
    for number, (text, expected) in enumerate(cases, 1):
        got = [(int(v.split(":")[1]), v.split('"')[1])
               for v in violations(text, "case", ("target_place",))]
        if got != expected:
            print("check_message_terms.py: self-test case %d gives %r, "
                  "not %r" % (number, got, expected))
            good = False
    return good


def files_of(root, git, scopes=SCOPE, generated=False,
             suffixes=SOURCE_SUFFIXES):
    """The paths, relative to ROOT, of the C++ sources of SCOPES: those
    generated from a registry (GENERATED) alone when GENERATED is true,
    the others when it is false."""
    names = None
    if git:
        top = subprocess.run([git, "-C", root, "rev-parse", "--show-toplevel"],
                             capture_output=True, text=True)
        if (top.returncode == 0 and os.path.realpath(top.stdout.strip())
                == os.path.realpath(root)):
            out = subprocess.run(
                [git, "-c", "core.quotepath=off", "-C", root, "ls-files",
                 "-z", "--cached", "--others", "--exclude-standard", "--"]
                + list(scopes), capture_output=True, check=True)
            names = sorted(set(p.decode("utf-8", "replace")
                               for p in out.stdout.split(b"\0") if p))
    if names is None:
        names = []
        for scope in scopes:
            if os.path.isfile(os.path.join(root, scope)):
                names.append(scope)
                continue
            for here, dirs, files in os.walk(os.path.join(root, scope)):
                dirs[:] = sorted(d for d in dirs if not _SKIP_DIR.match(d))
                names += [os.path.relpath(os.path.join(here, f), root)
                          .replace(os.sep, "/") for f in files]
    return sorted(p for p in names if p.endswith(suffixes)
                  and bool(GENERATED.search(p)) == generated)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--source")
    parser.add_argument("--git", default="")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if not self_test():
        return 1
    if args.self_test:
        print("the rule reads each case as it should")
        return 0
    if not args.source:
        parser.error("--source DIR is required")
    root = os.path.abspath(args.source)
    for table, name in ((RETIRED_CODE, "RETIRED_CODE"), (EXEMPT, "EXEMPT")):
        for path in table:
            if not os.path.isfile(os.path.join(root, path)):
                print("%s: no such file; its entry in %s goes" % (path, name))
                return 1
    found = []
    paths = files_of(root, args.git)
    module = set(paths)
    wide = [p for p in files_of(root, args.git, WIDE_SCOPE)
            if p not in module]
    wide += files_of(root, args.git, REGISTRY_TEXTS, generated=True)
    for path in paths + wide:
        functions = RETIRED_CODE.get(path, ())
        if path in RETIRED_CODE and functions is None:
            continue
        with open(os.path.join(root, path), encoding="utf-8",
                  errors="replace") as f:
            text = f.read()
        for name in functions:
            if not re.search(r"\b%s\s*\(" % name, text):
                print("%s: defines no %s; its entry in RETIRED_CODE goes"
                      % (path, name))
                return 1
        if path in module:
            found += violations(text, path, functions)
        else:
            found += violations(text, path, functions, FIVE,
                                EXEMPT.get(path, ()))
    cmake = files_of(root, args.git, CMAKE_SCOPE, suffixes=CMAKE_SUFFIXES)
    for path in cmake:
        with open(os.path.join(root, path), encoding="utf-8",
                  errors="replace") as f:
            found += cmake_violations(f.read(), path, EXEMPT.get(path, ()))
    for line in found:
        print(line)
    if found:
        print("%d retired term(s) in the messages of %d files read"
              % (len(found), len(paths) + len(wide) + len(cmake)))
        return 1
    print("no retired term in the messages of %d files" %
          (len(paths) + len(wide) + len(cmake)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
