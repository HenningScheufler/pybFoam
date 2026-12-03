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
    Python binding for the scaling of surfaceTransformPoints
    (OpenFOAM-v2406 applications/utilities/surface/surfaceTransformPoints):
    read a surface, scale its points, write it. The surface zones (the STL
    solid names) are kept.

\*---------------------------------------------------------------------------*/

#include "bind_scale_surface.hpp"
#include "mesh_utils.H"

#include <nanobind/stl/string.h>
#include <nanobind/stl/variant.h>
#include <nanobind/stl/vector.h>

#include <variant>
#include <vector>

#include "MeshedSurfaces.H"
#include "OSspecific.H"

namespace nb = nanobind;

namespace Foam
{

void scaleSurface
(
    const std::string& inputPath,
    const std::string& outputPath,
    const std::variant<double, std::vector<double>>& scale
)
{
    vector factor;
    if (std::holds_alternative<double>(scale))
    {
        factor = vector::uniform(std::get<double>(scale));
    }
    else
    {
        const std::vector<double>& s = std::get<std::vector<double>>(scale);
        if (s.size() != 3)
        {
            throw nb::value_error
            (
                "scale must be one number or three numbers (x, y, z)"
            );
        }
        factor = vector(s[0], s[1], s[2]);
    }

    FatalErrorsThrow throwErrors;
    try
    {
        meshedSurface surf{fileName(inputPath)};

        pointField points(surf.points());
        cmptMultiply(points, points, factor);
        surf.movePoints(points);

        const fileName exportName(outputPath);
        mkDir(exportName.path());
        surf.write(exportName);
    }
    catch (const Foam::error& e)
    {
        throw std::runtime_error
        (
            std::string("OpenFOAM error in scale_surface: ")
          + e.message().c_str()
        );
    }
}


void addScaleSurfaceBindings(nb::module_& m)
{
    m.def("scale_surface", &scaleSurface,
        nb::arg("input_path"),
        nb::arg("output_path"),
        nb::arg("scale"),
        R"pbdoc(
            Scale a surface file, as ``surfaceTransformPoints -scale``.

            Parameters
            ----------
            input_path : str
                Surface to read (any format OpenFOAM's meshedSurface reads,
                e.g. .stl, .obj, .vtk).
            output_path : str
                Surface to write; the format follows the extension. Its
                directory is created if missing.
            scale : float or list of float
                One factor for all axes, or three factors (x, y, z).

            The surface zones (STL solid names) are kept.

            Raises
            ------
            ValueError
                If ``scale`` is a list without three entries.
            RuntimeError
                If the surface cannot be read or written.
        )pbdoc"
    );
}

} // End namespace Foam
