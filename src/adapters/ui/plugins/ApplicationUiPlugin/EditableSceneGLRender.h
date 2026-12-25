// EditableSceneGLRender.h
#pragma once
#include "adapters/rendering/I3DViewportGLRender.h"
#include "adapters/rendering/BuildVolume.h"
#include "adapters/rendering/PartEdgeRenderer.h"
#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/PlateReflection.h"
#include "EditableSceneLayout.h"

class EditableSceneGLRender final : public I3DViewportGLRender
{
public:
    const char* name() const override { return "Editable Scene"; }
    void render(uint32_t width, uint32_t height, const CameraState& camera, const ViewportRenderContext& ctx) override;
    GLuint getTexture() const override;
    RaycastHit raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const CameraState&) override;

    EditableSceneLayout& sceneLayout() { return m_sceneLayout; }
    std::array<glm::vec3, 4> plinthCorners() { return m_sceneLayout.plinthCorners(m_platePlinths); }

private:
    void ensureGl();
    void ensureFramebuffer(uint32_t w, uint32_t h);

    bool m_glInitialized = false;
    uint32_t m_fboWidth = 0, m_fboHeight = 0;
    GLuint m_fbo = 0, m_colorTexture = 0, m_depthRenderbuffer = 0;
    GLuint m_shader = 0;
    PartEdgeRenderer m_partEdges;
    PlateReflection m_plateReflection;
    BuildVolume m_buildVolume;
    PlatePlinths m_platePlinths;

    EditableSceneLayout m_sceneLayout;
};