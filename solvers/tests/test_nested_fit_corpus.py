#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Tests of the rules of nested_fit_corpus.py that stop the script: what no
rule rewrites is refused, not written as a guess.

  - a line of the target file that the writer's map does not hold (rule 1);
  - a PC line to which the writer added a word that is no loss function
    (rule 5);
  - a FIX WEIGHTS line whose indices or values are not today's FIXINDEX and
    FIXWEIGHT (rule 6);

and, for each, the same input with what the rule reads is rewritten.
Before the fix: fails, the line becomes line 0, the PC line reads its loss
as its own, and FIXINDEX and FIXWEIGHT are those of the written line.

And `check` of a build without NLopt's Luksan solvers (--no-luksan), on a
corpus of two inputs, one with ALGO LD_LBFGS and one with ALGO LD_MMA,
written by a stand-in writer that writes each target file as it is, and
checked with one that refuses the first as such a build does: the check
passes with the refusal and the files of the refused input in the frozen
corpus, and fails when the writer writes that input, when it refuses it
with another message, when a file of it is missing from the frozen corpus
and, without the option, on the refusal; the other input is compared as
before, and `write` refuses the option. Before the fix: fails, the script
takes no option --no-luksan and every refusal is a problem.
"""

import contextlib
import io
import pathlib
import stat
import sys
import tempfile
import textwrap
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import nested_fit_corpus as nfc  # noqa: E402

TARGET = "target.hpo"
CONFIG = "training.train"
PC = "PC_LAMMPS --script a.in --varloss E 1 1"


def written(lines, origins):
    """A written configuration of `lines`, line n from `origins[n]`."""
    return nfc.Written("".join(ln + "\n" for ln in lines),
                       [list(o) for o in origins])


def dump(line, text, fixindex=None, fixweight=None):
    """A description of one PC line at `line`, with `text`, and a context
    with FIXINDEX and FIXWEIGHT when given."""
    out = ["target_file = \"target.hpo\"", "globalLoss.type = L2",
           "LS.size = 1", f"LS[0].line = {line}",
           f"LS[0].line_text = {nfc.quoted(text)}",
           "LS[0].reads_default_loss = true"]
    context = {}
    if fixindex is not None:
        context["FIXINDEX"] = fixindex
        context["FIXWEIGHT"] = fixweight
    out.append(f"context.size = {len(context)}")
    for k in sorted(context):
        out.append(f"context[{k}] = {nfc.context_text(context[k])}")
    return "\n".join(out) + "\n"


def rewrite(w, d):
    return nfc.rewrite_dump(d, nfc.LineMap(w, TARGET), TARGET,
                            "target.train", CONFIG, {}, {"L1", "L2"})


class Refusals(unittest.TestCase):
    def test_a_line_the_map_does_not_hold(self):
        w = written(["FITMODE", "    " + PC], [[], [(TARGET, 3, 3)]])
        self.assertIn('LS[0].line = 2', rewrite(w, dump(3, PC)))
        with self.assertRaisesRegex(RuntimeError, "line 4 of target.hpo "
                                    "gives no line of the configuration"):
            rewrite(w, dump(4, PC))

    def test_a_word_of_a_pc_line_that_is_no_loss_function(self):
        for added, refused in (("L1", False), ("--failscore 5", True)):
            with self.subTest(added):
                w = written(["    " + PC + " " + added], [[(TARGET, 1, 1)]])
                if refused:
                    with self.assertRaisesRegex(RuntimeError, "rule 5"):
                        rewrite(w, dump(1, PC))
                else:
                    self.assertIn("LS[0].reads_default_loss = false",
                                  rewrite(w, dump(1, PC)))

    def test_a_fix_weights_line_of_other_indices_or_values(self):
        cases = (("FIX WEIGHTS (1-2) 0.5 1e-07", False),
                 ("FIX WEIGHTS (1,3) 0.5 1e-07", True),
                 ("FIX WEIGHTS (1-2) 0.5 2e-07", True))
        for line, refused in cases:
            with self.subTest(line):
                w = written(["    " + PC, "        " + line],
                            [[(TARGET, 1, 1)], [(CONFIG, 1, 1)]])
                d = dump(1, PC, ["1-2"], ["0.5", "9.99999999999999955e-08"])
                if refused:
                    with self.assertRaisesRegex(RuntimeError, "is not "
                                                "FIXINDEX"):
                        rewrite(w, d)
                else:
                    out = rewrite(w, d)
                    self.assertIn('context[FIXINDEX] = ["1", "2"]', out)
                    self.assertIn('context[FIXWEIGHT] = ["0.5", "1e-07"]',
                                  out)


# What a build without NLopt's Luksan solvers says of NLOPT:LD_LBFGS
# (optimizer_caps.cpp), at its ALGO line.
LUKSAN_REFUSAL = (
    "the STRATEGY-level optimiser: NLOPT:LD_LBFGS: NLopt's Luksan solvers, "
    "which run LD_LBFGS, LD_VAR1, LD_VAR2 and the four LD_TNEWTON forms, "
    "are not in this build: it was configured with NLOPT_LUKSAN=OFF. The "
    "recommended replacements are NLOPT:LD_MMA and DLIB:BFGS, "
    "gradient-based local algorithms too")

# A stand-in for tadah_write_fitmode: the target file as the configuration,
# each line from the same line; REFUSE, when set, is what it prints for a
# target file with an ALGO line of LUKSAN (all: every target file).
WRITER = """\
import sys
REFUSE, LUKSAN = {refuse!r}, {luksan!r}
_, map_file, config, out, target = sys.argv[1:]
text = open(target, encoding="utf-8").read()
algos = [ln.split()[1] for ln in text.splitlines() if ln.startswith("ALGO")]
if REFUSE and (LUKSAN == "all" or LUKSAN in algos):
    print(target + ":4: " + REFUSE, file=sys.stderr)
    sys.exit(1)
open(out, "w", encoding="utf-8").write(text)
with open(map_file, "w", encoding="utf-8") as f:
    for n in range(1, len(text.splitlines()) + 1):
        f.write(f"{{n}}\\t{{target}}\\t{{n}}\\t{{n}}\\n")
"""

CORPUS = {
    "corpus.toml": """\
        [[input]]
        id = "registry:A:0"
        origin = "the input with a Luksan solver"
        target = "targets/lbfgs.hpo"
        config = "configs/default.tadah"
        expected = "expected/lbfgs.dump"
        stdout = "expected/lbfgs.stdout"

        [[input]]
        id = "registry:B:0"
        origin = "the input without one"
        target = "targets/mma.hpo"
        config = "configs/default.tadah"
        expected = "expected/mma.dump"
        """,
    "configs/default.tadah": "MODEL M_BLIP BF_Linear\n",
    "targets/lbfgs.hpo": "OPTIMIZER\nSTRATEGY\nLIB NLOPT\nALGO LD_LBFGS\n"
                         "ENDSTRATEGY\nENDOPTIMIZER\n",
    "targets/mma.hpo": "OPTIMIZER\nSTRATEGY\nLIB NLOPT\nALGO LD_MMA\n"
                       "ENDSTRATEGY\nENDOPTIMIZER\n",
    "expected/lbfgs.dump": 'target_file = "target.hpo"\n',
    "expected/lbfgs.stdout": "read to line 6\n",
    "expected/mma.dump": 'target_file = "target.hpo"\n',
}


class WithoutLuksan(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = pathlib.Path(self.tmp.name)
        self.corpus = root / "corpus"
        for rel, text in CORPUS.items():
            (self.corpus / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.corpus / rel).write_text(textwrap.dedent(text),
                                           encoding="utf-8")
        self.writers = {}
        for name, refuse, luksan in (
                ("with", None, None),
                ("without", LUKSAN_REFUSAL, "LD_LBFGS"),
                ("other", "the STRATEGY-level optimiser: unknown LIB", "all")):
            w = root / f"writer_{name}"
            w.write_text(f"#!{sys.executable}\n" +
                         WRITER.format(refuse=refuse, luksan=luksan),
                         encoding="utf-8")
            w.chmod(w.stat().st_mode | stat.S_IXUSR)
            self.writers[name] = w
        self.frozen = root / "frozen"
        code, out = self.run_script("write", "with", str(self.frozen))
        self.assertEqual(code, 0, out)

    def tearDown(self):
        self.tmp.cleanup()

    def run_script(self, command, writer, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = nfc.main([command, *args, "--writer",
                             str(self.writers[writer]), "--corpus",
                             str(self.corpus)] +
                            (["--frozen", str(self.frozen)]
                             if command == "check" else []))
        return code, out.getvalue()

    def test_the_corpus_of_a_build_with_the_solvers(self):
        self.assertEqual(sorted(p.relative_to(self.frozen).as_posix()
                                for p in self.frozen.rglob("*")
                                if p.is_file()),
                         ["configurations/lbfgs.train",
                          "configurations/mma.train", "corpus.toml",
                          "expected/lbfgs.dump", "expected/lbfgs.stdout",
                          "expected/mma.dump"])
        self.assertEqual(self.run_script("check", "with")[0], 0)
        code, out = self.run_script("check", "without")
        self.assertEqual(code, 1)
        self.assertIn("registry:A:0: the writer refused it: ", out)

    def test_the_refusal_of_a_build_without_them(self):
        code, out = self.run_script("check", "without", "--no-luksan")
        self.assertEqual(code, 0, out)
        self.assertIn("OK: 2 inputs, 1 of them refused", out)

    def test_a_luksan_input_written_or_refused_otherwise(self):
        code, out = self.run_script("check", "with", "--no-luksan")
        self.assertEqual(code, 1)
        self.assertIn("registry:A:0: its target file names an NLopt "
                      "algorithm that runs a Luksan solver", out)
        self.assertNotIn("registry:B:0", out)
        code, out = self.run_script("check", "other", "--no-luksan")
        self.assertEqual(code, 1)
        self.assertIn("registry:A:0: the writer refused it: ", out)
        self.assertIn("registry:B:0: the writer refused it: ", out)

    def test_the_files_of_the_refused_input_and_of_the_other(self):
        (self.frozen / "expected" / "lbfgs.stdout").unlink()
        with open(self.frozen / "expected" / "mma.dump", "a",
                  encoding="utf-8") as f:
            f.write("x = 1\n")
        code, out = self.run_script("check", "without", "--no-luksan")
        self.assertEqual(code, 1)
        self.assertIn("expected/lbfgs.stdout: not in the frozen corpus (an "
                      "input that a build without NLopt's Luksan solvers "
                      "refuses", out)
        self.assertIn("expected/mma.dump: differs from what the conversion "
                      "writes", out)
        self.assertNotIn("lbfgs.dump", out)

    def test_write_takes_no_option(self):
        with contextlib.redirect_stderr(io.StringIO()) as err, \
                self.assertRaises(SystemExit):
            self.run_script("write", "without", str(self.frozen),
                            "--no-luksan")
        self.assertIn("write takes no --no-luksan", err.getvalue())


if __name__ == "__main__":
    unittest.main()
