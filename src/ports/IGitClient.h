#pragma once

// -----------------------------------------------------------------------
// IGitClient.h
//
// Git, read only: nothing here commits, pushes or throws away changes.
// Implemented by the pistachio_git plugin, which runs the git program. Resolve
// it from core::ServiceRegistry at the point of use.
//
// Every call blocks, most of them for as long as the network takes, so use it
// on a worker thread. All strings are UTF-8. A `problem` is in words for the
// user, and empty if all went well.
// -----------------------------------------------------------------------

#include "domain/GitRepository.h"

#include <functional>
#include <string>
#include <vector>

namespace ports {

    // How far git is, in words for the user.
    struct GitProgress
    {
        std::string doing;        // "Downloading the files"
        std::string detail;       // "378 of 402, 34.93 MiB, 3.10 MiB/s", can be empty
        float fraction = -1.0f;   // of this step, from 0 to 1, or below 0 if not known
        int step = 0;             // from 1, or 0 if there is only one
        int steps = 0;
    };

    // Called while git works. Git is stopped when it returns false.
    using GitWatch = std::function<bool(const GitProgress& progress)>;

    struct GitProgram
    {
        std::string version;   // "2.52.0"
        std::string problem;   // it is not installed, or too old
    };

    // What is on the server.
    struct GitRemote
    {
        struct Folder
        {
            std::string name;
            int partFiles = 0;   // STL, STEP and 3MF files, at any depth
        };

        std::string problem;
        std::string branch;                  // the one that was looked at
        std::vector<std::string> branches;
        std::string readme;                  // empty if there is none
        std::vector<Folder> folders;         // the outermost ones
        int partFiles = 0;                   // in the whole repository
        std::string warning;                 // something that won't work
    };

    // The copy on this computer. Ahead, behind and the latest commits of the
    // server are as of the last fetch.
    struct GitStatus
    {
        std::string problem;
        bool isCloned = false;
        std::string branch;        // empty if a single commit is checked out
        std::string commit;        // short
        std::string commitDate;    // 2026-12-31
        bool hasUpstream = false;  // whether the branch is also on the server
        int ahead = 0;             // commits that the server does not have
        int behind = 0;            // commits that are only on the server
        int changedFiles = 0;      // not committed
    };

    struct GitCommit
    {
        std::string commit;   // short
        std::string date;     // 2026-12-31
        std::string author;
        std::string subject;
        bool isNew = false;   // only on the server, a pull brings it
    };

    struct GitLog
    {
        std::string problem;
        std::vector<GitCommit> commits;   // newest first
    };

    struct GitBranches
    {
        std::string problem;
        std::vector<std::string> names;
    };

    // A folder that somebody cloned before.
    struct GitClone
    {
        std::string problem;
        std::string url;
        std::string root;     // the folder of the clone
        std::string inside;   // where the given folder is in it, empty for the root
    };

    class IGitClient
    {
    public:
        virtual ~IGitClient() = default;

        // Looks for the program every time, so it finds one that was just installed.
        virtual GitProgram program() = 0;

        // Checks that there is a repository, and reads its README and the names of
        // its files without fetching the rest. An empty branch is the one that the
        // server suggests.
        virtual GitRemote inspect(const std::string& url, const std::string& branch, const GitWatch& watch) = 0;

        // These return the problem. The folder to clone to must not exist, or be
        // empty. Nothing stays behind if it fails.
        virtual std::string clone(const domain::v1::GitRepository& repository, const GitWatch& watch) = 0;
        virtual std::string fetch(const std::string& folder, const GitWatch& watch) = 0;
        // Only if nothing has to be merged.
        virtual std::string pull(const std::string& folder, const GitWatch& watch) = 0;
        virtual std::string switchBranch(const std::string& folder, const std::string& branch, const GitWatch& watch) = 0;

        // These do not go online.
        virtual GitStatus status(const std::string& folder) = 0;
        virtual GitLog log(const std::string& folder) = 0;
        virtual std::string readme(const std::string& folder) = 0;   // empty if there is none
        virtual GitClone identify(const std::string& folder) = 0;

        // On the server.
        virtual GitBranches branches(const std::string& folder, const GitWatch& watch) = 0;
    };

} // namespace ports
