#include "adapters/plugins/PrusaSlicerPlugin/ProcessRunner.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

namespace prusa {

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

    }

    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const std::filesystem::path& logFile, std::chrono::seconds timeout)
    {
        std::wstring commandLine = quoted(program.wstring());
        for (const std::string& argument : arguments) commandLine += L' ' + quoted(toWide(argument));

        SECURITY_ATTRIBUTES inherited{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
        const HANDLE log = CreateFileW(logFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherited,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        // Without input, a question from the program ends instead of waiting.
        const HANDLE noInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited,
            OPEN_EXISTING, 0, nullptr);

        ProcessResult result;
        if (log != INVALID_HANDLE_VALUE && noInput != INVALID_HANDLE_VALUE)
        {
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = noInput;
            startup.hStdOutput = log;
            startup.hStdError = log;

            PROCESS_INFORMATION process{};
            result.started = CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != 0;
            if (result.started)
            {
                const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
                if (WaitForSingleObject(process.hProcess, static_cast<DWORD>(milliseconds)) != WAIT_OBJECT_0)
                {
                    result.timedOut = true;
                    TerminateProcess(process.hProcess, 1);
                    WaitForSingleObject(process.hProcess, INFINITE);
                }
                DWORD exitCode = 1;
                GetExitCodeProcess(process.hProcess, &exitCode);
                result.exitCode = static_cast<int>(exitCode);
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            }
        }
        if (noInput != INVALID_HANDLE_VALUE) CloseHandle(noInput);
        if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
        return result;
    }

#else

    ProcessResult runProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments,
        const std::filesystem::path& logFile, std::chrono::seconds timeout)
    {
        std::vector<char*> argv{ const_cast<char*>(program.c_str()) };
        for (const std::string& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);

        // Only what is allowed between fork and exec, because other threads
        // can hold locks.
        constexpr int notStarted = 127;
        const pid_t child = fork();
        if (child == 0)
        {
            const int log = open(logFile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            const int noInput = open("/dev/null", O_RDONLY);
            if (log < 0 || noInput < 0) _exit(notStarted);
            dup2(noInput, 0);
            dup2(log, 1);
            dup2(log, 2);
            execv(program.c_str(), argv.data());
            _exit(notStarted);
        }

        ProcessResult result;
        if (child < 0) return result;

        const auto deadline = std::chrono::steady_clock::now() + timeout;
        int status = 0;
        while (waitpid(child, &status, WNOHANG) == 0)
        {
            if (std::chrono::steady_clock::now() > deadline)
            {
                result.timedOut = true;
                kill(child, SIGKILL);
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

} // namespace prusa
