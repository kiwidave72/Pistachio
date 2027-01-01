#include "adapters/plugins/ToolpathEnginePlugin/FlowAndSpeedPhase.h"

#include "adapters/plugins/ToolpathEnginePlugin/LineSpacing.h"
#include "core/ParallelFor.h"

#include <algorithm>

namespace kinetica {

    namespace {

        // Lines are not slowed down below this to make a layer last longer.
        // Slower ones stay hot under the nozzle. PrusaSlicer's profile for the
        // CORE One has the same.
        constexpr float k_slowest = 20.0f;   // mm/s

        float lengthOf(const domain::v1::ToolpathSegment& segment)
        {
            return glm::distance(segment.start.position, segment.end.position);
        }

        double printTime(const domain::v1::ToolpathLayer& layer)
        {
            double seconds = 0.0;
            for (const auto& segment : layer.segments)
                if (segment.isExtruding()) seconds += lengthOf(segment) / segment.start.feedRate;
            return seconds;
        }

        void setSpeed(domain::v1::ToolpathSegment& segment, float speed)
        {
            segment.start.feedRate = speed;
            segment.end.feedRate = speed;
        }

        // Slows all lines down by the same part, but none below k_slowest.
        void slowDown(domain::v1::ToolpathLayer& layer, double wantedSeconds)
        {
            // Lines that reach k_slowest no longer help, so the others have to
            // slow down more. Each round finds the lines that reach it.
            double part = 1.0;
            for (;;)
            {
                double fixedSeconds = 0.0, otherSeconds = 0.0;
                for (const auto& segment : layer.segments)
                {
                    if (!segment.isExtruding()) continue;
                    const float speed = segment.start.feedRate;
                    if (speed * part <= k_slowest) fixedSeconds += lengthOf(segment) / (std::min)(speed, k_slowest);
                    else otherSeconds += lengthOf(segment) / speed;
                }
                if (otherSeconds <= 0.0 || fixedSeconds >= wantedSeconds) break;
                const double next = otherSeconds / (wantedSeconds - fixedSeconds);
                if (next >= part * 0.9999) break;
                part = next;
            }

            for (auto& segment : layer.segments)
            {
                if (!segment.isExtruding()) continue;
                const float speed = segment.start.feedRate;
                setSpeed(segment, (std::max)((std::min)(speed, k_slowest), static_cast<float>(speed * part)));
            }
        }

    } // anonymous namespace

    void FlowAndSpeedPhase::runLayer(domain::v1::ToolpathLayer& layer, bool first) const
    {
        const float height = first ? m_settings.layerHeights.first : m_settings.layerHeights.other;
        for (auto& segment : layer.segments)
        {
            if (!segment.isExtruding()) continue;

            // Lines this far apart fill the layer completely, so a line is as
            // much plastic as the space between it and the next.
            const float area = lineSpacing(segment.extrusionWidth, height) * height * m_settings.flowMultiplier;   // mm2
            segment.extrusionDelta = lengthOf(segment) * area / m_settings.filamentArea;

            float speed = m_settings.speedOf(segment.moveType);
            if (first) speed = (std::min)(speed, m_settings.firstLayerSpeed);
            setSpeed(segment, (std::min)(speed, m_settings.maxFlow / area));
        }

        // A line without length pushes nothing. It would count as travel.
        layer.segments.erase(std::remove_if(layer.segments.begin(), layer.segments.end(), [](const auto& segment)
            {
                return !segment.isExtruding() && segment.moveType != domain::v1::ToolpathMoveType::Travel;
            }), layer.segments.end());

        if (printTime(layer) < m_settings.minLayerTime) slowDown(layer, m_settings.minLayerTime);

        layer.conditions.nozzleTemperature = first ? m_settings.firstLayerNozzleTemperature : m_settings.nozzleTemperature;
        layer.conditions.bedTemperature = m_settings.bedTemperature;
        layer.conditions.fanPercent = first ? 0 : m_settings.fanPercent;
        layer.conditions.printSeconds = static_cast<float>(printTime(layer));
    }

    void FlowAndSpeedPhase::run(domain::v1::Toolpath& toolpath) const
    {
        core::parallelFor(toolpath.layers.size(), [&](size_t start, size_t end)
            {
                for (size_t index = start; index < end; ++index) runLayer(toolpath.layers[index], index == 0);
            });
    }

} // namespace kinetica
