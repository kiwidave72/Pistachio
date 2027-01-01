#include "ModelCache.h"
#include <mutex>
#include <utility>
namespace domain::v1 {

    std::shared_ptr<Model> createModel()
    {
        return std::make_shared<Model>();
    }

    std::shared_ptr<Mesh> createMesh(const Mesh& source)
    {
        return std::make_shared<Mesh>(source);
    }

    void measureMesh(Mesh& mesh)
    {
        glm::vec3 min{ 1e30f }, max{ -1e30f };
        for (const Vertex& vertex : mesh.vertices)
        {
            min = glm::min(min, vertex.position);
            max = glm::max(max, vertex.position);
        }
        mesh.bounds.min = min;
        mesh.bounds.max = max;
        mesh.center = (min + max) * 0.5f;
        mesh.radius = glm::length(max - min) * 0.5f;
        if (mesh.radius < 1e-5f) mesh.radius = 1.0f;
        mesh.cameradistance = mesh.radius * 3.0f;
    }

    // ---- Models ----
    std::shared_ptr<Model> ModelCache::getModel(const std::string& hash) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_models.find(hash);
        return (it != m_models.end()) ? it->second : nullptr;
    }

    void ModelCache::setModel(const std::string& hash, std::shared_ptr<Model> model)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_models[hash] = std::move(model);
    }

    // ---- Meshes ----
    std::shared_ptr<Mesh> ModelCache::getMesh(const std::string& filePath) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_meshes.find(filePath);
        return (it != m_meshes.end()) ? it->second : nullptr;
    }

    void ModelCache::setMesh(const std::string& filePath, std::shared_ptr<Mesh> mesh)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_meshes[filePath] = std::move(mesh);
    }

    void ModelCache::removeMesh(const std::string& filePath)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_meshes.erase(filePath);
    }

    // ---- Assets ----
    ImportedAsset* ModelCache::getAsset(const std::string& hash) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_assets.find(hash);
        return (it != m_assets.end()) ? it->second : nullptr;
    }

    ImportedAsset* ModelCache::getAssetByPath(const std::string& filePath) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_assetsByPath.find(filePath);
        return (it != m_assetsByPath.end()) ? it->second : nullptr;
    }

    void ModelCache::addAsset(ImportedAsset* asset)
    {
        if (!asset) return;
        std::lock_guard<std::mutex> lock(m_mutex);
        m_assets[asset->Id] = asset;
        m_assetsByPath[asset->fileLocation] = asset;
    }

    void ModelCache::clearAssets()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_assets.clear();
        m_assetsByPath.clear();
    }

    void ModelCache::swapAssets(ModelCache& other)
    {
        if (&other == this) return;
        std::scoped_lock lock(m_mutex, other.m_mutex);
        m_assets.swap(other.m_assets);
        m_assetsByPath.swap(other.m_assetsByPath);
    }
}
