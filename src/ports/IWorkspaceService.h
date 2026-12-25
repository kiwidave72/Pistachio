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

    struct ArrangeResult
    {
        int movedToOtherPlates = 0;
        int platesAdded = 0;

        // Names of the parts that are bigger than an empty plate.
        std::vector<std::string> tooBig;
    };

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

        // Adds the parts as addParts() does, but on one plate for each folder
        // that directly holds some of the files, named after the folder, and
        // arranges those plates. Parts that do not fit go to further plates for
        // the same folder. The plates are added to the project of the given
        // plate. If that is the project's only plate and is empty, the first
        // folder uses it.
        virtual ArrangeResult addPartsByFolder(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            const std::vector<std::string>& stlPaths) = 0;

        // Lays the plate's parts out from the centre, largest first. A part
        // that does not fit moves to the first other plate of the project
        // with room for it, or else to a new plate added at the end. The parts
        // already on other plates stay where they are. Parts bigger than an
        // empty plate stay with this one, placed next to it.
        virtual ArrangeResult arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) = 0;
    };

} // namespace ports
