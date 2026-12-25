#pragma once

// -----------------------------------------------------------------------
// IWorkspaceService.h
//
// What can be done to a workspace without a window: create, load, save,
// add parts and arrange. Implemented by the pistachio_application plugin.
// Resolve it from core::ServiceRegistry at the point of use.
//
// Every call takes the workspace to work on, because several workspaces
// will be open at once later. Build plates are passed by id: undo, redo and
// load replace the plate objects, so a pointer to one does not stay valid.
//
// None of these record undo steps. Wrap them in IWorkspaceHistory::execute()
// when the user should be able to undo them.
// -----------------------------------------------------------------------

#include "domain/WorkspaceStore.h"

#include <filesystem>
#include <string>
#include <vector>

namespace ports {

    class IWorkspaceService
    {
    public:
        virtual ~IWorkspaceService() = default;

        // Replaces the contents with one project that has one empty plate.
        virtual void createNew(domain::v1::WorkspaceStore& store) = 0;

        // Returns false, and leaves the workspace as it was, if the file
        // can't be read. Parts missing from the STL library stay in the
        // workspace but have no mesh.
        virtual bool load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) = 0;

        // Creates the folder if needed. Returns false if writing fails.
        virtual bool save(const domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) = 0;

        // Adds the parts in these STL files, as many of each as the file name
        // asks for (_x2). Files that aren't in the STL library are skipped.
        virtual void addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            const std::vector<std::string>& stlPaths) = 0;

        // Lays the plate's parts out from the centre, largest first. Returns
        // how many did not fit, those are placed next to the plate.
        virtual int arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) = 0;
    };

} // namespace ports
