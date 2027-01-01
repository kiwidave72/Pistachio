#pragma once

// -----------------------------------------------------------------------
// IRepositoryService.h
//
// The list of git repositories and plain folders that parts come from, and what
// can be done with them. Read only: Pistachio never commits or pushes. The list is saved in
// pistachio.library.json. Implemented by the pistachio_application plugin.
//
// Resolve it from core::ServiceRegistry at the point of use, and use it on the
// main thread only. The work is done in the background: what it finds appears
// here later. The library is scanned again when files changed.
// -----------------------------------------------------------------------

#include "domain/GitRepository.h"
#include "ports/IGitClient.h"

#include <string>
#include <vector>

namespace ports {

    // What is known about one repository.
    struct RepositoryInfo
    {
        domain::v1::GitRepository repository;
        GitStatus status;

        bool isBusy = false;
        std::string doing;        // while busy
        float fraction = -1.0f;   // while busy, below 0 if not known
        std::string problem;      // with the last thing that was done

        // Filled by showDetails(), and kept up to date after that.
        bool hasDetails = false;
        std::string readme;
        GitLog log;
        // On the server. Filled by loadBranches().
        GitBranches branches;
    };

    // What is at an address that is not in the list yet.
    struct RepositoryPreview
    {
        std::string url;
        bool isBusy = false;
        bool isDone = false;
        GitRemote remote;
    };

    class IRepositoryService
    {
    public:
        virtual ~IRepositoryService() = default;

        // Looks for git and reads the state of every repository. If there is no
        // list yet, it starts with the folder of the former STL folder setting.
        // Call it when the app starts, and again after git was installed.
        virtual void start() = 0;

        // The problem is not empty if git can't be used. Without one, and without
        // a version, it is still being looked for.
        virtual const GitProgram& git() const = 0;

        virtual const std::vector<RepositoryInfo>& repositories() = 0;
        // With the list itself, or with adding a folder. Empty if all is well.
        virtual const std::string& problem() const = 0;

        // Looks at a repository before it is added. Replaces the one before.
        virtual void preview(const std::string& url, const std::string& branch = {}) = 0;
        virtual const RepositoryPreview& preview() const = 0;
        virtual void closePreview() = 0;

        // Where a new repository goes if the user does not say.
        virtual std::string suggestedFolder(const std::string& name) const = 0;

        // Adds it to the list and clones it. Returns why it can't be added, or an
        // empty text. Its id is set here.
        virtual std::string add(domain::v1::GitRepository repository) = 0;
        // Adds a folder on this computer. If it is in a clone, that repository is
        // added, and only the chosen folder in it is looked at for parts.
        // Otherwise it is added as a plain folder, which does not need git.
        virtual void addFolder(const std::string& folder) = 0;
        // Takes it out of the list. The files stay where they are.
        virtual void remove(const std::string& id) = 0;

        // One thing at a time for each repository, the rest is ignored. For a
        // plain folder, all they do is look if it is there.
        virtual void clone(const std::string& id) = 0;   // after it failed, or the folder is gone
        virtual void fetch(const std::string& id) = 0;
        virtual void pull(const std::string& id) = 0;
        virtual void switchBranch(const std::string& id, const std::string& branch) = 0;
        virtual void refreshStatus(const std::string& id) = 0;
        virtual void showDetails(const std::string& id) = 0;
        virtual void loadBranches(const std::string& id) = 0;
        virtual void cancel(const std::string& id) = 0;
    };

} // namespace ports
