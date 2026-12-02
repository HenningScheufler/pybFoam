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

#include "bind_fvmesh.hpp"
#include "bind_time.hpp"
#include "bind_polymesh.hpp"
#include <memory>
#include <nanobind/make_iterator.h>
#include <stdexcept>
#include <string>

#include "volFields.H"
#include "surfaceFields.H"
#include "dynamicFvMesh.H"
#include "fvMesh.H"
#include "polyMesh.H"
#include "fvBoundaryMesh.H"
#include "fvPatch.H"
#include "IOobject.H"
#include "ITstream.H"
#include "ddtScheme.H"
#include "CrankNicolsonDdtScheme.H"

namespace Foam
{

namespace
{

    // The IOobject of the mesh of region `region` at the current time
    IOobject meshIO(const Time &time, const word &region)
    {
        return IOobject(region, time.timeName(), time, IOobject::MUST_READ);
    }

    // Completes the construction of a mesh read from disk; writes it if asked
    void initMesh(fvMesh &mesh, bool autoWrite)
    {
        mesh.init(true);
        if (autoWrite)
        {
            mesh.write();
        }
    }

} // namespace

    // The mesh of region `region` (constant/<region>/polyMesh), as
    // createNamedMesh.H builds it; polyMesh::defaultRegion is constant/polyMesh.
    fvMesh *createMesh(const Time &time, bool autoWrite, const word &region)
    {
        fvMesh *mesh(new fvMesh(meshIO(time, region), false));
        initMesh(*mesh, autoWrite);
        return mesh;
    }

    fvMesh *createMeshFromPolyMesh(polyMesh& polyMeshRef, bool autoWrite)
    {
        // Write the polyMesh to disk
        polyMeshRef.write();

        // Create fvMesh by reading from disk where polyMesh was written,
        // at the polyMesh's time and region
        return createMesh(polyMeshRef.time(), autoWrite, polyMeshRef.name());
    }

namespace
{

    // The fvSchemes ddt entry a solver has to branch on rather than just
    // apply: interFoam's alphaEqn.H builds the scheme named by `key`
    // (falling back to fvSchemes' `default`) and reads the Crank-Nicolson
    // off-centring coefficient off it. Returns (scheme name, ocCoeff); the
    // coefficient is a Function1 of time, so it is evaluated at the current
    // time and is 0 for every scheme that has none.
    nanobind::tuple ddtSchemeInfo(const fvMesh &mesh, const word &key)
    {
        ITstream is(mesh.ddtScheme(key));
        is.rewind();
        tmp<fv::ddtScheme<scalar>> tddt
        (
            fv::ddtScheme<scalar>::New(mesh, is)
        );
        const fv::ddtScheme<scalar>& ddt = tddt();
        scalar ocCoeff = 0;
        if (isType<fv::CrankNicolsonDdtScheme<scalar>>(ddt))
        {
            ocCoeff = refCast<const fv::CrankNicolsonDdtScheme<scalar>>(ddt).ocCoeff();
        }
        return nanobind::make_tuple(std::string(ddt.type()), ocCoeff);
    }

    // movePoints(points): move the mesh to new points, as a motion solver's
    // update does: the geometry and the mesh motion flux follow. Within one
    // time index the old-time points and volumes are kept, so moving back to
    // the points of the start of a time step restores that step's geometry
    // (re-solving a time step, e.g. an implicitly coupled one). The points
    // must be as many as mesh.nPoints() and the mesh's topology is unchanged.
    void movePointsChecked(fvMesh &mesh, const pointField& points)
    {
        if (points.size() != mesh.nPoints())
        {
            throw std::invalid_argument(
                "fvMesh.movePoints: got " + std::to_string(points.size())
                + " points, the mesh has " + std::to_string(mesh.nPoints()));
        }
        mesh.movePoints(points);
    }

} // namespace

}

namespace
{

namespace nb = nanobind;
using FvMeshClass = nb::class_<Foam::fvMesh>;

void bind_create_mesh(nb::module_ &m)
{
    m.def("createMesh",
        [](const Foam::Time& time, bool autoWrite, const std::string& region) {
            return Foam::createMesh(time, autoWrite, Foam::word(region));
        },
        nb::arg("time"), nb::arg("autoWrite") = false,
        nb::arg("region") = std::string(Foam::polyMesh::defaultRegion),
        nb::rv_policy::take_ownership,
        "Create the mesh of region `region` (constant/<region>/polyMesh; "
        "fields in <time>/<region>/, fvSchemes and fvSolution in "
        "system/<region>/) from a Time object");
}

void bind_fvBoundaryMesh(nb::module_ &m)
{
    nb::class_<Foam::fvBoundaryMesh>(m, "fvBoundaryMesh")
        .def("size", [](const Foam::fvBoundaryMesh& self) { return self.size(); })
        .def("__len__", [](const Foam::fvBoundaryMesh& self) { return self.size(); })
        .def("__getitem__", [](const Foam::fvBoundaryMesh& self, Foam::label i) -> const Foam::fvPatch& {
            return self[i];
        }, nb::rv_policy::reference_internal)
        .def("__iter__", [](const Foam::fvBoundaryMesh& self) {
            return nb::make_iterator(nb::type<Foam::fvBoundaryMesh>(), "iterator",
                self.begin(), self.end());
        }, nb::keep_alive<0, 1>())
        .def("findPatchID", [](const Foam::fvBoundaryMesh& self, const Foam::word& patchName) {
            return self.findPatchID(patchName);
        });
}

void bind_fvPatch(nb::module_ &m)
{
    nb::class_<Foam::fvPatch>(m, "fvPatch")
        .def("name", [](const Foam::fvPatch& self) -> const Foam::word& {
            return self.name();
        }, nb::rv_policy::reference)
        .def("size", [](const Foam::fvPatch& self) { return self.size(); })
        .def("start", [](const Foam::fvPatch& self) { return self.start(); })
        .def("index", [](const Foam::fvPatch& self) { return self.index(); })
        .def("coupled", [](const Foam::fvPatch& self) { return self.coupled(); });
}

void bind_fvmesh_construction(FvMeshClass &cls)
{
    cls
        .def("__init__", [](Foam::fvMesh* self, const Foam::Time& time, bool autoWrite,
                            const std::string& region) {
             new (self) Foam::fvMesh(Foam::meshIO(time, Foam::word(region)), false);
             Foam::initMesh(*self, autoWrite);
        }, nb::arg("time"), nb::arg("autoWrite") = false,
           nb::arg("region") = std::string(Foam::polyMesh::defaultRegion))
        .def_static("fromPolyMesh",
            [](Foam::polyMesh& polyMesh, bool autoWrite) {
                return Foam::createMeshFromPolyMesh(polyMesh, autoWrite);
            },
            nb::arg("polyMesh"), nb::arg("autoWrite") = false,
            nb::rv_policy::take_ownership,
            "Create fvMesh from polyMesh by writing to disk and reading back");
}

// Sizes, points, patches and the finite-volume geometry
void bind_fvmesh_geometry(FvMeshClass &cls)
{
    cls
        .def("nCells", [](const Foam::fvMesh& self)
        {
            return self.nCells();
        })
        .def("nFaces", [](const Foam::fvMesh& self)
        {
            return self.nFaces();
        })
        .def("nPoints", [](const Foam::fvMesh& self)
        {
            return self.nPoints();
        })
        .def("nInternalFaces", [](const Foam::fvMesh& self)
        {
            return self.nInternalFaces();
        })
        .def("points", [](const Foam::fvMesh& self) -> const Foam::pointField& {
            return self.points();
        }, nb::rv_policy::reference_internal)
        // The polyPatches (localPoints, meshPoints).
        .def("boundaryMesh", [](const Foam::fvMesh& self) -> const Foam::polyBoundaryMesh& {
            return self.boundaryMesh();
        }, nb::rv_policy::reference_internal)
        .def("time", &Foam::fvMesh::time, nb::rv_policy::reference)
        .def("C", &Foam::fvMesh::C, nb::rv_policy::reference)
        .def("V", [](const Foam::fvMesh &self) -> const Foam::Field<Foam::scalar>&
             { return static_cast<const Foam::Field<Foam::scalar>&>(self.V().field()); },
             nb::rv_policy::reference)
        .def("Cf", &Foam::fvMesh::Cf, nb::rv_policy::reference)
        .def("Sf", &Foam::fvMesh::Sf, nb::rv_policy::reference)
        .def("magSf", &Foam::fvMesh::magSf, nb::rv_policy::reference);
}

// What solvers read off the mesh: flux-required fields, ddt schemes, solver
// performance and the final-iteration flag; then the fv boundary and write()
void bind_fvmesh_solution(FvMeshClass &cls)
{
    cls
        .def("setFluxRequired", &Foam::fvMesh::setFluxRequired)
        .def("ddtSchemeInfo", &Foam::ddtSchemeInfo,
             nb::arg("key"),
             "The (scheme name, off-centring coefficient) of the fvSchemes ddt "
             "entry `key`, e.g. ddtSchemeInfo('ddt(alpha)') -> "
             "('CrankNicolson', 0.5). The coefficient is 0 for any scheme "
             "without one.")
        .def("solverPerformanceDict", [](const Foam::fvMesh &self)
             {
                #if OPENFOAM >= 2312
                    return &self.data().solverPerformanceDict();
                #else
                    return &self.solverPerformanceDict();
                #endif

            },
             nb::rv_policy::reference)
        .def("isFinalIteration", [](const Foam::fvMesh &self)
             {
                #if OPENFOAM >= 2312
                    return self.data().isFinalIteration();
                #else
                    return self.data().getOrDefault<bool>("finalIteration", false);
                #endif
             },
             "Whether solvers select the <field>Final solver settings")
        .def("setFinalIteration", [](Foam::fvMesh &self, bool on)
             {
                #if OPENFOAM >= 2312
                    self.data().setFinalIteration(on);
                #else
                    const_cast<Foam::data&>(self.data()).add("finalIteration", on, true);
                #endif
             },
             nb::arg("on"),
             "Mark the current iteration final so solvers pick the "
             "<field>Final solver settings (what pimpleControl::loop does)")
        .def("boundary", [](const Foam::fvMesh &self) -> const Foam::fvBoundaryMesh& {
            return self.boundary();
        }, nb::rv_policy::reference_internal)
        .def("write", [](Foam::fvMesh& self) { return self.write(); },
             "Write mesh to disk");
}

void bind_fvmesh_motion(FvMeshClass &cls)
{
    cls
        // dynamic mesh support. All four are virtual on polyMesh/fvMesh, so a
        // plain fvMesh answers false/false and a dynamicFvMesh answers for its
        // motion solver — the caller never has to know which it holds.
        .def("changing", [](Foam::fvMesh &self)
             { return self.changing(); })
        .def("moving", [](const Foam::fvMesh &self)
             { return self.moving(); })
        .def("topoChanging", [](const Foam::fvMesh &self)
             { return self.topoChanging(); })
        .def("dynamic", [](const Foam::fvMesh &self)
             { return self.dynamic(); })
        // The mesh motion (swept-volume) flux, i.e. native's mesh.phi(). Only
        // a moving mesh has one; fvMesh::phi() calls FatalError otherwise, so
        // guard the call site with moving() exactly as the solvers do.
        .def("phi", [](const Foam::fvMesh &self) -> const Foam::surfaceScalarField&
             { return self.phi(); }, nb::rv_policy::reference_internal)
        // See Foam::movePointsChecked above
        .def("movePoints", &Foam::movePointsChecked,
             nb::arg("points"),
             "Move the mesh to points (as many as nPoints()); keeps the old-time geometry "
             "within one time index");
}

void bind_dynamicFvMesh(nb::module_ &m)
{
    nb::class_<Foam::dynamicFvMesh, Foam::fvMesh>(m, "dynamicFvMesh")
        .def_static("New", [](
            const Foam::argList& args,
            const Foam::Time& runTime)
            -> std::shared_ptr<Foam::dynamicFvMesh>
        {
            // With multiple inheritance, a base pointer may be offset from the allocation start;
            // deleting it via a raw pointer is UB. shared_ptr keeps the correct deleter/address.
            return std::shared_ptr<Foam::dynamicFvMesh>(
                Foam::dynamicFvMesh::New(args, runTime).release()
            );
        })
        .def_static("New", [](const Foam::IOobject& io)
            -> std::shared_ptr<Foam::dynamicFvMesh>
        {
            return std::shared_ptr<Foam::dynamicFvMesh>(
                Foam::dynamicFvMesh::New(io).release()
            );
        },
        nb::arg("io"),
        "The mesh named io.name(), e.g. a region's: IOobject(region, "
        "time.timeName(), time, IOobject.MUST_READ). A moving mesh when "
        "constant/<region>/dynamicMeshDict selects one, else a static mesh.")
        // update(): let the mesh's motion solver (or topology changer) move it
        // for the current time; True if the mesh changed. Also bound as
        // updateMesh for existing callers.
        .def("update", &Foam::dynamicFvMesh::update,
             "Move (or change) the mesh for the current time; True if it changed")
        .def("updateMesh", &Foam::dynamicFvMesh::update)
        .def("controlledUpdateMesh", &Foam::dynamicFvMesh::controlledUpdate)
        .def("dynamic", &Foam::dynamicFvMesh::dynamic);
}

} // namespace

void bindFvMesh(nanobind::module_ &m)
{
    bind_create_mesh(m);
    bind_fvBoundaryMesh(m);
    bind_fvPatch(m);

    // The groups keep the original registration order: nanobind tries the
    // overloads of a method in the order they were registered
    FvMeshClass cls(m, "fvMesh");
    bind_fvmesh_construction(cls);
    bind_fvmesh_geometry(cls);
    bind_fvmesh_solution(cls);
    bind_fvmesh_motion(cls);

    bind_dynamicFvMesh(m);
}
