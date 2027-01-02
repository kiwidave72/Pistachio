#pragma once
#include "adapters/rendering/AnimatedModel.h"
#include "domain/MeshPieces.h"
#include "domain/ModelInstance.h"
#include "domain/PlateFit.h"
#include "core/CubicEasedTransition.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

// The parts of a model that are components, by the hash of its file.
using ComponentSource = std::function<std::shared_ptr<const std::set<int>>(const std::string& modelHash)>;

// The parts drawn on one plate. Shared by the layouts of both 3D views. An object
// with components is several of these, see MeshPieces.h.
struct PlacedPart
{
    // What it belongs to, from the outside in: the object and the components it is in.
    struct Owner
    {
        std::string id;
        glm::vec2 position{ 0.0f };    // on the plate, as in the workspace
    };
    std::vector<Owner> owners;

    glm::vec3 color{ 0.0f };
    Transform transform;               // as in the workspace
    domain::v1::BoundingBox bounds;    // on the plate, as in the workspace
    glm::vec2 offset{ 0.0f };          // while it is being dragged
    std::shared_ptr<AnimatedModel> model;

    // The one that a click on it selects.
    const std::string& id() const { return owners.back().id; }

    // The outermost thing with one of these ids that it belongs to, or null. Selecting
    // an object or a component selects everything in it.
    const Owner* ownerIn(const std::unordered_set<std::string>& ids) const
    {
        if (ids.empty()) return nullptr;
        const auto found = std::find_if(owners.begin(), owners.end(), [&](const Owner& owner) { return ids.count(owner.id) > 0; });
        return found != owners.end() ? &*found : nullptr;
    }
    bool isIn(const std::unordered_set<std::string>& ids) const { return ownerIn(ids) != nullptr; }

    // Where it is drawn now, so also while it is being dragged.
    domain::v1::BoundingBox currentBounds() const { return domain::v1::movedBy(bounds, offset); }
};

class PlacedParts
{
public:
    void clear() { m_parts.clear(); }

    // Returns false if it can't be drawn. `selectedColor` is for what `selectedIds` has.
    bool add(const domain::v1::ModelInstance& instance, const std::shared_ptr<domain::v1::Model>& model,
        const std::set<int>& components, const std::shared_ptr<IModelRenderStrategy>& strategy, glm::vec2 center,
        const std::unordered_set<std::string>& selectedIds, glm::vec3 selectedColor)
    {
        const domain::v1::Mesh& mesh = *model->mesh;
        const auto pieces = domain::v1::meshPieces(mesh, instance.hiddenParts, instance.movedParts, components);
        const bool isOnePiece = components.empty() && instance.movedParts.empty();
        for (const domain::v1::MeshPiece& piece : pieces)
        {
            auto drawn = std::make_shared<RenderModel>();
            if (!drawn->create(model, center)) return false;
            drawn->hiddenParts = piece.without;
            drawn->nestedPart = piece.part();

            PlacedPart part;
            part.color = instance.color;
            part.transform = domain::v1::movedBy(instance.transform, piece.offset());
            part.owners.push_back({ instance.id, glm::vec2(instance.transform.position) });
            for (const auto& component : piece.components)
                part.owners.push_back({ domain::v1::componentId(instance.id, component.part),
                    glm::vec2(instance.transform.position) + component.offset });
            drawn->instanceId = part.id();
            if (isOnePiece)
            {
                part.bounds = domain::v1::boundsOnPlate(mesh, part.transform);
            }
            else
            {
                const auto ranges = piece.ranges(mesh);
                drawn->ownBounds = domain::v1::boundsOf(mesh, ranges);
                part.bounds = domain::v1::boundsOf(mesh, ranges, part.transform.matrix());
            }

            part.model = std::make_shared<AnimatedModel>(std::move(drawn), strategy,
                std::make_unique<core::CubicEasedTransition>(), std::make_unique<core::CubicEasedTransition>());
            part.model->setImmediateTransform(part.transform);
            const bool selected = part.isIn(selectedIds);
            part.model->setImmediateColor(selected ? selectedColor : part.color, selected);
            m_parts.push_back(std::move(part));
        }
        return true;
    }

    std::vector<PlacedPart>::const_iterator begin() const { return m_parts.begin(); }
    std::vector<PlacedPart>::const_iterator end() const { return m_parts.end(); }
    size_t size() const { return m_parts.size(); }

    // Draws these parts away from their place in the workspace, and all others
    // at their place. In mm along the X and Y of the plate.
    void setDragOffset(const std::unordered_set<std::string>& ids, glm::vec2 offset)
    {
        for (PlacedPart& part : m_parts)
        {
            const glm::vec2 wanted = part.isIn(ids) ? offset : glm::vec2(0.0f);
            if (wanted == part.offset) continue;

            part.offset = wanted;
            Transform dragged = part.transform;
            dragged.position += glm::vec3(wanted, 0.0f);
            part.model->setImmediateTransform(dragged);
        }
    }

    // Only looks at these parts.
    bool allOnPlate(const std::unordered_set<std::string>& ids, glm::vec2 plateSize) const
    {
        return std::all_of(m_parts.begin(), m_parts.end(), [&](const PlacedPart& part)
            { return !part.isIn(ids) || domain::v1::isOnPlate(part.currentBounds(), plateSize); });
    }

    // Around all these parts together, at their place in the workspace. Empty
    // if none of them is drawn.
    std::optional<domain::v1::BoundingBox> boundsOf(const std::unordered_set<std::string>& ids) const
    {
        std::optional<domain::v1::BoundingBox> all;
        for (const PlacedPart& part : m_parts)
        {
            if (!part.isIn(ids)) continue;
            if (!all) { all = part.bounds; continue; }
            all->min = glm::min(all->min, part.bounds.min);
            all->max = glm::max(all->max, part.bounds.max);
        }
        return all;
    }

    // The objects and components with these ids, where they are drawn now. A component
    // is left out if the object is there, because it moves with it.
    std::vector<PlacedPart::Owner> currentPositions(const std::unordered_set<std::string>& ids) const
    {
        std::vector<PlacedPart::Owner> found;
        std::unordered_set<std::string> known;
        for (const PlacedPart& part : m_parts)
            if (const auto* owner = part.ownerIn(ids); owner && known.insert(owner->id).second)
                found.push_back({ owner->id, owner->position + part.offset });
        return found;
    }

private:
    std::vector<PlacedPart> m_parts;
};
