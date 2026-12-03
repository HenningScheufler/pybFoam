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
    Python binding for splitMeshRegions -cellZonesOnly
    (OpenFOAM-v2406 applications/utilities/mesh/manipulation/splitMeshRegions).

\*---------------------------------------------------------------------------*/

#ifndef pybFoam_meshing_bind_split_mesh_regions_H
#define pybFoam_meshing_bind_split_mesh_regions_H

#include <nanobind/nanobind.h>

namespace Foam
{
    // Bind split_mesh_regions
    void addSplitMeshRegionsBindings(nanobind::module_& m);
}

#endif
