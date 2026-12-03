/*---------------------------------------------------------------------------*\
            Copyright (c) 2026, Henning Scheufler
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

Description
    Python binding for splitMeshRegions -cellZonesOnly [-overwrite].

    Ported from OpenFOAM-v2406
    applications/utilities/mesh/manipulation/splitMeshRegions/splitMeshRegions.C
        Copyright (C) 2011-2017 OpenFOAM Foundation
        Copyright (C) 2015-2024 OpenCFD Ltd.
    keeping only what the -cellZonesOnly path needs (no -blockedFaces,
    -useFaceZones, -addZones/-combineZones, -prefixRegion, -largestOnly,
    -insidePoint, -makeCellZones, -detectOnly). Additions: the interface
    patch type ("mappedWall", the utility's, or "wall"), and splitting the
    caller's fvMesh in memory, restoring its patches afterwards.

\*---------------------------------------------------------------------------*/

#include "bind_split_mesh_regions.hpp"
#include "mesh_utils.H"

#include <nanobind/stl/string.h>

#include <sstream>
#include <tuple>

#include "Time.H"
#include "fvMesh.H"
#include "fvMeshSubset.H"
#include "fvMeshTools.H"
#include "IOobjectList.H"
#include "volFields.H"
#include "surfaceFields.H"
#include "ReadFields.H"
#include "polyTopoChange.H"
#include "removeCells.H"
#include "edgeHashes.H"
#include "syncTools.H"
#include "topoSet.H"
#include "processorMeshes.H"
#include "mappedWallPolyPatch.H"
#include "wallPolyPatch.H"

namespace nb = nanobind;

namespace Foam
{

namespace
{

// * * * * * * * * * * * * * * * * Fields  * * * * * * * * * * * * * * * * * //

// splitMeshRegions.C subsetVolFields / subsetSurfaceFields (one template)
template<class GeoField>
void subsetFields
(
    const fvMesh& mesh,
    const fvMesh& subMesh,
    const labelList& cellMap,
    const labelList& faceMap,
    const labelHashSet& addedPatches
)
{
    const labelList patchMap(identity(mesh.boundaryMesh().size()));

    for (const GeoField& fld : mesh.objectRegistry::csorted<GeoField>())
    {
        Info<< "Mapping field " << fld.name() << endl;

        tmp<GeoField> tSubFld
        (
            fvMeshSubset::interpolate
            (
                fld,
                subMesh,
                patchMap,
                cellMap,
                faceMap
            )
        );

        // Hack: set value to 0 for introduced patches (since don't
        //       get initialised.
        forAll(tSubFld().boundaryField(), patchi)
        {
            if (addedPatches.found(patchi))
            {
                tSubFld.ref().boundaryFieldRef()[patchi] == Zero;
            }
        }

        // Store on subMesh
        GeoField* subFld = tSubFld.ptr();
        subFld->rename(fld.name());
        subFld->writeOpt(IOobject::AUTO_WRITE);
        subFld->store();
    }
}


// The field types the utility reads and splits, in the utility's order
// (all vol fields, then all surface fields). Each step below runs over
// every type in this order.
template<class... GeoFields>
struct GeoFieldTypes
{
    // Holds the fields read from the time directory. ReadFields registers
    // them on the mesh, so they must stay alive until the split is done.
    using Storage = std::tuple<PtrList<GeoFields>...>;

    static void read
    (
        const fvMesh& mesh,
        const IOobjectList& objects,
        Storage& storage
    )
    {
        (ReadFields(mesh, objects, std::get<PtrList<GeoFields>>(storage)), ...);
    }

    static void subset
    (
        const fvMesh& mesh,
        const fvMesh& subMesh,
        const mapPolyMesh& map,
        const labelHashSet& addedPatches
    )
    {
        (
            subsetFields<GeoFields>
            (
                mesh, subMesh, map.cellMap(), map.faceMap(), addedPatches
            ),
            ...
        );
    }
};

using SplitFieldTypes = GeoFieldTypes
<
    volScalarField,
    volVectorField,
    volSphericalTensorField,
    volSymmTensorField,
    volTensorField,
    surfaceScalarField,
    surfaceVectorField,
    surfaceSphericalTensorField,
    surfaceSymmTensorField,
    surfaceTensorField
>;


// * * * * * * * * * * * * * * * * Patches * * * * * * * * * * * * * * * * //

// Complete a patch reordering whose first nKept entries are set: the
// unset (-1) patches are moved to the end, where reorderPatches removes
// them (with their patch fields on the registered fields).
void removePatchesAfter(fvMesh& mesh, labelList& oldToNew, const label nKept)
{
    label newI = nKept;
    forAll(oldToNew, patchi)
    {
        if (oldToNew[patchi] == -1)
        {
            oldToNew[patchi] = newI++;
        }
    }

    fvMeshTools::reorderPatches(mesh, oldToNew, nKept, true);
}


// Delete the empty patches of a region mesh. Returns the number of patches
// kept; oldToNew is the reordering applied (kept patches first).
label deleteEmptyPatches(fvMesh& newMesh, labelList& oldToNew)
{
    const polyBoundaryMesh& newPatches = newMesh.boundaryMesh();
    newPatches.checkParallelSync(true);

    // Create reordering list to move patches-to-be-deleted to end
    oldToNew.setSize(newPatches.size());
    oldToNew = -1;
    label newI = 0;

    Info<< "Deleting empty patches" << endl;

    // Assumes all non-proc boundaries are on all processors!
    forAll(newPatches, patchi)
    {
        const polyPatch& pp = newPatches[patchi];

        if (!isA<processorPolyPatch>(pp) && returnReduceOr(pp.size()))
        {
            oldToNew[patchi] = newI++;
        }
    }

    // Same for processor patches (but need no reduction)
    forAll(newPatches, patchi)
    {
        const polyPatch& pp = newPatches[patchi];

        if (isA<processorPolyPatch>(pp) && pp.size())
        {
            oldToNew[patchi] = newI++;
        }
    }

    const label nNewPatches = newI;
    removePatchesAfter(newMesh, oldToNew, nNewPatches);
    return nNewPatches;
}


// Remove the patches not named in patchNames (the interface patches
// addRegionPatches added), with their patch fields on the registered fields
void removeAddedPatches(fvMesh& mesh, const wordList& patchNames)
{
    const polyBoundaryMesh& patches = mesh.boundaryMesh();
    if (patches.size() == patchNames.size())
    {
        return;
    }

    labelList oldToNew(patches.size(), -1);
    label nKeptPatches = 0;
    forAll(patches, patchi)
    {
        if (patchNames.found(patches[patchi].name()))
        {
            oldToNew[patchi] = nKeptPatches++;
        }
    }

    removePatchesAfter(mesh, oldToNew, nKeptPatches);
}


// The interface patch 'name' sampling 'samplePatch' in 'sampleRegion'
// (a mappedWall, as the utility), or a plain wall without mapped info.
autoPtr<polyPatch> newInterfacePatch
(
    const polyBoundaryMesh& patches,
    const word& name,
    const word& sampleRegion,
    const word& samplePatch,
    const bool mappedInterfaces
)
{
    if (!mappedInterfaces)
    {
        return autoPtr<polyPatch>
        (
            new wallPolyPatch
            (
                name,
                0,                  // overridden
                0,                  // overridden
                0,                  // overridden
                patches,
                wallPolyPatch::typeName
            )
        );
    }

    return autoPtr<polyPatch>
    (
        new mappedWallPolyPatch
        (
            name,
            0,                  // overridden
            0,                  // overridden
            0,                  // overridden
            sampleRegion,
            mappedPatchBase::NEARESTPATCHFACE,
            samplePatch,
            point::zero,        // offset
            patches
        )
    );
}


// Create for every region-region interface with non-zero size two patches.
// First one is for minimumregion to maximumregion.
// Note that patches get created in same order on all processors (if parallel)
// since looping over synchronised 'interfaces'.
// With mappedInterfaces false the patches are plain walls (no mapped info).
// Returns per interface the index of its first patch (the second is +1).
labelList addRegionPatches
(
    fvMesh& mesh,
    const wordList& regionNames,
    const edgeList& interfaces,
    const List<Pair<word>>& interfaceNames,
    const bool mappedInterfaces
)
{
    Info<< nl << "Adding patches" << nl << endl;

    labelList interfacePatches(interfaces.size());

    auto addPatch = [&]
    (
        const word& name,
        const word& sampleRegion,
        const word& samplePatch
    )
    {
        autoPtr<polyPatch> patch
        (
            newInterfacePatch
            (
                mesh.boundaryMesh(),
                name,
                sampleRegion,
                samplePatch,
                mappedInterfaces
            )
        );

        return fvMeshTools::addPatch
        (
            mesh,
            patch(),
            dictionary(),   //optional per field value
            fvPatchFieldBase::calculatedType(),
            true            //validBoundary
        );
    };

    forAll(interfaces, interI)
    {
        const edge& e = interfaces[interI];
        const Pair<word>& names = interfaceNames[interI];

        interfacePatches[interI] =
            addPatch(names[0], regionNames[e[1]], names[1]);
        addPatch(names[1], regionNames[e[0]], names[0]);

        Info<< "For interface between region " << regionNames[e[0]]
            << " and " << regionNames[e[1]] << " added patches" << endl
            << "    " << interfacePatches[interI]
            << "\t" << mesh.boundaryMesh()[interfacePatches[interI]].name()
            << endl
            << "    " << interfacePatches[interI]+1
            << "\t" << mesh.boundaryMesh()[interfacePatches[interI]+1].name()
            << endl;
    }
    return interfacePatches;
}


// * * * * * * * * * * * * * * * Interfaces  * * * * * * * * * * * * * * * * //

// Per boundary face the region of the cell on the other side: the owner's
// own region, swapped across coupled (processor/cyclic) patches.
labelList neighbourRegionOfBoundaryFaces
(
    const polyMesh& mesh,
    const labelList& cellRegion
)
{
    labelList coupledRegion(mesh.nBoundaryFaces());

    forAll(coupledRegion, i)
    {
        label celli = mesh.faceOwner()[i+mesh.nInternalFaces()];
        coupledRegion[i] = cellRegion[celli];
    }
    syncTools::swapBoundaryFaceList(mesh, coupledRegion);

    return coupledRegion;
}


// Call fn(facei, ownRegion, neiRegion) for every face between two regions:
// internal faces first, then the (coupled) boundary faces.
template<class FaceFunction>
void forAllInterRegionFaces
(
    const polyMesh& mesh,
    const labelList& cellRegion,
    const labelList& coupledRegion,
    const FaceFunction& fn
)
{
    forAll(mesh.faceNeighbour(), facei)
    {
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = cellRegion[mesh.faceNeighbour()[facei]];

        if (ownRegion != neiRegion)
        {
            fn(facei, ownRegion, neiRegion);
        }
    }

    forAll(coupledRegion, i)
    {
        label facei = i+mesh.nInternalFaces();
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = coupledRegion[i];

        if (ownRegion != neiRegion)
        {
            fn(facei, ownRegion, neiRegion);
        }
    }
}


// The interface between two regions, as (lower, higher) region
edge interfaceEdge(const label ownRegion, const label neiRegion)
{
    return edge(min(ownRegion, neiRegion), max(ownRegion, neiRegion));
}


// Increment the face count of the (zoneID) interface between two regions
void addToInterface
(
    const label zoneID,
    const label ownRegion,
    const label neiRegion,
    EdgeMap<Map<label>>& regionsToSize
)
{
    // Inserts the interface (and the zone, with count 0) when new
    ++regionsToSize(interfaceEdge(ownRegion, neiRegion))(zoneID, 0);
}


// Add the per-zone face counts of one interface from another processor
void addZoneSizes(Map<label>& masterInfo, const Map<label>& slaveInfo)
{
    forAllConstIters(slaveInfo, iter)
    {
        const label zoneID = iter.key();
        const label slaveSize = iter.val();

        auto zoneIter = masterInfo.find(zoneID);
        if (zoneIter.good())
        {
            *zoneIter += slaveSize;
        }
        else
        {
            masterInfo.insert(zoneID, slaveSize);
        }
    }
}


// Sum the interface sizes of all processors on the master
void gatherInterfaceSizes(EdgeMap<Map<label>>& regionsToSize)
{
    if (!UPstream::parRun())
    {
        return;
    }

    if (!UPstream::master())
    {
        // send to master. The stream form, not OPstream::send, which
        // OpenFOAM v2312 does not have
        OPstream toMaster(UPstream::commsTypes::scheduled, UPstream::masterNo());
        toMaster << regionsToSize;
        return;
    }

    // Receive and add to my sizes
    for (const int proci : UPstream::subProcs())
    {
        EdgeMap<Map<label>> slaveSizes;
        {
            IPstream fromSlave(UPstream::commsTypes::scheduled, proci);
            fromSlave >> slaveSizes;
        }

        forAllConstIters(slaveSizes, slaveIter)
        {
            auto masterIter = regionsToSize.find(slaveIter.key());

            if (masterIter.good())
            {
                // Same inter-region
                addZoneSizes(*masterIter, *slaveIter);
            }
            else
            {
                regionsToSize.insert(slaveIter.key(), *slaveIter);
            }
        }
    }
}


// The region-region interfaces, numbered in the same order on all processors
struct RegionInterfaces
{
    // Per interface the two regions on either side (lower first)
    edgeList interfaces;
    // Per interface its two patch names: (lower_to_higher, higher_to_lower)
    List<Pair<word>> interfaceNames;
    // Per interface the (global) number of faces
    labelList interfaceSizes;
    // Per mesh face the interface it is on, or -1
    labelList faceToInterface;
};


// Number the interfaces of the global sizes (one per region pair and zone)
// and name them. Returns region pair to zone to interface number.
EdgeMap<Map<label>> numberInterfaces
(
    const EdgeMap<Map<label>>& regionsToSize,
    const wordList& regionNames,
    RegionInterfaces& result
)
{
    label nInterfaces = 0;
    forAllConstIters(regionsToSize, iter)
    {
        nInterfaces += iter.val().size();
    }

    result.interfaces.setSize(nInterfaces);
    result.interfaceNames.setSize(nInterfaces);
    result.interfaceSizes.setSize(nInterfaces);
    EdgeMap<Map<label>> regionsToInterface(nInterfaces);

    nInterfaces = 0;
    forAllConstIters(regionsToSize, iter)
    {
        const edge& e = iter.key();
        const word& name0 = regionNames[e[0]];
        const word& name1 = regionNames[e[1]];

        forAllConstIters(iter.val(), infoIter)
        {
            result.interfaces[nInterfaces] = e;
            result.interfaceNames[nInterfaces] = Pair<word>
            (
                name0 + "_to_" + name1,
                name1 + "_to_" + name0
            );
            result.interfaceSizes[nInterfaces] = infoIter();
            regionsToInterface(e).insert(infoIter.key(), nInterfaces);

            nInterfaces++;
        }
    }

    return regionsToInterface;
}


// Get region-region interface name and sizes (without -useFaceZones, so
// every interface has zoneID -1).
// Returns interfaces as straight list for looping in identical order.
RegionInterfaces getInterfaceSizes
(
    const polyMesh& mesh,
    const labelList& cellRegion,
    const wordList& regionNames
)
{
    const label zoneID = -1;

    const labelList coupledRegion
    (
        neighbourRegionOfBoundaryFaces(mesh, cellRegion)
    );

    // From region-region to faceZone (or -1) to number of faces.
    EdgeMap<Map<label>> regionsToSize;
    forAllInterRegionFaces
    (
        mesh, cellRegion, coupledRegion,
        [&](const label, const label ownRegion, const label neiRegion)
        {
            addToInterface(zoneID, ownRegion, neiRegion, regionsToSize);
        }
    );

    gatherInterfaceSizes(regionsToSize);
    Pstream::broadcast(regionsToSize);

    // Now we have the global sizes of all inter-regions.
    // Invert this on master and distribute.
    RegionInterfaces result;
    EdgeMap<Map<label>> regionsToInterface
    (
        numberInterfaces(regionsToSize, regionNames, result)
    );

    // Consistent interface information for all processors
    Pstream::broadcasts
    (
        UPstream::worldComm,
        result.interfaces,
        result.interfaceNames,
        result.interfaceSizes,
        regionsToInterface
    );

    // Mark all inter-region faces.
    result.faceToInterface.setSize(mesh.nFaces(), -1);
    forAllInterRegionFaces
    (
        mesh, cellRegion, coupledRegion,
        [&](const label facei, const label ownRegion, const label neiRegion)
        {
            result.faceToInterface[facei] =
                regionsToInterface[interfaceEdge(ownRegion, neiRegion)][zoneID];
        }
    );

    return result;
}


// * * * * * * * * * * * * * * * Region meshes * * * * * * * * * * * * * * //

// What every region of the split needs of the (patched) base mesh
struct RegionSplit
{
    const fvMesh& mesh;
    // Per cell the region (cellZone) it belongs to
    const labelList& cellRegion;
    const wordList& regionNames;
    // Per mesh face the interface it is on, or -1
    const labelList& faceToInterface;
    // Per interface its first patch on mesh (the second is +1)
    const labelList& interfacePatches;
};


// Select all cells not in the region
labelList getNonRegionCells(const labelList& cellRegion, const label regionI)
{
    DynamicList<label> nonRegionCells(cellRegion.size());
    forAll(cellRegion, celli)
    {
        if (cellRegion[celli] != regionI)
        {
            nonRegionCells.append(celli);
        }
    }
    return nonRegionCells.shrink();
}


// The patch an exposed (inter-region) face of region regionI goes to: the
// first patch of its interface (lower_to_higher) when regionI is the lower
// region, else the second.
label exposedFacePatch
(
    const RegionSplit& split,
    const labelList& coupledRegion,
    const label regionI,
    const label facei
)
{
    const fvMesh& mesh = split.mesh;
    label interfacei = split.faceToInterface[facei];

    label ownRegion = split.cellRegion[mesh.faceOwner()[facei]];
    label neiRegion =
    (
        mesh.isInternalFace(facei)
      ? split.cellRegion[mesh.faceNeighbour()[facei]]
      : coupledRegion[facei-mesh.nInternalFaces()]
    );

    // Check which side is being kept - determines which of the two
    // patches will be used.

    label otherRegion = -1;

    if (ownRegion == regionI && neiRegion != regionI)
    {
        otherRegion = neiRegion;
    }
    else if (ownRegion != regionI && neiRegion == regionI)
    {
        otherRegion = ownRegion;
    }
    else
    {
        FatalErrorInFunction
            << "Exposed face:" << facei
            << " fc:" << mesh.faceCentres()[facei]
            << " has owner region " << ownRegion
            << " and neighbour region " << neiRegion
            << " when handling region:" << regionI
            << exit(FatalError);
    }

    // Find the patch.
    const label patchi = split.interfacePatches[interfacei];
    return (regionI < otherRegion ? patchi : patchi+1);
}


// Create mesh for region.
autoPtr<mapPolyMesh> createRegionMesh
(
    const RegionSplit& split,
    const label regionI,
    autoPtr<fvMesh>& newMesh
)
{
    const fvMesh& mesh = split.mesh;
    const word& regionName = split.regionNames[regionI];

    // Create dummy system/fv*
    fvMeshTools::createDummyFvMeshFiles(mesh, regionName, true);

    const labelList coupledRegion
    (
        neighbourRegionOfBoundaryFaces(mesh, split.cellRegion)
    );

    // Topology change container. Start off from existing mesh.
    polyTopoChange meshMod(mesh);

    // Cell remover engine
    removeCells cellRemover(mesh);

    // Select all but region cells
    labelList cellsToRemove(getNonRegionCells(split.cellRegion, regionI));

    // Find out which faces will get exposed. Note that this
    // gets faces in mesh face order. So both regions will get same
    // face in same order (important!)
    labelList exposedFaces = cellRemover.getExposedFaces(cellsToRemove);

    labelList exposedPatchIDs(exposedFaces.size());
    forAll(exposedFaces, i)
    {
        exposedPatchIDs[i] =
            exposedFacePatch(split, coupledRegion, regionI, exposedFaces[i]);
    }

    // Remove faces
    cellRemover.setRefinement
    (
        cellsToRemove,
        exposedFaces,
        exposedPatchIDs,
        meshMod
    );

    return meshMod.makeMesh
    (
        newMesh,
        IOobject
        (
            regionName,
            mesh.time().timeName(),
            mesh.time(),
            IOobject::READ_IF_PRESENT,  // read fv* if present
            IOobject::AUTO_WRITE
        ),
        mesh
    );
}


// The set of all interface patches added to the base mesh (both per
// interface)
labelHashSet addedPatchSet(const labelList& interfacePatches)
{
    labelHashSet addedPatches(2*interfacePatches.size());
    forAll(interfacePatches, interfacei)
    {
        addedPatches.insert(interfacePatches[interfacei]);
        addedPatches.insert(interfacePatches[interfacei]+1);
    }
    return addedPatches;
}


// Per region face the base mesh face + 1, negated when the face is flipped
// (the owner changed). See decomposePar.
labelList faceRegionAddressing
(
    const fvMesh& mesh,
    const fvMesh& newMesh,
    const mapPolyMesh& map
)
{
    labelList addressing(newMesh.nFaces());
    forAll(addressing, facei)
    {
        // face + turning index. (see decomposePar)
        // Is the face pointing in the same direction?
        label oldFacei = map.faceMap()[facei];

        if
        (
            map.cellMap()[newMesh.faceOwner()[facei]]
         == mesh.faceOwner()[oldFacei]
        )
        {
            addressing[facei] = oldFacei+1;
        }
        else
        {
            addressing[facei] = -(oldFacei+1);
        }
    }
    return addressing;
}


// Per kept region patch the base mesh patch, or -1 for an interface patch
labelList boundaryRegionAddressing
(
    const labelList& oldToNew,
    const label nNewPatches,
    const labelHashSet& addedPatches
)
{
    labelList addressing(nNewPatches, -1);
    forAll(oldToNew, i)
    {
        if (addedPatches.found(i))
        {
            continue;
        }

        label newI = oldToNew[i];
        if (newI >= 0 && newI < nNewPatches)
        {
            addressing[newI] = i;
        }
    }
    return addressing;
}


// Write one <x>RegionAddressing file (in the region's polyMesh) mapping the
// region's 'what' (points, faces, ...) back to the base mesh
void writeRegionAddressing
(
    const fvMesh& newMesh,
    const word& name,
    const labelUList& addressing,
    const label regionI,
    const char* what
)
{
    labelIOList addressingIO
    (
        IOobject
        (
            name,
            newMesh.facesInstance(),
            polyMesh::meshSubDir,
            newMesh,
            IOobject::NO_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        ),
        addressing
    );
    Info<< "Writing map " << addressingIO.name()
        << " from region" << regionI
        << " " << what << " back to base mesh." << endl;
    addressingIO.write();
}


// Write the region mesh (without the base mesh's sets and processor files)
void writeRegionMesh(fvMesh& newMesh, const word& newMeshInstance)
{
    Info<< "Writing new mesh" << endl;

    newMesh.setInstance(newMeshInstance);
    newMesh.write();
    topoSet::removeFiles(newMesh);
    processorMeshes::removeFiles(newMesh);
}


// Returns the written region's mesh statistics (MeshUtils::extractMeshStats)
// plus its name. Without -prefixRegion.
nb::dict createAndWriteRegion
(
    const RegionSplit& split,
    const label regionI,
    const word& newMeshInstance
)
{
    Info<< "Creating mesh for region " << regionI
        << ' ' << split.regionNames[regionI] << endl;

    autoPtr<fvMesh> newMesh;
    autoPtr<mapPolyMesh> map = createRegionMesh(split, regionI, newMesh);

    // Make map of all added patches
    const labelHashSet addedPatches(addedPatchSet(split.interfacePatches));

    Info<< "Mapping fields" << endl;

    // Map existing fields
    newMesh().updateMesh(map());

    // Add subsetted fields
    SplitFieldTypes::subset(split.mesh, newMesh(), map(), addedPatches);

    labelList oldToNew;
    const label nNewPatches = deleteEmptyPatches(newMesh(), oldToNew);

    writeRegionMesh(newMesh(), newMeshInstance);

    // Write addressing files like decomposePar
    Info<< "Writing addressing to base mesh" << endl;

    writeRegionAddressing
    (
        newMesh(), "pointRegionAddressing", map().pointMap(), regionI,
        "points"
    );
    writeRegionAddressing
    (
        newMesh(), "faceRegionAddressing",
        faceRegionAddressing(split.mesh, newMesh(), map()), regionI,
        "faces"
    );
    writeRegionAddressing
    (
        newMesh(), "cellRegionAddressing", map().cellMap(), regionI,
        "cells"
    );
    writeRegionAddressing
    (
        newMesh(), "boundaryRegionAddressing",
        boundaryRegionAddressing(oldToNew, nNewPatches, addedPatches),
        regionI,
        "boundary"
    );

    nb::dict stats = MeshUtils::extractMeshStats(newMesh());
    stats["name"] = nb::cast(std::string(split.regionNames[regionI]));
    return stats;
}


// * * * * * * * * * * * * * * * * Regions * * * * * * * * * * * * * * * * //

// splitMeshRegions.C getClusterID, for the identity clustering of
// makeClusters (one region per cellZone), without the neighbour IDs.
labelList getZoneID(const polyMesh& mesh)
{
    const cellZoneMesh& cellZones = mesh.cellZones();

    labelList clusterID(mesh.nCells(), -1);

    forAll(cellZones, zoneI)
    {
        const cellZone& cz = cellZones[zoneI];

        forAll(cz, i)
        {
            label celli = cz[i];
            if (clusterID[celli] == -1)
            {
                clusterID[celli] = zoneI;
                continue;
            }

            FatalErrorInFunction
                << "Cell " << celli << " with cell centre "
                << mesh.cellCentres()[celli]
                << " is multiple zones. This is not allowed." << endl
                << "It is in zone " << cellZones[clusterID[celli]].name()
                << " and in zone " << cellZones[zoneI].name()
                << exit(FatalError);
        }
    }

    return clusterID;
}


// Per cell its region: the index of its cellZone. Every cell must be in
// exactly one cellZone.
labelList getCellRegions(const fvMesh& mesh)
{
    Info<< "Using current cellZones to split mesh into regions."
        << " This requires all"
        << " cells to be in one and only one cellZone." << nl << endl;

    // makeClusters without -addZones/-combineZones: one region per cellZone
    labelList cellRegion(getZoneID(mesh));

    label unzonedCelli = cellRegion.find(-1);
    if (unzonedCelli != -1)
    {
        FatalErrorInFunction
            << "For the cellZonesOnly option all cells "
            << "have to be in a cellZone." << endl
            << "Cell " << unzonedCelli
            << " at" << mesh.cellCentres()[unzonedCelli]
            << " is not in a cellZone. There might be more unzoned cells."
            << exit(FatalError);
    }
    return cellRegion;
}


void writeCellToRegion(const fvMesh& mesh, const labelList& cellRegion)
{
    // Write to manual decomposition option
    {
        labelIOList cellToRegion
        (
            IOobject
            (
                "cellToRegion",
                mesh.facesInstance(),
                mesh,
                IOobject::NO_READ,
                IOobject::NO_WRITE,
                IOobject::NO_REGISTER
            ),
            cellRegion
        );
        cellToRegion.write();

        Info<< "Writing region per cell file (for manual decomposition) to "
            << cellToRegion.objectPath() << nl << endl;
    }
    // Write for postprocessing
    {
        volScalarField cellToRegion
        (
            IOobject
            (
                "cellToRegion",
                mesh.time().timeName(),
                mesh,
                IOobject::NO_READ,
                IOobject::NO_WRITE,
                IOobject::NO_REGISTER
            ),
            mesh,
            dimensionedScalar(dimless, Zero),
            fvPatchFieldBase::zeroGradientType()
        );
        forAll(cellRegion, celli)
        {
            cellToRegion[celli] = cellRegion[celli];
        }
        cellToRegion.write();

        Info<< "Writing region per cell as volScalarField to "
            << cellToRegion.objectPath() << nl << endl;
    }
}


// Print the (global) number of cells per region
void printRegionSizes(const labelList& cellRegion, const label nCellRegions)
{
    labelList regionSizes(nCellRegions, Zero);

    forAll(cellRegion, celli)
    {
        regionSizes[cellRegion[celli]]++;
    }
    forAll(regionSizes, regionI)
    {
        reduce(regionSizes[regionI], sumOp<label>());
    }

    Info<< "Region\tCells" << nl
        << "------\t-----" << endl;

    forAll(regionSizes, regionI)
    {
        Info<< regionI << '\t' << regionSizes[regionI] << nl;
    }
    Info<< endl;
}


void printInterfaceSizes(const RegionInterfaces& interfaces)
{
    Info<< "Sizes of interfaces between regions:" << nl << nl
        << "Interface\tRegion\tRegion\tFaces" << nl
        << "---------\t------\t------\t-----" << endl;

    forAll(interfaces.interfaces, interI)
    {
        const edge& e = interfaces.interfaces[interI];

        Info<< interI
            << "\t\t" << e[0] << "\t" << e[1]
            << "\t" << interfaces.interfaceSizes[interI] << nl;
    }
    Info<< endl;
}


// Read the vol/surface fields of the current time directory that are not
// registered on the mesh yet
void readUnregisteredFields
(
    const fvMesh& mesh,
    SplitFieldTypes::Storage& storage
)
{
    IOobjectList objects(mesh, mesh.time().timeName());

    // A field already registered on the mesh (e.g. read or changed in
    // Python) is split as it is in memory, not re-read
    for (const word& name : mesh.sortedNames())
    {
        objects.remove(name);
    }

    SplitFieldTypes::read(mesh, objects, storage);

    Info<< endl;
}


// Create and write every region (to newMeshInstance); returns their
// statistics in region order
nb::list splitAllRegions
(
    const RegionSplit& split,
    const label nCellRegions,
    const word& newMeshInstance
)
{
    nb::list regions;
    for (label regionI = 0; regionI < nCellRegions; regionI++)
    {
        Info<< nl
            << "Region " << regionI << nl
            << "-------- " << endl;

        regions.append(createAndWriteRegion(split, regionI, newMeshInstance));
    }

    Info<< "End\n" << endl;

    return regions;
}


// Body of splitMeshRegions.C main() for -cellZonesOnly. The interface
// patches it adds to 'mesh' are left on it (see removeAddedPatches).
// clearOut: drop the mesh's demand-driven data, as the utility does (not
// for a mesh the caller holds, whose geometry Python may reference).
nb::list splitMeshRegionsCellZones
(
    fvMesh& mesh,
    const bool overwrite,
    const bool mappedInterfaces,
    const bool clearOut
)
{
    Time& runTime = const_cast<Time&>(mesh.time());

    const word oldInstance = mesh.pointsInstance();

    // Make sure cellZone names consistent across processors
    mesh.cellZones().checkParallelSync(true);

    // Determine per cell the region it belongs to
    const labelList cellRegion(getCellRegions(mesh));
    const wordList regionNames(mesh.cellZones().names());
    const label nCellRegions = gMax(cellRegion)+1;

    Info<< endl << "Number of regions:" << nCellRegions << nl << endl;

    // Write decomposition to file
    writeCellToRegion(mesh, cellRegion);

    printRegionSizes(cellRegion, nCellRegions);

    // Since we're going to mess with patches and zones make sure all
    // is synchronised
    mesh.boundaryMesh().checkParallelSync(true);
    mesh.faceZones().checkParallelSync(true);

    const RegionInterfaces interfaces
    (
        getInterfaceSizes(mesh, cellRegion, regionNames)
    );
    printInterfaceSizes(interfaces);

    // Kept alive (registered on the mesh) until all regions are split
    SplitFieldTypes::Storage readFields;
    readUnregisteredFields(mesh, readFields);

    // Remove any demand-driven fields ('S', 'V' etc)
    if (clearOut)
    {
        mesh.clearOut();
    }

    if (nCellRegions == 1)
    {
        Info<< "Only one region. Doing nothing." << endl;
        return nb::list();
    }

    // Add all possible patches. Empty ones get filtered later on.
    Info<< nl << "Adding patches" << nl << endl;

    const labelList interfacePatches
    (
        addRegionPatches
        (
            mesh, regionNames, interfaces.interfaces,
            interfaces.interfaceNames, mappedInterfaces
        )
    );

    if (!overwrite)
    {
        ++runTime;
    }

    const RegionSplit split
    {
        mesh, cellRegion, regionNames, interfaces.faceToInterface,
        interfacePatches
    };

    return splitAllRegions
    (
        split,
        nCellRegions,
        (overwrite ? oldInstance : runTime.timeName())
    );
}


// * * * * * * * * * * * * * * Binding helpers * * * * * * * * * * * * * * //

// Whether interface_patch_type asks for mappedWall (else wall) patches
bool isMappedInterfaceType(const std::string& interfacePatchType)
{
    if (interfacePatchType != "mappedWall" && interfacePatchType != "wall")
    {
        throw nb::value_error
        (
            ("interface_patch_type must be \"mappedWall\" or \"wall\", not \""
           + interfacePatchType + "\"").c_str()
        );
    }
    return (interfacePatchType == "mappedWall");
}


// Swallow Info output (unless verbose) while in scope, or until restore()
class InfoRedirect
{
    std::ostringstream buffer_;
    std::streambuf* oldBuffer_;

public:

    explicit InfoRedirect(const bool verbose)
    :
        oldBuffer_(Foam::Info.stdStream().rdbuf())
    {
        if (!verbose)
        {
            Foam::Info.stdStream().rdbuf(buffer_.rdbuf());
        }
    }

    InfoRedirect(const InfoRedirect&) = delete;
    InfoRedirect& operator=(const InfoRedirect&) = delete;

    ~InfoRedirect()
    {
        restore();
    }

    void restore()
    {
        Foam::Info.stdStream().rdbuf(oldBuffer_);
    }
};


// Split the mesh as written on disk: createNamedMesh.H, but not registered
// on the Time, as an fvMesh of the same name (the caller's) is registered
// already
nb::list splitDiskMesh
(
    const fvMesh& mesh,
    const bool overwrite,
    const bool mappedInterfaces
)
{
    fvMesh diskMesh
    (
        IOobject
        (
            mesh.name(),
            mesh.time().timeName(),
            mesh.time(),
            IOobject::MUST_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        )
    );
    return splitMeshRegionsCellZones
    (
        diskMesh, overwrite, mappedInterfaces, true
    );
}


// Split the caller's mesh in memory, then restore its patches
nb::list splitCallerMesh
(
    fvMesh& mesh,
    const wordList& patchNames,
    const bool overwrite,
    const bool mappedInterfaces
)
{
    nb::list regions = splitMeshRegionsCellZones
    (
        mesh, overwrite, mappedInterfaces, false
    );
    removeAddedPatches(mesh, patchNames);
    return regions;
}

} // End anonymous namespace


// * * * * * * * * * * * * * * * * Binding * * * * * * * * * * * * * * * * //

nb::list splitMeshRegions
(
    fvMesh& mesh,
    const bool overwrite,
    const std::string& interfacePatchType,
    const bool readFromDisk,
    const bool verbose
)
{
    const bool mappedInterfaces = isMappedInterfaceType(interfacePatchType);

    // Suppress the utility's output unless verbose. Restored on every exit
    // (also on errors other than Foam::error).
    InfoRedirect output(verbose);

    // The caller's patches, restored after the split
    const wordList patchNames(mesh.boundaryMesh().names());

    FatalErrorsThrow throwErrors;
    try
    {
        nb::list regions =
        (
            readFromDisk
          ? splitDiskMesh(mesh, overwrite, mappedInterfaces)
          : splitCallerMesh(mesh, patchNames, overwrite, mappedInterfaces)
        );
        output.restore();
        return regions;
    }
    catch (const Foam::error& e)
    {
        output.restore();
        if (!readFromDisk)
        {
            try
            {
                removeAddedPatches(mesh, patchNames);
            }
            catch (const Foam::error&)
            {}
        }
        throw std::runtime_error
        (
            std::string("OpenFOAM error in split_mesh_regions: ")
          + e.message().c_str()
        );
    }
}



void addSplitMeshRegionsBindings(nb::module_& m)
{
    m.def("split_mesh_regions", &splitMeshRegions,
        nb::arg("mesh"),
        nb::arg("overwrite") = true,
        nb::arg("interface_patch_type") = "mappedWall",
        nb::arg("read_from_disk") = false,
        nb::arg("verbose") = false,
        R"pbdoc(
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
        )pbdoc"
    );
}

} // End namespace Foam
