#pragma once

// -----------------------------------------------------------------------
// IStlLibrary.h
//
// Where parts come from, unless they were dropped from elsewhere: the
// repositories of IRepositoryService that are on this computer, and the STL
// folder. Workspaces find their parts here by file hash, so scan before
// loading one. Implemented by the
// pistachio_application plugin. Resolve it from core::ServiceRegistry at the
// point of use, and use it on the main thread only.
// -----------------------------------------------------------------------

#include "domain/ProjectFolder.h"

#include <string>
#include <vector>

namespace ports {

    // Published on the main thread when a scan ends, also when it failed.
    inline constexpr const char* k_stlLibraryScanFinished = "library.scan.finished";

    class IStlLibrary
    {
    public:
        struct Status
        {
            bool scanning = false;
            bool failed = false;   // the last scan, of everything
            int  fileCount = 0;    // in the last scan that worked
        };

        virtual ~IStlLibrary() = default;

        // The STL folder from the settings, UTF-8. Not looked at on its own if it
        // is in a repository of the list.
        virtual std::string folder() const = 0;

        // Saves the setting, without scanning. Returns false, and changes
        // nothing, if the folder does not exist.
        virtual bool setFolder(const std::string& folder) = 0;

        // Scans in the background. A failed scan keeps the files found before. If
        // a scan is already running, another one follows it.
        virtual void scan() = 0;
        // From now on only this folder, and no repositories. Not saved.
        virtual void useOnly(const std::string& folder) = 0;

        virtual Status status() const = 0;

        // The files found, as a folder tree. Replaced by the next scan.
        virtual const std::vector<domain::v1::ProjectFolder>& folders() const = 0;
    };

} // namespace ports
