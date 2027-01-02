#include "adapters/plugins/ApplicationPlugin/AssemblyService.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/loaders/StepArchive.h"
#include "adapters/scanning/FileHash.h"
#include "core/PathEncoding.h"
#include "rootstock/core/TaskRunner.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using domain::v1::Mesh;
using ports::Assembly;
using ports::ComponentCombination;
using ports::PartInFile;

struct AssemblyService::Job
{
    std::atomic<bool> isStopped{ false };
    std::shared_ptr<TaskProgress> progress;
};

namespace {

    constexpr const char* k_namespace = "pistachio.assembly";
    constexpr const char* k_printerKey = "printer";
    constexpr const char* k_excludedKey = "excludedRepositories";

    bool isSamePlace(const glm::dmat4& a, const glm::dmat4& b)
    {
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 3; ++row)
                if (std::abs(a[column][row] - b[column][row]) > 1e-3) return false;
        return true;
    }

    // Empty if it is not in this mesh.
    std::vector<int> findPart(const Mesh& mesh, const PartInFile& wanted)
    {
        std::vector<int> found;
        for (int i = 0; i < static_cast<int>(mesh.parts.size()); ++i)
        {
            const auto& part = mesh.parts[i];
            if (part.name != wanted.name || !isSamePlace(part.placement, wanted.placement)) continue;
            // The mesh has no part for the whole file.
            if (part.parent >= 0 && mesh.parts[part.parent].name != wanted.parent) continue;
            found.push_back(i);
        }
        return found;
    }

    struct Loaded
    {
        std::shared_ptr<Mesh> mesh;
        std::string problem;
    };

    Loaded loadFile(const std::string& path, const core::ServiceRegistry& services)
    {
        const auto systemPath = core::toSystemPath(path);
        if (!systemPath) return { nullptr, "Pistachio can't read the characters in its path" };

        const std::string hash = adapters::scanning::hashOfFile(fs::u8path(path));
        if (hash.empty()) return { nullptr, "it can't be opened" };
        // Not the one of the workspace, which would keep these big meshes.
        domain::v1::ModelCache cache;
        Loaded loaded;
        loaded.mesh = adapters::loadPartMesh(*systemPath, hash, cache, services, &loaded.problem);
        return loaded;
    }

    std::string fileName(const std::string& path)
    {
        return fs::u8path(path).filename().u8string();
    }

    std::vector<std::string> filesOf(const ComponentCombination& combination)
    {
        std::vector<std::string> files;
        for (const auto& mate : combination.mates) files.push_back(mate.file);
        return files;
    }

    ports::AssemblyFile placed(const std::string& path, const std::shared_ptr<Mesh>& mesh, const glm::dmat4& placement)
    {
        const glm::dmat4 toFile = glm::translate(glm::dmat4(1.0), glm::dvec3(mesh->originInFile));
        return { path, mesh, glm::mat4(placement * toFile), {} };
    }

}

AssemblyService::AssemblyService(ports::IRepositoryService& repositories, ports::IConfigPort& config, TaskRunner& taskRunner,
    const core::ServiceRegistry& services)
    : m_repositories(repositories), m_config(config), m_taskRunner(taskRunner), m_services(services)
{
}

AssemblyService::~AssemblyService() = default;

void AssemblyService::run(Work work, const std::string& label, std::function<void(Job&)> task, std::function<void()> finished)
{
    m_assembly.work = work;
    m_assembly.problem.clear();
    m_job = std::make_shared<Job>();
    auto problem = std::make_shared<std::string>();
    m_taskRunner.group("Assembly")
        .sequential()
        .step(label, [job = m_job, task = std::move(task), problem](std::shared_ptr<TaskProgress> progress)
            {
                job->progress = progress;
                try
                {
                    task(*job);
                }
                catch (const std::exception& error)
                {
                    *problem = error.what();
                }
            })
        .completed([this, finished = std::move(finished), problem](bool)
            {
                m_assembly.work = Work::None;
                m_assembly.workFile.clear();
                m_job.reset();
                if (problem->empty()) finished();
                else m_assembly.problem = "Something went wrong: " + *problem;
                continueWithWanted();
            })
        .submit();
}

void AssemblyService::continueWithWanted()
{
    if (isBusy()) return;
    if (!m_wantedPrinter.empty())
    {
        m_wantedCombination.reset();
        readPrinter();
    }
    else if (m_wantedCombination) load(*std::exchange(m_wantedCombination, std::nullopt));
    else if (m_wantsLibrary) refreshLibrary();
    else if (m_wantsToolheads) find();
}

void AssemblyService::start()
{
    if (m_isStarted) return;
    m_isStarted = true;
    m_wantsLibrary = true;

    const nlohmann::json printer = m_config.get(k_namespace, k_printerKey);
    std::error_code ignored;
    if (printer.is_string() && fs::exists(fs::u8path(printer.get<std::string>()), ignored))
        openPrinter(printer.get<std::string>());
    continueWithWanted();
}

void AssemblyService::refreshLibrary()
{
    m_wantsLibrary = true;
    if (isBusy()) return;
    m_wantsLibrary = false;

    std::vector<std::string> folders;
    for (const auto& info : m_repositories.repositories()) folders.push_back(info.repository.folder);
    auto files = std::make_shared<std::vector<std::string>>();
    run(Work::LookingForFiles, "Looking for STEP files", [folders, files](Job&)
        {
            for (const std::string& folder : folders)
                for (const fs::path& file : adapters::findStepFiles(fs::u8path(folder))) files->push_back(file.u8string());
            // A repository can be inside a folder that is on the list too.
            std::sort(files->begin(), files->end());
            files->erase(std::unique(files->begin(), files->end()), files->end());
        },
        [this, files]()
        {
            m_assembly.libraryFiles = std::move(*files);
            m_assembly.hasLibraryFiles = true;

            std::map<std::string, int> counts;
            for (const std::string& file : m_assembly.libraryFiles)
                if (const auto* source = sourceOf(file)) ++counts[source->repository.id];
            const std::set<std::string> excluded = excludedSources();
            m_assembly.sources.clear();
            for (const auto& info : m_repositories.repositories())
                if (const auto& repository = info.repository; counts.count(repository.id))
                    m_assembly.sources.push_back({ repository.id, repository.name, counts[repository.id], excluded.count(repository.id) == 0 });
        });
}

void AssemblyService::openPrinter(const std::string& path)
{
    m_wantedPrinter = path;
    stopFinding();
    continueWithWanted();
}

void AssemblyService::readPrinter()
{
    const std::string path = std::exchange(m_wantedPrinter, std::string());
    m_assembly.workFile = path;
    auto loaded = std::make_shared<Loaded>();
    run(Work::ReadingPrinter, "Reading " + fileName(path),
        [path, loaded, &services = m_services](Job&) { *loaded = loadFile(path, services); },
        [this, path, loaded]()
        {
            if (!loaded->mesh)
            {
                // What was open stays.
                m_assembly.problem = "Can't open " + fileName(path) + ": " + loaded->problem;
                return;
            }
            m_config.set(k_namespace, k_printerKey, path);
            m_config.save();

            m_meshes = { { path, loaded->mesh } };
            m_assembly.printer = path;
            m_assembly.hasFound = false;
            m_assembly.found = {};
            m_assembly.replacedParts.clear();
            put(Assembly::k_asInFile);
            m_wantsToolheads = true;
            m_wantsLibrary = !m_assembly.hasLibraryFiles;
        });
}

void AssemblyService::setSourceIncluded(const std::string& id, bool isIncluded)
{
    std::set<std::string> excluded = excludedSources();
    if (isIncluded) excluded.erase(id);
    else excluded.insert(id);
    m_config.set(k_namespace, k_excludedKey, std::vector<std::string>(excluded.begin(), excluded.end()));
    m_config.save();
    for (auto& source : m_assembly.sources)
        if (source.id == id) source.isIncluded = isIncluded;

    const bool isFinding = m_assembly.work == Work::FindingToolheads && !m_job->isStopped;
    if (!isFinding && !m_wantsToolheads && !m_assembly.hasFound) return;
    if (isFinding) stopFinding();
    m_wantsToolheads = true;
    continueWithWanted();
}

std::set<std::string> AssemblyService::excludedSources() const
{
    std::set<std::string> ids;
    const nlohmann::json saved = m_config.get(k_namespace, k_excludedKey);
    if (saved.is_array())
        for (const auto& id : saved)
            if (id.is_string()) ids.insert(id.get<std::string>());
    return ids;
}

void AssemblyService::findToolheads()
{
    m_wantsLibrary = m_wantsToolheads = true;
    continueWithWanted();
}

void AssemblyService::stopFinding()
{
    m_wantsToolheads = false;
    if (m_job) m_job->isStopped = true;
}

void AssemblyService::find()
{
    m_wantsToolheads = false;
    if (m_assembly.printer.empty()) return;
    auto* resolver = m_services.resolve<ports::IComponentResolver>();
    const auto printer = core::toSystemPath(m_assembly.printer);
    if (!resolver || !printer)
    {
        m_assembly.problem = resolver ? "Pistachio can't read the characters in the path of the printer"
            : "The ComponentResolver plugin is not loaded";
        return;
    }

    std::vector<std::string> files;
    std::error_code ignored;
    const std::set<std::string> excluded = excludedSources();
    for (const std::string& file : m_assembly.libraryFiles)
    {
        const auto* source = sourceOf(file);
        if (source && excluded.count(source->repository.id)) continue;
        const auto path = core::toSystemPath(file);
        if (path && !fs::equivalent(fs::u8path(file), fs::u8path(m_assembly.printer), ignored)) files.push_back(*path);
    }

    auto result = std::make_shared<ports::ComponentResolveResult>();
    run(Work::FindingToolheads, "Finding toolheads that fit", [resolver, printer = *printer, files, result, &taskRunner = m_taskRunner](Job& job)
        {
            *result = resolver->resolve(printer, files, [&](const std::string& file, double done)
                {
                    job.progress->setMessage(fs::path(file).filename().u8string());
                    job.progress->fraction = static_cast<float>(done);
                    return !job.isStopped && !taskRunner.isShuttingDown();
                });
        },
        [this, result]()
        {
            if (result->isStopped) return;
            if (!result->problem.empty())
            {
                m_assembly.problem = "Can't find toolheads: " + result->problem;
                return;
            }
            // Another list, in which the numbers mean something else. What was shown
            // stays, if it is in there.
            m_wantedCombination.reset();
            if (m_assembly.shown >= 0)
            {
                const auto before = filesOf(m_assembly.found.combinations[m_assembly.shown]);
                const auto& now = result->combinations;
                const auto same = std::find_if(now.begin(), now.end(), [&](const ComponentCombination& c) { return filesOf(c) == before; });
                if (same != now.end()) m_wantedCombination = static_cast<int>(same - now.begin());
            }
            m_assembly.found = std::move(*result);
            m_assembly.hasFound = true;

            const Mesh& mesh = *m_meshes.at(m_assembly.printer);
            std::set<int> replaced;
            for (const PartInFile& part : m_assembly.found.replacedParts)
                for (const int i : findPart(mesh, part)) replaced.insert(i);
            m_assembly.replacedParts.assign(replaced.begin(), replaced.end());
            put(Assembly::k_asInFile);
        });
}

void AssemblyService::show(int combination)
{
    const int count = m_assembly.hasFound ? static_cast<int>(m_assembly.found.combinations.size()) : 0;
    if (combination < Assembly::k_asInFile || combination >= count || m_assembly.printer.empty()) return;
    m_wantedCombination = combination;
    continueWithWanted();
}

void AssemblyService::load(int combination)
{
    std::vector<std::string> missing;
    if (combination >= 0)
        for (const auto& mate : m_assembly.found.combinations[combination].mates)
            if (!m_meshes.count(mate.file)) missing.push_back(mate.file);
    if (missing.empty())
    {
        put(combination);
        return;
    }

    m_assembly.workFile = missing.back();   // the toolhead, or else what it goes on
    auto loaded = std::make_shared<std::map<std::string, Loaded>>();
    run(Work::LoadingToolhead, "Reading " + fileName(missing.back()), [missing, loaded, &services = m_services](Job&)
        {
            for (const std::string& path : missing) (*loaded)[path] = loadFile(path, services);
        },
        [this, combination, loaded]()
        {
            for (auto& [path, file] : *loaded)
            {
                if (file.mesh) m_meshes[path] = file.mesh;
                else m_assembly.problem = "Can't open " + fileName(path) + ": " + file.problem;
            }
            if (m_assembly.problem.empty()) put(combination);
        });
}

// All of its files have been read.
void AssemblyService::put(int combination)
{
    m_assembly.files = { placed(m_assembly.printer, m_meshes.at(m_assembly.printer), glm::dmat4(1.0)) };
    if (combination >= 0)
    {
        m_assembly.files[0].hiddenParts.insert(m_assembly.replacedParts.begin(), m_assembly.replacedParts.end());
        for (const auto& mate : m_assembly.found.combinations[combination].mates)
        {
            auto file = placed(mate.file, m_meshes.at(mate.file), mate.placement);
            if (!mate.leftOut.name.empty())
                for (const int part : findPart(*file.mesh, mate.leftOut)) file.hiddenParts.insert(part);
            m_assembly.files.push_back(std::move(file));
        }
    }
    m_assembly.shown = combination;
    ++m_assembly.version;
}

void AssemblyService::setPartVisible(int file, int part, bool visible)
{
    if (file < 0 || file >= static_cast<int>(m_assembly.files.size())) return;
    auto& hidden = m_assembly.files[file].hiddenParts;
    if (visible) hidden.erase(part);
    else hidden.insert(part);
    ++m_assembly.version;
}

std::string AssemblyService::sourceName(const std::string& path) const
{
    const auto* source = sourceOf(path);
    return source ? source->repository.name : fs::u8path(path).stem().u8string();
}

const ports::RepositoryInfo* AssemblyService::sourceOf(const std::string& path) const
{
    const fs::path file = fs::u8path(path);
    const ports::RepositoryInfo* source = nullptr;
    size_t longest = 0;
    for (const auto& info : m_repositories.repositories())
    {
        const fs::path relative = file.lexically_relative(fs::u8path(info.repository.folder));
        if (relative.empty() || *relative.begin() == ".." || info.repository.folder.size() <= longest) continue;
        longest = info.repository.folder.size();
        source = &info;
    }
    return source;
}
