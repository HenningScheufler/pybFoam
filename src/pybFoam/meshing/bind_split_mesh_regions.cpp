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

// * * * * * * * * * * * * * * Ported functions  * * * * * * * * * * * * * * //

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


void addToInterface
(
    const label zoneID,
    const label ownRegion,
    const label neiRegion,
    EdgeMap<Map<label>>& regionsToSize
)
{
    edge interface
    (
        min(ownRegion, neiRegion),
        max(ownRegion, neiRegion)
    );

    auto iter = regionsToSize.find(interface);

    if (iter.good())
    {
        // Check if zone present
        auto zoneIter = iter().find(zoneID);
        if (zoneIter.good())
        {
            // Found zone. Increment count.
            ++(*zoneIter);
        }
        else
        {
            // New or no zone. Insert with count 1.
            iter().insert(zoneID, 1);
        }
    }
    else
    {
        // Create new interface of size 1.
        regionsToSize(interface).insert(zoneID, 1);
    }
}


// Get region-region interface name and sizes (without -useFaceZones, so
// every interface has zoneID -1).
// Returns interfaces as straight list for looping in identical order.
void getInterfaceSizes
(
    const polyMesh& mesh,
    const labelList& cellRegion,
    const wordList& regionNames,

    edgeList& interfaces,
    List<Pair<word>>& interfaceNames,
    labelList& interfaceSizes,
    labelList& faceToInterface
)
{
    const label zoneID = -1;

    // From region-region to faceZone (or -1) to number of faces.

    EdgeMap<Map<label>> regionsToSize;


    // Internal faces
    // ~~~~~~~~~~~~~~

    forAll(mesh.faceNeighbour(), facei)
    {
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = cellRegion[mesh.faceNeighbour()[facei]];

        if (ownRegion != neiRegion)
        {
            addToInterface(zoneID, ownRegion, neiRegion, regionsToSize);
        }
    }

    // Boundary faces
    // ~~~~~~~~~~~~~~

    // Neighbour cellRegion.
    labelList coupledRegion(mesh.nBoundaryFaces());

    forAll(coupledRegion, i)
    {
        label celli = mesh.faceOwner()[i+mesh.nInternalFaces()];
        coupledRegion[i] = cellRegion[celli];
    }
    syncTools::swapBoundaryFaceList(mesh, coupledRegion);

    forAll(coupledRegion, i)
    {
        label facei = i+mesh.nInternalFaces();
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = coupledRegion[i];

        if (ownRegion != neiRegion)
        {
            addToInterface(zoneID, ownRegion, neiRegion, regionsToSize);
        }
    }


    if (UPstream::parRun())
    {
        if (UPstream::master())
        {
            // Receive and add to my sizes
            for (const int proci : UPstream::subProcs())
            {
                EdgeMap<Map<label>> slaveSizes;
                IPstream::recv(slaveSizes, proci);

                forAllConstIters(slaveSizes, slaveIter)
                {
                    const Map<label>& slaveInfo = *slaveIter;

                    auto masterIter = regionsToSize.find(slaveIter.key());

                    if (masterIter.good())
                    {
                        // Same inter-region
                        Map<label>& masterInfo = *masterIter;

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
                    else
                    {
                        regionsToSize.insert(slaveIter.key(), slaveInfo);
                    }
                }
            }
        }
        else
        {
            // send to master
            OPstream::send(regionsToSize, UPstream::masterNo());
        }
    }

    // Rework

    Pstream::broadcast(regionsToSize);


    // Now we have the global sizes of all inter-regions.
    // Invert this on master and distribute.
    label nInterfaces = 0;
    forAllConstIters(regionsToSize, iter)
    {
        const Map<label>& info = iter.val();
        nInterfaces += info.size();
    }

    interfaces.setSize(nInterfaces);
    interfaceNames.setSize(nInterfaces);
    interfaceSizes.setSize(nInterfaces);
    EdgeMap<Map<label>> regionsToInterface(nInterfaces);

    nInterfaces = 0;
    forAllConstIters(regionsToSize, iter)
    {
        const edge& e = iter.key();
        const Map<label>& info = iter.val();

        const word& name0 = regionNames[e[0]];
        const word& name1 = regionNames[e[1]];

        forAllConstIters(info, infoIter)
        {
            interfaces[nInterfaces] = iter.key();
            interfaceNames[nInterfaces] = Pair<word>
            (
                name0 + "_to_" + name1,
                name1 + "_to_" + name0
            );

            interfaceSizes[nInterfaces] = infoIter();
            regionsToInterface(e).insert(infoIter.key(), nInterfaces);

            nInterfaces++;
        }
    }


    // Consistent interface information for all processors
    Pstream::broadcasts
    (
        UPstream::worldComm,
        interfaces,
        interfaceNames,
        interfaceSizes,
        regionsToInterface
    );

    // Mark all inter-region faces.
    faceToInterface.setSize(mesh.nFaces(), -1);

    forAll(mesh.faceNeighbour(), facei)
    {
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = cellRegion[mesh.faceNeighbour()[facei]];

        if (ownRegion != neiRegion)
        {
            edge interface
            (
                min(ownRegion, neiRegion),
                max(ownRegion, neiRegion)
            );

            faceToInterface[facei] = regionsToInterface[interface][zoneID];
        }
    }
    forAll(coupledRegion, i)
    {
        label facei = i+mesh.nInternalFaces();
        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = coupledRegion[i];

        if (ownRegion != neiRegion)
        {
            edge interface
            (
                min(ownRegion, neiRegion),
                max(ownRegion, neiRegion)
            );

            faceToInterface[facei] = regionsToInterface[interface][zoneID];
        }
    }
}


// Create mesh for region.
autoPtr<mapPolyMesh> createRegionMesh
(
    const fvMesh& mesh,
    // Region info
    const labelList& cellRegion,
    const label regionI,
    const word& regionName,
    // Interface info
    const labelList& interfacePatches,
    const labelList& faceToInterface,

    autoPtr<fvMesh>& newMesh
)
{
    // Create dummy system/fv*
    fvMeshTools::createDummyFvMeshFiles(mesh, regionName, true);

    // Neighbour cellRegion.
    labelList coupledRegion(mesh.nBoundaryFaces());

    forAll(coupledRegion, i)
    {
        label celli = mesh.faceOwner()[i+mesh.nInternalFaces()];
        coupledRegion[i] = cellRegion[celli];
    }
    syncTools::swapBoundaryFaceList(mesh, coupledRegion);


    // Topology change container. Start off from existing mesh.
    polyTopoChange meshMod(mesh);

    // Cell remover engine
    removeCells cellRemover(mesh);

    // Select all but region cells
    labelList cellsToRemove(getNonRegionCells(cellRegion, regionI));

    // Find out which faces will get exposed. Note that this
    // gets faces in mesh face order. So both regions will get same
    // face in same order (important!)
    labelList exposedFaces = cellRemover.getExposedFaces(cellsToRemove);

    labelList exposedPatchIDs(exposedFaces.size());
    forAll(exposedFaces, i)
    {
        label facei = exposedFaces[i];
        label interfacei = faceToInterface[facei];

        label ownRegion = cellRegion[mesh.faceOwner()[facei]];
        label neiRegion = -1;

        if (mesh.isInternalFace(facei))
        {
            neiRegion = cellRegion[mesh.faceNeighbour()[facei]];
        }
        else
        {
            neiRegion = coupledRegion[facei-mesh.nInternalFaces()];
        }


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
        if (regionI < otherRegion)
        {
            exposedPatchIDs[i] = interfacePatches[interfacei];
        }
        else
        {
            exposedPatchIDs[i] = interfacePatches[interfacei]+1;
        }
    }

    // Remove faces
    cellRemover.setRefinement
    (
        cellsToRemove,
        exposedFaces,
        exposedPatchIDs,
        meshMod
    );

    autoPtr<mapPolyMesh> map = meshMod.makeMesh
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

    return map;
}


// Returns the written region's mesh statistics (MeshUtils::extractMeshStats)
// plus its name. Without -prefixRegion.
nb::dict createAndWriteRegion
(
    const fvMesh& mesh,
    const labelList& cellRegion,
    const wordList& regionNames,
    const labelList& faceToInterface,
    const labelList& interfacePatches,
    const label regionI,
    const word& newMeshInstance
)
{
    Info<< "Creating mesh for region " << regionI
        << ' ' << regionNames[regionI] << endl;

    autoPtr<fvMesh> newMesh;
    autoPtr<mapPolyMesh> map = createRegionMesh
    (
        mesh,
        cellRegion,
        regionI,
        regionNames[regionI],
        interfacePatches,
        faceToInterface,
        newMesh
    );


    // Make map of all added patches
    labelHashSet addedPatches(2*interfacePatches.size());
    forAll(interfacePatches, interfacei)
    {
        addedPatches.insert(interfacePatches[interfacei]);
        addedPatches.insert(interfacePatches[interfacei]+1);
    }


    Info<< "Mapping fields" << endl;

    // Map existing fields
    newMesh().updateMesh(map());

    // Add subsetted fields
    const labelList& cellMap = map().cellMap();
    const labelList& faceMap = map().faceMap();

    subsetFields<volScalarField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<volVectorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<volSphericalTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<volSymmTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<volTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);

    subsetFields<surfaceScalarField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<surfaceVectorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<surfaceSphericalTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<surfaceSymmTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);
    subsetFields<surfaceTensorField>
        (mesh, newMesh(), cellMap, faceMap, addedPatches);


    const polyBoundaryMesh& newPatches = newMesh().boundaryMesh();
    newPatches.checkParallelSync(true);

    // Delete empty patches
    // ~~~~~~~~~~~~~~~~~~~~

    // Create reordering list to move patches-to-be-deleted to end
    labelList oldToNew(newPatches.size(), -1);
    label newI = 0;

    Info<< "Deleting empty patches" << endl;

    // Assumes all non-proc boundaries are on all processors!
    forAll(newPatches, patchi)
    {
        const polyPatch& pp = newPatches[patchi];

        if (!isA<processorPolyPatch>(pp))
        {
            if (returnReduceOr(pp.size()))
            {
                oldToNew[patchi] = newI++;
            }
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

    // Move all deleteable patches to the end
    forAll(oldToNew, patchi)
    {
        if (oldToNew[patchi] == -1)
        {
            oldToNew[patchi] = newI++;
        }
    }

    fvMeshTools::reorderPatches(newMesh(), oldToNew, nNewPatches, true);


    Info<< "Writing new mesh" << endl;

    newMesh().setInstance(newMeshInstance);
    newMesh().write();
    topoSet::removeFiles(newMesh());
    processorMeshes::removeFiles(newMesh());

    // Write addressing files like decomposePar
    Info<< "Writing addressing to base mesh" << endl;

    labelIOList pointProcAddressing
    (
        IOobject
        (
            "pointRegionAddressing",
            newMesh().facesInstance(),
            polyMesh::meshSubDir,
            newMesh(),
            IOobject::NO_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        ),
        map().pointMap()
    );
    Info<< "Writing map " << pointProcAddressing.name()
        << " from region" << regionI
        << " points back to base mesh." << endl;
    pointProcAddressing.write();

    labelIOList faceProcAddressing
    (
        IOobject
        (
            "faceRegionAddressing",
            newMesh().facesInstance(),
            polyMesh::meshSubDir,
            newMesh(),
            IOobject::NO_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        ),
        newMesh().nFaces()
    );
    forAll(faceProcAddressing, facei)
    {
        // face + turning index. (see decomposePar)
        // Is the face pointing in the same direction?
        label oldFacei = map().faceMap()[facei];

        if
        (
            map().cellMap()[newMesh().faceOwner()[facei]]
         == mesh.faceOwner()[oldFacei]
        )
        {
            faceProcAddressing[facei] = oldFacei+1;
        }
        else
        {
            faceProcAddressing[facei] = -(oldFacei+1);
        }
    }
    Info<< "Writing map " << faceProcAddressing.name()
        << " from region" << regionI
        << " faces back to base mesh." << endl;
    faceProcAddressing.write();

    labelIOList cellProcAddressing
    (
        IOobject
        (
            "cellRegionAddressing",
            newMesh().facesInstance(),
            polyMesh::meshSubDir,
            newMesh(),
            IOobject::NO_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        ),
        map().cellMap()
    );
    Info<< "Writing map " <<cellProcAddressing.name()
        << " from region" << regionI
        << " cells back to base mesh." << endl;
    cellProcAddressing.write();

    labelIOList boundaryProcAddressing
    (
        IOobject
        (
            "boundaryRegionAddressing",
            newMesh().facesInstance(),
            polyMesh::meshSubDir,
            newMesh(),
            IOobject::NO_READ,
            IOobject::NO_WRITE,
            IOobject::NO_REGISTER
        ),
        labelList(nNewPatches, -1)
    );
    forAll(oldToNew, i)
    {
        if (!addedPatches.found(i))
        {
            label newI = oldToNew[i];
            if (newI >= 0 && newI < nNewPatches)
            {
                boundaryProcAddressing[oldToNew[i]] = i;
            }
        }
    }
    Info<< "Writing map " << boundaryProcAddressing.name()
        << " from region" << regionI
        << " boundary back to base mesh." << endl;
    boundaryProcAddressing.write();

    nb::dict stats = MeshUtils::extractMeshStats(newMesh());
    stats["name"] = nb::cast(std::string(regionNames[regionI]));
    return stats;
}


// Create for every region-region interface with non-zero size two patches.
// First one is for minimumregion to maximumregion.
// Note that patches get created in same order on all processors (if parallel)
// since looping over synchronised 'interfaces'.
// With mappedInterfaces false the patches are plain walls (no mapped info).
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

    // Add the interface patch 'name' sampling 'samplePatch' in 'sampleRegion'
    auto addPatch = [&]
    (
        const word& name,
        const word& sampleRegion,
        const word& samplePatch
    )
    {
        autoPtr<polyPatch> patch;
        if (mappedInterfaces)
        {
            patch.reset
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
                    mesh.boundaryMesh()
                )
            );
        }
        else
        {
            patch.reset
            (
                new wallPolyPatch
                (
                    name,
                    0,                  // overridden
                    0,                  // overridden
                    0,                  // overridden
                    mesh.boundaryMesh(),
                    wallPolyPatch::typeName
                )
            );
        }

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
            }
            else
            {
                FatalErrorInFunction
                    << "Cell " << celli << " with cell centre "
                    << mesh.cellCentres()[celli]
                    << " is multiple zones. This is not allowed." << endl
                    << "It is in zone " << cellZones[clusterID[celli]].name()
                    << " and in zone " << cellZones[zoneI].name()
                    << exit(FatalError);
            }
        }
    }

    return clusterID;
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
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

    Info<< "Using current cellZones to split mesh into regions."
        << " This requires all"
        << " cells to be in one and only one cellZone." << nl << endl;

    // makeClusters without -addZones/-combineZones: one region per cellZone
    const wordList regionNames(mesh.cellZones().names());
    const labelList cellRegion(getZoneID(mesh));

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
    const label nCellRegions = gMax(cellRegion)+1;

    Info<< endl << "Number of regions:" << nCellRegions << nl << endl;


    // Write decomposition to file
    writeCellToRegion(mesh, cellRegion);


    // Sizes per region
    // ~~~~~~~~~~~~~~~~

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


    // Since we're going to mess with patches and zones make sure all
    // is synchronised
    mesh.boundaryMesh().checkParallelSync(true);
    mesh.faceZones().checkParallelSync(true);


    // Interfaces
    // ----------
    // per interface:
    // - the two regions on either side
    // - the name
    // - the (global) size
    edgeList interfaces;
    List<Pair<word>> interfaceNames;
    labelList interfaceSizes;
    // per face the interface
    labelList faceToInterface;

    getInterfaceSizes
    (
        mesh,
        cellRegion,
        regionNames,

        interfaces,
        interfaceNames,
        interfaceSizes,
        faceToInterface
    );

    Info<< "Sizes of interfaces between regions:" << nl << nl
        << "Interface\tRegion\tRegion\tFaces" << nl
        << "---------\t------\t------\t-----" << endl;

    forAll(interfaces, interI)
    {
        const edge& e = interfaces[interI];

        Info<< interI
            << "\t\t" << e[0] << "\t" << e[1]
            << "\t" << interfaceSizes[interI] << nl;
    }
    Info<< endl;


    // Read objects in time directory
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

    IOobjectList objects(mesh, runTime.timeName());

    // A field already registered on the mesh (e.g. read or changed in
    // Python) is split as it is in memory, not re-read
    for (const word& name : mesh.sortedNames())
    {
        objects.remove(name);
    }

    // Read vol fields.

    PtrList<volScalarField> vsFlds;
    ReadFields(mesh, objects, vsFlds);

    PtrList<volVectorField> vvFlds;
    ReadFields(mesh, objects, vvFlds);

    PtrList<volSphericalTensorField> vstFlds;
    ReadFields(mesh, objects, vstFlds);

    PtrList<volSymmTensorField> vsymtFlds;
    ReadFields(mesh, objects, vsymtFlds);

    PtrList<volTensorField> vtFlds;
    ReadFields(mesh, objects, vtFlds);

    // Read surface fields.

    PtrList<surfaceScalarField> ssFlds;
    ReadFields(mesh, objects, ssFlds);

    PtrList<surfaceVectorField> svFlds;
    ReadFields(mesh, objects, svFlds);

    PtrList<surfaceSphericalTensorField> sstFlds;
    ReadFields(mesh, objects, sstFlds);

    PtrList<surfaceSymmTensorField> ssymtFlds;
    ReadFields(mesh, objects, ssymtFlds);

    PtrList<surfaceTensorField> stFlds;
    ReadFields(mesh, objects, stFlds);

    Info<< endl;


    // Remove any demand-driven fields ('S', 'V' etc)
    if (clearOut)
    {
        mesh.clearOut();
    }


    nb::list regions;

    if (nCellRegions == 1)
    {
        Info<< "Only one region. Doing nothing." << endl;
        return regions;
    }

    // Add patches for interfaces
    // ~~~~~~~~~~~~~~~~~~~~~~~~~~

    // Add all possible patches. Empty ones get filtered later on.
    Info<< nl << "Adding patches" << nl << endl;

    labelList interfacePatches
    (
        addRegionPatches
        (
            mesh,
            regionNames,
            interfaces,
            interfaceNames,
            mappedInterfaces
        )
    );


    if (!overwrite)
    {
        ++runTime;
    }


    // Split all
    for (label regionI = 0; regionI < nCellRegions; regionI++)
    {
        Info<< nl
            << "Region " << regionI << nl
            << "-------- " << endl;

        regions.append
        (
            createAndWriteRegion
            (
                mesh,
                cellRegion,
                regionNames,
                faceToInterface,
                interfacePatches,
                regionI,
                (overwrite ? oldInstance : runTime.timeName())
            )
        );
    }

    Info<< "End\n" << endl;

    return regions;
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
    label newI = 0;
    forAll(patches, patchi)
    {
        if (patchNames.found(patches[patchi].name()))
        {
            oldToNew[patchi] = newI++;
        }
    }
    const label nKeptPatches = newI;
    forAll(oldToNew, patchi)
    {
        if (oldToNew[patchi] == -1)
        {
            oldToNew[patchi] = newI++;
        }
    }

    fvMeshTools::reorderPatches(mesh, oldToNew, nKeptPatches, true);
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
    if (interfacePatchType != "mappedWall" && interfacePatchType != "wall")
    {
        throw nb::value_error
        (
            ("interface_patch_type must be \"mappedWall\" or \"wall\", not \""
           + interfacePatchType + "\"").c_str()
        );
    }
    const bool mappedInterfaces = (interfacePatchType == "mappedWall");

    // Suppress the utility's output unless verbose
    std::ostringstream buffer;
    std::streambuf* oldCoutBuffer = Foam::Info.stdStream().rdbuf();
    if (!verbose)
    {
        Foam::Info.stdStream().rdbuf(buffer.rdbuf());
    }

    // The caller's patches, restored after the split
    const wordList patchNames(mesh.boundaryMesh().names());

    FatalErrorsThrow throwErrors;
    try
    {
        nb::list regions;
        if (readFromDisk)
        {
            // createNamedMesh.H, but not registered on the Time: an fvMesh
            // of the same name (the caller's) is registered already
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
            regions = splitMeshRegionsCellZones
            (
                diskMesh, overwrite, mappedInterfaces, true
            );
        }
        else
        {
            regions = splitMeshRegionsCellZones
            (
                mesh, overwrite, mappedInterfaces, false
            );
            removeAddedPatches(mesh, patchNames);
        }
        Foam::Info.stdStream().rdbuf(oldCoutBuffer);
        return regions;
    }
    catch (const Foam::error& e)
    {
        Foam::Info.stdStream().rdbuf(oldCoutBuffer);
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
    catch (...)
    {
        Foam::Info.stdStream().rdbuf(oldCoutBuffer);
        throw;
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
