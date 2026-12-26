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

    inline BoundingBox movedBy(BoundingBox box, glm::vec2 offset)
    {
        box.min += glm::vec3(offset, 0.0f);
        box.max += glm::vec3(offset, 0.0f);
        return box;
    }

    // The area of the plate that is under the box, in mm2. 0 if the box is
    // beside the plate.
    inline float areaOverPlate(const BoundingBox& part, glm::vec2 plateSize)
    {
        const glm::vec2 from = glm::max(glm::vec2(part.min), glm::vec2(0.0f));
        const glm::vec2 to = glm::min(glm::vec2(part.max), plateSize);
        return from.x < to.x && from.y < to.y ? (to.x - from.x) * (to.y - from.y) : 0.0f;
    }

    // Is all of the box above the plate? Only looks at X and Y, not at the height.
    inline bool isOnPlate(const BoundingBox& part, glm::vec2 plateSize)
    {
        constexpr float tolerance = 0.01f;   // mm, for rounding
        return part.min.x >= -tolerance && part.min.y >= -tolerance
            && part.max.x <= plateSize.x + tolerance && part.max.y <= plateSize.y + tolerance;
    }

} // namespace domain::v1
