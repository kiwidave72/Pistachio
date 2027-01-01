#include "adapters/plugins/ToolpathEnginePlugin/SlicerSettings.h"

#include "adapters/plugins/ToolpathEnginePlugin/RectilinearInfillStrategy.h"

#include <string>

namespace kinetica {

    void registerSlicerSettings(ports::IConfigPort& config)
    {
        using ports::SettingInfo;
        using ports::SettingType;

        const std::string ns = "slicer.Settings";
        const RectilinearInfillStrategy rectilinear;

        config.registerSetting(SettingInfo(ns, "slicer.firstLayerHeight", "First Layer Height", "",
            "", SettingType::Float, 0.2, "", false));
        config.registerSetting(SettingInfo(ns, "slicer.layerHeight", "Layer Height", "",
            "", SettingType::Float, 0.2, "", false));

        config.registerSetting(SettingInfo(ns, "slicer.wallCount", "Wall Count", "Number of perimeter loops",
            "Walls", SettingType::Int, 2, "", false));
        config.registerSetting(SettingInfo(ns, "slicer.topLayerCount", "Top Layers", "Solid layers before top surface",
            "Walls", SettingType::Int, 4, "", false));
        config.registerSetting(SettingInfo(ns, "slicer.bottomLayerCount", "Bottom Layers", "Solid layers before infill begins",
            "Walls", SettingType::Int, 4, "", false));

        config.registerSetting(SettingInfo(ns, "slicer.maxSpeed", "Max Speed",
            "Global speed ceiling (mm/s), may be overridden by printer/kinematics profile later",
            "Speed", SettingType::Float, 100.0, "", false));

        config.registerSetting(SettingInfo(ns, "slicer.firstLayerSpeed", "First Layer Speed",
            "The most for every line of the first layer (mm/s), so that it sticks to the bed",
            "Speed", SettingType::Float, 45.0, "", false));

        config.registerSetting(SettingInfo(ns, "slicer.infill", "Infill", "Which registered infill strategy is currently in use",
            "Infill", SettingType::String, rectilinear.id(), "", false));
        for (const auto& setting : rectilinear.getSettingsSchema()) config.registerSetting(setting);
    }

} // namespace kinetica
