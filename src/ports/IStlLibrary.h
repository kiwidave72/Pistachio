#pragma once

// -----------------------------------------------------------------------
// IStlLibrary.h
//
// Where parts come from, unless they were dropped from elsewhere: the
// repositories and folders of IRepositoryService that are on this computer.
// Workspaces find their parts here by file hash, so scan before loading one.
// Implemented by the pistachio_application plugin. Resolve it from core::ServiceRegistry at the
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
            bool failed = false;   // the last scan: none of the folders could be read
            int  fileCount = 0;    // in the last scan that worked
        };

        virtual ~IStlLibrary() = default;

        // Scans in the background. A failed scan keeps the files found before. If
        // a scan is already running, another one follows it.
        virtual void scan() = 0;
        // From now on only this folder, and not the ones on the list. Not saved.
        virtual void useOnly(const std::string& folder) = 0;

        virtual Status status() const = 0;

        // The files found, as a folder tree. Replaced by the next scan.
        virtual const std::vector<domain::v1::ProjectFolder>& folders() const = 0;
    };

} // namespace ports
