#pragma once

// The places on a part where others can be joined to it, in the coordinates of its file.

#include "domain/ComponentFeatures.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace resolver {

    // A hole for an M3 screw, or an M2 one for the smallest rails. Several round holes
    // on one line are one of these: a screw hole with room for its head, for example.
    struct ScrewHole
    {
        glm::dvec3 axisPoint{ 0.0 };
        double end = 0.0;         // how far it goes along the normal of its side
        bool isThread = false;    // in metal
        bool isInsert = false;    // wide enough for a threaded insert
        bool isClearance = false; // the screw goes through
        bool isHeadFar = false;   // room for the head on the other side
        bool isHeadNear = false;  // or on this one
        bool isM2 = false;
    };

    // The holes that open to one side of a part.
    struct ScrewSide
    {
        int part = -1;             // in ComponentFile::parts
        glm::dvec3 normal{ 0.0 };  // out of the part
        std::vector<ScrewHole> holes;
    };

    // The blocks that slide on linear rails, by the distances of their four screws.
    struct RailSize
    {
        const char* name;
        double width;          // of the block
        double across, along;  // between its screws
        bool isM2;
    };

    struct RailBlock
    {
        int part = -1;
        const RailSize* size = nullptr;
        ScrewSide side;        // only its four screw holes
    };

    // Four screw holes that fit a rail block.
    struct RailMount
    {
        const RailSize* size = nullptr;
        ScrewSide side;
    };

    // A pin, or a bushing that one goes into.
    struct Peg
    {
        int part = -1;
        double radius = 0.0;
        glm::dvec3 axis{ 0.0 };
        glm::dvec3 middle{ 0.0 };
    };

    struct Connectors
    {
        std::vector<ScrewSide> sides;
        std::vector<RailBlock> blocks;
        std::vector<RailMount> mounts;
        std::vector<Peg> pins;
        std::vector<Peg> bushings;
    };

    // Screws, nuts, inserts, magnets and the like. Every project has the same ones.
    bool isFastener(const std::string& name);

    // Fans, motors, hot ends, circuit boards: what is screwed to a printed part, and
    // never what a whole toolhead hangs on. Many have the same screw holes.
    bool isBoughtPart(const std::string& name);

    std::string lowerCase(std::string text);

    // A frame with its z axis along the normal.
    glm::dmat3 frameAlong(const glm::dvec3& normal);

    Connectors findConnectors(const domain::v1::ComponentFile& file);

    // Where the part touches what is on this side of it, as a distance along the
    // normal: the flat face around the ends of these holes.
    struct Contact
    {
        double distance = 0.0;
        bool isFlatFace = false;   // or else only the ends of the holes
    };
    Contact contactOf(const domain::v1::ComponentFile& file, const ScrewSide& side, const std::vector<int>& holes);

}
