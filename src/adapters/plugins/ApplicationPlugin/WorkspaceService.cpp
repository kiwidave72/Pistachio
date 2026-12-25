#include "adapters/plugins/ApplicationPlugin/WorkspaceService.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"
#include "adapters/plugins/ApplicationPlugin/ModelInstanceFactory.h"
#include "adapters/scanning/FolderScanner.h"
#include "core/GuidUtils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <utility>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace {

    domain::v1::BuildPlate* findBuildPlate(const domain::v1::Workspace& ws, const std::string& id)
    {
        for (auto* project : ws.projects)
        {
            if (!project) continue;
            for (auto* plate : project->buildPlates)
                if (plate && plate->Id == id) return plate;
        }
        return nullptr;
    }

    // The height that puts the lowest point of a mesh on the plate. A mesh's
    // own origin can be anywhere, for example at the top of the part. Ignores
    // rotation and scale, as arrange does.
    float restingHeight(const Mesh& mesh)
    {
        return -mesh.bounds.min.z;
    }

}

WorkspaceService::WorkspaceService(domain::v1::ModelCache& cache)
    : m_cache(cache)
{
}

void WorkspaceService::createNew(domain::v1::WorkspaceStore& store)
{
    auto* project = new domain::v1::Project();
    project->Id = utils::generateGuid();
    project->name = "Test Project";
    project->label = "Test Project";

    auto* buildPlate = new domain::v1::BuildPlate();
    buildPlate->Id = utils::generateGuid();
    buildPlate->name = "Test build plate";
    buildPlate->label = "created from loadWorkspaces";
    project->buildPlates.push_back(buildPlate);

    domain::v1::Workspace created;
    created.projects.push_back(project);
    attachBuildPlateModels(created, m_cache);

    // The previous projects end up in `created` and are freed with it.
    store.commit([&](domain::v1::Workspace& ws)
        {
            std::swap(ws.projects, created.projects);
            std::swap(ws.repositories, created.repositories);
        });
}

bool WorkspaceService::load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath)
{
    const std::string pathText = filePath.u8string();

    std::ifstream file(filePath);
    if (!file)
    {
        printf("[WorkspaceService] load: could not open %s\n", pathText.c_str());
        return false;
    }

    // Parse into a temporary first, so a bad file leaves the current
    // workspace untouched.
    domain::v1::Workspace loaded;
    try {
        nlohmann::json j;
        file >> j;
        j.get_to(loaded);
    }
    catch (const nlohmann::json::exception& e) {
        printf("[WorkspaceService] load: failed to parse %s: %s\n",
            pathText.c_str(), e.what());
        return false;
    }

    const bool hasProject = std::any_of(loaded.projects.begin(), loaded.projects.end(),
        [](const domain::v1::Project* p) { return p != nullptr; });
    if (!hasProject)
    {
        printf("[WorkspaceService] load: no projects in %s, is it a workspace file?\n",
            pathText.c_str());
        return false;
    }

    attachBuildPlateModels(loaded, m_cache);

    int missing = 0;
    for (auto* project : loaded.projects)
    {
        if (!project) continue;

        for (auto* buildPlate : project->buildPlates)
        {
            if (!buildPlate) continue;

            for (auto& instance : buildPlate->modelInstances)
            {
                if (!instance || m_cache.getModel(instance->modelHash)) continue;

                // Parts that can't be resolved stay in the workspace (so
                // saving doesn't lose them) but are skipped by arrange/render.
                auto asset = m_cache.assets.find(instance->modelHash);
                if (asset == m_cache.assets.end() || !asset->second)
                {
                    printf("[WorkspaceService] part \"%s\" (hash %s) is not in the STL library, skipping\n",
                        instance->name.c_str(), instance->modelHash.c_str());
                    ++missing;
                    continue;
                }

                StlLoaderAdapter loader(m_cache);
                if (!loader.load(asset->second->fileLocation))
                {
                    printf("[WorkspaceService] could not load %s, skipping\n",
                        asset->second->fileLocation.c_str());
                    ++missing;
                    continue;
                }

                auto m = domain::v1::createModel();
                m->mesh = loader.getMesh();
                m->Id = instance->modelHash;
                m->fileName = asset->second->fileName;
                m->fileLocation = asset->second->fileLocation;
                m->label = asset->second->label;
                m->name = asset->second->name;
                m_cache.models[instance->modelHash] = m;
            }

            // Files saved by older versions can have parts sunk into the plate.
            for (auto& instance : buildPlate->modelInstances)
            {
                const auto model = instance ? m_cache.getModel(instance->modelHash) : nullptr;
                if (!model || !model->mesh) continue;

                float& height = instance->transform.position.z;
                height = std::max(height, restingHeight(*model->mesh));
            }
        }
    }

    // The previous projects end up in `loaded` and are freed with it.
    store.commit([&](domain::v1::Workspace& ws)
        {
            std::swap(ws.projects, loaded.projects);
            std::swap(ws.repositories, loaded.repositories);
        });

    printf("[WorkspaceService] loaded %s (%d part(s) skipped)\n", pathText.c_str(), missing);
    return true;
}

bool WorkspaceService::save(const domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath)
{
    try {
        const std::filesystem::path parent = filePath.parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent);

        std::ofstream file(filePath);
        if (!file.is_open()) {
            std::cerr << "Error: Could not open file for writing: " << filePath.u8string() << std::endl;
            return false;
        }

        // Implicitly converts context to json, then pretty-prints with 4-space indentation
        store.read([&](const domain::v1::Workspace& ws)
            {
                nlohmann::json j = ws;
                file << j.dump(4);
            });

        file.close();
        if (!file) {
            std::cerr << "Error: Could not write file: " << filePath.u8string() << std::endl;
            return false;
        }

        printf("[WorkspaceService] saved workspace to %s\n", filePath.u8string().c_str());
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Exception during save: " << e.what() << std::endl;
        return false;
    }
}

void WorkspaceService::addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
    const std::vector<std::string>& stlPaths)
{
    adapters::scanning::FolderScanner scanner;
    ModelInstanceFactory factory;
    std::vector<std::unique_ptr<domain::v1::ModelInstance>> added;

    for (const std::string& path : stlPaths)
    {
        printf("[WorkspaceService] adding %s\n", path.c_str());

        StlLoaderAdapter loader(m_cache);
        if (!loader.load(path))
        {
            printf("[WorkspaceService] could not load %s, skipping\n", path.c_str());
            continue;
        }

        const adapters::scanning::ScanFileResult result = scanner.scanFile(path);
        if (!result.success)
        {
            printf("[WorkspaceService] %s, skipping\n", result.errorMessage.c_str());
            continue;
        }

        auto model = domain::v1::createModel();
        model->mesh = loader.getMesh();
        model->Id = result.file.fileHash;
        model->fileName = result.file.filename;
        model->fileLocation = result.file.fullPath;
        model->name = result.file.name;
        model->label = path;
        m_cache.models[result.file.fileHash] = model;

        // By path first: a copy in another folder has the same hash, but can
        // have another name and quantity.
        const domain::v1::ImportedAsset* asset = nullptr;
        if (auto byPath = m_cache.assetsByPath.find(path); byPath != m_cache.assetsByPath.end())
            asset = byPath->second;
        else if (auto byHash = m_cache.assets.find(result.file.fileHash); byHash != m_cache.assets.end())
            asset = byHash->second;

        if (!asset || asset->Id != result.file.fileHash)
        {
            printf("[WorkspaceService] %s is not in the STL library, skipping\n", path.c_str());
            continue;
        }

        auto instances = factory.createFromFileMeta(*asset, model->mesh.get());
        std::move(instances.begin(), instances.end(), std::back_inserter(added));
    }

    store.commit([&](domain::v1::Workspace& ws)
        {
            auto* plate = findBuildPlate(ws, buildPlateId);
            if (!plate)
            {
                printf("[WorkspaceService] addParts: no build plate %s\n", buildPlateId.c_str());
                return;
            }
            std::move(added.begin(), added.end(), std::back_inserter(plate->modelInstances));
        });
}

int WorkspaceService::arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
{
    int failed = 0;
    store.commit([&](domain::v1::Workspace& ws)
        {
            if (auto* plate = findBuildPlate(ws, buildPlateId))
                failed = arrangePlate(*plate);
            else
                printf("[WorkspaceService] arrange: no build plate %s\n", buildPlateId.c_str());
        });
    return failed;
}

int WorkspaceService::arrangePlate(domain::v1::BuildPlate& plate)
{

    auto startTime = std::chrono::high_resolution_clock::now();

    if (!plate.buildPlateModel || !plate.buildPlateModel->mesh) {
        std::cout << "[ARRANGE] Error: the build plate has no mesh.\n";
        return 0;
    }

    auto bpBounds = plate.buildPlateModel->mesh->bounds;

    float halfPlateW = (bpBounds.max.x - bpBounds.min.x) * 0.5f;
    float halfPlateD = (bpBounds.max.y - bpBounds.min.y) * 0.5f;

    // bpCenter is the center of the *logical* placement space instances
    // live in -- front-left corner = local (0,0), back-right corner =
    // local (bedSize, bedSize) -- not the plate mesh's own local/CAD
    // coordinates (bpBounds above, which is a separate, unrelated frame).
    // For a 350mm bed that logical space's center is (175, 175), i.e.
    // exactly (halfPlateW, halfPlateD): the bed's half-size, not (0,0).
    glm::vec2 bpCenter(halfPlateW, halfPlateD);

    // Sort instances by resolved mesh footprint area, largest first
    std::sort(plate.modelInstances.begin(), plate.modelInstances.end(),
        [this](const std::unique_ptr<ModelInstance>& a, const std::unique_ptr<ModelInstance>& b) {
            auto modelA = m_cache.getModel(a->modelHash);
            auto modelB = m_cache.getModel(b->modelHash);
            if (!modelA || !modelB || !modelA->mesh || !modelB->mesh) return false;
            float areaA = (modelA->mesh->bounds.max.x - modelA->mesh->bounds.min.x) * (modelA->mesh->bounds.max.y - modelA->mesh->bounds.min.y);
            float areaB = (modelB->mesh->bounds.max.x - modelB->mesh->bounds.min.x) * (modelB->mesh->bounds.max.y - modelB->mesh->bounds.min.y);
            return areaA > areaB;
        });

    struct PlacedRect { float cx, cy, halfW, halfD; };
    std::vector<PlacedRect> placedRects;
    placedRects.reserve(plate.modelInstances.size());

    float padding = 10.0f; // mm
    int placedCount = 0;
    int failedCount = 0;
    long long totalPositionsTested = 0;

    for (auto& instance : plate.modelInstances) {

        auto model = m_cache.getModel(instance->modelHash);
        if (!model || !model->mesh) {
            std::cout << "[ARRANGE] Skipped \"" << instance->name << "\": no local bounds.\n";
            continue;
        }

        auto modelStart = std::chrono::high_resolution_clock::now();

        float halfW = (model->mesh->bounds.max.x - model->mesh->bounds.min.x) * 0.5f;
        float halfD = (model->mesh->bounds.max.y - model->mesh->bounds.min.y) * 0.5f;
        float maxRadius = std::sqrt(halfPlateW * halfPlateW + halfPlateD * halfPlateD);

        // The packing search below (testX +/- halfW etc.) works in terms of
        // the part's FOOTPRINT CENTER -- but StandardModelRenderStrategy::
        // computeModelMatrix() places transform.position at the mesh's own
        // LOCAL ORIGIN point, not its footprint center. Those only coincide
        // if a mesh happens to be modeled with its local origin exactly at
        // its own center; our test cube's local origin is at a *corner*
        // (bounds 0..30), so every part placed here has been landing
        // offset from its intended footprint position by this amount --
        // small enough on a 30-unit cube against a 350mm bed to go
        // unnoticed, obvious on something larger like a skirt. This
        // converts a footprint-center placement into the correct
        // local-origin placement before it's written to transform.position
        // below, so the two conventions stay consistent regardless of
        // where a given mesh's own local origin happens to sit.
        glm::vec2 localCenterOffset(
            (model->mesh->bounds.min.x + model->mesh->bounds.max.x) * 0.5f,
            (model->mesh->bounds.min.y + model->mesh->bounds.max.y) * 0.5f);

        bool placed = false;
        glm::vec2 bestPos(0.0f);
        long long positionsTested = 0;

        for (float r = 0; r < maxRadius; r += 2.0f) {
            int steps = (r == 0.0f) ? 1 : static_cast<int>(2.0f * M_PI * r / 4.0f);
            bool foundAtThisRadius = false;

            for (int i = 0; i < steps; ++i) {
                float angle = (r == 0.0f) ? 0.0f : (2.0f * M_PI * i / steps);
                float testX = bpCenter.x + r * std::cos(angle);
                float testY = bpCenter.y + r * std::sin(angle);
                positionsTested++;

                // Boundary check is relative to bpCenter, not a hardcoded
                // (0,0)-centered plate -- otherwise this still bounds
                // candidates against the *old* search origin even though
                // bpCenter has moved, which is what pulled placement off
                // to one side instead of landing exactly on bpCenter for
                // a lone part.
                if ((testX - halfW) < (bpCenter.x - halfPlateW) || (testX + halfW) > (bpCenter.x + halfPlateW) ||
                    (testY - halfD) < (bpCenter.y - halfPlateD) || (testY + halfD) > (bpCenter.y + halfPlateD)) {
                    continue;
                }

                bool overlaps = false;
                for (const auto& rect : placedRects) {
                    if (std::abs(testX - rect.cx) < (halfW + rect.halfW + padding) &&
                        std::abs(testY - rect.cy) < (halfD + rect.halfD + padding)) {
                        overlaps = true;
                        break;
                    }
                }

                if (!overlaps) {
                    bestPos = glm::vec2(testX, testY);
                    placed = true;
                    foundAtThisRadius = true;
                    break;
                }
            }
            if (foundAtThisRadius) break;
        }

        auto modelEnd = std::chrono::high_resolution_clock::now();
        double modelMs = std::chrono::duration<double, std::milli>(modelEnd - modelStart).count();
        totalPositionsTested += positionsTested;

        if (placed) {
            // bestPos is the footprint CENTER (see localCenterOffset
            // comment above); subtracting the mesh's own local-origin-to-
            // center offset here converts it to the correct local-origin
            // placement the renderer actually expects.
            instance->transform.position.x = bestPos.x - localCenterOffset.x;
            instance->transform.position.y = bestPos.y - localCenterOffset.y;
            instance->transform.position.z = restingHeight(*model->mesh);
            placedRects.push_back({ bestPos.x, bestPos.y, halfW, halfD });
            placedCount++;

            std::cout << "[ARRANGE] Placed \"" << instance->name << "\" at (" << bestPos.x << ", " << bestPos.y << ")"
                << " | positionsTested=" << positionsTested << " | time=" << modelMs << " ms\n";
        }
        else {
            failedCount++;
            // Past the back-right corner of the logical placement space
            // (bpCenter + half-size), not bpBounds.max -- that's the
            // plate mesh's own local/CAD coordinates, a different frame.
            // Same local-origin-vs-footprint-center conversion as the
            // placed branch above.
            instance->transform.position.x = ((bpCenter.x + halfPlateW) + 20) - localCenterOffset.x;
            instance->transform.position.y = ((bpCenter.y + halfPlateD) + 20) - localCenterOffset.y;
            instance->transform.position.z = restingHeight(*model->mesh);

            std::cout << "[ARRANGE] FAILED to place \"" << instance->name << "\""
                << " | positionsTested=" << positionsTested << " | time=" << modelMs << " ms\n";
        }
    }

    auto endTime = std::chrono::high_resolution_clock::now();
    double totalMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();

    std::cout << "[ARRANGE] Done in " << totalMs << " ms | placed=" << placedCount << " failed=" << failedCount
        << " | totalPositionsTested=" << totalPositionsTested << "\n";
    return failedCount;
}
