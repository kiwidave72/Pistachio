#pragma once

#include "adapters/plugins/ApplicationPlugin/FormerStlFolder.h"
#include "adapters/plugins/ApplicationPlugin/RepositoryList.h"
#include "ports/IRepositoryService.h"
#include "ports/IStlLibrary.h"
#include "rootstock/core/EventSubscriptions.h"
#include "rootstock/core/ServiceRegistry.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>

class TaskRunner;

class RepositoryService final : public ports::IRepositoryService
{
public:
    // eventBus may be nullptr. Then closing the app waits for git.
    RepositoryService(RepositoryList& list, FormerStlFolder& formerFolder, ports::IStlLibrary& library, TaskRunner& taskRunner,
        core::ServiceRegistry& services, ports::IEventBus* eventBus);
    ~RepositoryService() override;

    void start() override;
    const ports::GitProgram& git() const override { return m_git; }
    const std::vector<ports::RepositoryInfo>& repositories() override;
    const std::string& problem() const override { return m_problem; }

    void preview(const std::string& url, const std::string& branch) override;
    const ports::RepositoryPreview& preview() const override { return m_preview; }
    void closePreview() override;

    std::string suggestedFolder(const std::string& name) const override;
    std::string add(domain::v1::GitRepository repository) override;
    void addFolder(const std::string& folder) override;
    void remove(const std::string& id) override;

    void clone(const std::string& id) override;
    void fetch(const std::string& id) override;
    void pull(const std::string& id) override;
    void switchBranch(const std::string& id, const std::string& branch) override;
    void refreshStatus(const std::string& id) override;
    void showDetails(const std::string& id) override;
    void loadBranches(const std::string& id) override;
    void cancel(const std::string& id) override;

private:
    struct Job;
    // Runs on a worker thread. Returns the problem.
    using Work = std::function<std::string(ports::IGitClient& git, const domain::v1::GitRepository& repository, const ports::GitWatch& watch)>;

    ports::RepositoryInfo* find(const std::string& id);
    // Does the work, if any, and then reads the state of the repository again.
    // `done` is called after that on the main thread, if it is still in the list.
    void run(const std::string& id, const std::string& doing, const Work& work, bool changesFiles,
        const std::function<void(ports::RepositoryInfo&)>& done = {});
    // The same for work that is not about a repository in the list. `done` is
    // called on the main thread, unless the job was cancelled.
    std::shared_ptr<Job> runAlone(const std::string& doing, const std::function<void(ports::IGitClient&, const ports::GitWatch&)>& work,
        const std::function<void()>& done);
    void addClone(const ports::GitClone& clone);
    void addPlainFolder(const std::string& folder);
    // Returns the problem. Adds it to what is shown, and scans it.
    std::string addToList(domain::v1::GitRepository& repository);
    void moveFormerFolder();
    void cancelAll();

    RepositoryList& m_list;
    FormerStlFolder& m_formerFolder;
    ports::IStlLibrary& m_library;
    TaskRunner& m_taskRunner;
    core::ServiceRegistry& m_services;
    ports::EventSubscriptions m_subscriptions;

    // Only touched on the main thread.
    ports::GitProgram m_git;
    bool m_isStarting = false;
    std::vector<ports::RepositoryInfo> m_repositories;
    std::string m_problem;
    ports::RepositoryPreview m_preview;
    std::shared_ptr<Job> m_previewJob;
    std::map<std::string, std::shared_ptr<Job>> m_jobs;   // by the id of the repository
    std::vector<std::weak_ptr<Job>> m_otherJobs;
};
