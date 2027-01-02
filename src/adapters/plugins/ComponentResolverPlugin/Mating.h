#pragma once

// Finds how two files can be joined, from their connectors.

#include "adapters/plugins/ComponentResolverPlugin/Connectors.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace resolver {

    // A file with what was found in it.
    struct Component
    {
        domain::v1::ComponentFile file;
        Connectors connectors;
        std::string name;        // of the file, without folder and extension
        std::string folder;
        bool isToolhead = false; // has a nozzle
    };

    struct Mate
    {
        glm::dmat4 placement{ 1.0 };   // from the coordinates of the added file to those of the other one
        int partOnAdded = -1;
        int partOnOther = -1;
        int replacedPart = -1;         // of the added file, that is left out
        std::string connector;
        double gap = 0.0;
        int score = 0;                 // only to put the mates of the same two files in order
        std::vector<std::string> reasons;
        std::vector<std::string> doubts;
    };

    // All ways to join a file to this rail block of another one. A square of four
    // screws fits in four turns, and the caller has to find out which one is right.
    std::vector<Mate> matesOnBlock(const Component& added, const Component& other, const RailBlock& block);

    // Pins of one file in bushings of the other one.
    std::vector<Mate> matesByPins(const Component& added, const Component& other);

    // A toolhead that is screwed to something, by the pattern of the holes. Or the
    // other file has a copy of the part that carries the toolhead, and takes its
    // place: the backplates of a tool changer are like that. The best first.
    std::vector<Mate> matesByScrews(const Component& toolhead, const Component& other);

}
