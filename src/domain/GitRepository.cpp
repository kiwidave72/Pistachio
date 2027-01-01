#include "domain/GitRepository.h"

#include <algorithm>
#include <cctype>
#include <optional>

namespace domain::v1 {

    namespace {

        std::string lowerCase(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        struct UrlParts
        {
            std::string scheme;   // "https", "ssh", or what else is there
            std::string user;     // with the password, if there is one
            std::string host;     // lower case, with the port
            std::string path;     // without '/' at the start
        };

        // Takes "scheme://user@host/path", and "user@host:path" for ssh.
        std::optional<UrlParts> split(const std::string& url)
        {
            UrlParts parts;
            std::string rest;
            char pathStart = '/';
            if (const size_t scheme = url.find("://"); scheme != std::string::npos)
            {
                parts.scheme = lowerCase(url.substr(0, scheme));
                rest = url.substr(scheme + 3);
            }
            else
            {
                const size_t at = url.find('@');
                if (at == std::string::npos || url.find(':', at) == std::string::npos) return std::nullopt;
                parts.scheme = "ssh";
                pathStart = ':';
                rest = url;
            }

            const size_t at = rest.find('@');
            if (at != std::string::npos && at < rest.find('/'))
            {
                parts.user = rest.substr(0, at);
                rest = rest.substr(at + 1);
            }
            const size_t end = rest.find(pathStart);
            parts.host = lowerCase(rest.substr(0, end));
            if (end != std::string::npos) parts.path = rest.substr(end + 1);
            while (!parts.path.empty() && parts.path.front() == '/') parts.path.erase(0, 1);
            return parts;
        }

        std::string withoutGitEnding(std::string path)
        {
            while (!path.empty() && path.back() == '/') path.pop_back();
            if (path.size() > 4 && lowerCase(path.substr(path.size() - 4)) == ".git") path.resize(path.size() - 4);
            return path;
        }

    }

    std::string cleanRepositoryUrl(const std::string& typed)
    {
        const char* spaces = " \t\r\n";
        const size_t first = typed.find_first_not_of(spaces);
        if (first == std::string::npos) return {};
        std::string url = typed.substr(first, typed.find_last_not_of(spaces) - first + 1);
        while (!url.empty() && url.back() == '/') url.pop_back();
        return url;
    }

    std::string repositoryUrlProblem(const std::string& url)
    {
        if (url.empty()) return "Type the address of a repository";
        if (std::any_of(url.begin(), url.end(), [](unsigned char c) { return c <= ' ' || c > '~' || c == '\\' || c == '"'; }))
            return "There is a character in this address that can't be in one";

        const auto parts = split(url);
        if (!parts || (parts->scheme != "https" && parts->scheme != "ssh"))
            return "The address has to start with https:// or ssh://, or look like git@github.com:owner/name";
        if (parts->host.empty() || parts->host.front() == '-' || parts->host.front() == ':' || (!parts->user.empty() && parts->user.front() == '-'))
            return "There is no server name in this address";
        if (parts->user.find(':') != std::string::npos)
            return "Leave the password out of the address. Git asks for it, or remembers it, by itself";
        if (withoutGitEnding(parts->path).empty() || parts->path.front() == '-')
            return "There is no repository name after the server name";
        if (parts->path.find_first_of("?#") != std::string::npos)
            return "This is a web page. Use the address of the repository, without the part from ? or #";

        // Copied from the browser while looking at a file or folder.
        if (parts->host == "github.com")
        {
            const auto slashes = std::count(parts->path.begin(), parts->path.end(), '/');
            if (slashes == 0) return "This is the address of an owner. Add the name of the repository";
            if (slashes > 1)
            {
                const size_t end = parts->path.find('/', parts->path.find('/') + 1);
                return "This is a page in a repository. Use https://github.com/" + parts->path.substr(0, end);
            }
        }
        return {};
    }

    std::string repositoryNameFromUrl(const std::string& url)
    {
        const std::string path = withoutGitEnding(url);
        const size_t start = path.find_last_of("/:");
        return start == std::string::npos ? path : path.substr(start + 1);
    }

    bool isSameRepository(const std::string& urlA, const std::string& urlB)
    {
        const auto a = split(urlA);
        const auto b = split(urlB);
        return a && b && a->host == b->host
            && lowerCase(withoutGitEnding(a->path)) == lowerCase(withoutGitEnding(b->path));
    }

} // namespace domain::v1
