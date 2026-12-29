#pragma once
#include "domain/ModelCache.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <set>
#include <vector>

// Hiding the nested parts of a mesh, see Mesh::parts.
namespace domain::v1 {

    // What is left of 0 to `total` without the hidden parts, in as few ranges as
    // possible. `ranges` has the range of each part, for example Mesh::partRanges.
    // Hiding a part also hides the parts in it. Numbers that do not exist are ignored.
    inline std::vector<IndexRange> visibleRanges(const std::vector<MeshPart>& parts,
        const std::vector<IndexRange>& ranges, uint32_t total, const std::set<int>& hidden)
    {
        std::vector<IndexRange> visible;
        uint32_t from = 0;
        for (const int part : hidden)   // in the order of the mesh
        {
            if (part < 0 || static_cast<size_t>(part) >= (std::min)(parts.size(), ranges.size())) continue;
            const IndexRange& range = ranges[part];
            if (range.first > from) visible.push_back({ from, range.first - from });
            // Not less, for a part inside one that is hidden too.
            from = (std::max)(from, range.first + range.count);
        }
        if (total > from) visible.push_back({ from, total - from });
        return visible;
    }

    inline std::vector<IndexRange> visibleRanges(const Mesh& mesh, const std::set<int>& hidden)
    {
        return visibleRanges(mesh.parts, mesh.partRanges, static_cast<uint32_t>(mesh.indices.size()), hidden);
    }

    // Every place in the indices where a part starts or ends, from low to high.
    // Between two of them, all triangles are in the same part.
    inline std::vector<uint32_t> partBoundaries(const Mesh& mesh)
    {
        std::vector<uint32_t> places{ 0, static_cast<uint32_t>(mesh.indices.size()) };
        for (const IndexRange& range : mesh.partRanges)
        {
            places.push_back(range.first);
            places.push_back(range.first + range.count);
        }
        std::sort(places.begin(), places.end());
        places.erase(std::unique(places.begin(), places.end()), places.end());
        return places;
    }

    // The ranges of the parts in something that was made from the mesh piece by
    // piece. `moved` has the new place of each of the partBoundaries().
    inline std::vector<IndexRange> movedPartRanges(const Mesh& mesh, const std::vector<uint32_t>& boundaries,
        const std::vector<uint32_t>& moved)
    {
        const auto place = [&](uint32_t old)
            { return moved[std::lower_bound(boundaries.begin(), boundaries.end(), old) - boundaries.begin()]; };

        std::vector<IndexRange> ranges;
        ranges.reserve(mesh.partRanges.size());
        for (const IndexRange& range : mesh.partRanges)
        {
            const uint32_t first = place(range.first);
            ranges.push_back({ first, place(range.first + range.count) - first });
        }
        return ranges;
    }

} // namespace domain::v1
