// MultiPlateSceneGLRender.cpp
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include "MultiPlateSceneGLRender.h"
#include "adapters/rendering/RenderCameraContext.h"
#include "adapters/rendering/SceneShader.h"
#include <glad/glad.h>
#include <stdexcept>
#include <cstdio>

namespace {
    unsigned int compileShader(unsigned int type, const char* src) {
        unsigned int s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
        int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            int len = 0; glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
            std::string log(len > 0 ? len : 1, 0); glGetShaderInfoLog(s, len, nullptr, log.data());
            glDeleteShader(s); throw std::runtime_error("MultiPlateSceneGLRender shader compile failed: " + log);
        }
        return s;
    }
    unsigned int linkProgram(unsigned int vs, unsigned int fs) {
        unsigned int p = glCreateProgram(); glAttachShader(p, vs); glAttachShader(p, fs); glLinkProgram(p);
        int ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            int len = 0; glGetProgramiv(p, GL_INFO_LOG_LENGTH, &len);
            std::string log(len > 0 ? len : 1, 0); glGetProgramInfoLog(p, len, nullptr, log.data());
            glDeleteProgram(p); throw std::runtime_error("MultiPlateSceneGLRender link failed: " + log);
        }
        return p;
    }
}

void MultiPlateSceneGLRender::ensureGl()
{
    if (m_glInitialized) return;
#ifdef _WIN32
    auto loader = [](const char* name) -> void* {
        void* p = (void*)wglGetProcAddress(name);
        if (!p) { static HMODULE gl32 = LoadLibraryA("opengl32.dll"); if (gl32) p = (void*)GetProcAddress(gl32, name); }
        return p; };
    if (!gladLoadGLLoader((GLADloadproc)loader)) { printf("[MultiPlateSceneGLRender] gladLoadGLLoader failed\n"); return; }
#endif
    if (!glad_glCreateProgram) { printf("[MultiPlateSceneGLRender] GL not available\n"); return; }
    try {
        unsigned int vs = compileShader(GL_VERTEX_SHADER, k_sceneVS);
        unsigned int fs = compileShader(GL_FRAGMENT_SHADER, k_sceneFS.c_str());
        m_shader = linkProgram(vs, fs);
        glDeleteShader(vs); glDeleteShader(fs);
        m_partEdges.create();
        m_buildVolume.create();
        m_platePlinths.create();
        m_glInitialized = true;
        printf("[MultiPlateSceneGLRender] GL initialised OK\n");
    }
    catch (const std::exception& e) { printf("[MultiPlateSceneGLRender] GL init failed: %s\n", e.what()); }
}

void MultiPlateSceneGLRender::ensureFramebuffer(uint32_t w, uint32_t h)
{
    if (m_fboWidth == w && m_fboHeight == h && m_fbo) return;
    if (m_fbo) { glDeleteFramebuffers(1, &m_fbo); glDeleteTextures(1, &m_colorTexture); glDeleteRenderbuffers(1, &m_depthRenderbuffer); m_fbo = m_colorTexture = m_depthRenderbuffer = 0; }
    glGenFramebuffers(1, &m_fbo); glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glGenTextures(1, &m_colorTexture); glBindTexture(GL_TEXTURE_2D, m_colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (int)w, (int)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture, 0);
    glGenRenderbuffers(1, &m_depthRenderbuffer); glBindRenderbuffer(GL_RENDERBUFFER, m_depthRenderbuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, (int)w, (int)h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_depthRenderbuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, 0); m_fboWidth = w; m_fboHeight = h;
}

void MultiPlateSceneGLRender::render(uint32_t width, uint32_t height, const CameraState& camera, const ViewportRenderContext& ctx)
{
    ensureGl(); if (!m_glInitialized) return;
    ensureFramebuffer(width, height);
    m_sceneLayout.tick(ctx.deltaSeconds);

    float aspect = (float)width / (float)height;
    auto cameraContext = domain::v1::buildCameraContext(camera, aspect);

    m_simplifiedParts.begin(m_meshLod, cameraContext, height);
    m_sceneLayout.chooseMeshes(m_simplifiedParts);

    if (m_lightweight)
    {
        m_plateReflection.skip(m_shader, width, height);
    }
    else if (m_plateReflection.begin(m_shader, width, height, cameraContext))
    {
        m_sceneLayout.renderParts(m_shader, cameraContext);
        m_plateReflection.end(m_shader);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glViewport(0, 0, (int)width, (int)height);
    glClearColor(0.08f, 0.08f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // Ghosting only needs blending while it's actually in effect --
    // matching the old (dead) SceneLayout's anyGhosted-gated GL_BLEND
    // pattern rather than leaving blend state on unconditionally. Alpha
    // itself is uGhostFactor, already wired into the fragment shader
    // above; it just needed blending enabled to actually show through.
    bool ghosting = m_sceneLayout.isGhostAnimating() || m_sceneLayout.anyPlateGhosted();
    if (ghosting)
    {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    m_partEdges.beginSurfaces();
    m_sceneLayout.render(m_shader, cameraContext);
    m_partEdges.endSurfaces();

    // After all parts, so that a part further away cannot cover the outline
    // of one in front of it.
    m_partEdges.begin(width, height);
    m_sceneLayout.renderPartEdges(m_partEdges, cameraContext, m_lightweight);
    m_partEdges.end();

    m_platePlinths.begin(width, height, cameraContext, m_plateReflection.texture());
    m_sceneLayout.renderPlinths(m_platePlinths);
    m_platePlinths.end();

    m_buildVolume.begin(width, height, cameraContext);
    m_sceneLayout.renderBuildVolume(m_buildVolume);
    m_buildVolume.end();

    m_sceneLayout.renderPlatesFromBelow(m_shader, cameraContext);

    if (ghosting) glDisable(GL_BLEND);

    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

GLuint MultiPlateSceneGLRender::getTexture() const { return m_colorTexture; }

RaycastHit MultiPlateSceneGLRender::raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const CameraState&)
{
    return m_sceneLayout.raycast(rayOrigin, rayDirection);
}