#pragma once

// Finds what is screwed to a whole side of the frame of a printer: a top hat, or a
// spacer behind the doors.

#include "adapters/plugins/ComponentResolverPlugin/Mating.h"
#include "adapters/plugins/ComponentResolverPlugin/PartPlaces.h"
#include "ports/IComponentResolver.h"

#include <optional>
#include <vector>

namespace resolver {

    // A frame of straight beams, with z up and its front at the lowest y.
    struct Frame
    {
        Box top;            // around the beams of its upper edge
        double beam = 0.0;  // mm, how wide they are
        double bottom = 0.0;   // z of the lower end of its upright beams
    };

    std::optional<Frame> findFrame(const domain::v1::ComponentFile& printer);

    // A side of a top hat, once for each side of the frame. Recognized by its ends, cut
    // at 45 degrees and just as far apart as the frame is long, and by its screw holes
    // over the middle of the beams. What is on the frame now goes on top of it.
    std::optional<ports::ComponentMod> mountOnTop(const Component& added, const Component& printer, const Frame& frame);

    // Rings that are just as wide and high as the front of the frame. The doors go in
    // front of them.
    std::vector<ports::ComponentMod> mountsOnFront(const Component& added, const Component& printer, const Frame& frame);

}
