#pragma once

// Compares the shapes of parts, to find a part that was made to take the place of
// another one.

#include "domain/ComponentFeatures.h"

#include <glm/glm.hpp>

#include <vector>

namespace resolver {

    // What is needed of a shape to compare it with many others.
    struct Solid
    {
        struct Hole
        {
            glm::dvec3 point{ 0.0 };
            glm::dvec3 axis{ 0.0 };
            double radius = 0.0;
        };

        explicit Solid(const domain::v1::PartShape& shape);

        std::vector<domain::v1::FlatFace> flats;   // the largest ones
        std::vector<Hole> holes;
        double flatArea = 0.0;    // of all of them
        double volume = 0.0;
        glm::dvec3 min{ 0.0 };
        glm::dvec3 max{ 0.0 };
        glm::dvec3 sorted{ 0.0 }; // its size, from small to large
    };

    struct LookAlike
    {
        glm::dmat4 placement{ 1.0 };   // from the coordinates of the first shape to those of the second
        double first = 0.0;     // how much of the flat area of the first one is also on the second, from 0 to 1
        double second = 0.0;    // and the other way around
        int holes = 0;          // that are in the same place

        double score() const;
        bool isSame(const Solid& a, const Solid& b) const;   // and not only alike
    };

    // Two of the three sizes are about the same. Cheap, to skip most of the others.
    bool hasLikeSize(const Solid& a, const Solid& b);

    // Turns the first one in the 24 ways that keep its axes along those of the second
    // one, and moves it to where most of its flat faces are on those of the other.
    // Gives the best way, and others that are just as good for a symmetric shape.
    // Empty if they are not alike.
    std::vector<LookAlike> lookAlikes(const Solid& a, const Solid& b);

}
