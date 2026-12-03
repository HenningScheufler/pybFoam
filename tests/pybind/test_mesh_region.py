"""Opening a named mesh region, as chtMultiRegionFoam's regions are laid out.

``two_regions`` has the default region (constant/polyMesh, 2 cells, ``T = 1``,
ddt ``Euler``) and region ``solid`` (constant/solid/polyMesh, 3 cells,
``T = 2``, ddt ``steadyState`` in system/solid/fvSchemes).
"""

import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

import pybFoam

CASE = Path(__file__).parent / "two_regions"


@pytest.fixture(scope="module")
def meshed_case(tmp_path_factory: pytest.TempPathFactory) -> Path:
    case = tmp_path_factory.mktemp("regions") / "two_regions"
    shutil.copytree(CASE, case)
    subprocess.run(["blockMesh"], cwd=case, check=True, capture_output=True)
    subprocess.run(["blockMesh", "-region", "solid"], cwd=case, check=True, capture_output=True)
    return case


@pytest.fixture
def case(meshed_case: Path, tmp_path: Path) -> Path:
    """A fresh copy of the meshed case."""
    case = tmp_path / "two_regions"
    shutil.copytree(meshed_case, case)
    return case


def test_create_mesh_reads_the_named_region(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    assert pybFoam.createMesh(time, region="solid").nCells() == 3
    assert pybFoam.fvMesh(time, region="solid").nCells() == 3


def test_named_region_reads_its_own_fv_schemes(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time, region="solid")
    assert mesh.ddtSchemeInfo(pybFoam.Word("ddt(T)")) == ("steadyState", 0.0)


def test_field_on_named_region_is_read_from_its_time_directory(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time, region="solid")
    T = pybFoam.volScalarField.read_field(mesh, "T")
    np.testing.assert_array_equal(np.asarray(T["internalField"]), np.full(3, 2.0))


def test_field_on_named_region_is_written_to_its_time_directory(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    mesh = pybFoam.createMesh(time, region="solid")
    T = pybFoam.volScalarField.read_field(mesh, "T")
    time.increment()
    np.asarray(T["internalField"])[:] = 5.0
    pybFoam.write(T)

    assert (case / "1" / "solid" / "T").is_file()
    assert not (case / "1" / "T").exists()
    T1 = pybFoam.volScalarField.read_field(mesh, "T", False)  # now at time 1
    np.testing.assert_array_equal(np.asarray(T1["internalField"]), np.full(3, 5.0))


def test_default_call_opens_the_default_region(case: Path) -> None:
    time = pybFoam.Time(str(case), ".")
    assert pybFoam.fvMesh(time).nCells() == 2
    mesh = pybFoam.createMesh(time)
    assert mesh.nCells() == 2
    T = pybFoam.volScalarField.read_field(mesh, "T")
    np.testing.assert_array_equal(np.asarray(T["internalField"]), np.full(2, 1.0))
    assert mesh.ddtSchemeInfo(pybFoam.Word("ddt(T)")) == ("Euler", 0.0)
