#pragma once

// -----------------------------------------------------------------------
// IAssemblyService.h
//
// A printer with one of the toolheads that fit on it, to look at. It has nothing
// to do with the build plates or the workspace. Implemented by the
// pistachio_application plugin. Resolve it from core::ServiceRegistry at the point
// of use, and call it on the main thread. See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"
#include "ports/IComponentResolver.h"

#include <glm/glm.hpp>

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ports {

    // One CAD file in the assembly.
    struct AssemblyFile
    {
        std::string path;    // UTF-8
        std::shared_ptr<domain::v1::Mesh> mesh;
        glm::mat4 placement{ 1.0f };   // from the mesh to the coordinates of the printer's file
        std::set<int> hiddenParts;     // by their place in Mesh::parts
    };

    // A repository or folder of the library, to look for toolheads in.
    struct AssemblySource
    {
        std::string id;      // of the repository
        std::string name;    // UTF-8
        int files = 0;       // STEP files in it
        bool isIncluded = true;
    };

    struct Assembly
    {
        enum class Work { None, LookingForFiles, ReadingPrinter, FindingToolheads, LoadingToolhead };
        static constexpr int k_asInFile = -1;

        std::string printer;     // the file, UTF-8. Empty if none was chosen
        Work work = Work::None;  // in the background
        std::string workFile;    // the file it is busy with, UTF-8
        std::string problem;     // with the last thing that was done, in words for the user

        // The STEP files in the repositories and folders of the library, UTF-8.
        bool hasLibraryFiles = false;
        std::vector<std::string> libraryFiles;
        std::vector<AssemblySource> sources;   // those with STEP files in them

        bool hasFound = false;   // then `found` is valid
        ComponentResolveResult found;

        // The combination that is shown, by its place in `found`, or k_asInFile.
        int shown = k_asInFile;
        std::vector<AssemblyFile> files;    // the printer, then the files of the combination
        std::vector<int> replacedParts;     // of the printer, by their place in Mesh::parts
        int version = 0;                    // another one whenever `files` changes
    };

    class IAssemblyService
    {
    public:
        virtual ~IAssemblyService() = default;

        virtual const Assembly& assembly() const = 0;

        // Opens the printer of last time, if there is one, and looks which files there
        // are in the library. Only the first time.
        virtual void start() = 0;

        // Looks for files again, for when the library has changed.
        virtual void refreshLibrary() = 0;

        // A STEP file, or a ZIP file with one in it, UTF-8. Shows it as soon as it is
        // read, and then looks for everything in the library that fits on it.
        virtual void openPrinter(const std::string& path) = 0;

        // Whether to look for toolheads in a repository. Remembered. If toolheads were
        // found or are being looked for, it looks again. What was read is kept.
        virtual void setSourceIncluded(const std::string& id, bool isIncluded) = 0;

        // Looks for toolheads again.
        virtual void findToolheads() = 0;
        // Stops after the file that it is reading. What was read is kept for next time.
        virtual void stopFinding() = 0;

        // Shows a combination, or the printer as it is in its file. What was shown
        // stays until the files are read.
        virtual void show(int combination) = 0;

        virtual void setPartVisible(int file, int part, bool visible) = 0;

        // The name of the repository or folder in the library that this file is from,
        // or else the name of the file. UTF-8.
        virtual std::string sourceName(const std::string& path) const = 0;
    };

} // namespace ports
