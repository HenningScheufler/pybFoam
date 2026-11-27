"""OpenFOAM mesh checking and validation utilities"""

import typing
from collections.abc import Sequence
from typing import overload

import pybFoam.pybFoam_core


def generate_blockmesh(runtime: pybFoam.pybFoam_core.Time, blockmesh_dict: pybFoam.pybFoam_core.dictionary, verbose: bool = False, time_name: str = 'constant') -> pybFoam.pybFoam_core.fvMesh:
    """
    Generate a block mesh from dictionary and return fvMesh.

    Parameters
    ----------
    runtime : Time
        OpenFOAM Time object for the case.
    blockmesh_dict : dictionary
        OpenFOAM dictionary with blockMeshDict format.
        Should contain: vertices, blocks, boundary.
    verbose : bool, optional
        Enable OpenFOAM output messages (default: False).
    time_name : str, optional
        Time directory for mesh output (default: "constant").

    Returns
    -------
    fvMesh
        The generated OpenFOAM fvMesh object.

    Raises
    ------
    RuntimeError
        If mesh generation fails.

    Examples
    -------->>> import pybFoam.mesh_generation as mg>>> from pybFoam.core import Time, dictionary>>>>>> # Create Time and dictionary>>> time = Time("/path/to/case")>>> mesh_dict = dictionary()>>>>>> # Generate mesh>>> mesh = mg.generate_blockmesh(time, mesh_dict, verbose=True)>>> print(f"Generated {mesh.nCells()} cells")
    """

@overload
def printMeshStats(mesh: pybFoam.pybFoam_core.polyMesh, all_topology: bool = False) -> dict[str, typing.Any]:
    """Print mesh statistics and return as dictionary"""

@overload
def printMeshStats(mesh: pybFoam.pybFoam_core.fvMesh, all_topology: bool = False) -> dict[str, typing.Any]:
    """Print mesh statistics and return as dictionary"""

@overload
def checkTopology(mesh: pybFoam.pybFoam_core.polyMesh, all_topology: bool = False, all_geometry: bool = False) -> dict[str, typing.Any]:
    """Check mesh topology and return dictionary with results"""

@overload
def checkTopology(mesh: pybFoam.pybFoam_core.fvMesh, all_topology: bool = False, all_geometry: bool = False) -> dict[str, typing.Any]:
    """Check mesh topology and return dictionary with results"""

@overload
def checkGeometry(mesh: pybFoam.pybFoam_core.polyMesh, all_geometry: bool = False) -> dict[str, typing.Any]:
    """Check mesh geometry and return dictionary with results"""

@overload
def checkGeometry(mesh: pybFoam.pybFoam_core.fvMesh, all_geometry: bool = False) -> dict[str, typing.Any]:
    """Check mesh geometry and return dictionary with results"""

@overload
def checkMesh(mesh: pybFoam.pybFoam_core.polyMesh, check_topology: bool = True, all_topology: bool = False, all_geometry: bool = False, check_quality: bool = False) -> dict[str, typing.Any]:
    """Run complete mesh check and return dictionary with detailed results"""

@overload
def checkMesh(mesh: pybFoam.pybFoam_core.fvMesh, check_topology: bool = True, all_topology: bool = False, all_geometry: bool = False, check_quality: bool = False) -> dict[str, typing.Any]:
    """Run complete mesh check and return dictionary with detailed results"""

def generate_snappy_hex_mesh(mesh: pybFoam.pybFoam_core.fvMesh, dict: pybFoam.pybFoam_core.dictionary, overwrite: bool = True, verbose: bool = True) -> None:
    """Run snappyHexMesh on an existing mesh"""

def scale_surface(input_path: str, output_path: str, scale: float | Sequence[float]) -> None:
    """
    Scale a surface file, as ``surfaceTransformPoints -scale``.

    Parameters
    ----------
    input_path : str
        Surface to read (any format OpenFOAM's meshedSurface reads,
        e.g. .stl, .obj, .vtk).
    output_path : str
        Surface to write; the format follows the extension. Its
        directory is created if missing.
    scale : float or list of float
        One factor for all axes, or three factors (x, y, z).

    The surface zones (STL solid names) are kept.

    Raises
    ------
    ValueError
        If ``scale`` is a list without three entries.
    RuntimeError
        If the surface cannot be read or written.
    """
