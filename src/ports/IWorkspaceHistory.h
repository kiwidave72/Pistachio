#pragma once

// -----------------------------------------------------------------------
// IWorkspaceHistory.h
//
// Undo and redo, with a separate history for each workspace. Implemented by
// the pistachio_application plugin. Resolve it from core::ServiceRegistry at
// the point of use.
//
// k_workspaceHistoryChanged is published after every execute, undo and redo,
// on the calling thread. Undo and redo replace the project and plate objects,
// so anything holding pointers to them has to look them up again.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"

#include <functional>
#include <string>

namespace ports {

    inline constexpr const char* k_workspaceHistoryChanged = "workspace.history.changed";

    class IWorkspaceHistory
    {
    public:
        virtual ~IWorkspaceHistory() = default;

        // Runs action once, now, and records what it changed as one step.
        // Redo restores the result, it does not run action again. The action
        // is not kept, so it may capture locals by reference.
        virtual void execute(domain::v1::WorkspaceStore& store, const std::string& name,
            std::function<void()> action) = 0;

        virtual void undo(domain::v1::WorkspaceStore& store) = 0;
        virtual void redo(domain::v1::WorkspaceStore& store) = 0;
    };

} // namespace ports
