#include "adapters/plugins/ToolpathEnginePlugin/RectilinearInfillStrategy.h"
#include "adapters/plugins/ToolpathEnginePlugin/LineFill.h"

namespace kinetica {

    std::vector<ports::SettingInfo> RectilinearInfillStrategy::getSettingsSchema() const
    {
        using ports::SettingInfo;
        using ports::SettingType;

        return {
            SettingInfo("slicer.infill.rectilinear.settings", "density", "Infill Density",
                "Percentage fill (0-100)", "Infill", SettingType::Float, 20.0, "", false),
            SettingInfo("slicer.infill.rectilinear.settings", "angle", "Infill Angle",
                "Degrees, alternates 90 per layer for cross-hatching", "Infill", SettingType::Float, 45.0, "", false),
        };
    }

    std::vector<domain::v1::ToolpathSegment> RectilinearInfillStrategy::generate(
        const domain::v1::InfillRegion& region,
        int layerIndex,
        float z,
        const ports::IConfigPort& config)
    {
        if (region.polygons.empty()) return {};

        float density = ports::getConfig<float>(config, "slicer.infill.rectilinear.settings", "density");
        float angleDeg = ports::getConfig<float>(config, "slicer.infill.rectilinear.settings", "angle");
        float nozzleSize = ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "nozzle.size");
        float extrusionWidthPct = ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "extrusionWidth.percent");
        float extrusionWidth = nozzleSize * (extrusionWidthPct / 100.0f);

        if (density <= 0.0f) return {};

        LineFill fill;
        fill.spacing = extrusionWidth / (density / 100.0f);
        fill.extrusionWidth = extrusionWidth;
        fill.angle = turnedAngle(angleDeg, layerIndex);
        return fillWithLines(region.polygons, fill, z);
    }

} // namespace kinetica
