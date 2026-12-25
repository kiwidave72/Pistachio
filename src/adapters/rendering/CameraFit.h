#pragma once

#include "adapters/rendering/I3DViewportGLRender.h"   // CameraState

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

// How far a camera with this target, yaw and pitch must be to see the whole
// rectangle on the ground (world Y = 0), with a small margin. fovYRadians and
// aspect must be those of the viewport it is shown in.
inline float distanceToFitGroundRect(glm::vec2 minXZ, glm::vec2 maxXZ, const CameraState& camera,
    float fovYRadians, float aspect)
{
    // The same axes as buildCameraContext(), which can't be used here because
    // it needs the distance.
    const glm::vec3 right(std::sin(camera.yaw), 0.0f, -std::cos(camera.yaw));
    const glm::vec3 forward(
        -std::cos(camera.pitch) * std::cos(camera.yaw),
        -std::sin(camera.pitch),
        -std::cos(camera.pitch) * std::sin(camera.yaw));
    const glm::vec3 up = -glm::normalize(glm::cross(right, forward));

    const glm::vec3 corners[4] = {
        glm::vec3(minXZ.x, 0.0f, minXZ.y),
        glm::vec3(maxXZ.x, 0.0f, minXZ.y),
        glm::vec3(minXZ.x, 0.0f, maxXZ.y),
        glm::vec3(maxXZ.x, 0.0f, maxXZ.y),
    };

    // The distance at which every corner is inside the frustum. A corner
    // nearer to the camera than the target looks bigger, so it needs
    // extra distance (dot(offset, forward) is negative there).
    const float tanHalfY = std::tan(fovYRadians * 0.5f);
    const float tanHalfX = tanHalfY * aspect;
    float distance = 0.0f;
    for (const glm::vec3& corner : corners)
    {
        const glm::vec3 offset = corner - camera.target;
        const float forWidth = std::fabs(glm::dot(offset, right)) / tanHalfX;
        const float forHeight = std::fabs(glm::dot(offset, up)) / tanHalfY;
        distance = (std::max)(distance, (std::max)(forWidth, forHeight) - glm::dot(offset, forward));
    }
    return distance * 1.1f;   // small margin off the frustum edge
}
