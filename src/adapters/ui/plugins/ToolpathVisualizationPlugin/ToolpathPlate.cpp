#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathPlate.h"

#include "adapters/loaders/BuildPlateMesh.h"
#include "adapters/rendering/SceneShader.h"

void ToolpathPlate::create()
{
    // G-code files often have long names, and the camera makes no room for a
    // deeper plinth here.
    m_plinths.setMaxLines(1);
    m_plinths.create();
}

void ToolpathPlate::setSize(domain::v1::ModelCache& cache, glm::vec2 size)
{
    if (size == m_size) return;
    m_size = size;   // also if it fails, so that it is not tried on every frame
    m_model.reset();

    const auto source = loadBuildPlateModel(cache, size);
    if (!source) return;

    m_bounds = source->mesh->bounds;
    m_offsets = domain::v1::computePlateOffsets(m_bounds);
    m_strategy.setHeightOffset(m_offsets.plateHeightOffset);

    auto model = std::make_unique<RenderModel>();
    if (model->create(source, m_offsets.plateOffset, true)) m_model = std::move(model);
}

void ToolpathPlate::drawPlate(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
{
    m_model->draw(m_strategy, { k_plateColor, 1.0f }, cameraContext, Transform{}, shader, m_offsets.plateOffset);
}

void ToolpathPlate::renderBeforeToolpath(GLuint shader, uint32_t width, uint32_t height,
    const domain::v1::RenderCameraContext& cameraContext)
{
    if (!m_model) return;

    m_reflection.skip(shader, width, height);
    if (!isPlateSeenFromBelow(cameraContext))
    {
        showPlateGrid(shader, m_bounds);
        drawPlate(shader, cameraContext);
        hidePlateGrid(shader);
    }
    m_axisArrows.render(shader, cameraContext, m_offsets.instanceOffset);
}

void ToolpathPlate::renderAfterToolpath(GLuint shader, uint32_t width, uint32_t height,
    const domain::v1::RenderCameraContext& cameraContext, const std::string& name)
{
    if (!m_model) return;

    PlatePlinths::Plate plinth;
    plinth.name = name;
    plinth.size = glm::vec3(m_size.x, m_bounds.size().z, m_size.y);
    plinth.color = k_plateColor;
    m_plinths.begin(width, height, cameraContext, m_reflection.texture());
    m_plinths.draw(plinth);
    m_plinths.end();

    if (isPlateSeenFromBelow(cameraContext))
        drawSeeThroughPlate(shader, cameraContext, [&] { drawPlate(shader, cameraContext); });
}
