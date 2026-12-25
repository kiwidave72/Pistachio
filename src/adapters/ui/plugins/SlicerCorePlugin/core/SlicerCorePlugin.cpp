#include "adapters/ui/plugins/UiModuleApi.h"
#include "adapters/ui/IconsFontAwesomeRegular.h"
#include "ports/ITaskProgressReporter.h"
#include "core/FileDialog.h"
#include "adapters/rendering/ViewportController.h"
#include "ports/IViewportRendererRegistry.h"
#include "ports/EventSubscriptions.h"

#include "EditableSceneGLRender.h"
#include "EditableSceneLayout.h"
#include "MultiPlateSceneGLRender.h"
#include "MultiPlateSceneLayout.h"

#include "core/Application.h"
#include "ports/IConfigPort.h"
#include "adapters/ui/ContributionRegistry.h"
#include "ports/Contributions.h"
#include "NavigationManager.h"
#include "RecentWorkspaces.h"
#include "StartupSplash.h"

#include "adapters/ui/ImGuiHost.h"
#include "core/TaskRunner.h"
#include "core/GuidUtils.h"

#include "adapters/loaders/StepFileLoader.h"

#include <imgui.h>
#include <cstdio>

#include "FolderScanner.h"
#include "Project.h"
#include "StlPreviewRenderer.h"
#include "BuildPLateRenderer.h"

#include <filesystem>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include <algorithm>
#include "clipper2/clipper.h" 
#include "core/commands/ICommand.h"
#include "ModelInstanceFactory.h"
#include "domain/ModelCache.h"

#include "adapters/loaders/StlLoaderAdapter.h"
#include "CachedFolderScanner.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

using namespace Clipper2Lib;
using namespace adapters::scanning;
using namespace core::commands;



class SceneController {

public:
    SceneController();
    ~SceneController();


    void changeToMultiBuildPlateView(slicer::BuildPlateRenderer* buildPlateRender);

    void changeToSingleBuildPlateView(slicer::BuildPlateRenderer* buildPlateRender);

    void selectBuildPlate(domain::v1::Project* project, domain::v1::BuildPlate* selectBuildPlate);

    void UnselectedBuildPlates(domain::v1::Project* project);




private:

};


void SceneController::changeToSingleBuildPlateView(slicer::BuildPlateRenderer* buildPlateRender) {

    //buildPlateRender->getSceneLayout().createSingleLayout(true);

    //update the scenbounds - zooming??
    // 
    //move the camera to be inline with the build plate??c


}
class SnapshotCommand final : public ICommand
{
public:
    SnapshotCommand(domain::v1::WorkspaceStore& store,
        std::string name,
        std::function<void()> action)
        : m_store(store)
        , m_name(std::move(name))
        , m_action(std::move(action))
    {
    }

    const char* Name() const override { return m_name.c_str(); }

    void Do() override
    {
        if (!m_hasRun)
        {
            m_store.read([&](const domain::v1::Workspace& ws) { m_before = nlohmann::json(ws); });
            m_action();   // zero-arg — action already captured store/whatever it needs
            m_store.read([&](const domain::v1::Workspace& ws) { m_after = nlohmann::json(ws); });
            m_hasRun = true;
        }
        else
        {
            m_store.commit([this](domain::v1::Workspace& ws) { m_after.get_to(ws); });
        }
    }

    void Undo() override
    {
        m_store.commit([this](domain::v1::Workspace& ws) { m_before.get_to(ws); });
    }

private:
    domain::v1::WorkspaceStore& m_store;
    std::string m_name;
    std::function<void()> m_action;
    nlohmann::json m_before;
    nlohmann::json m_after;
    bool m_hasRun = false;
};

class TestCommand final : public ICommand {
public:
    TestCommand(domain::v1::Workspace* workspace)
    {
    }

    const char* Name() const override { return "Test"; }

    void Do() override
    {
    }

    void Undo() override
    {
    }

};



class IWorkspaceService
{

public:
    virtual  ~IWorkspaceService() = default;

    virtual  bool loadWorkspace(std::string path, std::string fileName) = 0;
    virtual  void saveWorkspace(std::string path, std::string fileName) = 0;


};

class WorkspaceService final : public IWorkspaceService {
private:
    domain::DataContext& m_dataContext;
    ModelCache& m_cache;
    TaskRunner* m_taskRunner;
    domain::v1::WorkspaceStore* m_workspaceStore;
public:
    WorkspaceService(domain::DataContext& dataContext, domain::v1::WorkspaceStore& workspaceStore, ModelCache& cache, TaskRunner* taskRunner);
    ~WorkspaceService();
    bool loadWorkspace(std::string path, std::string fileName) override;
    void saveWorkspace(std::string path, std::string fileName) override;



};

WorkspaceService::WorkspaceService(domain::DataContext& dataContext, domain::v1::WorkspaceStore& workspaceStore, ModelCache& cache, TaskRunner* taskRunner)
    : m_dataContext(dataContext), m_cache(cache)
{
    m_workspaceStore = &workspaceStore;
}
WorkspaceService::~WorkspaceService()
{
}

// The plate mesh is never serialized, so every freshly deserialized workspace
// (Load, but also Undo/Redo, which restore a JSON snapshot) needs it attached
// again before a plate can be arranged or drawn.
static void attachBuildPlateModels(const domain::v1::Workspace& ws, ModelCache& cache)
{
    // Relative to the working directory, like the icon fonts.
    const std::string path = "Assets/STL/BuildPlate.stl";

    std::shared_ptr<domain::v1::Model> plateModel;

    for (auto* project : ws.projects)
    {
        if (!project) continue;

        for (auto* buildPlate : project->buildPlates)
        {
            if (!buildPlate) continue;
            if (buildPlate->buildPlateModel && buildPlate->buildPlateModel->mesh) continue;

            if (!plateModel)
            {
                StlLoaderAdapter loader(cache);
                if (!loader.load(path))
                {
                    printf("[SlicerCore] could not load build plate mesh: %s\n", path.c_str());
                    return;
                }

                plateModel = domain::v1::createModel();
                plateModel->mesh = loader.getMesh();
                plateModel->Id = FolderScanner().scanFile(path).file.fileHash;
            }

            buildPlate->buildPlateModel = plateModel;
        }
    }
}

bool WorkspaceService::loadWorkspace(std::string path, std::string fileName) {
    const std::string fullPath = path + "\\" + fileName;

    std::ifstream file(fullPath);
    if (!file)
    {
        printf("[WorkspaceService] loadWorkspace: could not open %s\n", fullPath.c_str());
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
        printf("[WorkspaceService] loadWorkspace: failed to parse %s: %s\n",
            fullPath.c_str(), e.what());
        return false;
    }

    const bool hasProject = std::any_of(loaded.projects.begin(), loaded.projects.end(),
        [](const domain::v1::Project* p) { return p != nullptr; });
    if (!hasProject)
    {
        printf("[WorkspaceService] loadWorkspace: no projects in %s, is it a workspace file?\n",
            fullPath.c_str());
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
        }
    }

    // The previous projects end up in `loaded` and are freed with it.
    m_workspaceStore->commit([&](domain::v1::Workspace& ws)
        {
            std::swap(ws.projects, loaded.projects);
            std::swap(ws.repositories, loaded.repositories);
        });

    printf("[WorkspaceService] loaded %s (%d part(s) skipped)\n", fullPath.c_str(), missing);
    return true;
}
void WorkspaceService::saveWorkspace(std::string path, std::string fileName) {

}

class ISlicerService
{

public:
    virtual  ~ISlicerService() = default;



};

class SlicerService final : public ISlicerService {

private:
    domain::DataContext& m_dataContext;
    ModelCache& m_cache;
    TaskRunner* m_taskRunner;
    domain::v1::WorkspaceStore* m_workspaceStore;

public:
    SlicerService(domain::DataContext& dataContext, domain::v1::WorkspaceStore& workspaceStore, ModelCache& cache, TaskRunner* taskRunner);
    ~SlicerService();

    void loadWorkspace();
    void addModel(domain::v1::BuildPlate* selectedBuildPlate, const void* data, size_t size);
    void arrangeBuildPlate(domain::v1::BuildPlate* selectedBuildPlate);

    bool saveWorkspaceToFile(const std::string& filePath);

};

SlicerService::SlicerService(domain::DataContext& dataContext, domain::v1::WorkspaceStore& workspaceStore, ModelCache& cache, TaskRunner* taskRunner)
    : m_dataContext(dataContext), m_cache(cache)
{
    m_workspaceStore = &workspaceStore;

}
SlicerService::~SlicerService() {

}

// Helper to convert millimeter floats to Clipper's integer scaling system (6 decimals precision)
const float SCALE_FACTOR = 1000000.0f;
inline Point64 ToPoint64(float x, float z) {
    return Point64(static_cast<int64_t>(x * SCALE_FACTOR), static_cast<int64_t>(z * SCALE_FACTOR));
}
inline glm::vec2 FromPoint64(const Point64& pt) {
    return glm::vec2(static_cast<float>(pt.x) / SCALE_FACTOR, static_cast<float>(pt.y) / SCALE_FACTOR);
}

Paths64 GetModel2DPath(domain::v1::Model* model, float rotationY) {
    // 0,0,0 is the center. Width is X, Depth is Y.
    float halfW = (model->mesh->bounds.max.x - model->mesh->bounds.min.x) * 0.5f;
    float halfD = (model->mesh->bounds.max.y - model->mesh->bounds.min.y) * 0.5f; // Depth on Y

    // Define 4 corners relative to the model's central origin (0,0)
    glm::vec2 corners[4] = {
        {-halfW, -halfD}, {halfW, -halfD}, {halfW, halfD}, {-halfW, halfD}
    };

    float rad = glm::radians(rotationY);
    float cosR = std::cos(rad);
    float sinR = std::sin(rad);

    Path64 path;
    for (int i = 0; i < 4; ++i) {
        float rotX = corners[i].x * cosR - corners[i].y * sinR;
        float rotY = corners[i].x * sinR + corners[i].y * cosR; // Rotating X and Y
        path.push_back(ToPoint64(rotX, rotY));
    }

    Paths64 result;
    result.push_back(path);
    return result;
}

void SlicerService::arrangeBuildPlate(domain::v1::BuildPlate* selectedBuildPlate) {

    auto startTime = std::chrono::high_resolution_clock::now();

    if (!selectedBuildPlate || !selectedBuildPlate->buildPlateModel || !selectedBuildPlate->buildPlateModel->mesh) {
        std::cout << "[ARRANGE] Error: Selected BuildPlate or its bounds are null.\n";
        return;
    }

    auto bpBounds = selectedBuildPlate->buildPlateModel->mesh->bounds;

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
    std::sort(selectedBuildPlate->modelInstances.begin(), selectedBuildPlate->modelInstances.end(),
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
    placedRects.reserve(selectedBuildPlate->modelInstances.size());

    float padding = 10.0f; // 2mm safety gap
    int placedCount = 0;
    int failedCount = 0;
    long long totalPositionsTested = 0;

    for (auto& instance : selectedBuildPlate->modelInstances) {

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
            instance->transform.position.z = 0.0f;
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
            instance->transform.position.z = 0.0f;

            std::cout << "[ARRANGE] FAILED to place \"" << instance->name << "\""
                << " | positionsTested=" << positionsTested << " | time=" << modelMs << " ms\n";
        }
    }

    auto endTime = std::chrono::high_resolution_clock::now();
    double totalMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();

    std::cout << "[ARRANGE] Done in " << totalMs << " ms | placed=" << placedCount << " failed=" << failedCount
        << " | totalPositionsTested=" << totalPositionsTested << "\n";
}
bool SlicerService::saveWorkspaceToFile(const std::string& filePath) {
    try {
        const std::filesystem::path parent = std::filesystem::path(filePath).parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent);

        std::ofstream file(filePath);
        if (!file.is_open()) {
            std::cerr << "Error: Could not open file for writing: " << filePath << std::endl;
            return false;
        }

        // Implicitly converts context to json, then pretty-prints with 4-space indentation
        m_workspaceStore->read([&](const domain::v1::Workspace& ws)
            {
                nlohmann::json j = ws;
                file << j.dump(4);
            });

        file.close();
        if (!file) {
            std::cerr << "Error: Could not write file: " << filePath << std::endl;
            return false;
        }

        printf("[SlicerCore] saved workspace to %s\n", filePath.c_str());
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Exception during save: " << e.what() << std::endl;
        return false;
    }
}


void SlicerService::addModel(domain::v1::BuildPlate* selectedBuildPlate, const void* data, size_t size) {


    /*m_taskRunner->group("Import Folders")
        .sequential()
        .stopOnFailure(true)
        .showSubSteps(true)
        .step("Scanning files..", [this, selectedBuildPlate, data, size](auto prog )
        {*/
    std::string raw((const char*)data, size);
    std::istringstream pathString(raw);
    std::string path;
    FolderScanner folderScanner;
    while (std::getline(pathString, path))
    {
        if (!path.empty())
        {
            printf("[SlicerCore] dropped: %s\n", path.c_str());

            // load mesh and add to build plate
            StlLoaderAdapter loader = StlLoaderAdapter(m_cache);
            if (!loader.load(path)) {
                printf("[SlicerCore] could not load %s, skipping\n", path.c_str());
                continue;
            }

            ScanFileResult result = folderScanner.scanFile(path);
            if (!result.success) {
                printf("[SlicerCore] %s, skipping\n", result.errorMessage.c_str());
                continue;
            }

            std::shared_ptr<domain::v1::Model> m = domain::v1::createModel();
            m->mesh = loader.getMesh();
            m->Id = result.file.fileHash;
            m->fileName = result.file.filename;
            m->fileLocation = result.file.fullPath;
            m->name = result.file.name;

            m->label = path.c_str();



            m_cache.models[result.file.fileHash] = m;

            auto it = this->m_cache.assets.find(result.file.fileHash);
            if (it == m_cache.assets.end() || !it->second)
            {
                printf("[SlicerCore] %s is not in the STL library, skipping\n", path.c_str());
                continue;
            }

            domain::v1::ImportedAsset& asset = *it->second;
            ModelInstanceFactory factory;

            Mesh* mesh = loader.getMesh().get();

            std::vector<std::unique_ptr<ModelInstance>>  modelInstances = factory.createFromFileMeta(asset, mesh);

            for (auto& instance : modelInstances)
            {

                selectedBuildPlate->modelInstances.push_back(std::move(instance));
            }



        }
    }
    //})
    //.completed([this](bool ok) {
    //    //m_buildPlateRenderer.updateViewModel(m_selectedProject->buildPlates);

    //    })
    //.submit();
}



void SlicerService::loadWorkspace() {



    domain::v1::Project* project = new domain::v1::Project();

    project->Id = utils::generateGuid();

    project->name = "Test Project";
    project->label = "Test Project";

    std::string path = "Assets/STL/BuildPlate.stl";


    StlLoaderAdapter loader = StlLoaderAdapter(m_cache);
    loader.load(path);

    FolderScanner scanner = FolderScanner();

    domain::v1::BuildPlate* buildPlate = new domain::v1::BuildPlate();
    buildPlate->Id = utils::generateGuid();
    buildPlate->name = "Test build plate";
    buildPlate->label = "created from loadWorkspaces";


    std::shared_ptr<domain::v1::Model> buildPlateModel = buildPlate->buildPlateModel;
    buildPlateModel->mesh = loader.getMesh();
    buildPlateModel->Id = scanner.scanFile(path).file.fileHash.c_str();

    buildPlate->buildPlateModel = buildPlateModel;
    project->buildPlates.push_back(buildPlate);


    //m_dataContext.m_workspace->projects.push_back(project);
    m_workspaceStore->commit([&](domain::v1::Workspace& ws) {
        ws.projects.push_back(project);
        });

}

// -----------------------------------------------------------------------
// SlicerCorePlugin
// -----------------------------------------------------------------------
class SlicerCorePlugin final : public IUiModule
{
public:
    //SlicerCorePlugin(ModelCache& modelCache);
     // ~SlicerCorePlugin() override = default;


     // -----------------------------------------------------------------------
    void onLoad(UiHostServices& svc, domain::DataContext& dataContext) override
    {
        printf("[SlicerCore] onLoad\n");

        m_modelCache = svc.application->services().resolve<domain::v1::ModelCache>();
        m_workspaceStore = svc.application->services().resolve<domain::v1::WorkspaceStore>();

        m_taskreporter = svc.application->services().resolve<ports::ITaskProgressReporter>();

        //m_workspace = dataContext.m_workspace;
        /* refactor the load adapters to use the cache and OCCT from the plug-in
        adapters::StepFileLoader step;
        std::shared_ptr<domain::Model> mode = step.load("C:\\github\\StepFileExtraction\\Debug\\Node_1\\Node_1_3\\Node_1_3_1\\Node_1_3_1_1.step");
        m_app->loadFile("C:\\github\\StepFileExtraction\\Debug\\Node_1\\Node_1_3\\Node_1_3_1\\Node_1_3_1_1.step");
        */

        // FolderScanner scanner1;
        //ScanFileResult hash = scanner1.scanFile ("E:\\github\\Voron-2\\STLs\\Test_Prints\\Voron_Design_Cube_v7.stl");


        m_app = reinterpret_cast<core::Application*>(svc.app);
        m_config = reinterpret_cast<ports::IConfigPort*>(svc.config);
        m_registry = reinterpret_cast<adapters::ContributionRegistry*>(svc.registry);
        m_guiHost = reinterpret_cast<adapters::ImGuiHost*>(svc.guiHost);
        //taskRunner = reinterpret_cast<TaskRunner*>(svc.taskRunner);
        taskRunner = svc.application->services().resolve<TaskRunner>();

        m_workspaceService = new WorkspaceService(dataContext, *m_workspaceStore, *m_modelCache, taskRunner);
        m_slicerService = new SlicerService(dataContext, *m_workspaceStore, *m_modelCache, taskRunner);




        m_slicerService->loadWorkspace();
        m_eventBus = svc.application->services().resolve<ports::IEventBus>();

        // SlicerCorePlugin::onLoad(), alongside the existing initialize() call
        m_viewportRenderRegistry = svc.application->services().resolve<ports::IViewportRendererRegistry>();
        if (m_viewportRenderRegistry)
        {
            m_viewportController = std::make_unique<ViewportController>(*m_viewportRenderRegistry);

            m_subscriptions.add(*m_eventBus, "viewcontroler.setactive.toolpath_ribbon", [this](const std::string& payload) {

                m_viewportController->setActiveRenderer("toolpath_ribbon");

                });

        }




        // Folder scanned for the asset library. Editable in the splash screen,
        // the config window or pistachio.config.json. The default expects the
        // Voron-2 repo cloned next to this one.
        if (m_config)
        {
            m_config->registerNamespace(ports::NamespaceInfo(k_libraryNs, "slicer", "STL Library"));
            m_config->registerSetting(ports::SettingInfo(
                k_libraryNs, k_libraryKey, "STL Folder",
                "Folder scanned for STL files at startup (restart to apply, or scan it from the splash screen)",
                "Library", ports::SettingType::String, k_defaultLibraryFolder, "", false));

            m_recentWorkspaces.fromJson(m_config->get(k_recentNs, k_recentKey));
        }

        startLibraryScan(libraryFolder());
        m_splash.open(libraryFolder());

        // need a better way to set these.
        m_navigation = new NavigationManager();
        //m_navigation->setProject(m_workspace->projects[0]->Id);
        //m_navigation->setBuildPlate(m_workspace->projects[0]->buildPlates[0]->Id);

        //auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
        //auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);




        m_preview = slicer::StlPreviewRenderer();

        m_cmdHistory.OnHistoryChanged = [this]()
            {
                // Fires after every Execute/Undo/Redo. Each of those can replace
                // the plates the scenes hold raw pointers to.
                refreshScenes();
            };

        //if (buildPlate)
        //    m_slicerService->arrangeBuildPlate(buildPlate);

        //m_buildPlateRenderer = std::make_unique<slicer::BuildPlateRenderer>();

        //printf("[SlicerCore] about to call initialize, project=%p, buildPlates.size()=%zu\n",
        //    (void*)m_selectedProject, m_selectedProject ? m_selectedProject->buildPlates.size() : 0);

        //m_buildPlateRenderer->initialize(*m_workspaceStore, project, *m_modelCache, *m_navigation);
       // printf("[SlicerCore] initialize() returned\n");

        if (m_registry)
        {



            // File > Recent Files
            m_registry->contributeMenu(k_pluginId, "File", 100)->addSubMenu(
                "recent_workspaces", "Recent Files", 10,
                [this](ports::MenuContribution& menu) { populateRecentMenu(menu); },
                nullptr,
                [this]() {
                    // Not scenesReady(): that logs, and this runs every frame.
                    return m_editableScene && m_multiPlateScene && !m_recentWorkspaces.paths().empty();
                });

            // Help > Splash Screen
            m_registry->contributeMenu(k_pluginId, "Help", 900)->addItem(
                "splash_screen", "Splash Screen", 10,
                [this]() { m_splash.open(libraryFolder()); });

            // add menu items
            m_menuContrib = m_registry->contributeMenu(k_pluginId, "Slicer", 300);
            m_menuContrib->addItem(
                "slice_now", "Slice Now", 10,
                [this]() { m_sliceRequested = true; },
                "Ctrl+Shift+S");
            m_menuContrib->addSeparator(90);
            //m_menuContrib->addToggle(
            //    "slicer_panel_open", "Show Slicer Panel", 100, &m_panelOpen);

            // add ribbon items
            m_ribbonContrib = m_registry->contributeRibbon(k_pluginId, "Slicer", 300);


            m_ribbonContrib->addButton("toggle_viewport", "Toggle View", "", 60, [this]() {
                // Single/multi build-plate toggle -- animated via
                // ViewportController::animateTo() so the camera eases
                // between views instead of cutting, and via
                // MultiPlateSceneLayout::animateGhostOutExcept()/
                // animateGhostAllTo() so the multi-plate scene itself
                // fades out/in rather than popping (see
                // beginSwitchToEditable()/beginSwitchToMultiPlate() above).
                if (!m_viewportController || !m_editableScene || !m_multiPlateScene) return;

                if (m_viewportController->activeId() == "multi_plate_scene")
                    beginSwitchToEditable(nullptr);
                else
                    beginSwitchToMultiPlate();
                });

            // Diagnostic only -- see the long comment on CameraState::
            // axisMode in ports/I3DViewportGLRender.h. Cycles the camera
            // basis through a few candidate up/right conventions -- affects
            // every registered renderer at once (editable scene, debug
            // visualiser), since they all share one CameraState instance
            // via m_viewportController. Mode 0 ("Default") is the
            // confirmed-correct convention already baked in, so this is
            // purely for exploring/confirming further, not a hidden
            // regression risk.
            /*m_ribbonContrib->addCustom("cam_axis_mode", 62, [this]() {
                if (!m_viewportController) return;

                char label[64];
                snprintf(label, sizeof(label), "Cam Axis: %s", m_viewportController->cameraAxisModeName());
                if (ImGui::Button(label))
                {
                    m_viewportController->cycleCameraAxisMode();
                }
                });*/

            m_ribbonContrib->addButton("slice_now", "Slice", ICON_FA_CUBES, 10, [this]() {

                // now update the UI.
                auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
                auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);

                if (!buildPlate) return;

                printf("[SlicerCore] publishing run.pipeline for plate %s\n", buildPlate->Id.c_str());
                m_eventBus->publish("run.pipeline", buildPlate->Id);

                });
            m_ribbonContrib->addButton("project_panel", "Parts", "", 95, [this]() { m_projectPanelOpen = !m_projectPanelOpen; });
            m_ribbonContrib->addSeparator(20);
            /* m_ribbonContrib->addButton("refresh_view", "Refresh", "", 20, [this, project]() {
                 this->m_buildPlateRenderer->updateViewModel(project->buildPlates);  });*/

            m_ribbonContrib->addButton("arrange_build_plate", "Arrange", ICON_FA_TH, 20, [this]() {

                arrangeActivePlate();
                refreshScenes();
                });
            m_ribbonContrib->addSeparator(30);

            // Load Workspace
           /* m_ribbonContrib->addButton("load_workspace", "Load", ICON_FA_FOLDER_OPEN, 30, [this]() {
                auto cmd = std::make_unique<SnapshotCommand>(
                    *m_workspaceStore, "Load Worspace",
                    [this]() {

                        m_workspaceService->loadWorkspace("c:\\temp\\", "workspace.json");

                        auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
                        auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);

                        m_slicerService->arrangeBuildPlate(buildPlate);
                        m_editableScene->sceneLayout().setActiveBuildPlate(buildPlate, *m_modelCache);

                    });
                m_cmdHistory.Execute(std::move(cmd));

                });*/

            m_ribbonContrib->addButton("load_workspace", "Load", ICON_FA_FOLDER_OPEN, 30, [this]() {
                openWorkspaceDialog();
                });

            m_ribbonContrib->addButton("saveWorkspace", "Save", ICON_FA_FILE, 30, [this]() {
                m_slicerService->saveWorkspaceToFile("c:\\temp\\workspace.json");
                });
            m_ribbonContrib->addSeparator(40);

            // undo / redo
            auto undoRedoContrib = m_registry->contributeRibbon(k_pluginId, "UndoRedo", 400);
            undoRedoContrib->addButton("undo", "Undo", ICON_FA_UNDO, 40, [this]() { m_cmdHistory.Undo(); });
            undoRedoContrib->addButton("redo", "Redo", ICON_FA_REDO, 40, [this]() { m_cmdHistory.Redo(); });

            // Single / Multi
           /* auto sceneLayoutContrib = m_registry->contributeRibbon(k_pluginId, "UndoRedo", 400);
            sceneLayoutContrib->addButton("changeToSingle", "Single", "", 40, [this]() {  m_buildPlateRenderer->getSceneLayout().selectPlate(0); });
            sceneLayoutContrib->addButton("changeToMulti", "Multi", "", 40, [this]() { m_buildPlateRenderer->getSceneLayout().selectPlate(-1); });*/


            auto partContrib = m_registry->contributeRibbon(k_pluginId, "Part", 400);
            // delete Part
            /*partContrib->addButton("deletePart", "Delete", "", 40, [this]() {
                auto selectedIds = m_navigation->selection().getSelectedIds();
                if (selectedIds.empty()) return;

                auto cmd = std::make_unique<SnapshotCommand>(
                    *m_workspaceStore, "Delete Instances",
                    [this, selectedIds]() {
                        auto* project = m_navigation->resolveProject(*m_workspaceStore);
                        if (!project) return;
                        auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);
                        if (!buildPlate) return;

                        m_workspaceStore->commit([&](domain::v1::Workspace&) {
                            auto& instances = buildPlate->modelInstances;
                            instances.erase(
                                std::remove_if(instances.begin(), instances.end(),
                                    [&](const std::unique_ptr<ModelInstance>& inst) {
                                        return selectedIds.count(inst->id) > 0;
                                    }),
                                instances.end());
                            });

                        m_navigation->selection().clear();
                        m_buildPlateRenderer->updateViewModel(project->buildPlates);
                    });
                m_cmdHistory.Execute(std::move(cmd));
                });*/


                //auto plateContrib = m_registry->contributeRibbon(k_pluginId, "Plate", 400);
                //plateContrib->addButton("addPlate", "Add", "", 60, [this]() {

                //    // Add plate
                //    auto addCmd = std::make_unique<SnapshotCommand>(
                //        *m_workspaceStore, "Add Build Plate",
                //        [this]() {
                //            auto* project = m_navigation->resolveProject(*m_workspaceStore);
                //            if (!project) return;

                //            auto* plate = new domain::v1::BuildPlate();
                //            plate->Id = utils::generateGuid();
                //            plate->name = "Build Plate " + std::to_string(project->buildPlates.size() + 1);
                //            // TODO: populate plate->buildPlateModel same way SlicerService::loadWorkspace() does
                //            std::shared_ptr<domain::v1::Model> buildPlateModel = plate->buildPlateModel;
                //            FolderScanner scanner;

                //            std::string path = "C:\\github\\Pistachio-config\\Assets\\STL\\BuildPlate.stl";

                //            StlLoaderAdapter loader = StlLoaderAdapter(*m_modelCache);
                //            loader.load(path);

                //            buildPlateModel->mesh = loader.getMesh();

                //            buildPlateModel->Id = scanner.scanFile(path).file.fileHash.c_str();

                //            plate->buildPlateModel = buildPlateModel;
                //            project->buildPlates.push_back(plate);
                //            m_navigation->setProject(project->Id);   // keep context consistent
                //            m_navigation->setBuildPlate(plate->Id);  // select the new plate immediately
                //        });
                //    m_cmdHistory.Execute(std::move(addCmd));


                //    });


                // add dragdrop target
            m_dragDropContrib = m_registry->contributeDragDrop(
                k_pluginId, "ASSET_PATHS", 100);

            m_dragDropContrib->onDrop = [this](const void* data, size_t size)
                {
                    if (!data || size == 0 || !scenesReady()) return;

                    auto cmd = std::make_unique<SnapshotCommand>(
                        *m_workspaceStore, "Drop Models",
                        [this, data, size]() {

                            auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
                            auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);

                            if (!buildPlate) return;

                            // Scenes are refreshed by OnHistoryChanged.
                            m_slicerService->addModel(buildPlate, data, size);
                            m_slicerService->arrangeBuildPlate(buildPlate);
                            m_slicerService->saveWorkspaceToFile("c:\\temp\\workspace.json");

                        });
                    m_cmdHistory.Execute(std::move(cmd));
                };

            m_dragDropContrib->onHoverRender = [this]()
                {
                    // Optional — draw a highlight overlay while dragging over
                   /* ImVec2 min = ImGui::GetItemRectMin();
                    ImVec2 max = ImGui::GetItemRectMax();
                    ImGui::GetForegroundDrawList()->AddRect(
                        min, max, IM_COL32(100, 200, 255, 200), 4.0f, 0, 2.0f);*/
                };
        }

        m_viewportController->setActiveRenderer("editable_scene");

        printf("[SlicerCore] onLoad done\n");
    }

    // -----------------------------------------------------------------------
    void onUnload(UiHostServices& svc, domain::DataContext& dataContext) override
    {
        printf("[SlicerCore] onUnload\n");
        m_subscriptions.clear();

        auto* registry = reinterpret_cast<adapters::ContributionRegistry*>(svc.registry);
        if (registry)
            registry->removeAllContributions(k_pluginId);


        m_dragDropContrib = nullptr;
        m_menuContrib = nullptr;
        m_ribbonContrib = nullptr;
        m_registry = nullptr;
        m_app = nullptr;
        m_config = nullptr;
        m_selectedAssetId = -1;
        m_preview.clear();


    }

    // -----------------------------------------------------------------------
    void render(UiHostServices&, domain::DataContext& dataContext) override
    {
        auto renderStart = std::chrono::high_resolution_clock::now();

        if (m_sliceRequested)
        {
            // TODO: trigger slice
            m_sliceRequested = false;
        }

        if (m_guiHost->m_initialized && m_filesLoaded == false) {

            m_filesLoaded = true;
            //taskRunner->group("Import Folders")
            //    .sequential()
            //    .stopOnFailure(true)
            //    .showSubSteps(true)
            //    .step("Scanning files..",[this](auto prog) {

            //            prog->setMessage("Waiting...");
            //            std::this_thread::sleep_for(std::chrono::milliseconds(1000));

            //            // Scan and build project
            //            FolderScanner  scanner;
            //            ScanOptions    opts;
            //            opts.recursive = true;
            //            opts.includeHidden = false;
            //            opts.maxDepth = 10;

            //            prog->setMessage("Scanning...");

            //            opts.onProgress = [](const std::string& path, int found) -> bool {
            //                printf("Scanning: %s  (%d found)\n", path.c_str(), found);
            //                return true;
            //                };

            //            

            //        })
            //     
            //    .submit();

        }
        //taskRunner-> renderUI();

        if (m_taskreporter) m_taskreporter->display();

        auto afterTaskRunner = std::chrono::high_resolution_clock::now();

        renderSlicerPanel();
        auto afterSlicer = std::chrono::high_resolution_clock::now();

        renderBuildPlatePanel();

        // Top-level, not nested inside renderBuildPlatePanel()'s child
        // window -- the cycler overlay needs to float centered over the
        // whole app viewport, not be clipped to the Build Plate panel's
        // bounds.
        if (!m_splash.isOpen()) updatePlateCycler();

        renderSplash();

        auto renderEnd = std::chrono::high_resolution_clock::now();
        static int fc = 0;
        if (++fc % 30 == 0)
        {
            auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
            printf("[perf] TOTAL=%.2fms | taskRunnerUI=%.2fms | slicerPanel=%.2fms | buildPlatePanel=%.2fms\n",
                ms(renderStart, renderEnd), ms(renderStart, afterTaskRunner), ms(afterTaskRunner, afterSlicer), ms(afterSlicer, renderEnd));
        }

    }

private:
    static constexpr const char* k_pluginId = "pistachio.slicer_core";

    // Where the recent list lives in pistachio.config.json. Not registered as
    // a setting, since the config window has no editor for lists.
    static constexpr const char* k_recentNs = "slicer.workspace";
    static constexpr const char* k_recentKey = "recentFiles";
    RecentWorkspaces m_recentWorkspaces;

    static constexpr const char* k_libraryNs = "slicer.library";
    static constexpr const char* k_libraryKey = "folder";
    static constexpr const char* k_defaultLibraryFolder = "../Voron-2/STLs";

    // Library scan state, only touched on the UI thread.
    bool        m_libraryScanning = false;
    bool        m_libraryFailed = false;
    std::string m_libraryStatus;

    StartupSplash m_splash;

    core::commands::CommandHistory m_cmdHistory;

    SlicerService* m_slicerService = nullptr;
    WorkspaceService* m_workspaceService = nullptr;
    std::unique_ptr<ViewportController> m_viewportController;
    ports::IViewportRendererRegistry* m_viewportRenderRegistry;


    ports::IEventBus* m_eventBus = nullptr;
    ports::EventSubscriptions m_subscriptions;


    core::Application* m_app = nullptr;
    ports::IConfigPort* m_config = nullptr;
    adapters::ContributionRegistry* m_registry = nullptr;
    adapters::ImGuiHost* m_guiHost = nullptr;
    ports::MenuContribution* m_menuContrib = nullptr;
    ports::RibbonContribution* m_ribbonContrib = nullptr;
    ports::DragDropContribution* m_dragDropContrib = nullptr;

    //std::unique_ptr<domain::v1::Project> m_project;


    domain::v1::Workspace* m_workspace;
    domain::v1::WorkspaceStore* m_workspaceStore = nullptr;

    NavigationManager* m_navigation;

    TaskRunner* taskRunner;
    ModelCache* m_modelCache; // the 3d mesh of the stls that have been loaded
    ports::ITaskProgressReporter* m_taskreporter = nullptr;

    int   m_selectedAssetId = -1;

    std::unordered_set<std::string> s_selected;

    int   m_selectedPlateId = -1;
    bool  m_panelOpen = true;
    bool  m_sliceRequested = false;

    bool m_filesLoaded = false;
    std::shared_ptr<domain::v1::Project> m_scannedProject;

    float m_treeHeight = 800.0f;
    float m_previewHeight = 180.0f;
    slicer::StlPreviewRenderer m_preview;

    std::unique_ptr<slicer::BuildPlateRenderer> m_buildPlateRenderer;

    std::unique_ptr<EditableSceneGLRender> m_editableScene;
    std::unique_ptr<MultiPlateSceneGLRender> m_multiPlateScene;

    // True while multi_plate_scene is fading itself out ahead of an
    // impending swap to editable_scene -- see beginSwitchToEditable() and
    // the check at the top of renderBuildPlate(). multi_plate_scene must
    // stay the active renderer for the ghost fade to actually be visible
    // (it's the one drawing itself translucent), so the renderer swap is
    // deferred until the fade completes rather than happening immediately.
    bool m_pendingSwitchToEditable = false;

    // Ctrl+Q-style plate cycler state (editable_scene only). See
    // updatePlateCycler().
    bool m_plateCyclerActive = false;
    int m_plateCyclerIndex = -1;

    // Last-known main-viewport aspect ratio, refreshed every frame in
    // renderBuildPlate() -- needed by beginSwitchToMultiPlate() when
    // called from the toggle-view ribbon button, which (unlike the
    // double-click handler) runs outside renderBuildPlate()'s per-frame
    // scope and has no w/h of its own to compute aspect from.
    float m_lastViewportAspect = 16.0f / 9.0f;

    // Set on every frame the camera is mid-animateTo(); used to detect
    // the exact frame a transition settles, so we can log what the
    // camera actually ended up at -- confirms whether the transition
    // truly converges to what animateTo() was given, or something else
    // changes it afterward.
    bool m_wasCameraAnimating = false;

    // Main-viewport camera drag state. "Armed" means the button-down that
    // started the drag wasn't on top of a model part, decided once at
    // click time and held for the duration of that drag (re-testing every
    // frame would let a rotate flip into un-armed mid-drag if the cursor
    // happened to cross a part).
    bool m_vpOrbiting = false;
    bool m_vpOrbitArmed = false;
    bool m_vpPanning = false;

    // Accumulated |dx|+|dy| since the gizmo's own InvisibleButton was
    // last pressed -- see renderGizmoOverlay(). Distinguishes "clicked
    // the gizmo" (snap to face) from "dragged the gizmo" (orbit), since
    // both start as the same mouse-down on the same widget.
    float m_gizmoDragDistance = 0.0f;

    // -----------------------------------------------------------------------
    // Main panel
    // -----------------------------------------------------------------------
    // Plates, parts and the STL library (the source for dragging parts onto a
    // plate). Off by default; toggled from the ribbon.
    bool m_projectPanelOpen = false;

    void renderSlicerPanel()
    {
        if (!m_projectPanelOpen) return;

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse;

        ImGui::SetNextWindowSize(ImVec2(360, 700), ImGuiCond_FirstUseEver);

        if (!ImGui::Begin("Slicer", &m_projectPanelOpen, flags))
        {
            ImGui::End();
            return;
        }

        if (ImGui::Button("Slice Now"))
            m_sliceRequested = true;

        ImGui::Separator();
        ImGui::Spacing();

        renderSplitView();

        ImGui::End();
    }

    void renderBuildPlatePanel()
    {
        if (!m_panelOpen) return;

        ImGui::SetNextWindowSize(ImVec2(360, 700), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Build Plate", &m_panelOpen))
        {
            ImGui::End();
            return;
        }

        // render the 3d view from here.
        //m_buildPlateRenderer()
        //ImGui::BeginChild("##slicer_build", ImVec2(0, m_previewHeight), false);
        renderBuildPlate();
        //ImGui::EndChild();
        ImGui::End();
    }

    // -----------------------------------------------------------------------
    // Split view: tree top, properties bottom
    // -----------------------------------------------------------------------
    void renderSplitView()
    {
        const float splitterH = 6.0f;
        const float minTree = 60.0f;
        const float minProps = 60.0f;
        const float minPreview = 60.0f;
        const float avail = ImGui::GetContentRegionAvail().y;

        // Clamp tree height
        m_treeHeight = ImClamp(m_treeHeight, minTree, avail - minProps - minPreview - splitterH * 2);
        // Clamp preview height
        m_previewHeight = ImClamp(m_previewHeight, minPreview, avail - m_treeHeight - minProps - splitterH * 2);




        // ---- Tree ----
        ImGui::BeginChild("##slicer_tree", ImVec2(0, m_treeHeight), true,
            ImGuiWindowFlags_HorizontalScrollbar);

        //// Forward mouse wheel to this child when hovered
        //if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0f)
        //{
        //    ImGui::SetScrollY(ImGui::GetScrollY() -
        //        ImGui::GetIO().MouseWheel * ImGui::GetTextLineHeight() * 3.0f);
        //}
        // Nuclear scroll fix — capture wheel before anything else consumes it
        ImGuiContext& g = *GImGui;
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            float wheel = g.IO.MouseWheel;
            if (wheel != 0.0f)
            {
                ImGuiWindow* window = ImGui::GetCurrentWindow();
                window->Scroll.y -= wheel * window->CalcFontSize() * 3.0f;
                window->Scroll.y = ImClamp(window->Scroll.y, 0.0f, window->ScrollMax.y);
            }
        }


        //m_meshCache.assets.clear();
        renderTree();
        ImGui::EndChild();

        // ---- Splitter: tree / properties ----
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.08f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.15f));
        ImGui::Button("##split1", ImVec2(-1, splitterH));
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemActive())
        {
            float delta = ImGui::GetIO().MouseDelta.y;
            float newTop = m_treeHeight + delta;
            if (newTop >= minTree && (avail - newTop - m_previewHeight - splitterH * 2) >= minProps)
                m_treeHeight = newTop;
        }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

        // ---- Properties ----
        float propsHeight = avail - m_treeHeight - m_previewHeight - splitterH * 2;
        propsHeight = std::max(propsHeight, minProps);
        ImGui::BeginChild("##slicer_props", ImVec2(0, propsHeight), true);
        //// Forward mouse wheel to this child when hovered
        //if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0f)
        //{
        //    ImGui::SetScrollY(ImGui::GetScrollY() -
        //        ImGui::GetIO().MouseWheel * ImGui::GetTextLineHeight() * 3.0f);
        //}
        renderProperties();
        ImGui::EndChild();

        // ---- Splitter: properties / preview ----
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.08f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.15f));
        ImGui::Button("##split2", ImVec2(-1, splitterH));
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemActive())
        {
            float delta = ImGui::GetIO().MouseDelta.y;
            float newPreview = m_previewHeight - delta;
            if (newPreview >= minPreview && (avail - m_treeHeight - newPreview - splitterH * 2) >= minProps)
                m_previewHeight = newPreview;
        }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

        // ---- Preview ----
        ImGui::BeginChild("##slicer_preview", ImVec2(0, m_previewHeight), false);
        //// Forward mouse wheel to this child when hovered
        //if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0f)
        //{
        //    ImGui::SetScrollY(ImGui::GetScrollY() -
        //        ImGui::GetIO().MouseWheel * ImGui::GetTextLineHeight() * 3.0f);
        //}
        renderPreview();
        ImGui::EndChild();

    }

    // -----------------------------------------------------------------------
    // Tree
    // -----------------------------------------------------------------------
    void renderTree()
    {
        if (!m_workspaceStore)
        {
            ImGui::TextDisabled("No workspace store available.");
            return;
        }

        domain::v1::Project* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);

        if (!project)
        {
            ImGui::TextDisabled("No project loaded.");
            return;
        }
        ImGuiTreeNodeFlags rootFlags =
            ImGuiTreeNodeFlags_DefaultOpen |
            ImGuiTreeNodeFlags_SpanAvailWidth;

        const std::string& projName = project->name.empty()
            ? "Project" : project->name;

        bool rootOpen = ImGui::TreeNodeEx("##proj_root", rootFlags);
        ImGui::SameLine();
        ImGui::TextUnformatted(projName.c_str());

        if (rootOpen)
        {

            bool platesOpen = ImGui::TreeNodeEx("##Build_plates", rootFlags);
            ImGui::SameLine();
            ImGui::TextUnformatted("Build Plates");

            if (platesOpen)
            {
                for (auto& plate : project->buildPlates)
                {
                    if (plate) renderBuildPlates(plate);
                }
                ImGui::TreePop();
            }

            // The scanned STL library is separate from the workspace's own
            // project. m_scannedProject is written by the scan thread; the
            // scenes only exist once that has finished, on this thread.
            if (m_editableScene && m_scannedProject)
            {
                for (auto& folder : m_scannedProject->projectFolders)
                    renderFolder(folder);
            }

            ImGui::TreePop();
        }
    }
    void renderBuildPlates(domain::v1::BuildPlate* plate)
    {
        ImGui::PushID(plate->Id.c_str());

        const bool isCurrent = (m_navigation->currentBuildPlateId() == plate->Id);
        const std::string label = (plate->name.empty() ? std::string("Build Plate") : plate->name)
            + "  (" + std::to_string(plate->modelInstances.size()) + ")###plate";

        // renderBuildPlate() points the 3D view at whichever plate is current.
        if (ImGui::Selectable(label.c_str(), isCurrent, ImGuiSelectableFlags_SpanAllColumns))
            m_navigation->setBuildPlate(plate->Id);

        auto& selection = m_navigation->selection();

        ImGui::Indent();
        for (auto& instance : plate->modelInstances)
        {
            if (!instance) continue;

            ImGui::PushID(instance->id.c_str());
            const std::string partLabel = (instance->name.empty() ? std::string("Part") : instance->name) + "###part";
            if (ImGui::Selectable(partLabel.c_str(), selection.isSelected(instance->id)))
            {
                // Switching plates clears the selection, so do that first.
                m_navigation->setBuildPlate(plate->Id);

                if (ImGui::GetIO().KeyCtrl) selection.toggle(instance->id);
                else                        selection.select(instance->id, false);
            }
            ImGui::PopID();
        }
        ImGui::Unindent();

        ImGui::PopID();
    }
    void renderFolder(ProjectFolder& folder)
    {
        ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_DefaultOpen |
            ImGuiTreeNodeFlags_OpenOnArrow |
            ImGuiTreeNodeFlags_SpanAvailWidth;

        ImGui::PushID(folder.Id);

        bool open = ImGui::TreeNodeEx("##f", flags);
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.85f, 0.75f, 0.35f, 1.0f), "[F]");
        ImGui::SameLine();

        std::string label = folder.name;
        int total = folder.totalAssetCount();
        if (total > 0)
            label += "  (" + std::to_string(total) + ")";
        ImGui::TextUnformatted(label.c_str());

        if (open)
        {
            for (auto& asset : folder.importedAssets)
                renderAsset(*asset);

            for (auto& sub : folder.folders)
                renderFolder(sub);

            ImGui::TreePop();
        }

        ImGui::PopID();
    }

    void renderAsset(const ImportedAsset& asset)
    {
        // Register in cache so properties panel can find it by idasset.Id.Id] = &asset;

        bool selected = s_selected.count(asset.Id) > 0;

        ImGui::PushID(asset.Id.c_str());

        // Indent to align with tree node labels
        float indent = ImGui::GetTreeNodeToLabelSpacing();
        ImGui::Indent(indent);

        // Icon — coloured by accent status
        ImVec4 iconCol = asset.isAccent
            ? ImVec4(0.40f, 0.80f, 1.00f, 1.0f)
            : ImVec4(0.65f, 0.65f, 0.65f, 1.0f);
        ImGui::TextColored(iconCol, "[S]");
        ImGui::SameLine();

        // Build label
        std::string label = asset.name;
        if (asset.quantity > 1)
            label += "  x" + std::to_string(asset.quantity);
        if (asset.isAccent)
            label += "  [A]";

        // Selectable covers the full remaining width and handles click reliably
        if (ImGui::Selectable(label.c_str(), selected,
            ImGuiSelectableFlags_SpanAllColumns))
        {
            ImGuiIO& io = ImGui::GetIO();
            if (io.KeyCtrl)
            {
                // Ctrl+click — toggle this item
                if (selected)
                    s_selected.erase(asset.Id);
                else
                    s_selected.insert(asset.Id);
            }
            else if (io.KeyShift && !s_selected.empty())
            {
                // Shift+click — range select (requires knowing render order)
                // Simple version: just add this item
                s_selected.insert(asset.Id);
            }
            else
            {
                // Plain click — select only this item
                s_selected.clear();
                s_selected.insert(asset.Id);
                //m_selectedAssetId = asset.Id;

                StlLoaderAdapter loader = StlLoaderAdapter(*m_modelCache);
                if (loader.load(asset.fileLocation))
                {
                    m_preview.loadMesh(loader.getMesh());


                }
            }


        }

        ImGui::Unindent(indent);
        ImGui::PopID();

        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
        {
            // Dragging a part that isn't selected drags just that part.
            if (s_selected.count(asset.Id) == 0)
            {
                s_selected.clear();
                s_selected.insert(asset.Id);
            }

            std::vector<std::string> draggedAssetPointers;// = std::vector<std::shared_ptr<ImportedAsset>>;
            draggedAssetPointers.reserve(s_selected.size());
            std::string flattenedPayload = "";

            for (std::string selectedId : s_selected) {
                for (auto& assetItem : m_modelCache->assets) {
                    if (assetItem.first == selectedId) {
                        // Store the memory location of this specific asset instan-?ce
                        flattenedPayload = flattenedPayload + assetItem.second->fileLocation.c_str() + "\n";
                        break;
                    }
                }
            }

            size_t payloadSizeInBytes = draggedAssetPointers.size();
            ImGui::SetDragDropPayload("ASSET_PATHS", flattenedPayload.data(), flattenedPayload.size());

            if (s_selected.size() == 1) {
                ImGui::Text("Dragging: %s", flattenedPayload.c_str());
            }
            else {
                ImGui::Text("Dragging %d assets to Build Plate", (int)s_selected.size());
            }

            ImGui::EndDragDropSource();



        }
    }
    // -----------------------------------------------------------------------
    // Properties panel
    // -----------------------------------------------------------------------
    void renderProperties()
    {

        if (s_selected.size() == 0 || s_selected.size() > 1)
            //if (m_selectedAssetId < 0)
        {
            ImGui::TextDisabled("Select a file to view properties.");
            return;
        }
        if (s_selected.size() == 1)
        {
            std::string item = *s_selected.begin();

            auto it = m_modelCache->assets.find(item);
            if (it == m_modelCache->assets.end() || !it->second)
            {
                ImGui::TextDisabled("Selection no longer valid.");
                return;
            }

            domain::v1::ImportedAsset& asset = *it->second;

            sectionHeader("Asset Properties");

            // Editable name
            {
                char buf[256] = {};
                std::snprintf(buf, sizeof(buf), "%s", asset.name.c_str());
                if (ImGui::InputText("Name##n", buf, sizeof(buf)))
                    asset.name = buf;
            }

            // Quantity — writes back to asset directly
            ImGui::InputInt("Quantity##q", &asset.quantity);
            if (asset.quantity < 1) asset.quantity = 1;

            // Accent flag
            ImGui::Checkbox("Accent [A]##a", &asset.isAccent);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Read-only info
            readOnlyRow("Label", asset.label);
            readOnlyRow("File", asset.fileName);
            readOnlyRow("Location", asset.fileLocation);
            if (!asset.description.empty())
                readOnlyRow("Notes", asset.description);
        }


    }

    // -----------------------------------------------------------------------
    // Helpers
    // -----------------------------------------------------------------------
    void renderPreview()
    {
        // Use the child window's inner size — guaranteed non-zero since
        // we're inside BeginChild("##slicer_preview")
        ImVec2 avail = ImGui::GetContentRegionAvail();
        uint32_t w = (uint32_t)std::max(4.0f, avail.x);
        uint32_t h = (uint32_t)std::max(4.0f, avail.y);

        //printf("[Preview] renderPreview: w=%u h=%u loaded=%d\n",
        //    w, h, m_preview.isLoaded() ? 1 : 0);

        // Tick auto-rotation
        m_preview.paused = ImGui::IsWindowHovered();
        m_preview.tick(ImGui::GetIO().DeltaTime);

        if (m_preview.isLoaded())
        {
            m_preview.render(w, h);
            void* tex = m_preview.getTexture();
            //printf("[Preview] tex=%p\n", tex);
            if (tex)
            {
                ImGui::Image((ImTextureID)(intptr_t)tex,
                    ImVec2((float)w, (float)h),
                    ImVec2(0, 1), ImVec2(1, 0)); // flip UV Y
            }
            else
            {
                ImGui::TextColored(ImVec4(1, 0, 0, 1), "No texture.");
            }
        }
        else
        {
            ImGui::TextDisabled("Select an asset to preview.");
        }
    }
    void renderGizmoOverlay(ImVec2 viewportTopLeft, ImVec2 avail)
    {
        const uint32_t gizmoSize = 100;   // hit-test/projection area only now -- see below
        const float pad = 14.0f;
        ImVec2 gizmoScreenPos(
            viewportTopLeft.x + avail.x - gizmoSize - pad,
            viewportTopLeft.y + pad);
        ImVec2 gizmoCentre(gizmoScreenPos.x + gizmoSize * 0.5f, gizmoScreenPos.y + gizmoSize * 0.5f);

        // Still rendered (updates the gizmo's internal view/proj matrices,
        // used below by project2D()/hitTestFace()) but the old heavily
        // chamfered/shaded GL cube texture is no longer displayed --
        // replaced by a plain, hand-drawn cube below (flat pale faces,
        // axis-colored edges) projected with this same view/proj, to
        // match the reference gizmo's minimal style. It IS still a real
        // cube, just drawn via project2D() + ImDrawList instead of GL --
        // the reference frame that looked like a flat card was simply a
        // near-top-down view of one, which foreshortens a cube's other
        // faces down to thin edge-stubs.
        m_viewportController->renderGizmoAndGetTexture(gizmoSize);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto* gizmo = m_viewportController->gizmo();
        glm::vec3 camFwd = gizmo->cameraForward();

        // Face order fixed here (TOP,FRONT,RIGHT,BACK,LEFT,BTM = indices
        // 0..5) -- the edge table below refers to faces by these indices,
        // so this order can't change without updating that table too.
        struct LabelDef { glm::vec3 normal; const char* text; };
        LabelDef labels[] = {
            { { 0, 1, 0}, "TOP"  }, { { 0, 0, 1}, "FRONT"}, { { 1, 0, 0}, "RIGHT"},
            { { 0, 0,-1}, "BACK" }, { {-1, 0, 0}, "LEFT" }, { { 0,-1, 0}, "BTM"  },
        };
        bool faceVisible[6];
        for (int i = 0; i < 6; ++i) faceVisible[i] = glm::dot(labels[i].normal, camFwd) < -0.05f;

        // 8 corners of a plain (non-chamfered) unit cube in the gizmo's
        // own local space -- h picked to roughly match where the old
        // label projection (lb.normal * 0.72f) used to sit on the old
        // chamfered cube's surface.
        const float h = 0.75f;
        glm::vec3 corners3D[8] = {
            { -h,-h,-h }, {  h,-h,-h }, {  h, h,-h }, { -h, h,-h },
            { -h,-h, h }, {  h,-h, h }, {  h, h, h }, { -h, h, h },
        };
        ImVec2 c2[8];
        for (int i = 0; i < 8; ++i)
        {
            glm::vec2 p = gizmo->project2D(corners3D[i], gizmoSize, gizmoSize);
            c2[i] = ImVec2(gizmoScreenPos.x + p.x, gizmoScreenPos.y + p.y);
        }

        // Each face's 4 corner indices, in perimeter order (winding
        // doesn't matter for a filled convex quad -- only that it's a
        // valid loop around the square, not a diagonal criss-cross).
        static const int faceCornerIdx[6][4] = {
            { 3, 2, 6, 7 },   // TOP    (+Y)
            { 4, 5, 6, 7 },   // FRONT  (+Z)
            { 1, 2, 6, 5 },   // RIGHT  (+X)
            { 0, 1, 2, 3 },   // BACK   (-Z)
            { 0, 4, 7, 3 },   // LEFT   (-X)
            { 0, 1, 5, 4 },   // BTM    (-Y)
        };
        const ImU32 faceFill = IM_COL32(214, 214, 218, 235);
        const ImU32 faceBorder = IM_COL32(120, 120, 125, 200);
        const ImU32 labelColor = IM_COL32(40, 40, 45, 255);

        // Smaller than the default UI font -- at gizmoSize=100 a
        // full-size "FRONT"/"RIGHT" label barely fit the face quad (see
        // the earlier "BACK" screenshot). CalcTextSizeA() (not the plain
        // ImGui::CalcTextSize() the old code used) so centering matches
        // this smaller size instead of the default font's.
        ImFont* font = ImGui::GetFont();
        const float labelFontSize = ImGui::GetFontSize() * 0.6f;

        for (int i = 0; i < 6; ++i)
        {
            if (!faceVisible[i]) continue;
            ImVec2 quad[4];
            ImVec2 centre(0, 0);
            for (int k = 0; k < 4; ++k) { quad[k] = c2[faceCornerIdx[i][k]]; centre.x += quad[k].x * 0.25f; centre.y += quad[k].y * 0.25f; }
            dl->AddConvexPolyFilled(quad, 4, faceFill);
            dl->AddPolyline(quad, 4, faceBorder, true, 1.0f);

            ImVec2 ts = font->CalcTextSizeA(labelFontSize, FLT_MAX, 0.0f, labels[i].text);
            dl->AddText(font, labelFontSize, ImVec2(centre.x - ts.x * 0.5f, centre.y - ts.y * 0.5f), labelColor, labels[i].text);
        }

        // Edges, colored by which world axis they run parallel to (a
        // common orientation-cube convention: X=orange/red-ish,
        // Y=green(up), Z=blue). Each edge sits between exactly 2 faces
        // (indices into `labels`/`faceVisible` above); only drawn if at
        // least one of those 2 is currently visible, so hidden-side
        // edges don't clutter through the solid faces.
        struct CubeEdge { int a, b, face1, face2; };
        const ImU32 xCol = IM_COL32(220, 150, 60, 255);
        const ImU32 yCol = IM_COL32(95, 200, 95, 255);
        const ImU32 zCol = IM_COL32(90, 150, 230, 255);
        static const CubeEdge edgeTemplate[12] = {
            // X-parallel (BTM/TOP <-> BACK/FRONT)
            { 0,1, 5,3 }, { 3,2, 0,3 }, { 4,5, 5,1 }, { 7,6, 0,1 },
            // Y-parallel (LEFT/RIGHT <-> BACK/FRONT)
            { 0,3, 4,3 }, { 1,2, 2,3 }, { 4,7, 4,1 }, { 5,6, 2,1 },
            // Z-parallel (LEFT/RIGHT <-> BTM/TOP)
            { 0,4, 4,5 }, { 1,5, 2,5 }, { 2,6, 2,0 }, { 3,7, 4,0 },
        };
        for (int e = 0; e < 12; ++e)
        {
            const CubeEdge& ed = edgeTemplate[e];
            if (!faceVisible[ed.face1] && !faceVisible[ed.face2]) continue;
            ImU32 col = (e < 4) ? xCol : (e < 8) ? yCol : zCol;
            dl->AddLine(c2[ed.a], c2[ed.b], col, 1.6f);
        }

        // ---- Input: click-to-snap vs drag-to-orbit ---------------------
        ImVec2 mousePos = ImGui::GetMousePos();
        ImGui::SetCursorScreenPos(gizmoScreenPos);
        ImGui::InvisibleButton("##camgizmo", ImVec2((float)gizmoSize, (float)gizmoSize));

        // Both start as the same mouse-down on this one button, so they're
        // told apart by how far the mouse actually moved before release --
        // a real orbit-drag, not just IsAnyItemHovered() on the main
        // viewport's own orbit logic seeing this button as "some other
        // widget" and refusing to arm (which is what silently made
        // dragging over the gizmo do nothing before: click-to-snap still
        // fired since that only ever needed IsItemClicked() here, but
        // nothing else was listening for a drag that started ON the
        // gizmo itself).
        if (ImGui::IsItemActivated())
            m_gizmoDragDistance = 0.0f;

        bool orbitAllowed = m_viewportController->activeId() != "multi_plate_scene" && !m_splash.isOpen();
        if (ImGui::IsItemActive() && orbitAllowed)
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            if (delta.x != 0.0f || delta.y != 0.0f)
            {
                m_gizmoDragDistance += std::fabs(delta.x) + std::fabs(delta.y);
                m_viewportController->orbit(delta.x * 0.005f, -delta.y * 0.005f);
            }
        }

        if (ImGui::IsItemDeactivated() && m_gizmoDragDistance < 4.0f)
        {
            m_viewportController->handleGizmoClick(mousePos.x - gizmoScreenPos.x, mousePos.y - gizmoScreenPos.y, gizmoSize);
        }

        float arrowR = gizmoSize * 0.52f;
        struct Arrow { float angle, dYawRad, dPitchDeg; };
        Arrow arrows[] = {
            { 0.0f, 0.25f, 0.0f }, { glm::pi<float>(), -0.25f, 0.0f },
            { glm::half_pi<float>(), 0.0f, 15.0f }, { -glm::half_pi<float>(), 0.0f, -15.0f },
        };
        for (auto& arr : arrows)
        {
            float ax = gizmoCentre.x + std::cos(arr.angle) * arrowR;
            float ay = gizmoCentre.y - std::sin(arr.angle) * arrowR;
            float as = gizmoSize * 0.045f, tipAngle = arr.angle + glm::pi<float>();
            ImVec2 tip(ax + std::cos(tipAngle) * as, ay - std::sin(tipAngle) * as);
            ImVec2 lft(ax + std::cos(tipAngle + glm::half_pi<float>()) * as * 0.5f, ay - std::sin(tipAngle + glm::half_pi<float>()) * as * 0.5f);
            ImVec2 rgt(ax + std::cos(tipAngle - glm::half_pi<float>()) * as * 0.5f, ay - std::sin(tipAngle - glm::half_pi<float>()) * as * 0.5f);
            bool hov = glm::length(glm::vec2(mousePos.x - ax, mousePos.y - ay)) < as * 1.5f;
            dl->AddTriangleFilled(tip, lft, rgt, hov ? IM_COL32(230, 230, 230, 255) : IM_COL32(160, 160, 165, 200));
            if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && orbitAllowed)
                m_viewportController->orbit(arr.dYawRad, glm::radians(arr.dPitchDeg));
        }
    }
    // -----------------------------------------------------------------------
    // Multi-plate overview minimap -- bottom-left overlay showing every
    // build plate's grid position (from MultiPlateSceneLayout::
    // plateMapEntries(), the same worldCenter data the real layout uses)
    // plus a highlighted footprint of whatever the main viewport's camera
    // is actually looking at right now, so panning/zooming the multi-plate
    // view doesn't leave the user wondering where the rest of the plates
    // went.
    //
    // Now rendered unconditionally (not just while multi_plate_scene is
    // active) -- it's a locator for the one shared CameraState, and
    // stays meaningful from editable_scene too: it shows the active
    // plate's grid cell among the others even though editable_scene
    // itself re-centers that plate at the origin. No gating needed here
    // beyond the m_multiPlateScene null-check below, since the plate
    // grid data and world positions this reads never change based on
    // which renderer is currently active.
    //
    // Draw-list only, no ImGui widgets/IDs -- matches renderGizmoOverlay's
    // label rendering, and (unlike an InvisibleButton) means this can never
    // register as IsAnyItemHovered() and interfere with the viewport's own
    // pan/zoom input handling below.
    // -----------------------------------------------------------------------
    void renderMultiPlateMinimap(ImVec2 viewportTopLeft, ImVec2 avail)
    {
        if (!m_multiPlateScene) return;
        auto& layout = m_multiPlateScene->sceneLayout();

        auto plates = layout.plateMapEntries();
        if (plates.empty()) return;

        glm::vec2 sceneMin = layout.sceneMinXZ();
        glm::vec2 sceneMax = layout.sceneMaxXZ();
        glm::vec2 sceneSize = sceneMax - sceneMin;
        if (sceneSize.x <= 0.0f || sceneSize.y <= 0.0f) return;

        // ---- Re-derive the camera's ground-plane footprint --------------
        // Same camPos/right/up formulas as ViewportController::pan() and
        // MultiPlateSceneLayout::computeOverviewCamera() -- not exposed by
        // either, so reconstructed here from the one shared CameraState.
        // Intersecting the 4 frustum-corner rays with the y=0 ground plane
        // gives the actual (possibly trapezoidal, since pitch != 90deg)
        // footprint the user is currently seeing, rather than assuming a
        // simple centered rectangle.
        const CameraState& cam = m_viewportController->camera();

        glm::vec3 camPos(
            cam.target.x + cam.distance * std::cos(cam.pitch) * std::cos(cam.yaw),
            cam.target.y + cam.distance * std::sin(cam.pitch),
            cam.target.z + cam.distance * std::cos(cam.pitch) * std::sin(cam.yaw));

        glm::vec3 forward = glm::normalize(cam.target - camPos);
        glm::vec3 right(std::sin(cam.yaw), 0.0f, -std::cos(cam.yaw));
        glm::vec3 up = -glm::normalize(glm::cross(right, forward));

        float halfFovY = std::tan(cam.fovYRadians * 0.5f);
        float halfFovX = halfFovY * m_lastViewportAspect;

        const float cornerSX[4] = { -1.0f,  1.0f, 1.0f, -1.0f };
        const float cornerSY[4] = { -1.0f, -1.0f, 1.0f,  1.0f };

        glm::vec2 groundCorners[4];
        glm::vec2 visMin(FLT_MAX), visMax(-FLT_MAX);
        bool haveFootprint = true;

        for (int i = 0; i < 4 && haveFootprint; ++i)
        {
            glm::vec3 dir = glm::normalize(forward + right * (halfFovX * cornerSX[i]) + up * (halfFovY * cornerSY[i]));
            // Camera looking parallel to (or away from) the ground plane --
            // can happen mid-transition between views. Skip the highlight
            // for this frame rather than draw a nonsensical footprint;
            // the plate list itself still renders below.
            if (dir.y >= -1e-4f) { haveFootprint = false; break; }

            float t = -camPos.y / dir.y;
            glm::vec3 p = camPos + dir * t;
            groundCorners[i] = glm::vec2(p.x, p.z);
            visMin = glm::min(visMin, groundCorners[i]);
            visMax = glm::max(visMax, groundCorners[i]);
        }

        // ---- Layout the overlay panel ------------------------------------
        const ImVec2 mapSize(85.0f, 65.0f);   // half the previous 170x130
        const float pad = 14.0f;
        const float innerPad = 5.0f;
        ImVec2 mapPos(viewportTopLeft.x + pad, viewportTopLeft.y + avail.y - mapSize.y - pad);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(mapPos, ImVec2(mapPos.x + mapSize.x, mapPos.y + mapSize.y), IM_COL32(15, 15, 18, 195), 4.0f);
        dl->AddRect(mapPos, ImVec2(mapPos.x + mapSize.x, mapPos.y + mapSize.y), IM_COL32(90, 90, 100, 220), 4.0f);

        ImVec2 innerTL(mapPos.x + innerPad, mapPos.y + innerPad);
        ImVec2 innerBR(mapPos.x + mapSize.x - innerPad, mapPos.y + mapSize.y - innerPad);
        ImVec2 innerSize(innerBR.x - innerTL.x, innerBR.y - innerTL.y);

        // Uniform scale (not independent X/Y) so square plate cells stay
        // square on the minimap instead of stretching to fill a
        // differently-proportioned panel; centered within innerSize on
        // whichever axis has slack.
        //
        // The whole map is rendered rotated 90 degrees counterclockwise
        // (see worldToMap() below), so the axis that fills the panel's
        // WIDTH is world Z (sceneSize.y) and the one filling its HEIGHT
        // is world X (sceneSize.x) -- swapped from the unrotated case.
        float scale = (std::min)(innerSize.x / sceneSize.y, innerSize.y / sceneSize.x);
        ImVec2 usedSize(sceneSize.y * scale, sceneSize.x * scale);
        ImVec2 origin(innerTL.x + (innerSize.x - usedSize.x) * 0.5f, innerTL.y + (innerSize.y - usedSize.y) * 0.5f);

        // world (x,z) -> minimap screen point, rotated 90 degrees
        // counterclockwise from the "plain top-down" mapping. u0/v0 are
        // that plain mapping (u0: world X left->right, v0: world Z
        // bottom->top, top-down image convention); (u0,v0) -> (v0,u0) is
        // that 90 deg CCW rotation with the row axis additionally flipped
        // -- row 0 (largest world X / nearest the camera) lands at the
        // BOTTOM of the panel, matching which physical row is actually
        // in view (verified against the camera-footprint highlight; a
        // plain (v0, 1-u0) rotation put row 0 at the top instead, which
        // is where the highlighted plates showed up on the wrong edge).
        auto worldToMap = [&](const glm::vec2& worldXZ) -> ImVec2 {
            float u0 = (worldXZ.x - sceneMin.x) / sceneSize.x;
            float v0 = 1.0f - (worldXZ.y - sceneMin.y) / sceneSize.y;
            float u = v0;
            float v = u0;
            return ImVec2(origin.x + u * usedSize.x, origin.y + v * usedSize.y);
            };

        // Highlight fill for the camera's current ground footprint. Plain
        // axis-aligned rectangle (visMin/visMax, the AABB of the frustum's
        // ground-plane corners) rather than the true perspective-skewed
        // quad -- easier to read at a glance and good enough at this
        // scale, since worldToMap() is axis-aligned itself (a linear
        // swap+flip, no rotation/shear), so a world-space AABB always
        // lands as a screen-space AABB with no distortion. Drawn BEHIND
        // the plate squares so plate borders/fills stay legible on top.
        if (haveFootprint)
        {
            ImVec2 c0 = worldToMap(glm::vec2(visMin.x, visMin.y));
            ImVec2 c1 = worldToMap(glm::vec2(visMax.x, visMax.y));
            ImVec2 rMin((std::min)(c0.x, c1.x), (std::min)(c0.y, c1.y));
            ImVec2 rMax((std::max)(c0.x, c1.x), (std::max)(c0.y, c1.y));
            // The frustum can extend past the plate grid (e.g. zoomed out,
            // or panned toward empty space beyond the outermost plates) --
            // clamp to the panel's inner bounds so the highlight never
            // draws bigger than the minimap itself.
            rMin.x = (std::max)(rMin.x, innerTL.x); rMin.y = (std::max)(rMin.y, innerTL.y);
            rMax.x = (std::min)(rMax.x, innerBR.x); rMax.y = (std::min)(rMax.y, innerBR.y);
            if (rMax.x > rMin.x && rMax.y > rMin.y)
            {
                dl->AddRectFilled(rMin, rMax, IM_COL32(90, 150, 240, 70));
                dl->AddRect(rMin, rMax, IM_COL32(120, 180, 255, 230), 0.0f, 0, 1.5f);
            }
        }

        // Shrink each plate's drawn footprint below its true grid-cell
        // pitch (layout.itemSize(), which already includes plate spacing)
        // so cells render as smaller, clearly separated squares instead
        // of a solid tiled block.
        float halfItem = layout.itemSize() * 0.5f * 0.65f;
        for (auto& p : plates)
        {
            float testHalfItem = layout.itemSize() * 0.5f;
            bool visible = haveFootprint
                && (p.worldCenter.x + testHalfItem) >= visMin.x && (p.worldCenter.x - testHalfItem) <= visMax.x
                && (p.worldCenter.y + testHalfItem) >= visMin.y && (p.worldCenter.y - testHalfItem) <= visMax.y;

            glm::vec2 cellMinW(p.worldCenter.x - halfItem, p.worldCenter.y - halfItem);
            glm::vec2 cellMaxW(p.worldCenter.x + halfItem, p.worldCenter.y + halfItem);
            ImVec2 a = worldToMap(cellMinW);
            ImVec2 b = worldToMap(cellMaxW);
            ImVec2 cellMin((std::min)(a.x, b.x), (std::min)(a.y, b.y));
            ImVec2 cellMax((std::max)(a.x, b.x), (std::max)(a.y, b.y));

            ImU32 fill = visible ? IM_COL32(120, 180, 255, 230) : IM_COL32(150, 150, 160, 150);
            ImU32 border = visible ? IM_COL32(230, 240, 255, 255) : IM_COL32(90, 90, 100, 200);
            dl->AddRectFilled(cellMin, cellMax, fill, 2.0f);
            dl->AddRect(cellMin, cellMax, border, 2.0f, 0, visible ? 1.8f : 1.0f);
        }
    }

    // editable_scene always re-centers whichever plate is active at world
    // origin, so its own default*() camera hooks are always the right
    // "come back to the single-plate view" target -- shared by the
    // toggle button and the multi-plate double-click handoff below.
    CameraState editableSceneDefaultCamera() const
    {
        CameraState c;
        c.target = m_editableScene->defaultTarget();
        c.distance = m_editableScene->defaultDistance();
        c.yaw = m_editableScene->defaultYaw();
        c.pitch = m_editableScene->defaultPitch();
        return c;
    }

    // Instantly (no fade, no animation) makes `plate` the active plate
    // in editable_scene -- used by the plate cycler below, where each
    // Tab press needs to land immediately rather than fight a 0.6s
    // animateTo() transition on every step. Unlike beginSwitchToEditable(),
    // this never touches multi_plate_scene or the renderer selection --
    // the cycler only runs while editable_scene is already active.
    void setActiveEditablePlateInstant(domain::v1::BuildPlate* plate)
    {
        if (!plate || !m_editableScene || !m_viewportController || !m_navigation || !m_modelCache) return;
        m_navigation->setBuildPlate(plate->Id);
        m_editableScene->sceneLayout().setActiveBuildPlate(plate, *m_modelCache);
        m_viewportController->setCameraImmediate(editableSceneDefaultCamera());
    }

    // Ctrl+Q-style build-plate switcher, editable_scene only. Holding
    // Ctrl opens an overlay listing every plate; each Q press
    // (edge-detected, not auto-repeat -- one step per press) advances to
    // the next plate and applies it live immediately, same as the OS
    // switcher previewing as you tab through. Releasing Ctrl just closes
    // the overlay -- there's no separate "commit" step since each press
    // already committed live.
    //
    // Key choice, in order of rejection:
    // - Alt+Tab: intercepted by Windows' own task switcher before this
    //   app ever sees it.
    // - Ctrl+Tab: collides with ImGui's own built-in docking
    //   window-switcher specifically (this app has
    //   ImGuiConfigFlags_DockingEnable set in ImGuiHost.cpp) --
    //   confirmed by testing it: pressing Tab while Ctrl was held opened
    //   ImGui's native docked-window switcher and closed this overlay,
    //   not a "Ctrl in general" problem -- ImGui specifically reserves
    //   Ctrl+TAB, not Ctrl+other-keys.
    // - Alt+` (backtick), then Ctrl+PageDown as a stopgap: ImGuiHost.cpp
    //   uses ImGui's legacy io.KeyMap[]/io.KeysDown[] input scheme and
    //   originally only mapped a specific, limited set of keys (Tab,
    //   arrows, PageUp/Down, Home/End, Insert/Delete, Backspace, Space,
    //   Enter, Escape, KeyPadEnter, A/C/V/X/Y/Z) -- IsKeyDown() for any
    //   unmapped key (Alt, backtick, Q, ...) always returned false
    //   regardless of what was physically pressed, so PageDown was used
    //   as a working substitute until Ctrl+Q was specifically requested.
    // Landed on Ctrl+Q: io.KeyMap[ImGuiKey_Q] = GLFW_KEY_Q was added to
    // ImGuiHost.cpp (same pattern as the existing A/C/V/X/Y/Z entries)
    // so Q registers properly instead of picking around the gap again.
    // io.KeyCtrl (a separate legacy "is some Ctrl held" boolean,
    // correctly maintained by ImGuiHost.cpp's callback) is used for the
    // modifier since ImGuiKey_LeftCtrl/RightCtrl have the same
    // io.KeyMap[] gap Alt did.
    //
    // Scoped to editable_scene: if the multi-plate view is active (or
    // becomes active mid-hold), this does nothing and the overlay stays
    // closed, per "when in edit mode" from the request.
    void updatePlateCycler()
    {
        bool inEditableScene = m_viewportController && m_viewportController->activeId() == "editable_scene";
        // ImGuiKey_LeftCtrl/RightCtrl are NOT usable here -- same
        // io.KeyMap[] gap as ImGuiKey_LeftAlt/RightAlt (see the class
        // comment above updatePlateCycler() for the full story). Ctrl
        // isn't in that map either, so IsKeyDown() for it would always
        // return false; io.KeyCtrl (a separate legacy boolean) IS
        // correctly maintained by ImGuiHost.cpp's callback regardless,
        // so it's used here instead. Q was added to io.KeyMap[] in
        // ImGuiHost.cpp specifically for this, so ImGuiKey_Q works
        // normally via IsKeyDown()/IsKeyPressed().
        bool modifierHeld = ImGui::GetIO().KeyCtrl;
        bool qHeld = ImGui::IsKeyDown(ImGuiKey_Q);

        // Debug: confirm this function runs every frame, and log the
        // raw key state + gating decision on the rising edge of either
        // key so we can see exactly what's (not) being detected --
        // fires at most once per state change, not every frame.
        static bool s_dbgModifierWasHeld = false, s_dbgQWasHeld = false;
        static int s_dbgHeartbeat = 0;
        if (++s_dbgHeartbeat % 180 == 0)
            printf("[SlicerCorePlugin][platecycler] heartbeat: activeId=%s inEditableScene=%d\n",
                m_viewportController ? m_viewportController->activeId().c_str() : "(null controller)", inEditableScene ? 1 : 0);
        if (modifierHeld != s_dbgModifierWasHeld)
        {
            printf("[SlicerCorePlugin][platecycler] Ctrl held=%d (activeId=%s inEditableScene=%d)\n",
                modifierHeld ? 1 : 0, m_viewportController ? m_viewportController->activeId().c_str() : "(null controller)", inEditableScene ? 1 : 0);
            s_dbgModifierWasHeld = modifierHeld;
        }
        if (qHeld != s_dbgQWasHeld)
        {
            printf("[SlicerCorePlugin][platecycler] Q held=%d\n", qHeld ? 1 : 0);
            s_dbgQWasHeld = qHeld;
        }

        if (!inEditableScene || !modifierHeld)
        {
            m_plateCyclerActive = false;
            return;
        }

        auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
        if (!project || project->buildPlates.empty())
        {
            m_plateCyclerActive = false;
            return;
        }

        if (!m_plateCyclerActive)
        {
            // Modifier freshly pressed -- open the overlay, starting
            // from whichever plate is already active so the first Tab
            // press moves forward from there rather than jumping to
            // plate 0.
            m_plateCyclerActive = true;
            m_plateCyclerIndex = 0;
            const std::string& currentId = m_navigation->currentBuildPlateId();
            for (size_t i = 0; i < project->buildPlates.size(); i++)
            {
                if (project->buildPlates[i] && project->buildPlates[i]->Id == currentId)
                {
                    m_plateCyclerIndex = (int)i;
                    break;
                }
            }
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Q, false))
        {
            m_plateCyclerIndex = (m_plateCyclerIndex + 1) % (int)project->buildPlates.size();
            setActiveEditablePlateInstant(project->buildPlates[m_plateCyclerIndex]);
        }

        renderPlateCyclerOverlay(project->buildPlates);
    }

    void renderPlateCyclerOverlay(const std::vector<domain::v1::BuildPlate*>& buildPlates)
    {
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize
            | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

        if (ImGui::Begin("##PlateCycler", nullptr, flags))
        {
            ImGui::TextDisabled("Build Plates -- hold Ctrl, tap Q");
            ImGui::Separator();
            for (int i = 0; i < (int)buildPlates.size(); i++)
            {
                auto* p = buildPlates[i];
                if (!p) continue;
                const std::string& label = p->name.empty() ? p->Id : p->name;
                bool isActive = (i == m_plateCyclerIndex);
                if (isActive)
                {
                    // Same blue accent as the multi-plate view's
                    // active-plate highlight, for a consistent "this one
                    // is active" visual language across both views.
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.60f, 0.95f, 1.0f));
                    ImGui::Text("> %s", label.c_str());
                    ImGui::PopStyleColor();
                }
                else
                {
                    ImGui::Text("   %s", label.c_str());
                }
            }
        }
        ImGui::End();
    }

    // Swaps to multi_plate_scene immediately and fades every OTHER plate
    // IN from invisible while the camera zooms out to frame all of them.
    // The plate editable_scene was just showing is forced fully opaque
    // immediately, not faded -- it was already on screen a moment ago,
    // so there's nothing to reveal there.
    //
    // Immediate ghost set (not deferred like beginSwitchToEditable()
    // below) because there's nothing for multi_plate_scene to fade out
    // from -- it isn't the active renderer yet, so nothing of it is on
    // screen to animate.
    void beginSwitchToMultiPlate()
    {
        if (!m_viewportController || !m_multiPlateScene || !m_editableScene) return;

        m_pendingSwitchToEditable = false;

        auto* activePlate = m_editableScene->sceneLayout().getActivePlate();
        std::string keepPlateId = activePlate ? activePlate->Id : std::string();

        m_multiPlateScene->sceneLayout().setImmediateGhostExcept(keepPlateId, 0.0f);
        m_viewportController->setActiveRenderer("multi_plate_scene");

        // editable_scene always shows its active plate re-centered at
        // world origin; multi_plate_scene (just swapped in) shows that
        // same plate at its own grid position instead. Snap the camera
        // target to match the instant the geometry reappears there, so
        // the zoom-out animates from where the plate actually now is,
        // not from the origin it was centered on a frame ago.
        glm::vec2 plateCenter;
        if (!keepPlateId.empty() && m_multiPlateScene->sceneLayout().tryGetPlateWorldCenter(keepPlateId, plateCenter))
            m_viewportController->setTarget(glm::vec3(plateCenter.x, 0.0f, plateCenter.y));

        CameraState fromCam = m_viewportController->camera();
        CameraState toCam = m_multiPlateScene->sceneLayout().computeOverviewCamera(fromCam.fovYRadians, m_lastViewportAspect);

        // animateTo() carries farPlane over from the CURRENT camera, not
        // the target -- set it here first so the transition (and the
        // settled multi-plate view) actually get toCam's larger far
        // plane instead of silently keeping whatever editable_scene was
        // using. See setFarPlane()'s comment.
        m_viewportController->setFarPlane(toCam.farPlane);

        printf("[SlicerCorePlugin][toggle->multi] lastViewportAspect=%.4f fovY=%.4f\n", m_lastViewportAspect, fromCam.fovYRadians);
        printf("[SlicerCorePlugin][toggle->multi] FROM target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f\n",
            fromCam.target.x, fromCam.target.y, fromCam.target.z, fromCam.distance, fromCam.yaw, fromCam.pitch);
        printf("[SlicerCorePlugin][toggle->multi] TO   target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f\n",
            toCam.target.x, toCam.target.y, toCam.target.z, toCam.distance, toCam.yaw, toCam.pitch);

        m_viewportController->animateTo(toCam, 0.6f);
        m_multiPlateScene->sceneLayout().animateGhostAllTo(1.0f, 0.6f);
    }

    // Fades multi_plate_scene OUT while still active (so the fade is
    // actually visible), then hands off to editable_scene once that fade
    // completes -- see the m_pendingSwitchToEditable check in
    // renderBuildPlate(). targetPlate is the plate to make active in
    // editable_scene; pass nullptr to keep whichever plate is already
    // active there (the toggle button isn't switching plates, just views).
    //
    // The plate being handed off to stays fully opaque throughout --
    // only the OTHER plates fade out. That plate is where the camera is
    // headed and is exactly what editable_scene shows immediately after,
    // so making it disappear too would just be a needless flicker.
    void beginSwitchToEditable(domain::v1::BuildPlate* targetPlate)
    {
        if (!m_viewportController || !m_multiPlateScene || !m_editableScene) return;

        if (targetPlate)
        {
            m_navigation->setBuildPlate(targetPlate->Id);
            m_editableScene->sceneLayout().setActiveBuildPlate(targetPlate, *m_modelCache);
        }
        else
        {
            // Toggle-button case -- no plate was passed, so keep visible
            // whichever plate editable_scene is already showing.
            targetPlate = m_editableScene->sceneLayout().getActivePlate();
        }

        std::string keepPlateId = targetPlate ? targetPlate->Id : std::string();
        m_multiPlateScene->sceneLayout().animateGhostOutExcept(keepPlateId, 0.6f);

        // Camera eases toward the target plate's OWN grid position while
        // multi_plate_scene is still what's actually rendering -- it
        // hasn't been re-centered at the origin yet, that only happens
        // once editable_scene takes over (see the setTarget() snap in
        // renderBuildPlate() below). Using editable_scene's default
        // target (the origin) here would send the camera toward empty
        // space in the grid unless the plate happens to sit in the
        // origin cell.
        CameraState midFadeCamera = editableSceneDefaultCamera();
        glm::vec2 plateCenter;
        if (!keepPlateId.empty() && m_multiPlateScene->sceneLayout().tryGetPlateWorldCenter(keepPlateId, plateCenter))
            midFadeCamera.target = glm::vec3(plateCenter.x, 0.0f, plateCenter.y);

        m_viewportController->animateTo(midFadeCamera, 0.6f);
        m_pendingSwitchToEditable = true;
    }

    std::string libraryFolder() const
    {
        if (m_config)
        {
            const nlohmann::json configured = m_config->get(k_libraryNs, k_libraryKey);
            if (configured.is_string() && !configured.get<std::string>().empty())
                return configured.get<std::string>();
        }
        return k_defaultLibraryFolder;
    }

    // Scans on a worker thread, then swaps the result in on the UI thread. A
    // failed scan leaves the current library in place.
    void startLibraryScan(const std::string& folder)
    {
        if (m_libraryScanning) return;

        m_libraryScanning = true;
        m_libraryFailed = false;
        m_libraryStatus = "Scanning for STL files...";

        struct Scan
        {
            ScanResult result;
            std::shared_ptr<domain::v1::Project> project = std::make_shared<domain::v1::Project>();
            ModelCache cache;   // only its assets, which point into project
        };
        auto scan = std::make_shared<Scan>();

        taskRunner->group("STL Library")
            .sequential()
            .stopOnFailure(true)
            .step("Scanning asset library", [scan, folder](std::shared_ptr<TaskProgress> progress)
                {
                    progress->setMessage("Scanning " + folder);

                    CachedFolderScanner scanner;   // instead of FolderScanner
                    ScanOptions opts;
                    opts.recursive = true;
                    opts.includeHidden = false;
                    opts.maxDepth = 10;

                    // The setting is UTF-8, the scanner takes the system encoding.
                    scan->result = scanner.scan(std::filesystem::u8path(folder).string(), opts);
                    // optional 3rd/4th args: scanner.scan(path, opts, ".cache", /*fresh=*/false)

                    if (!scan->result.success)
                    {
                        printf("[SlicerCore] scan failed: %s\n", scan->result.errorMessage.c_str());
                        progress->failed = true;
                        return;
                    }
                    printf("Scanned: %s — %d files, %d folders\n", scan->result.rootPath.c_str(),
                        scan->result.totalFiles, scan->result.totalFolders);
                    scan->project->fromScanResult(scan->result, scan->cache);
                })
            .completed([this, scan](bool success)
                {
                    m_libraryScanning = false;
                    m_libraryFailed = !success;

                    if (success)
                    {
                        m_modelCache->assets.swap(scan->cache.assets);
                        m_scannedProject = scan->project;

                        const int count = scan->result.totalFiles;
                        m_libraryStatus = count == 0 ? "No STL files in this folder"
                            : std::to_string(count) + (count == 1 ? " STL file found" : " STL files found");
                    }
                    else
                    {
                        m_libraryStatus = "Could not scan this folder, check that it exists";
                        printf("[SlicerCore] no STL library: check slicer.library / folder in pistachio.config.json\n");
                    }

                    // The scenes are needed whether or not the scan found
                    // anything -- without them Load, Arrange and the viewport
                    // have nothing to draw into.
                    if (!m_editableScene) createScenes();
                })
            .submit();
    }

    // Once, after the first library scan.
    void createScenes()
    {
        m_editableScene = std::make_unique<EditableSceneGLRender>();
        m_viewportRenderRegistry->registerRenderer("editable_scene", m_editableScene.get());
        m_viewportController->setActiveRenderer("editable_scene");

        m_multiPlateScene = std::make_unique<MultiPlateSceneGLRender>();
        m_viewportRenderRegistry->registerRenderer("multi_plate_scene", m_multiPlateScene.get());

        //m_debugComparison = std::make_unique<DebugComparisonGLRender>();
        //m_viewportRenderRegistry->registerRenderer("debug_comparison", m_debugComparison.get());


        //if (modelCache) m_debugComparison->loadModel(*modelCache, "f10d5414c209e764");
        //if (modelCache) m_debugComparison->loadModel(*modelCache, "fd0d5d3656e5b8a7");

        // m_viewportController->setTarget(glm::vec3(177.0f, 177.0f, 0.4f));

        // now update the UI.
        arrangeActivePlate();
        refreshScenes();
    }

    void renderSplash()
    {
        if (!m_splash.isOpen()) return;

        StartupSplash::State state;
        state.scanning = m_libraryScanning;
        state.libraryFailed = m_libraryFailed;
        state.libraryStatus = m_libraryStatus;
        // A copy, since opening a file reorders the list.
        const std::vector<std::string> recentPaths = m_recentWorkspaces.paths();
        state.recentPaths = &recentPaths;

        StartupSplash::Actions actions;
        actions.scanFolder = [this](const std::string& folder)
            {
                std::error_code ec;
                if (!std::filesystem::is_directory(std::filesystem::u8path(folder), ec))
                {
                    m_splash.setMessage("That STL folder does not exist, the setting was not changed");
                    return;
                }
                if (m_config)
                {
                    m_config->set(k_libraryNs, k_libraryKey, folder);
                    if (m_app) m_app->saveConfigNow();
                }
                startLibraryScan(folder);
            };
        actions.browseFolder = [this]() -> std::optional<std::string>
            {
                const auto folder = core::showOpenFolderDialog(L"Choose STL Folder", ownerWindow());
                if (!folder) return std::nullopt;
                return std::filesystem::path(*folder).u8string();
            };
        actions.newWorkspace = [this]() { newWorkspace(); return true; };
        actions.openWorkspace = [this]() { return openWorkspaceDialog(); };
        actions.openRecent = [this](const std::string& path) { return openRecentWorkspace(path); };

        m_splash.render(state, actions);
    }

    HWND ownerWindow() const
    {
        return m_guiHost ? glfwGetWin32Window(m_guiHost->window()) : nullptr;
    }

    // Back to the single empty plate the app starts with. Can be undone.
    void newWorkspace()
    {
        auto cmd = std::make_unique<SnapshotCommand>(
            *m_workspaceStore, "New Workspace",
            [this]() {
                // The previous projects end up in `empty` and are freed with it.
                domain::v1::Workspace empty;
                m_workspaceStore->commit([&](domain::v1::Workspace& ws)
                    {
                        std::swap(ws.projects, empty.projects);
                        std::swap(ws.repositories, empty.repositories);
                    });
                m_slicerService->loadWorkspace();
            });
        m_cmdHistory.Execute(std::move(cmd));
    }

    // The three below return whether a workspace was loaded.
    bool openWorkspaceDialog()
    {
        if (!scenesReady()) return false;

        const auto selectedPath = core::showOpenFileDialog(
            L"Load Workspace",
            { { L"Workspace Files (*.json)", L"*.json" } },
            ownerWindow());
        if (!selectedPath) return false;   // user cancelled the dialog

        return openWorkspace(std::filesystem::path(*selectedPath));
    }

    bool openRecentWorkspace(const std::string& path)
    {
        const std::filesystem::path filePath = std::filesystem::u8path(path);

        std::error_code ec;
        if (!std::filesystem::exists(filePath, ec) && !ec)
        {
            printf("[SlicerCore] %s no longer exists, removed from Recent Files\n", path.c_str());
            m_splash.setMessage(filePath.filename().u8string() + " no longer exists, removed from Recent Files");
            m_recentWorkspaces.remove(path);
            saveRecentWorkspaces();
            return false;
        }
        return openWorkspace(filePath);
    }

    // False until the startup library scan has finished.
    bool scenesReady() const
    {
        if (m_editableScene && m_multiPlateScene) return true;
        printf("[SlicerCore] still scanning the STL library, try again when it has finished\n");
        return false;
    }

    // Shared by the Load button, File > Recent Files and the splash screen.
    bool openWorkspace(const std::filesystem::path& filePath)
    {
        if (!scenesReady()) return false;

        // Set by the action, which SnapshotCommand runs once, inside Execute()
        // (redo restores the snapshot instead).
        bool loaded = false;

        auto cmd = std::make_unique<SnapshotCommand>(
            *m_workspaceStore, "Load Workspace",
            [this, filePath, &loaded]() {
                // Scenes are refreshed by OnHistoryChanged.
                loaded = m_workspaceService->loadWorkspace(
                    filePath.parent_path().string(),
                    filePath.filename().string());
                if (loaded)
                    arrangeActivePlate();
            });
        m_cmdHistory.Execute(std::move(cmd));

        if (loaded)
        {
            m_recentWorkspaces.add(filePath.u8string());
            saveRecentWorkspaces();
        }
        else
        {
            m_splash.setMessage("Could not load " + filePath.filename().u8string());
        }
        return loaded;
    }

    // Written straight away, so the list survives a crash or a killed process.
    void saveRecentWorkspaces()
    {
        if (!m_config) return;
        m_config->set(k_recentNs, k_recentKey, m_recentWorkspaces.toJson());
        if (m_app) m_app->saveConfigNow();
    }

    // Called every frame while the submenu is open.
    void populateRecentMenu(ports::MenuContribution& menu)
    {
        int priority = 0;
        for (const std::string& path : m_recentWorkspaces.paths())
        {
            const std::filesystem::path filePath = std::filesystem::u8path(path);

            // The folder goes in the dimmed shortcut column, to tell apart
            // files with the same name.
            menu.addItem(
                path, filePath.filename().u8string(), priority++,
                [this, path]() { openRecentWorkspace(path); },
                filePath.parent_path().u8string());
        }
    }

    void arrangeActivePlate()
    {
        auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
        m_slicerService->arrangeBuildPlate(m_navigation->resolveOrDefaultBuildPlate(project));
    }

    // Point both 3D scenes at the current workspace. Call after anything that
    // changes or replaces its projects, plates or parts.
    void refreshScenes()
    {
        if (!m_editableScene || !m_multiPlateScene) return;

        m_workspaceStore->read([this](const domain::v1::Workspace& ws)
            {
                attachBuildPlateModels(ws, *m_modelCache);
            });

        auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
        auto* buildPlate = m_navigation->resolveOrDefaultBuildPlate(project);

        m_editableScene->sceneLayout().setActiveBuildPlate(buildPlate, *m_modelCache);
        m_multiPlateScene->sceneLayout().createLayout(
            project ? project->buildPlates : std::vector<domain::v1::BuildPlate*>{}, *m_modelCache);
    }

    void renderBuildPlate()
    {
        // Debug: log the camera the instant an animateTo() transition
        // settles -- confirms whether it truly converges to what was
        // requested (see the FROM/TO log in beginSwitchToMultiPlate()),
        // or something changes it afterward. bool edge-detected (only
        // fires once per transition, on the animating->not-animating
        // frame), not every frame.
        if (m_viewportController)
        {
            bool animatingNow = m_viewportController->isCameraAnimating();
            if (m_wasCameraAnimating && !animatingNow)
            {
                const CameraState& c = m_viewportController->camera();
                printf("[SlicerCorePlugin][camera settle] target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f activeRenderer=%s\n",
                    c.target.x, c.target.y, c.target.z, c.distance, c.yaw, c.pitch, m_viewportController->activeId().c_str());
            }
            m_wasCameraAnimating = animatingNow;
        }

        // The project panel and the viewport only change NavigationManager; this is what
        // makes the 3D scenes follow it. Leaves the camera where it is.
        if (m_multiPlateScene && m_editableScene)
        {
            auto* activePlate = m_editableScene->sceneLayout().getActivePlate();
            if (!activePlate || activePlate->Id != m_navigation->currentBuildPlateId())
            {
                auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
                auto* wanted = m_navigation->resolveOrDefaultBuildPlate(project);
                if (wanted != activePlate)
                    m_editableScene->sceneLayout().setActiveBuildPlate(wanted, *m_modelCache);
            }

            const auto& selectedIds = m_navigation->selection().getSelectedIds();
            m_editableScene->sceneLayout().setSelectedInstances(selectedIds);
            m_multiPlateScene->sceneLayout().setSelectedInstances(selectedIds);
        }

        // Keep the multi-plate view's active-plate highlight in sync
        // with whatever editable_scene is actually showing -- single
        // source of truth (EditableSceneLayout::getActivePlate()),
        // pulled fresh every frame here rather than pushed from each of
        // the several places that change the active plate (Arrange,
        // Load Workspace, startup, double-click), so there's no call
        // site that can forget and drift out of sync. setActivePlateId()
        // itself no-ops when the id hasn't changed.
        if (m_multiPlateScene && m_editableScene)
        {
            auto* activePlate = m_editableScene->sceneLayout().getActivePlate();
            m_multiPlateScene->sceneLayout().setActivePlateId(activePlate ? activePlate->Id : std::string());
        }

        // multi_plate_scene must stay the active renderer for its own
        // fade-out to be visible (see beginSwitchToEditable() above) --
        // so the actual renderer swap happens here, once that fade has
        // finished, rather than at the moment the toggle/double-click
        // was triggered.
        if (m_pendingSwitchToEditable && m_multiPlateScene && !m_multiPlateScene->sceneLayout().isGhostAnimating())
        {
            m_viewportController->setActiveRenderer("editable_scene");

            // multi_plate_scene was framing the target plate at its own
            // grid position (see beginSwitchToEditable() above);
            // editable_scene re-centers that same plate at world origin
            // the instant it becomes active, so the camera's target has
            // to snap there in this same frame to stay seamless --
            // distance/yaw/pitch already match (they were the eased
            // destination all along), only the target moves.
            if (m_editableScene) m_viewportController->setTarget(m_editableScene->defaultTarget());

            m_pendingSwitchToEditable = false;
        }

        bool showToolpathView = m_viewportController && m_viewportController->activeId() == "debug_comparison";
        ImVec2 viewportTopLeft = ImGui::GetCursorScreenPos();
        ImVec2 avail = ImGui::GetContentRegionAvail();

        /*if (showToolpathView)
         {*/
        uint32_t w = (uint32_t)avail.x, h = (uint32_t)avail.y;
        if (h > 0) m_lastViewportAspect = (float)w / (float)h;
        GLuint tex = m_viewportController->renderAndGetTexture(w, h, ImGui::GetIO().DeltaTime, ImGui::IsWindowHovered());
        // NOT flipped -- unlike renderPreview()'s STL thumbnail and
        // renderGizmoOverlay()'s camera gizmo (both of which do need the
        // Y flip), the main viewport render was ALREADY correctly
        // oriented without one. A flip was tried here as a fix for the
        // raycast miss (theorizing the display was silently mirrored,
        // matching those other two textures) -- it visibly turned the
        // scene upside down instead, disproving that theory. Reverted;
        // the raycast bug is still unexplained, don't reintroduce this
        // without visual confirmation it's actually needed.
        if (tex)
        {
            ImGui::Image((ImTextureID)(intptr_t)tex, avail);

            // Uses the rect of the last item, so this must directly follow Image().
            if (m_registry) m_registry->renderDragDropTargets("ASSET_PATHS");
        }

        // ImGui::Image() registers with id=0, so IsItemHovered() on it
        // does NOT defer to items drawn on top of it later this frame
        // (gizmo buttons, the layer-range sliders, the debug checkboxes
        // below all sit visually on top of this same image). A plain
        // geometric rect test avoids that trap; the actual "is a *real*
        // widget on top of the cursor" check happens further down, once
        // every overlay for this frame has actually been submitted.
        bool imageAreaHovered = !m_splash.isOpen() && w > 0 && h > 0 &&
            ImGui::IsMouseHoveringRect(viewportTopLeft, ImVec2(viewportTopLeft.x + (float)w, viewportTopLeft.y + (float)h));

        bool leftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        bool leftDoubleClicked = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        bool rightClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        float wheel = ImGui::GetIO().MouseWheel;

        RaycastHit clickHit, wheelHit;
        bool haveClickHit = false, haveWheelHit = false;

        if (imageAreaHovered && (leftClicked || wheel != 0.0f))
        {
            ImVec2 mousePos = ImGui::GetMousePos();
            float px = mousePos.x - viewportTopLeft.x;
            float py = mousePos.y - viewportTopLeft.y;
            float ndcX = (px / (float)w) * 2.0f - 1.0f;
            // Flipped relative to the textbook screen-to-NDC formula
            // (1 - (py/h)*2) -- empirically confirmed by directly testing
            // both: flipping the main-viewport DISPLAY made every
            // raycast hit correctly, but visibly turned the render
            // upside down (reverted -- the render was already correctly
            // oriented on its own). This applies that same Y correction
            // only to the ray math instead, leaving the display alone --
            // whatever in this pipeline maps screen Y to render Y isn't
            // the naive relationship this formula assumed, but it's
            // still self-consistent for VIEWING (correct as rendered),
            // just not for the mouse-to-NDC math used here.
            float ndcY = -1.0f + (py / (float)h) * 2.0f;
            float aspect = (float)w / (float)h;

            auto camCtx = domain::v1::buildCameraContext(m_viewportController->camera(), aspect);

            glm::vec4 rayClip(ndcX, ndcY, -1.0f, 1.0f);
            glm::vec4 rayEye = glm::inverse(camCtx.proj) * rayClip;
            rayEye = glm::vec4(rayEye.x, rayEye.y, -1.0f, 0.0f);
            glm::vec3 rayWorld = glm::normalize(glm::vec3(glm::inverse(camCtx.view) * rayEye));

            // Debug: log the double-click ray + resulting hit -- only in
            // the multi-plate view, per request, while tracking down a
            // build-plate hit-test miss. debugLogNextRaycast() makes the
            // raycast() call just below print per-plate diagnostics too.
            bool debugMultiPlateClick = leftDoubleClicked && m_multiPlateScene
                && m_viewportController->activeId() == "multi_plate_scene";
            if (debugMultiPlateClick)
            {
                const CameraState& cam = m_viewportController->camera();
                printf("[SlicerCorePlugin][dblclick] w=%u h=%u aspect=%.4f fovY=%.4f near=%.2f far=%.2f\n",
                    w, h, aspect, cam.fovYRadians, cam.nearPlane, cam.farPlane);
                printf("[SlicerCorePlugin][dblclick] camera target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f\n",
                    cam.target.x, cam.target.y, cam.target.z, cam.distance, cam.yaw, cam.pitch);
                printf("[SlicerCorePlugin][dblclick] mouse=(%.1f,%.1f) ndc=(%.3f,%.3f) rayOrigin=(%.2f,%.2f,%.2f) rayDir=(%.3f,%.3f,%.3f) camCtx.target=(%.2f,%.2f,%.2f)\n",
                    px, py, ndcX, ndcY, camCtx.camPos.x, camCtx.camPos.y, camCtx.camPos.z, rayWorld.x, rayWorld.y, rayWorld.z,
                    camCtx.target.x, camCtx.target.y, camCtx.target.z);

                // Independently mirror buildCameraContext()'s own basis
                // vectors here, rather than re-deriving them by hand from
                // yaw/pitch again -- ground truth, printed directly,
                // plus an orthonormality check and a reconstructed
                // dead-center-of-screen ray (which should equal `forward`
                // exactly, since off-axis basis vectors don't enter into
                // an ndcX=ndcY=0 unprojection at all).
                {
                    glm::vec3 dbgRight(sin(cam.yaw), 0.0f, -cos(cam.yaw));
                    glm::vec3 dbgForward = glm::normalize(cam.target - camCtx.camPos);
                    glm::vec3 dbgUp = -glm::normalize(glm::cross(dbgRight, dbgForward));
                    printf("[SlicerCorePlugin][dblclick] right=(%.3f,%.3f,%.3f) up=(%.3f,%.3f,%.3f) forward=(%.3f,%.3f,%.3f)\n",
                        dbgRight.x, dbgRight.y, dbgRight.z, dbgUp.x, dbgUp.y, dbgUp.z, dbgForward.x, dbgForward.y, dbgForward.z);
                    printf("[SlicerCorePlugin][dblclick] orthocheck dot(right,up)=%.4f dot(right,fwd)=%.4f dot(up,fwd)=%.4f\n",
                        glm::dot(dbgRight, dbgUp), glm::dot(dbgRight, dbgForward), glm::dot(dbgUp, dbgForward));

                    glm::vec4 centerClip(0.0f, 0.0f, -1.0f, 1.0f);
                    glm::vec4 centerEye = glm::inverse(camCtx.proj) * centerClip;
                    centerEye = glm::vec4(centerEye.x, centerEye.y, -1.0f, 0.0f);
                    glm::vec3 centerRay = glm::normalize(glm::vec3(glm::inverse(camCtx.view) * centerEye));
                    printf("[SlicerCorePlugin][dblclick] screenCenterRay=(%.3f,%.3f,%.3f) (should equal forward above)\n",
                        centerRay.x, centerRay.y, centerRay.z);
                }

                m_multiPlateScene->sceneLayout().debugDumpPlatePositions();
                m_multiPlateScene->sceneLayout().debugLogNextRaycast();
            }

            if (leftClicked) { clickHit = m_viewportController->raycast(camCtx.camPos, rayWorld); haveClickHit = true; }
            if (wheel != 0.0f) { wheelHit = m_viewportController->raycast(camCtx.camPos, rayWorld); haveWheelHit = true; }

            if (debugMultiPlateClick)
            {
                if (clickHit.hit)
                    printf("[SlicerCorePlugin][dblclick] RESULT hit=1 plate=%s isPlateHit=%d point=(%.2f,%.2f,%.2f) dist=%.2f instanceId=%s\n",
                        clickHit.buildPlateId.c_str(), clickHit.isPlateHit ? 1 : 0,
                        clickHit.point.x, clickHit.point.y, clickHit.point.z, clickHit.distance, clickHit.instanceId.c_str());
                else
                    printf("[SlicerCorePlugin][dblclick] RESULT hit=0\n");
            }
        }

        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) m_vpOrbiting = false;
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) m_vpPanning = false;

        // Driven by IsMouseDown rather than re-checking hover every frame,
        // so a fast drag that momentarily leaves the viewport rect doesn't
        // interrupt the rotate/pan already in progress.
        //
        // Rotation is disabled in the multi-plate view -- it's an
        // overview at a fixed, purpose-fit angle (see
        // computeOverviewCamera()), and orbiting away from it both loses
        // that framing and was the exact scenario that caused the
        // "rotated the camera" confusion earlier in this feature's
        // development. Panning/zoom are left enabled -- only rotation is
        // disabled here, per request.
        if (m_vpOrbiting && m_vpOrbitArmed && m_viewportController->activeId() != "multi_plate_scene"
            && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            m_viewportController->orbit(delta.x * 0.005f, -delta.y * 0.005f);
        }
        if (m_vpPanning && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            m_viewportController->pan(delta.x, delta.y);
        }

        renderGizmoOverlay(viewportTopLeft, avail);

        // Always visible now, not just while multi_plate_scene is active
        // -- it's a locator for the one shared camera (see
        // ViewportController's class comment), which stays meaningful
        // even from editable_scene: it shows where the active plate's
        // grid cell sits among the others. renderMultiPlateMinimap()
        // itself already no-ops if m_multiPlateScene has no plates.
        renderMultiPlateMinimap(viewportTopLeft, avail);

        if (m_viewportController->activeLayerCount() > 0)
        {
            //if (tex) ImGui::Image((ImTextureID)(intptr_t)tex, avail);



            m_viewportController->renderActiveUI(viewportTopLeft, avail);   // NEW — correct draw order, guaranteed on top

            int maxLayer = m_viewportController->activeLayerCount() - 1;
            static int startLayer = 0, endLayer = 0;

            ImVec2 scrubPos(viewportTopLeft.x + 8.0f, viewportTopLeft.y + 8.0f);
            ImVec2 scrubSize(20.0f, avail.y - 16.0f);

            ImGui::SetCursorScreenPos(scrubPos);
            ImGui::VSliderInt("##layerStart", scrubSize, &startLayer, 0, maxLayer, "%d");

            ImGui::SetCursorScreenPos(ImVec2(scrubPos.x + 28.0f, scrubPos.y));
            ImGui::VSliderInt("##layerEnd", scrubSize, &endLayer, 0, maxLayer, "%d");

            if (startLayer > endLayer) endLayer = startLayer;   // keep valid — start layer alone gives a single-layer view
            //    m_viewportController->setActiveVisibleLayer(startLayer);   // needs updating to a range-setter, see below
            //else
            m_viewportController->setActiveVisibleLayerRange(startLayer, endLayer);

            static bool showModel = true, showRibbon = true;

            ImVec2 debugPos(viewportTopLeft.x + 150.0f, viewportTopLeft.y + 8.0f);
            ImGui::SetCursorScreenPos(debugPos);

            if (ImGui::Checkbox("Show Mesh", &showModel))
                m_eventBus->publish("debug.toggle.model", showModel ? "1" : "0");

            ImGui::SameLine();

            if (ImGui::Checkbox("Show Ribbon", &showRibbon))
                m_eventBus->publish("debug.toggle.ribbon", showRibbon ? "1" : "0");

            ImVec2 debugPos2(viewportTopLeft.x + 150.0f, viewportTopLeft.y + 30.0f);
            ImGui::SetCursorScreenPos(debugPos2);
            static bool solidShader = false;
            if (ImGui::Checkbox("Solid Shading", &solidShader))
                m_eventBus->publish("debug.toggle.solidshader", solidShader ? "1" : "0");

        }

        // Everything that can visually sit on top of the viewport this
        // frame (gizmo, layer sliders, debug checkboxes) has now been
        // submitted, so IsAnyItemHovered() correctly reflects whether the
        // cursor is actually over one of THEM rather than bare viewport --
        // that's what was letting scroll/click on those widgets also
        // drive the camera before.
        bool blockedByOtherWidget = ImGui::IsAnyItemHovered();
        bool viewportInputAllowed = imageAreaHovered && !blockedByOtherWidget;

        if (viewportInputAllowed)
        {
            if (leftClicked)
            {
                m_vpOrbitArmed = !(haveClickHit && clickHit.hit && !clickHit.isPlateHit);   // hit a part -> don't arm orbit
                m_vpOrbiting = true;

                // In the overview, clicking a plate (or a part on one) makes it
                // current. Switching plates clears the selection, so do it first.
                if (haveClickHit && clickHit.hit && !clickHit.buildPlateId.empty())
                    m_navigation->setBuildPlate(clickHit.buildPlateId);

                auto& selection = m_navigation->selection();
                if (haveClickHit && clickHit.hit && !clickHit.isPlateHit && !clickHit.instanceId.empty())
                {
                    if (ImGui::GetIO().KeyCtrl) selection.toggle(clickHit.instanceId);
                    else                        selection.select(clickHit.instanceId, false);
                }
                else if (!ImGui::GetIO().KeyCtrl)
                {
                    selection.clear();
                }
            }
            if (rightClicked)
                m_vpPanning = true;
            if (wheel != 0.0f)
                m_viewportController->zoomToPoint(wheel * 10.0f, (haveWheelHit && wheelHit.hit) ? &wheelHit.point : nullptr);

            // Double-click a build plate (or a part sitting on one) in the
            // multi-plate overview -> switch to the editable single-plate
            // view for that plate, with the camera animating in. clickHit
            // is already populated above since leftClicked is true on the
            // same frame IsMouseDoubleClicked() fires. Only meaningful in
            // the multi-plate view -- editable_scene only ever has one
            // plate.
            //
            // The camera target here is editable_scene's own default, NOT
            // MultiPlateSceneLayout's grid position for this plate --
            // EditableSceneLayout::setActiveBuildPlate() always re-centers
            // whichever plate is active at world origin (see its
            // m_plateOffset derivation), independent of where that same
            // plate happened to sit in the grid a moment ago.
            if (leftDoubleClicked && haveClickHit && clickHit.hit && !clickHit.buildPlateId.empty()
                && m_viewportController->activeId() == "multi_plate_scene")
            {
                auto* project = m_navigation->resolveOrDefaultProject(*m_workspaceStore);
                domain::v1::BuildPlate* targetPlate = nullptr;
                if (project)
                {
                    for (auto* p : project->buildPlates)
                        if (p && p->Id == clickHit.buildPlateId) { targetPlate = p; break; }
                }

                if (targetPlate)
                {
                    beginSwitchToEditable(targetPlate);
                }
            }
        }


        /*   }
          else if (m_buildPlateRenderer->isLoaded())
          {
              m_buildPlateRenderer->setRegistry(this->m_registry);
              m_buildPlateRenderer->setViewportController(*m_viewportController);
              m_buildPlateRenderer->renderWindow();

              renderGizmoOverlay(viewportTopLeft, avail);
          }
          else
          {
              ImGui::TextDisabled("Select an asset to preview.");
          }*/
    }
    void sectionHeader(const char* title)
    {
        ImGui::Spacing();
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        float  w = ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddRectFilled(
            p0, ImVec2(p0.x + w, p0.y + 26.0f),
            ImGui::GetColorU32(ImVec4(1, 1, 1, 0.05f)), 3.0f);
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 6.0f, p0.y + 5.0f));
        ImGui::TextUnformatted(title);
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + 32.0f));
        ImGui::Spacing();
    }

    void readOnlyRow(const char* key, const std::string& value)
    {
        if (value.empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text,
            ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextUnformatted(key);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextWrapped("%s", value.c_str());
        ImGui::Spacing();
    }
};




// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
extern "C" __declspec(dllexport)
IUiModule* pistachio_create_ui_module() { return new SlicerCorePlugin(); }

extern "C" __declspec(dllexport)
void pistachio_destroy_ui_module(IUiModule* m) { delete m; }

static const UiPluginManifestV1 g_manifest = {
    sizeof(UiPluginManifestV1), 1,
    "pistachio.slicer_core", "Pistachio Slicer Core", "0.1.0", "Slicer"
};

extern "C" __declspec(dllexport)
const UiPluginManifestV1* pistachio_get_ui_manifest() { return &g_manifest; }