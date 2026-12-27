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

inline glm::vec3 toolpathColor(int red, int green, int blue)
{
    return { red / 255.0f, green / 255.0f, blue / 255.0f };
}

// In the order of the panel, with the colors of PrusaSlicer's own preview, so
// that the two are easy to compare. Travel moves are not drawn.
inline const ToolpathLineKind k_toolpathLineKinds[] = {
    { domain::v1::ToolpathMoveType::OuterWall,        "Outer walls",        toolpathColor(255, 125, 56) },
    { domain::v1::ToolpathMoveType::InnerWall,        "Inner walls",        toolpathColor(255, 230, 77) },
    { domain::v1::ToolpathMoveType::Perimeter,        "Overhanging walls",  toolpathColor(31, 31, 255) },
    { domain::v1::ToolpathMoveType::Infill,           "Infill",             toolpathColor(176, 48, 41) },
    { domain::v1::ToolpathMoveType::Skin,             "Solid infill",       toolpathColor(150, 84, 204) },
    { domain::v1::ToolpathMoveType::TopSkin,          "Top solid infill",   toolpathColor(240, 64, 64) },
    { domain::v1::ToolpathMoveType::Bridge,           "Bridges",            toolpathColor(77, 128, 186) },
    { domain::v1::ToolpathMoveType::Ironing,          "Ironing",            toolpathColor(255, 140, 105) },
    { domain::v1::ToolpathMoveType::GapFill,          "Gap fill",           toolpathColor(255, 255, 255) },
    { domain::v1::ToolpathMoveType::Support,          "Support",            toolpathColor(0, 255, 0) },
    { domain::v1::ToolpathMoveType::SupportInterface, "Support interface",  toolpathColor(0, 128, 0) },
    { domain::v1::ToolpathMoveType::Skirt,            "Skirt and brim",     toolpathColor(0, 135, 110) },
    { domain::v1::ToolpathMoveType::WipeTower,        "Wipe tower",         toolpathColor(179, 227, 171) },
    { domain::v1::ToolpathMoveType::Unknown,          "Other",              toolpathColor(153, 153, 153) },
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
