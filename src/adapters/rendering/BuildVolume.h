#pragma once
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <cstdint>

// Shows the space a plate can print in as a glass box: a thin haze inside, a
// shine on the sides and bright lines along the edges. It is only drawn, so it
// cannot be selected and does not get in the way of the mouse.
//
// Draw it last. It is see-through, so everything inside has to be there first.
class BuildVolume
{
public:
    static inline const glm::vec3 kColor{ 0.62f, 0.82f, 1.0f };
    static inline const glm::vec3 kWarningColor{ 1.0f, 0.12f, 0.08f };
    static constexpr float kEdgeWidthPixels = 1.5f;

    BuildVolume() = default;
    ~BuildVolume();
    BuildVolume(const BuildVolume&) = delete;
    BuildVolume& operator=(const BuildVolume&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    void create();

    void begin(uint32_t width, uint32_t height, const domain::v1::RenderCameraContext& cameraContext);
    // `center` and `size` are those of the plate, along world X and Z. The box
    // stands on world Y = 0, the top of the plate. It is red if a selected
    // part is not completely on the plate.
    void draw(glm::vec2 center, glm::vec2 size, float height, bool partsOnPlate, float opacity = 1.0f);
    void end();

private:
    GLuint m_sideProgram = 0, m_edgeProgram = 0;
    GLuint m_vao = 0;   // empty, the shaders calculate the corners
    glm::vec3 m_camPos{ 0.0f };
    bool m_blendWasEnabled = false;
};
