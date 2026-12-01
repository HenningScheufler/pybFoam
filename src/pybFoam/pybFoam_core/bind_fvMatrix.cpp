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
}


template<class Type>
nb::class_< fvMatrix<Type>>
declare_fvMatrix(nb::module_ &m, std::string className)
{
    std::string tmp_fvMatrixClass = "tmp_" + className;
    auto tmpFvMatrixClass = nb::class_< tmp<fvMatrix<Type>>>(m, tmp_fvMatrixClass.c_str());
    tmpFvMatrixClass
        .def("__add__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const tmp<fvMatrix<Type>>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__add__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const fvMatrix<Type>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__add__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const tmp<GeometricField<Type, fvPatchField, volMesh>>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__sub__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const tmp<fvMatrix<Type>>& lhs
        )
        {
            return rhs - lhs;
        })
        .def("__sub__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const fvMatrix<Type>& lhs
        )
        {
            return rhs - lhs;
        })
        .def("__sub__", []
        (
            const tmp<fvMatrix<Type>>& rhs,
            const tmp<GeometricField<Type, fvPatchField, volMesh>>& lhs
        )
        {
            return rhs - lhs;
        })
        ;
    add_fvMatrix_eq<Type, tmp<fvMatrix<Type>>>(tmpFvMatrixClass);

    auto fvMatrixClass = nb::class_<fvMatrix<Type>>(m, className.c_str())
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
        }, nb::rv_policy::reference_internal)
        .def("__add__", []
        (
            const fvMatrix<Type>& rhs,
            const fvMatrix<Type>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__add__", []
        (
            const fvMatrix<Type>& rhs,
            const tmp<fvMatrix<Type>>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__add__", []
        (
            const fvMatrix<Type>& rhs,
            const tmp<GeometricField<Type, fvPatchField, volMesh>>& lhs
        )
        {
            return rhs + lhs;
        })
        .def("__sub__", []
        (
            const fvMatrix<Type>& rhs,
            const fvMatrix<Type>& lhs
        )
        {
            return rhs - lhs;
        })
        .def("__sub__", []
        (
            const fvMatrix<Type>& rhs,
            const tmp<fvMatrix<Type>>& lhs
        )
        {
            return rhs - lhs;
        })
        .def("__sub__", []
        (
            const fvMatrix<Type>& rhs,
            const tmp<GeometricField<Type, fvPatchField, volMesh>>& lhs
        )
        {
            return rhs - lhs;
        })
        ;

    add_fvMatrix_eq<Type, fvMatrix<Type>>(fvMatrixClass);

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
