#include "adapters/plugins/GitPlugin/GitRun.h"

#include "adapters/process/ProcessRunner.h"
#include "core/GuidUtils.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
    constexpr const char* k_programName = "git.exe";
    constexpr char k_pathSeparator = ';';

    std::string environmentVariable(const wchar_t* name)
    {
        const wchar_t* value = _wgetenv(name);
        return value ? fs::path(value).u8string() : std::string{};
    }
    std::string searchPath() { return environmentVariable(L"PATH"); }
#else
    constexpr const char* k_programName = "git";
    constexpr char k_pathSeparator = ':';

    std::string searchPath()
    {
        const char* value = std::getenv("PATH");
        return value ? value : "";
    }
#endif

    std::string readAll(const fs::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }

    // Git prints "Receiving objects:  45% (9/20), 1.2 MiB | 3.1 MiB/s" over and
    // over on the same line. Adds the latest of those.
    void readProgress(const fs::path& logFile, ports::GitProgress& progress)
    {
        constexpr std::streamoff enough = 400;
        std::ifstream in(logFile, std::ios::binary | std::ios::ate);
        const std::streamoff size = in ? static_cast<std::streamoff>(in.tellg()) : 0;
        if (size <= 0) return;
        in.seekg((std::max)(std::streamoff{ 0 }, size - enough));
        const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };

        const size_t percent = text.rfind('%');
        if (percent == std::string::npos) return;
        size_t digits = percent;
        while (digits > 0 && std::isdigit(static_cast<unsigned char>(text[digits - 1]))) --digits;
        const size_t colon = text.rfind(':', percent);
        if (digits == percent || percent - digits > 3 || colon == std::string::npos) return;

        const size_t lineEnd = text.find_last_of("\r\n", colon);
        const size_t start = lineEnd == std::string::npos ? 0 : lineEnd + 1;
        const std::string phase = text.substr(start, colon - start);
        if (phase.rfind("remote: ", 0) == 0)
        {
            progress.detail = "The server is preparing the files";
            return;
        }
        progress.fraction = std::stoi(text.substr(digits, percent - digits)) / 100.0f;

        // " (9/20), 1.2 MiB | 3.1 MiB/s, done." -> "9 of 20, 1.2 MiB, 3.1 MiB/s"
        std::string numbers = text.substr(percent + 1, text.find_first_of("\r\n", percent) - percent - 1);
        for (const auto& [from, to] : { std::pair{ " (", "" }, { "/", " of " }, { ")", "" }, { " | ", ", " }, { ", done.", "" } })
            if (const size_t at = numbers.find(from); at != std::string::npos) numbers.replace(at, std::strlen(from), to);

        const std::string prefix = phase == "Receiving objects" || phase == "Updating files" ? "" : phase == "Resolving deltas" ? "Unpacking " : phase + " ";
        progress.detail = prefix + numbers;
    }

    // The messages that a user can do something about, in plain words.
    std::string explain(const std::string& log)
    {
        const auto has = [&](const char* text) { return log.find(text) != std::string::npos; };

        if (has("Could not resolve host") || has("Could not resolve hostname"))
            return "The server was not found. Check the address and the network connection";
        if (has("Failed to connect") || has("Connection refused") || has("Connection timed out") || has("Operation too slow")
            || has("Network is unreachable"))
            return "The server does not answer. Check the network connection";
        if (has("Host key verification failed"))
            return "This server was not used with ssh before. Connect to it once in a terminal, or use the https address";
        if (has("epository not found") || has("could not read Username") || has("could not read Password")
            || has("Authentication failed") || has("interactivity has been disabled") || has("Permission denied (publickey")
            || has("does not appear to be a git repository"))
            return "There is no repository at this address, or it is private and Git is not signed in to it";
        if (has("not found") && has("repository '"))
            return "There is no repository at this address";
        if (has("SSL certificate problem"))
            return "The security certificate of this server is not valid";
        if (has("Not possible to fast-forward") || has("Diverging branches"))
            return "There are commits here that the server does not have, and the other way around. "
                   "Pistachio is read only, so merge them with Git";
        if (has("would be overwritten by"))
            return "Files that you changed are also different there, so nothing was done. Commit or undo your changes with Git";
        if (has("no upstream configured") || has("HEAD does not point to a branch") || has("couldn't find remote ref") || has("no such ref was fetched"))
            return "This branch is not on the server, so there is nothing to get. Switch to another one";
        if (has("dubious ownership"))
            return "Git does not trust this folder, because it belongs to another user of this computer";
        if (has("not a git repository"))
            return "This folder is not in a git repository";
        if (has("index.lock") || has("Another git process"))
            return "Another program is using this repository. Try again when it is done";
        if (has("No space left") || has("not enough space"))
            return "The disk is full";
        if (has("Filename too long"))
            return "The path of a file gets too long for Windows. Use a shorter folder";
        if (has("transport '"))
            return "Only https and ssh addresses can be used";

        // The first of these is the cause, others can follow from it.
        std::string found;
        for (std::string line : git::split(log, '\n'))
        {
            while (!line.empty() && line.back() == '\r') line.pop_back();
            for (const char* start : { "fatal: ", "error: " })
                if (found.empty() && line.rfind(start, 0) == 0) found = line.substr(7);
        }
        return found.empty() ? "Git could not do this" : "Git says: " + found;
    }

    // Uses the ssh settings of the user, if there are any. Without them ssh could
    // wait for an answer that nobody can give.
    bool usesOwnSsh()
    {
        return std::getenv("GIT_SSH_COMMAND") || std::getenv("GIT_SSH");
    }

}

std::vector<std::string> git::split(const std::string& text, char separator)
{
    std::vector<std::string> parts;
    for (size_t start = 0; start < text.size();)
    {
        const size_t end = (std::min)(text.find(separator, start), text.size());
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

fs::path git::findProgram()
{
    std::vector<fs::path> folders;
    for (const std::string& folder : split(searchPath(), k_pathSeparator))
        // Not the current folder, which could have any program in it.
        if (fs::u8path(folder).is_absolute()) folders.push_back(fs::u8path(folder));
#ifdef _WIN32
    for (const auto& [variable, folder] : { std::pair{ L"ProgramFiles", "Git/cmd" }, { L"ProgramW6432", "Git/cmd" },
        { L"LOCALAPPDATA", "Programs/Git/cmd" } })
        if (const std::string parent = environmentVariable(variable); !parent.empty())
            folders.push_back(fs::u8path(parent) / folder);
#endif
    for (const fs::path& folder : folders)
    {
        std::error_code ignored;
        if (fs::is_regular_file(folder / k_programName, ignored)) return folder / k_programName;
    }
    return {};
}

git::TemporaryFolder::TemporaryFolder()
    : m_path(fs::temp_directory_path() / "pistachio-git" / utils::generateGuid())
{
    fs::create_directories(m_path);
}

git::TemporaryFolder::~TemporaryFolder()
{
    removeFolder(m_path);
}

void git::removeFolder(const fs::path& folder)
{
    std::error_code ignored;
#ifdef _WIN32
    for (auto entry = fs::recursive_directory_iterator(folder, ignored); !ignored && entry != fs::end(entry); entry.increment(ignored))
        if (!entry->is_symlink(ignored) && entry->is_regular_file(ignored))
            fs::permissions(entry->path(), fs::perms::owner_write, fs::perm_options::add, ignored);
#endif
    fs::remove_all(folder, ignored);
}

git::Result git::run(const std::vector<std::string>& arguments, const Options& options)
{
    Result result;
    const fs::path program = findProgram();
    if (program.empty())
    {
        result.problem = "Git is not installed";
        return result;
    }

    const TemporaryFolder files;
    adapters::process::ProcessOptions process;
    process.logFile = files.path() / "errors.txt";
    process.outputFile = files.path() / "output.txt";
    process.timeout = options.timeout;
    if (!options.input.empty())
    {
        process.inputFile = files.path() / "input.txt";
        std::ofstream(process.inputFile, std::ios::binary) << options.input;
    }
    // English, because explain() reads the messages. And no questions, because
    // there is no window to answer them in.
    process.environment = { { "LC_ALL", "C" }, { "LANGUAGE", "en" }, { "GIT_TERMINAL_PROMPT", "0" }, { "GCM_INTERACTIVE", "false" } };
    if (options.watch)
        process.keepRunning = [&]()
            {
                ports::GitProgress progress = options.progress;
                readProgress(process.logFile, progress);
                return options.watch(progress);
            };

    // A repository is somebody else's content: only what we expect is allowed.
    std::vector<std::string> all;
    for (const char* setting : { "protocol.allow=never", "protocol.https.allow=always", "protocol.ssh.allow=always",
        "submodule.recurse=false", "merge.autoStash=false", "core.fsmonitor=false", "core.longpaths=true", "core.quotePath=false",
        "http.lowSpeedLimit=1000", "http.lowSpeedTime=60" })
        all.insert(all.end(), { "-c", setting });
    if (!usesOwnSsh()) process.environment.push_back({ "GIT_SSH_COMMAND", "ssh -o BatchMode=yes" });
    if (!options.folder.empty()) all.insert(all.end(), { "-C", options.folder });
    all.insert(all.end(), arguments.begin(), arguments.end());

    const auto ended = adapters::process::runProcess(program, all, process);
    result.output = readAll(process.outputFile);
    result.exitCode = ended.exitCode;
    result.ok = ended.started && !ended.timedOut && !ended.cancelled && ended.exitCode == 0;
    if (result.ok) return result;

    if (!ended.started) result.problem = "Git could not be started";
    else if (ended.cancelled) result.problem = "Cancelled";
    else if (ended.timedOut) result.problem = "Git took too long and was stopped";
    else
    {
        const std::string log = readAll(process.logFile);
        result.problem = explain(log);
        // Some only ask a question, and no is not an error.
        if (!log.empty()) printf("[Git] %s failed: %s\n", arguments.front().c_str(), log.substr(log.size() - (std::min)(log.size(), size_t{ 1500 })).c_str());
    }
    return result;
}
