#pragma once

// Which parts of a file are not needed once it is joined to another one: its own rail
// and carriage, and its own pieces of belt.

#include "adapters/plugins/ComponentResolverPlugin/Mating.h"

#include <set>

namespace resolver {

    struct Joint
    {
        int part = -1;             // where the file is joined to the one before
        int replaced = -1;         // the part that the one before takes the place of, or -1
        int used = -1;             // the part that the next file is joined to, or -1
        bool isOnHolder = false;   // or else it is on the rail block itself
    };

    // Without assemblies, only the parts in them.
    std::set<int> partsToLeaveOut(const Component& component, const Joint& joint);

}
