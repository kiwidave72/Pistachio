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
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using domain::v1::Mesh;
using ports::Assembly;
using ports::ComponentCombination;
using ports::ComponentMod;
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
        std::string hash;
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
        loaded.hash = hash;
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

    bool isSameMod(const ComponentMod& a, const ComponentMod& b)
    {
        return a.file == b.file && a.part == b.part && a.toolhead == b.toolhead;
    }

    // What is in a saved assembly stays in the list, also if it was not found again.
    void addSaved(const ports::ComponentResolveResult& saved, ports::ComponentResolveResult& found)
    {
        for (const auto& combination : saved.combinations)
            if (std::none_of(found.combinations.begin(), found.combinations.end(),
                [&](const auto& c) { return filesOf(c) == filesOf(combination); })) found.combinations.push_back(combination);
        for (const ComponentMod& mod : saved.mods)
        {
            if (std::any_of(found.mods.begin(), found.mods.end(), [&](const ComponentMod& m) { return isSameMod(m, mod); })) continue;
            if (mod.seat && found.beams.size() != saved.beams.size()) continue;
            // They are in the order of their kinds.
            const auto last = std::find_if(found.mods.rbegin(), found.mods.rend(), [&](const ComponentMod& m) { return m.kind == mod.kind; });
            found.mods.insert(last.base() == found.mods.begin() ? found.mods.end() : last.base(), mod);
        }
    }

    // Then only one of them can be on it.
    bool isInSamePlace(const ComponentMod& a, const ComponentMod& b)
    {
        if (a.toolhead != b.toolhead) return false;
        if (!a.place.empty() && a.place == b.place) return true;
        for (const PartInFile& part : a.replaced)
            for (const PartInFile& other : b.replaced)
                if (part.name == other.name && part.parent == other.parent && isSamePlace(part.placement, other.placement)) return true;
        return false;
    }

    ports::AssemblyFile placed(const std::string& path, const std::shared_ptr<Mesh>& mesh, const glm::dmat4& placement)
    {
        const glm::dmat4 toFile = glm::translate(glm::dmat4(1.0), glm::dvec3(mesh->originInFile));
        ports::AssemblyFile file;
        file.path = path;
        file.mesh = mesh;
        file.placement = glm::mat4(placement * toFile);
        return file;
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
                m_loadingChoice.reset();
                if (problem->empty()) finished();
                else m_assembly.problem = "Something went wrong: " + *problem;
                continueWithWanted();
            })
        .submit();
}

void AssemblyService::continueWithWanted()
{
    if (isBusy()) return;
    if (!m_wantedPrinter.empty() || !m_wantedSaved.empty())
    {
        m_wantedChoice.reset();
        if (m_wantedSaved.empty()) readPrinter();
        else readSaved();
    }
    else if (m_wantedChoice) load(*std::exchange(m_wantedChoice, std::nullopt));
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
    m_wantedSaved.clear();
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
            m_hashes = { { path, loaded->hash } };
            m_assembly.printer = path;
            m_assembly.savedFile.clear();
            m_assembly.isOnlySaved = false;
            m_assembly.hasFound = false;
            m_assembly.found = {};
            m_assembly.placings.clear();
            m_changedParts.clear();
            m_assembly.replacedParts.clear();
            put({});
            m_wantsToolheads = true;
            m_wantsLibrary = !m_assembly.hasLibraryFiles;
        });
}

void AssemblyService::openSaved(const std::string& path)
{
    if (!m_isStarted)
    {
        // Instead of the printer of last time.
        m_isStarted = true;
        m_wantsLibrary = true;
    }
    m_wantedSaved = path;
    m_wantedPrinter.clear();
    stopFinding();
    continueWithWanted();
}

std::string AssemblyService::locate(const assembly_file::CadFile& file, const fs::path& folder) const
{
    std::vector<fs::path> places{ fs::u8path(file.path) };
    if (!file.relativePath.empty()) places.push_back((folder / fs::u8path(file.relativePath)).lexically_normal());
    for (const auto& info : m_repositories.repositories())
    {
        const auto& repository = info.repository;
        const bool isSame = file.repositoryUrl.empty() ? !file.repositoryName.empty() && repository.name == file.repositoryName
            : domain::v1::isSameRepository(repository.url, file.repositoryUrl);
        if (isSame) places.push_back(fs::u8path(repository.folder) / fs::u8path(file.pathInRepository));
    }
    std::error_code ignored;
    for (fs::path& place : places)
    {
        if (!fs::is_regular_file(place, ignored)) continue;
        const std::string path = place.make_preferred().u8string();
        const auto* source = sourceOf(path);
        if (!source) return path;
        // Written as in Assembly::libraryFiles, to know it again in the list.
        const fs::path root = fs::u8path(source->repository.folder);
        return (root / place.lexically_relative(root)).u8string();
    }
    return file.path;
}

void AssemblyService::readSaved()
{
    const std::string path = std::exchange(m_wantedSaved, std::string());
    auto saved = std::make_shared<assembly_file::SavedAssembly>();
    try
    {
        std::ifstream file(fs::u8path(path), std::ios::binary);
        if (!file) throw std::runtime_error("it can't be read");
        std::ostringstream text;
        text << file.rdbuf();
        const fs::path folder = fs::u8path(path).parent_path();
        *saved = assembly_file::fromText(text.str(), [&](const assembly_file::CadFile& cad) { return locate(cad, folder); });
    }
    catch (const std::exception& error)
    {
        m_assembly.problem = "Can't open " + fileName(path) + ": " + error.what();
        return;
    }

    m_assembly.workFile = path;
    auto loaded = std::make_shared<std::map<std::string, Loaded>>();
    run(Work::LoadingToolhead, "Reading " + fileName(path), [saved, loaded, &services = m_services](Job& job)
        {
            for (const auto& file : saved->files)
            {
                job.progress->setMessage(fileName(file.path));
                if (!loaded->count(file.path)) (*loaded)[file.path] = loadFile(file.path, services);
            }
        },
        [this, path, saved, loaded]()
        {
            const Loaded& printer = loaded->at(saved->printer);
            if (!printer.mesh)
            {
                // What was open stays.
                m_assembly.problem = "Can't open " + fileName(path) + ", because of its printer " + saved->printer + ": " + printer.problem;
                return;
            }
            m_config.set(k_namespace, k_printerKey, saved->printer);
            m_config.save();

            m_meshes.clear();
            m_hashes.clear();
            std::string missing, changed;
            for (const auto& file : saved->files)
            {
                const Loaded& now = loaded->at(file.path);
                if (!now.mesh)
                {
                    missing += "\n" + file.path + ": " + now.problem;
                    continue;
                }
                if (now.hash != file.hash) changed += "\n" + file.path;
                m_meshes[file.path] = now.mesh;
                m_hashes[file.path] = now.hash;
            }

            m_assembly.printer = saved->printer;
            // Or saving again would lose what is missing.
            m_assembly.savedFile = missing.empty() ? path : std::string();
            m_assembly.found = std::move(saved->found);
            m_assembly.placings = std::move(saved->placings);
            m_changedParts.clear();
            m_assembly.hasFound = m_assembly.isOnlySaved = true;
            findReplacedParts();

            const auto& found = m_assembly.found;
            Choice choice;
            if (!found.combinations.empty())
            {
                const auto files = filesOf(found.combinations.front());
                if (std::all_of(files.begin(), files.end(), [&](const std::string& file) { return m_meshes.count(file) != 0; })) choice.combination = 0;
            }
            for (int mod = 0; mod < static_cast<int>(found.mods.size()); ++mod)
                if (m_meshes.count(found.mods[mod].file) && goesWith(mod, choice.combination)) choice.mods.insert(mod);
            put(choice);

            // Without all files, the others have another place in the list. The printer is always first.
            for (const auto& [file, part, isVisible] : saved->visibility)
                if (file == 0 || (missing.empty() && file > 0 && file < static_cast<int>(m_assembly.files.size())))
                    for (const int i : findPart(*m_assembly.files[file].mesh, part)) setPartVisible(file, i, isVisible);

            if (!missing.empty()) m_assembly.problem = "Left out of " + fileName(path) + ", because these files can't be opened:" + missing;
            if (!changed.empty())
                m_assembly.problem += (missing.empty() ? "" : "\n") + std::string("These files have changed since the assembly was saved, so check that everything is in its place:") + changed;
            m_wantsLibrary = !m_assembly.hasLibraryFiles;
        });
}

bool AssemblyService::save(const std::string& path)
{
    if (m_assembly.files.empty()) return false;
    assembly_file::SavedAssembly saved;
    saved.printer = m_assembly.printer;
    const auto add = [&](const std::string& file)
        {
            if (std::any_of(saved.files.begin(), saved.files.end(), [&](const auto& known) { return known.path == file; })) return;
            assembly_file::CadFile cad;
            cad.path = file;
            cad.hash = m_hashes[file];
            if (const auto* source = sourceOf(file))
            {
                cad.repositoryName = source->repository.name;
                cad.repositoryUrl = source->repository.url;
                cad.pathInRepository = fs::u8path(file).lexically_relative(fs::u8path(source->repository.folder)).generic_u8string();
            }
            saved.files.push_back(std::move(cad));
        };
    for (const auto& file : m_assembly.files) add(file.path);

    const auto& found = m_assembly.found;
    saved.found.slot = found.slot;
    saved.found.lowestNow = found.lowestNow;
    saved.found.replacedParts = found.replacedParts;
    std::string toolhead;
    if (m_assembly.shown >= 0)
    {
        saved.found.combinations.push_back(found.combinations[m_assembly.shown]);
        toolhead = found.combinations[m_assembly.shown].mates.back().file;
    }
    for (const int index : m_assembly.shownMods)
    {
        ComponentMod mod = found.mods[index];
        if (const auto* version = versionFor(index, m_assembly.shown))
        {
            // Of the other toolheads, nothing is in the file.
            mod.versions = { *version };
            mod.versions.front().toolhead = toolhead;
            saved.placings[static_cast<int>(saved.found.mods.size())] = m_assembly.placings.at(index);
            saved.found.beams = found.beams;
        }
        saved.found.mods.push_back(std::move(mod));
    }
    for (int i = 0; i < static_cast<int>(m_assembly.files.size()); ++i)
    {
        const auto& file = m_assembly.files[i];
        for (int index = 0; index < static_cast<int>(file.mesh->parts.size()); ++index)
        {
            const bool isVisible = file.hiddenParts.count(index) == 0;
            if (isVisible == (m_hiddenAtFirst[i].count(index) == 0)) continue;
            const auto& part = file.mesh->parts[index];
            saved.visibility.push_back({ i, { part.name, part.parent >= 0 ? file.mesh->parts[part.parent].name : std::string(), part.placement }, isVisible });
        }
    }

    // Under another name first, so that a file that is there stays as it is if this fails.
    const fs::path target = fs::u8path(path);
    fs::path temporary = target;
    temporary += ".tmp";
    std::error_code error;
    std::ofstream file(temporary, std::ios::binary);
    file << assembly_file::toText(std::move(saved), target.parent_path());
    file.close();
    if (file) fs::rename(temporary, target, error);
    if (!file || error)
    {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        m_assembly.problem = "Can't save " + path;
        return false;
    }
    m_assembly.problem.clear();
    m_assembly.savedFile = path;
    return true;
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
    if (!isFinding && !m_wantsToolheads && (!m_assembly.hasFound || m_assembly.isOnlySaved)) return;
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
    run(Work::FindingToolheads, "Finding toolheads and mods that fit", [resolver, printer = *printer, files, result, &taskRunner = m_taskRunner](Job& job)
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
            m_wantedChoice.reset();
            if (m_assembly.isOnlySaved) addSaved(m_assembly.found, *result);
            m_assembly.isOnlySaved = false;
            Choice wanted;
            if (m_assembly.shown >= 0)
            {
                const auto before = filesOf(m_assembly.found.combinations[m_assembly.shown]);
                const auto& now = result->combinations;
                const auto same = std::find_if(now.begin(), now.end(), [&](const ComponentCombination& c) { return filesOf(c) == before; });
                if (same != now.end()) wanted.combination = static_cast<int>(same - now.begin());
            }
            for (const int shown : m_assembly.shownMods)
            {
                const ComponentMod& before = m_assembly.found.mods[shown];
                const auto& now = result->mods;
                const auto same = std::find_if(now.begin(), now.end(), [&](const ComponentMod& mod) { return isSameMod(mod, before); });
                if (same != now.end()) wanted.mods.insert(static_cast<int>(same - now.begin()));
            }
            std::map<int, ports::BeamPlacing> placings;
            for (int i = 0; i < static_cast<int>(result->mods.size()); ++i)
            {
                const ComponentMod& mod = result->mods[i];
                if (!mod.seat) continue;
                placings[i] = mod.placing;
                // The beams are those of the same printer.
                for (const auto& [known, placing] : m_assembly.placings)
                    if (const ComponentMod& before = m_assembly.found.mods[known]; before.file == mod.file && before.part == mod.part) placings[i] = placing;
            }
            m_assembly.found = std::move(*result);
            m_assembly.placings = std::move(placings);
            m_assembly.hasFound = true;

            findReplacedParts();
            put({});
            if (wanted.combination != Assembly::k_asInFile || !wanted.mods.empty()) want(std::move(wanted));
        });
}

void AssemblyService::findReplacedParts()
{
    const Mesh& mesh = *m_meshes.at(m_assembly.printer);
    std::set<int> replaced;
    for (const PartInFile& part : m_assembly.found.replacedParts)
        for (const int i : findPart(mesh, part)) replaced.insert(i);
    m_assembly.replacedParts.assign(replaced.begin(), replaced.end());
}

AssemblyService::Choice AssemblyService::choice() const
{
    if (m_wantedChoice) return *m_wantedChoice;
    return m_loadingChoice ? *m_loadingChoice : Choice{ m_assembly.shown, m_assembly.shownMods };
}

void AssemblyService::want(Choice choice)
{
    for (auto mod = choice.mods.begin(); mod != choice.mods.end();)
        mod = goesWith(*mod, choice.combination) ? std::next(mod) : choice.mods.erase(mod);
    m_wantedChoice = std::move(choice);
    continueWithWanted();
}

void AssemblyService::show(int combination)
{
    const int count = m_assembly.hasFound ? static_cast<int>(m_assembly.found.combinations.size()) : 0;
    if (combination < Assembly::k_asInFile || combination >= count || m_assembly.printer.empty()) return;
    Choice wanted = choice();
    wanted.combination = combination;
    want(std::move(wanted));
}

bool AssemblyService::goesWith(int mod, int combination) const
{
    const ComponentMod& wanted = m_assembly.found.mods[mod];
    if (combination == Assembly::k_asInFile) return wanted.toolhead.empty();
    if (wanted.toolhead.empty()) return !wanted.isOnToolheadNow;
    return m_assembly.found.combinations[combination].mates.back().file == wanted.toolhead;
}

bool AssemblyService::isModAvailable(int mod) const
{
    return mod >= 0 && mod < static_cast<int>(m_assembly.found.mods.size()) && goesWith(mod, choice().combination);
}

void AssemblyService::setModShown(int mod, bool isShown)
{
    if (!isModAvailable(mod)) return;
    Choice wanted = choice();
    if (isShown)
    {
        for (auto other = wanted.mods.begin(); other != wanted.mods.end();)
            other = isInSamePlace(m_assembly.found.mods[*other], m_assembly.found.mods[mod]) ? wanted.mods.erase(other) : std::next(other);
        wanted.mods.insert(mod);
    }
    else wanted.mods.erase(mod);
    want(std::move(wanted));
}

const ports::ComponentVersion* AssemblyService::versionFor(int mod, int combination) const
{
    if (mod < 0 || mod >= static_cast<int>(m_assembly.found.mods.size())) return nullptr;
    const auto& versions = m_assembly.found.mods[mod].versions;
    const std::string toolhead = combination >= 0 ? m_assembly.found.combinations[combination].mates.back().file : std::string();
    const auto version = std::find_if(versions.begin(), versions.end(), [&](const auto& v) { return v.toolhead == toolhead; });
    if (version != versions.end()) return &*version;
    return versions.empty() ? nullptr : &versions.front();
}

void AssemblyService::setModPlacing(int mod, const ports::BeamPlacing& placing)
{
    const auto known = m_assembly.placings.find(mod);
    const auto* version = versionFor(mod, m_assembly.shown);
    const auto& beams = m_assembly.found.beams;
    if (known == m_assembly.placings.end() || !version || beams.empty()) return;
    ports::BeamPlacing& now = known->second;
    now = placing;
    now.beam = std::clamp(now.beam, 0, static_cast<int>(beams.size()) - 1);
    now.side = std::clamp(now.side, 0, ports::BeamPlacing::k_sides - 1);
    now.count = std::clamp(now.count, 1, ports::mostOnBeam(beams[now.beam], version->reach));
    const double most = ports::mostShift(beams[now.beam], version->reach, now.count);
    now.shift = std::clamp(now.shift, -most, most);
    if (m_assembly.shownMods.count(mod)) put({ m_assembly.shown, m_assembly.shownMods });
}

void AssemblyService::load(const Choice& choice)
{
    std::vector<std::string> missing;
    const auto need = [&](const std::string& path)
        {
            if (!m_meshes.count(path) && std::find(missing.begin(), missing.end(), path) == missing.end()) missing.push_back(path);
        };
    for (const int mod : choice.mods) need(m_assembly.found.mods[mod].file);
    if (choice.combination >= 0)
        for (const auto& mate : m_assembly.found.combinations[choice.combination].mates) need(mate.file);
    if (missing.empty())
    {
        put(choice);
        return;
    }

    m_loadingChoice = choice;
    m_assembly.workFile = missing.back();   // the toolhead, or else what it goes on
    auto loaded = std::make_shared<std::map<std::string, Loaded>>();
    run(Work::LoadingToolhead, "Reading " + fileName(missing.back()), [missing, loaded, &services = m_services](Job&)
        {
            for (const std::string& path : missing) (*loaded)[path] = loadFile(path, services);
        },
        [this, choice, loaded]()
        {
            for (auto& [path, file] : *loaded)
            {
                if (file.mesh)
                {
                    m_meshes[path] = file.mesh;
                    m_hashes[path] = file.hash;
                }
                else m_assembly.problem = "Can't open " + fileName(path) + ": " + file.problem;
            }
            if (m_assembly.problem.empty()) put(choice);
        });
}

// All of its files have been read.
void AssemblyService::put(const Choice& choice)
{
    auto& files = m_assembly.files;
    files = { placed(m_assembly.printer, m_meshes.at(m_assembly.printer), glm::dmat4(1.0)) };
    if (choice.combination >= 0)
    {
        files[0].hiddenParts.insert(m_assembly.replacedParts.begin(), m_assembly.replacedParts.end());
        for (const auto& mate : m_assembly.found.combinations[choice.combination].mates)
        {
            auto file = placed(mate.file, m_meshes.at(mate.file), mate.placement);
            for (const PartInFile& leftOut : mate.leftOut)
                for (const int part : findPart(*file.mesh, leftOut)) file.hiddenParts.insert(part);
            file.isOfToolhead = true;
            file.color = static_cast<int>(files.size());
            files.push_back(std::move(file));
        }
    }

    std::map<int, glm::dvec3> moved;   // parts of the printer
    for (const int mod : choice.mods) addMod(mod, choice, moved);
    std::vector<glm::dvec3> moves;
    for (const auto& [part, by] : moved)
        if (std::find(moves.begin(), moves.end(), by) == moves.end()) moves.push_back(by);
    for (const glm::dvec3& by : moves)
    {
        // The printer once more, with nothing but these parts.
        auto copy = placed(m_assembly.printer, files[0].mesh, glm::translate(glm::dmat4(1.0), by));
        const auto& parts = copy.mesh->parts;
        for (int i = 0; i < static_cast<int>(parts.size()); ++i)
        {
            if (parts[i].nested > 0) continue;
            bool isHere = false, isHidden = false;
            for (int part = i; part >= 0; part = parts[part].parent)
            {
                const auto found = moved.find(part);
                isHere = isHere || (found != moved.end() && found->second == by);
                isHidden = isHidden || files[0].hiddenParts.count(part) != 0;
            }
            if (!isHere || isHidden) copy.hiddenParts.insert(i);
        }
        files.push_back(std::move(copy));
    }
    for (const auto& [part, by] : moved) files[0].hiddenParts.insert(part);

    m_hiddenAtFirst.clear();
    for (const auto& file : files) m_hiddenAtFirst.push_back(file.hiddenParts);
    for (int file = 0; file < static_cast<int>(files.size()); ++file)
        for (auto changed = m_changedParts.lower_bound(changedPart(file, 0));
            changed != m_changedParts.end() && changed->first < changedPart(file, static_cast<int>(files[file].mesh->parts.size())); ++changed)
        {
            if (changed->second) files[file].hiddenParts.erase(changed->first.part);
            else files[file].hiddenParts.insert(changed->first.part);
        }

    m_assembly.shown = choice.combination;
    m_assembly.shownMods = choice.mods;
    ++m_assembly.version;
}

void AssemblyService::addMod(int index, const Choice& choice, std::map<int, glm::dvec3>& moved)
{
    const ComponentMod& mod = m_assembly.found.mods[index];
    auto& files = m_assembly.files;
    // The file that it changes. That of the toolhead is the last one of the combination.
    size_t changed = 0;
    glm::dmat4 placement(1.0);
    if (!mod.toolhead.empty())
    {
        const auto& mates = m_assembly.found.combinations[choice.combination].mates;
        changed = mates.size();
        placement = mates.back().placement;
    }
    for (const PartInFile& part : mod.replaced)
        for (const int i : findPart(*files[changed].mesh, part)) files[changed].hiddenParts.insert(i);
    for (const PartInFile& part : mod.moved)
        for (const int i : findPart(*files[0].mesh, part)) moved[i] += mod.movedBy;

    int color = 0;
    for (const auto& file : files) color = std::max(color, file.color);
    const auto& mesh = m_meshes.at(mod.file);
    std::set<int> leftOut;
    std::vector<glm::dmat4> placements = mod.placements;
    const auto* version = versionFor(index, choice.combination);
    if (const auto known = m_assembly.placings.find(index); known != m_assembly.placings.end() && version)
    {
        // A dock for another toolhead can be wider.
        const ports::FrameBeam& beam = m_assembly.found.beams[known->second.beam];
        ports::BeamPlacing placing = known->second;
        placing.count = std::min(placing.count, ports::mostOnBeam(beam, version->reach));
        placements.clear();
        for (int i = 0; i < placing.count; ++i) placements.push_back(ports::placeOnBeam(beam, *mod.seat, version->reach, placing, i));
    }
    for (const PartInFile& part : version ? version->leftOut : mod.leftOut)
        for (const int i : findPart(*mesh, part)) leftOut.insert(i);
    for (const glm::dmat4& place : placements)
    {
        auto file = placed(mod.file, mesh, placement * place);
        file.hiddenParts = leftOut;
        file.isOfToolhead = !mod.toolhead.empty();
        file.mod = index;
        file.color = color + 1;
        files.push_back(std::move(file));
    }
}

AssemblyService::ChangedPart AssemblyService::changedPart(int file, int part) const
{
    const auto& files = m_assembly.files;
    const auto copy = std::count_if(files.begin(), files.begin() + file, [&](const auto& other) { return other.path == files[file].path; });
    return { files[file].path, static_cast<int>(copy), part };
}

void AssemblyService::setPartVisible(int file, int part, bool visible)
{
    if (file < 0 || file >= static_cast<int>(m_assembly.files.size()) || part < 0) return;
    auto& hidden = m_assembly.files[file].hiddenParts;
    if (visible) hidden.erase(part);
    else hidden.insert(part);
    const bool isVisibleAtFirst = m_hiddenAtFirst[file].count(part) == 0;
    if (visible == isVisibleAtFirst) m_changedParts.erase(changedPart(file, part));
    else m_changedParts[changedPart(file, part)] = visible;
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
