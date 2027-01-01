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

        // Gives the layer one top speed, so the fastest lines slow down first
        // and the walls keep theirs for as long as possible. Only for a layer
        // that takes less than wantedSeconds.
        void slowDown(domain::v1::ToolpathLayer& layer, double wantedSeconds)
        {
            // Lines that are slower than the top speed stay as they are. They
            // take longer than they would at the top speed, so each round that
            // finds more of them can raise it for the others.
            double topSpeed = 0.0;
            for (;;)
            {
                double slowSeconds = 0.0, fastLength = 0.0;
                for (const auto& segment : layer.segments)
                {
                    if (!segment.isExtruding()) continue;
                    if (segment.start.feedRate <= topSpeed) slowSeconds += lengthOf(segment) / segment.start.feedRate;
                    else fastLength += lengthOf(segment);
                }
                if (fastLength <= 0.0 || slowSeconds >= wantedSeconds) break;
                const double next = fastLength / (wantedSeconds - slowSeconds);
                if (next <= topSpeed * 1.0001) break;
                topSpeed = next;
            }

            const float most = (std::max)(static_cast<float>(topSpeed), k_slowest);
            for (auto& segment : layer.segments)
                if (segment.isExtruding()) setSpeed(segment, (std::min)(segment.start.feedRate, most));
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
