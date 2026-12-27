#include "adapters/plugins/AbTestPlugin/AbTestService.h"

#include "adapters/loaders/GcodeToolpathLoader.h"
#include "adapters/plugins/AbTestPlugin/ResultFile.h"
#include "adapters/plugins/AbTestPlugin/ToolpathComparison.h"
#include "domain/ToolpathBinaryIO.h"
#include "ports/IExternalSlicer.h"
#include "ports/ISliceService.h"
#include "rootstock/core/IConfigPort.h"
#include "rootstock/core/IEventBus.h"
#include "rootstock/core/ServiceRegistry.h"
#include "rootstock/core/TaskRunner.h"

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;

namespace {

    using Clock = std::chrono::steady_clock;

    double secondsSince(Clock::time_point start)
    {
        return std::chrono::duration<double>(Clock::now() - start).count();
    }

    std::string plateName(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
    {
        std::string name;
        store.read([&](const domain::v1::Workspace& ws)
            {
                for (const auto* project : ws.projects)
                {
                    if (!project) continue;
                    for (const auto* plate : project->buildPlates)
                        if (plate && plate->Id == buildPlateId) name = plate->name;
                }
            });
        return name;
    }

    // Runs a step of the test. If it throws, the task fails and the test ends.
    template<typename Work>
    TaskStep::Worker step(const std::shared_ptr<ports::AbTestResult>& result, Work work)
    {
        return [result, work](std::shared_ptr<TaskProgress> progress)
            {
                try
                {
                    work();
                }
                catch (const std::exception& e)
                {
                    result->problem = e.what();
                    progress->setMessage(e.what());
                    progress->failed = true;
                }
            };
    }

}

struct AbTestService::Run
{
    const domain::v1::WorkspaceStore& store;
    ports::AbTestRequest request;
    fs::path folder;
    nlohmann::json settings;
    Clock::time_point started = Clock::now();
    std::shared_ptr<ports::AbTestResult> result = std::make_shared<ports::AbTestResult>();
};

std::string AbTestService::start(const domain::v1::WorkspaceStore& store, const ports::AbTestRequest& request)
{
    auto& services = m_app.services();
    auto* slicer = services.resolve<ports::ISliceService>();
    auto* config = services.resolve<ports::IConfigPort>();
    if (m_running) return "An A/B test is still running";
    if (!slicer || !config || !services.isRegistered<TaskRunner>()) return "Can't start the A/B test, because a plugin is missing";
    if (request.gcodeFile.empty() && !services.isRegistered<ports::IExternalSlicer>())
        return "There is no other slicer to test against, because no plugin for one is loaded";
    if (request.folder.empty()) return "The A/B test needs a folder for its files";

    // Before slicing, which can take minutes.
    auto run = std::make_shared<Run>(Run{ store, request, fs::u8path(request.folder), abtest::slicingSettings(*config) });
    std::error_code error;
    fs::create_directories(run->folder, error);
    if (error) return "Could not make the folder " + request.folder + ": " + error.message();
    if (!request.gcodeFile.empty() && !fs::is_regular_file(fs::u8path(request.gcodeFile), error))
        return "There is no file " + request.gcodeFile;

    run->result->plateName = plateName(store, request.buildPlateId);
    run->result->folder = request.folder;
    run->result->a.name = "Pistachio";

    std::string problem = slicer->start(store, request.buildPlateId, [this, run](ports::SliceResult sliced)
        {
            run->result->a.seconds = secondsSince(run->started);
            if (!sliced.problem.empty())
            {
                run->result->problem = "Pistachio could not slice the plate: " + sliced.problem;
                finish(run);
                return;
            }
            run->result->a.toolpath = std::make_shared<const domain::v1::Toolpath>(std::move(sliced.toolpath));
            sliceWithOtherAndCompare(run);
        });
    m_running = problem.empty();
    return problem;
}

void AbTestService::sliceWithOtherAndCompare(const std::shared_ptr<Run>& run)
{
    const auto result = run->result;
    auto test = m_app.services().resolve<TaskRunner>()->group("A/B Test");
    test.sequential().stopOnFailure(true);

    if (run->request.gcodeFile.empty())
    {
        auto* other = m_app.services().resolve<ports::IExternalSlicer>();
        test.step(other->name(), step(result, [run, result, other]()
            {
                const auto start = Clock::now();
                const std::string gcode = (run->folder / "b.gcode").u8string();
                const ports::ExternalSliceResult sliced = other->slice(run->store, run->request.buildPlateId, gcode);
                if (!sliced.problem.empty()) throw std::runtime_error(sliced.problem);
                result->b.name = other->name();
                result->b.seconds = secondsSince(start);
                result->b.file = gcode;
                result->b.settingsFile = sliced.settingsFile;
            }));
    }
    else result->b.file = run->request.gcodeFile;

    test.step("Read G-code", step(result, [result]()
            {
                auto gcode = adapters::loaders::loadGcodeToolpath(fs::u8path(result->b.file));
                if (!gcode.generator.empty()) result->b.name = gcode.generator;
                result->b.printTime = gcode.printTime;
                result->b.filament = gcode.filament;
                result->b.toolpath = std::make_shared<const domain::v1::Toolpath>(std::move(gcode.toolpath));
            }))
        .step("Compare", step(result, [result]()
            {
                abtest::measure(result->a);
                abtest::measure(result->b);
                if (result->a.layers == 0) throw std::runtime_error("Pistachio gave an empty toolpath");
                abtest::compare(*result);
            }))
        .step("Save Result", step(result, [run, result]()
            {
                const fs::path toolpath = run->folder / "a.toolpath";
                result->a.file = toolpath.u8string();
                if (!domain::v1::saveToolpathBinary(*result->a.toolpath, toolpath.string()))
                    throw std::runtime_error("could not write " + result->a.file);
                abtest::saveResult(*result, run->settings, run->folder / "result.json");
            }))
        .completed([this, run](bool) { finish(run); })
        .submit();
}

void AbTestService::finish(const std::shared_ptr<Run>& run)
{
    const auto& problem = run->result->problem;
    printf("[AbTest] %s\n", problem.empty() ? "done" : problem.c_str());
    m_latest = run->result;
    m_running = false;
    if (auto* events = m_app.services().resolve<ports::IEventBus>()) events->publish("abtest.finished", "");
}
