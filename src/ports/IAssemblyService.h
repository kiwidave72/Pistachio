#pragma once

// -----------------------------------------------------------------------
// IAssemblyService.h
//
// A printer with one of the toolheads that fit on it and any number of mods, to look at. It has nothing
// to do with the build plates or the workspace. Implemented by the
// pistachio_application plugin. Resolve it from core::ServiceRegistry at the point
// of use, and call it on the main thread. See docs/Pistachio-Mating.md.
// -----------------------------------------------------------------------

#include "domain/ModelCache.h"
#include "ports/IComponentResolver.h"

#include <glm/glm.hpp>

#include <map>
#include <memory>
#include <optional>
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
        bool isOfToolhead = false;     // one of the files of the combination, or a mod for its toolhead
        int mod = -1;                  // which one it is from, by its place in `found`
        int color = 0;                 // files with the same number belong together. 0 is the printer
    };

    // A repository or folder of the library, to look for toolheads in.
    struct AssemblySource
    {
        std::string id;      // of the repository
        std::string name;    // UTF-8
        int files = 0;       // STEP files in it
        bool isIncluded = true;
    };

    // One of the things to pick: a combination, or a mod. By their place in `found`.
    struct AssemblyPick
    {
        int combination = -1;   // or Assembly::k_asInFile. For a mod, the one that it is shown with
        int mod = -1;           // or -1 for the combination itself
        bool operator==(const AssemblyPick& other) const { return combination == other.combination && mod == other.mod; }
        bool operator!=(const AssemblyPick& other) const { return !(*this == other); }
    };

    struct Assembly
    {
        enum class Work { None, LookingForFiles, ReadingPrinter, FindingToolheads, LoadingToolhead, ReadingForPicture };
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
        int foundVersion = 0;    // another one whenever `found` changes
        // The JSON file that it was opened from or saved to, UTF-8, or empty.
        std::string savedFile;
        bool isOnlySaved = false;   // `found` has only what is in that file, not what else would fit

        // What the user has picked, by the places in `found`. Saving saves this. It is
        // not shown yet while its files are being read.
        int kept = k_asInFile;
        std::set<int> keptMods;
        bool isOnlyLooking = false;   // what is shown has something in it that was not picked, see look()

        // The combination that is shown, by its place in `found`, or k_asInFile.
        int shown = k_asInFile;
        std::set<int> shownMods;            // by their place in `found`
        std::map<int, BeamPlacing> placings;   // of all mods that are screwed to a beam
        // The printer, then the files of the combination, then those of the mods. A file
        // can be in here several times, also the printer, for parts of it that a mod moves.
        std::vector<AssemblyFile> files;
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

        // An assembly that was saved. Shows it as soon as its files are read, and does not
        // look for what else fits. What can't be found is left out, and
        // Assembly::problem tells what.
        virtual void openSaved(const std::string& path) = 0;
        // Saves what is shown, with the parts that the user has hidden. Returns false if
        // that did not work, and then Assembly::problem tells why. UTF-8.
        virtual bool save(const std::string& path) = 0;

        // Whether to look for toolheads in a repository. Remembered. If toolheads were
        // found or are being looked for, it looks again. What was read is kept.
        virtual void setSourceIncluded(const std::string& id, bool isIncluded) = 0;

        // Looks for toolheads again.
        virtual void findToolheads() = 0;
        // Stops after the file that it is reading. What was read is kept for next time.
        virtual void stopFinding() = 0;

        // Picks a combination, or the printer as it is in its file. What was shown
        // stays until the files are read. Mods stay if they also go with this one.
        virtual void keep(int combination) = 0;

        // Whether a mod can be picked with the combination that is picked. Those for a
        // toolhead only go with that toolhead.
        virtual bool isModAvailable(int mod) const = 0;
        // Picks a mod or takes it off. Takes off others that are in the same place.
        virtual void setModKept(int mod, bool isKept) = 0;

        // Shows this with everything that was picked, without picking it. With nothing,
        // it shows only what was picked again. Picking something does that too.
        virtual void look(const std::optional<AssemblyPick>& pick) = 0;

        // For a small picture of one pick, on the printer as it is in its file. Null
        // while its files are still being read in the background, which waits for
        // everything else. Ask again in the next frame. Valid until the next call.
        virtual const Assembly* readForPicture(const AssemblyPick& pick) = 0;
        // One of its files can't be read.
        virtual bool isUnreadable(const AssemblyPick& pick) const = 0;

        // For a mod that is screwed to a beam. Puts it on a beam and a side that there
        // are, no more often than it fits, and not past the ends.
        virtual void setModPlacing(int mod, const BeamPlacing& placing) = 0;
        // What to show of such a mod with the toolhead that is shown.
        virtual const ComponentVersion* modVersion(int mod) const = 0;

        virtual void setPartVisible(int file, int part, bool visible) = 0;

        // The name of the repository or folder in the library that this file is from,
        // or else the name of the file. UTF-8.
        virtual std::string sourceName(const std::string& path) const = 0;
    };

} // namespace ports
