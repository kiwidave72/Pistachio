#pragma once

#include "domain/GitRepository.h"

#include <filesystem>
#include <string>
#include <vector>

// The list of repositories and plain folders, saved in pistachio.library.json:
//
// {
//   "header": { "type": "library", "name": "Library", "version": 1 },
//   "repositories": [ { "id": "voron-2", "name": "Voron-2", "url": "https://...",
//       "branch": "", "folder": "C:/...", "partFolders": [ "STLs" ] },
//     { "id": "my-parts", "type": "folder", "name": "My parts", "folder": "C:/..." } ]
// }
class RepositoryList
{
public:
    // Reads the file, if there is one.
    explicit RepositoryList(std::filesystem::path file);

    bool fileExists() const;
    // Why the file could not be used. It is then never written, so that nothing
    // in it is lost.
    const std::string& problem() const { return m_problem; }

    const std::vector<domain::v1::GitRepository>& all() const { return m_repositories; }
    const domain::v1::GitRepository* find(const std::string& id) const;

    // These save the file, and return the problem. Adding sets a new id.
    std::string add(domain::v1::GitRepository& repository);
    std::string remove(const std::string& id);
    std::string save() const;

private:
    void load();

    std::filesystem::path m_file;
    std::string m_problem;
    std::vector<domain::v1::GitRepository> m_repositories;
};
