#pragma once
#include "adapters/rendering/FontFace.h"
#include "adapters/rendering/RenderCameraContext.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

// The plinth of a build plate: a white strip on the floor in front of it, on
// the side that is nearest in the default view, with the name of the plate. It
// is as wide as the plate, and grows on both sides for a longer name. It is
// only drawn, so it cannot be selected.
//
// Draw it after the parts and the plates.
class PlatePlinths
{
public:
    static inline const glm::vec3 kColor{ 1.0f };
    static inline const glm::vec3 kTextColor{ 0.65f, 0.35f, 0.85f };   // like new parts

    // In mm.
    static constexpr float kFontSize = 32.0f;   // capital letters are 0.7 of this
    static constexpr float kDepth = 46.0f;
    static constexpr float kSideMargin = 10.0f; // on each side of the name
    static constexpr float kNoMaxWidth = 1e9f;

    // Along world X and Z.
    struct Rect { glm::vec2 min, max; };

    PlatePlinths() = default;
    ~PlatePlinths();
    PlatePlinths(const PlatePlinths&) = delete;
    PlatePlinths& operator=(const PlatePlinths&) = delete;

    // Needs OpenGL to be loaded. Throws std::runtime_error if a shader fails.
    // Without the font there are no plinths, but that is not an error.
    void create();

    // Where the plinth of a plate is, for cameras that have to show it. Does
    // not need OpenGL. `center` and `size` are those of the plate, along world
    // X and Z. The plinth never gets wider than `maxWidth`, the letters get
    // smaller instead.
    Rect rect(const std::string& name, glm::vec2 center, glm::vec2 size, float maxWidth = kNoMaxWidth);

    void begin(const domain::v1::RenderCameraContext& cameraContext);
    void draw(const std::string& name, glm::vec2 center, glm::vec2 size, float maxWidth = kNoMaxWidth, float opacity = 1.0f);
    void end();

private:
    struct Label
    {
        GLuint texture = 0;         // 0 if there is nothing to draw
        glm::vec2 size{ 0.0f };     // mm, along and across the text
        bool used = false;          // in this frame
    };
    const Label& labelFor(const std::string& text);
    bool ensureFont();

    FontFace m_font;
    bool m_triedFont = false, m_hasFont = false;
    std::unordered_map<std::string, Label> m_labels;   // by text

    GLuint m_program = 0;
    GLuint m_vao = 0;   // empty, the shader calculates the corners
    bool m_blendWasEnabled = false;
    float m_viewOpacity = 1.0f;   // less when seen from below, like the plate
};
