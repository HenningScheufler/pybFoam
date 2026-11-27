"""split_mesh_regions: splitMeshRegions -cellZonesOnly -overwrite.

``two_zones`` is a row of 5 cells along x: cellZone ``zoneA`` (2 cells) and
``zoneB`` (3 cells), meeting in one face at x = 2, with ``T = 1`` in 0/.
"""

import shutil
import subprocess
from pathlib import Path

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


def patch_types(time: pybFoam.Time, region: str) -> dict[str, str]:
    boundary = pybFoam.createMesh(time, region=region).boundaryMesh()
    # By index: iterating the boundaryMesh yields base-class polyPatch copies
    patches = [boundary[i] for i in range(len(boundary))]
    return {str(patch.name()): str(patch.type()) for patch in patches}


def test_split_writes_one_mesh_per_cell_zone(case: Path) -> None:
    regions = meshing.split_mesh_regions(pybFoam.Time(str(case), "."))

    assert [(r["name"], r["nCells"]) for r in regions] == [("zoneA", 2), ("zoneB", 3)]
    for zone in ("zoneA", "zoneB"):
        assert (case / "constant" / zone / "polyMesh" / "faces").is_file()


def test_split_regions_open_with_create_mesh(case: Path) -> None:
    meshing.split_mesh_regions(pybFoam.Time(str(case), "."))

    time = pybFoam.Time(str(case), ".")
    assert pybFoam.createMesh(time, region="zoneA").nCells() == 2
    assert pybFoam.createMesh(time, region="zoneB").nCells() == 3


def test_split_maps_the_fields_to_each_region(case: Path) -> None:
    meshing.split_mesh_regions(pybFoam.Time(str(case), "."))

    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time, region="zoneB")
    T = pybFoam.volScalarField.read_field(mesh, "T")
    np.testing.assert_array_equal(np.asarray(T["internalField"]), np.full(3, 1.0))


def test_interface_patches_are_mapped_walls_by_default(case: Path) -> None:
    meshing.split_mesh_regions(pybFoam.Time(str(case), "."))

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
    meshing.split_mesh_regions(pybFoam.Time(str(case), "."), interface_patch_type="wall")

    time = pybFoam.Time(str(case), ".")
    assert patch_types(time, "zoneA")["zoneA_to_zoneB"] == "wall"
    assert patch_types(time, "zoneB")["zoneB_to_zoneA"] == "wall"
    for zone in ("zoneA", "zoneB"):
        boundary = (case / "constant" / zone / "polyMesh" / "boundary").read_text()
        assert "sample" not in boundary


def test_unknown_interface_patch_type_raises(case: Path) -> None:
    with pytest.raises(ValueError, match="interface_patch_type"):
        meshing.split_mesh_regions(pybFoam.Time(str(case), "."), interface_patch_type="patch")
