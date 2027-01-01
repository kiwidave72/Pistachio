#pragma once

#include "adapters/plugins/ToolpathEnginePlugin/MotionSettings.h"
#include "domain/Toolpath.h"

namespace kinetica {

    // Part of planning the whole bed, so it runs after all parts are put
    // together. Gives every printed line the filament it needs and a speed, and
    // every layer its temperatures, fan and time.
    //
    // The time has no travel moves and no speeding up or slowing down in it,
    // because those are not planned yet. A real layer takes longer, so it gets
    // at least the time to cool that was asked for.
    class FlowAndSpeedPhase
    {
    public:
        explicit FlowAndSpeedPhase(const MotionSettings& settings) : m_settings(settings) {}

        void run(domain::v1::Toolpath& toolpath) const;

    private:
        void runLayer(domain::v1::ToolpathLayer& layer, bool first) const;

        MotionSettings m_settings;
    };

} // namespace kinetica
