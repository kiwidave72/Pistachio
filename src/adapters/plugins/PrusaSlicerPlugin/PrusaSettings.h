#pragma once

#include "rootstock/core/IConfigPort.h"

#include <string>
#include <vector>

namespace prusa {

    // Where PrusaSlicer is, and the name of the Prusa preset that goes with
    // each printer, print and filament profile.
    void registerPrusaSettings(ports::IConfigPort& config);

    // PrusaSlicer.exe, as UTF-8. Empty if it is not set.
    std::string executable(const ports::IConfigPort& config);

    // The names of the presets to slice with, for a printer with one toolhead.
    struct Presets
    {
        std::string printer;  // with its nozzle
        std::string print;
        std::string filament; // of the filament in toolhead 0

        // Why there are no complete presets, in words for the user.
        std::string problem;

        std::vector<std::string> arguments() const;
    };
    Presets chosenPresets(const ports::IConfigPort& config);

    // Overrides that make PrusaSlicer print the same walls as our engine, and
    // nothing else. They go on the command line, because there PrusaSlicer
    // refuses a name it does not know.
    std::vector<std::string> ourWallsOnly(const ports::IConfigPort& config);

} // namespace prusa
