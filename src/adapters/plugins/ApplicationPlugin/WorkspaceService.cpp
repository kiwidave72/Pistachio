#include "adapters/plugins/ApplicationPlugin/WorkspaceService.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"
#include "adapters/plugins/ApplicationPlugin/MeshPlacement.h"
#include "adapters/plugins/ApplicationPlugin/ModelInstanceFactory.h"
#include "adapters/plugins/ApplicationPlugin/PlateArranger.h"
#include "adapters/scanning/FolderScanner.h"
#include "core/GuidUtils.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <utility>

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

ports::ArrangeResult WorkspaceService::arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
{
    ports::ArrangeResult result;
    store.commit([&](domain::v1::Workspace& ws)
        {
            for (auto* project : ws.projects)
            {
                if (!project) continue;
                for (auto* plate : project->buildPlates)
                {
                    if (!plate || plate->Id != buildPlateId) continue;
                    result = arrangeBuildPlate(*project, *plate, m_cache);
                    return;   // arranging can add plates, so don't go on with this loop
                }
            }
            printf("[WorkspaceService] arrange: no build plate %s\n", buildPlateId.c_str());
        });
    return result;
}
