#include "adapters/plugins/ToolpathEnginePlugin/SolidLayersPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/LineFill.h"
#include "adapters/plugins/ToolpathEnginePlugin/LineSpacing.h"
#include "adapters/plugins/ToolpathEnginePlugin/PolygonTools.h"

namespace kinetica {

    namespace {

        using Clipper2Lib::FillRule;
        using Clipper2Lib::Paths64;

        // How far the lines press into the walls, as a part of their spacing.
        constexpr double k_overlap = 0.25;

    } // anonymous namespace

    SolidLayersPhase::SolidLayersPhase(const ports::IConfigPort& config)
        : m_topLayers(ports::getConfig<int>(config, "slicer.Settings", "slicer.topLayerCount"))
        , m_bottomLayers(ports::getConfig<int>(config, "slicer.Settings", "slicer.bottomLayerCount"))
        , m_heights(readLayerHeights(config))
        , m_extrusionWidth(ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "nozzle.size")
            * ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "extrusionWidth.percent") / 100.0f)
        , m_angle(ports::getConfig<float>(config, "slicer.infill.rectilinear.settings", "angle"))
    {
    }

    void SolidLayersPhase::run(const std::vector<domain::v1::WallGenerationResult>& layers, size_t layerIndex,
        domain::v1::InfillRegion& region) const
    {
        if (region.polygons.empty()) return;

        const float z = region.polygons.front().front().z;
        const Paths64 inside = toPaths(region.polygons);

        // The region starts at the middle of the innermost wall. The lines stay
        // next to that wall, and press into it a little so that they stick.
        const Paths64 besideWalls = offset(inside, -spacing(layerIndex) * (1.0 - k_overlap));
        const auto toFill = [&](const Paths64& paths)
            {
                return toPolygons(Clipper2Lib::Intersect(paths, besideWalls, FillRule::NonZero), z);
            };

        // What is left of the paths where another layer has material too.
        // There is none above the last layer or below the first one.
        const auto coveredBy = [&](const Paths64& paths, long long other)
            {
                if (other < 0 || other >= static_cast<long long>(layers.size())) return Paths64{};
                return Clipper2Lib::Intersect(paths, toPaths(layers[other].material), FillRule::NonZero);
            };

        // The same, but without the walls of that layer.
        const auto insideOf = [&](const Paths64& paths, long long other)
            {
                if (other < 0 || other >= static_cast<long long>(layers.size())) return Paths64{};
                Paths64 otherInside = toPaths(layers[other].innermostOuterBoundaries);
                const Paths64 holes = toPaths(layers[other].innermostHoleBoundaries);
                otherInside.insert(otherInside.end(), holes.begin(), holes.end());
                return Clipper2Lib::Intersect(paths, otherInside, FillRule::NonZero);
            };

        // Where a wall moves sideways from layer to layer, the layers around it
        // are solid too. Otherwise a slope is only as thick as its walls. The
        // wall counts as one of the solid layers, so this looks one layer less far.
        const long long at = static_cast<long long>(layerIndex);
        Paths64 covered = inside;
        const auto look = [&](int solidLayers, int direction)
            {
                for (int step = 1; step <= solidLayers && !covered.empty(); ++step)
                    covered = step < solidLayers ? insideOf(covered, at + step * direction)
                        : coveredBy(covered, at + step * direction);
            };
        look(m_topLayers, 1);
        look(m_bottomLayers, -1);

        const auto keep = [&](const Paths64& paths) { return withoutNarrowParts(paths, m_extrusionWidth); };
        const Paths64 solid = keep(Clipper2Lib::Difference(inside, covered, FillRule::NonZero));

        Paths64 top;
        if (m_topLayers > 0)
            top = keep(Clipper2Lib::Difference(solid, coveredBy(solid, at + 1), FillRule::NonZero));

        region.topSkin = toFill(top);
        region.solid = toFill(Clipper2Lib::Difference(solid, top, FillRule::NonZero));
        region.polygons = toFill(Clipper2Lib::Difference(inside, solid, FillRule::NonZero));
    }

    std::vector<domain::v1::ToolpathSegment> SolidLayersPhase::fill(const domain::v1::InfillRegion& region,
        int layerIndex, float z) const
    {
        LineFill lines;
        lines.spacing = spacing(layerIndex);
        lines.extrusionWidth = m_extrusionWidth;
        lines.angle = turnedAngle(m_angle, layerIndex);

        lines.moveType = domain::v1::ToolpathMoveType::Skin;
        auto segments = fillWithLines(region.solid, lines, z);

        lines.moveType = domain::v1::ToolpathMoveType::TopSkin;
        const auto top = fillWithLines(region.topSkin, lines, z);
        segments.insert(segments.end(), top.begin(), top.end());
        return segments;
    }

    float SolidLayersPhase::spacing(size_t layerIndex) const
    {
        return lineSpacing(m_extrusionWidth, layerIndex == 0 ? m_heights.first : m_heights.other);
    }

} // namespace kinetica
