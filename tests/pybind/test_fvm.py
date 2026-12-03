import os
from typing import Any, Callable, Generator

import numpy as np
import pytest

from pybFoam import (
    Time,
    dimensionedScalar,
    fvc,
    fvm,
    fvMesh,
    fvScalarMatrix,
    fvVectorMatrix,
    volScalarField,
    volVectorField,
)


@pytest.fixture(scope="function")
def change_test_dir(request: Any) -> Generator[None, None, None]:
    os.chdir(request.fspath.dirname)
    yield
    os.chdir(request.config.invocation_dir)


def test_fvm(change_test_dir: Any) -> None:
    # init test case
    time = Time(".", ".")
    mesh = fvMesh(time)
    p_rgh = volScalarField.read_field(mesh, "p_rgh")
    U = volVectorField.read_field(mesh, "U")

    fvScalarMatrix(fvm.laplacian(p_rgh))
    fvVectorMatrix(fvm.laplacian(U))


def test_fvm_div_accepts_tmp_phi(change_test_dir: Any) -> None:
    """fvm.div(flux, F) accepts either surfaceScalarField or
    tmp<surfaceScalarField> as the flux argument."""
    time = Time(".", ".")
    mesh = fvMesh(time)
    U = volVectorField.read_field(mesh, "U")

    phi_tmp = fvc.flux(U)  # tmp<surfaceScalarField>
    phi_concrete = phi_tmp()  # surfaceScalarField (dereferenced)

    fvVectorMatrix(fvm.div(phi_concrete, U))
    fvVectorMatrix(fvm.div(fvc.flux(U), U))


def _source(m: fvScalarMatrix) -> "np.ndarray[Any, Any]":
    return np.array(np.asarray(m.source()), copy=True)


def test_fvMatrix_eq_builds_the_equation(change_test_dir: Any) -> None:
    """A == B is OpenFOAM's equation operator: the matrix of A - B."""
    time = Time(".", ".")
    mesh = fvMesh(time)
    p = volScalarField.read_field(mesh, "p_rgh")
    rng = np.random.default_rng(0)
    np.asarray(p["internalField"])[:] = rng.uniform(1.0, 2.0, mesh.nCells())

    # a right-hand side with the matrix's dimensions, not uniformly zero
    su = fvc.laplacian(p)()
    assert np.abs(np.asarray(su["internalField"])).max() > 0.0

    # a tmp operand is consumed by ==, as by + and -: build a fresh one each time
    expected = _source(fvScalarMatrix(fvm.laplacian(p) - fvc.laplacian(p)))
    rhs_makers: list[Callable[[], Any]] = [lambda: su, lambda: fvc.laplacian(p)]
    for make_rhs in rhs_makers:
        # left side fvMatrix and tmp_fvMatrix
        eq = fvScalarMatrix(fvScalarMatrix(fvm.laplacian(p)) == make_rhs())
        assert np.allclose(_source(eq), expected)
        eq = fvScalarMatrix(fvm.laplacian(p) == make_rhs())
        assert np.allclose(_source(eq), expected)

    # matrix == matrix, the right side as fvMatrix and as tmp
    B = fvScalarMatrix(fvm.laplacian(p))
    expected = _source(fvScalarMatrix(fvm.laplacian(p) - B))
    matrix_makers: list[Callable[[], Any]] = [lambda: B, lambda: fvm.laplacian(p)]
    for make_rhs in matrix_makers:
        assert np.allclose(_source(fvScalarMatrix(fvm.laplacian(p) == make_rhs())), expected)
        lhs = fvScalarMatrix(fvm.laplacian(p))
        assert np.allclose(_source(fvScalarMatrix(lhs == make_rhs())), expected)

    # matrix == uniform value: the source gains V*value
    ds = dimensionedScalar("s", su.dimensions(), 2.0)
    A = fvScalarMatrix(fvm.laplacian(p))
    V = np.asarray(mesh.V())
    diff = _source(fvScalarMatrix(A == ds)) - _source(A)
    assert np.allclose(diff, 2.0 * V)
    diff = _source(fvScalarMatrix(fvm.laplacian(p) == ds)) - _source(A)
    assert np.allclose(diff, 2.0 * V)


def test_fvMatrix_ne_raises_for_every_eq_operand(change_test_dir: Any) -> None:
    """!= is no comparison: Python's default would negate the equation == builds."""
    time = Time(".", ".")
    mesh = fvMesh(time)
    p = volScalarField.read_field(mesh, "p_rgh")
    ds = dimensionedScalar("s", fvc.laplacian(p)().dimensions(), 2.0)
    rhs_makers: list[Callable[[], Any]] = [
        lambda: fvScalarMatrix(fvm.laplacian(p)),
        lambda: fvm.laplacian(p),
        lambda: p,
        lambda: fvc.laplacian(p),
        lambda: ds,
    ]
    lhs_makers: list[Callable[[], Any]] = [
        lambda: fvScalarMatrix(fvm.laplacian(p)),
        lambda: fvm.laplacian(p),
    ]
    for make_lhs in lhs_makers:
        for make_rhs in rhs_makers:
            lhs = make_lhs()
            with pytest.raises(TypeError, match="matrices do not compare"):
                lhs != make_rhs()
            # the left side is not consumed
            fvScalarMatrix(lhs)


def test_fvMatrix_eq_in_vector_equation(change_test_dir: Any) -> None:
    time = Time(".", ".")
    mesh = fvMesh(time)
    U = volVectorField.read_field(mesh, "U")

    eq = fvVectorMatrix(fvm.laplacian(U) == fvc.laplacian(U))
    assert np.asarray(eq.source()).shape == (mesh.nCells(), 3)
