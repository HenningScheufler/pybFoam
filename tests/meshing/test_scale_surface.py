"""scale_surface: surfaceTransformPoints -scale."""

import re
from pathlib import Path

import numpy as np
import pytest

from pybFoam import meshing

# Two solids; snappyHexMeshDict refers to them by name.
STL = """\
solid top
  facet normal 0 0 1
    outer loop
      vertex 0 0 10
      vertex 20 0 10
      vertex 0 30 10
    endloop
  endfacet
endsolid top
solid bottom
  facet normal 0 0 -1
    outer loop
      vertex 0 0 0
      vertex 0 30 0
      vertex 20 0 0
    endloop
  endfacet
endsolid bottom
"""


def vertices(stl: Path) -> np.ndarray:
    return np.array(
        [[float(c) for c in m.split()] for m in re.findall(r"vertex\s+(.*)", stl.read_text())]
    )


def solid_names(stl: Path) -> list[str]:
    return re.findall(r"^solid\s+(\S+)", stl.read_text(), flags=re.MULTILINE)


@pytest.fixture
def stl(tmp_path: Path) -> Path:
    path = tmp_path / "geometry" / "part.stl"
    path.parent.mkdir()
    path.write_text(STL)
    return path


def test_uniform_scale_scales_the_bounding_box(stl: Path, tmp_path: Path) -> None:
    out = tmp_path / "constant" / "triSurface" / "part.stl"
    meshing.scale_surface(str(stl), str(out), 0.001)

    np.testing.assert_allclose(vertices(out).min(axis=0), [0, 0, 0])
    np.testing.assert_allclose(vertices(out).max(axis=0), 0.001 * vertices(stl).max(axis=0))


def test_per_axis_scale_scales_each_axis(stl: Path, tmp_path: Path) -> None:
    out = tmp_path / "part.stl"
    meshing.scale_surface(str(stl), str(out), [1.0, 2.0, 3.0])

    np.testing.assert_allclose(vertices(out).max(axis=0), [20, 60, 30])


def test_scale_keeps_the_solid_names(stl: Path, tmp_path: Path) -> None:
    out = tmp_path / "part.stl"
    meshing.scale_surface(str(stl), str(out), 0.001)

    assert sorted(solid_names(out)) == ["bottom", "top"]


def test_scale_with_two_factors_raises(stl: Path, tmp_path: Path) -> None:
    with pytest.raises(ValueError, match="three numbers"):
        meshing.scale_surface(str(stl), str(tmp_path / "part.stl"), [1.0, 2.0])
