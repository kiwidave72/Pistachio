#include "adapters/plugins/ToolpathEnginePlugin/MotionSettings.h"

#include <sstream>
#include <stdexcept>

namespace kinetica {

    namespace {

        constexpr const char* k_print = "slicer.Settings";
        constexpr const char* k_toolhead = "slicer.toolheads.0.generalSettings";
        constexpr const char* k_filament = "filament.Settings.0.generalSettings";

        // The setting, which must be a number from least to most.
        float read(const ports::IConfigPort& config, const char* ns, const char* key, const char* name,
            float least, float most)
        {
            const nlohmann::json value = config.get(ns, key);
            if (!value.is_number()) throw std::runtime_error(std::string(name) + " is not a number");
            const float number = value.get<float>();
            if (number >= least && number <= most) return number;

            std::ostringstream problem;
            problem << name << " is " << number << ", but it must be from " << least << " to " << most;
            throw std::runtime_error(problem.str());
        }

        void checkTemperature(int temperature, int most, const char* name)
        {
            if (temperature <= most) return;
            throw std::runtime_error(std::string(name) + " is " + std::to_string(temperature)
                + " C, but the toolhead's HotEnd Max Temp is " + std::to_string(most) + " C");
        }

        void checkLayerHeight(float height, float nozzle, const char* name)
        {
            if (height <= nozzle) return;
            std::ostringstream problem;
            problem << name << " is " << height << " mm, which is more than the nozzle size of " << nozzle << " mm";
            throw std::runtime_error(problem.str());
        }

    } // anonymous namespace

    float MotionSettings::speedOf(domain::v1::ToolpathMoveType type) const
    {
        using domain::v1::ToolpathMoveType;
        switch (type)
        {
        case ToolpathMoveType::Infill:
        case ToolpathMoveType::Skin:
            return infillSpeed;
        default:
            // Walls, and what is seen or hangs in the air: top layers and bridges.
            return wallSpeed;
        }
    }

    MotionSettings readMotionSettings(const ports::IConfigPort& config)
    {
        MotionSettings settings;
        settings.layerHeights = readLayerHeights(config);

        const float nozzle = read(config, k_toolhead, "nozzle.size", "Nozzle Size", 0.1f, 2.0f);
        checkLayerHeight(settings.layerHeights.first, nozzle, "First Layer Height");
        checkLayerHeight(settings.layerHeights.other, nozzle, "Layer Height");
        (void)read(config, k_toolhead, "extrusionWidth.percent", "Extrusion Width", 50.0f, 300.0f);

        constexpr float k_quarterPi = 0.785398163f;
        const float diameter = read(config, k_filament, "diameter", "Filament Diameter", 1.0f, 3.5f);
        settings.filamentArea = k_quarterPi * diameter * diameter;
        settings.flowMultiplier = read(config, k_filament, "flow.multiplier", "Flow Multiplier", 0.5f, 2.0f);
        settings.maxFlow = read(config, k_toolhead, "toolHead.ExtrusionMaxSpeed", "Extrusion Max Speed", 0.1f, 1000.0f);

        const float maxSpeed = read(config, k_print, "slicer.maxSpeed", "Max Speed", 1.0f, 2000.0f);
        const auto partOfMaxSpeed = [&](const char* key, const char* name)
            {
                return maxSpeed * read(config, k_toolhead, key, name, 1.0f, 100.0f) / 100.0f;
            };
        settings.wallSpeed = partOfMaxSpeed("speeds.perimeter.percent", "Perimeter Speed");
        settings.infillSpeed = partOfMaxSpeed("speeds.infill.percent", "Infill Speed");
        settings.firstLayerSpeed = read(config, k_print, "slicer.firstLayerSpeed", "First Layer Speed", 1.0f, 2000.0f);
        settings.minLayerTime = read(config, k_filament, "min.layer.time", "Minimum Layer Time", 0.0f, 600.0f);

        // No hot end reaches 600 C, and no bed 200 C.
        const int hotEndMax = static_cast<int>(read(config, k_toolhead, "hotEndMaxTemp", "HotEnd Max Temp", 1.0f, 600.0f));
        settings.nozzleTemperature = static_cast<int>(read(config, k_filament, "temp", "Filament Temp", 1.0f, 600.0f));
        const int first = static_cast<int>(read(config, k_filament, "first.layer.temp", "First Layer Temp", 0.0f, 600.0f));
        settings.firstLayerNozzleTemperature = first > 0 ? first : settings.nozzleTemperature;
        checkTemperature(settings.nozzleTemperature, hotEndMax, "Filament Temp");
        checkTemperature(settings.firstLayerNozzleTemperature, hotEndMax, "First Layer Temp");
        settings.bedTemperature = static_cast<int>(read(config, k_filament, "bed.temp", "Bed Temp", 0.0f, 200.0f));
        settings.fanPercent = static_cast<int>(read(config, k_filament, "fan.speed", "Fan Speed", 0.0f, 100.0f));
        return settings;
    }

} // namespace kinetica
