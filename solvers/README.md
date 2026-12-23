# solvers

Nested Fitting: the iterative solvers and the loss terms of `STAGE2`, which
`tadah train` runs for a `FITMODE` block with `STRATEGY NFP`. Each candidate
of the stage is trained by `STAGE1` and scored against validation data and,
optionally, against properties computed with LAMMPS or by `tadah` itself. The
[Nested Fitting chapter](https://tadah.readthedocs.io/latest/nfp/overview.html) of the documentation describes
its use.

`solvers` is a module of the [Tadah! repository](../README.md), built unless the
configure step is given `-DTADAH_ENABLE_SOLVERS=OFF`. The
[installation guide](https://tadah.readthedocs.io/latest/installation.html) describes the build, and
[blueprint/README.md](blueprint/README.md) the registry of its keys.
