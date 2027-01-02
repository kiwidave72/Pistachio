#pragma once

// -----------------------------------------------------------------------
// ComponentFeatures.h
//
// What a CAD file says about how its parts can be joined to others: the holes,
// pins and flat faces of every part, and where each part is. Plain data, filled
// by ports::IComponentFeatureReader. See docs/Pistachio-Mating.md.
//
// All lengths are in mm. Shapes are in their own coordinates, and a part places
// one of them in the coordinates of the file.
// -----------------------------------------------------------------------

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace domain::v1 {

    // A round hole, or a round pin if it is not a hole.
    struct RoundFeature
    {
        double radius = 0.0;
        bool isHole = true;
        glm::dvec3 from{ 0.0 };   // both ends of its axis
        glm::dvec3 to{ 0.0 };
    };

    struct FlatFace
    {
        glm::dvec3 center{ 0.0 };
        glm::dvec3 normal{ 0.0 };   // out of the part
        double area = 0.0;
    };

    struct PartShape
    {
        std::vector<RoundFeature> rounds;
        std::vector<FlatFace> flats;
        int faces = 0;          // all of them, also those that are not in here
        double volume = 0.0;
        glm::dvec3 min{ 0.0 };
        glm::dvec3 max{ 0.0 };

        glm::dvec3 size() const { return max - min; }
    };

    struct ComponentPart
    {
        std::string name;    // UTF-8
        int parent = -1;     // in ComponentFile::parts, -1 for the outermost ones
        int shape = -1;      // in ComponentFile::shapes, -1 for an assembly
        glm::dmat4 placement{ 1.0 };   // from its own coordinates to those of the file
    };

    struct ComponentFile
    {
        std::string path;    // UTF-8
        // Each part directly followed by those in it. Parts of the same shape share it.
        std::vector<ComponentPart> parts;
        std::vector<PartShape> shapes;
        // STL and 3MF files are for printing: their parts lie next to each other on the
        // plate, which says nothing about where they go.
        bool isForPrinting = false;
    };

}
