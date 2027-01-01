#include "adapters/process/ProcessRunner.h"

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;
#endif

namespace adapters::process {

#ifdef _WIN32

    namespace {

        std::wstring toWide(const std::string& utf8)
        {
            if (utf8.empty()) return {};
            const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
            std::wstring wide(size, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
            return wide;
        }

        // Quotes an argument the way Windows programs split their command line:
        // backslashes only count as escapes in front of a quote.
        std::wstring quoted(const std::wstring& argument)
        {
            std::wstring result = L"\"";
            size_t backslashes = 0;
            for (const wchar_t c : argument)
            {
                if (c == L'"') result.append(backslashes + 1, L'\\');
                backslashes = c == L'\\' ? backslashes + 1 : 0;
                result += c;
            }
            result.append(backslashes, L'\\');
            return result + L'"';
        }

        // The environment of this program with the additions, in the form that
        // CreateProcessW takes: NAME=value, each ending in a zero.
        std::wstring environmentWith(const std::vector<std::pair<std::string, std::string>>& additions)
        {
            std::wstring block;
            wchar_t* const current = GetEnvironmentStringsW();
            for (const wchar_t* entry = current; entry && *entry; entry += wcslen(entry) + 1)
            {
                const bool isReplaced = std::any_of(additions.begin(), additions.end(), [&](const auto& addition)
                    {
                        const std::wstring name = toWide(addition.first) + L'=';
                        return _wcsnicmp(entry, name.c_str(), name.size()) == 0;
                    });
                if (!isReplaced) block.append(entry).push_back(L'\0');
            }
            if (current) FreeEnvironmentStringsW(current);
            for (const auto& [name, value] : additions)
                block.append(toWide(name) + L'=' + toWide(value)).push_back(L'\0');
            block.push_back(L'\0');
            return block;
        }

        HANDLE createForWriting(const std::filesystem::path& file, SECURITY_ATTRIBUTES& attributes)
        {
            return CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &attributes,
                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        }

    }

    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const ProcessOptions& options)
    {
        std::wstring commandLine = quoted(program.wstring());
        for (const std::string& argument : arguments) commandLine += L' ' + quoted(toWide(argument));
        std::wstring environment = environmentWith(options.environment);

        SECURITY_ATTRIBUTES inherited{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        const HANDLE log = createForWriting(options.logFile, inherited);
        const HANDLE output = options.outputFile.empty() ? log : createForWriting(options.outputFile, inherited);
        // Without input, a question from the program ends instead of waiting.
        const HANDLE input = CreateFileW(options.inputFile.empty() ? L"NUL" : options.inputFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited,
            OPEN_EXISTING, 0, nullptr);

        ProcessResult result;
        if (log != INVALID_HANDLE_VALUE && output != INVALID_HANDLE_VALUE && input != INVALID_HANDLE_VALUE)
        {
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = input;
            startup.hStdOutput = output;
            startup.hStdError = log;

            // Holds the program and all that it starts, so that they can be
            // stopped together.
            const HANDLE job = CreateJobObjectW(nullptr, nullptr);

            PROCESS_INFORMATION process{};
            result.started = CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, environment.data(), nullptr,
                &startup, &process) != 0;
            if (result.started)
            {
                const bool inJob = job && AssignProcessToJobObject(job, process.hProcess);
                ResumeThread(process.hThread);

                const auto deadline = std::chrono::steady_clock::now() + options.timeout;
                while (WaitForSingleObject(process.hProcess, 100) == WAIT_TIMEOUT)
                {
                    result.timedOut = std::chrono::steady_clock::now() > deadline;
                    result.cancelled = !result.timedOut && options.keepRunning && !options.keepRunning();
                    if (!result.timedOut && !result.cancelled) continue;

                    if (!inJob || !TerminateJobObject(job, 1)) TerminateProcess(process.hProcess, 1);
                    WaitForSingleObject(process.hProcess, INFINITE);
                    break;
                }
                DWORD exitCode = 1;
                GetExitCodeProcess(process.hProcess, &exitCode);
                result.exitCode = static_cast<int>(exitCode);
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            }
            if (job) CloseHandle(job);
        }
        if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
        if (output != INVALID_HANDLE_VALUE && output != log) CloseHandle(output);
        if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
        return result;
    }

#else

    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const ProcessOptions& options)
    {
        std::vector<char*> argv{ const_cast<char*>(program.c_str()) };
        for (const std::string& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);

        std::vector<std::string> variables;
        for (char** entry = environ; *entry; ++entry)
        {
            const std::string variable = *entry;
            if (std::none_of(options.environment.begin(), options.environment.end(),
                [&](const auto& addition) { return variable.rfind(addition.first + "=", 0) == 0; }))
                variables.push_back(variable);
        }
        for (const auto& [name, value] : options.environment) variables.push_back(name + "=" + value);
        std::vector<char*> envp;
        for (std::string& variable : variables) envp.push_back(variable.data());
        envp.push_back(nullptr);

        // Only what is allowed between fork and exec, because other threads
        // can hold locks.
        constexpr int notStarted = 127;
        const pid_t child = fork();
        if (child == 0)
        {
            setpgid(0, 0);   // so that what it starts can be stopped with it
            const int log = open(options.logFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            const int output = options.outputFile.empty() ? log
                : open(options.outputFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            const int input = open(options.inputFile.empty() ? "/dev/null" : options.inputFile.c_str(), O_RDONLY);
            if (log < 0 || output < 0 || input < 0) _exit(notStarted);
            dup2(input, 0);
            dup2(output, 1);
            dup2(log, 2);
            execve(program.c_str(), argv.data(), envp.data());
            _exit(notStarted);
        }

        ProcessResult result;
        if (child < 0) return result;
        setpgid(child, child);   // whichever of the two is first

        const auto deadline = std::chrono::steady_clock::now() + options.timeout;
        int status = 0;
        for (int round = 0; waitpid(child, &status, WNOHANG) == 0; ++round)
        {
            result.timedOut = std::chrono::steady_clock::now() > deadline;
            result.cancelled = !result.timedOut && round % 5 == 4 && options.keepRunning && !options.keepRunning();
            if (result.timedOut || result.cancelled)
            {
                kill(-child, SIGKILL);
                waitpid(child, &status, 0);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        result.started = result.exitCode != notStarted;
        return result;
    }

#endif

} // namespace adapters::process
