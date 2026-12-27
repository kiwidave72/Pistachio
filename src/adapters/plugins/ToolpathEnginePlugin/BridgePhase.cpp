#include "adapters/plugins/ToolpathEnginePlugin/BridgePhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/LineFill.h"
#include "adapters/plugins/ToolpathEnginePlugin/LineSpacing.h"
#include "adapters/plugins/ToolpathEnginePlugin/PolygonTools.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace kinetica {

    namespace {

        using Clipper2Lib::Difference;
        using Clipper2Lib::FillRule;
        using Clipper2Lib::Intersect;
        using Clipper2Lib::Paths64;

        // Narrower parts are printed as before. Over infill, the solid parts
        // next to them hold them well enough. In lines.
        constexpr double k_fewestLinesOverAir = 1.0;
        constexpr double k_fewestLinesOverInfill = 3.0;

        // How far a bridge over air reaches onto what holds it. mm
        constexpr double k_anchor = 2.0;

        // The same over infill. PrusaSlicer runs each line up to the next line
        // of infill, which is about this far. mm
        constexpr double k_infillAnchor = 1.5;

        // Directions that are tried for a bridge over air. Degrees
        constexpr int k_angleStep = 5;

        // Outlines, each with its own holes.
        std::vector<Paths64> separateParts(const Paths64& paths)
        {
            Clipper2Lib::PolyTree64 tree;
            Clipper2Lib::BooleanOp(Clipper2Lib::ClipType::Union, FillRule::NonZero, paths, {}, tree);

            std::vector<Paths64> parts;
            std::vector<const Clipper2Lib::PolyPath64*> parents{ &tree };
            while (!parents.empty())
            {
                const auto* parent = parents.back();
                parents.pop_back();
                for (const auto& outline : *parent)
                {
                    Paths64 part{ outline->Polygon() };
                    for (const auto& hole : *outline)
                    {
                        part.push_back(hole->Polygon());
                        parents.push_back(hole.get());
                    }
                    parts.push_back(std::move(part));
                }
            }
            return parts;
        }

        bool isInside(const Clipper2Lib::Point64& point, const Paths64& paths)
        {
            bool inside = false;
            for (const auto& path : paths)
                if (Clipper2Lib::PointInPolygon(point, path) == Clipper2Lib::PointInPolygonResult::IsInside)
                    inside = !inside;
            return inside;
        }

        // How well lines in one direction cross a gap.
        struct Crossing
        {
            double held = 0.0;      // the part of their length with both ends on something, 0 to 1
            double longest = 0.0;   // free way of such a line
        };

        Crossing cross(const Paths64& gap, const Paths64& support, double angle, double lineWidth)
        {
            const glm::dvec2 along(std::cos(glm::radians(angle)), std::sin(glm::radians(angle)));
            const glm::dvec2 across(-along.y, along.x);
            const auto bounds = Clipper2Lib::GetBounds(gap);
            const glm::dvec2 center((bounds.left + bounds.right) / 2.0, (bounds.top + bounds.bottom) / 2.0);
            const double reach = std::hypot(double(bounds.Width()), double(bounds.Height())) / 2.0 + k_polygonScale;
            // Enough lines to judge by, also for a big gap.
            const double step = std::max(lineWidth * k_polygonScale, reach / 50.0);
            const auto toPoint = [](const glm::dvec2& at)
                {
                    return Clipper2Lib::Point64(static_cast<int64_t>(at.x), static_cast<int64_t>(at.y));
                };

            Paths64 lines;
            for (double at = -reach + step / 2.0; at < reach; at += step)
                lines.push_back({ toPoint(center + across * at - along * reach), toPoint(center + across * at + along * reach) });

            Clipper2Lib::Clipper64 clipper;
            clipper.AddOpenSubject(lines);
            clipper.AddClip(gap);
            Paths64 closed, pieces;
            clipper.Execute(Clipper2Lib::ClipType::Intersection, FillRule::NonZero, closed, pieces);

            Crossing result;
            double total = 0.0;
            const glm::dvec2 beyond = along * (lineWidth * k_polygonScale);
            for (const auto& piece : pieces)
            {
                if (piece.size() < 2) continue;
                glm::dvec2 from(double(piece.front().x), double(piece.front().y));
                glm::dvec2 to(double(piece.back().x), double(piece.back().y));
                if (glm::dot(to - from, along) < 0.0) std::swap(from, to);
                const double length = glm::distance(from, to);
                total += length;
                if (!isInside(toPoint(from - beyond), support) || !isInside(toPoint(to + beyond), support)) continue;
                result.held += length;
                result.longest = std::max(result.longest, length);
            }
            if (total > 0.0) result.held /= total;
            return result;
        }

        // Nothing if lines are not held at both ends in any direction.
        std::optional<float> bestAngle(const Paths64& gap, const Paths64& support, double lineWidth)
        {
            constexpr double k_asGood = 0.02;

            std::optional<float> best;
            Crossing bestCrossing;
            for (int angle = 0; angle < 180; angle += k_angleStep)
            {
                const Crossing crossing = cross(gap, support, angle, lineWidth);
                const bool better = crossing.held > bestCrossing.held + k_asGood
                    || (crossing.held > bestCrossing.held - k_asGood && crossing.longest < bestCrossing.longest);
                if (crossing.held <= 0.0 || !better) continue;
                best = static_cast<float>(angle);
                bestCrossing = crossing;
            }
            return best;
        }

    } // anonymous namespace

    BridgePhase::BridgePhase(const ports::IConfigPort& config)
        : m_heights(readLayerHeights(config))
        , m_extrusionWidth(ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "nozzle.size")
            * ports::getConfig<float>(config, "slicer.toolheads.0.generalSettings", "extrusionWidth.percent") / 100.0f)
        , m_density(ports::getConfig<float>(config, "slicer.infill.rectilinear.settings", "density"))
        , m_angle(ports::getConfig<float>(config, "slicer.infill.rectilinear.settings", "angle"))
    {
    }

    void BridgePhase::run(const std::vector<domain::v1::WallGenerationResult>& layers,
        std::vector<domain::v1::InfillRegion>& regions) const
    {
        // The first layer lies on the bed.
        for (size_t index = 1; index < regions.size(); ++index)
            run(layers[index - 1], regions[index - 1], regions[index], static_cast<int>(index));
    }

    void BridgePhase::run(const domain::v1::WallGenerationResult& wallsBelow,
        const domain::v1::InfillRegion& regionBelow, domain::v1::InfillRegion& region, int layerIndex) const
    {
        if (region.solid.empty() && region.topSkin.empty()) return;

        const float z = region.solid.empty() ? region.topSkin.front().front().z : region.solid.front().front().z;
        Paths64 solid = toPaths(region.solid);
        Paths64 top = toPaths(region.topSkin);
        Paths64 infill = toPaths(region.polygons);

        const Paths64 below = toPaths(wallsBelow.material);
        const Paths64 infillBelow = toPaths(regionBelow.polygons);

        // Without infill, the space inside the part below is air too.
        const bool hasInfill = m_density > 0.0f;
        const Paths64 support = hasInfill ? below : Difference(below, infillBelow, FillRule::NonZero);

        // A little further, onto what holds the bridge.
        const auto widened = [](const Paths64& gap, const Paths64& within, double anchor)
            {
                return gap.empty() ? gap : Intersect(offset(gap, anchor), within, FillRule::NonZero);
            };
        const auto add = [&](const Paths64& bridge, float angle)
            {
                solid = Difference(solid, bridge, FillRule::NonZero);
                top = Difference(top, bridge, FillRule::NonZero);
                infill = Difference(infill, bridge, FillRule::NonZero);
                region.bridges.push_back({ toPolygons(bridge, z), angle });
            };
        const auto fillable = [&]
            {
                Paths64 all = solid;
                all.insert(all.end(), infill.begin(), infill.end());
                return Clipper2Lib::Union(all, FillRule::NonZero);
            };

        // Over air. This can be the top surface at the same time.
        Paths64 anySolid = solid;
        anySolid.insert(anySolid.end(), top.begin(), top.end());
        const Paths64 air = withoutNarrowParts(Difference(anySolid, support, FillRule::NonZero),
            m_extrusionWidth * k_fewestLinesOverAir);
        for (const Paths64& gap : separateParts(air))
        {
            const auto angle = bestAngle(gap, support, m_extrusionWidth);
            if (!angle) continue;
            Paths64 within = fillable();
            within.insert(within.end(), top.begin(), top.end());
            const Paths64 bridge = widened(gap, Clipper2Lib::Union(within, FillRule::NonZero), k_anchor);
            if (!bridge.empty()) add(bridge, *angle);
        }

        // Over infill.
        if (hasInfill && m_density < 100.0f)
        {
            const Paths64 gap = withoutNarrowParts(Intersect(solid, infillBelow, FillRule::NonZero),
                m_extrusionWidth * k_fewestLinesOverInfill);
            const Paths64 bridge = widened(gap, fillable(), k_infillAnchor);
            if (!bridge.empty()) add(bridge, turnedAngle(m_angle, layerIndex));
        }

        region.solid = toPolygons(solid, z);
        region.topSkin = toPolygons(top, z);
        region.polygons = toPolygons(infill, z);
    }

    std::vector<domain::v1::ToolpathSegment> BridgePhase::fill(const domain::v1::InfillRegion& region, float z) const
    {
        std::vector<domain::v1::ToolpathSegment> segments;
        for (const auto& bridge : region.bridges)
        {
            LineFill lines;
            lines.spacing = lineSpacing(m_extrusionWidth, m_heights.other);
            lines.extrusionWidth = m_extrusionWidth;
            lines.angle = bridge.angle;
            lines.moveType = domain::v1::ToolpathMoveType::Bridge;
            const auto added = fillWithLines(bridge.polygons, lines, z);
            segments.insert(segments.end(), added.begin(), added.end());
        }
        return segments;
    }

} // namespace kinetica
