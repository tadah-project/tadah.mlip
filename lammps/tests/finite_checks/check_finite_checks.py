#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No source compiled into the pair style tests a value with std::isnan,
std::isinf or std::isfinite.

    check_finite_checks.py <source directory>
    check_finite_checks.py --self-test <scratch directory>

The pair style tadah is compiled with the options of the LAMMPS build it is
part of. Under -ffast-math (GCC, Clang) or a fast floating-point model (the
default of some compilers) the compiler may assume that no value is NaN or
infinite and replace those three functions by a constant: a check written
with them then lets a NaN through. The sources compiled into the pair style
test the bits instead, with tadah::core::is_finite (tadah/core/finite.h).

The sources compiled into the pair style are PAIR_STYLE below: the pair
style itself (lammps/ML-TADAH) and the members of the static libraries of
core, models, md and lammps that the linker takes into an lmp with ML-TADAH.
They were read from the map of that link ("Archive member included to
satisfy reference by file" in the output of -Wl,-Map=<file>); the source
that core generates from a template is listed as the template. NOT_LINKED
lists the other sources of those libraries: the linker does not take them
into the pair style. Every source of the libraries (<module>/src/*.cpp, as
their build files collect them, and lammps/ML-TADAH/*.cpp) is in exactly
one of the two lists, so a source added to a library fails the check until
it is placed in one; a listed source that does not exist fails as well.

Checked: each source of PAIR_STYLE and every header it includes, directly
or through other headers, that lies in core, models, md or lammps (an
include is looked up beside the including file, then under the include and
src directories of those four and lammps/ML-TADAH; code of others, under
an external/ directory, is not followed). Outside comments, string and
character literals, the names isnan, isinf and isfinite are reported as
``<file>:<line>: <name>`` and the exit status is 1.

--self-test writes a small tree with uses of each kind, reported and not,
and fails unless exactly the planted ones are reported.
"""

import os
import re
import shutil
import sys

MODULES = ["core", "models", "md", "lammps"]

PAIR_STYLE = [
    "lammps/ML-TADAH/pair_tadah.cpp",
    "lammps/src/d2_tabulated.cpp",
    "lammps/src/dimer_fused_model.cpp",
    "lammps/src/dm_tabulated.cpp",
    "lammps/src/dimer_model.cpp",
    "lammps/src/lammps_tadah.cpp",
    "lammps/src/molecular_pair.cpp",
    "lammps/src/radial_table.cpp",
    "md/src/m_md_all.cpp",
    "md/src/m_md_base.cpp",
    "core/src/aed_type.cpp",
    "core/src/aeds_type.cpp",
    "core/src/blueprint_parser.cpp",
    "core/blueprint/embed/blueprint_tadah.cpp.in",
    "core/src/blueprint_validator.cpp",
    "core/src/config_lines.cpp",
    "core/src/config_tree.cpp",
    "core/src/context.cpp",
    "core/src/core_user_config_parser.cpp",
    "core/src/deprecations.cpp",
    "core/src/element.cpp",
    "core/src/fd_type.cpp",
    "core/src/key_notice.cpp",
    "core/src/logger.cpp",
    "core/src/normaliser_core.cpp",
    "core/src/number_format.cpp",
    "core/src/periodic_table.cpp",
    "core/src/potential_format.cpp",
    "core/src/retired_keys.cpp",
    "core/src/utils.cpp",
    "models/src/bf_base.cpp",
    "models/src/bf_expand.cpp",
    "models/src/bf_linear.cpp",
    "models/src/bf_polynomial2.cpp",
    "models/src/cutoffs.cpp",
    "models/src/d2_all.cpp",
    "models/src/d2_base.cpp",
    "models/src/d2_bessel.cpp",
    "models/src/d2_blip.cpp",
    "models/src/d2_blip5.cpp",
    "models/src/d2_bp.cpp",
    "models/src/d2_dummy.cpp",
    "models/src/d2_eam.cpp",
    "models/src/d2_knot5.cpp",
    "models/src/d2_lj.cpp",
    "models/src/d2_mie.cpp",
    "models/src/d2_mjoin.cpp",
    "models/src/d2_poly4.cpp",
    "models/src/d2_zbl.cpp",
    "models/src/d_base.cpp",
    "models/src/d_mjoin.cpp",
    "models/src/density_reach.cpp",
    "models/src/descriptor_text.cpp",
    "models/src/dimer_element_pairs.cpp",
    "models/src/dm_all.cpp",
    "models/src/dm_base.cpp",
    "models/src/dm_blip.cpp",
    "models/src/dm_dummy.cpp",
    "models/src/dm_ead.cpp",
    "models/src/dm_eam.cpp",
    "models/src/dm_embed.cpp",
    "models/src/dm_func.cpp",
    "models/src/dm_mjoin.cpp",
    "models/src/dm_ream.cpp",
    "models/src/eam_placeholder.cpp",
    "models/src/eam_setfl_cutoff.cpp",
    "models/src/eam_setfl_io.cpp",
    "models/src/embed_kernel.cpp",
    "models/src/embed_spec.cpp",
    "models/src/embf0.cpp",
    "models/src/f_all.cpp",
    "models/src/fixed_baseline.cpp",
    "models/src/function_base.cpp",
    "models/src/inert_keys.cpp",
    "models/src/kern_base.cpp",
    "models/src/kern_linear.cpp",
    "models/src/kern_lq.cpp",
    "models/src/kern_polynomial.cpp",
    "models/src/kern_quadratic.cpp",
    "models/src/kern_rbf.cpp",
    "models/src/kern_sigmoid.cpp",
    "models/src/line_pairs.cpp",
    "models/src/pot_curve_edit.cpp",
    "models/src/ream_density.cpp",
    "models/src/rhoform.cpp",
    "models/src/warn_once.cpp",
    "models/src/weights_fit.cpp",
]

NOT_LINKED = [
    "core/src/checkpoint.cpp",
    "core/src/checkpoint_manager.cpp",
    "core/src/iworkspace_manager.cpp",
    "core/src/lapack.cpp",
    "core/src/maths.cpp",
    "core/src/signal_handler.cpp",
    "models/src/atom_element_pairs.cpp",
    "models/src/below_c3.cpp",
    "models/src/dm_mEAD.cpp",
    "models/src/eam_expand.cpp",
    "models/src/eam_form.cpp",
    "models/src/eam_setfl_write.cpp",
    "models/src/embed_edit.cpp",
    "models/src/imodels_workspace_manager.cpp",
    "models/src/m_train.cpp",
    "models/src/models_workspace_manager.cpp",
    "models/src/ols.cpp",
    "models/src/ols_workspace.cpp",
    "models/src/svd_workspace.cpp",
]

# A raw string, a comment, a string or a character literal.
TOKEN = re.compile(
    r'R"([^()\\\s]{0,16})\(.*?\)\1"|//[^\n]*|/\*.*?\*/'
    r'|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"\n]+)[>"]', re.M)
NAME = re.compile(r"\b(isnan|isinf|isfinite)\b")


def blank(text, keep_strings):
    """`text` with each comment (and, unless `keep_strings`, each string and
    character literal) replaced by its line breaks."""
    def sub(match):
        token = match.group(0)
        if keep_strings and not (token.startswith("//") or token.startswith("/*")):
            return token
        return " " + "\n" * token.count("\n")
    return TOKEN.sub(sub, text)


def include_directories(root):
    """The directories of the repository an include is looked up under."""
    found = []
    for module in MODULES:
        found += [os.path.join(root, module, "include"),
                  os.path.join(root, module, "src")]
    found.append(os.path.join(root, "lammps", "ML-TADAH"))
    return [d for d in found if os.path.isdir(d)]


def followed(path, root):
    """True for a file of core, models, md or lammps outside external/."""
    parts = os.path.relpath(path, root).split(os.sep)
    return parts[0] in MODULES and "external" not in parts


def library_sources(root):
    """Every source the libraries and the pair style compile."""
    found = []
    for module in MODULES:
        folder = os.path.join(root, module, "src")
        if os.path.isdir(folder):
            found += ["%s/src/%s" % (module, n) for n in os.listdir(folder)
                      if n.endswith(".cpp")]
    folder = os.path.join(root, "lammps", "ML-TADAH")
    if os.path.isdir(folder):
        found += ["lammps/ML-TADAH/" + n for n in os.listdir(folder)
                  if n.endswith(".cpp")]
    return sorted(found)


def check(root, pair_style, not_linked):
    """(problems, files checked) of the tree at `root`."""
    problems = []
    listed = pair_style + not_linked
    for rel in sorted(set(r for r in listed if listed.count(r) > 1)):
        problems.append("%s: listed twice" % rel)
    for rel in library_sources(root):
        if rel not in listed:
            problems.append("%s: a source of the libraries in neither "
                            "PAIR_STYLE nor NOT_LINKED" % rel)
    for rel in listed:
        if not os.path.isfile(os.path.join(root, rel)):
            problems.append("%s: listed, but not in the repository" % rel)

    roots = include_directories(root)
    todo = [os.path.join(root, rel) for rel in pair_style
            if os.path.isfile(os.path.join(root, rel))]
    seen = set()
    while todo:
        path = os.path.normpath(todo.pop())
        if path in seen:
            continue
        seen.add(path)
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        code = blank(text, keep_strings=False)
        for match in NAME.finditer(code):
            line = code.count("\n", 0, match.start()) + 1
            problems.append("%s:%d: %s" % (os.path.relpath(path, root), line,
                                           match.group(1)))
        for match in INCLUDE.finditer(blank(text, keep_strings=True)):
            quote, header = match.group(1), match.group(2).strip()
            places = [os.path.dirname(path)] if quote == '"' else []
            for place in places + roots:
                candidate = os.path.normpath(os.path.join(place, header))
                if os.path.isfile(candidate):
                    if followed(candidate, root):
                        todo.append(candidate)
                    break
    return problems, len(seen)


# The self-test's tree: path -> content, its lists, and EXPECTED: the
# problems it must report, up to the second ": ".
TREE = {
    "core/include/tadah/core/a.h":
        "#pragma once\n#include <cmath>\n"
        "inline bool f(double x) { return std::isfinite(x); }\n",
    "core/include/tadah/core/b.h": "// std::isnan(x) in a comment\n"
                                   'const char *s = "isinf";\n',
    "core/include/tadah/core/unused.h": "bool g(double x) { return isnan(x); }\n",
    "core/src/a.cpp": '#include "tadah/core/a.h"\n#include <tadah/core/b.h>\n'
                      "#include <boost/x.hpp>\nbool is_finite(double);\n"
                      "/* isinf */ bool h(double x) {\n"
                      "  return !std::isinf(x); }\n",
    "core/src/spare.cpp": "bool k(double x) { return std::isnan(x); }\n",
    "core/external/boost/boost/x.hpp": "bool m(double x) { return isnan(x); }\n",
    "models/src/m.cpp": '#include "local.h"\n',
    "models/src/local.h": "\n\nusing std::isnan;\n",
    "models/src/new.cpp": "",
    "lammps/ML-TADAH/p.cpp": "#include <tadah/core/a.h>\n#include \"pair.h\"\n",
    "lammps/ML-TADAH/pair.h": "#include <tadah/core/b.h>\n",
}
SELF_PAIR_STYLE = ["lammps/ML-TADAH/p.cpp", "core/src/a.cpp", "models/src/m.cpp",
                   "md/src/gone.cpp"]
SELF_NOT_LINKED = ["core/src/spare.cpp", "core/src/a.cpp"]
EXPECTED = [
    "core/src/a.cpp: listed twice",
    "models/src/new.cpp: a source of the libraries in neither PAIR_STYLE nor NOT_LINKED",
    "md/src/gone.cpp: listed, but not in the repository",
    "core/include/tadah/core/a.h:3: isfinite",
    "core/src/a.cpp:6: isinf",
    "models/src/local.h:3: isnan",
]


def self_test(scratch):
    tree = os.path.join(os.path.abspath(scratch), "tree")
    shutil.rmtree(tree, ignore_errors=True)
    for rel, content in TREE.items():
        path = os.path.join(tree, *rel.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(content)
    problems, n_files = check(tree, SELF_PAIR_STYLE, SELF_NOT_LINKED)
    for p in problems:
        print(p)
    reported = [": ".join(p.split(": ")[:2]) for p in problems]
    if sorted(reported) != sorted(EXPECTED) or n_files != 7:
        print("FAIL: the self-test expects 7 files checked (%d were) and "
              "exactly:" % n_files)
        for e in EXPECTED:
            print("  " + e)
        return 1
    print("self-test: the %d planted problems are reported, and no other"
          % len(EXPECTED))
    return 0


def main():
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "--self-test":
        return self_test(args[1])
    if len(args) != 1 or args[0].startswith("-"):
        raise SystemExit("usage: check_finite_checks.py <source directory> | "
                         "--self-test <scratch directory>")
    root = os.path.abspath(args[0])
    problems, n_files = check(root, PAIR_STYLE, NOT_LINKED)
    for p in problems:
        print(p)
    if problems:
        print("FAIL: %d problem(s) in the sources compiled into the pair "
              "style; a check for a value that is not finite uses "
              "tadah::core::is_finite (tadah/core/finite.h)" % len(problems))
        return 1
    print("checked %d sources and %d headers compiled into the pair style: "
          "none uses isnan, isinf or isfinite"
          % (len(PAIR_STYLE), n_files - len(PAIR_STYLE)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
