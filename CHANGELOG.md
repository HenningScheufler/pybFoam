# Changelog

## [0.8.3]

* fix `Time(argList([...]))`: the `Time` now keeps its `argList` alive. A
  temporary `argList` was destroyed right after the constructor, which finalized
  MPI in a `-parallel` run (the next reduction aborted) and deleted the file
  handler with the file watches of `runTimeModifiable`
* breaking: `selectTimes(time, args)` takes the `argList` instead of a list of
  strings, from which it built a second `argList` with the same side effects.
  Pass the one `time` was built from
* `argList` accepts the time options `-time`, `-latestTime`, `-constant` and
  `-noZero`, which `selectTimes` follows; they exited the process as invalid
* stubs: `vector`, `tensor` and `symmTensor` no longer claim to accept a
  `Sequence[float]`, which always raised `TypeError`; pass a tuple
* stubs: `fvc.laplacian` has 16 overloads instead of 56, with `X | tmp_X`
  arguments; mypy 2.5 reported the 56 as too many to check

## [0.8.1]

* add `write_precision(digits)`, a context manager that sets the digits OpenFOAM
  writes numbers with and restores the old value: `with write_precision(16):
  d.write(path)`. Without it OpenFOAM writes 6 digits until a `Time` reads
  `writePrecision` from a `controlDict`
* compile the modules with the build type's `-O3`: nanobind added `-Os`, so
  OpenFOAM templates instantiated in pybFoam (e.g. explicit `fvc` operators)
  ran slower than in OpenFOAM itself
* stubs: type checkers now find the types of `pybFoam.multiphase`

## [0.8.0]

* add `dictionary.entryType(key)`: the kind of an entry from its tokens,
  `"dict"`, `"label"`, `"scalar"`, `"bool"`, `"word"`, `"string"` or `"list"`
  (several tokens, e.g. `Gauss linear` or `(0 0 1)`); Switch words such as
  `yes` are `"word"`
* add `dictionary.isPattern(key)`: whether the entry that `key` reads (as
  `found` and `get` do) has a regex key such as `"(U|k|epsilon)"`
* add `dictionary.keys()`: the stored keys in order, a `str` for a literal key
  and a `Pattern` for a regex key, so `d.set(key, ...)` writes the same kind back
* `get[T]`, `getOrDefault[T]` and the `get_*` readers raise `TypeError` for an
  entry of the wrong type instead of exiting the process with a FatalIOError;
  `get[str]` on a sub-dictionary and `subDict` on a stream entry raise
  `TypeError`, and `subDict` on a missing key raises `KeyError`
* add `Pattern`, a regex key written quoted in a dictionary file:
  `d.set(Pattern("(U|k)"), 0.7)` writes `"(U|k)" 0.7;`. `set`, `add`,
  `subDictOrAdd`, `subDict`, `found`, `isDict`, `entryType`, `isPattern`,
  `remove`, `get[T]` and `getOrDefault[T]` take a `Pattern` key and address that
  regex entry itself; a str key is a plain word, looked up as OpenFOAM does
  (literal, then regex keys)
* writes are literal: `set`, `add`, `subDictOrAdd` and `remove` with a str key
  address only the literal entry spelled so. `set("k", dictionary())` no longer
  clears a matching `"(U|k)"` block, and `subDictOrAdd("k")` adds a literal `k`
  instead of returning the `"(U|k)"` block. A dictionary holds one entry per
  spelling, so `set`, `add` and `subDictOrAdd` raise `ValueError` for a str key
  that spells a regex entry (`"U.*"` next to `Pattern("U.*")`), and
  `remove("U.*")` leaves that entry and returns `False`
* `set`, `add` and `subDictOrAdd` raise `ValueError` for a str key that a
  dictionary file would not read back as one word: `"(U|k)"` (use
  `Pattern("(U|k)")`), `"a b"`, `"1"` or `""`; keys such as `div(phi,U)` and
  `interpolate((1|A(U)))` are one word
* `set` and `add` take the same values: a `str` is read as dictionary tokens
  (`"Gauss linear"` writes `Gauss linear;`, `"1e-6"` a number), an `int` writes
  a label (`10000000`, not `1e+07`), a `bool` writes `true`/`false` (was `1`/`0`),
  and add `String("a b")` for a quoted string; `add` gains `bool`, `int`, `str`,
  `labelList` and `dictionary`
* `subDictOrAdd` returns the sub-dictionary itself, not a copy, so entries set
  on it are kept, and raises `TypeError` if the entry is not a sub-dictionary
* type stubs: `get[T]` returns `T` and `getOrDefault[T](key, default)` returns
  `T | type(default)` for mypy
* add `fvMatrix == rhs` (and on `tmp_fvMatrix`), OpenFOAM's equation operator:
  the matrix of lhs - rhs with the right-hand side moved into the source, for a
  matrix, a vol field, a tmp vol field or a dimensioned value on the right, as in
  `solve(fvm.ddt(U) + fvm.div(phi, U) == -fvc.grad(p))`; a tmp operand is
  consumed, as with `+` and `-`. `!=` with any of these raises `TypeError`
  instead of negating the equation
* stubs: `scripts/clean_stubs.py` now applies the hand-written typing itself
  (generic `get[T]`/`getOrDefault[T]`, `entryType` literals, `read_field`
  defaults, `# type: ignore[override]` on the `==` operators), so regenerated
  stubs pass mypy strict; `generate_stubs.sh` runs `uv run --no-sync` so the
  stubs describe the installed build, not a cached wheel

### Deprecated

Each still works and emits a `DeprecationWarning`:

* `dictionary.get_word`, `get_scalar`, `get_vector`, `get_tensor`,
  `get_wordList`, `get_scalarField`, `get_vectorField`, `get_tensorField`:
  use `get[T](key)` (`get[Word]`, `get[float]`, `get[vector]`, ...)
* `set`/`add` with a `Word` that is not a single word (`Word("Gauss linear")`):
  pass a `str`

## [0.7.3] - unreleased

* add a `region` keyword to `createMesh(time, ...)` and `fvMesh(time, ...)`
  (default `"region0"`): opens constant/<region>/polyMesh as OpenFOAM's
  createNamedMesh.H does; the region's fields are read from and written to
  <time>/<region>/, and its fvSchemes/fvSolution come from system/<region>/
* add `meshing.scale_surface(input_path, output_path, scale)`, the
  `surfaceTransformPoints -scale` of OpenFOAM: one factor or three (x, y, z);
  the STL solid names are kept
* add `meshing.split_mesh_regions(mesh, overwrite=True,
  interface_patch_type="mappedWall", read_from_disk=False, verbose=False)`,
  a port of `splitMeshRegions -cellZonesOnly [-overwrite]`: writes one region
  per cellZone to constant/<zone>/polyMesh with its fields, and returns each
  region's name and mesh statistics; `interface_patch_type="wall"` writes the
  `<a>_to_<b>` interface patches as plain walls without mapped information
* `split_mesh_regions` splits the given fvMesh in memory, with its registered
  fields as they are plus the unregistered fields of the time directory; the
  mesh keeps its patches (the interface patches are removed again) but its
  demand-driven geometry is cleared; `read_from_disk=True` splits the mesh
  and fields on disk instead and leaves the mesh untouched

## [0.7.2] - unreleased

* add `polyPatch.localPoints()`, `meshPoints()` and `faceCentres()` as numpy
  copies (OpenFOAM clears these caches when the mesh moves)
* add `fvMesh.boundaryMesh()` and `fvMesh.movePoints(points)`; within one time
  index the old-time geometry is kept, so moving back to a time step's start
  points restores that step's geometry
* add `dynamicFvMesh.New(io)`, which builds a region's mesh (moving when
  `constant/<region>/dynamicMeshDict` selects it), and `dynamicFvMesh.update()`
* `fileName` converts implicitly from `str` and `Word`
* add forced assignment `field == other` (a field, tmp field or dimensioned
  value) on every vol/surface/point field: OpenFOAM's `==`, which sets the cells
  and every patch, fixedValue ones included, and returns None; `!=` raises
  `TypeError`
* add `field.boundaryFieldRef()[patch]` (index or name), returning the patch
  field (`fvPatch*Field`, `fvsPatch*Field`, `pointPatch*Field`); `pf == values`
  force-assigns a field, a uniform value, a tmp or a numpy array
* add `pointMesh.New(mesh)`, `pointScalarField` and `pointVectorField` (with
  `tmp_` types and `read_field`, including `default=`)
* an unknown patch name in `field[name]` raises `ValueError` instead of a
  FatalError

## [0.7.1]

* add `fvMesh.points()`
* add `read_field(mesh, name, default=...)` on every vol/surface field class,
  the `IOobject::READ_IF_PRESENT` construction of `createUf.H`;
  `default` is a field, a tmp field, or a callable that runs only without the file
* add the scalar limits `SMALL`, `VSMALL` and `GREAT`
* add `getRefCellValue(field, refCell)` and `setRefCellInfo(...)`, which also
  returns the needReference bool that `setRefCell` drops
* add scalar convection `fvc.div(phi, T)` with `scheme`/`key`/`dict`
* keep the version only in `src/pybFoam/_version.py`; `pyproject.toml`,
  `CMakeLists.txt` and `docs/conf.py` read it from there

## [0.7.0]

Breaking changes:

* link nanobind statically in every module, so `libnanobind.so` is no longer
  installed; downstream extensions must stop linking it and use `NB_STATIC`
* `libpybFoamEmbed.so` is removed; `pybFoamEmbed::pybFoamEmbed` is now a
  header-only interface target, and `find_package(pybFoamEmbed)` still works
* `pyInterp::New()` now returns `regIOobject&` instead of `pyInterp&`
* `pyInterp.cpp` is removed, and `pyInterp` has hidden visibility, with one
  copy per library and one shared instance per `Time`

## [0.6.0]

Breaking changes:

* require Python 3.11 or newer
* require nanobind 3 (`nanobind>=3,<4`) at build time and at runtime
* C++ libraries that embed Python and use nanobind must call
  `Foam::initEmbeddedNanobind()` from `nanobindEmbed.hpp` after
  `pyInterp::New()` and before any other nanobind call

Other changes:

* add `pybFoam.parallel` with global `sum`, `min`, `max` and `weighted_average`
* add the header-only `nanobindEmbed.hpp`, which fixes the segfault in embedded
  libraries under nanobind 3
* run macOS CI on `macos-15`, because GitHub no longer supports `macos-14`

## [0.5.3]

* bind `fvMesh::phi()` — the mesh motion (swept-volume) face flux, i.e. native's
  `mesh.phi()`; only valid on a moving mesh
* bind `fv::options` (finite-volume options / `fvOptions`) as `pybFoam.fvOptions`
  — `New(mesh)`, the momentum source `__call__(U)` / `__call__(rho, U)`,
  `constrain(eqn)` and `correct(U)`
* bind the primitives the CorrectPhi flux projection is composed from (the
  projection itself lives in Python): `correctUphiBCs`, per-patch
  `fixesValue(patchi)`, `dimensions()` and the `uniform(name, mesh, value,
  patchFieldTypes)` field constructor on every `GeometricField`

## [0.5.2]

* bind `IOMRFZoneList` (MRF rotating zones) — construction from the mesh plus
  `DDt`, `makeRelative`, `makeAbsolute`, `correctBoundaryVelocity`, `zeroFilter`
  and `update`
* bind the MRF-aware `constrainPressure` overload

## [0.5.1]

* added storePrevIter
* added remove

## [0.5.0]

* `multiphase` module (nanobind) with VoF (Volume of Fluid) bindings:
  - `immiscibleIncompressibleTwoPhaseMixture` and `TwoPhaseTransportModel`
  - `isoAdvection` — geometric VoF advection (interIsoFoam)
  - `reconstructionSchemes` / `reconstruct` — geometric PLIC interface
    reconstruction (isoAlpha/plicRDF) exposing per-cell interface normals,
    centres and the reconstructed interface as meshed polygons; reconstruct-only
    (does not mutate `alpha`), suitable for post-processing
* generic `MULES` bounded-transport limiter exposed as the `pybFoam.mules`
  submodule of core (not VoF-specific)
* `oldTime()` bound on every geometric field type
* renamed the `vof` module to `multiphase`

## [0.4.6]

* bind incompressibleTurbulenceModel::validate (correctNut before the first solve)

## [0.4.5]

* bind isFinalIteration/setFinalIteration

## [0.4.4]

* update documentation
* added sin, cos bindings

## [0.4.3]

* fix segfault on Python 3.10/3.11 when loading the embedded interpreter:
  - removed a `nb_module_exec(NB_DOMAIN_STR, nullptr)` call from `pyInterp`
    that dereferenced a null module pointer.
  - unified nanobind linkage: all extension modules (`pybFoam_core`, `fvc`,
    `fvm`, `thermo`, `turbulence`, `sampling`, `meshing`, `runTimeTables`)
    now use `NB_SHARED`

## [0.4.2]

* fix installation of the embedded interpreter in site package

## [0.4.1]

* added additional free functions
* fix installation of the embedded interpreter

## [0.4.0]

* interpreter added
* boolList accepts numpy arrays
* pstream bindings

## [0.3.3]

* wallDist and nearWallDist


## [0.3.2]

### Fixes

* missing std/tuple
* fix invalid free by returnin std::shared_ptr

## [0.3.1]

### Added

* runTime.output

## [0.3.0]

* port to nanobind


## [0.2.0]

## Added

* blockmesh bindings
* snappy hex mesh bindings
* check mesh bindings


### Added
- Initial implementation of sampling module with pybind11 bindings
- Support for sampledSurface types (plane, patch, cutting plane, iso-surface)
- Interpolation schemes (cell, cellPoint, cellPointFace)
- Line sampling functionality (uniform, cloud, polyLine, circle)
- Integration tests for surface and set sampling

### Changed
- Updated build system to use scikit-build-core
- Improved CMake configuration for OpenFOAM library detection

---

## [-0.1.5]

### Added
- Python bindings for OpenFOAM core functionality
- Field access and manipulation (volScalarField, volVectorField, volTensorField)
- Finite volume operators (fvc, fvm)
- Mesh access (fvMesh, polyMesh)
- Time management
- Dictionary I/O
- Basic turbulence model support
- NumPy buffer protocol integration for zero-copy field access

### Known Issues
- Memory leaks in `selectTimes` function (requires RAII fix)
- Incorrect return value policies in some bindings
- Missing negative index checks in field accessors

---
