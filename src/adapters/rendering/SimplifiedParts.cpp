#include "adapters/rendering/SimplifiedParts.h"

#include <algorithm>
#include <iterator>

void SimplifiedParts::begin(ports::IMeshLodService* service, const domain::v1::RenderCameraContext& cameraContext,
    uint32_t viewportHeight)
{
    m_service = service;
    m_camPos = cameraContext.camPos;
    m_pixelsAtOneMm = cameraContext.proj[1][1] * 0.5f * (float)viewportHeight;

    // Free the ones of parts that are no longer loaded.
    for (auto it = m_meshes.begin(); it != m_meshes.end();)
        it = it->first.expired() ? m_meshes.erase(it) : std::next(it);
}

std::shared_ptr<const SimplifiedMesh> SimplifiedParts::pick(const std::shared_ptr<domain::v1::Mesh>& original,
    const glm::mat4& modelMatrix)
{
    if (!m_service || !original) return nullptr;

    const float scale = (std::max)({ glm::length(glm::vec3(modelMatrix[0])),
        glm::length(glm::vec3(modelMatrix[1])), glm::length(glm::vec3(modelMatrix[2])) });
    const glm::vec3 center(modelMatrix * glm::vec4(original->bounds.center(), 1.0f));
    const float radius = 0.5f * glm::length(original->bounds.size()) * scale;

    // To the nearest point that the part can have.
    const float distance = glm::length(center - m_camPos) - radius;
    const float error = ports::IMeshLodService::k_maxError * scale;
    if (error * m_pixelsAtOneMm > kMaxErrorPixels * distance) return nullptr;

    const auto found = m_meshes.find(original);
    if (found != m_meshes.end()) return found->second;

    const auto mesh = m_service->simplified(original);
    if (!mesh) return nullptr;
    return m_meshes.emplace(original,
        mesh == original ? nullptr : std::make_shared<const SimplifiedMesh>(mesh)).first->second;
}
