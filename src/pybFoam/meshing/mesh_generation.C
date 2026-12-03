/*---------------------------------------------------------------------------*\
            Copyright (c) 2021-2026, Henning Scheufler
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

#include <nanobind/nanobind.h>

#include "bind_blockmesh.hpp"
#include "bind_checkmesh.hpp"
#include "bind_snappy.hpp"
#include "bind_scale_surface.hpp"
#include "bind_split_mesh_regions.hpp"

namespace nb = nanobind;


NB_MODULE(meshing, m)
{
    m.doc() = R"pbdoc(
        OpenFOAM Meshing Python Bindings

        This module provides Python interfaces to OpenFOAM meshing
        utilities including blockMesh, checkMesh, snappyHexMesh,
        surface scaling and splitMeshRegions.
    )pbdoc";

    // Add blockMesh bindings
    Foam::addBlockMeshBindings(m);

    // Add checkMesh bindings
    Foam::addCheckMeshBindings(m);

    // Add snappyHexMesh bindings
    Foam::addSnappyBindings(m);

    // Add surface scaling (surfaceTransformPoints -scale) bindings
    Foam::addScaleSurfaceBindings(m);

    // Add splitMeshRegions bindings
    Foam::addSplitMeshRegionsBindings(m);
}


// ************************************************************************* //
