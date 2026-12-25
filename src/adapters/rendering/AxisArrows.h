#pragma once
#include "adapters/rendering/ModelRenderStrategies.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/rendering/RenderModel.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <memory>

// Three arrows at position 0, 0, 0 of a build plate that show where X (red),
// Y (green) and Z (blue) point. They are only drawn: they are not parts, so
// they cannot be selected, arranged or sliced.
class AxisArrows
{
public:
    static constexpr float kLength = 50.0f;        // mm, with the head
    static constexpr float kHeadLength = 12.0f;
    static constexpr float kHeadRadius = 3.5f;
    static constexpr float kShaftRadius = 1.25f;

    // Above 1 to stay bright, because the scene shader darkens sides that face
    // away from the light to 0.55.
    static inline const glm::vec3 kColorX{ 1.60f, 0.20f, 0.20f };
    static inline const glm::vec3 kColorY{ 0.20f, 1.30f, 0.25f };
    static inline const glm::vec3 kColorZ{ 0.30f, 0.60f, 1.80f };

    // Draws with the scene shader. `instanceCenter` is the same offset the
    // parts on the plate are drawn with, so 0, 0, 0 is the same point for both.
    void render(GLuint shader, const domain::v1::RenderCameraContext& cameraContext,
        glm::vec2 instanceCenter, float ghostFactor = 1.0f);

private:
    std::shared_ptr<RenderModel> m_arrow;   // points along X, made on first use
    StandardModelRenderStrategy m_strategy;
};
