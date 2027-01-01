#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// Runs other programs, such as PrusaSlicer and git.
namespace adapters::process {

    struct ProcessResult
    {
        bool started = false;
        bool timedOut = false;
        bool cancelled = false;
        int exitCode = -1;
    };

    struct ProcessOptions
    {
        // What the program prints goes here.
        std::filesystem::path logFile;
        // If set, only errors go to logFile, and the rest goes here.
        std::filesystem::path outputFile;
        // What the program reads, nothing if not set.
        std::filesystem::path inputFile;
        // A program that takes longer is stopped.
        std::chrono::seconds timeout{ 60 };
        // Added to the environment of this program, as UTF-8.
        std::vector<std::pair<std::string, std::string>> environment;
        // Called about ten times a second while the program runs. It is stopped
        // when this returns false.
        std::function<bool()> keepRunning;
    };

    // Runs a program without a window and waits for it. The arguments are UTF-8
    // and need no quotes. Stopping it also stops the programs it started.
    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const ProcessOptions& options);

} // namespace adapters::process
