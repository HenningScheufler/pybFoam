"""pybFoam multiphase (VoF) bindings for two-phase flows"""

import pybFoam.pybFoam_core


class immiscibleIncompressibleTwoPhaseMixture:
    def __init__(self, U: pybFoam.pybFoam_core.volVectorField, phi: pybFoam.pybFoam_core.surfaceScalarField) -> None: ...

    def alpha1(self) -> pybFoam.pybFoam_core.volScalarField: ...

    def alpha2(self) -> pybFoam.pybFoam_core.volScalarField: ...

    def rho1(self) -> pybFoam.pybFoam_core.dimensionedScalar: ...

    def rho2(self) -> pybFoam.pybFoam_core.dimensionedScalar: ...

    def nu(self) -> pybFoam.pybFoam_core.tmp_volScalarField: ...

    def cAlpha(self) -> float: ...

    def nHatf(self) -> pybFoam.pybFoam_core.surfaceScalarField: ...

    def surfaceTensionForce(self) -> pybFoam.pybFoam_core.tmp_surfaceScalarField: ...

    def correct(self) -> None: ...

    def read(self) -> bool: ...

class TwoPhaseTransportModel:
    def __init__(self, rho: pybFoam.pybFoam_core.volScalarField, U: pybFoam.pybFoam_core.volVectorField, phi: pybFoam.pybFoam_core.surfaceScalarField, rhoPhi: pybFoam.pybFoam_core.surfaceScalarField, mixture: immiscibleIncompressibleTwoPhaseMixture) -> None: ...

    def divDevRhoReff(self, rho: pybFoam.pybFoam_core.volScalarField, U: pybFoam.pybFoam_core.volVectorField) -> pybFoam.pybFoam_core.tmp_fvVectorMatrix: ...

    def correct(self) -> None: ...

class isoAdvection:
    def __init__(self, alpha1: pybFoam.pybFoam_core.volScalarField, phi: pybFoam.pybFoam_core.surfaceScalarField, U: pybFoam.pybFoam_core.volVectorField) -> None: ...

    def advect(self) -> None: ...

    def get_rho_phi(self, rho1: pybFoam.pybFoam_core.dimensionedScalar, rho2: pybFoam.pybFoam_core.dimensionedScalar) -> pybFoam.pybFoam_core.surfaceScalarField: ...

    def alpha_phi(self) -> pybFoam.pybFoam_core.surfaceScalarField: ...

class reconstructedInterface:
    def size(self) -> int:
        """Number of interface faces (one polygon per interface cell)."""

    def points(self) -> pybFoam.pybFoam_core.vectorField:
        """Surface points [m] (disconnected: each face owns its own points)."""

    def face_centres(self) -> pybFoam.pybFoam_core.vectorField:
        """Face centres Cf [m]."""

    def face_areas(self) -> pybFoam.pybFoam_core.vectorField:
        """Face area vectors Sf [m^2] (normal scaled by face area)."""

    def mag_face_areas(self) -> pybFoam.pybFoam_core.scalarField:
        """Face area magnitudes |Sf| [m^2]."""

    def face_normals(self) -> pybFoam.pybFoam_core.vectorField:
        """Unit face normals."""

    def area(self) -> float:
        """Total reconstructed interface area [m^2]."""

    def mesh_cells(self) -> pybFoam.pybFoam_core.labelList:
        """For each interface face, the originating mesh cell index."""

class reconstructionSchemes:
    def __init__(self, alpha1: pybFoam.pybFoam_core.volScalarField, phi: pybFoam.pybFoam_core.surfaceScalarField, U: pybFoam.pybFoam_core.volVectorField, scheme: pybFoam.pybFoam_core.Word = ...) -> None: ...

    def reconstruct(self, force: bool = True) -> None:
        """Reconstruct the interface from alpha1 (does not modify alpha1)."""

    def normal(self) -> pybFoam.pybFoam_core.volVectorField:
        """Interface area-normal field (mag = per-cell interface area)."""

    def centre(self) -> pybFoam.pybFoam_core.volVectorField:
        """Interface centre field (per-cell interface centroid)."""

    def interface_cell(self) -> pybFoam.pybFoam_core.boolList:
        """Per-cell mask: True where the cell holds a reconstructed interface."""

    def surface(self) -> reconstructedInterface:
        """Return the reconstructed interface as meshed polygons."""

def reconstruct(mesh: pybFoam.pybFoam_core.fvMesh, alpha: str = 'alpha.water', scheme: str = 'isoAlpha') -> reconstructionSchemes:
    """
    Reconstruct the interface from a registered alpha field.

    Looks up ``alpha``, ``phi`` and ``U`` in the mesh registry, builds the
    chosen reconstruction scheme (default ``isoAlpha``) and calls
    ``reconstruct()`` once. Returns a ``reconstructionSchemes`` wrapper.
    """
