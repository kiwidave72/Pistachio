#pragma once

// -----------------------------------------------------------------------
// INavigation.h
//
// What the user is working on in each workspace: the current project, the
// current build plate and the selected parts. Implemented by the
// pistachio_application plugin. Resolve INavigationService from
// core::ServiceRegistry at the point of use.
//
// The part under the mouse is not here, that belongs to the view.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"

#include <string>
#include <unordered_set>

namespace ports {

    // Selected parts, by instance id.
    class ISelection
    {
    public:
        virtual ~ISelection() = default;

        // Replaces the selection, or adds to it if additive.
        virtual void select(const std::string& instanceId, bool additive) = 0;
        virtual void toggle(const std::string& instanceId) = 0;
        virtual void clear() = 0;
        virtual bool isSelected(const std::string& instanceId) const = 0;
        virtual const std::unordered_set<std::string>& selectedIds() const = 0;
    };

    // For one workspace.
    class INavigation
    {
    public:
        virtual ~INavigation() = default;

        // Changing the project clears the build plate, and changing the build
        // plate clears the selection.
        virtual void setProject(const std::string& projectId) = 0;
        virtual void setBuildPlate(const std::string& plateId) = 0;

        // Empty if nothing was current yet.
        virtual const std::string& currentProjectId() const = 0;
        virtual const std::string& currentBuildPlateId() const = 0;
        virtual ISelection& selection() = 0;

        // If the current one no longer exists, the first one becomes current.
        // Null if there is none. Only use the pointers briefly: load, undo and
        // redo replace the objects. Don't call these inside the store's read()
        // or commit(), they read the store themselves.
        virtual domain::v1::Project* currentProject() = 0;
        virtual domain::v1::BuildPlate* currentBuildPlate() = 0;
    };

    class INavigationService
    {
    public:
        virtual ~INavigationService() = default;

        virtual INavigation& forWorkspace(domain::v1::WorkspaceStore& store) = 0;
    };

} // namespace ports
