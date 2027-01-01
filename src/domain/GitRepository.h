#pragma once

#include <string>
#include <vector>

namespace domain::v1 {

    // A git repository that parts come from, or a plain folder. Everything is
    // UTF-8.
    struct GitRepository
    {
        std::string id;       // never changes
        std::string name;     // for the user
        std::string url;
        std::string folder;   // of the copy on this computer, absolute
        std::string branch;   // to clone, empty for the one the server suggests
        // The folders in it to fetch and to look for parts in, with '/' between
        // names. Empty for all of them.
        std::vector<std::string> partFolders;
        // Not from git. Then there is no url, branch or partFolders.
        bool isPlainFolder = false;
    };

    // The address without spaces around it or a '/' at the end.
    std::string cleanRepositoryUrl(const std::string& typed);

    // Why this can't be the address of a repository, in words for the user.
    // Empty if it can be. Does not go online.
    std::string repositoryUrlProblem(const std::string& url);

    // "https://github.com/VoronDesign/Voron-2.git" -> "Voron-2"
    std::string repositoryNameFromUrl(const std::string& url);

    // Also if one is the https and the other the ssh address.
    bool isSameRepository(const std::string& urlA, const std::string& urlB);

} // namespace domain::v1
