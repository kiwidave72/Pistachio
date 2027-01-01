#pragma once

#include "adapters/plugins/ToolpathEnginePlugin/LayerHeights.h"
#include "domain/Toolpath.h"
#include "rootstock/core/IConfigPort.h"

namespace kinetica {

    // What the plate needs to know about the printer, toolhead, filament and
    // print profiles to plan flow, speeds, temperatures and fan. Percentages
    // are already worked out.
    struct MotionSettings
    {
        LayerHeights layerHeights;

        float filamentArea = 0.0f;       // of a cut through the filament, mm2
        float flowMultiplier = 1.0f;
        float maxFlow = 0.0f;            // mm3/s

        float wallSpeed = 0.0f;          // mm/s
        float infillSpeed = 0.0f;
        float firstLayerSpeed = 0.0f;    // the most, for every kind of line
        float minLayerTime = 0.0f;       // s

        int nozzleTemperature = 0;       // C
        int firstLayerNozzleTemperature = 0;
        int bedTemperature = 0;
        int fanPercent = 0;              // after the first layer

        float speedOf(domain::v1::ToolpathMoveType type) const;
    };

    // Of the toolhead in T0. Throws std::runtime_error, with words for the
    // user, if the settings can't work together or make no sense.
    MotionSettings readMotionSettings(const ports::IConfigPort& config);

} // namespace kinetica
