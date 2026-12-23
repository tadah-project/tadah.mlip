#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Checks that the CTest entries of the Nested Fitting pages declare the CPUs
their runs use (CTest tadah_nfp_processors).

    check_nfp_processors.py --ctest <ctest> --build <build dir>
                            --manifest <docs/source/nfp/files/manifest.txt>

A nested fit that sets WORKERS 4 (or a ``tadah hpo`` target file that sets
THREADS 4) runs four evaluations at once. An entry tadah_nfp_<id> or
tadah_nfp_<id>_mkl_compatible that CTest registers with the default
PROCESSORS 1 lets ``ctest -j N`` start up to N such entries and use about
four times the CPUs it was given. This reads the entries from ``ctest
--show-only=json-v1`` in the build directory (which leaves PROCESSORS out
when it is 1) and the workers of each line from the files of the manifest
(check_nfp_run.py, manifest_workers()), and fails for every entry whose
PROCESSORS is not the largest WORKERS or THREADS of the configurations its
line runs (1 when none sets more), and for a line of the manifest that has
no entry. The entries of a build without MKL have no _mkl_compatible twin; a
test whose name is no id of the manifest (tadah_nfp_files_static) is left
alone.
"""
import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_nfp_run  # noqa: E402

PREFIX = 'tadah_nfp_'
TWIN = '_mkl_compatible'


def entries(ctest, build):
    '''{name: PROCESSORS} of the CTest entries tadah_nfp_<id> and
    tadah_nfp_<id>_mkl_compatible of the build *build*.'''
    proc = subprocess.run([ctest, '--show-only=json-v1', '-R', f'^{PREFIX}'],
                          cwd=build, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, encoding='utf-8')
    if proc.returncode != 0:
        raise SystemExit(f'FAIL: {ctest} --show-only=json-v1 failed (exit '
                         f'{proc.returncode}): {proc.stderr.strip()}')
    found = {}
    for test in json.loads(proc.stdout)['tests']:
        processors = 1
        for prop in test.get('properties', []):
            if prop['name'] == 'PROCESSORS':
                processors = prop['value']
        found[test['name']] = processors
    return found


def problems(found, workers):
    '''What differs between the PROCESSORS of the entries *found*
    ({name: PROCESSORS}) and the *workers* of the lines ({id: workers}).'''
    found_problems, seen = [], set()
    for name, processors in sorted(found.items()):
        rid = name[len(PREFIX):]
        if rid.endswith(TWIN) and rid not in workers:
            rid = rid[:-len(TWIN)]
        if rid not in workers:
            continue  # another test of the pages, such as tadah_nfp_files_static
        seen.add(rid)
        if processors != workers[rid]:
            found_problems.append(f'{name}: PROCESSORS {processors}, the '
                                  f'largest WORKERS or THREADS of its '
                                  f'configurations is {workers[rid]}')
    found_problems += [f'{PREFIX}{rid}: the line of the manifest has no '
                       'CTest entry' for rid in workers if rid not in seen]
    return found_problems


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--ctest', required=True)
    ap.add_argument('--build', required=True)
    ap.add_argument('--manifest', required=True)
    args = ap.parse_args(argv)
    try:
        workers = check_nfp_run.manifest_workers(args.manifest)
    except (check_nfp_run.ManifestError, check_nfp_run.RunError) as err:
        print(f'FAIL: {err}')
        return 1
    found = entries(args.ctest, args.build)
    if not found:
        print(f'FAIL: ctest lists no entry {PREFIX}* in {args.build}')
        return 1
    bad = problems(found, workers)
    for line in bad:
        print(f'FAIL: {line}')
    if bad:
        return 1
    many = sorted(rid for rid, n in workers.items() if n > 1)
    print(f'PASS: {len(found)} entries; PROCESSORS above 1 for '
          f'{", ".join(f"{r} ({workers[r]})" for r in many) or "none"}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
