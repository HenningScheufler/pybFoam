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

#include "bind_io.hpp"

#include "messageStream.H"
#include "dictionary.H"
#include "IOstream.H"


namespace Foam
{
    // with write_precision(n): IOstream::defaultPrecision is n inside the
    // block and has its old value after it
    struct WritePrecision
    {
        unsigned int digits;
        unsigned int previous = 0;
    };

    void bindIO(nanobind::module_ &m)
    {
        m.def("Info", [](const std::string& message)
        {
            Info << word(message) << endl;
        });

        m.def("Info", [](const dictionary& dict)
        {
            Info << dict << endl;
        });

        nb::class_<WritePrecision>(m, "write_precision",
            "Context manager: OpenFOAM writes numbers with this many digits inside the\n"
            "block and with the previous value after it. Without it OpenFOAM writes 6\n"
            "digits until a Time reads writePrecision from a controlDict.\n\n"
            "    with write_precision(16):\n"
            "        d.write(path)")
            .def("__init__", [](WritePrecision* self, unsigned int digits)
            {
                new (self) WritePrecision{digits};
            }, nb::arg("digits"))
            .def("__enter__", [](WritePrecision& self)
            {
                self.previous = IOstream::defaultPrecision(self.digits);
            })
            .def("__exit__", [](WritePrecision& self, nb::args)
            {
                IOstream::defaultPrecision(self.previous);
            }, nb::sig("def __exit__(self, *args: object) -> None"));
    }


} // namespace Foam
