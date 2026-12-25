#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/SceneShader.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace {
    constexpr int k_fontPixels = 128;        // sharp until a name nearly fills the view
    constexpr int k_maxTextureWidth = 4096;

    // In the default view, right on the screen is world -Z and towards the
    // camera is world +X.
    const char* k_plinthVS = R"GLSL(
#version 330 core
uniform mat4 uViewProj;
uniform vec2 uCenter, uSize;   // mm: center in world X and Z, size along and across the text
out vec2 vPos;                 // mm from the center, right and down

const vec2 kCorners[6] = vec2[6](
    vec2(0, 0), vec2(1, 0), vec2(1, 1),
    vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main() {
    vPos = (kCorners[gl_VertexID] - 0.5) * uSize;
    gl_Position = uViewProj * vec4(uCenter.x + vPos.y, 0.0, uCenter.y - vPos.x, 1.0);
}
)GLSL";

    const char* k_plinthFS = R"GLSL(
#version 330 core
in vec2 vPos;
uniform sampler2D uText;
uniform vec2 uTextSize;   // mm
uniform vec3 uColor, uTextColor;
uniform float uOpacity;
out vec4 FragColor;
void main() {
    vec2 texCoord = vPos / uTextSize + 0.5;   // 0, 0 is the top left of the text
    // A little sharper than OpenGL would choose for a surface seen at an angle.
    float letter = texture(uText, texCoord, -0.5).r;
    if (any(lessThan(texCoord, vec2(0.0))) || any(greaterThan(texCoord, vec2(1.0)))) letter = 0.0;
    FragColor = vec4(mix(uColor, uTextColor, letter), uOpacity);
}
)GLSL";

    // Plates without a name are called the same in the parts tree.
    std::string shownName(const std::string& name)
    {
        return name.empty() ? "Build Plate" : name;
    }

    float plinthWidth(float textWidth, float plateWidth, float maxWidth)
    {
        return (std::min)((std::max)(plateWidth, textWidth + 2.0f * PlatePlinths::kSideMargin), maxWidth);
    }

    GLuint compileShader(GLenum type, const char* source)
    {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok)
        {
            char log[1024] = {};
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            glDeleteShader(shader);
            throw std::runtime_error(std::string("PlatePlinths shader compile failed: ") + log);
        }
        return shader;
    }

    GLuint buildProgram(const char* vertexSource, const char* fragmentSource)
    {
        GLuint vs = compileShader(GL_VERTEX_SHADER, vertexSource);
        GLuint fs = 0;
        try { fs = compileShader(GL_FRAGMENT_SHADER, fragmentSource); }
        catch (...) { glDeleteShader(vs); throw; }

        GLuint program = glCreateProgram();
        glAttachShader(program, vs);
        glAttachShader(program, fs);
        glLinkProgram(program);
        glDeleteShader(vs);
        glDeleteShader(fs);

        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
        {
            char log[1024] = {};
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            glDeleteProgram(program);
            throw std::runtime_error(std::string("PlatePlinths link failed: ") + log);
        }
        return program;
    }

    GLuint createTexture(const TextImage& image)
    {
        GLint alignment = 4;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, image.width, image.height, 0, GL_RED, GL_UNSIGNED_BYTE, image.pixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        return texture;
    }
}

PlatePlinths::~PlatePlinths()
{
    for (auto& [text, label] : m_labels)
        if (label.texture) glDeleteTextures(1, &label.texture);
    if (m_vao) glDeleteVertexArrays(1, &m_vao);
    if (m_program) glDeleteProgram(m_program);
}

void PlatePlinths::create()
{
    if (!m_program) m_program = buildProgram(k_plinthVS, k_plinthFS);
    if (!m_vao) glGenVertexArrays(1, &m_vao);
    ensureFont();
}

bool PlatePlinths::ensureFont()
{
    if (!m_triedFont)
    {
        m_triedFont = true;
        const std::string path = FontFace::arialPath();
        m_hasFont = m_font.load(path);
        if (!m_hasFont) printf("[PlatePlinths] cannot read %s, plates will not show their names\n", path.c_str());
    }
    return m_hasFont;
}

PlatePlinths::Rect PlatePlinths::rect(const std::string& name, glm::vec2 center, glm::vec2 size, float maxWidth)
{
    const float textWidth = ensureFont()
        ? m_font.lineWidth(shownName(name), k_fontPixels) * (kFontSize / (float)k_fontPixels) : 0.0f;
    const float halfWidth = 0.5f * plinthWidth(textWidth, size.y, maxWidth);
    const float front = center.x + size.x * 0.5f;
    return { glm::vec2(front, center.y - halfWidth), glm::vec2(front + kDepth, center.y + halfWidth) };
}

void PlatePlinths::begin(const domain::v1::RenderCameraContext& cameraContext)
{
    const glm::mat4 viewProj = cameraContext.proj * cameraContext.view;
    glUseProgram(m_program);
    glUniformMatrix4fv(glGetUniformLocation(m_program, "uViewProj"), 1, GL_FALSE, glm::value_ptr(viewProj));
    glUniform3fv(glGetUniformLocation(m_program, "uColor"), 1, glm::value_ptr(kColor));
    glUniform3fv(glGetUniformLocation(m_program, "uTextColor"), 1, glm::value_ptr(kTextColor));
    glUniform1i(glGetUniformLocation(m_program, "uText"), 0);

    m_blendWasEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
    glEnable(GL_BLEND);
    // Leaves the alpha of the picture alone, because ImGui blends with it.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);

    // See-through from below, so that it does not hide the parts.
    m_viewOpacity = plateOpacity(cameraContext);
    glDepthMask(m_viewOpacity < 1.0f ? GL_FALSE : GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_vao);
}

void PlatePlinths::draw(const std::string& name, glm::vec2 center, glm::vec2 size, float maxWidth, float opacity)
{
    if (!m_hasFont) return;
    const Label& label = labelFor(shownName(name));
    if (!label.texture || opacity <= 0.0f) return;

    const glm::vec2 plinthSize(plinthWidth(label.size.x, size.y, maxWidth), kDepth);
    const glm::vec2 textSize = label.size * (std::min)(1.0f, (plinthSize.x - 2.0f * kSideMargin) / label.size.x);

    glBindTexture(GL_TEXTURE_2D, label.texture);
    glUniform2f(glGetUniformLocation(m_program, "uCenter"), center.x + (size.x + kDepth) * 0.5f, center.y);
    glUniform2fv(glGetUniformLocation(m_program, "uSize"), 1, glm::value_ptr(plinthSize));
    glUniform2fv(glGetUniformLocation(m_program, "uTextSize"), 1, glm::value_ptr(textSize));
    glUniform1f(glGetUniformLocation(m_program, "uOpacity"), opacity * m_viewOpacity);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void PlatePlinths::end()
{
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!m_blendWasEnabled) glDisable(GL_BLEND);

    // Names that are gone, because a plate was removed or another one is shown.
    for (auto it = m_labels.begin(); it != m_labels.end();)
    {
        if (it->second.used) { it->second.used = false; ++it; continue; }
        if (it->second.texture) glDeleteTextures(1, &it->second.texture);
        it = m_labels.erase(it);
    }
}

const PlatePlinths::Label& PlatePlinths::labelFor(const std::string& text)
{
    auto [it, isNew] = m_labels.try_emplace(text);
    Label& label = it->second;
    label.used = true;
    if (isNew)
    {
        const TextImage image = m_font.renderLine(text, k_fontPixels, k_maxTextureWidth);
        if (!image.empty())
        {
            label.texture = createTexture(image);
            label.size = glm::vec2(image.width, image.height) * (kFontSize / (float)image.fontSize);
        }
    }
    return label;
}
