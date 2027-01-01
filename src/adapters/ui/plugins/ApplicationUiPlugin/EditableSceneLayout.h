#pragma once
#include <utility>
#include <string>
#include <unordered_set>
#include "adapters/rendering/AnimatedModel.h"
#include "adapters/rendering/AxisArrows.h"
#include "adapters/rendering/BuildVolume.h"
#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/RenderModel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PlacedParts.h"
#include "domain/BuildPlate.h"
#include "domain/ModelCache.h"
#include "domain/PlateOffsets.h"
#include "adapters/rendering/ModelRenderStrategies.h"
#include "adapters/rendering/SceneShader.h"
#include "core/IEasedTransition.h"
#include "core/CubicEasedTransition.h"
#include "adapters/rendering/RaycastHit.h"
#include "ports/BedSize.h"

#include <cstdio>
#include <limits>


class EditableSceneLayout
{
public:
    // Which plate is currently shown, if any -- used by the multi-plate
    // view's fade-out (MultiPlateSceneLayout::animateGhostOutExcept())
    // to know which plate to keep visible when the toggle button (which
    // has no plate of its own to pass) hands off to this view.
    domain::v1::BuildPlate* getActivePlate() const { return m_activePlate; }

    // Half the width and depth of the active plate, which is centered at the
    // world origin. A 350 mm bed when there is no plate mesh to measure.
    glm::vec2 plateHalfSize() const { return m_plateHalfSize; }

    // How high the printer can print, in mm.
    void setBuildHeight(float height) { m_buildHeight = height; }

    // Off: the glass box only appears, in red, on a plate that a selected part
    // hangs over.
    void setBuildVolumeShown(bool shown) { m_buildVolumeShown = shown; }

    void setActiveBuildPlate(domain::v1::BuildPlate* plate, domain::v1::ModelCache& cache)
    {
        // Until the end, so that parts that are still there keep their buffers on
        // the graphics card, see MeshBuffers::shared().
        const PlacedParts previous = std::exchange(m_parts, {});
        m_plateModel.reset();
        m_activePlate = plate;
        m_plateOffset = glm::vec2(0.0f);
        m_instanceOffset = glm::vec2(0.0f);
        m_plateHalfSize = kDefaultPlateHalfSize;
        if (!plate) return;

        // Both PlateModelRenderStrategy and StandardModelRenderStrategy
        // (ports/ModelRenderStrategies.h) build the model matrix as
        // worldPosMat * axisFix * rotScale, i.e. worldPos (which is where
        // "center" lands) is the OUTERMOST translation -- applied *after*
        // axisFix has already rotated whatever it's multiplying. axisFix
        // is a -90 degree rotation about X, which maps local (x,y,z) ->
        // (x, z, -y): local Y becomes NEGATIVE world Z.
        //
        // That rotation only ever touches this model's own local mesh
        // vertices, not the translation itself -- so it matters here in
        // two genuinely different ways for these two offsets:
        //
        //  - m_plateOffset centers the PLATE MESH'S OWN vertices (its
        //    local bounds go through axisFix same as any other geometry).
        //    Its local Y ends up as -world Z, so undoing that needs a
        //    matching sign flip: offset.y = +(min.y+max.y)/2, not the
        //    naive -(min.y+max.y)/2 that would centre a same-signed axis.
        //    Confirmed empirically: with a plain "-midpoint" on both axes,
        //    X centered correctly but Z came out -575..-225 instead of
        //    -175..175 -- exactly the sign-flip signature.
        //
        //  - m_instanceOffset converts instances' PLACEMENT coordinate
        //    (transform.position, in the domain "front-left corner = local
        //    (0,0), back-right corner = local (bedSize,bedSize), Z=height"
        //    convention) into world space. StandardModelRenderStrategy::
        //    computeModelMatrix() converts domain space into world space
        //    the same way axisFix converts mesh vertices (domain Y becomes
        //    world -Z): worldPos.z = center.y - position.y. So centering
        //    needs center.y = +halfBedSize here too, same sign-flip
        //    reasoning as m_plateOffset above, not -halfBedSize. (X is
        //    unaffected by the rotation either way: center.x = -halfBedSize
        //    is correct on that axis for both offsets.)
        //
        // tl;dr: these are two different offsets for two different
        // reasons, not the same value reused -- do not merge them back
        // into one "center" again without re-deriving both.
        if (plate->buildPlateModel && plate->buildPlateModel->mesh)
        {
            const auto& b = plate->buildPlateModel->mesh->bounds;

            // Derivation moved to domain::v1::computePlateOffsets() so
            // MultiPlateSceneLayout can reuse the identical math per plate
            // -- the long comment above still describes the "why" of each
            // field; only the arithmetic itself moved.
            auto offsets = domain::v1::computePlateOffsets(b);
            m_plateOffset = offsets.plateOffset;
            m_instanceOffset = offsets.instanceOffset;
            m_plateMeshBounds = b;
            m_plateHalfSize = glm::vec2(b.max.x - b.min.x, b.max.y - b.min.y) * 0.5f;

            // Drop the plate down by its own thickness (mesh's local max
            // Z) so its top surface lands at world Y=0, matching where
            // instances resting on the bed (domain Z=0) actually render
            // via StandardModelRenderStrategy -- otherwise the plate's
            // top surface sits at world Y=(max Z) and every instance ends
            // up sunk into it by that amount. See PlateModelRenderStrategy
            // ::setHeightOffset in ports/ModelRenderStrategies.h.
            m_plateStrategy->setHeightOffset(offsets.plateHeightOffset);
        }

        // Measured all the same, for the camera, but there is nothing to draw.
        if (!plate->visible) return;

        if (plate->buildPlateModel)
        {
            auto rm = std::make_shared<RenderModel>();
            if (rm->create(plate->buildPlateModel, m_plateOffset, true))
            {
                m_plateModel = std::make_shared<AnimatedModel>(rm, m_plateStrategy,
                    std::make_unique<core::CubicEasedTransition>(), std::make_unique<core::CubicEasedTransition>());
                m_plateModel->setImmediateTransform(Transform{});
                // Slightly cool-toned near-white for a "silver" read.
                // Brighter than the previous flat 0.8 grey since the plate
                // is mostly viewed at grazing angles relative to the
                // camera-forward light direction (RenderModel::draw()),
                // landing closer to the shader's ambient floor and reading
                // as dark otherwise -- compensating with a brighter base
                // color rather than changing the shared lighting math.
                m_plateModel->setImmediateColor(k_plateColor);
            }
        }

        printf("[EditableSceneLayout] setActiveBuildPlate: plate=%s, modelInstances.size()=%zu, "
            "plateOffset=(%.2f,%.2f) instanceOffset=(%.2f,%.2f)\n",
            plate->Id.c_str(), plate->modelInstances.size(),
            m_plateOffset.x, m_plateOffset.y, m_instanceOffset.x, m_instanceOffset.y);

        int skippedNullInstance = 0, skippedNoModel = 0, skippedNoMesh = 0, skippedCreateFailed = 0, added = 0;

        for (auto& instance : plate->modelInstances)
        {
            if (!instance) { skippedNullInstance++; continue; }
            if (!instance->visible) continue;

            auto model = cache.getModel(instance->modelHash);
            if (!model)
            {
                skippedNoModel++;
                printf("[EditableSceneLayout]   instance %s: modelHash %s not found in cache\n",
                    instance->id.c_str(), instance->modelHash.c_str());
                continue;
            }
            if (!model->mesh)
            {
                skippedNoMesh++;
                printf("[EditableSceneLayout]   instance %s: model %s has no mesh\n",
                    instance->id.c_str(), model->Id.c_str());
                continue;
            }

            auto rm = std::make_shared<RenderModel>();
            if (!rm->create(model, m_instanceOffset))
            {
                skippedCreateFailed++;
                printf("[EditableSceneLayout]   instance %s: RenderModel::create() failed for model %s\n",
                    instance->id.c_str(), model->Id.c_str());
                continue;
            }
            rm->instanceId = instance->id;
            rm->hiddenParts = instance->hiddenParts;

            auto anim = std::make_shared<AnimatedModel>(rm, m_standardStrategy,
                std::make_unique<core::CubicEasedTransition>(), std::make_unique<core::CubicEasedTransition>());
            anim->setImmediateTransform(instance->transform);
            const bool selected = m_selectedIds.count(instance->id) > 0;
            anim->setImmediateColor(selected ? kSelectedPartColor : instance->color, selected);
            m_parts.add(*instance, *model->mesh, anim);
            added++;

            printf("[EditableSceneLayout]   instance %s: added (local pos=%.2f,%.2f,%.2f mesh verts=%zu)\n",
                instance->id.c_str(), instance->transform.position.x, instance->transform.position.y,
                instance->transform.position.z, model->mesh->vertices.size());
        }

        printf("[EditableSceneLayout] setActiveBuildPlate: added=%d, skipped(nullInstance=%d, noModel=%d, noMesh=%d, createFailed=%d)\n",
            added, skippedNullInstance, skippedNoModel, skippedNoMesh, skippedCreateFailed);
    }

    // Tints the parts whose instance ids are in `ids`. Cheap to call every
    // frame: does nothing unless the selection has changed.
    void setSelectedInstances(const std::unordered_set<std::string>& ids)
    {
        if (ids == m_selectedIds) return;
        m_selectedIds = ids;

        for (auto& part : m_parts)
        {
            const bool selected = ids.count(part.id) > 0;
            part.model->animateColorTo(selected ? kSelectedPartColor : part.color, 0.15f, selected);
        }
    }

    const PlacedParts& parts() const { return m_parts; }
    PlacedParts& parts() { return m_parts; }

    // World X and Z of position 0, 0 on the plate.
    glm::vec2 plateOrigin() const { return m_instanceOffset; }

    static inline const glm::vec3 kSelectedPartColor{ 1.0f, 0.6f, 0.15f };

    void tick(float dt)
    {
        if (m_plateModel) m_plateModel->tick(dt);
        for (auto& part : m_parts) part.model->tick(dt);
    }

    void render(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        if (m_plateModel)
        {
            if (!isPlateSeenFromBelow(cameraContext))
            {
                showPlateGrid(shader, m_plateMeshBounds);
                m_plateModel->render(shader, cameraContext, m_plateOffset);
                hidePlateGrid(shader);
            }
            m_axisArrows.render(shader, cameraContext, m_instanceOffset);
        }
        for (auto& part : m_parts)
            if (part.model->isInView(cameraContext, m_instanceOffset))
                part.model->render(shader, cameraContext, m_instanceOffset);
    }

    // Draws the plate that render() leaves out when the camera is below it.
    // Has to come last, because the plate is then see-through.
    void renderPlateFromBelow(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        if (!m_plateModel || !isPlateSeenFromBelow(cameraContext)) return;
        drawSeeThroughPlate(shader, cameraContext,
            [&] { m_plateModel->render(shader, cameraContext, m_plateOffset); });
    }

    // For the reflection in the plate, so without the plate itself, but with the
    // parts outside the view.
    void renderParts(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        for (auto& part : m_parts) part.model->render(shader, cameraContext, m_instanceOffset);
    }

    // Parts only, the build plate has no edge lines.
    void renderPartEdges(PartEdgeRenderer& edges, const domain::v1::RenderCameraContext& cameraContext)
    {
        for (auto& part : m_parts)
            if (part.model->isInView(cameraContext, m_instanceOffset))
                part.model->renderEdges(edges, cameraContext, m_instanceOffset);
    }

    void renderPlinths(PlatePlinths& plinths)
    {
        if (m_plateModel) plinths.draw(plinthPlate());
    }

    // The front of the plinth of the active plate, for cameras.
    std::array<glm::vec3, 4> plinthCorners(PlatePlinths& plinths) const { return plinths.frontCorners(plinthPlate()); }

    void renderBuildVolume(BuildVolume& volume)
    {
        if (!m_plateModel) return;
        const glm::vec2 size = m_plateHalfSize * 2.0f;
        const bool onPlate = m_parts.allOnPlate(m_selectedIds, size);
        if (m_buildVolumeShown || !onPlate) volume.draw(glm::vec2(0.0f), size, m_buildHeight, onPlate);
    }

    // Parts always take priority over the bare plate underneath them --
    // same ordering as BuildPlateRenderer::raycast().
    RaycastHit raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection) const
    {
        RaycastHit closest;
        closest.hit = false;
        closest.distance = (std::numeric_limits<float>::max)();

        for (auto& part : m_parts)
        {
            RaycastHit hit;
            if (part.model->raycast(rayOrigin, rayDirection, m_instanceOffset, hit) && hit.distance < closest.distance)
            {
                closest = hit;
                closest.isPlateHit = false;
                if (closest.renderModel) closest.instanceId = closest.renderModel->instanceId;
            }
        }
        if (closest.hit) return closest;   // a part was hit -- don't test the plate

        if (m_plateModel)
        {
            RaycastHit hit;
            if (m_plateModel->raycast(rayOrigin, rayDirection, m_plateOffset, hit) && hit.distance < closest.distance)
            {
                closest = hit;
                closest.isPlateHit = true;
            }
        }
        return closest;
    }

private:
    PlatePlinths::Plate plinthPlate() const
    {
        PlatePlinths::Plate plate;
        plate.size = glm::vec3(m_plateHalfSize.x * 2.0f, m_plateMeshBounds.size().z, m_plateHalfSize.y * 2.0f);
        if (m_activePlate) plate.name = m_activePlate->name;
        if (m_plateModel) plate.color = m_plateModel->currentColor();
        return plate;
    }

    domain::v1::BuildPlate* m_activePlate = nullptr;
    std::shared_ptr<AnimatedModel> m_plateModel;
    AxisArrows m_axisArrows;
    PlacedParts m_parts;
    std::unordered_set<std::string> m_selectedIds;

    // See the long comment in setActiveBuildPlate() -- these are
    // deliberately different values for different reasons, not the same
    // offset reused.
    glm::vec2 m_plateOffset{ 0.0f };      // centers the plate mesh's own (rotated) vertices at world origin
    glm::vec2 m_instanceOffset{ 0.0f };   // converts instances' corner-origin placement coords -> bed-centered world coords

    static inline const glm::vec2 kDefaultPlateHalfSize{ 175.0f };
    glm::vec2 m_plateHalfSize = kDefaultPlateHalfSize;
    domain::v1::BoundingBox m_plateMeshBounds{};
    float m_buildHeight = ports::k_defaultBuildHeight;
    bool m_buildVolumeShown = false;

    std::shared_ptr<IModelRenderStrategy> m_standardStrategy = std::make_shared<StandardModelRenderStrategy>();
    std::shared_ptr<PlateModelRenderStrategy> m_plateStrategy = std::make_shared<PlateModelRenderStrategy>();
};