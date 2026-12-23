#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A value check fails, and names the file, when tadah predict leaves a
file unwritten, and still prints the files that were written.

    check_missing_file.py --legacy <check_legacy_potential_values.py>
                          --legacy-reference <dir> --quickstart-check
                          <check_quickstart_values.py> --quickstart <dir>
                          --quickstart-reference <dir> --libc <name>
                          --workdir <scratch>

Each check is run, with the reference set of --libc, with --tadah a
stand-in program, written to the scratch directory, that exits 0 having
written energy.pred alone. The legacy check (under --forces) must exit 1, name forces.pred and stress.pred as not
written, and print the energy.pred written; the quickstart check must exit
1, name forces.pred as not written, and print the energy.pred written.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ENERGY = "Index    True Energy    Pred Energy\n    0    0.0    1.0\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--legacy", required=True, type=Path)
    ap.add_argument("--legacy-reference", required=True, type=Path)
    ap.add_argument("--quickstart-check", required=True, type=Path)
    ap.add_argument("--quickstart", required=True, type=Path)
    ap.add_argument("--quickstart-reference", required=True, type=Path)
    ap.add_argument("--libc", required=True)
    ap.add_argument("--workdir", required=True, type=Path)
    args = ap.parse_args()

    shutil.rmtree(args.workdir, ignore_errors=True)
    args.workdir.mkdir(parents=True)
    stand_in = args.workdir / "tadah"
    stand_in.write_text(
        f"#!{sys.executable}\n"
        "from pathlib import Path\n"
        f"Path('energy.pred').write_text({ENERGY!r})\n")
    stand_in.chmod(0o755)
    printed = "=== energy.pred\n" + ENERGY

    runs = {
        "legacy": ([sys.executable, str(args.legacy), "--tadah", str(stand_in),
                    "--potential", str(args.workdir / "pot.tadah"),
                    "--dataset", str(args.workdir / "db"),
                    "--reference", str(args.legacy_reference),
                    "--libc", args.libc,
                    "--workdir", str(args.workdir / "legacy"), "--forces"],
                   ["forces.pred: not written", "stress.pred: not written"]),
        "quickstart": ([sys.executable, str(args.quickstart_check),
                        "--tadah", str(stand_in),
                        "--quickstart", str(args.quickstart),
                        "--reference", str(args.quickstart_reference),
                        "--libc", args.libc,
                        "--workdir", str(args.workdir / "quickstart")],
                       ["forces.pred: not written"]),
    }
    failures = []
    for name, (command, missing) in runs.items():
        r = subprocess.run(command, capture_output=True, text=True,
                           timeout=300)
        lacks = [m for m in missing + [printed] if m not in r.stdout]
        if r.returncode != 1 or lacks:
            failures.append(f"the {name} check exited with {r.returncode}; "
                            f"its output lacks {lacks}:\n{r.stdout}{r.stderr}")
    if failures:
        print("FAIL:\n" + "\n".join(failures))
        return 1
    shutil.rmtree(args.workdir, ignore_errors=True)
    print("both checks name the files that were not written and print "
          "energy.pred")
    return 0


if __name__ == "__main__":
    sys.exit(main())
