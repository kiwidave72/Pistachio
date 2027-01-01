#pragma once

#include "ports/IGitClient.h"

// Runs the git program, which has to be installed. Keeps nothing, so that it can
// be used from several threads at once.
class GitClient final : public ports::IGitClient
{
public:
    ports::GitProgram program() override;

    ports::GitRemote inspect(const std::string& url, const std::string& branch, const ports::GitWatch& watch) override;
    std::string clone(const domain::v1::GitRepository& repository, const ports::GitWatch& watch) override;
    std::string fetch(const std::string& folder, const ports::GitWatch& watch) override;
    std::string pull(const std::string& folder, const ports::GitWatch& watch) override;
    std::string switchBranch(const std::string& folder, const std::string& branch, const ports::GitWatch& watch) override;

    ports::GitStatus status(const std::string& folder) override;
    ports::GitLog log(const std::string& folder) override;
    std::string readme(const std::string& folder) override;
    ports::GitClone identify(const std::string& folder) override;
    ports::GitBranches branches(const std::string& folder, const ports::GitWatch& watch) override;

private:
    std::string fetchCommits(const std::string& folder, const ports::GitWatch& watch, int step);
};
