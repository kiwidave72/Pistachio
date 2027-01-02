#pragma once
#include "core/IEasedTransition.h"
#include "adapters/rendering/IDrawable.h"
#include "adapters/rendering/PartEdgeRenderer.h"
#include "adapters/rendering/RenderModel.h"
#include "adapters/rendering/RaycastHit.h"
#include <memory>

inline Transform lerpTransform(const Transform& a, const Transform& b, float t)
{
    Transform r;
    r.position = glm::mix(a.position, b.position, t);
    r.rotation = glm::mix(a.rotation, b.rotation, t);
    r.scale = glm::mix(a.scale, b.scale, t);
    return r;
}
inline glm::vec3 lerpColor(glm::vec3 a, glm::vec3 b, float t) { return glm::mix(a, b, t); }

class AnimatedModel
{
public:
    AnimatedModel(std::shared_ptr<IDrawable> drawable, std::shared_ptr<IModelRenderStrategy> strategy,
        std::unique_ptr<core::IEasedTransition> transformTransition,
        std::unique_ptr<core::IEasedTransition> colorTransition)
        : m_drawable(std::move(drawable)), m_strategy(std::move(strategy)),
        m_transformTransition(std::move(transformTransition)), m_colorTransition(std::move(colorTransition)) {
    }

    void tick(float dt) { m_transformTransition->tick(dt); m_colorTransition->tick(dt); }

    void animateTransformTo(const Transform& target, float durationSeconds)
    {
        m_transformFrom = currentTransform(); m_transformTarget = target; m_transformTransition->start(durationSeconds);
    }
    // A mesh with its own colors keeps showing them, unless `coversMesh` is true.
    void animateColorTo(glm::vec3 target, float durationSeconds, bool coversMesh = false)
    {
        m_tintFrom = currentTint(); m_tintTarget = coversMesh ? 1.0f : 0.0f;
        m_colorFrom = currentColor(); m_colorTarget = target; m_colorTransition->start(durationSeconds);
    }
    void setImmediateTransform(const Transform& t) { m_transformFrom = m_transformTarget = t; }
    void setImmediateColor(glm::vec3 c, bool coversMesh = false)
    {
        m_colorFrom = m_colorTarget = c;
        m_tintFrom = m_tintTarget = coversMesh ? 1.0f : 0.0f;
    }
    glm::vec3 currentColor() const { return lerpColor(m_colorFrom, m_colorTarget, m_colorTransition->progress()); }
    void setGhostFactor(float g) { m_ghostFactor = g; }

    void render(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 center)
    {
        Transform t = lerpTransform(m_transformFrom, m_transformTarget, m_transformTransition->progress());
        RenderDrawState ds{ currentColor(), m_ghostFactor, currentTint() };
        m_drawable->draw(*m_strategy, ds, cameraContext, t, shader, center);
    }

    // False if render() and renderEdges() would draw nothing on the screen. Not
    // for the reflection in the plates, which can show parts that are outside.
    bool isInView(const domain::v1::RenderCameraContext& cameraContext, glm::vec2 center) const
    {
        auto* rm = dynamic_cast<RenderModel*>(m_drawable.get());
        if (!rm || !rm->model || !rm->model->mesh) return true;
        const auto& bounds = rm->bounds();
        return domain::v1::isBoxInView(cameraContext, m_strategy->computeModelMatrix(currentTransform(), center),
            bounds.min, bounds.max);
    }

    // Which mesh render() and renderEdges() use, until the next call.
    void chooseMesh(SimplifiedParts& simplifiedParts, glm::vec2 center)
    {
        auto* rm = dynamic_cast<RenderModel*>(m_drawable.get());
        if (!rm || !rm->model) return;
        rm->simplified = simplifiedParts.pick(rm->model->mesh, m_strategy->computeModelMatrix(currentTransform(), center));
    }

    // Draws the edges over what render() drew. Between edges.begin() and end().
    void renderEdges(PartEdgeRenderer& edges, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 center) const
    {
        auto* rm = dynamic_cast<RenderModel*>(m_drawable.get());
        if (!rm || !rm->model) return;
        edges.draw(rm->simplified ? rm->simplified->mesh : rm->model->mesh, m_strategy->computeModelMatrix(currentTransform(), center), cameraContext, m_ghostFactor, rm->hiddenParts, rm->nestedPart);
    }

    // Raycasts against the underlying RenderModel using this animated
    // model's CURRENT (interpolated) transform, so hit-testing matches
    // what's actually on screen this frame -- not the transition target.
    // Returns false (no RenderModel found / no hit) without touching outHit.
    //
    // Builds the model matrix via m_strategy (the same
    // StandardModelRenderStrategy/PlateModelRenderStrategy render() uses),
    // not RenderModel::getModelMatrix()'s own separate copy of this math --
    // that copy's isPlate branch hardcoded world Y=0, ignoring
    // PlateModelRenderStrategy::m_heightOffset entirely, so any plate
    // whose mesh has a non-negligible thickness raycast-tested against a
    // phantom position offset from where it actually renders. Going
    // through the strategy means render() and raycast() can no longer
    // silently drift apart like that -- there's only one matrix
    // computation now, not two meant to mirror each other.
    //
    // debug: when true, prints bounds-sphere diagnostics from
    // RenderModel::raycastBoundsOnly() -- see MultiPlateSceneLayout::
    // debugLogNextRaycast().
    bool raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection,
        glm::vec2 center, RaycastHit& outHit, bool debug = false) const
    {
        auto* rm = dynamic_cast<RenderModel*>(m_drawable.get());
        if (!rm) return false;

        glm::mat4 modelMatrix = m_strategy->computeModelMatrix(currentTransform(), center);
        if (!rm->raycastBoundsOnly(rayOrigin, rayDirection, modelMatrix, debug)) return false;
        return rm->raycast(rayOrigin, rayDirection, outHit, modelMatrix);
    }

private:
    Transform currentTransform() const { return lerpTransform(m_transformFrom, m_transformTarget, m_transformTransition->progress()); }
    float currentTint() const { return glm::mix(m_tintFrom, m_tintTarget, m_colorTransition->progress()); }

    std::shared_ptr<IDrawable> m_drawable;
    std::shared_ptr<IModelRenderStrategy> m_strategy;
    Transform m_transformFrom, m_transformTarget;
    std::unique_ptr<core::IEasedTransition> m_transformTransition;
    glm::vec3 m_colorFrom{ 1.0f }, m_colorTarget{ 1.0f };
    float m_tintFrom = 0.0f, m_tintTarget = 0.0f;
    std::unique_ptr<core::IEasedTransition> m_colorTransition;
    float m_ghostFactor = 1.0f;
};