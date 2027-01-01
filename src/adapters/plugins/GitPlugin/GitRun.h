#pragma once

#include "ports/IGitClient.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

// Runs the git program, and turns what it prints into something for the user.
namespace git {

    // Empty if it is not installed. Also finds one that was installed after the
    // app started, which has no up to date PATH.
    std::filesystem::path findProgram();

    struct Result
    {
        bool ok = false;
        int exitCode = -1;
        std::string output;
        std::string problem;   // for the user, empty if ok
    };

    struct Options
    {
        // The repository to work in, empty for none.
        std::string folder;
        // Long enough for what does not go online.
        std::chrono::seconds timeout{ 60 };
        ports::GitWatch watch;
        ports::GitProgress progress;   // for watch, git adds how far it is
        std::string input;             // what git reads
    };

    Result run(const std::vector<std::string>& arguments, const Options& options = {});

    // A new empty folder for temporary files, removed again at the end.
    class TemporaryFolder
    {
    public:
        TemporaryFolder();
        ~TemporaryFolder();
        TemporaryFolder(const TemporaryFolder&) = delete;
        TemporaryFolder& operator=(const TemporaryFolder&) = delete;

        const std::filesystem::path& path() const { return m_path; }

    private:
        std::filesystem::path m_path;
    };

    // Also works for the files of git, which are read-only.
    void removeFolder(const std::filesystem::path& folder);

    std::vector<std::string> split(const std::string& text, char separator);

} // namespace git
