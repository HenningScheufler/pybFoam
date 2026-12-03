/*---------------------------------------------------------------------------*\
            Copyright (c) 20212, Henning Scheufler
-------------------------------------------------------------------------------
License
    This file is part of the pybFoam source code library, which is an
	unofficial extension to OpenFOAM.
    OpenFOAM is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.
    OpenFOAM is distributed in the hope that it will be useful, but WITHOUT
    ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
    FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
    for more details.
    You should have received a copy of the GNU General Public License
    along with OpenFOAM.  If not, see <http://www.gnu.org/licenses/>.

\*---------------------------------------------------------------------------*/

#include "bind_fvMatrix.hpp"
#include "tmp.H"


namespace Foam
{

// A != B raises TypeError for a right-hand side that A == B takes
template<class Lhs, class Rhs, class Cls>
void add_fvMatrix_ne(Cls& cls)
{
    cls.def("__ne__", [](const Lhs&, const Rhs&) -> bool
        {
            throw nb::type_error(
                "matrices do not compare: == builds OpenFOAM's equation");
        }, nb::is_operator());
}


// A == B: OpenFOAM's equation operator. Builds the matrix of A - B (the
// right-hand side moves into the source), as in
//     solve(fvm::ddt(U) + fvm::div(phi, U) == -fvc::grad(p))
// The left side is fvMatrix or tmp<fvMatrix>, the right side a matrix, a
// vol field, a tmp vol field or a uniform dimensioned value; every overload
// returns a new tmp_fvMatrix. A tmp operand is consumed, as with + and -.
// is_operator: any other right-hand side gives NotImplemented.
template<class Type, class Lhs, class Cls>
void add_fvMatrix_eq(Cls& cls)
{
    using VF = GeometricField<Type, fvPatchField, volMesh>;
    const char* doc =
        "Equation operator (OpenFOAM's ==): the matrix of lhs - rhs, the rhs "
        "moved into the source; returns a new tmp matrix.";

    cls
        .def("__eq__", [](const Lhs& A, const fvMatrix<Type>& B)
            { return A == B; }, nb::is_operator(), nb::arg("other"), doc)
        .def("__eq__", [](const Lhs& A, const tmp<fvMatrix<Type>>& B)
            { return A == B; }, nb::is_operator(), nb::arg("other"), doc)
        .def("__eq__", [](const Lhs& A, const VF& su)
            { return A == su.internalField(); },
            nb::is_operator(), nb::arg("other"), doc)
        .def("__eq__", [](const Lhs& A, const tmp<VF>& tsu)
            { return A == tsu; }, nb::is_operator(), nb::arg("other"), doc)
        .def("__eq__", [](const Lhs& A, const dimensioned<Type>& su)
            { return A == su; }, nb::is_operator(), nb::arg("other"), doc);

    // Python's default != calls __eq__ and negates the equation it builds.
    add_fvMatrix_ne<Lhs, fvMatrix<Type>>(cls);
    add_fvMatrix_ne<Lhs, tmp<fvMatrix<Type>>>(cls);
    add_fvMatrix_ne<Lhs, VF>(cls);
    add_fvMatrix_ne<Lhs, tmp<VF>>(cls);
    add_fvMatrix_ne<Lhs, dimensioned<Type>>(cls);
}


// A + B and A - B, A being fvMatrix or tmp<fvMatrix> (Lhs) and B a matrix of
// the same kind, of the other kind (Other) or a tmp vol field; every overload
// returns a new tmp_fvMatrix.
template<class Type, class Lhs, class Other, class Cls>
void add_fvMatrix_arith(Cls& cls)
{
    using tmpVF = tmp<GeometricField<Type, fvPatchField, volMesh>>;

    cls
        .def("__add__", [](const Lhs& rhs, const Lhs& lhs) { return rhs + lhs; })
        .def("__add__", [](const Lhs& rhs, const Other& lhs) { return rhs + lhs; })
        .def("__add__", [](const Lhs& rhs, const tmpVF& lhs) { return rhs + lhs; })
        .def("__sub__", [](const Lhs& rhs, const Lhs& lhs) { return rhs - lhs; })
        .def("__sub__", [](const Lhs& rhs, const Other& lhs) { return rhs - lhs; })
        .def("__sub__", [](const Lhs& rhs, const tmpVF& lhs) { return rhs - lhs; });
}


// solve, relax, and the matrix coefficients and derived fields
template<class Type, class Cls>
void add_fvMatrix_methods(Cls& cls)
{
    cls
        .def(nb::init<const fvMatrix<Type>&>())
        .def(nb::init<tmp<fvMatrix<Type>>>())
        .def("solve", [](fvMatrix<Type> &self)
        {
            self.solve();
        })
        .def("solve", [](fvMatrix<Type> &self, const word& name)
        {
            self.solve(name);
        })
        .def("relax", [](fvMatrix<Type> &self, const scalar& alpha)
        {
            self.relax(alpha);
        })
        .def("relax", [](fvMatrix<Type> &self)
        {
            self.relax();
        })
        .def("setReference",&Foam::fvMatrix<Type>::setReference)
        .def("flux", &fvMatrix<Type>::flux)
        .def("A", &fvMatrix<Type>::A)
        .def("H", &fvMatrix<Type>::H)
        .def("D", &fvMatrix<Type>::D)
        .def("H1", &fvMatrix<Type>::H1)
        .def("source", [](fvMatrix<Type>& self) -> Field<Type>&
        {
            return self.source();
        }, nb::rv_policy::reference_internal);
}


template<class Type>
nb::class_< fvMatrix<Type>>
declare_fvMatrix(nb::module_ &m, std::string className)
{
    using FvMatrix = fvMatrix<Type>;
    using TmpFvMatrix = tmp<fvMatrix<Type>>;

    std::string tmp_fvMatrixClass = "tmp_" + className;
    auto tmpFvMatrixClass = nb::class_<TmpFvMatrix>(m, tmp_fvMatrixClass.c_str());
    add_fvMatrix_arith<Type, TmpFvMatrix, FvMatrix>(tmpFvMatrixClass);
    add_fvMatrix_eq<Type, TmpFvMatrix>(tmpFvMatrixClass);

    auto fvMatrixClass = nb::class_<FvMatrix>(m, className.c_str());
    add_fvMatrix_methods<Type>(fvMatrixClass);
    add_fvMatrix_arith<Type, FvMatrix, TmpFvMatrix>(fvMatrixClass);
    add_fvMatrix_eq<Type, FvMatrix>(fvMatrixClass);

    return fvMatrixClass;
}

template<class Type>
void declare_solve(nb::module_ &m)
{
    m.def("solve", [](fvMatrix<Type>& mat) {
        return Foam::solve(mat);
    });

    m.def("solve", [](const tmp<fvMatrix<Type>>& tmat) {
        return Foam::solve(tmat);
    });
}

template<class Type>
nb::class_<Foam::SolverPerformance<Type>>
declare_SolverPerformance(nb::module_ &m, std::string className)
{
    return nb::class_<Foam::SolverPerformance<Type>>(m, className.c_str())
        .def(nb::init<>())
        .def("solverName", [](const Foam::SolverPerformance<Type>& self) { return self.solverName(); })
        .def("fieldName", [](const Foam::SolverPerformance<Type>& self) { return self.fieldName(); })
        .def("initialResidual", [](const Foam::SolverPerformance<Type>& self) { return self.initialResidual(); })
        .def("finalResidual", [](const Foam::SolverPerformance<Type>& self) { return self.finalResidual(); })
        .def("nIterations", [](const Foam::SolverPerformance<Type>& self) { return self.nIterations(); })
        .def("converged", &Foam::SolverPerformance<Type>::converged)
        .def("singular", &Foam::SolverPerformance<Type>::singular);
}

}

void Foam::bindFvMatrix(nb::module_& m)
{
    auto fvScalarMatrix = declare_fvMatrix<Foam::scalar>(m, std::string("fvScalarMatrix"));
    auto fvVectorMatrix = declare_fvMatrix<Foam::vector>(m, std::string("fvVectorMatrix"));
    auto fvTensorMatrix = declare_fvMatrix<Foam::tensor>(m, std::string("fvTensorMatrix"));
    auto fvSymmTensorMatrix = declare_fvMatrix<Foam::symmTensor>(m, std::string("fvSymmTensorMatrix"));

    declare_SolverPerformance<Foam::scalar>(m, "SolverScalarPerformance");
    declare_SolverPerformance<Foam::vector>(m, "SolverVectorPerformance");
    declare_SolverPerformance<Foam::tensor>(m, "SolverTensorPerformance");
    declare_SolverPerformance<Foam::symmTensor>(m, "SolverSymmTensorPerformance");
    declare_solve<Foam::scalar>(m);
    declare_solve<Foam::vector>(m);
    declare_solve<Foam::tensor>(m);
    declare_solve<Foam::symmTensor>(m);

}
