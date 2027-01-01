#include "adapters/plugins/ApplicationPlugin/RepositoryList.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <utility>

using domain::v1::GitRepository;

namespace {

    constexpr int k_version = 1;

    std::string textIn(const nlohmann::json& object, const char* key)
    {
        const auto found = object.find(key);
        return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
    }

    // "Voron 2" -> "voron-2"
    std::string idFromName(const std::string& name)
    {
        std::string id;
        for (const unsigned char c : name)
        {
            if (c < 128 && std::isalnum(c)) id += static_cast<char>(std::tolower(c));
            else if (!id.empty() && id.back() != '-') id += '-';
        }
        while (!id.empty() && id.back() == '-') id.pop_back();
        return id.empty() ? "repository" : id;
    }

}

RepositoryList::RepositoryList(std::filesystem::path file)
    : m_file(std::move(file))
{
    load();
    if (!m_problem.empty()) printf("[Library] %s\n", m_problem.c_str());
}

bool RepositoryList::fileExists() const
{
    std::error_code ignored;
    return std::filesystem::exists(m_file, ignored);
}

void RepositoryList::load()
{
    if (!fileExists()) return;

    const std::string name = m_file.filename().u8string();
    std::ifstream in(m_file, std::ios::binary);
    const nlohmann::json content = nlohmann::json::parse(in, nullptr, /*allow_exceptions*/ false);
    if (!content.is_object() || !content.contains("repositories") || !content["repositories"].is_array()
        || !content.contains("header") || !content["header"].is_object() || textIn(content["header"], "type") != "library")
    {
        m_problem = name + " is not used, because it is not a list of repositories";
        return;
    }
    if (content["header"].value("version", nlohmann::json{}) != k_version)
    {
        m_problem = name + " is not used, because it is from another version of Pistachio";
        return;
    }

    for (const auto& entry : content["repositories"])
    {
        GitRepository repository;
        if (entry.is_object())
        {
            repository = { textIn(entry, "id"), textIn(entry, "name"), textIn(entry, "url"),
                textIn(entry, "folder"), textIn(entry, "branch"), {}, textIn(entry, "type") == "folder" };
            if (const auto folders = entry.find("partFolders"); folders != entry.end() && folders->is_array())
                for (const auto& folder : *folders)
                    if (folder.is_string() && !folder.get<std::string>().empty()) repository.partFolders.push_back(folder.get<std::string>());
        }
        if (repository.id.empty() || repository.folder.empty() || find(repository.id)
            || (!repository.isPlainFolder && !domain::v1::repositoryUrlProblem(repository.url).empty()))
        {
            m_repositories.clear();
            m_problem = name + " is not used, because one of its repositories is not readable";
            return;
        }
        if (repository.name.empty())
            repository.name = repository.isPlainFolder ? repository.folder : domain::v1::repositoryNameFromUrl(repository.url);
        m_repositories.push_back(std::move(repository));
    }
}

const GitRepository* RepositoryList::find(const std::string& id) const
{
    const auto found = std::find_if(m_repositories.begin(), m_repositories.end(), [&](const auto& known) { return known.id == id; });
    return found == m_repositories.end() ? nullptr : &*found;
}

std::string RepositoryList::add(GitRepository& repository)
{
    if (!m_problem.empty()) return m_problem;
    const std::string id = idFromName(repository.name);
    repository.id = id;
    for (int number = 2; find(repository.id); ++number) repository.id = id + "-" + std::to_string(number);

    m_repositories.push_back(repository);
    const std::string problem = save();
    if (!problem.empty()) m_repositories.pop_back();
    return problem;
}

std::string RepositoryList::remove(const std::string& id)
{
    if (!m_problem.empty()) return m_problem;
    const auto before = m_repositories;
    m_repositories.erase(std::remove_if(m_repositories.begin(), m_repositories.end(),
        [&](const auto& known) { return known.id == id; }), m_repositories.end());
    const std::string problem = save();
    if (!problem.empty()) m_repositories = before;
    return problem;
}

std::string RepositoryList::save() const
{
    if (!m_problem.empty()) return m_problem;

    nlohmann::ordered_json content;
    content["header"] = { { "type", "library" }, { "name", "Library" }, { "version", k_version } };
    content["repositories"] = nlohmann::ordered_json::array();
    for (const GitRepository& repository : m_repositories)
        if (repository.isPlainFolder)
            content["repositories"].push_back({ { "id", repository.id }, { "type", "folder" }, { "name", repository.name },
                { "folder", repository.folder } });
        else content["repositories"].push_back({ { "id", repository.id }, { "name", repository.name }, { "url", repository.url },
            { "branch", repository.branch }, { "folder", repository.folder }, { "partFolders", repository.partFolders } });

    // Written next to it first, so that the old list survives a full disk.
    std::filesystem::path unfinished = m_file;
    unfinished += ".new";
    {
        std::ofstream out(unfinished, std::ios::binary);
        out << content.dump(2, ' ', false, nlohmann::ordered_json::error_handler_t::replace) << '\n';
        if (!out.flush()) return m_file.filename().u8string() + " could not be written";
    }
    std::error_code error;
    std::filesystem::rename(unfinished, m_file, error);
    return error ? m_file.filename().u8string() + " could not be written" : std::string{};
}
