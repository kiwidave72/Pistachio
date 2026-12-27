#pragma once

#include "domain/Toolpath.h"

#include <glm/glm.hpp>

#include <cstdint>

// The kinds of line that the toolpath view shows, with the color and the
// description of each. Used to draw them and for the panel that explains them.
struct ToolpathLineKind
{
    domain::v1::ToolpathMoveType type;
    const char* description;
    glm::vec3 color;
};

// In the order of the panel. Travel moves are not drawn.
inline constexpr ToolpathLineKind k_toolpathLineKinds[] = {
    { domain::v1::ToolpathMoveType::OuterWall, "Outer walls",              { 0.0f, 0.8f, 0.0f } },
    { domain::v1::ToolpathMoveType::InnerWall, "Inner walls",              { 0.0f, 0.55f, 0.9f } },
    { domain::v1::ToolpathMoveType::Perimeter, "Overhanging walls",        { 0.95f, 0.2f, 0.15f } },
    { domain::v1::ToolpathMoveType::Infill,    "Infill",                   { 0.9f, 0.55f, 0.0f } },
    { domain::v1::ToolpathMoveType::Skin,      "Solid layers and bridges", { 0.9f, 0.0f, 0.8f } },
    { domain::v1::ToolpathMoveType::Support,   "Support",                  { 0.95f, 0.85f, 0.2f } },
    { domain::v1::ToolpathMoveType::Skirt,     "Skirt and brim",           { 0.5f, 0.4f, 0.9f } },
    { domain::v1::ToolpathMoveType::Unknown,   "Other, such as gap fill",  { 0.6f, 0.6f, 0.6f } },
};

inline constexpr int k_toolpathLineKindCount = static_cast<int>(sizeof(k_toolpathLineKinds) / sizeof(k_toolpathLineKinds[0]));

// Sets of kinds are bits, one for each index in k_toolpathLineKinds.
inline constexpr uint32_t k_allToolpathLineKinds = (1u << k_toolpathLineKindCount) - 1u;

// The index in k_toolpathLineKinds. A type that is not there counts as "Other".
inline int toolpathLineKindIndex(domain::v1::ToolpathMoveType type)
{
    for (int i = 0; i < k_toolpathLineKindCount; ++i)
        if (k_toolpathLineKinds[i].type == type) return i;
    return k_toolpathLineKindCount - 1;
}
