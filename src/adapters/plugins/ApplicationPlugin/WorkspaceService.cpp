#include "adapters/plugins/ApplicationPlugin/WorkspaceService.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/plugins/ApplicationPlugin/BuildPlateModels.h"
#include "adapters/plugins/ApplicationPlugin/MeshPlacement.h"
#include "adapters/plugins/ApplicationPlugin/ModelInstanceFactory.h"
#include "adapters/plugins/ApplicationPlugin/PlateArranger.h"
#include "adapters/scanning/FolderScanner.h"
#include "core/GuidUtils.h"
#include "core/PathEncoding.h"
#include "domain/MeshPieces.h"
#include "ports/ProjectProfiles.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

namespace {

    struct PlateInProject
    {
        domain::v1::Project* project = nullptr;
        domain::v1::BuildPlate* plate = nullptr;   // null if not found
    };

    PlateInProject findBuildPlate(const domain::v1::Workspace& ws, const std::string& id)
    {
        for (auto* project : ws.projects)
        {
            if (!project) continue;
            for (auto* plate : project->buildPlates)
                if (plate && plate->Id == id) return { project, plate };
        }
        return {};
    }

    // Null if not found.
    domain::v1::BuildPlate* findPlateOfPart(const domain::v1::Workspace& ws, const std::string& instanceId)
    {
        for (auto* project : ws.projects)
        {
            if (!project) continue;
            for (auto* plate : project->buildPlates)
                if (plate && std::any_of(plate->modelInstances.begin(), plate->modelInstances.end(),
                    [&](const auto& instance) { return instance && instance->id == instanceId; })) return plate;
        }
        return nullptr;
    }

    // The folder's name. With its parent's name in front if a plate for another
    // folder has the same one, and a number if this folder has a plate already.
    std::string folderPlateName(const domain::v1::Project& project, const std::filesystem::path& folder)
    {
        auto findPlate = [&](const std::string& name) -> const domain::v1::BuildPlate*
            {
                for (const auto* plate : project.buildPlates)
                    if (plate && plate->name == name) return plate;
                return nullptr;
            };

        // Names have to be UTF-8 to be saved as JSON.
        std::string name = folder.filename().u8string();
        if (name.empty()) name = "Parts";   // the root of a drive

        const auto* sameName = findPlate(name);
        if (sameName && sameName->label != folder.u8string())
            name = folder.parent_path().filename().u8string() + "/" + name;

        return findPlate(name) ? numberedPlateName(project, name, 2) : name;
    }

}

WorkspaceService::WorkspaceService(domain::v1::ModelCache& cache, const ports::IConfigPort& config,
    const core::ServiceRegistry& services)
    : m_cache(cache)
    , m_config(config)
    , m_services(services)
{
}

domain::v1::Project* WorkspaceService::createProject(const std::string& name, const std::string& plateName) const
{
    auto* project = new domain::v1::Project();
    project->Id = utils::generateGuid();
    project->name = name;
    project->label = name;
    project->profile = ports::usedProfile(m_config);

    auto* buildPlate = new domain::v1::BuildPlate();
    buildPlate->Id = utils::generateGuid();
    buildPlate->name = plateName;
    buildPlate->label = "created from loadWorkspaces";
    project->buildPlates.push_back(buildPlate);
    return project;
}

void WorkspaceService::createNew(domain::v1::WorkspaceStore& store)
{
    domain::v1::Workspace created;
    created.projects.push_back(createProject("Test Project", "Test build plate"));
    attachBuildPlateModels(created, m_cache, m_config);

    // The previous projects end up in `created` and are freed with it.
    store.commit([&](domain::v1::Workspace& ws)
        {
            std::swap(ws.projects, created.projects);
            std::swap(ws.repositories, created.repositories);
            ws.filePath.clear();
        });
}

std::string WorkspaceService::addProject(domain::v1::WorkspaceStore& store)
{
    std::string id;
    store.commit([&](domain::v1::Workspace& ws)
        {
            const auto taken = [&](const std::string& name)
                {
                    return std::any_of(ws.projects.begin(), ws.projects.end(),
                        [&](const domain::v1::Project* project) { return project && project->name == name; });
                };
            size_t number = ws.projects.size() + 1;
            while (taken("Project " + std::to_string(number))) ++number;

            ws.projects.push_back(createProject("Project " + std::to_string(number), "Plate 1"));
            id = ws.projects.back()->Id;
            attachBuildPlateModels(ws, m_cache, m_config);
        });
    return id;
}

void WorkspaceService::setProjectProfile(domain::v1::WorkspaceStore& store, const std::string& projectId,
    const domain::v1::ProjectProfile& profile)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            for (auto* project : ws.projects)
                if (project && project->Id == projectId) project->profile = profile;
            attachBuildPlateModels(ws, m_cache, m_config);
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

    // Projects from before they had a profile get one now, so that it is saved
    // with them. One that does not exist here is kept.
    for (auto* project : loaded.projects)
        if (project && project->profile == domain::v1::ProjectProfile{})
            project->profile = ports::completeProfile(m_config, {});

    attachBuildPlateModels(loaded, m_cache, m_config);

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
                const domain::v1::ImportedAsset* asset = m_cache.getAsset(instance->modelHash);
                if (!asset)
                {
                    if (loadFromOwnLocation(*instance)) continue;

                    printf("[WorkspaceService] part \"%s\" (hash %s) is not in the STL library, skipping\n",
                        instance->name.c_str(), instance->modelHash.c_str());
                    ++missing;
                    continue;
                }

                const auto mesh = adapters::loadPartMesh(asset->fileLocation, asset->Id, m_cache, m_services);
                if (!mesh)
                {
                    printf("[WorkspaceService] could not load %s, skipping\n",
                        asset->fileLocation.c_str());
                    ++missing;
                    continue;
                }

                auto m = domain::v1::createModel();
                m->mesh = mesh;
                m->Id = instance->modelHash;
                m->fileName = asset->fileName;
                m->fileLocation = asset->fileLocation;
                m->label = asset->label;
                m->name = asset->name;
                m_cache.setModel(instance->modelHash, m);
            }

            // Files saved by older versions can have STEP parts placed by the origin
            // in the file, and parts sunk into the plate.
            for (auto& instance : buildPlate->modelInstances)
            {
                const auto model = instance ? m_cache.getModel(instance->modelHash) : nullptr;
                if (!model || !model->mesh) continue;

                // The same place as before, now for the middle of the part.
                if (!instance->centeredOrigin && adapters::isStepFile(std::filesystem::path(model->fileLocation)))
                {
                    instance->transform.position =
                        glm::vec3(instance->transform.matrix() * glm::vec4(model->mesh->originInFile, 1.0f));
                    instance->centeredOrigin = true;
                }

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
            ws.filePath = pathText;
        });

    printf("[WorkspaceService] loaded %s (%d part(s) skipped)\n", pathText.c_str(), missing);
    return true;
}

std::vector<std::string> WorkspaceService::withOutdatedCopy(const std::vector<std::string>& paths)
{
    std::vector<std::string> outdated;
    for (const std::string& path : paths)
    {
        if (!adapters::isStepFile(std::filesystem::path(path))) continue;
        const std::string hash = adapters::scanning::FolderScanner().scanFile(path, adapters::partFileOptions()).file.fileHash;
        if (!m_cache.getModel(hash) && adapters::hasOutdatedCopy(path, hash, m_services)) outdated.push_back(path);
    }
    return outdated;
}

std::vector<std::string> WorkspaceService::withOutdatedCopy(const std::filesystem::path& workspaceFile)
{
    std::set<std::string> outdated;   // several parts can be of the same file
    try
    {
        std::ifstream file(workspaceFile);
        domain::v1::Workspace saved;
        nlohmann::json::parse(file).get_to(saved);
        for (const auto* project : saved.projects)
        {
            if (!project) continue;
            for (const auto* plate : project->buildPlates)
            {
                if (!plate) continue;
                for (const auto& instance : plate->modelInstances)
                {
                    if (!instance || m_cache.getModel(instance->modelHash)) continue;
                    // Found in the same places as load() does.
                    const auto* asset = m_cache.getAsset(instance->modelHash);
                    const auto path = asset ? std::optional<std::string>(asset->fileLocation)
                        : core::toSystemPath(instance->fileLocation);
                    std::error_code error;
                    if (path && std::filesystem::exists(*path, error)
                        && adapters::hasOutdatedCopy(*path, instance->modelHash, m_services)) outdated.insert(*path);
                }
            }
        }
    }
    catch (const nlohmann::json::exception&)
    {
        return {};
    }
    return { outdated.begin(), outdated.end() };
}

bool WorkspaceService::save(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath)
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

        store.commit([&](domain::v1::Workspace& ws) { ws.filePath = filePath.u8string(); });

        printf("[WorkspaceService] saved workspace to %s\n", filePath.u8string().c_str());
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Exception during save: " << e.what() << std::endl;
        return false;
    }
}

std::shared_ptr<domain::v1::Model> WorkspaceService::loadModel(const adapters::scanning::ScanFile& file,
    std::string* problem)
{
    auto model = domain::v1::createModel();

    if (const auto known = m_cache.getModel(file.fileHash); known && known->mesh)
    {
        model->mesh = known->mesh;
    }
    else
    {
        // Meshes are cached by path. One from before the file was changed
        // would not fit the hash.
        m_cache.removeMesh(file.fullPath);

        model->mesh = adapters::loadPartMesh(file.fullPath, file.fileHash, m_cache, m_services, problem);
        if (!model->mesh) return nullptr;
    }

    model->Id = file.fileHash;
    model->fileName = file.filename;
    model->fileLocation = file.fullPath;
    model->name = file.name;
    model->label = file.fullPath;
    m_cache.setModel(file.fileHash, model);
    return model;
}

bool WorkspaceService::loadFromOwnLocation(const domain::v1::ModelInstance& instance)
{
    if (instance.fileLocation.empty()) return false;

    const auto path = core::toSystemPath(instance.fileLocation);
    if (!path) return false;

    const auto found = adapters::scanning::FolderScanner().scanFile(*path, adapters::partFileOptions());
    if (!found.success || found.file.fileHash != instance.modelHash)
    {
        printf("[WorkspaceService] %s is gone or has changed\n", path->c_str());
        return false;
    }
    return loadModel(found.file) != nullptr;
}

std::vector<std::unique_ptr<domain::v1::ModelInstance>> WorkspaceService::createParts(
    const std::vector<std::string>& paths, std::vector<std::string>& unreadable)
{
    adapters::scanning::FolderScanner scanner;
    ModelInstanceFactory factory;
    std::vector<std::unique_ptr<domain::v1::ModelInstance>> added;

    for (const std::string& path : paths)
    {
        printf("[WorkspaceService] adding %s\n", path.c_str());

        const adapters::scanning::ScanFileResult result = scanner.scanFile(path, adapters::partFileOptions());
        const std::string& hash = result.file.fileHash;   // empty if the file can't be opened
        const auto model = result.success && !hash.empty() ? loadModel(result.file) : nullptr;
        if (!model)
        {
            printf("[WorkspaceService] could not load %s, skipping. %s\n", path.c_str(), result.errorMessage.c_str());
            unreadable.push_back(std::filesystem::path(path).filename().u8string());
            continue;
        }

        // From the STL library if the file is there and has not changed since
        // the scan, because its name can be edited in the parts panel.
        const domain::v1::ImportedAsset* asset = m_cache.getAssetByPath(path);

        domain::v1::ImportedAsset ownAsset;
        if (!asset || asset->Id != hash)
        {
            ownAsset = domain::v1::importedAssetFrom(result.file);
            // Names have to be UTF-8 to be saved as JSON.
            ownAsset.name = std::filesystem::path(ownAsset.name).u8string();
            asset = &ownAsset;
        }

        // load() finds parts in the library by hash, so an identical file in
        // another folder will do.
        std::string ownLocation;
        if (!m_cache.getAsset(hash))
            ownLocation = std::filesystem::path(result.file.fullPath).u8string();

        auto instances = factory.createFromFileMeta(*asset, model->mesh.get());
        for (auto& instance : instances)
        {
            instance->fileLocation = ownLocation;
            instance->centeredOrigin = adapters::hasCenteredOrigin(std::filesystem::path(path));
        }
        std::move(instances.begin(), instances.end(), std::back_inserter(added));
    }
    return added;
}

std::vector<ports::UnreadableFile> WorkspaceService::readParts(const std::vector<std::string>& paths)
{
    std::vector<ports::UnreadableFile> unreadable;
    for (const std::string& path : paths)
    {
        const auto result = adapters::scanning::FolderScanner().scanFile(path, adapters::partFileOptions());
        std::string problem = "the file can't be opened";
        if (!result.success || result.file.fileHash.empty() || !loadModel(result.file, &problem))
            unreadable.push_back({ path, problem });
    }
    return unreadable;
}

ports::ArrangeResult WorkspaceService::addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
    const std::vector<std::string>& paths)
{
    ports::ArrangeResult result;
    std::vector<std::string> unreadable;
    auto added = createParts(paths, unreadable);

    store.commit([&](domain::v1::Workspace& ws)
        {
            const auto [project, plate] = findBuildPlate(ws, buildPlateId);
            if (!plate)
            {
                printf("[WorkspaceService] addParts: no build plate %s\n", buildPlateId.c_str());
                return;
            }
            if (!added.empty()) plate->visible = true;
            std::move(added.begin(), added.end(), std::back_inserter(plate->modelInstances));
            result = arrangeBuildPlate(*project, *plate, m_cache);
        });
    result.unreadable = std::move(unreadable);
    return result;
}

ports::ArrangeResult WorkspaceService::addPartsByFolder(domain::v1::WorkspaceStore& store,
    const std::string& buildPlateId, const std::vector<std::string>& paths)
{
    struct Folder
    {
        std::filesystem::path path;
        std::vector<std::string> files;
        std::vector<std::unique_ptr<domain::v1::ModelInstance>> parts;
    };

    // In the order the files were given.
    std::vector<Folder> folders;
    for (const std::string& file : paths)
    {
        const std::filesystem::path path = std::filesystem::path(file).parent_path().make_preferred();
        auto folder = std::find_if(folders.begin(), folders.end(), [&](const Folder& f) { return f.path == path; });
        if (folder == folders.end())
        {
            folders.emplace_back();
            folder = std::prev(folders.end());
            folder->path = path;
        }
        folder->files.push_back(file);
    }

    ports::ArrangeResult result;
    for (Folder& folder : folders) folder.parts = createParts(folder.files, result.unreadable);

    store.commit([&](domain::v1::Workspace& ws)
        {
            const auto [project, original] = findBuildPlate(ws, buildPlateId);
            if (!original)
            {
                printf("[WorkspaceService] addPartsByFolder: no build plate %s\n", buildPlateId.c_str());
                return;
            }
            bool useOriginal = project->buildPlates.size() == 1 && original->modelInstances.empty();

            for (Folder& folder : folders)
            {
                if (folder.parts.empty()) continue;

                const std::string name = folderPlateName(*project, folder.path);
                const std::string label = folder.path.u8string();
                domain::v1::BuildPlate* plate = original;
                if (useOriginal)
                {
                    plate->name = name;
                    plate->label = label;
                    plate->visible = true;
                    useOriginal = false;
                }
                else
                {
                    plate = &addPlateLike(*original, *project, name, label);
                }

                plate->modelInstances = std::move(folder.parts);
                ports::ArrangeResult arranged = arrangeBuildPlate(*project, *plate, m_cache, Overflow::OwnPlates);
                result.movedToOtherPlates += arranged.movedToOtherPlates;
                result.platesAdded += arranged.platesAdded;
                std::move(arranged.tooBig.begin(), arranged.tooBig.end(), std::back_inserter(result.tooBig));
            }
        });
    return result;
}

ports::ArrangeResult WorkspaceService::arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
{
    ports::ArrangeResult result;
    store.commit([&](domain::v1::Workspace& ws)
        {
            const auto [project, plate] = findBuildPlate(ws, buildPlateId);
            if (plate)
                result = arrangeBuildPlate(*project, *plate, m_cache);
            else
                printf("[WorkspaceService] arrange: no build plate %s\n", buildPlateId.c_str());
        });
    return result;
}

void WorkspaceService::moveComponent(domain::v1::ModelInstance& instance, int component, glm::vec2 position) const
{
    const auto model = m_cache.getModel(instance.modelHash);
    if (!model || !model->mesh || component >= static_cast<int>(model->mesh->parts.size())) return;

    // Without the distance that the components around it were moved.
    glm::vec2 offset = position - glm::vec2(instance.transform.position);
    const auto& parts = model->mesh->parts;
    for (int around = parts[component].parent; around >= 0; around = parts[around].parent)
        if (const auto moved = instance.movedParts.find(around); moved != instance.movedParts.end()) offset -= moved->second;

    constexpr float k_rounding = 0.0005f;   // mm
    if (glm::length(offset) < k_rounding) instance.movedParts.erase(component);
    else                                  instance.movedParts[component] = offset;
}

void WorkspaceService::moveParts(domain::v1::WorkspaceStore& store, const std::vector<ports::PartMove>& moves)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            for (const ports::PartMove& move : moves)
            {
                const auto [instanceId, component] = domain::v1::splitComponentId(move.instanceId);
                auto* target = findBuildPlate(ws, move.buildPlateId).plate;
                auto* source = findPlateOfPart(ws, instanceId);
                if (!target || !source) continue;

                auto& parts = source->modelInstances;
                const auto part = std::find_if(parts.begin(), parts.end(),
                    [&, id = instanceId](const auto& instance) { return instance && instance->id == id; });
                if (component >= 0)
                {
                    if (source == target) moveComponent(**part, component, move.position);
                    continue;
                }
                (*part)->transform.position.x = move.position.x;
                (*part)->transform.position.y = move.position.y;
                if (source == target) continue;

                target->modelInstances.push_back(std::move(*part));
                parts.erase(part);
            }
        });
}

void WorkspaceService::renamePart(domain::v1::WorkspaceStore& store, const std::string& instanceId, const std::string& name)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            auto* plate = findPlateOfPart(ws, instanceId);
            if (!plate) return;
            for (auto& instance : plate->modelInstances)
                if (instance && instance->id == instanceId) instance->name = name;
        });
}

void WorkspaceService::setPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId, bool visible)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            for (auto* project : ws.projects)
            {
                if (!project) continue;
                for (auto* plate : project->buildPlates)
                {
                    if (!plate) continue;
                    for (auto& instance : plate->modelInstances)
                        if (instance && instance->id == instanceId) instance->visible = visible;
                }
            }
        });
}

void WorkspaceService::setNestedPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId,
    int nestedPart, bool visible)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            auto* plate = findPlateOfPart(ws, instanceId);
            if (!plate) return;
            for (auto& instance : plate->modelInstances)
            {
                if (!instance || instance->id != instanceId) continue;
                if (visible) instance->hiddenParts.erase(nestedPart);
                else         instance->hiddenParts.insert(nestedPart);
            }
        });
}

void WorkspaceService::setPartsVisible(domain::v1::WorkspaceStore& store, const std::vector<ports::PartChoice>& parts,
    bool visible)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            for (const ports::PartChoice& part : parts)
            {
                auto* plate = findPlateOfPart(ws, part.instanceId);
                if (!plate) continue;
                for (auto& instance : plate->modelInstances)
                {
                    if (!instance || instance->id != part.instanceId) continue;
                    if (part.isWhole) instance->visible = visible;
                    for (const int nested : part.nestedParts)
                    {
                        if (visible) instance->hiddenParts.erase(nested);
                        else         instance->hiddenParts.insert(nested);
                    }
                }
            }
        });
}

void WorkspaceService::setPlateVisible(domain::v1::WorkspaceStore& store, const std::string& buildPlateId, bool visible)
{
    store.commit([&](domain::v1::Workspace& ws)
        {
            if (auto* plate = findBuildPlate(ws, buildPlateId).plate) plate->visible = visible;
        });
}

bool WorkspaceService::updateBedSize(domain::v1::WorkspaceStore& store)
{
    bool outdated = false;
    store.read([&](const domain::v1::Workspace& ws) { outdated = hasOtherPlateSize(ws, m_config); });
    if (!outdated) return false;

    store.commit([&](domain::v1::Workspace& ws) { attachBuildPlateModels(ws, m_cache, m_config); });
    return true;
}
