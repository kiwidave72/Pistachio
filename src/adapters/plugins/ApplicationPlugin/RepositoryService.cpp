#include "adapters/plugins/ApplicationPlugin/RepositoryService.h"

#include "rootstock/core/IApplication.h"
#include "rootstock/core/TaskRunner.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using domain::v1::GitRepository;
using ports::RepositoryInfo;

// What a worker thread and the main thread share.
struct RepositoryService::Job
{
    std::atomic<bool> isCancelled{ false };

    void report(const std::string& doing, float fraction)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_doing = doing;
        m_fraction = fraction;
    }
    void read(std::string& doing, float& fraction) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        doing = m_doing;
        fraction = m_fraction;
    }

private:
    mutable std::mutex m_mutex;
    std::string m_doing;
    float m_fraction = -1.0f;
};

namespace {

    bool isSameFolder(const std::string& a, const std::string& b)
    {
        std::error_code ignored;
        if (fs::equivalent(fs::u8path(a), fs::u8path(b), ignored)) return true;
        return fs::u8path(a).lexically_normal() == fs::u8path(b).lexically_normal();
    }

    std::string absoluteFolder(const std::string& folder)
    {
        std::error_code error;
        const fs::path absolute = fs::absolute(fs::u8path(folder), error).lexically_normal();
        return error ? folder : absolute.u8string();
    }

    // Or is the same.
    bool isInside(const std::string& folder, const std::string& parent)
    {
        const fs::path relative = fs::u8path(folder).lexically_relative(fs::u8path(parent));
        return isSameFolder(folder, parent) || (!relative.empty() && *relative.begin() != "..");
    }

    // Works without git.
    bool isInClone(const std::string& folder)
    {
        std::error_code ignored;
        for (fs::path parent = fs::u8path(absoluteFolder(folder)); ; parent = parent.parent_path())
        {
            if (fs::exists(parent / ".git", ignored)) return true;
            if (!parent.has_relative_path()) return false;
        }
    }

}

RepositoryService::RepositoryService(RepositoryList& list, FormerStlFolder& formerFolder, ports::IStlLibrary& library, TaskRunner& taskRunner,
    core::ServiceRegistry& services, ports::IEventBus* eventBus)
    : m_list(list)
    , m_formerFolder(formerFolder)
    , m_library(library)
    , m_taskRunner(taskRunner)
    , m_services(services)
    , m_problem(list.problem())
{
    for (const GitRepository& repository : m_list.all())
    {
        RepositoryInfo info;
        info.repository = repository;
        m_repositories.push_back(std::move(info));
    }
    // Cloning can take minutes, and closing waits for background work.
    if (eventBus) m_subscriptions.add(*eventBus, core::k_closing, [this](const std::string&) { cancelAll(); });
}

RepositoryService::~RepositoryService()
{
    m_subscriptions.clear();
    cancelAll();
}

void RepositoryService::cancelAll()
{
    for (auto& [id, job] : m_jobs) job->isCancelled = true;
    for (auto& other : m_otherJobs)
        if (const auto job = other.lock()) job->isCancelled = true;
}

RepositoryInfo* RepositoryService::find(const std::string& id)
{
    const auto found = std::find_if(m_repositories.begin(), m_repositories.end(),
        [&](const RepositoryInfo& info) { return info.repository.id == id; });
    return found == m_repositories.end() ? nullptr : &*found;
}

const std::vector<RepositoryInfo>& RepositoryService::repositories()
{
    for (RepositoryInfo& info : m_repositories)
    {
        const auto job = m_jobs.find(info.repository.id);
        info.isBusy = job != m_jobs.end();
        if (info.isBusy) job->second->read(info.doing, info.fraction);
    }
    return m_repositories;
}

void RepositoryService::start()
{
    if (m_isStarting) return;
    m_isStarting = true;
    m_git = {};

    auto program = std::make_shared<ports::GitProgram>();
    program->problem = "The Git plugin is missing, pistachio_git.dll in the services folder";
    runAlone("Looking for Git", [program](ports::IGitClient& git, const ports::GitWatch&) { *program = git.program(); },
        [this, program]()
        {
            m_isStarting = false;
            m_git = *program;
            for (const GitRepository& repository : m_list.all())
                if (m_git.problem.empty() || repository.isPlainFolder) refreshStatus(repository.id);
            if (!m_formerFolder.isMoved()) moveFormerFolder();
        });
}

void RepositoryService::moveFormerFolder()
{
    const std::string folder = absoluteFolder(m_formerFolder.folder());
    std::error_code ignored;
    // Tries again at the next start if it is not there, or needs git.
    if (!m_list.problem().empty() || !fs::is_directory(fs::u8path(folder), ignored)) return;

    for (const GitRepository& known : m_list.all())
        if (isInside(folder, known.folder)) return m_formerFolder.setMoved();
    if (isInClone(folder) && !m_git.problem.empty()) return;
    addFolder(folder);
}

void RepositoryService::addFolder(const std::string& folder)
{
    m_problem = m_list.problem();
    if (!m_problem.empty()) return;
    if (!isInClone(folder)) return addPlainFolder(folder);
    if (!m_git.problem.empty())
    {
        m_problem = "That folder is in a git repository. Install Git to add it";
        return;
    }

    auto clone = std::make_shared<ports::GitClone>();
    clone->problem = "The folder could not be read";
    runAlone("Looking at the folder",
        [clone, folder](ports::IGitClient& git, const ports::GitWatch&) { *clone = git.identify(folder); },
        [this, clone, folder]()
        {
            if (clone->problem.empty()) addClone(*clone);
            // Such as a repository that is only on this computer.
            else addPlainFolder(folder);
        });
}

void RepositoryService::addPlainFolder(const std::string& folder)
{
    GitRepository repository;
    repository.isPlainFolder = true;
    fs::path path = fs::u8path(absoluteFolder(folder));
    if (!path.has_filename()) path = path.parent_path();   // a '\' at the end, a drive keeps it
    repository.folder = path.u8string();
    repository.name = path.filename().u8string();
    if (repository.name.empty()) repository.name = repository.folder;

    std::error_code ignored;
    if (!fs::is_directory(path, ignored))
    {
        m_problem = "There is no folder " + repository.folder;
        return;
    }
    for (const GitRepository& known : m_list.all())
    {
        // Its parts would be there twice.
        if (isInside(repository.folder, known.folder)) m_problem = "This folder is already in the list, in " + known.name;
        else if (isInside(known.folder, repository.folder)) m_problem = known.name + " is in this folder, and already in the list";
        if (!m_problem.empty()) return;
    }
    m_problem = addToList(repository);
    m_library.scan();
}

std::string RepositoryService::addToList(GitRepository& repository)
{
    if (std::string problem = m_list.add(repository); !problem.empty()) return problem;

    RepositoryInfo info;
    info.repository = repository;
    m_repositories.push_back(std::move(info));
    if (isInside(absoluteFolder(m_formerFolder.folder()), repository.folder)) m_formerFolder.setMoved();
    return {};
}

void RepositoryService::addClone(const ports::GitClone& clone)
{
    GitRepository repository;
    repository.name = domain::v1::repositoryNameFromUrl(clone.url);
    repository.url = clone.url;
    repository.folder = absoluteFolder(clone.root);
    if (!clone.inside.empty()) repository.partFolders = { clone.inside };

    for (const GitRepository& known : m_list.all())
        if (isSameFolder(known.folder, repository.folder))
        {
            m_problem = "This folder is already in the list, as " + known.name;
            return;
        }
    m_problem = addToList(repository);
    if (!m_problem.empty()) return;
    refreshStatus(repository.id);
    m_library.scan();
}

std::string RepositoryService::add(GitRepository repository)
{
    repository.url = domain::v1::cleanRepositoryUrl(repository.url);
    if (std::string problem = domain::v1::repositoryUrlProblem(repository.url); !problem.empty()) return problem;
    if (repository.name.empty()) repository.name = domain::v1::repositoryNameFromUrl(repository.url);
    if (!fs::u8path(repository.folder).is_absolute()) return "Choose the folder to clone to, with its full path";
    repository.folder = absoluteFolder(repository.folder);

    for (const GitRepository& known : m_list.all())
    {
        if (domain::v1::isSameRepository(known.url, repository.url)) return "This repository is already in the list, as " + known.name;
        if (isInside(repository.folder, known.folder)) return "This folder is used by " + known.name;
    }
    std::error_code ignored;
    if (fs::exists(fs::u8path(repository.folder), ignored) && !fs::is_empty(fs::u8path(repository.folder), ignored))
        return "There are already files in that folder. If it is a clone, add it as a folder instead";

    if (std::string problem = addToList(repository); !problem.empty()) return problem;
    m_problem.clear();
    clone(repository.id);
    return {};
}

void RepositoryService::remove(const std::string& id)
{
    m_problem = m_list.remove(id);
    if (!m_problem.empty()) return;
    cancel(id);
    m_jobs.erase(id);
    m_repositories.erase(std::remove_if(m_repositories.begin(), m_repositories.end(),
        [&](const RepositoryInfo& info) { return info.repository.id == id; }), m_repositories.end());
    m_library.scan();
}

std::string RepositoryService::suggestedFolder(const std::string& name) const
{
#ifdef _WIN32
    const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
#else
    const char* appData = std::getenv("HOME");
#endif
    std::string folder;
    for (const char c : name)
        folder += static_cast<unsigned char>(c) < 32 || std::string("<>:\"/\\|?*").find(c) != std::string::npos ? '-' : c;
    while (!folder.empty() && (folder.back() == '.' || folder.back() == ' ')) folder.pop_back();
    if (!appData || folder.empty()) return {};
    return (fs::path(appData) / "Pistachio" / "Library" / fs::u8path(folder)).u8string();
}

std::shared_ptr<RepositoryService::Job> RepositoryService::runAlone(const std::string& doing,
    const std::function<void(ports::IGitClient&, const ports::GitWatch&)>& work, const std::function<void()>& done)
{
    auto job = std::make_shared<Job>();
    m_otherJobs.erase(std::remove_if(m_otherJobs.begin(), m_otherJobs.end(), [](const auto& old) { return old.expired(); }), m_otherJobs.end());
    m_otherJobs.push_back(job);

    m_taskRunner.group("Repositories").sequential().showSubSteps(false)
        .step(doing, [this, job, work](std::shared_ptr<TaskProgress> progress)
            {
                auto* git = m_services.resolve<ports::IGitClient>();
                if (!git) return;
                work(*git, [&](const std::string& now, float fraction)
                    {
                        progress->setMessage(now);
                        progress->fraction = fraction;
                        return !job->isCancelled;
                    });
            })
        .completed([job, done](bool) { if (!job->isCancelled) done(); })
        .submit();
    return job;
}

void RepositoryService::preview(const std::string& url, const std::string& branch)
{
    closePreview();
    m_preview.url = domain::v1::cleanRepositoryUrl(url);
    m_preview.isBusy = true;

    auto remote = std::make_shared<ports::GitRemote>();
    remote->problem = "The repository could not be read";
    m_previewJob = runAlone("Reading the repository",
        [remote, address = m_preview.url, branch](ports::IGitClient& git, const ports::GitWatch& watch) { *remote = git.inspect(address, branch, watch); },
        [this, remote]()
        {
            m_preview.isBusy = false;
            m_preview.isDone = true;
            m_preview.remote = std::move(*remote);
        });
}

void RepositoryService::closePreview()
{
    if (m_previewJob) m_previewJob->isCancelled = true;
    m_previewJob.reset();
    m_preview = {};
}

void RepositoryService::cancel(const std::string& id)
{
    if (const auto job = m_jobs.find(id); job != m_jobs.end()) job->second->isCancelled = true;
}

void RepositoryService::run(const std::string& id, const std::string& doing, const Work& work, bool changesFiles,
    const std::function<void(RepositoryInfo&)>& done)
{
    RepositoryInfo* info = find(id);
    if (!info || m_jobs.count(id) != 0) return;

    auto job = std::make_shared<Job>();
    job->report(doing, -1.0f);
    m_jobs[id] = job;
    info->problem.clear();

    struct Outcome
    {
        std::string problem = "The Git plugin is missing";
        ports::GitStatus status;
        ports::GitLog log;
        std::string readme;
    };
    auto outcome = std::make_shared<Outcome>();

    m_taskRunner.group(info->repository.name).sequential().showSubSteps(false)
        .step(doing, [this, job, work, outcome, repository = info->repository, withDetails = info->hasDetails](std::shared_ptr<TaskProgress> progress)
            {
                if (repository.isPlainFolder)
                {
                    std::error_code ignored;
                    outcome->problem = fs::is_directory(fs::u8path(repository.folder), ignored) ? "" : "This folder is not there now";
                    return;
                }
                auto* git = m_services.resolve<ports::IGitClient>();
                if (!git) return;
                outcome->problem = work ? work(*git, repository, [&](const std::string& now, float fraction)
                    {
                        progress->setMessage(now);
                        progress->fraction = fraction;
                        job->report(now, fraction);
                        return !job->isCancelled;
                    }) : std::string{};
                if (!outcome->problem.empty()) progress->failed = true;

                outcome->status = git->status(repository.folder);
                if (!withDetails || !outcome->status.isCloned) return;
                outcome->log = git->log(repository.folder);
                outcome->readme = git->readme(repository.folder);
            })
        .completed([this, id, job, outcome, changesFiles, done](bool)
            {
                // Not if it was taken out of the list meanwhile.
                const auto current = m_jobs.find(id);
                if (current == m_jobs.end() || current->second != job) return;
                m_jobs.erase(current);
                if (RepositoryInfo* info = find(id))
                {
                    info->problem = outcome->problem.empty() ? outcome->status.problem : outcome->problem;
                    info->status = std::move(outcome->status);
                    info->log = std::move(outcome->log);
                    info->readme = std::move(outcome->readme);
                    if (done) done(*info);
                }
                if (changesFiles) m_library.scan();
            })
        .submit();
}

void RepositoryService::clone(const std::string& id)
{
    run(id, "Cloning", [](auto& git, const auto& repository, const auto& watch) { return git.clone(repository, watch); }, true);
}

void RepositoryService::fetch(const std::string& id)
{
    run(id, "Fetching", [](auto& git, const auto& repository, const auto& watch) { return git.fetch(repository.folder, watch); }, false);
}

void RepositoryService::pull(const std::string& id)
{
    run(id, "Pulling", [](auto& git, const auto& repository, const auto& watch) { return git.pull(repository.folder, watch); }, true);
}

void RepositoryService::switchBranch(const std::string& id, const std::string& branch)
{
    run(id, "Switching to " + branch, [branch](auto& git, const auto& repository, const auto& watch)
        { return git.switchBranch(repository.folder, branch, watch); }, true);
}

void RepositoryService::refreshStatus(const std::string& id)
{
    run(id, "Reading the status", {}, false);
}

void RepositoryService::showDetails(const std::string& id)
{
    RepositoryInfo* info = find(id);
    if (!info || info->hasDetails || m_jobs.count(id) != 0) return;
    info->hasDetails = true;
    refreshStatus(id);
}

void RepositoryService::loadBranches(const std::string& id)
{
    auto branches = std::make_shared<ports::GitBranches>();
    run(id, "Reading the branches", [branches, this](auto& git, const auto& repository, const auto& watch)
        {
            *branches = git.branches(repository.folder, watch);
            return branches->problem;
        }, false, [branches](RepositoryInfo& info) { info.branches = std::move(*branches); });
}
