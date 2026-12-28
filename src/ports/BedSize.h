#pragma once

#include "rootstock/core/IConfigPort.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <string>

namespace ports {

    // The settings of the printer itself, in the printer profile file.
    inline constexpr const char* k_printerSettings = "printer.Settings";

    // One of the bed size settings, in mm.
    inline float bedSizeSetting(const nlohmann::json& value, float fallback)
    {
        // The settings editor lets any number through.
        constexpr float smallest = 20.0f, largest = 2000.0f;

        return value.is_number() ? std::clamp(value.get<float>(), smallest, largest) : fallback;
    }

    // Width and depth of the print bed in mm, from Bed Size X and Y in the
    // settings. Everything that needs the size of a build plate gets it from
    // here, or from the plate's mesh, which is made to this size.
    inline glm::vec2 bedSize(const IConfigPort& config)
    {
        return { bedSizeSetting(config.get(k_printerSettings, "bed.size.X"), 350.0f),
            bedSizeSetting(config.get(k_printerSettings, "bed.size.Y"), 350.0f) };
    }

    // The same for any printer profile. The one above is for the one in use.
    inline glm::vec2 bedSize(const IConfigPort& config, const std::string& printerId)
    {
        return { bedSizeSetting(config.getFrom(printerId, k_printerSettings, "bed.size.X"), 350.0f),
            bedSizeSetting(config.getFrom(printerId, k_printerSettings, "bed.size.Y"), 350.0f) };
    }

    // How high the printer can print above the bed in mm, from Bed Size Z.
    inline constexpr float k_defaultBuildHeight = 300.0f;

    inline float buildHeight(const IConfigPort& config)
    {
        return bedSizeSetting(config.get(k_printerSettings, "bed.size.Z"), k_defaultBuildHeight);
    }

} // namespace ports
