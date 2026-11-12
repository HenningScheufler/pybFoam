"""Forced assignment (OpenFOAM's ``==``), point fields and mesh motion.

Region ``fluid`` of ``fsi_box`` is the unit square in 4 x 4 cells, one cell
thick, with a displacementLaplacian moving mesh: ``U = (y, 0, 0)`` with a
fixedValue ``top`` at (1, 0, 0), ``p = 2``, and a ``pointDisplacement`` that is
fixedValue zero on ``bottom``, ``top`` and ``sides``.
"""

import shutil
import subprocess
from pathlib import Path
from typing import Iterator, Tuple

import numpy as np
import pytest

import pybFoam

CASE = Path(__file__).parent / "fsi_box"


@pytest.fixture(scope="module")
def meshed_case(tmp_path_factory: pytest.TempPathFactory) -> Path:
    case = tmp_path_factory.mktemp("fsi") / "fsi_box"
    shutil.copytree(CASE, case)
    subprocess.run(["blockMesh", "-region", "fluid"], cwd=case, check=True, capture_output=True)
    return case


@pytest.fixture
def region(
    meshed_case: Path, tmp_path: Path
) -> Iterator[Tuple[pybFoam.Time, pybFoam.dynamicFvMesh]]:
    """A fresh copy of the meshed case, its Time and region ``fluid``'s mesh."""
    case = tmp_path / "fsi_box"
    shutil.copytree(meshed_case, case)
    time = pybFoam.Time(str(case), ".")
    io = pybFoam.IOobject("fluid", time.timeName(), time, pybFoam.IOobject.MUST_READ)
    mesh = pybFoam.dynamicFvMesh.New(io)
    yield time, mesh


def _copy(field: object) -> np.ndarray:
    # np.array(field) would not copy: Field.__array__ returns a view of the
    # OpenFOAM storage whatever numpy's copy argument says.
    return np.asarray(field).copy()


def _patch(mesh: pybFoam.fvMesh, name: str) -> pybFoam.polyPatch:
    boundary = mesh.boundaryMesh()
    return boundary[boundary.findPatchID(pybFoam.Word(name))]


def test_new_region_mesh_from_ioobject(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    _time, mesh = region
    assert mesh.dynamic()
    assert mesh.nCells() == 16
    assert mesh.nPoints() == 50
    assert np.asarray(mesh.points()).shape == (50, 3)


def test_force_assign_restores_fixed_value_patch_that_assign_ignores(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    _time, mesh = region
    U = pybFoam.volVectorField.read_field(mesh, "U")
    saved = pybFoam.volVectorField(U)
    np.asarray(U["internalField"])[:] = 7.0
    np.asarray(U["top"])[:] = 5.0  # writes through, as the solver's own == would

    U.assign(saved)  # OpenFOAM's =: the fixedValue patch keeps its value
    np.testing.assert_array_equal(np.asarray(U["internalField"]), saved["internalField"])
    np.testing.assert_array_equal(np.asarray(U["top"]), np.full((4, 3), 5.0))

    assert (U == saved) is None  # OpenFOAM's ==: assigns, returns None
    np.testing.assert_array_equal(np.asarray(U["top"]), np.tile([1.0, 0.0, 0.0], (4, 1)))
    np.testing.assert_array_equal(np.asarray(U["internalField"]), saved["internalField"])


def test_force_assign_from_tmp_and_dimensioned(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    _time, mesh = region
    p = pybFoam.volScalarField.read_field(mesh, "p")
    p == p * 2.0  # a tmp field
    np.testing.assert_array_equal(np.asarray(p["internalField"]), np.full(16, 4.0))

    U = pybFoam.volVectorField.read_field(mesh, "U")
    U == pybFoam.dimensionedVector("U", U.dimensions(), pybFoam.vector(0, 2, 0))
    np.testing.assert_array_equal(np.asarray(U["internalField"]), np.tile([0, 2, 0], (16, 1)))
    np.testing.assert_array_equal(np.asarray(U["top"]), np.tile([0, 2, 0], (4, 1)))


def test_eq_assigns_but_does_not_compare(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    _time, mesh = region
    U = pybFoam.volVectorField.read_field(mesh, "U")
    other = pybFoam.volVectorField(U)
    # Any other right-hand side is NotImplemented: Python falls back to identity.
    assert (U == None) is False  # noqa: E711
    assert U in [U]
    with pytest.raises(TypeError, match="forced assignment"):
        U != other
    # __eq__ leaves the default identity hash in place.
    assert hash(U) != hash(other)
    assert len({U, other}) == 2


def test_patch_force_assign(region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh]) -> None:
    _time, mesh = region
    U = pybFoam.volVectorField.read_field(mesh, "U")
    top = U.boundaryFieldRef()["top"]
    assert top.type() == "fixedValue"
    assert top.name() == "top"
    assert len(top) == 4

    values = np.array([[i, 0.0, 0.0] for i in range(4)])
    U["top"] = pybFoam.vectorField(values)  # OpenFOAM's =: fixedValue ignores it
    np.testing.assert_array_equal(np.asarray(U["top"]), np.tile([1.0, 0.0, 0.0], (4, 1)))

    assert (top == values) is None
    np.testing.assert_array_equal(np.asarray(U["top"]), values)
    top == pybFoam.vector(0, 0, 3)
    np.testing.assert_array_equal(np.asarray(U["top"]), np.tile([0.0, 0.0, 3.0], (4, 1)))
    top_index = mesh.boundary().findPatchID(pybFoam.Word("top"))
    U.boundaryFieldRef()[top_index] == pybFoam.vectorField(values)
    np.testing.assert_array_equal(np.asarray(U["top"]), values)

    with pytest.raises(ValueError, match=r"need \(4, 3\)"):
        top == values[:3]
    with pytest.raises(KeyError):
        U.boundaryFieldRef()["nowhere"]
    with pytest.raises(TypeError, match="forced assignment"):
        top != values


def test_local_points_and_mesh_points_match_mesh_points(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    _time, mesh = region
    points = np.asarray(mesh.points())
    boundary = mesh.boundaryMesh()
    for i in range(len(boundary)):
        patch = boundary[i]
        mesh_points = patch.meshPoints()
        np.testing.assert_array_equal(patch.localPoints(), points[mesh_points])
        assert patch.faceCentres().shape == (patch.size(), 3)
    bottom = _patch(mesh, "bottom")
    np.testing.assert_allclose(bottom.localPoints()[:, 1], 0.0)
    np.testing.assert_allclose(np.sort(bottom.faceCentres()[:, 0]), [0.125, 0.375, 0.625, 0.875])


def test_move_points_round_trip(region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh]) -> None:
    _time, mesh = region
    points0 = pybFoam.vectorField(mesh.points())  # a copy
    C0 = _copy(mesh.C()["internalField"])
    V0 = _copy(mesh.V())

    stretched = np.asarray(points0) * [1.5, 1.0, 1.0]
    mesh.movePoints(pybFoam.vectorField(stretched))
    np.testing.assert_allclose(_copy(mesh.V()), 1.5 * V0)
    np.testing.assert_allclose(_copy(mesh.C()["internalField"])[:, 0], 1.5 * C0[:, 0])

    mesh.movePoints(points0)
    np.testing.assert_array_equal(np.asarray(mesh.points()), np.asarray(points0))
    np.testing.assert_array_equal(_copy(mesh.C()["internalField"]), C0)
    np.testing.assert_array_equal(_copy(mesh.V()), V0)

    with pytest.raises(ValueError, match="the mesh has 50"):
        mesh.movePoints(pybFoam.vectorField(stretched[:10]))


def test_point_fields(region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh]) -> None:
    _time, mesh = region
    point_mesh = pybFoam.pointMesh.New(mesh)
    assert point_mesh.size() == mesh.nPoints()

    D = pybFoam.pointVectorField.from_registry(mesh, "pointDisplacement")
    assert D.name() == "pointDisplacement"
    assert "pointDisplacement" in [str(n) for n in pybFoam.pointVectorField.list_objects(mesh)]
    assert np.asarray(D["internalField"]).shape == (50, 3)
    assert np.asarray(D["bottom"]).shape == (10, 3)
    with pytest.raises(ValueError, match="'empty', which holds no values"):
        D["frontAndBack"]
    D.correctBoundaryConditions()

    s = pybFoam.pointScalarField.uniform(
        "s", point_mesh, pybFoam.dimensionedScalar("s", pybFoam.dimless, 1.0), ["calculated"] * 4
    )
    assert s.mesh().size() == 50
    twice = pybFoam.pointScalarField(s * 2.0)
    s == twice
    np.testing.assert_array_equal(np.asarray(s["internalField"]), np.full(50, 2.0))


def test_point_patch_displacement_moves_the_patch_on_update(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    time, mesh = region
    bottom = _patch(mesh, "bottom")
    points0 = bottom.localPoints()
    displacement = np.zeros_like(points0)
    displacement[:, 1] = 0.05 * np.sin(np.pi * points0[:, 0])  # zero at the fixed corners

    D = pybFoam.pointVectorField.from_registry(mesh, "pointDisplacement")
    saved = pybFoam.pointVectorField(D)
    time.increment()
    # bottom is fixedValue: D["bottom"] = ... would be ignored, == sets it.
    D.boundaryFieldRef()["bottom"] == displacement
    np.testing.assert_array_equal(np.asarray(D["bottom"]), displacement)
    assert mesh.update()

    np.testing.assert_allclose(
        _patch(mesh, "bottom").localPoints(), points0 + displacement, rtol=0, atol=1e-14
    )
    top = _patch(mesh, "top").localPoints()
    np.testing.assert_allclose(top[:, 1], 1.0, rtol=0, atol=1e-14)

    D == saved  # the field-level == of a point field
    np.testing.assert_array_equal(np.asarray(D["bottom"]), np.zeros((10, 3)))


def test_save_and_restore_within_a_time_step(
    region: Tuple[pybFoam.Time, pybFoam.dynamicFvMesh],
) -> None:
    time, mesh = region
    U = pybFoam.volVectorField.read_field(mesh, "U")
    D = pybFoam.pointVectorField.from_registry(mesh, "pointDisplacement")
    time.increment()
    U_old = _copy(U.oldTime()["internalField"])

    # Store the start of the time step: the fields by copy, the mesh by its points.
    points0 = pybFoam.vectorField(mesh.points())
    U0 = pybFoam.volVectorField(U)
    V0 = _copy(mesh.V())

    # One attempt at the time step: move the mesh and change the flow.
    bottom = _patch(mesh, "bottom").localPoints()
    displacement = np.zeros_like(bottom)
    displacement[:, 1] = 0.05 * np.sin(np.pi * bottom[:, 0])
    D.boundaryFieldRef()["bottom"] == displacement
    assert mesh.update()
    U == U * 3.0
    assert not np.allclose(_copy(mesh.V()), V0)

    # Restore and the step can be solved again from the same state.
    mesh.movePoints(points0)
    U == U0
    np.testing.assert_array_equal(np.asarray(mesh.points()), np.asarray(points0))
    np.testing.assert_array_equal(_copy(mesh.V()), V0)
    np.testing.assert_array_equal(np.asarray(U["internalField"]), U0["internalField"])
    np.testing.assert_array_equal(np.asarray(U["top"]), np.tile([1.0, 0.0, 0.0], (4, 1)))
    np.testing.assert_array_equal(_copy(U.oldTime()["internalField"]), U_old)
