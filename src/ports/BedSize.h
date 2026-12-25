#pragma once

#include "ports/IConfigPort.h"

#include <glm/glm.hpp>

#include <algorithm>

namespace ports {

    // Width and depth of the print bed in mm, from Bed Size X and Y in the
    // settings. Everything that needs the size of a build plate gets it from
    // here, or from the plate's mesh, which is made to this size.
    inline glm::vec2 bedSize(const IConfigPort& config)
    {
        // The settings editor lets any number through.
        constexpr float smallest = 20.0f, largest = 2000.0f, fallback = 350.0f;

        auto read = [&](const char* key)
            {
                const nlohmann::json value = config.get("slicer.Settings", key);
                return value.is_number() ? std::clamp(value.get<float>(), smallest, largest) : fallback;
            };
        return { read("bed.size.X"), read("bed.size.Y") };
    }

} // namespace ports
