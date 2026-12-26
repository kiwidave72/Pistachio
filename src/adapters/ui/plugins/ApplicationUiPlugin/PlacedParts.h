#pragma once
#include "adapters/rendering/AnimatedModel.h"
#include "domain/ModelInstance.h"
#include "domain/PlateFit.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

// The parts drawn on one plate. Shared by the layouts of both 3D views.
struct PlacedPart
{
    std::string id;
    glm::vec3 color{ 0.0f };
    Transform transform;               // as in the workspace
    domain::v1::BoundingBox bounds;    // on the plate, as in the workspace
    glm::vec2 offset{ 0.0f };          // while it is being dragged
    std::shared_ptr<AnimatedModel> model;

    // Where it is drawn now, so also while it is being dragged.
    glm::vec2 currentPosition() const { return glm::vec2(transform.position) + offset; }
    domain::v1::BoundingBox currentBounds() const { return domain::v1::movedBy(bounds, offset); }
};

class PlacedParts
{
public:
    void clear() { m_parts.clear(); }

    void add(const domain::v1::ModelInstance& instance, const domain::v1::Mesh& mesh,
        std::shared_ptr<AnimatedModel> model)
    {
        PlacedPart part;
        part.id = instance.id;
        part.color = instance.color;
        part.transform = instance.transform;
        part.bounds = domain::v1::boundsOnPlate(mesh, instance.transform);
        part.model = std::move(model);
        m_parts.push_back(std::move(part));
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
            const glm::vec2 wanted = ids.count(part.id) ? offset : glm::vec2(0.0f);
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
            { return !ids.count(part.id) || domain::v1::isOnPlate(part.currentBounds(), plateSize); });
    }

    // Around all these parts together, at their place in the workspace. Empty
    // if none of them is drawn.
    std::optional<domain::v1::BoundingBox> boundsOf(const std::unordered_set<std::string>& ids) const
    {
        std::optional<domain::v1::BoundingBox> all;
        for (const PlacedPart& part : m_parts)
        {
            if (!ids.count(part.id)) continue;
            if (!all) { all = part.bounds; continue; }
            all->min = glm::min(all->min, part.bounds.min);
            all->max = glm::max(all->max, part.bounds.max);
        }
        return all;
    }

private:
    std::vector<PlacedPart> m_parts;
};
