"""split_mesh_regions: splitMeshRegions -cellZonesOnly -overwrite.

``two_zones`` is a row of 5 cells along x: cellZone ``zoneA`` (2 cells) and
``zoneB`` (3 cells), meeting in one face at x = 2, with ``T = 1`` in 0/.
"""

import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
import pytest

import pybFoam
from pybFoam import meshing

CASE = Path(__file__).parent / "two_zones"


@pytest.fixture(scope="module")
def meshed_case(tmp_path_factory: pytest.TempPathFactory) -> Path:
    case = tmp_path_factory.mktemp("zones") / "two_zones"
    shutil.copytree(CASE, case)
    subprocess.run(["blockMesh"], cwd=case, check=True, capture_output=True)
    return case


@pytest.fixture
def case(meshed_case: Path, tmp_path: Path) -> Path:
    """A fresh copy of the meshed (unsplit) case."""
    case = tmp_path / "two_zones"
    shutil.copytree(meshed_case, case)
    return case


def split(case: Path, **kwargs: Any) -> list[dict[str, Any]]:
    """Split the case's mesh, opened with createMesh."""
    time = pybFoam.Time(str(case), ".")  # createMesh does not keep it alive
    mesh = pybFoam.createMesh(time)
    return meshing.split_mesh_regions(mesh, **kwargs)


def patch_names(mesh: pybFoam.fvMesh) -> list[str]:
    boundary = mesh.boundaryMesh()
    return [str(boundary[i].name()) for i in range(len(boundary))]


def patch_types(time: pybFoam.Time, region: str) -> dict[str, str]:
    boundary = pybFoam.createMesh(time, region=region).boundaryMesh()
    # By index: iterating the boundaryMesh yields base-class polyPatch copies
    patches = [boundary[i] for i in range(len(boundary))]
    return {str(patch.name()): str(patch.type()) for patch in patches}


def region_T(case: Path, region: str) -> np.ndarray:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time, region=region)
    T = pybFoam.volScalarField.read_field(mesh, "T")
    internal = T["internalField"]
    return np.asarray(internal).copy()  # the view dies with T


@pytest.mark.parametrize("read_from_disk", [False, True])
def test_split_writes_one_mesh_per_cell_zone(case: Path, read_from_disk: bool) -> None:
    regions = split(case, read_from_disk=read_from_disk)

    assert [(r["name"], r["nCells"]) for r in regions] == [("zoneA", 2), ("zoneB", 3)]
    for zone in ("zoneA", "zoneB"):
        assert (case / "constant" / zone / "polyMesh" / "faces").is_file()


def test_split_regions_open_with_create_mesh(case: Path) -> None:
    split(case)

    time = pybFoam.Time(str(case), ".")
    assert pybFoam.createMesh(time, region="zoneA").nCells() == 2
    assert pybFoam.createMesh(time, region="zoneB").nCells() == 3


def test_split_maps_the_fields_on_disk_to_each_region(case: Path) -> None:
    split(case)

    np.testing.assert_array_equal(region_T(case, "zoneB"), np.full(3, 1.0))


def test_in_memory_split_maps_the_registered_field_as_in_memory(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time)
    T = pybFoam.volScalarField.read_field(mesh, "T")
    np.asarray(T["internalField"])[:] = 7.0  # not written

    meshing.split_mesh_regions(mesh)

    np.testing.assert_array_equal(region_T(case, "zoneB"), np.full(3, 7.0))


def test_split_read_from_disk_maps_the_field_on_disk(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time)
    T = pybFoam.volScalarField.read_field(mesh, "T")
    np.asarray(T["internalField"])[:] = 7.0  # not written

    meshing.split_mesh_regions(mesh, read_from_disk=True)

    np.testing.assert_array_equal(region_T(case, "zoneB"), np.full(3, 1.0))


def test_in_memory_split_restores_the_callers_mesh_and_fields(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time)
    T = pybFoam.volScalarField.read_field(mesh, "T")

    meshing.split_mesh_regions(mesh)

    assert patch_names(mesh) == ["walls", "frontAndBack"]
    assert mesh.nCells() == 5
    with pytest.raises(KeyError):
        T.boundaryFieldRef()["zoneA_to_zoneB"]
    T.boundaryFieldRef()["walls"]


def test_interface_patches_are_mapped_walls_by_default(case: Path) -> None:
    split(case)

    time = pybFoam.Time(str(case), ".")
    assert patch_types(time, "zoneA") == {
        "walls": "wall",
        "frontAndBack": "empty",
        "zoneA_to_zoneB": "mappedWall",
    }
    assert patch_types(time, "zoneB")["zoneB_to_zoneA"] == "mappedWall"
    boundary = (case / "constant" / "zoneA" / "polyMesh" / "boundary").read_text()
    assert "sampleRegion    zoneB;" in boundary


def test_interface_patch_type_wall_writes_plain_walls(case: Path) -> None:
    split(case, interface_patch_type="wall")

    time = pybFoam.Time(str(case), ".")
    assert patch_types(time, "zoneA")["zoneA_to_zoneB"] == "wall"
    assert patch_types(time, "zoneB")["zoneB_to_zoneA"] == "wall"
    for zone in ("zoneA", "zoneB"):
        boundary = (case / "constant" / zone / "polyMesh" / "boundary").read_text()
        assert "sample" not in boundary


def test_unknown_interface_patch_type_raises(case: Path) -> None:
    with pytest.raises(ValueError, match="interface_patch_type"):
        split(case, interface_patch_type="patch")
