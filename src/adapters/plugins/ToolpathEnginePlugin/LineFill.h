#pragma once

// -----------------------------------------------------------------------
// LineFill.h
//
// Fills polygons with parallel lines. Neighbouring lines are joined into one
// path where that stays inside. Infill and solid layers both use it.
// -----------------------------------------------------------------------

#include "domain/Toolpath.h"

#include <glm/glm.hpp>
#include <vector>

namespace kinetica {

    struct LineFill
    {
        float spacing = 0.0f;          // from the middle of one line to the next, mm
        float extrusionWidth = 0.0f;   // mm
        float angle = 0.0f;            // degrees
        domain::v1::ToolpathMoveType moveType = domain::v1::ToolpathMoveType::Infill;
    };

    // Every other layer is turned, so the lines cross the ones below.
    inline float turnedAngle(float angle, int layerIndex)
    {
        return layerIndex % 2 != 0 ? angle + 90.0f : angle;
    }

    // Holes are polygons that run the other way around.
    std::vector<domain::v1::ToolpathSegment> fillWithLines(
        const std::vector<std::vector<glm::vec3>>& polygons,
        const LineFill& fill, float z);

} // namespace kinetica
