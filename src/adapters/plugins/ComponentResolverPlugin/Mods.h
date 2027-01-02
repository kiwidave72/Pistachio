#pragma once

// Finds the files that change a part of a printer or a toolhead.

#include "adapters/plugins/ComponentResolverPlugin/Mating.h"
#include "ports/IComponentResolver.h"

#include <set>
#include <string>
#include <vector>

namespace resolver {

    struct ModTarget
    {
        const Component* component = nullptr;
        std::string toolhead;      // its path, or empty for the printer
        std::set<int> toolheadNow; // the parts of the printer that toolheads replace
    };

    struct FoundMods
    {
        std::vector<ports::ComponentMod> mods;
        std::vector<ports::FrameBeam> beams;   // of the printer
    };

    // The printer is the first target. Uses all processors.
    FoundMods findMods(const std::vector<ModTarget>& targets, const std::vector<const Component*>& files);

}
