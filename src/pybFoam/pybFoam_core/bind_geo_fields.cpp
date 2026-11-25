/*---------------------------------------------------------------------------*\
            Copyright (c) 2022-2026, Henning Scheufler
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

#include "bind_geo_fields.hpp"
#include "tmp.H"
#include "bound.H"
#include "localIOdictionary.H"
#include "pointFields.H"
#include "pointMesh.H"
#include "valuePointPatchField.H"

#include <stdexcept>
#include <type_traits>

namespace Foam
{

// The mesh a GeometricField lives on, from the fvMesh the Python API passes:
// the fvMesh itself for vol and surface fields, its (registered, demand-
// driven) pointMesh for point fields.
template<class GeoMesh>
const typename GeoMesh::Mesh& geoMeshOf(const fvMesh& mesh)
{
    if constexpr (std::is_same_v<GeoMesh, pointMesh>)
    {
        return pointMesh::New(mesh);
    }
    else
    {
        return mesh;
    }
}

template<class Type, template<class> class PatchField, class GeoMesh>
label patchIndex(const GeometricField<Type, PatchField, GeoMesh>& gf, const std::string& name)
{
    // fvMesh::boundary() and pointMesh::boundary() both index patches as the
    // polyBoundaryMesh does.
    const label patchId = gf.mesh().boundary().findPatchID(name);
    if (patchId == -1)
    {
        throw std::invalid_argument
        (
            gf.name() + ": no patch '" + name + "'"
        );
    }
    return patchId;
}

template<class Type, template<class> class PatchField, class GeoMesh>
Field<Type>& field(GeometricField<Type, PatchField, GeoMesh>& gf, const std::string& name)
{
    if (name == "internalField")
    {
        return gf.primitiveFieldRef();
    }
    auto& patchField = gf.boundaryFieldRef()[patchIndex(gf, name)];
    if constexpr (std::is_same_v<GeoMesh, pointMesh>)
    {
        // A point patch field only holds values if it is a valuePointPatchField
        // (fixedValue, calculated, ...); zeroGradient, slip, empty etc. take
        // theirs from the internal field at the patch's mesh points.
        auto* values = dynamic_cast<valuePointPatchField<Type>*>(&patchField);
        if (values == nullptr)
        {
            throw std::invalid_argument
            (
                gf.name() + ": point patch '" + name + "' is '" + patchField.type()
              + "', which holds no values; read them from the internal field at "
                "the patch's meshPoints()"
            );
        }
        return *values;
    }
    else
    {
        return patchField;
    }
}

template<class Type, template<class> class PatchField, class GeoMesh>
void field(GeometricField<Type, PatchField, GeoMesh>& gf, const std::string& name, const Field<Type>& f)
{
    if (name == "internalField")
    {
        gf.primitiveFieldRef() = f;
    }
    else
    {
        gf.boundaryFieldRef()[patchIndex(gf, name)] = f;
    }
}

// Values for a patch field's forced assignment from anything numpy reads as an
// array of shape (n,) for scalars or (n, nComponents) otherwise.
template<class Type>
Field<Type> arrayToField(nb::handle values, label n, const std::string& what)
{
    constexpr bool isScalar = std::is_same_v<Type, scalar>;
    constexpr size_t nComps = pTraits<Type>::nComponents;
    nb::object arr = nb::module_::import_("numpy").attr("ascontiguousarray")
    (
        values, nb::arg("dtype") = "float64"
    );
    auto a = nb::cast<nb::ndarray<const scalar, nb::c_contig, nb::device::cpu>>(arr);
    const bool shapeOk = isScalar
        ? (a.ndim() == 1 && a.shape(0) == size_t(n))
        : (a.ndim() == 2 && a.shape(0) == size_t(n) && a.shape(1) == nComps);
    if (!shapeOk)
    {
        std::string got = "(";
        for (size_t d = 0; d < a.ndim(); ++d)
        {
            got += (d ? ", " : "") + std::to_string(a.shape(d));
        }
        got += a.ndim() == 1 ? ",)" : ")";
        throw std::invalid_argument
        (
            what + ": got values of shape " + got + ", need (" + std::to_string(n)
          + (isScalar ? ",)" : ", " + std::to_string(nComps) + ")")
        );
    }
    Field<Type> f(n);
    const scalar* data = a.data();
    for (label i = 0; i < n; ++i)
    {
        if constexpr (isScalar)
        {
            f[i] = data[i];
        }
        else
        {
            for (size_t c = 0; c < nComps; ++c)
            {
                f[i][c] = data[i*nComps + c];
            }
        }
    }
    return f;
}

// Bind PatchField<Type> (fvPatchField, fvsPatchField, pointPatchField) with
// OpenFOAM's forced assignment, and GF::Boundary (boundaryFieldRef()) to reach it.
template<class Type, template<class> class PatchField, class GeoMesh>
void declare_patchfields
(
    nb::module_& m,
    nb::class_<GeometricField<Type, PatchField, GeoMesh>>& geofieldClass,
    const std::string& patchClassName
)
{
    using GF = GeometricField<Type, PatchField, GeoMesh>;
    using PF = PatchField<Type>;

    nb::class_<PF>(m, patchClassName.c_str(),
        "One patch's boundary condition of a geometric field, from "
        "field.boundaryFieldRef()[patch]. `pf == values` is OpenFOAM's forced "
        "assignment: it sets the patch values whatever the boundary condition, "
        "fixedValue included, and returns None. (Assigning field[patch] = values "
        "is OpenFOAM's `=`, which a fixedValue patch ignores.)")
    .def("__eq__", [](PF& self, const Field<Type>& values)
    {
        if (values.size() != self.size())
        {
            throw std::invalid_argument
            (
                "patch '" + std::string(self.patch().name()) + "': got "
              + std::to_string(values.size()) + " values, the patch has "
              + std::to_string(self.size())
            );
        }
        self == values;
    }, nb::arg("values"),
    "Forced assignment (OpenFOAM's ==) of one value per patch face (point for "
    "a point field); returns None. A point patch without values of its own "
    "(zeroGradient, slip, ...) ignores it, as in OpenFOAM.")
    .def("__eq__", [](PF& self, const Type& value) { self == value; },
         nb::arg("value"), "Forced assignment of a uniform value; returns None.")
    .def("__eq__", [](PF& self, const tmp<Field<Type>>& values)
    {
        self == arrayToField<Type>
        (
            nb::cast(values(), nb::rv_policy::reference), self.size(),
            "patch '" + std::string(self.patch().name()) + "'"
        );
    }, nb::arg("values"), "Forced assignment from a tmp field; returns None.")
    .def("__eq__", [](PF& self, nb::handle values)
    {
        self == arrayToField<Type>
        (
            values, self.size(), "patch '" + std::string(self.patch().name()) + "'"
        );
    }, nb::arg("values"),
    "Forced assignment from an array of shape (n,) or (n, nComponents); "
    "returns None.")
    .def("__ne__", [](const PF&, nb::handle) -> bool
    {
        throw nb::type_error
        (
            "patch fields do not compare: == is OpenFOAM's forced assignment"
        );
    })
    .def("__len__", [](const PF& self) { return self.size(); })
    .def("size", [](const PF& self) { return self.size(); })
    .def("name", [](const PF& self) { return std::string(self.patch().name()); })
    .def("type", [](const PF& self) { return std::string(self.type()); })
    .def("fixesValue", [](const PF& self) { return self.fixesValue(); })
    .def("coupled", [](const PF& self) { return self.coupled(); })
    ;

    nb::class_<typename GF::Boundary>(geofieldClass, "Boundary")
    .def("__len__", [](const typename GF::Boundary& self) { return self.size(); })
    .def("__getitem__", [](typename GF::Boundary& self, label patchi) -> PF&
    {
        if (patchi < 0 || patchi >= self.size())
        {
            throw nb::index_error();
        }
        return self[patchi];
    }, nb::rv_policy::reference_internal)
    .def("__getitem__", [](typename GF::Boundary& self, const std::string& name) -> PF&
    {
        forAll(self, patchi)
        {
            if (self[patchi].patch().name() == name)
            {
                return self[patchi];
            }
        }
        throw nb::key_error(("no patch '" + name + "'").c_str());
    }, nb::rv_policy::reference_internal)
    ;

    geofieldClass.def("boundaryFieldRef",
        [](GF& self) -> typename GF::Boundary& { return self.boundaryFieldRef(); },
        nb::rv_policy::reference_internal,
        "The patch fields, indexed by patch index or name. "
        "field.boundaryFieldRef()[patch] == values sets one patch's values "
        "whatever its boundary condition (OpenFOAM's forced assignment).");
}

template<class Type, template<class> class PatchField, class GeoMesh>
auto declare_geofields(nb::module_ &m, std::string className, std::string patchClassName) {
    using GF  = Foam::GeometricField<Type,   PatchField, GeoMesh>;
    using GFs = Foam::GeometricField<scalar, PatchField, GeoMesh>;
    constexpr bool isPoint = std::is_same_v<GeoMesh, pointMesh>;
    std::string tmp_className = "tmp_" + className;

    auto tmpGeofieldClass = nb::class_<tmp<GF>>(m, tmp_className.c_str())
    .def("__call__", [](tmp<GF>& self) -> const GF& { return self.cref(); },
         nb::rv_policy::reference_internal)
    .def("ref", [](tmp<GF>& self) -> GF& { return self.ref(); },
         nb::rv_policy::reference_internal)
    .def("__neg__", [](const tmp<GF>& self){ return -self; })
    .def("__add__", [](const tmp<GF>& self, const GF& vf2){ return self + vf2; })
    .def("__add__", [](const tmp<GF>& self, const tmp<GF>& vf2){ return self + vf2; })
    .def("__sub__", [](const tmp<GF>& self, const GF& vf2){ return self - vf2; })
    .def("__sub__", [](const tmp<GF>& self, const tmp<GF>& vf2){ return self - vf2; })
    .def("__mul__",  [](const tmp<GF>& self, const scalar& s){ return self * s; })
    .def("__rmul__", [](const tmp<GF>& self, const scalar& s){ return s * self; })
    // dimensioned operators
    .def("__mul__",     [](const tmp<GF>& self, const dimensioned<scalar>& ds){ return self * ds; })
    .def("__truediv__", [](const tmp<GF>& self, const dimensioned<scalar>& ds){ return self / ds; })
    ;

    auto geofieldClass = nb::class_<GF>(m, className.c_str())
    .def(nb::init<GF>())
    .def(nb::init<tmp<GF>>())
    .def(nb::init<const word&, tmp<GF>>())
    .def("correctBoundaryConditions", &GF::correctBoundaryConditions)
    .def_static("read_field", [](const fvMesh& mesh, std::string name)
    {
        GF* geoField = new GF(
            Foam::IOobject(name, mesh.time().timeName(), mesh,
                           Foam::IOobject::MUST_READ, Foam::IOobject::AUTO_WRITE),
            geoMeshOf<GeoMesh>(mesh)
        );
        mesh.objectRegistry::store(geoField);
        return geoField;
    },
    nb::rv_policy::reference,
    nb::arg("mesh"), nb::arg("name"))
    .def_static("read_field", [](const fvMesh& mesh, std::string name, bool register_in_mesh)
    {
        if (register_in_mesh)
        {
            throw std::runtime_error(
                "read_field(register=True) is the same as read_field() without the flag."
            );
        }
        return new GF(
            Foam::IOobject(name, mesh.time().timeName(), mesh,
                           Foam::IOobject::MUST_READ, Foam::IOobject::NO_WRITE,
                           false /*registerObject*/),
            geoMeshOf<GeoMesh>(mesh)
        );
    },
    nb::rv_policy::take_ownership,
    nb::arg("mesh"), nb::arg("name"), nb::arg("register"))
    // read_field(mesh, name, default=...): the READ_IF_PRESENT construction of
    // createUf.H / createUfIfPresent.H. Reads <time>/<name> if the file exists,
    // else copies `default` under `name`. Registered and AUTO_WRITE like native's;
    // Python owns the field and it leaves the registry when it is collected.
    .def_static("read_field", [](const fvMesh& mesh, std::string name, const GF& dflt)
    {
        return new GF(
            Foam::IOobject(name, mesh.time().timeName(), mesh,
                           Foam::IOobject::READ_IF_PRESENT, Foam::IOobject::AUTO_WRITE),
            dflt
        );
    },
    nb::rv_policy::take_ownership,
    nb::arg("mesh"), nb::arg("name"), nb::kw_only(), nb::arg("default"))
    .def_static("read_field", [](const fvMesh& mesh, std::string name, const tmp<GF>& dflt)
    {
        return new GF(
            Foam::IOobject(name, mesh.time().timeName(), mesh,
                           Foam::IOobject::READ_IF_PRESENT, Foam::IOobject::AUTO_WRITE),
            dflt
        );
    },
    nb::rv_policy::take_ownership,
    nb::arg("mesh"), nb::arg("name"), nb::kw_only(), nb::arg("default"))
    // A callable default runs only when the file is missing, so an expensive default
    // is not built for a case that has the file. Registered after the field overloads:
    // a tmp field is itself callable.
    .def_static("read_field", [className](const fvMesh& mesh, std::string name, nb::callable dflt)
    {
        Foam::IOobject io(name, mesh.time().timeName(), mesh,
                          Foam::IOobject::READ_IF_PRESENT, Foam::IOobject::AUTO_WRITE);
        if (io.typeHeaderOk<GF>(true))
        {
            return new GF(io, geoMeshOf<GeoMesh>(mesh));
        }
        nb::object result = dflt();
        GF* field = nullptr;
        if (nb::try_cast<GF*>(result, field) && field)
        {
            return new GF(io, *field);
        }
        tmp<GF>* tfield = nullptr;
        if (nb::try_cast<tmp<GF>*>(result, tfield) && tfield)
        {
            return new GF(io, *tfield);
        }
        throw nb::type_error(
            ("default must return a " + className + " or tmp_" + className).c_str()
        );
    },
    nb::rv_policy::take_ownership,
    nb::arg("mesh"), nb::arg("name"), nb::kw_only(), nb::arg("default"))
    // Reads the field file's internalField entry only. read_field() also constructs
    // every patch field, and a boundary condition that needs more than the file it is
    // written in (fan/fanPressure read a fan-curve table, coupled types need their
    // partner patch) aborts a read that only wants cell values.
    .def_static("read_internal_field", [](const fvMesh& mesh, std::string name)
    {
        // Not readContents(): that static helper only exists from v2406 on and
        // the constructor with registerObject=false reads without registering
        // just the same — keeps the build working back to v2312.
        const localIOdictionary fieldDict
        (
            Foam::IOobject(name, mesh.time().timeName(), mesh,
                           Foam::IOobject::MUST_READ, Foam::IOobject::NO_WRITE,
                           false /*registerObject*/),
            GF::typeName
        );
        return Foam::Field<Type>("internalField", fieldDict, GeoMesh::size(geoMeshOf<GeoMesh>(mesh)));
    },
    nb::arg("mesh"), nb::arg("name"))
    .def_static("from_registry", [](const fvMesh& mesh, std::string name)
    {
        return mesh.findObject<GF>(name);
    }, nb::rv_policy::reference)
    .def_static("list_objects", [](const fvMesh& mesh)
    {
        return mesh.names<GF>();
    })
    .def("internalField", [](GF& self) -> Foam::Field<Type>&
    {
        return self.primitiveFieldRef();
    }, nb::rv_policy::reference_internal)
    .def("__getitem__", [](GF& self, const std::string& name) -> Foam::Field<Type>&
    {
        return Foam::field(self, name);
    }, nb::rv_policy::reference_internal)
    .def("__setitem__", [](GF& self, const std::string& name, const Foam::Field<Type>& f)
    {
        Foam::field(self, name, f);
    })
    .def("__add__", [](const GF& self, const GF& vf2){ return self + vf2; })
    .def("__add__", [](const GF& self, const tmp<GF>& vf2){ return self + vf2; })
    .def("__sub__", [](const GF& self, const GF& vf2){ return self - vf2; })
    .def("__sub__", [](const GF& self, const tmp<GF>& vf2){ return self - vf2; })
    .def("__mul__",     [](const GF& self, const scalar& s){ return self * s; })
    .def("__rmul__",    [](const GF& self, const scalar& s){ return s * self; })
    .def("__truediv__", [](const GF& self, const scalar& s){ return self / s; })
    .def("__mul__",     [](const GF& self, const dimensioned<scalar>& ds){ return self * ds; })
    .def("__truediv__", [](const GF& self, const dimensioned<scalar>& ds){ return self / ds; })
    .def("__neg__", [](const GF& self){ return -self; })
    .def("assign", [](GF& self, const GF& vf2)     { self = vf2; })
    .def("assign", [](GF& self, const tmp<GF>& vf2){ self = vf2; })
    // f == other: OpenFOAM's forced assignment (operator==). It sets the cells
    // and every boundary patch, fixed-value ones too, where assign() is
    // OpenFOAM's `=`, which a fixedValue patch ignores. Like OpenFOAM it
    // assigns and returns None; old-time values are not touched. Restores a
    // field saved by copying it, e.g. volVectorField(U) at the start of a time
    // step that is solved again. is_operator: any other right-hand side gives
    // NotImplemented, so `f == None` or `f in fields` fall back to identity.
    .def("__eq__", [](GF& self, const GF& other){ self == tmp<GF>(other); },
         nb::is_operator(), nb::arg("other"),
         "Forced assignment (OpenFOAM's ==) of the cells and every patch, "
         "fixedValue ones included; returns None.")
    .def("__eq__", [](GF& self, const tmp<GF>& other){ self == other; },
         nb::is_operator(), nb::arg("other"),
         "Forced assignment (OpenFOAM's ==) of the cells and every patch, "
         "fixedValue ones included; returns None.")
    .def("__eq__", [](GF& self, const dimensioned<Type>& value){ self == value; },
         nb::is_operator(), nb::arg("value"),
         "Forced assignment (OpenFOAM's ==) of a uniform value to the cells and "
         "every patch; returns None.")
    // Python's default != calls __eq__ and negates it, which would assign.
    .def("__ne__", [](const GF&, const GF&) -> bool
         { throw nb::type_error("fields do not compare: == is OpenFOAM's forced assignment"); },
         nb::is_operator())
    .def("__ne__", [](const GF&, const tmp<GF>&) -> bool
         { throw nb::type_error("fields do not compare: == is OpenFOAM's forced assignment"); },
         nb::is_operator())
    .def("__ne__", [](const GF&, const dimensioned<Type>&) -> bool
         { throw nb::type_error("fields do not compare: == is OpenFOAM's forced assignment"); },
         nb::is_operator())
    // storePrevIter(): snapshot the current field as the previous-iteration
    // value that relax() blends against. SIMPLE field under-relaxation needs
    // this called before the field is updated (native solvers do it in
    // solutionControl::storePrevIterFields()); relax() fatal-errors without it.
    // Defined on every GeometricField, so bind it once here in the template.
    .def("storePrevIter", [](GF& self){ self.storePrevIter(); })
    // needReference(): true when no boundary patch fixes the field's value, so
    // its level is undetermined and a reference cell has to pin it. pEqn.H asks
    // this of the pressure before taking the flux relative to a moving mesh
    // around adjustPhi. Defined on every GeometricField, so bind it once here.
    .def("needReference", [](const GF& self){ return self.needReference(); })
    // fixesValue(): whether the patch's boundary condition pins the field's
    // value there. CorrectPhi and pcorr-style fields derive their BC types from
    // the pressure's answer per patch. Defined on every patch field, so bind it
    // once here in the template.
    .def("fixesValue", [](const GF& self, Foam::label patchi)
    {
        return self.boundaryField()[patchi].fixesValue();
    }, nb::arg("patchi"))
    .def("dimensions", [](const GF& self) -> const dimensionSet&
    {
        return self.dimensions();
    }, nb::rv_policy::reference_internal)
    // A registered zero-valued field with caller-chosen per-patch BC types —
    // the GeometricField(IOobject, mesh, dimensioned, wordList) constructor,
    // which pcorr-style work fields need (mixed zeroGradient/fixedValue BCs).
    .def_static("uniform",
        [](const std::string& name, const typename GeoMesh::Mesh& mesh,
           const dimensioned<Type>& value,
           const std::vector<std::string>& patchFieldTypes)
        {
            wordList types(patchFieldTypes.size());
            forAll(types, i)
            {
                types[i] = patchFieldTypes[i];
            }
            // thisDb(): a pointMesh is not itself a registry.
            return GF
            (
                IOobject(name, mesh.thisDb().time().timeName(), mesh.thisDb()),
                mesh,
                value,
                types
            );
        },
        nb::arg("name"), nb::arg("mesh"), nb::arg("value"),
        nb::arg("patchFieldTypes"))
    .def("mesh", [](const GF& self) -> const typename GeoMesh::Mesh&
    {
        return self.mesh();
    }, nb::rv_policy::reference)
    .def("name", [](const GF& self) -> std::string { return self.name(); })
    // oldTime(): stored old-time value (e.g. for fvm::ddt). Defined on every
    // GeometricField, so bind it once here in the template rather than
    // special-casing individual field types.
    .def("oldTime", [](GF& self) -> GF& { return self.oldTime(); },
         nb::rv_policy::reference_internal)
    // timeIndex(): the Time index the stored old-time value belongs to. oldTime()
    // rolls the current value into the old-time slot whenever the two disagree,
    // so a sub-cycle (which moves Time's index) has to set it explicitly — this
    // is what Foam::subCycleField does around a subCycle.
    .def("timeIndex", [](const GF& self) { return self.timeIndex(); })
    .def("setTimeIndex", [](GF& self, Foam::label index) { self.timeIndex() = index; },
         nb::arg("index"))
    ;

    // OpenFOAM's pointPatchField operators make field-field products and
    // field-dimensioned sums ambiguous or missing for scalar point fields, so
    // those are bound for every other field type only.
    if constexpr (!(isPoint && std::is_same_v<Type, scalar>))
    {
        tmpGeofieldClass
        .def("__mul__", [](const tmp<GF>& self, const GFs& vf2){ return self * vf2; })
        .def("__mul__", [](const tmp<GF>& self, const tmp<GFs>& vf2){ return self * vf2; })
        .def("__add__", [](const tmp<GF>& self, const dimensioned<Type>& ds){ return self + ds; })
        .def("__sub__", [](const tmp<GF>& self, const dimensioned<Type>& ds){ return self - ds; })
        ;
        geofieldClass
        .def("__mul__", [](const GF& self, const GFs& vf2){ return self * vf2; })
        .def("__mul__", [](const GF& self, const tmp<GFs>& vf2){ return self * vf2; })
        .def("__truediv__", [](const GF& self, const GFs& vf2){ return self / vf2; })
        .def("__truediv__", [](const GF& self, const tmp<GFs>& vf2){ return self / vf2; })
        .def("__add__", [](const GF& self, const dimensioned<Type>& ds){ return self + ds; })
        .def("__sub__", [](const GF& self, const dimensioned<Type>& ds){ return self - ds; })
        ;
    }

    if constexpr (!isPoint)
    {
        // These read the solution controls off the fvMesh (mesh().data()).
        geofieldClass
        .def("select", &GF::select)
        .def("relax", [](GF& self){ self.relax(); })
        .def("relax", [](GF& self, Foam::scalar relaxFactor){ self.relax(relaxFactor); })
        ;
    }

    declare_patchfields<Type, PatchField, GeoMesh>(m, geofieldClass, patchClassName);

    m.def("write", [](const GF& geofield){ geofield.write(); });

    return std::make_tuple(geofieldClass, tmpGeofieldClass);
}

}  // End namespace Foam


// Bind a unary free function and its tmp<> overload in one shot.
// Func(f) defers overload resolution to the call site, so the same line works
// for the field and its tmp<>. VolumeField<T>/SurfaceField<T> are the OpenFOAM
// aliases for GeometricField<T, fvPatchField, volMesh> / fvsPatchField, surfaceMesh.
#define DEFINE_UNARY(Name, FieldType, DataType, Func)                          \
    m.def(#Name, [](const FieldType<DataType>& f)      { return Func(f); });   \
    m.def(#Name, [](const tmp<FieldType<DataType>>& f) { return Func(f); })

void Foam::bindGeoFields(nb::module_& m)
{
    auto [vsf, tmp_vsf] = declare_geofields<scalar,fvPatchField, volMesh>(m, std::string("volScalarField"), std::string("fvPatchScalarField"));
    auto [vvf, tmp_vvf] = declare_geofields<vector,fvPatchField, volMesh>(m, std::string("volVectorField"), std::string("fvPatchVectorField"));
    auto [vtf, tmp_vtf] = declare_geofields<tensor,fvPatchField, volMesh>(m, std::string("volTensorField"), std::string("fvPatchTensorField"));
    auto [vstf, tmp_vstf] = declare_geofields<symmTensor,fvPatchField, volMesh>(m, std::string("volSymmTensorField"), std::string("fvPatchSymmTensorField"));

    // Extra tmp_volScalarField operators (Boussinesq buoyancy needs these).
    tmp_vsf
        .def("__truediv__", [](const tmp<volScalarField>& self, const volScalarField& rhs){ return self / rhs; })
        .def("__truediv__", [](const tmp<volScalarField>& self, const tmp<volScalarField>& rhs){ return self / rhs; })
        .def("__truediv__", [](const tmp<volScalarField>& self, const scalar& rhs){ return self / rhs; })
        .def("__rtruediv__", [](const tmp<volScalarField>& self, const scalar& lhs){ return lhs / self; })
        .def("__add__", [](const tmp<volScalarField>& self, const scalar& rhs)
        {
            return self + dimensionedScalar("s", self().dimensions(), rhs);
        })
        .def("__sub__", [](const tmp<volScalarField>& self, const scalar& rhs)
        {
            return self - dimensionedScalar("s", self().dimensions(), rhs);
        })
        .def("__mul__", [](const tmp<volScalarField>& self, const volVectorField& lhs){ return self * lhs; })
        .def("__mul__", [](const tmp<volScalarField>& self, const tmp<volVectorField>& lhs){ return self * lhs; })
        .def("__mul__", [](const tmp<volScalarField>& self, const volTensorField& lhs){ return self * lhs; })
        .def("__mul__", [](const tmp<volScalarField>& self, const tmp<volTensorField>& lhs){ return self * lhs; })
        ;

    vsf
        .def("__mul__", [](const volScalarField& self, const volVectorField& lhs){ return self * lhs; })
        .def("__mul__", [](const volScalarField& self, const tmp<volVectorField>& lhs){ return self * lhs; })
        .def("__mul__", [](const volScalarField& self, const volTensorField& lhs){ return self * lhs; })
        .def("__mul__", [](const volScalarField& self, const tmp<volTensorField>& lhs){ return self * lhs; })
        .def("__sub__", [](const volScalarField& self, const scalar& s)
        {
            return self - dimensionedScalar("s", self.dimensions(), s);
        })
        .def("__add__", [](const volScalarField& self, const scalar& s)
        {
            return self + dimensionedScalar("s", self.dimensions(), s);
        })
        .def("__rtruediv__", [](const volScalarField& self, const scalar& s){ return s / self; })
        ;

    auto [ssf, tmp_ssf] = declare_geofields<scalar,fvsPatchField, surfaceMesh>(m, std::string("surfaceScalarField"), std::string("fvsPatchScalarField"));

    tmp_ssf
        .def("__truediv__", [](const tmp<surfaceScalarField>& self, const surfaceScalarField& rhs){ return self / rhs; })
        .def("__truediv__", [](const tmp<surfaceScalarField>& self, const tmp<surfaceScalarField>& rhs){ return self / rhs; })
        .def("__truediv__", [](const tmp<surfaceScalarField>& self, const scalar& rhs){ return self / rhs; })
        ;

    auto [svf, tmp_svf] = declare_geofields<vector,fvsPatchField, surfaceMesh>(m, std::string("surfaceVectorField"), std::string("fvsPatchVectorField"));

    // Face-normal inner product — `mesh.Sf() & Uf`, the absolute flux interFoam
    // rebuilds from the mapped face velocity after a mesh move.
    svf
        .def("__and__", [](const surfaceVectorField& self, const surfaceVectorField& other){ return self & other; })
        .def("__and__", [](const surfaceVectorField& self, const tmp<surfaceVectorField>& other){ return self & other; })
        ;
    auto [stf, tmp_stf] = declare_geofields<tensor,fvsPatchField, surfaceMesh>(m, std::string("surfaceTensorField"), std::string("fvsPatchTensorField"));
    auto [sstf, tmp_sstf] = declare_geofields<symmTensor,fvsPatchField, surfaceMesh>(m, std::string("surfaceSymmTensorField"), std::string("fvsPatchSymmTensorField"));

    // Point fields live on the fvMesh's pointMesh (registered on the mesh and
    // built on first use), e.g. a motion solver's pointDisplacement.
    nb::class_<pointMesh>(m, "pointMesh")
        .def_static("New", [](const fvMesh& mesh) -> const pointMesh&
        {
            return pointMesh::New(mesh);
        }, nb::arg("mesh"), nb::rv_policy::reference, nb::keep_alive<0, 1>(),
        "The mesh's pointMesh, built and registered on first use")
        .def("size", [](const pointMesh& self) { return self.size(); },
             "Number of points")
        .def("__call__", [](const pointMesh& self) -> const polyMesh& { return self(); },
             nb::rv_policy::reference_internal, "The underlying polyMesh")
        ;
    auto [psf, tmp_psf] = declare_geofields<scalar, pointPatchField, pointMesh>
    (
        m, std::string("pointScalarField"), std::string("pointPatchScalarField")
    );
    auto [pvf, tmp_pvf] = declare_geofields<vector, pointPatchField, pointMesh>
    (
        m, std::string("pointVectorField"), std::string("pointPatchVectorField")
    );
    (void)psf; (void)tmp_psf; (void)pvf; (void)tmp_pvf;

    // suppress unused warnings for handles we don't extend further
    (void)vvf; (void)tmp_vvf; (void)vtf; (void)tmp_vtf;
    (void)vstf; (void)tmp_vstf; (void)ssf; (void)svf; (void)tmp_svf;
    (void)stf; (void)tmp_stf; (void)sstf; (void)tmp_sstf;

    // ---- Module-level free functions ----
    // mag — every vol component type plus surface scalar/vector/tensor.
    DEFINE_UNARY(mag, VolumeField,  scalar,     Foam::mag);
    DEFINE_UNARY(mag, VolumeField,  vector,     Foam::mag);
    DEFINE_UNARY(mag, VolumeField,  tensor,     Foam::mag);
    DEFINE_UNARY(mag, VolumeField,  symmTensor, Foam::mag);
    DEFINE_UNARY(mag, SurfaceField, scalar,     Foam::mag);
    DEFINE_UNARY(mag, SurfaceField, vector,     Foam::mag);
    DEFINE_UNARY(mag, SurfaceField, tensor,     Foam::mag);

    // pos0 — Heaviside step (x >= 0 ? 1 : 0); scalar vol + surface fields.
    // Building block for interface/band masks (e.g. the alpha Courant number).
    DEFINE_UNARY(pos0, VolumeField,  scalar, Foam::pos0);
    DEFINE_UNARY(pos0, SurfaceField, scalar, Foam::pos0);

    // magSqr — vol scalar/vector/tensor (not symmTensor).
    DEFINE_UNARY(magSqr, VolumeField, scalar, Foam::magSqr);
    DEFINE_UNARY(magSqr, VolumeField, vector, Foam::magSqr);
    DEFINE_UNARY(magSqr, VolumeField, tensor, Foam::magSqr);

    DEFINE_UNARY(sqr,  VolumeField, scalar, Foam::sqr);
    DEFINE_UNARY(sqrt, VolumeField, scalar, Foam::sqrt);
    DEFINE_UNARY(pow3, VolumeField, scalar, Foam::pow3);
    DEFINE_UNARY(pow6, VolumeField, scalar, Foam::pow6);

    DEFINE_UNARY(skew,       VolumeField, tensor, Foam::skew);
    DEFINE_UNARY(symm,       VolumeField, tensor, Foam::symm);
    DEFINE_UNARY(devTwoSymm, VolumeField, tensor, Foam::devTwoSymm);

    // dev2 takes two input types.
    DEFINE_UNARY(dev2, VolumeField, symmTensor, Foam::dev2);
    DEFINE_UNARY(dev2, VolumeField, tensor,     Foam::dev2);

    // T (transpose) — uses member function .T(), so kept inline.
    m.def("T", [](const volTensorField& f){ return f.T(); });
    m.def("T", [](const tmp<volTensorField>& f){ return f().T(); });

    // max/min — heterogeneous rhs types (scalar / dimensionedScalar / volScalarField).
    m.def("max", [](const volScalarField& f, const dimensionedScalar& s){ return Foam::max(f, s); });
    m.def("max", [](const volScalarField& f, const volScalarField& g){ return Foam::max(f, g); });
    m.def("max", [](const volScalarField& f, const scalar& s)
    {
        return Foam::max(f, dimensionedScalar("s", f.dimensions(), s));
    });
    m.def("max", [](const tmp<volScalarField>& f, const dimensionedScalar& s){ return Foam::max(f, s); });
    m.def("max", [](const tmp<volScalarField>& f, const scalar& s)
    {
        return Foam::max(f, dimensionedScalar("s", f().dimensions(), s));
    });
    m.def("min", [](const volScalarField& f, const dimensionedScalar& s){ return Foam::min(f, s); });
    m.def("min", [](const volScalarField& f, const volScalarField& g){ return Foam::min(f, g); });
    m.def("min", [](const volScalarField& f, const scalar& s)
    {
        return Foam::min(f, dimensionedScalar("s", f.dimensions(), s));
    });
    m.def("min", [](const tmp<volScalarField>& f, const scalar& s)
    {
        return Foam::min(f, dimensionedScalar("s", f().dimensions(), s));
    });

    // pow(field, scalar exponent)
    m.def("pow", [](const volScalarField& f, const scalar& exp)
    {
        return Foam::pow(f, dimensionedScalar("exp", dimless, exp));
    });
    m.def("pow", [](const tmp<volScalarField>& f, const scalar& exp)
    {
        return Foam::pow(f, dimensionedScalar("exp", dimless, exp));
    });

    // bound (mutates)
    m.def("bound", [](volScalarField& f, const dimensionedScalar& lower)
    {
        return Foam::bound(f, lower);
    });

    // Double inner product (tensor && symmTensor → scalar)
    m.def("doubleInner", [](const volTensorField& T, const volSymmTensorField& S){ return T && S; });
    m.def("doubleInner", [](const volTensorField& T, const tmp<volSymmTensorField>& S){ return T && S; });
}

#undef DEFINE_UNARY
