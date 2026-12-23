#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Runs a line of the manifest with nfp_docs/check_nfp_run.py, and keeps the
files of each of its searches that check_write_nested.py compares.

    keep_nfp_run.py <the arguments of a run of check_nfp_run.py>

The test tadah_nfp_<id> runs check_nfp_run.py so. The run and its checks
are those of check_nfp_run.py; the copy of the files of each search that it
makes before the next command runs, <workdir>/snap/<n>, also holds those of
check_write_nested.COMPARED that it does not read (stage2_stats.tadah and
stage2_best_stats.tadah). <workdir>/kept.txt (check_write_nested.PASSED) is
removed before the run starts and written when check_nfp_run.py returns:
"id <id>", "run <the run of the tests, check_write_nested.run_of_tests()>",
"exit <its status>" and, for a status other than 0, "reason <the last line
of its output that starts with FAIL: or manifest error:>". A run that is
killed leaves none. The exit status is that of check_nfp_run.py.
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_write_nested  # noqa: E402
from check_write_nested import check_nfp_run  # noqa: E402

REASONS = ('FAIL:', 'manifest error:')


class Tee:
    '''A stream that writes to *stream* and keeps the last line that starts
    with one of REASONS.'''

    def __init__(self, stream):
        self.stream, self.line, self.reason = stream, '', None

    def write(self, text):
        self.stream.write(text)
        self.line += text
        *done, self.line = self.line.split('\n')
        for line in done:
            if line.startswith(REASONS):
                self.reason = line
        return len(text)

    def flush(self):
        self.stream.flush()


def main(argv=None):
    argv = sys.argv[1:] if argv is None else list(argv)
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument('--id', required=True)
    ap.add_argument('--workdir', required=True)
    known, _ = ap.parse_known_args(argv)
    passed = os.path.join(os.path.abspath(known.workdir),
                          check_write_nested.PASSED)
    if os.path.exists(passed):
        os.remove(passed)
    snapshot = check_nfp_run.SNAPSHOT
    check_nfp_run.SNAPSHOT = snapshot + tuple(
        n for n in check_write_nested.COMPARED if n not in snapshot)
    out, err = Tee(sys.stdout), Tee(sys.stderr)
    saved = sys.stdout, sys.stderr
    sys.stdout, sys.stderr = out, err
    try:
        status = check_nfp_run.main(argv)
    finally:
        sys.stdout, sys.stderr = saved
    os.makedirs(os.path.dirname(passed), exist_ok=True)
    with open(passed, 'w', encoding='utf-8') as fh:
        fh.write(f'id {known.id}\nrun {check_write_nested.run_of_tests()}\n'
                 f'exit {status}\n')
        reason = err.reason or out.reason
        if status != 0:
            fh.write(f'reason {reason or "none written"}\n')
    return status


if __name__ == '__main__':
    sys.exit(main())
