// MultiPlateSceneGLRender.h
#pragma once
#include "adapters/rendering/I3DViewportGLRender.h"
#include "adapters/rendering/BuildVolume.h"
#include "adapters/rendering/PartEdgeRenderer.h"
#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/PlateReflection.h"
#include "adapters/rendering/SimplifiedParts.h"
#include "MultiPlateSceneLayout.h"

class MultiPlateSceneGLRender final : public I3DViewportGLRender
{
public:
    const char* name() const override { return "Multi-Plate Scene"; }
    void render(uint32_t width, uint32_t height, const CameraState& camera, const ViewportRenderContext& ctx) override;
    GLuint getTexture() const override;
    RaycastHit raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, const CameraState&) override;

    // Leaves out what costs the most with many parts: the parts mirrored in the
    // plates, which draws every part twice, and the edge lines of parts that
    // are not selected.
    void setLightweight(bool lightweight) { m_lightweight = lightweight; }

    // Makes the simplified meshes for parts that are small on screen. Null draws
    // every part with its original mesh. Set it again before every frame,
    // because the plugin it comes from can be unloaded.
    void setMeshLodService(ports::IMeshLodService* service) { m_meshLod = service; }

    MultiPlateSceneLayout& sceneLayout() { return m_sceneLayout; }

    CameraState computeOverviewCamera(float fovYRadians, float aspect)
    {
        return m_sceneLayout.computeOverviewCamera(fovYRadians, aspect, m_platePlinths);
    }

private:
    void ensureGl();
    void ensureFramebuffer(uint32_t w, uint32_t h);

    bool m_glInitialized = false;
    bool m_lightweight = false;
    uint32_t m_fboWidth = 0, m_fboHeight = 0;
    GLuint m_fbo = 0, m_colorTexture = 0, m_depthRenderbuffer = 0;
    GLuint m_shader = 0;
    PartEdgeRenderer m_partEdges;
    PlateReflection m_plateReflection;
    BuildVolume m_buildVolume;
    PlatePlinths m_platePlinths;
    ports::IMeshLodService* m_meshLod = nullptr;
    SimplifiedParts m_simplifiedParts;

    MultiPlateSceneLayout m_sceneLayout;
};