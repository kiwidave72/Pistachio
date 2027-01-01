#ifdef _WIN32
#include <windows.h>
#endif

#include "rootstock/core/ServiceModuleApi.h"
#include "rootstock/core/TaskRunner.h"
#include "rootstock/core/IApplication.h"
#include "rootstock/core/ServiceRegistry.h"
#include "core/ParallelFor.h"
#include "ports/ISlicingEngine.h"
#include "ports/ProjectProfiles.h"

#include "domain/ModelCache.h"
#include "domain/WorkspaceStore.h"
#include "domain/ToolpathStore.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"
#include "adapters/plugins/ToolpathEnginePlugin/ImportPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/MotionSettings.h"
#include "adapters/plugins/ToolpathEnginePlugin/SlicerSettings.h"
#include "adapters/plugins/ToolpathEnginePlugin/ValidationPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/AccelerationPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/SlicingPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/ExtractionPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/TopologyPhase.h"

#include "adapters/plugins/ToolpathEnginePlugin/TopologyRepairPhase.h"

#include "adapters/plugins/ToolpathEnginePlugin/LayerBitmapDebug.h"

#include "adapters/plugins/ToolpathEnginePlugin/WallGenerationPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/RectilinearInfillStrategy.h"
#include "adapters/plugins/ToolpathEnginePlugin/InfillRegionPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/SolidLayersPhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/BridgePhase.h"
#include "adapters/plugins/ToolpathEnginePlugin/FlowAndSpeedPhase.h"

#include "domain/ToolpathSerialization.h"
#include "domain/ToolpathBinaryIO.h"
#include "domain/WallGenerationResult.h"



#include <cstdio>
#include <algorithm>
#include <memory>
#include <atomic>
#include <exception>
#include <stdexcept>
#include <string>

// -----------------------------------------------------------------------
// ToolpathEnginePlugin
//
// Skeleton only � no P0-P6 pipeline logic yet. Proves the plugin loads
// and can resolve the services it will actually need (ModelCache,
// WorkspaceStore) before any real algorithm code is written, same
// discipline used for pistachio_service_stub.
// -----------------------------------------------------------------------

#ifdef _WIN32
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
        printf("[ToolpathEngine] DllMain DLL_PROCESS_ATTACH\n");
    else if (ul_reason_for_call == DLL_PROCESS_DETACH)
        printf("[ToolpathEngine] DllMain DLL_PROCESS_DETACH\n");
    return TRUE;
}
#endif

namespace
{
    // The infill strategy that the slicer.infill setting names, or null if
    // there is none by that name. Only rectilinear exists so far.
    std::unique_ptr<ports::IInfillStrategy> makeInfillStrategy(const std::string& id)
    {
        auto rectilinear = std::make_unique<kinetica::RectilinearInfillStrategy>();
        if (id == rectilinear->id()) return rectilinear;
        return nullptr;
    }

    std::string infillStrategyId(const ports::IConfigPort& config)
    {
        return ports::getConfig<std::string>(config, "slicer.Settings", "slicer.infill");
    }

    std::string unknownInfillMessage(const std::string& id)
    {
        return "There is no infill strategy called \"" + id + "\", check the Infill setting";
    }

    // Holds all per-run pipeline state. Owned via shared_ptr and captured
    // BY VALUE into every step lambda, so its lifetime spans the async
    // TaskGroup run regardless of when start() itself returns.
    // (Previously these were locals in start() captured by reference
    // -- submit() is async, so start's stack frame was gone by the
    // time later steps ran, and steps were writing through dangling
    // references into reclaimed stack memory. That's what caused the
    // STATUS_STACK_BUFFER_OVERRUN / heap corruption on step 1's move-assign.)
    struct InstanceWallData
    {
        // Per-layer wall results for one model instance, same indexing as
        // topologized[instIdx].topology.layers. Bridges the Wall Generation
        // step to the Infill step.
        std::vector<domain::v1::WallGenerationResult> wallResults;
    };

    struct PipelineContext
    {
        std::vector<domain::v1::UnifiedGeometry> geometry;
        std::vector<kinetica::ValidatedGeometry> validated;
        std::vector<kinetica::AcceleratedGeometry> accelerated;
        std::vector<kinetica::SlicedGeometry> sliced;
        std::vector<kinetica::ExtractedGeometry> extracted;
        std::vector<kinetica::TopologizedGeometry> topologized;
        kinetica::TopologyRepairResult repairResult;
        std::vector<InstanceWallData> wallData;
        domain::v1::Toolpath toolpath;
        kinetica::MotionSettings motion;
        std::string plateName;
        std::vector<domain::v1::SlicedPart> parts;

        // Of this run, so that they can't change halfway.
        std::shared_ptr<ports::IConfigPort> config;

        // Why the run failed, if a step knows.
        std::string problem;
    };
}

class ToolpathEnginePlugin final : public IServiceModule, private ports::ISlicingEngine
{
public:
    ToolpathEnginePlugin() = default;
    ~ToolpathEnginePlugin() override = default;

    void onLoad(core::IApplication& app) override
    {
        printf("[ToolpathEngine] onLoad\n");

        m_modelCache = app.services().resolve<domain::v1::ModelCache>();
        m_config = app.services().resolve<ports::IConfigPort>();
        m_eventBus = app.services().resolve<ports::IEventBus>();
        m_taskRunner = app.services().resolve<TaskRunner>();

        printf("[ToolpathEngine] resolved ModelCache=%p IConfigPort=%p IEventBus=%p\n",
            (void*)m_modelCache, (void*)m_config, (void*)m_eventBus);

        m_toolPathStore = app.services().resolve<domain::v1::ToolpathStore>();


        if (m_config) kinetica::registerSlicerSettings(*m_config);

        if (m_eventBus && m_modelCache && m_config && m_taskRunner)
        {
            // Called by ports::ISliceService.
            app.services().registerService<ports::ISlicingEngine>(this);
        }

        printf("[ToolpathEngine] onLoad done\n");
    }

    void onUnload(core::IApplication& app) override
    {
        printf("[ToolpathEngine] onUnload\n");
        app.services().unregisterService<ports::ISlicingEngine>(this);
    }



private:
    domain::v1::ModelCache* m_modelCache = nullptr;
    domain::v1::ToolpathStore* m_toolPathStore = nullptr;
    ports::IConfigPort* m_config = nullptr;
    ports::IEventBus* m_eventBus = nullptr;
    TaskRunner* m_taskRunner = nullptr;

    // ports::ISlicingEngine
    void start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) override
    {
        start(store, buildPlateId, nullptr);
    }

    // Without onResult, the toolpath goes to the ToolpathStore.
    void start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        ports::SliceCallback onResult) override
    {
        domain::v1::BuildPlate* plate = nullptr;

        store.read([&](const domain::v1::Workspace& ws)
            {
                for (auto* project : ws.projects)
                {
                    if (!project) continue;
                    for (auto* bp : project->buildPlates)
                    {
                        if (bp && bp->Id == buildPlateId) { plate = bp; return; }
                    }
                }
            });

        if (!plate)
        {
            printf("[ToolpathEngine] start: no BuildPlate found for id '%s'\n", buildPlateId.c_str());
            if (onResult) onResult({ "the build plate does not exist", {} });
            return;
        }

        printf("[ToolpathEngine] start: running P0 against plate '%s' (%zu instances)\n",
            buildPlateId.c_str(), plate->modelInstances.size());

        // Heap-allocated, ref-counted pipeline state -- see PipelineContext
        // comment above for why this replaced stack locals + reference
        // captures. Every step captures [this, plate, ctx] / [this, ctx]
        // (ctx by value: cheap shared_ptr copy) and reads/writes ctx->xxx.
        auto ctx = std::make_shared<PipelineContext>();
        ctx->plateName = plate->name;
        ctx->config = ports::settingsForPlate(*m_config, store, buildPlateId);

        m_taskRunner->group("Slicing Pipeline")
            .sequential()
            .stopOnFailure(true)
            .step("Import Phase", [this, plate, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    // Checked before any work, so that the reason can be shown.
                    try
                    {
                        ctx->motion = kinetica::readMotionSettings(*ctx->config);

                        const std::string infillId = infillStrategyId(*ctx->config);
                        if (!makeInfillStrategy(infillId))
                            throw std::runtime_error(unknownInfillMessage(infillId));
                    }
                    catch (const std::exception& e)
                    {
                        printf("[ToolpathEngine] can't slice: %s\n", e.what());
                        ctx->problem = e.what();
                        progress->setMessage(e.what());
                        progress->failed = true;
                        return;
                    }

                    kinetica::ImportPhase importPhase(*m_modelCache, *ctx->config);
                    ctx->geometry = importPhase.run(plate);
                    ctx->parts = importPhase.slicedParts(plate);
                    printf("[ToolpathEngine] P0 produced %zu UnifiedGeometry objects\n", ctx->geometry.size());
                })
            .step("Validation Phase", [this, ctx](std::shared_ptr<TaskProgress> progress) {

            kinetica::ValidationPhase validationPhase;
            ctx->validated = validationPhase.run(std::move(ctx->geometry));
            int cleanCount = 0;
            for (auto& v : ctx->validated)
                if (v.report.isClean()) ++cleanCount;

            printf("[ToolpathEngine] P1 complete: %d/%zu instances clean\n", cleanCount, ctx->validated.size());
                })
            .step("Acceleration Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    kinetica::AccelerationPhase accelerationPhase(*ctx->config);
                    ctx->accelerated = accelerationPhase.run(std::move(ctx->validated));

                    printf("[ToolpathEngine] P2 complete: %zu instances accelerated\n", ctx->accelerated.size());
                })
            .step("Slicing Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    kinetica::SlicingPhase slicingPhase(*ctx->config);
                    ctx->sliced = slicingPhase.run(std::move(ctx->accelerated));

                    printf("[ToolpathEngine] P3 complete: %zu instances sliced\n", ctx->sliced.size());
                })
            .step("Extraction Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    kinetica::ExtractionPhase extractionPhase;
                    ctx->extracted = extractionPhase.run(std::move(ctx->sliced));

                    printf("[ToolpathEngine] P4 complete: %zu instances extracted\n", ctx->extracted.size());
                    if (!ctx->extracted.empty())
                        printf("[ToolpathEngine]   instance 0 has %zu layers\n", ctx->extracted[0].layers.size());
                })
            .step("Topology Phase", [this, ctx](std::shared_ptr<TaskProgress> progress) {

            kinetica::TopologyPhase topologyPhase;
            ctx->topologized = topologyPhase.run(ctx->extracted);

            printf("[ToolpathEngine] P5 complete: %zu instances topologized\n", ctx->topologized.size());
                })
            .step("Topology Repair Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    kinetica::TopologyRepairPhase topologyRepairPhase;
                    ctx->repairResult = topologyRepairPhase.run(std::move(ctx->topologized));
                    ctx->topologized = std::move(ctx->repairResult.geometry);

                    printf("[ToolpathEngine] P5R complete: %d repaired, %d flagged-but-not-repaired\n",
                        ctx->repairResult.report.totalRepaired, ctx->repairResult.report.totalFlaggedNotRepaired);
                })
            .step("Wall Generation Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    // Flatten (instance, layer) into one index space so a single
                    // parallelFor call load-balances across ALL instances at once,
                    // instead of one parallelFor per instance run back-to-back.
                    // The old per-instance loop meant the pool sat idle between
                    // instances and a plate with mixed part sizes (one big part,
                    // several small ones) never got to work on the small parts'
                    // layers while the big part's layers were still in flight.
                    struct WorkItem { size_t instIdx; size_t layerIdx; };
                    std::vector<WorkItem> workItems;

                    size_t totalLayers = 0;
                    for (auto& topoInst : ctx->topologized)
                        totalLayers += topoInst.topology.layers.size();
                    workItems.reserve(totalLayers);

                    ctx->wallData.clear();
                    ctx->wallData.resize(ctx->topologized.size());

                    for (size_t instIdx = 0; instIdx < ctx->topologized.size(); ++instIdx)
                    {
                        auto& layers = ctx->topologized[instIdx].topology.layers;
                        ctx->wallData[instIdx].wallResults.resize(layers.size());
                        for (size_t layerIdx = 0; layerIdx < layers.size(); ++layerIdx)
                            workItems.push_back({ instIdx, layerIdx });
                    }

                    std::atomic<size_t> completed{ 0 };
                    progress->fraction.store(totalLayers > 0 ? 0.f : 1.f);
                    progress->setMessage(totalLayers > 0
                        ? ("Processing 0 / " + std::to_string(totalLayers))
                        : "No layers to process");

                    auto parallelTiming = core::parallelFor(workItems.size(), [&](size_t start, size_t end)
                        {
                            // Fresh instance per chunk � rule #3, sidesteps the "is this class
                            // genuinely stateless between calls" question entirely rather than
                            // needing to prove it.
                            kinetica::WallGenerationPhase wallGenerationPhase(*ctx->config);

                            for (size_t w = start; w < end; ++w)
                            {
                                const WorkItem& item = workItems[w];
                                auto& layers = ctx->topologized[item.instIdx].topology.layers;
                                ctx->wallData[item.instIdx].wallResults[item.layerIdx] =
                                    wallGenerationPhase.run(layers[item.layerIdx]);

                                // Progress: safe from any worker thread -- fraction is atomic,
                                // setMessage is separately mutex-guarded. totalLayers counts
                                // work units (instance-layers), not distinct Z-heights.
                                size_t done = completed.fetch_add(1, std::memory_order_relaxed) + 1;
                                progress->fraction.store(
                                    totalLayers > 0 ? static_cast<float>(done) / static_cast<float>(totalLayers) : 1.f,
                                    std::memory_order_relaxed);
                                progress->setMessage("Processing " + std::to_string(done) + " / " + std::to_string(totalLayers));
                            }
                        });

                    printf("[ToolpathEngine] P6a wall generation (parallel, %zu instances flattened): %.1fms\n",
                        ctx->topologized.size(), parallelTiming.milliseconds);
                })
            .step("Infill Phase", [this, ctx](std::shared_ptr<TaskProgress> progress)
                {
                    size_t maxLayerCount = 0;
                    size_t totalLayers = 0;
                    for (auto& topoInst : ctx->topologized)
                    {
                        maxLayerCount = (std::max)(maxLayerCount, topoInst.topology.layers.size());
                        totalLayers += topoInst.topology.layers.size();
                    }

                    const std::string infillId = infillStrategyId(*ctx->config);
                    if (!makeInfillStrategy(infillId))
                    {
                        printf("[ToolpathEngine] can't fill: %s\n", unknownInfillMessage(infillId).c_str());
                        ctx->problem = unknownInfillMessage(infillId);
                        progress->setMessage(ctx->problem);
                        progress->failed = true;
                        return;
                    }

                    domain::v1::Toolpath& toolpath = ctx->toolpath;
                    toolpath.layers.resize(maxLayerCount);

                    // Same flattening as Wall Generation Phase above: one work-item
                    // list spanning every instance's layers, one parallelFor call,
                    // so the pool load-balances across the whole plate instead of
                    // draining one instance at a time. Each work item still writes
                    // to its own indexed slot in instanceLayers[instIdx][layerIdx] --
                    // no shared mutable state between chunks, same safety property
                    // as before.
                    struct WorkItem { size_t instIdx; size_t layerIdx; };
                    std::vector<WorkItem> workItems;
                    workItems.reserve(totalLayers);

                    std::vector<std::vector<domain::v1::ToolpathLayer>> instanceLayers(ctx->topologized.size());
                    for (size_t instIdx = 0; instIdx < ctx->topologized.size(); ++instIdx)
                    {
                        auto& layers = ctx->topologized[instIdx].topology.layers;
                        instanceLayers[instIdx].resize(layers.size());
                        for (size_t layerIdx = 0; layerIdx < layers.size(); ++layerIdx)
                            workItems.push_back({ instIdx, layerIdx });
                    }

                    // What is filled how, for every layer first: a bridge depends on
                    // the layer below it.
                    std::vector<std::vector<domain::v1::InfillRegion>> regions(ctx->topologized.size());
                    for (size_t instIdx = 0; instIdx < regions.size(); ++instIdx)
                        regions[instIdx].resize(ctx->topologized[instIdx].topology.layers.size());
                    core::parallelFor(workItems.size(), [&](size_t start, size_t end)
                        {
                            const kinetica::SolidLayersPhase solidLayers(*ctx->config);
                            for (size_t w = start; w < end; ++w)
                            {
                                const WorkItem& item = workItems[w];
                                const auto& walls = ctx->wallData[item.instIdx].wallResults;
                                auto& region = regions[item.instIdx][item.layerIdx];
                                region = kinetica::InfillRegionPhase::run(walls[item.layerIdx]);
                                solidLayers.run(walls, item.layerIdx, region);
                            }
                        });
                    core::parallelFor(regions.size(), [&](size_t start, size_t end)
                        {
                            const kinetica::BridgePhase bridges(*ctx->config);
                            for (size_t instIdx = start; instIdx < end; ++instIdx)
                                bridges.run(ctx->wallData[instIdx].wallResults, regions[instIdx]);
                        });

                    std::atomic<size_t> completed{ 0 };
                    progress->fraction.store(totalLayers > 0 ? 0.f : 1.f);
                    progress->setMessage(totalLayers > 0
                        ? ("Processing 0 / " + std::to_string(totalLayers))
                        : "No layers to process");

                    auto parallelTiming = core::parallelFor(workItems.size(), [&](size_t start, size_t end)
                        {
                            // Fresh instance per chunk, like the walls above.
                            const auto infillStrategy = makeInfillStrategy(infillId);
                            const kinetica::SolidLayersPhase solidLayers(*ctx->config);
                            const kinetica::BridgePhase bridges(*ctx->config);

                            for (size_t w = start; w < end; ++w)
                            {
                                const WorkItem& item = workItems[w];
                                auto& topoLayer = ctx->topologized[item.instIdx].topology.layers[item.layerIdx];
                                auto& wallResult = ctx->wallData[item.instIdx].wallResults[item.layerIdx];

                                domain::v1::ToolpathLayer tpLayer;
                                tpLayer.z = topoLayer.z;
                                tpLayer.segments = wallResult.segments;

                                const auto& infillRegion = regions[item.instIdx][item.layerIdx];
                                auto bridgeSegments = bridges.fill(infillRegion, topoLayer.z);
                                tpLayer.segments.insert(tpLayer.segments.end(), bridgeSegments.begin(), bridgeSegments.end());

                                auto solidSegments = solidLayers.fill(infillRegion, topoLayer.layerIndex, topoLayer.z);
                                tpLayer.segments.insert(tpLayer.segments.end(), solidSegments.begin(), solidSegments.end());

                                auto infillSegments = infillStrategy->generate(infillRegion, topoLayer.layerIndex, topoLayer.z, *ctx->config);
                                tpLayer.segments.insert(tpLayer.segments.end(), infillSegments.begin(), infillSegments.end());

                                instanceLayers[item.instIdx][item.layerIdx] = std::move(tpLayer);   // indexed write, unique per work item � safe, no shared mutable state

                                // Progress: same pattern as Wall Generation step above.
                                size_t done = completed.fetch_add(1, std::memory_order_relaxed) + 1;
                                progress->fraction.store(
                                    totalLayers > 0 ? static_cast<float>(done) / static_cast<float>(totalLayers) : 1.f,
                                    std::memory_order_relaxed);
                                progress->setMessage("Processing " + std::to_string(done) + " / " + std::to_string(totalLayers));
                            }
                        });

                    printf("[ToolpathEngine] P6b infill (parallel, %zu instances flattened): %.1fms\n",
                        ctx->topologized.size(), parallelTiming.milliseconds);

                    // Merge (append) each instance's segments into the shared
                    // toolpath � sequential, after the parallel section, unchanged
                    // logic � not a write/overwrite, so multiple parts at the same
                    // layer index both end up represented.
                    for (size_t instIdx = 0; instIdx < instanceLayers.size(); ++instIdx)
                    {
                        auto& layers = instanceLayers[instIdx];
                        for (size_t i = 0; i < layers.size(); ++i)
                        {
                            if (toolpath.layers[i].segments.empty())
                                toolpath.layers[i].z = layers[i].z;
                            toolpath.layers[i].segments.insert(
                                toolpath.layers[i].segments.end(),
                                layers[i].segments.begin(),
                                layers[i].segments.end());
                        }
                    }
                })
            .step("Flow and Speed Phase", [this, ctx, toStore = !onResult](std::shared_ptr<TaskProgress> progress)
                {
                    kinetica::FlowAndSpeedPhase(ctx->motion).run(ctx->toolpath);

                    if (toStore && m_toolPathStore)
                        m_toolPathStore->set(ctx->toolpath, ctx->plateName, ctx->parts);   // publishes "toolpath.updated" internally, no payload needed
                })
            .completed([this, ctx, onResult](bool success) {
            if (onResult)
            {
                if (!success && ctx->problem.empty()) ctx->problem = "slicing failed, see the log";
                onResult({ ctx->problem, std::move(ctx->toolpath) });
            }
            else if (success)
            {
                printf("[ToolpathEngine] slicing completed successfully\n");
                m_eventBus->publish("toolpathStore.updated", "");
            }
            else
            {
                printf("[ToolpathEngine] slicing failed\n");
            }
                })
            .submit();


        //auto extractedCopy = ctx->extracted;        // full copies � safe, nothing else will touch these again
        //auto topologizedCopy = ctx->topologized;
        //auto toolpathCopy = ctx->toolpath;
        //m_taskRunner->submit(
        //    [extractedCopy, topologizedCopy, toolpathCopy](std::shared_ptr<TaskProgress>) {
        //        kinetica::LayerBitmapDebug::writeRunReport(extractedCopy, topologizedCopy, "C:\\temp\\layer_debug");

        //        //domain::v1::saveToolpathToFile(toolpathCopy, "C:\\temp\\layer_debug\\toolpath.json");
        //        domain::v1::saveToolpathBinary(toolpathCopy, "C:\\temp\\layer_debug\\toolpath.bin");
        //        //for (size_t i = 0; i < toolpathCopy.layers.size(); ++i)
        //        //   kinetica::LayerBitmapDebug::dumpToolpathLayer(toolpathCopy.layers[i], (int)i, "C:\\temp\\layer_debug", "wall_test", 1024);
        //        //kinetica::LayerBitmapDebug::dumpAllTopologyLayers(topologizedCopy, "C:\\temp\\layer_debug");
        //        //kinetica::LayerBitmapDebug::dumpAllChainLayers(extractedCopy, "C:\\temp\\layer_debug");

        //    },
        //    "Debug PNG dump", false, false, false);

    }


};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
extern "C" __declspec(dllexport)
IServiceModule* rootstock_create_service_module()
{
    printf("[ToolpathEngine] rootstock_create_service_module called\n");
    return new ToolpathEnginePlugin();
}

extern "C" __declspec(dllexport)
void rootstock_destroy_service_module(IServiceModule* m) { delete m; }

static const ServicePluginManifestV1 g_manifest = {
    sizeof(ServicePluginManifestV1), 1,
    "pistachio.toolpath_engine", "Toolpath Engine", "0.1.0", "Slicer"
};

extern "C" __declspec(dllexport)
const ServicePluginManifestV1* rootstock_get_service_manifest() { return &g_manifest; }