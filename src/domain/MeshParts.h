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
    // With `only`, it is what is left of that part, and only parts in it can be hidden.
    inline std::vector<IndexRange> visibleRanges(const std::vector<MeshPart>& parts,
        const std::vector<IndexRange>& ranges, uint32_t total, const std::set<int>& hidden, int only = -1)
    {
        std::vector<IndexRange> visible;
        uint32_t from = 0;
        if (only >= 0)
        {
            if (static_cast<size_t>(only) >= ranges.size()) return visible;
            from = ranges[only].first;
            total = from + ranges[only].count;
        }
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

    inline std::vector<IndexRange> visibleRanges(const Mesh& mesh, const std::set<int>& hidden, int only = -1)
    {
        return visibleRanges(mesh.parts, mesh.partRanges, static_cast<uint32_t>(mesh.indices.size()), hidden, only);
    }

    // The triangles of a part without those of the parts in it, or for -1 those that
    // are in no part at all.
    inline std::vector<IndexRange> ownRanges(const Mesh& mesh, int part)
    {
        const bool isWhole = part < 0;
        const IndexRange all = isWhole ? IndexRange{ 0, static_cast<uint32_t>(mesh.indices.size()) } : mesh.partRanges[part];
        const int end = isWhole ? static_cast<int>(mesh.parts.size()) : part + 1 + mesh.parts[part].nested;

        std::vector<IndexRange> own;
        uint32_t from = all.first;
        for (int i = part + 1; i < end; i += mesh.parts[i].nested + 1)
        {
            const IndexRange& nested = mesh.partRanges[i];
            if (nested.first > from) own.push_back({ from, nested.first - from });
            from = nested.first + nested.count;
        }
        if (all.first + all.count > from) own.push_back({ from, all.first + all.count - from });
        return own;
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
