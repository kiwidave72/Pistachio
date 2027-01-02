#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathParts.h"

#include "adapters/rendering/SceneShader.h"

#include <utility>

namespace {
    constexpr float k_seeThroughOpacity = 0.35f;
}

void ToolpathParts::set(std::vector<domain::v1::SlicedPart> parts)
{
    m_models.clear();
    m_parts = std::move(parts);
}

void ToolpathParts::draw(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed)
{
    glm::vec2 frontLeft(-bed.x * 0.5f, bed.y * 0.5f);   // the bed is centered at the world origin

    // The outside of a toolpath is at the surface of its part. Bring the part
    // slightly forward, or the two would flicker through each other.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    for (const auto& part : m_parts)
    {
        if (!part.model || !part.model->mesh) continue;

        auto& model = m_models[part.model->mesh.get()];
        if (!model)
        {
            model = std::make_unique<RenderModel>();
            model->create(part.model, frontLeft);
        }
        model->hiddenParts = part.hiddenParts;
        model->nestedPart = part.nestedPart;
        model->draw(m_strategy, { part.color, 1.0f }, cameraContext, part.transform, shader, frontLeft);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
}

void ToolpathParts::drawSolid(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed)
{
    draw(shader, cameraContext, bed);
}

void ToolpathParts::drawSeeThrough(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed)
{
    ::drawSeeThrough(shader, k_seeThroughOpacity, [&] { draw(shader, cameraContext, bed); });
}
