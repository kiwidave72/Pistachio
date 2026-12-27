#include "adapters/plugins/AbTestPlugin/ToolpathComparison.h"

#include "core/ParallelFor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace abtest {

    using domain::v1::ToolpathLayer;
    using domain::v1::ToolpathMoveType;
    using domain::v1::ToolpathSegment;

    namespace {

        // Walls are compared at points this far apart, in mm.
        constexpr float k_pointSpacing = 0.5f;

        float length(const ToolpathSegment& segment)
        {
            return glm::distance(segment.start.position, segment.end.position);
        }

        double& lengthOf(ports::AbLengths& lengths, const ToolpathSegment& segment)
        {
            if (!segment.isExtruding()) return lengths.travel;
            switch (segment.moveType)
            {
            case ToolpathMoveType::OuterWall: return lengths.outerWall;
            case ToolpathMoveType::InnerWall: return lengths.innerWall;
            case ToolpathMoveType::Perimeter: return lengths.overhangWall;
            case ToolpathMoveType::Infill: return lengths.infill;
            case ToolpathMoveType::Skin:
            case ToolpathMoveType::TopSkin:
            case ToolpathMoveType::Bridge: return lengths.skin;
            case ToolpathMoveType::SupportInterface:
            case ToolpathMoveType::Support: return lengths.support;
            case ToolpathMoveType::Skirt: return lengths.skirt;
            default: return lengths.other;
            }
        }

        void addLengths(ports::AbLengths& lengths, const ToolpathLayer& layer)
        {
            for (const auto& segment : layer.segments) lengthOf(lengths, segment) += length(segment);
        }

        bool isOuterWall(const ToolpathSegment& segment)
        {
            return segment.isExtruding() && segment.moveType == ToolpathMoveType::OuterWall;
        }

        bool canBeOuterWall(const ToolpathSegment& segment)
        {
            return isOuterWall(segment) || (segment.isExtruding() && segment.moveType == ToolpathMoveType::Perimeter);
        }

        bool extrudes(const ToolpathLayer& layer)
        {
            return std::any_of(layer.segments.begin(), layer.segments.end(),
                [](const auto& segment) { return segment.isExtruding(); });
        }

        // Calls fn with points along the segment, both ends included.
        template<typename Fn>
        void alongSegment(const ToolpathSegment& segment, float spacing, Fn fn)
        {
            const int steps = (std::max)(1, static_cast<int>(std::ceil(length(segment) / spacing)));
            for (int step = 0; step <= steps; ++step)
                fn(glm::mix(segment.start.position, segment.end.position, static_cast<float>(step) / steps));
        }

        // The walls of one layer, in a grid so that the nearest one is found
        // without looking at them all.
        class WallGrid
        {
        public:
            explicit WallGrid(const ToolpathLayer& layer)
            {
                for (const auto& segment : layer.segments)
                {
                    if (!canBeOuterWall(segment)) continue;
                    const int index = static_cast<int>(m_walls.size());
                    m_walls.push_back(&segment);
                    alongSegment(segment, k_cell / 2.0f, [&](const glm::vec3& point)
                        {
                            auto& walls = m_cells[key(cell(point.x), cell(point.y))];
                            if (walls.empty() || walls.back() != index) walls.push_back(index);
                        });
                }
            }

            // In mm, and AbWallGap::k_longest if there is nothing closer.
            float distance(const glm::vec3& point) const
            {
                const int x = cell(point.x), y = cell(point.y);
                float nearest = ports::AbWallGap::k_longest;
                // A wall can cut the corner of a cell without being listed in
                // it, so this looks one ring further than strictly needed.
                for (int ring = 0; (ring - 2) * k_cell < nearest; ++ring)
                {
                    for (int dy = -ring; dy <= ring; ++dy)
                    {
                        const bool edge = std::abs(dy) == ring;
                        for (int dx = -ring; dx <= ring; dx += edge || ring == 0 ? 1 : 2 * ring)
                        {
                            const auto found = m_cells.find(key(x + dx, y + dy));
                            if (found == m_cells.end()) continue;
                            for (const int index : found->second)
                                nearest = (std::min)(nearest, distance(point, *m_walls[index]));
                        }
                    }
                }
                return nearest;
            }

        private:
            static constexpr float k_cell = 1.0f;   // mm

            static int cell(float at) { return static_cast<int>(std::floor(at / k_cell)); }

            static int64_t key(int x, int y)
            {
                return (static_cast<int64_t>(x) << 32) | static_cast<uint32_t>(y);
            }

            // Seen from above: the two slicers can give the same layer a
            // slightly different height.
            static float distance(const glm::vec3& point, const ToolpathSegment& wall)
            {
                const glm::vec2 at(point), from(wall.start.position), to(wall.end.position);
                const glm::vec2 along = to - from;
                const float squared = glm::dot(along, along);
                const float part = squared > 0.0f ? glm::clamp(glm::dot(at - from, along) / squared, 0.0f, 1.0f) : 0.0f;
                return glm::distance(at, from + along * part);
            }

            std::vector<const ToolpathSegment*> m_walls;
            std::unordered_map<int64_t, std::vector<int>> m_cells;
        };

        struct GapSum
        {
            double sum = 0.0;
            size_t points = 0;
        };

        void addGaps(const ToolpathLayer& from, const ToolpathLayer& to, ports::AbWallGap& gap, GapSum& total)
        {
            const WallGrid walls(to);
            for (const auto& segment : from.segments)
            {
                if (!isOuterWall(segment)) continue;
                alongSegment(segment, k_pointSpacing, [&](const glm::vec3& point)
                    {
                        const float distance = walls.distance(point);
                        total.sum += distance;
                        ++total.points;
                        if (distance <= gap.biggest) return;
                        gap.biggest = distance;
                        gap.biggestAt = point;
                    });
            }
        }

        void finish(ports::AbWallGap& gap, const GapSum& total)
        {
            gap.measured = total.points > 0;
            if (gap.measured) gap.average = static_cast<float>(total.sum / static_cast<double>(total.points));
        }

        // Indices of the layers that extrude something, from the bottom up.
        std::vector<int> printedLayers(const domain::v1::Toolpath& toolpath)
        {
            std::vector<int> indices;
            for (int index = 0; index < toolpath.layerCount(); ++index)
                if (extrudes(toolpath.layers[index])) indices.push_back(index);
            std::stable_sort(indices.begin(), indices.end(),
                [&](int one, int other) { return toolpath.layers[one].z < toolpath.layers[other].z; });
            return indices;
        }

        // The smallest step between two layers, 0 if there is only one layer.
        float smallestStep(const domain::v1::Toolpath& toolpath, const std::vector<int>& indices)
        {
            float smallest = 0.0f;
            for (size_t at = 1; at < indices.size(); ++at)
            {
                const float step = toolpath.layers[indices[at]].z - toolpath.layers[indices[at - 1]].z;
                if (step > 0.0f && (smallest == 0.0f || step < smallest)) smallest = step;
            }
            return smallest;
        }

        std::vector<ports::AbLayer> matchLayers(const domain::v1::Toolpath& a, const domain::v1::Toolpath& b)
        {
            const std::vector<int> layersA = printedLayers(a);
            const std::vector<int> layersB = printedLayers(b);

            // Heights that differ by less than half a layer are the same layer.
            const float stepA = smallestStep(a, layersA), stepB = smallestStep(b, layersB);
            const float step = stepA > 0.0f && stepB > 0.0f ? (std::min)(stepA, stepB) : (std::max)(stepA, stepB);
            const float same = step > 0.0f ? step * 0.45f : 0.1f;

            std::vector<ports::AbLayer> layers;
            size_t atA = 0, atB = 0;
            while (atA < layersA.size() || atB < layersB.size())
            {
                ports::AbLayer layer;
                const bool hasA = atA < layersA.size(), hasB = atB < layersB.size();
                const float zA = hasA ? a.layers[layersA[atA]].z : 0.0f;
                const float zB = hasB ? b.layers[layersB[atB]].z : 0.0f;
                const bool both = hasA && hasB && std::abs(zA - zB) <= same;
                const bool takeA = both || (hasA && (!hasB || zA < zB));
                if (takeA) layer.indexA = layersA[atA++];
                if (both || !takeA) layer.indexB = layersB[atB++];
                layer.z = takeA ? zA : zB;
                layers.push_back(layer);
            }
            return layers;
        }

    }

    void measure(ports::AbSide& side)
    {
        double widths = 0.0;
        for (const auto& layer : side.toolpath->layers)
        {
            addLengths(side.lengths, layer);
            for (const auto& segment : layer.segments)
                if (isOuterWall(segment)) widths += static_cast<double>(length(segment)) * segment.extrusionWidth;
            if (!extrudes(layer)) continue;
            ++side.layers;
            side.height = (std::max)(side.height, layer.z);
        }
        if (side.lengths.outerWall > 0.0)
            side.outerWallWidth = static_cast<float>(widths / side.lengths.outerWall);
    }

    void compare(ports::AbTestResult& result)
    {
        const domain::v1::Toolpath& a = *result.a.toolpath;
        const domain::v1::Toolpath& b = *result.b.toolpath;
        result.layers = matchLayers(a, b);

        std::vector<GapSum> sums(result.layers.size());
        core::parallelFor(result.layers.size(), [&](size_t start, size_t end)
            {
                for (size_t at = start; at < end; ++at)
                {
                    ports::AbLayer& layer = result.layers[at];
                    if (layer.indexA >= 0) addLengths(layer.a, a.layers[layer.indexA]);
                    if (layer.indexB >= 0) addLengths(layer.b, b.layers[layer.indexB]);
                    if (layer.indexA < 0 || layer.indexB < 0) continue;
                    addGaps(a.layers[layer.indexA], b.layers[layer.indexB], layer.wallGap, sums[at]);
                    addGaps(b.layers[layer.indexB], a.layers[layer.indexA], layer.wallGap, sums[at]);
                    finish(layer.wallGap, sums[at]);
                }
            });

        GapSum total;
        for (size_t at = 0; at < result.layers.size(); ++at)
        {
            const ports::AbLayer& layer = result.layers[at];
            if (layer.indexB < 0) ++result.layersOnlyInA;
            if (layer.indexA < 0) ++result.layersOnlyInB;
            total.sum += sums[at].sum;
            total.points += sums[at].points;
            if (layer.wallGap.biggest <= result.wallGap.biggest) continue;
            result.wallGap.biggest = layer.wallGap.biggest;
            result.wallGap.biggestAt = layer.wallGap.biggestAt;
        }
        finish(result.wallGap, total);
    }

} // namespace abtest
