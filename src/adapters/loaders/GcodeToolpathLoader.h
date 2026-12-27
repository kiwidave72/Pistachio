#pragma once

#include "domain/Toolpath.h"

#include <filesystem>
#include <string>

namespace adapters::loaders {

    struct GcodeToolpath
    {
        domain::v1::Toolpath toolpath;

        // What the slicer wrote about itself and the print. Empty if it didn't.
        std::string generator;   // "PrusaSlicer 2.7.2"
        std::string printTime;   // "1h 2m 3s"
        std::string filament;    // "1234.56 mm"
    };

    // Reads text G-code that has PrusaSlicer's comments (;LAYER_CHANGE, ;Z:,
    // ;TYPE:, ;WIDTH:). Everything before the first layer, and the printer's
    // own start and end G-code, is left out. Arcs become short lines.
    // extrusionDelta is in mm of filament.
    // Throws std::runtime_error if the file can't be used.
    GcodeToolpath loadGcodeToolpath(const std::filesystem::path& file);

} // namespace adapters::loaders
