/*---------------------------------------------------------------------------*\
            Copyright (c) 2022, Henning Scheufler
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

#include "bind_time.hpp"

namespace Foam
{

    void createTime(Time* self, const std::string& rootPath, const std::string& caseName)
    {
        new (self) Time(Time::controlDictName, rootPath, caseName);
    }

    void createTimeArgs(Time* self, const argList& args)
    {
        new (self) Time(Time::controlDictName, args);
    }

    void makeArgList(argList* self, const std::vector<std::string> &args)
    {
        int argc = args.size();
        char **argv = new char *[argc];
        for (int i = 0; i < argc; i++)
        {
            argv[i] = new char[args[i].size() + 1];
            strcpy(argv[i], args[i].c_str());
        }
        new (self) argList(argc, argv, true, true, true);
    }

}

void bindTime(nanobind::module_ &m)
{
    using namespace Foam;
    namespace nb = nanobind;

    // Register -time, -latestTime, ... before any argList is parsed;
    // argList rejects options it does not know.
    timeSelector::addOptions();

    nb::class_<Foam::argList>(m, "argList")
        .def("__init__", &Foam::makeArgList)
        ;

    nb::class_<Foam::Time>(m, "Time")
        .def("__init__", &Foam::createTime)
        // keep_alive<1,2>: Time stores no reference to the argList, but
        // ~argList finalizes MPI and deletes the file handler that holds
        // Time's file watches, so the argList must be destroyed after Time.
        .def("__init__", &Foam::createTimeArgs, nb::keep_alive<1, 2>())
        .def("setTime", [](
                            Foam::Time &self,
                            const Foam::instant &inst,
                            const Foam::label newIndex)
             { self.setTime(inst, newIndex); })
        .def("setDeltaT", [](Foam::Time &self, const Foam::scalar newDeltaT, const bool adjust)
             { self.setDeltaT(newDeltaT, adjust); },
             nb::arg("newDeltaT"), nb::arg("adjust") = true,
             "Set deltaT. adjust=True (the OpenFOAM default) also runs "
             "adjustDeltaT(), snapping the step onto the next adjustableRunTime "
             "write time; pass False when the caller already owns that snapping.")
        .def("value", &Foam::Time::timeOutputValue)
        .def("deltaTValue", [](Foam::Time &self) { return self.deltaTValue(); })
        .def("timeIndex", [](const Foam::Time &self) { return self.timeIndex(); })
        .def("startTimeIndex", [](const Foam::Time &self) { return self.startTimeIndex(); },
             "The time index the run started from. Schemes that need an Euler "
             "first step (CrankNicolson) compare timeIndex() against it.")
        .def("subCycle", [](Foam::Time &self, const Foam::label nSubCycles)
             { self.subCycle(nSubCycles); },
             nb::arg("nSubCycles"),
             "Begin sub-cycling: rewind one deltaT, scale the time index by n and "
             "divide deltaT by n, so each subsequent increment() is one sub-step "
             "(Foam::subCycleTime). Must be paired with endSubCycle().")
        .def("endSubCycle", [](Foam::Time &self)
             { self.endSubCycle(); },
             "Restore the time state saved by subCycle().")
        .def("loop", &Foam::Time::loop)
        .def("run", &Foam::Time::run)
        .def("write", &Foam::Time::write)
        .def("outputTime", &Foam::Time::outputTime)
        .def("increment", [](Foam::Time &self)
             { self++; }
        )
        .def("printExecutionTime", [](Foam::Time &self)
             { self.printExecutionTime(Foam::Info); }
            )
        .def("timeName", [](Foam::Time &self)
             { return self.timeName(); }, nb::rv_policy::reference);

    // Takes the caller's argList: a temporary one would replace the file
    // handler and, when destroyed, finalize MPI while runTime is in use.
    m.def("selectTimes", [](Time &runTime, const argList &args)
          { return timeSelector::select0(runTime, args); },
          nb::arg("runTime"), nb::arg("args"),
          "The case's times selected by the options -time, -latestTime, "
          "-constant and -noZero of args, all without one. Sets runTime to the "
          "first of them.");
}
