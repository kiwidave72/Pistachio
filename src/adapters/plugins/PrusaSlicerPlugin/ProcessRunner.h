#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace prusa {

    struct ProcessResult
    {
        bool started = false;
        bool timedOut = false;
        int exitCode = -1;
    };

    // Runs a program without a window and waits for it. What it prints goes to
    // logFile. The arguments are UTF-8 and need no quotes. A program that takes
    // longer than the timeout is stopped.
    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const std::filesystem::path& logFile, std::chrono::seconds timeout);

} // namespace prusa
