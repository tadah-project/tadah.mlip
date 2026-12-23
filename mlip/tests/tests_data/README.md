# Test data of the reader tests

The directories below hold fixtures of the dataset and structure readers.
Files written by the project, and fixtures reduced from program output, state
nothing further. The files of other parties are listed here with their origin
and terms. Reader tests that iterate a directory read every file in it, so the
descriptions live in this file and not inside the directories.

## `valid_outcars/`

`OUTCAR_1` and `OUTCAR_2` are output of VASP runs on bcc Ta (PAW_PBE `Ta_pv`).
Tests of the readers refer to lines of these files by number, so the files keep
their line count. The two lines of the pseudopotential header that carry the
VASP licence terms are blank. The remaining output lines are numerical results
and parameters of the calculations.

## `valid_castep_castep/`

`Mn.castep`, `md_no_stress.castep` and `combined.castep` are output of CASTEP
runs. The program prints, at the start of each run, a banner that states "Distributed
under license from Cambridge Enterprise for academic use only". The banner is
kept as the program wrote it. The files serve as input of the `.castep` reader
tests only. The other files of the directory are CASTEP output without that banner.

## `aflow/`

`Ta1_ICSD_76152_aflux.json` and `Ta1_ICSD_76152_aflowlib.json` are the answers
that the AFLOW web service gave for the entry `Ta1_ICSD_76152` (AUID
`aflow:06436b96b885f76d`), saved on 2026-10-06 from
`https://aflow.org/API/aflux/` and
`http://aflowlib.duke.edu/AFLOWDATA/ICSD_WEB/BCC/Ta1_ICSD_76152/aflowlib.json`.
No licence text accompanies the answers; they are used only to test the
reader and the provider against the shape that the service returns.
