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

def split_mesh_regions(mesh: pybFoam.pybFoam_core.fvMesh, overwrite: bool = True, interface_patch_type: str = 'mappedWall', read_from_disk: bool = False, verbose: bool = False) -> list[dict[str, typing.Any]]:
    """
    Split the mesh into one region per cellZone, as
    ``splitMeshRegions -cellZonesOnly [-overwrite]``.

    Every cell must be in exactly one cellZone. Each region's mesh
    is written to constant/<zone>/polyMesh (with ``overwrite``;
    else to the next time), its fields to <time>/<zone>/, and a
    dummy system/<zone>/fvSchemes and fvSolution when missing.
    Between two regions a and b the patches ``a_to_b`` and
    ``b_to_a`` are added. As the utility, it also writes the
    cell-to-region map constant/cellToRegion and <time>/cellToRegion.

    The fields split are those registered on the mesh, as they are
    in memory, and the vol/surface fields in the current time
    directory that are not registered.

    ``mesh`` keeps its patches, zones and fields: the interface
    patches are added to it while splitting (with a patch field on
    each registered field) and removed again afterwards, also on
    error. Adding them clears the mesh's demand-driven data, so
    geometry fetched before the call (``C()``, ``V()``, ...) must be
    fetched again. With ``read_from_disk`` the mesh is not touched.

    Parameters
    ----------
    mesh : fvMesh
        The mesh to split, e.g. the one ``generate_snappy_hex_mesh``
        left. Without ``overwrite`` its Time is advanced by one
        time step.
    overwrite : bool, optional
        Write the regions to the mesh's instance (default: True).
    interface_patch_type : str, optional
        ``"mappedWall"`` (default, as the utility) or ``"wall"``:
        plain walls without mapped (sample) information.
    read_from_disk : bool, optional
        Split the mesh and fields as written on disk (re-read for
        ``mesh.time()`` and the region of ``mesh``) instead of
        ``mesh`` (default: False).
    verbose : bool, optional
        Print the utility's output (default: False).

    Returns
    -------
    list of dict
        Per region: ``name``, ``nCells``, ``nPoints``, ``nFaces``,
        ``nInternalFaces``, ``nBoundaryFaces``, ``patches`` (each
        ``name``, ``type``, ``nFaces``, ``startFace``),
        ``bounds_min`` and ``bounds_max``. Empty when there is only
        one cellZone (nothing is written).

    Raises
    ------
    ValueError
        If ``interface_patch_type`` is neither of the two.
    RuntimeError
        If a cell is in no or in several cellZones, or on another
        OpenFOAM error.
    """
