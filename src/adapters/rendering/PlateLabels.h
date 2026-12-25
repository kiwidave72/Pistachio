#pragma once
#include "adapters/rendering/FontFace.h"
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

// Writes the name of a build plate on the floor in front of it, on the side
// that is nearest in the default view. The letters are a texture on a
// see-through rectangle. It is only drawn, so it cannot be selected.
//
// Draw it after the parts, which can stand in front of it.
class PlateLabels
{
public:
    static inline const glm::vec3 kColor{ 0.65f, 0.35f, 0.85f };   // like new parts
    static constexpr float kFontSize = 32.0f;   // mm, capital letters are 0.7 of this
    static constexpr float kGap = 6.0f;         // mm between the plate and the label

    // How far a label reaches out from the plate, for cameras that have to
    // show it. In mm, along world X.
    static constexpr float kReach = kGap + 1.2f * kFontSize;

    PlateLabels() = default;
    ~PlateLabels();
    PlateLabels(const PlateLabels&) = delete;
    PlateLabels& operator=(const PlateLabels&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    // Without the font there are no labels, but that is not an error.
    void create();

    void begin(const domain::v1::RenderCameraContext& cameraContext);
    // `center` and `size` are those of the plate, along world X and Z. The
    // letters get smaller if the name is wider than the plate.
    void draw(const std::string& name, glm::vec2 center, glm::vec2 size, float opacity = 1.0f);
    void end();

private:
    struct Label
    {
        GLuint texture = 0;         // 0 if there is nothing to draw
        glm::vec2 size{ 0.0f };     // mm, along and across the text
        bool used = false;          // in this frame
    };
    const Label& labelFor(const std::string& text);

    FontFace m_font;
    bool m_hasFont = false;
    std::unordered_map<std::string, Label> m_labels;   // by text

    GLuint m_program = 0;
    GLuint m_vao = 0;   // empty, the shader calculates the corners
    bool m_blendWasEnabled = false;
};
