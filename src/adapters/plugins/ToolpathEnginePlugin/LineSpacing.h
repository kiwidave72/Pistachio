#pragma once

#include <algorithm>

namespace kinetica {

    // From the middle of one line to the middle of the next. The sides of a
    // line are round, so lines a full width apart leave gaps. They are moved
    // together until the plastic fills those, the same as in PrusaSlicer.
    inline float lineSpacing(float extrusionWidth, float layerHeight)
    {
        constexpr float k_quarterPi = 0.785398163f;
        return extrusionWidth - std::min(layerHeight, extrusionWidth) * (1.0f - k_quarterPi);
    }

} // namespace kinetica
