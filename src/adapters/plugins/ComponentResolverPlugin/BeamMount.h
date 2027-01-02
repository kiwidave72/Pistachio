#pragma once

// Finds what is screwed into the slot of any beam of the frame: a tool dock, a
// bracket. See docs/Pistachio-Mating.md.

#include "adapters/plugins/ComponentResolverPlugin/FrameMount.h"
#include "adapters/plugins/ComponentResolverPlugin/Mating.h"
#include "ports/IComponentResolver.h"

#include <string>
#include <vector>

namespace resolver {

    // All beams that are as thick as those of the frame, the ones of the frame first.
    std::vector<ports::FrameBeam> findBeams(const domain::v1::ComponentFile& printer, const Frame& frame);

    // Whether a part in it is clearly made for a beam that is this thick: its edge lines
    // up with that of the beam, and there is room for the heads of the screws.
    bool isMadeForBeam(const domain::v1::ComponentFile& file, double beam);

    // A toolhead, and the names that parts for it can have in their file.
    struct ToolheadName
    {
        std::string toolhead;   // its path, or empty for the one in the printer's file
        std::string text;       // its path, or the names of its parts
    };

    // One for each part with screw holes for a beam, but not for parts that are already
    // there in an earlier one. The best place is suggested.
    std::vector<ports::ComponentMod> mountsOnBeam(const Component& added, const Frame& frame,
        const std::vector<ports::FrameBeam>& beams, const std::vector<ToolheadName>& toolheads);

}
