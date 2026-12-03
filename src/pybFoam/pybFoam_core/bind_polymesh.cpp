/*---------------------------------------------------------------------------*\
            Copyright (c) 2021, Henning Scheufler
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

#include "bind_polymesh.hpp"
#include <nanobind/ndarray.h>
#include <algorithm>
#include "polyMesh.H"
#include "polyBoundaryMesh.H"
#include "polyPatch.H"
#include "pointField.H"
#include "faceList.H"
#include "labelList.H"
#include "IOobject.H"
#include "fileName.H"
#include "cellShape.H"
#include "cellModel.H"
#include "Time.H"


namespace Foam
{

namespace
{

// Python [x, y, z] lists as a pointField
pointField toPointField(const std::vector<std::vector<double>>& points)
{
    pointField pts(points.size());
    for (size_t i = 0; i < points.size(); ++i) {
        pts[i] = Foam::vector(points[i][0], points[i][1], points[i][2]);
    }
    return pts;
}

// Python label lists as a labelList
labelList toLabelList(const std::vector<Foam::label>& labels)
{
    labelList result(labels.size());
    for (size_t i = 0; i < labels.size(); ++i) {
        result[i] = labels[i];
    }
    return result;
}

// Python lists of point labels as a faceList
faceList toFaceList(const std::vector<std::vector<Foam::label>>& faces)
{
    faceList fl(faces.size());
    for (size_t i = 0; i < faces.size(); ++i) {
        fl[i] = Foam::face(toLabelList(faces[i]));
    }
    return fl;
}

// (cell model name, point labels) pairs as cellShapes
cellShapeList toCellShapes(
    const std::vector<std::tuple<std::string, std::vector<Foam::label>>>& cells)
{
    cellShapeList shapes(cells.size());
    for (size_t i = 0; i < cells.size(); ++i) {
        const auto& [cell_type, nodes] = cells[i];
        const cellModel& model = cellModel::ref(Foam::word(cell_type));
        shapes[i].reset(model, toLabelList(nodes));
    }
    return shapes;
}

} // namespace

void createPolyMesh(
    polyMesh* self,
    const IOobject& io,
    const pointField& points,
    const faceList& faces,
    const labelList& owner,
    const labelList& neighbour,
    bool syncPar)
{
    new (self) polyMesh(io, pointField(points), faceList(faces), labelList(owner), labelList(neighbour), syncPar);
}

void createPolyMeshFromPython(
    polyMesh* self,
    const IOobject& io,
    const std::vector<std::vector<double>>& points,
    const std::vector<std::vector<Foam::label>>& faces,
    const std::vector<Foam::label>& owner,
    const std::vector<Foam::label>& neighbour,
    bool syncPar)
{
    new (self) polyMesh(
        io, toPointField(points), toFaceList(faces), toLabelList(owner), toLabelList(neighbour),
        syncPar);
}

void createPolyMeshFromCellShapes(
    polyMesh* self,
    const IOobject& io,
    const std::vector<std::vector<double>>& points,
    const std::vector<std::tuple<std::string, std::vector<Foam::label>>>& cells,
    const std::vector<std::tuple<std::string, std::vector<std::vector<Foam::label>>>>& boundaryPatches,
    const std::string& defaultPatchName,
    bool syncPar)
{
    const label nPatches = boundaryPatches.size();
    faceListList bFaces(nPatches);
    wordList patchNames(nPatches);
    wordList patchTypes(nPatches, polyPatch::typeName);

    for (label patchi = 0; patchi < nPatches; ++patchi) {
        const auto& [name, faces] = boundaryPatches[patchi];
        patchNames[patchi] = Foam::word(name);
        bFaces[patchi] = toFaceList(faces);
    }

    wordList patchPhysicalTypes(nPatches, polyPatch::typeName);

    new (self) polyMesh(
        io,
        toPointField(points),
        toCellShapes(cells),
        bFaces,
        patchNames,
        patchTypes,
        Foam::word(defaultPatchName),
        polyPatch::typeName,
        patchPhysicalTypes,
        syncPar
    );
}

// A numpy copy, shape (n, 3), that owns its data.
nanobind::ndarray<nanobind::numpy, scalar> vectorsToNumpy(const UList<vector>& values)
{
    const size_t n = values.size();
    auto* buffer = new scalar[3*n];
    for (size_t i = 0; i < n; ++i)
    {
        for (size_t c = 0; c < 3; ++c)
        {
            buffer[3*i + c] = values[i][c];
        }
    }
    nanobind::capsule owner(buffer, [](void* p) noexcept { delete[] static_cast<scalar*>(p); });
    size_t shape[2] = {n, 3};
    return nanobind::ndarray<nanobind::numpy, scalar>(buffer, 2, shape, owner);
}

// A numpy copy, shape (n,), that owns its data.
nanobind::ndarray<nanobind::numpy, label> labelsToNumpy(const labelUList& values)
{
    auto* buffer = new label[values.size()];
    std::copy(values.begin(), values.end(), buffer);
    nanobind::capsule owner(buffer, [](void* p) noexcept { delete[] static_cast<label*>(p); });
    size_t shape[1] = {size_t(values.size())};
    return nanobind::ndarray<nanobind::numpy, label>(buffer, 1, shape, owner);
}

} // namespace Foam

namespace
{

namespace nb = nanobind;
using PolyMeshClass = nb::class_<Foam::polyMesh>;

void bind_fileName_IOobject(nb::module_ &m)
{
    // fileName binding - simple string wrapper
    nb::class_<Foam::fileName>(m, "fileName")
        .def(nb::init<const std::string&>())
        .def(nb::init<const Foam::word&>())
        .def("__str__", [](const Foam::fileName& self) { return std::string(self); });
    // So an IOobject's instance can be given as a str or a Word, e.g. time.timeName().
    nb::implicitly_convertible<std::string, Foam::fileName>();
    nb::implicitly_convertible<Foam::word, Foam::fileName>();

    // IOobject bindings - bind enums first
    nb::class_<Foam::IOobject> ioobject(m, "IOobject");

    nb::enum_<Foam::IOobject::readOption>(ioobject, "readOption")
        .value("NO_READ", Foam::IOobject::NO_READ)
        .value("MUST_READ", Foam::IOobject::MUST_READ)
        .value("READ_IF_PRESENT", Foam::IOobject::READ_IF_PRESENT)
        .export_values();

    nb::enum_<Foam::IOobject::writeOption>(ioobject, "writeOption")
        .value("NO_WRITE", Foam::IOobject::NO_WRITE)
        .value("AUTO_WRITE", Foam::IOobject::AUTO_WRITE)
        .export_values();

    ioobject.def(nb::init<const Foam::word&, const Foam::fileName&, const Foam::Time&,
                      Foam::IOobject::readOption, Foam::IOobject::writeOption>(),
             nb::arg("name"), nb::arg("instance"), nb::arg("registry"),
             nb::arg("readOpt") = Foam::IOobject::NO_READ,
             nb::arg("writeOpt") = Foam::IOobject::NO_WRITE);
}

// The constructors; nanobind tries them in this order
void bind_polyMesh_construction(PolyMeshClass &cls)
{
    cls
        // Constructor from OpenFOAM types (low-level)
        .def("__init__", &Foam::createPolyMesh,
             nb::arg("io"), nb::arg("points"), nb::arg("faces"),
             nb::arg("owner"), nb::arg("neighbour"), nb::arg("syncPar") = true,
             "Create polyMesh from OpenFOAM types")
        // Constructor from Python types (low-level)
        .def("__init__", &Foam::createPolyMeshFromPython,
             nb::arg("io"), nb::arg("points"), nb::arg("faces"),
             nb::arg("owner"), nb::arg("neighbour"), nb::arg("syncPar") = true,
             "Create polyMesh from Python lists")
        // Constructor from cellShapes (high-level, handles orientation automatically)
        .def("__init__", &Foam::createPolyMeshFromCellShapes,
             nb::arg("io"), nb::arg("points"), nb::arg("cells"),
             nb::arg("boundaryPatches"), nb::arg("defaultPatchName") = "defaultFaces",
             nb::arg("syncPar") = true,
             "Create polyMesh from cellShapes (handles face orientation automatically)")
        .def("write", [](Foam::polyMesh& self) { return self.write(); });
}

// Sizes, the mesh's directories, and its points, faces and face cells
void bind_polyMesh_topology(PolyMeshClass &cls)
{
    cls
        .def("nCells", [](const Foam::polyMesh& self)
        {
            return self.nCells();
        })
        .def("nFaces", [](const Foam::polyMesh& self)
        {
            return self.nFaces();
        })
        .def("nPoints", [](const Foam::polyMesh& self)
        {
            return self.nPoints();
        })
        .def("nInternalFaces", [](const Foam::polyMesh& self)
        {
            return self.nInternalFaces();
        })
        .def("facesInstance", &Foam::polyMesh::facesInstance)
        .def_prop_ro("meshSubDir", [](const Foam::polyMesh& self) { return self.meshSubDir; })
        .def("boundaryMesh", &Foam::polyMesh::boundaryMesh, nb::rv_policy::reference)
        .def("points", [](const Foam::polyMesh& self) -> const Foam::pointField& {
            return self.points();
        }, nb::rv_policy::reference_internal)
        .def("faces", [](const Foam::polyMesh& self) -> const Foam::faceList& {
            return self.faces();
        }, nb::rv_policy::reference_internal)
        .def("owner", [](const Foam::polyMesh& self) -> const Foam::labelList& {
            return self.faceOwner();
        }, nb::rv_policy::reference_internal)
        .def("neighbour", [](const Foam::polyMesh& self) -> const Foam::labelList& {
            return self.faceNeighbour();
        }, nb::rv_policy::reference_internal);
}

void bind_polyMesh_patches(PolyMeshClass &cls)
{
    cls
        .def("removeBoundary", &Foam::polyMesh::removeBoundary, "Remove boundary patches from mesh")
        .def("addPatches", [](Foam::polyMesh& self, const std::vector<Foam::polyPatch*>& patches, bool validBoundary) {
            Foam::PtrList<Foam::polyPatch> patchList(patches.size());
            for (size_t i = 0; i < patches.size(); ++i) {
                patchList.set(i, patches[i]);
            }
            self.addPatches(patchList, validBoundary);
        }, nb::arg("patches"), nb::arg("validBoundary") = true);
}

void bind_polyBoundaryMesh(nb::module_ &m)
{
    nb::class_<Foam::polyBoundaryMesh>(m, "polyBoundaryMesh")
        .def("size", [](const Foam::polyBoundaryMesh& self) { return self.size(); })
        .def("__len__", [](const Foam::polyBoundaryMesh& self) { return self.size(); })
        .def("__getitem__", [](const Foam::polyBoundaryMesh& self, Foam::label i) -> const Foam::polyPatch& {
            return self[i];
        }, nb::rv_policy::reference_internal)
        .def("__iter__", [](const Foam::polyBoundaryMesh& self) {
            return nb::make_iterator(nb::type<Foam::polyBoundaryMesh>(), "iterator",
                self.begin(), self.end());
        }, nb::keep_alive<0, 1>())
        .def("findPatchID", [](const Foam::polyBoundaryMesh& self, const Foam::word& patchName) {
            return self.findPatchID(patchName);
        });
}

void bind_polyPatch(nb::module_ &m)
{
    nb::class_<Foam::polyPatch>(m, "polyPatch")
        .def("__init__", [](Foam::polyPatch* self, const Foam::word& name, Foam::label size, Foam::label start,
                         Foam::label index, const Foam::polyBoundaryMesh& bm, const Foam::word& patchType) {
            new (self) Foam::polyPatch(name, size, start, index, bm, patchType);
        }, nb::arg("name"), nb::arg("size"), nb::arg("start"), nb::arg("index"),
            nb::arg("boundaryMesh"), nb::arg("patchType"))
        .def("name", [](const Foam::polyPatch& self) -> const Foam::word& {
            return self.name();
        }, nb::rv_policy::reference)
        .def("size", [](const Foam::polyPatch& self) { return self.size(); })
        .def("start", [](const Foam::polyPatch& self) { return self.start(); })
        .def("type", [](const Foam::polyPatch& self) -> const Foam::word& {
            return self.type();
        }, nb::rv_policy::reference)
        // PrimitivePatch geometry, as numpy copies: OpenFOAM caches these on
        // the patch and clears the cache when the mesh moves, so a view would
        // dangle after the next movePoints().
        .def("localPoints", [](const Foam::polyPatch& self) {
            return Foam::vectorsToNumpy(self.localPoints());
        },
        "The patch's points, shape (nPoints, 3), in local point order (the "
        "order of meshPoints() and of a point field's patch values)")
        .def("meshPoints", [](const Foam::polyPatch& self) {
            return Foam::labelsToNumpy(self.meshPoints());
        },
        "The mesh point index of each local point, shape (nPoints,): "
        "localPoints() == mesh.points()[meshPoints()]")
        .def("faceCentres", [](const Foam::polyPatch& self) {
            return Foam::vectorsToNumpy(self.faceCentres());
        },
        "The patch's face centres, shape (size(), 3)");
}

} // namespace

void Foam::bindPolyMesh(nanobind::module_ &m)
{
    bind_fileName_IOobject(m);

    // The groups keep the original registration order: nanobind tries the
    // overloads of a method in the order they were registered
    PolyMeshClass cls(m, "polyMesh");
    bind_polyMesh_construction(cls);
    bind_polyMesh_topology(cls);
    bind_polyMesh_patches(cls);

    bind_polyBoundaryMesh(m);
    bind_polyPatch(m);
}
