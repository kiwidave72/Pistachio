#pragma once

#include "rootstock/core/IConfigPort.h"

#include <stdexcept>
#include <string>

namespace kinetica {

    struct LayerHeights
    {
        float first = 0.0f;   // mm
        float other = 0.0f;   // mm
    };

    // Reads the layer heights from the settings. Throws if one is too small:
    // slicing goes up one layer at a time, so with a height of zero it would
    // never reach the top of a part.
    inline LayerHeights readLayerHeights(const ports::IConfigPort& config)
    {
        constexpr float k_smallest = 0.01f;

        auto read = [&](const char* key, const char* name)
            {
                const float height = ports::getConfig<float>(config, "slicer.Settings", key);
                if (!(height >= k_smallest))
                    throw std::runtime_error(std::string(name) + " must be at least 0.01 mm");
                return height;
            };

        LayerHeights heights;
        heights.first = read("slicer.firstLayerHeight", "First Layer Height");
        heights.other = read("slicer.layerHeight", "Layer Height");
        return heights;
    }

} // namespace kinetica
