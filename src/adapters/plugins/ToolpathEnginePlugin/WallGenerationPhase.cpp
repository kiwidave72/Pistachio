#include "adapters/plugins/ToolpathEnginePlugin/WallGenerationPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/LayerHeights.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cstdint>

namespace kinetica {

    namespace {

        constexpr double kClipperScale = 100000.0;

        // Points that bend an outline by less than this are left out. Outlines
        // have many points that almost touch, and moving those gives spikes. mm
        constexpr double k_detail = 0.005;

        // Loops shorter than this are what is left of a gap that closed. mm
        constexpr double k_shortestLoop = 0.05;

        // A corner that would stick out further than this many times the offset
        // is cut off. The same as in PrusaSlicer.
        constexpr double k_miterLimit = 3.0;

        // Gaps up to twice as wide as this are closed. They are too narrow to
        // print. The same as PrusaSlicer's slice_closing_radius. mm
        constexpr double k_closingRadius = 0.049;

        // One piece of material: its outline, and the outlines of its holes.
        // Outlines run counterclockwise and holes clockwise.
        using Island = Clipper2Lib::Paths64;

        Clipper2Lib::Path64 contourToPath(const domain::v1::Contour& contour)
        {
            Clipper2Lib::Path64 path;
            path.reserve(contour.points.size());
            for (auto& p : contour.points)
                path.push_back(Clipper2Lib::Point64(
                    static_cast<int64_t>(p.x * kClipperScale),
                    static_cast<int64_t>(p.y * kClipperScale)));

            if (Clipper2Lib::IsPositive(path) != contour.isOuter)
                std::reverse(path.begin(), path.end());
            return path;
        }

        std::vector<glm::vec3> pathToContour(const Clipper2Lib::Path64& path, float z)
        {
            std::vector<glm::vec3> points;
            points.reserve(path.size());
            for (auto& pt : path)
                points.push_back(glm::vec3(
                    static_cast<float>(pt.x / kClipperScale),
                    static_cast<float>(pt.y / kClipperScale),
                    z));
            return points;
        }

        void collectIslands(const Clipper2Lib::PolyPath64& parent, std::vector<Island>& islands)
        {
            for (const auto& outline : parent)
            {
                Island island{ outline->Polygon() };
                for (const auto& hole : *outline)
                    island.push_back(hole->Polygon());
                islands.push_back(std::move(island));

                // Islands inside the holes.
                for (const auto& hole : *outline)
                    collectIslands(*hole, islands);
            }
        }

        Clipper2Lib::Paths64 cleanUp(const Clipper2Lib::Paths64& contours)
        {
            return Clipper2Lib::SimplifyPaths(
                Clipper2Lib::Union(contours, Clipper2Lib::FillRule::Positive), k_detail * kClipperScale);
        }

        // Widens the material and shrinks it back, which closes narrow gaps.
        Clipper2Lib::Paths64 closeGaps(const Clipper2Lib::Paths64& paths)
        {
            auto offset = [](const Clipper2Lib::Paths64& paths, double distance)
                {
                    return Clipper2Lib::InflatePaths(paths, distance * kClipperScale,
                        Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, k_miterLimit);
                };
            return offset(offset(paths, k_closingRadius), -k_closingRadius);
        }

        // The material of a layer. Contours that overlap are joined.
        std::vector<Island> findIslands(const domain::v1::TopologyLayer& layer)
        {
            Clipper2Lib::Paths64 contours;
            contours.reserve(layer.contours.size());
            for (auto& contour : layer.contours)
                contours.push_back(contourToPath(contour));

            Clipper2Lib::PolyTree64 tree;
            Clipper2Lib::BooleanOp(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::Positive,
                closeGaps(cleanUp(contours)), {}, tree);

            std::vector<Island> islands;
            collectIslands(tree, islands);
            return islands;
        }

        // Outlines and holes move together, so that walls join where the
        // material between them is too thin, instead of crossing.
        // Corners stay sharp.
        Clipper2Lib::Paths64 shrink(const Clipper2Lib::Paths64& paths, double distance)
        {
            auto result = Clipper2Lib::InflatePaths(paths, -distance * kClipperScale,
                Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, k_miterLimit);

            result.erase(std::remove_if(result.begin(), result.end(), [](const Clipper2Lib::Path64& path)
                {
                    return Clipper2Lib::Length(path, true) < k_shortestLoop * kClipperScale;
                }), result.end());
            return result;
        }

        // From the middle of one wall to the middle of the next. The sides of a
        // line are round, so lines a full width apart leave gaps. They are moved
        // together until the plastic fills those, the same as in PrusaSlicer.
        float wallSpacing(float extrusionWidth, float layerHeight)
        {
            constexpr float k_quarterPi = 0.785398163f;
            return extrusionWidth - std::min(layerHeight, extrusionWidth) * (1.0f - k_quarterPi);
        }

        void addLoop(const std::vector<glm::vec3>& points, domain::v1::ToolpathMoveType moveType,
            float extrusionWidth, std::vector<domain::v1::ToolpathSegment>& segments)
        {
            if (points.size() < 2) return;

            for (size_t i = 0; i < points.size(); ++i)
            {
                domain::v1::ToolpathSegment seg;
                seg.start.position = points[i];
                seg.end.position = points[(i + 1) % points.size()];
                seg.extrusionDelta = 1.0f;   // placeholder, real E-value resolution comes later
                seg.extrusionWidth = extrusionWidth;
                seg.moveType = moveType;

                segments.push_back(seg);
            }
        }

    } // anonymous namespace

    domain::v1::WallGenerationResult WallGenerationPhase::run(const domain::v1::TopologyLayer& layer)
    {
        domain::v1::WallGenerationResult result;

        const int wallCount = ports::getConfig<int>(m_config, "slicer.Settings", "slicer.wallCount");
        const float nozzleSize = ports::getConfig<float>(m_config, "slicer.toolheads.0.generalSettings", "nozzle.size");
        const float extrusionWidthPct = ports::getConfig<float>(m_config, "slicer.toolheads.0.generalSettings", "extrusionWidth.percent");
        const float extrusionWidth = nozzleSize * (extrusionWidthPct / 100.0f);

        const LayerHeights heights = readLayerHeights(m_config);
        const float spacing = wallSpacing(extrusionWidth, layer.layerIndex == 0 ? heights.first : heights.other);

        for (const Island& island : findIslands(layer))
        {
            Clipper2Lib::Paths64 walls = island;

            for (int i = 0; i < wallCount && !walls.empty(); ++i)
            {
                // The middle of the first line is half a line inside the edge.
                walls = shrink(walls, i == 0 ? extrusionWidth / 2.0f : spacing);

                const auto moveType = (i == 0) ? domain::v1::ToolpathMoveType::OuterWall
                    : domain::v1::ToolpathMoveType::InnerWall;
                for (const auto& path : walls)
                    addLoop(pathToContour(path, layer.z), moveType, extrusionWidth, result.segments);
            }

            // Where not all walls fit there is no room for infill either.
            if (wallCount <= 0) continue;
            for (const auto& path : walls)
                (Clipper2Lib::IsPositive(path) ? result.innermostOuterBoundaries : result.innermostHoleBoundaries)
                    .push_back(pathToContour(path, layer.z));
        }

        return result;
    }

} // namespace kinetica
