#pragma once
#include "adapters/rendering/RenderCameraContext.h"
#include "domain/Transform.h"
#include "adapters/rendering/RaycastHit.h"
#include "adapters/rendering/SimplifiedParts.h"
#include "domain/Model.h"
#include "adapters/rendering/IModelRenderStrategy.h"
#include "adapters/rendering/IDrawable.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <set>
#include <string>

class RenderModel final : public IDrawable
{
public:
    std::shared_ptr<domain::v1::Model> model;
    std::shared_ptr<const MeshBuffers> buffers;   // null if OpenGL is not available
    std::string instanceId;

    // If set, draw() uses this instead of the original mesh. Raycasts never do.
    std::shared_ptr<const SimplifiedMesh> simplified;

    // Of the parts nested in it, see ModelInstance. Not drawn, and raycasts go
    // through them.
    std::set<int> hiddenParts;

    // If set, this is only that nested part of the mesh.
    int nestedPart = -1;
    // Around what is left of the mesh, or else the box of the whole mesh is used.
    std::optional<domain::v1::BoundingBox> ownBounds;
    const domain::v1::BoundingBox& bounds() const { return ownBounds ? *ownBounds : model->mesh->bounds; }

    RenderModel() = default;
    ~RenderModel() override = default;

    bool raycastBoundsOnly(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, glm::mat4 modelMatrix, bool debug = false) const;
    bool create(std::shared_ptr<domain::v1::Model> sourceModel, glm::vec2& center, bool isBuildPlateModel = false);
    glm::mat4 getBoundingBoxMatrix(const Transform& transform, glm::vec2 layoutOffset) const;

    void render(glm::vec3 color, const Transform& transform, GLuint shader, glm::mat4 view, glm::mat4 proj,
        glm::vec3 camPos, glm::vec2 center, float ghostFactor = 1.0f, bool isPlate = false) const;

    // IDrawable
    void draw(const IModelRenderStrategy& strategy, const RenderDrawState& drawState,
        const domain::v1::RenderCameraContext& cameraContext, const Transform& transform,
        GLuint shader, glm::vec2 center) override;

    glm::mat4 getModelMatrix(const Transform& transform, glm::vec2 center, bool isPlate = false) const;
    bool raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection, RaycastHit& outHit, glm::mat4 modelMatrix) const;

private:
    bool intersectTriangle(const glm::vec3& rayOrigin, const glm::vec3& rayDirection,
        const glm::vec3& v0, const glm::vec3& v1, const glm::vec3& v2, float& t, float& u, float& v) const;
};