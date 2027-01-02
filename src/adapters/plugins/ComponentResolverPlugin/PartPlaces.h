#pragma once

// Where the parts of a file are.

#include "domain/ComponentFeatures.h"
#include "ports/IComponentResolver.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <limits>
#include <vector>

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

    // About how much of a box is inside any of the others. They can lie in each other.
    inline double coveredVolume(const Box& box, const std::vector<Box>& others)
    {
        constexpr int k_steps = 8;
        std::vector<const Box*> near;
        double most = 0.0;
        for (const Box& other : others)
            if (const double common = commonVolume(box, other); common > 0.0)
            {
                near.push_back(&other);
                most = std::max(most, common);
            }
        if (near.size() < 2) return most;

        int inside = 0;
        for (int i = 0; i < k_steps * k_steps * k_steps; ++i)
        {
            const glm::dvec3 step(i % k_steps, i / k_steps % k_steps, i / k_steps / k_steps);
            const glm::dvec3 point = box.min + box.size() * (step + 0.5) / static_cast<double>(k_steps);
            inside += std::any_of(near.begin(), near.end(), [&](const Box* other)
                { return glm::all(glm::lessThanEqual(other->min, point)) && glm::all(glm::lessThanEqual(point, other->max)); });
        }
        return std::max(most, box.volume() * inside / (k_steps * k_steps * k_steps));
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
