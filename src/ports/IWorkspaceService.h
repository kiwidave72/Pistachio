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

#include <glm/glm.hpp>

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

        // Names of the files that no model could be read from, when adding parts.
        std::vector<std::string> unreadable;
    };

    struct UnreadableFile
    {
        std::string path;
        std::string problem;   // in words for the user
    };

    // A new place for a part. Its height stays the same.
    struct PartMove
    {
        std::string instanceId;            // or the id of a component, see MeshPieces.h
        std::string buildPlateId;          // where it goes, can be the plate it is on
        glm::vec2 position{ 0.0f };        // on that plate, in mm
    };

    // A part on a plate, some of the parts nested in it, or both.
    struct PartChoice
    {
        std::string instanceId;
        bool isWhole = false;              // the part itself
        std::vector<int> nestedParts;      // by their place in Mesh::parts
    };

    class IWorkspaceService
    {
    public:
        virtual ~IWorkspaceService() = default;

        // Replaces the contents with one project that has one empty plate, and
        // the profile that is in use now.
        virtual void createNew(domain::v1::WorkspaceStore& store) = 0;

        // Adds a project like the one that createNew() makes. Returns its id.
        virtual std::string addProject(domain::v1::WorkspaceStore& store) = 0;

        // The printer, toolheads and print profile of a project. Its plates get
        // the size of the printer.
        virtual void setProjectProfile(domain::v1::WorkspaceStore& store, const std::string& projectId,
            const domain::v1::ProjectProfile& profile) = 0;

        // Returns false, and leaves the workspace as it was, if the file
        // can't be read. Parts are found in the STL library, or else where
        // their file was. Parts found in neither stay in the workspace but
        // have no mesh. Nothing is arranged: parts stay where they were saved.
        virtual bool load(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) = 0;

        // Creates the folder if needed. Returns false if writing fails.
        // load() and save() set Workspace::filePath, createNew() clears it.
        virtual bool save(domain::v1::WorkspaceStore& store, const std::filesystem::path& filePath) = 0;

        // Reads these files ahead of addParts(), which is then quick. Meant for
        // STEP and 3MF files, which can take long: this can run on a worker thread.
        // Returns the files that can't be read. addParts() would try them again.
        virtual std::vector<UnreadableFile> readParts(const std::vector<std::string>& paths) = 0;

        // Which of these files have a saved copy that is from another version of Pistachio,
        // so that it has to be made again. Reading such a file does that, and takes as
        // long as the first time. To tell the user beforehand.
        virtual std::vector<std::string> withOutdatedCopy(const std::vector<std::string>& paths) = 0;

        // The same for the files of the parts in a saved workspace. Empty if it can't be
        // read, load() then says so.
        virtual std::vector<std::string> withOutdatedCopy(const std::filesystem::path& workspaceFile) = 0;

        // Adds the parts in these STL, STEP or 3MF files, as many of each as the file name
        // asks for (_x2), and arranges the plate as arrange() does. The files
        // do not have to be in the STL library: a part from elsewhere keeps the
        // location of its file, so that load() finds it again. A hidden plate is
        // shown when parts are added to it.
        virtual ArrangeResult addParts(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            const std::vector<std::string>& paths) = 0;

        // Adds the parts as addParts() does, but on one plate for each folder
        // that directly holds some of the files, named after the folder, and
        // arranges those plates. Parts that do not fit go to further plates for
        // the same folder. The plates are added to the project of the given
        // plate. If that is the project's only plate and is empty, the first
        // folder uses it.
        virtual ArrangeResult addPartsByFolder(domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
            const std::vector<std::string>& paths) = 0;

        // Lays the plate's parts out from the centre, largest first. A part
        // that does not fit moves to the first other plate of the project
        // with room for it, or else to a new plate added at the end, but never
        // to a hidden plate. The parts already on other plates stay where they
        // are. A part bigger than
        // an empty plate stays with this one: over its middle if it is the only
        // part, or else next to it.
        virtual ArrangeResult arrange(domain::v1::WorkspaceStore& store, const std::string& buildPlateId) = 0;

        // Moves parts over their plate or to another one. Nothing is arranged,
        // and a part can end up beside its plate. Parts and plates that do not
        // exist are skipped. The components of an object move with it. A component that
        // is moved on its own stays with the object, so on the same plate.
        virtual void moveParts(domain::v1::WorkspaceStore& store, const std::vector<PartMove>& moves) = 0;

        // The name in the lists. Several parts can have the same one.
        virtual void renamePart(domain::v1::WorkspaceStore& store, const std::string& instanceId, const std::string& name) = 0;

        // Shows or hides a part. A hidden part is not drawn and not sliced, but
        // keeps its place on the plate, also when arranging.
        virtual void setPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId, bool visible) = 0;

        // The same for a part nested in it, by its place in Mesh::parts. The parts
        // in that one keep their own setting for when it is shown again.
        virtual void setNestedPartVisible(domain::v1::WorkspaceStore& store, const std::string& instanceId,
            int nestedPart, bool visible) = 0;

        // The two above for any number of parts in one go.
        virtual void setPartsVisible(domain::v1::WorkspaceStore& store, const std::vector<PartChoice>& parts, bool visible) = 0;

        // Shows or hides a plate with everything on it. The parts keep their own
        // setting for when the plate is shown again.
        virtual void setPlateVisible(domain::v1::WorkspaceStore& store, const std::string& buildPlateId, bool visible) = 0;

        // Makes all plates the size that their project's printer has in the
        // settings now. New and loaded
        // plates have it already, so this is for when the settings change.
        // Parts keep their distance to the front left corner of the plate.
        // Returns false if the plates had this size. Cheap enough to call every
        // frame.
        virtual bool updateBedSize(domain::v1::WorkspaceStore& store) = 0;
    };

} // namespace ports
