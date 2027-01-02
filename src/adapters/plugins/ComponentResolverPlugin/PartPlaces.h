#pragma once

// Where the parts of a file are.

#include "domain/ComponentFeatures.h"
#include "ports/IComponentResolver.h"

#include <glm/glm.hpp>

#include <limits>

namespace resolver {

    struct Box
    {
        glm::dvec3 min{ std::numeric_limits<double>::max() };
        glm::dvec3 max{ std::numeric_limits<double>::lowest() };

        void add(const Box& other)
        {
            min = glm::min(min, other.min);
            max = glm::max(max, other.max);
        }
        glm::dvec3 size() const { return max - min; }
        double volume() const { return size().x * size().y * size().z; }
    };

    // The volume that is in both.
    inline double commonVolume(const Box& a, const Box& b)
    {
        const glm::dvec3 size = glm::max(glm::min(a.max, b.max) - glm::max(a.min, b.min), glm::dvec3(0.0));
        return size.x * size.y * size.z;
    }

    // Of a part that has a shape.
    inline Box boxOf(const domain::v1::ComponentFile& file, const domain::v1::ComponentPart& part, const glm::dmat4& placement = glm::dmat4(1.0))
    {
        const domain::v1::PartShape& shape = file.shapes[part.shape];
        Box box;
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::dvec3 point(placement * part.placement * glm::dvec4(corner & 1 ? shape.max.x : shape.min.x,
                corner & 2 ? shape.max.y : shape.min.y, corner & 4 ? shape.max.z : shape.min.z, 1.0));
            box.add({ point, point });
        }
        return box;
    }

    inline bool isIn(const domain::v1::ComponentFile& file, int part, int assembly)
    {
        for (; part >= 0; part = file.parts[part].parent)
            if (part == assembly) return true;
        return false;
    }

    inline ports::PartInFile inFile(const domain::v1::ComponentFile& file, int part)
    {
        const int parent = file.parts[part].parent;
        return { file.parts[part].name, parent >= 0 ? file.parts[parent].name : std::string(), file.parts[part].placement };
    }

}
