#pragma once

#include "adapters/rendering/ModelRenderStrategies.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/rendering/RenderModel.h"
#include "domain/ToolpathStore.h"

#include <glm/glm.hpp>

#include <memory>
#include <unordered_map>
#include <vector>

// The parts that a toolpath was sliced from, at the place where they were
// sliced. A G-code file has none.
class ToolpathParts
{
public:
    void set(std::vector<domain::v1::SlicedPart> parts);

    bool empty() const { return m_parts.empty(); }

    // `shader` is the one of SceneShader.h, `bed` the bed size in mm. Needs
    // OpenGL to be loaded.
    void drawSolid(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed);

    // Everything behind the parts stays visible, so draw it first.
    void drawSeeThrough(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed);

private:
    void draw(GLuint shader, const domain::v1::RenderCameraContext& cameraContext, glm::vec2 bed);

    std::vector<domain::v1::SlicedPart> m_parts;
    // One for all copies of a part, made when it is first drawn.
    std::unordered_map<const domain::v1::Mesh*, std::unique_ptr<RenderModel>> m_models;
    StandardModelRenderStrategy m_strategy;
};
