#pragma once

#include "adapters/rendering/AxisArrows.h"
#include "adapters/rendering/ModelRenderStrategies.h"
#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/PlateReflection.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/rendering/RenderModel.h"
#include "domain/ModelCache.h"
#include "domain/PlateOffsets.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>

// The build plate under a toolpath, with its axis arrows and its plinth. It is
// drawn with the same code as in the other 3D views, so that it looks the same
// there. Only the reflection is simpler: the plate reflects the light, but not
// the toolpath, which would have to be drawn twice for that.
//
// It has the bed size from the settings and does not depend on a plate of the
// workspace, because a G-code file has none.
class ToolpathPlate
{
public:
    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    void create();

    // Width and depth in mm. Does nothing if the plate already has this size.
    void setSize(domain::v1::ModelCache& cache, glm::vec2 size);

    // `shader` is the one of SceneShader.h.
    void renderBeforeToolpath(GLuint shader, uint32_t width, uint32_t height,
        const domain::v1::RenderCameraContext& cameraContext);

    // The plinth with `name` on it, and the plate if the camera is below it,
    // because it is see-through then.
    void renderAfterToolpath(GLuint shader, uint32_t width, uint32_t height,
        const domain::v1::RenderCameraContext& cameraContext, const std::string& name);

private:
    void drawPlate(GLuint shader, const domain::v1::RenderCameraContext& cameraContext);

    glm::vec2 m_size{ 0.0f };
    std::unique_ptr<RenderModel> m_model;   // null if its file could not be read
    domain::v1::BoundingBox m_bounds{};
    domain::v1::PlateOffsets m_offsets;
    PlateModelRenderStrategy m_strategy;

    AxisArrows m_axisArrows;
    PlatePlinths m_plinths;
    PlateReflection m_reflection;
};
