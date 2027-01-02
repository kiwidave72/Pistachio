#pragma once
#include "domain/MeshParts.h"
#include "domain/Transform.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Components: parts nested in an object that can be selected and moved on their
// own. An object with components is drawn and sliced in pieces.
namespace domain::v1 {

    // The same for as long as the object exists, also after undo and in a saved
    // workspace. Object ids have no slash.
    inline std::string componentId(const std::string& instanceId, int part)
    {
        return instanceId + "/" + std::to_string(part);
    }

    // The object and the part in it. The part is -1 for the id of an object.
    inline std::pair<std::string, int> splitComponentId(const std::string& id)
    {
        const size_t slash = id.rfind('/');
        if (slash == std::string::npos) return { id, -1 };
        return { id.substr(0, slash), std::atoi(id.c_str() + slash + 1) };
    }

    // Triangles of a mesh that stay together.
    struct MeshPiece
    {
        struct Component
        {
            int part = -1;             // in Mesh::parts
            glm::vec2 offset{ 0.0f };  // from its place in the object, in mm along X and Y of the plate
        };

        // The component it is, after those around it from the outside in. Empty for
        // what is not in any component.
        std::vector<Component> components;

        // What is in the component but not in this piece: hidden parts, and the
        // components in it.
        std::set<int> without;

        int part() const { return components.empty() ? -1 : components.back().part; }
        glm::vec2 offset() const { return components.empty() ? glm::vec2(0.0f) : components.back().offset; }

        bool isIn(int component) const
        {
            return component < 0 || std::any_of(components.begin(), components.end(),
                [&](const Component& around) { return around.part == component; });
        }

        std::vector<IndexRange> ranges(const Mesh& mesh) const { return visibleRanges(mesh, without, part()); }
    };

    // Splits a mesh into its components and the rest. `hidden` and `moved` are as in
    // ModelInstance. A moved part is always a component, others only if they are in
    // `components`. Pieces with nothing to show are left out, except for a mesh without
    // components, which is always one piece.
    inline std::vector<MeshPiece> meshPieces(const Mesh& mesh, const std::set<int>& hidden,
        const std::map<int, glm::vec2>& moved, const std::set<int>& components = {})
    {
        const int partCount = static_cast<int>((std::min)(mesh.parts.size(), mesh.partRanges.size()));
        std::set<int> separate;
        const auto addSeparate = [&](int part) { if (part >= 0 && part < partCount) separate.insert(part); };
        for (const int part : components) addSeparate(part);
        for (const auto& [part, offset] : moved) addSeparate(part);

        std::vector<MeshPiece> pieces(1);
        if (separate.empty())
        {
            pieces.front().without = hidden;
            return pieces;
        }

        std::map<int, size_t> pieceOf{ { -1, 0 } };   // by the component
        const auto pieceAround = [&](int part)
            {
                do part = mesh.parts[part].parent; while (part >= 0 && !separate.count(part));
                return pieceOf.at(part);
            };
        for (const int part : separate)   // a part comes before those in it
        {
            const size_t around = pieceAround(part);
            pieces[around].without.insert(part);

            MeshPiece piece;
            piece.components = pieces[around].components;
            const auto own = moved.find(part);
            piece.components.push_back({ part, pieces[around].offset() + (own != moved.end() ? own->second : glm::vec2(0.0f)) });
            pieceOf[part] = pieces.size();
            pieces.push_back(std::move(piece));
        }
        for (const int part : hidden)
            if (part >= 0 && part < partCount && !separate.count(part)) pieces[pieceAround(part)].without.insert(part);

        const auto isHidden = [&](const MeshPiece& piece)
            {
                for (int part = piece.part(); part >= 0; part = mesh.parts[part].parent)
                    if (hidden.count(part)) return true;
                return piece.ranges(mesh).empty();
            };
        pieces.erase(std::remove_if(pieces.begin(), pieces.end(), isHidden), pieces.end());
        return pieces;
    }

    inline Transform movedBy(Transform transform, glm::vec2 offset)
    {
        transform.position += glm::vec3(offset, 0.0f);
        return transform;
    }

    // The box around these triangles.
    inline BoundingBox boundsOf(const Mesh& mesh, const std::vector<IndexRange>& ranges,
        const glm::mat4& matrix = glm::mat4(1.0f))
    {
        BoundingBox box;
        box.min = glm::vec3((std::numeric_limits<float>::max)());
        box.max = -box.min;
        for (const IndexRange& range : ranges)
            for (uint32_t i = range.first; i < range.first + range.count; ++i)
            {
                const glm::vec3 position(matrix * glm::vec4(mesh.vertices[mesh.indices[i]].position, 1.0f));
                box.min = glm::min(box.min, position);
                box.max = glm::max(box.max, position);
            }
        return box;
    }

    // The box around a component with everything in it, or around all of the object
    // for -1, where the moved components are now. Hidden parts count too.
    inline BoundingBox boundsWithMoved(const Mesh& mesh, const std::map<int, glm::vec2>& moved,
        int component, const Transform& transform)
    {
        std::optional<BoundingBox> all;
        for (const MeshPiece& piece : meshPieces(mesh, {}, moved, { component }))
        {
            if (!piece.isIn(component)) continue;
            const BoundingBox box = boundsOf(mesh, piece.ranges(mesh), movedBy(transform, piece.offset()).matrix());
            if (!all) all = box;
            all->min = glm::min(all->min, box.min);
            all->max = glm::max(all->max, box.max);
        }
        return all.value_or(BoundingBox{ transform.position, transform.position });
    }

} // namespace domain::v1
