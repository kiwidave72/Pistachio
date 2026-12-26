#pragma once
#include "domain/ModelCache.h"
#include "domain/Transform.h"

#include <glm/glm.hpp>

#include <limits>

namespace domain::v1 {

    // The box around a part on its plate, with its rotation and scale. In plate
    // coordinates: 0, 0 is the front left corner of the plate. Goes through all
    // vertices, because turning the box of the mesh gives one that is too big.
    inline BoundingBox boundsOnPlate(const Mesh& mesh, const Transform& transform)
    {
        BoundingBox box;
        if (mesh.vertices.empty())
        {
            box.min = box.max = transform.position;
            return box;
        }

        box.min = glm::vec3((std::numeric_limits<float>::max)());
        box.max = -box.min;

        const glm::mat4 toPlate = transform.matrix();
        for (const auto& vertex : mesh.vertices)
        {
            const glm::vec3 position(toPlate * glm::vec4(vertex.position, 1.0f));
            box.min = glm::min(box.min, position);
            box.max = glm::max(box.max, position);
        }
        return box;
    }

    // Is all of the box above the plate? Only looks at X and Y, not at the height.
    inline bool isOnPlate(const BoundingBox& part, glm::vec2 plateSize)
    {
        constexpr float tolerance = 0.01f;   // mm, for rounding
        return part.min.x >= -tolerance && part.min.y >= -tolerance
            && part.max.x <= plateSize.x + tolerance && part.max.y <= plateSize.y + tolerance;
    }

} // namespace domain::v1
