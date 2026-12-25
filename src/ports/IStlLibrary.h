#pragma once

// -----------------------------------------------------------------------
// IStlLibrary.h
//
// The folder of STL files that parts come from, unless they were dropped from
// elsewhere. Workspaces find their parts here by file hash, so scan before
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
            bool failed = false;   // the last scan
            int  fileCount = 0;    // in the last scan that worked
        };

        virtual ~IStlLibrary() = default;

        // The configured folder, UTF-8.
        virtual std::string folder() const = 0;

        // Saves the setting, without scanning. Returns false, and changes
        // nothing, if the folder does not exist.
        virtual bool setFolder(const std::string& folder) = 0;

        // Scans the configured folder in the background. A failed scan keeps
        // the files found before. Does nothing if a scan is already running.
        virtual void scan() = 0;

        virtual Status status() const = 0;

        // The files found, as a folder tree. Replaced by the next scan.
        virtual const std::vector<domain::v1::ProjectFolder>& folders() const = 0;
    };

} // namespace ports
