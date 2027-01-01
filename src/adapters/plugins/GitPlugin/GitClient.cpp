#include "adapters/plugins/GitPlugin/GitClient.h"

#include "adapters/loaders/PartMeshLoader.h"
#include "adapters/plugins/GitPlugin/GitRun.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>
#include <thread>

namespace fs = std::filesystem;

using git::split;

namespace {

    // Cancel stops these earlier.
    constexpr std::chrono::minutes k_shortOnline{ 5 };
    constexpr std::chrono::hours k_longOnline{ 6 };

    // How many commits a clone gets, which is what the log can show.
    constexpr const char* k_depth = "50";
    constexpr const char* k_logLength = "50";

    // What changes files: get the commits, download the files, and write them.
    constexpr int k_steps = 3;

    constexpr size_t k_longestReadme = 200000;

    std::string firstLine(const std::string& text)
    {
        return text.substr(0, text.find_first_of("\r\n"));
    }

    git::Options in(const std::string& folder)
    {
        git::Options options;
        options.folder = folder;
        return options;
    }

    git::Options online(const std::string& folder, const ports::GitWatch& watch, std::string doing, std::chrono::seconds timeout,
        int step = 0)
    {
        git::Options options;
        options.folder = folder;
        options.timeout = timeout;
        options.watch = watch;
        options.progress.doing = std::move(doing);
        options.progress.step = step;
        options.progress.steps = step > 0 ? k_steps : 0;
        return options;
    }

    // "git version 2.52.0.windows.1" -> "2.52.0"
    std::string versionFrom(const std::string& text)
    {
        const size_t start = text.find_first_of("0123456789");
        if (start == std::string::npos) return {};
        std::string version = text.substr(start, text.find_first_not_of("0123456789.", start) - start);
        while (!version.empty() && version.back() == '.') version.pop_back();
        return version;
    }

    // Sparse checkout is from 2.25.
    bool isNewEnough(const std::string& version)
    {
        int major = 0, minor = 0;
        return std::sscanf(version.c_str(), "%d.%d", &major, &minor) == 2 && (major > 2 || (major == 2 && minor >= 25));
    }

    // From lines such as "ref: refs/heads/main<tab>HEAD" and "<hash><tab>refs/heads/main".
    void readBranches(const std::string& output, std::vector<std::string>& names, std::string* suggested)
    {
        const std::string heads = "refs/heads/";
        for (const std::string& line : split(output, '\n'))
        {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            const std::string left = line.substr(0, tab), right = line.substr(tab + 1);
            if (right.rfind(heads, 0) == 0) names.push_back(right.substr(heads.size()));
            else if (suggested && right == "HEAD" && left.rfind("ref: " + heads, 0) == 0) *suggested = left.substr(5 + heads.size());
        }
    }

    // GitHub shows the first one it finds of these too. Empty if there is none.
    std::string findReadme(const std::vector<std::string>& files)
    {
        std::string found;
        int bestRank = 1000;
        for (const std::string& file : files)
        {
            std::string name = file;
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            int rank = 0;
            for (const char* folder : { ".github/", "", "docs/" })
                for (const char* ending : { ".md", ".markdown", ".txt", ".rst", "" })
                {
                    if (name == std::string(folder) + "readme" + ending && rank < bestRank)
                    {
                        bestRank = rank;
                        found = file;
                    }
                    ++rank;
                }
        }
        return found;
    }

    std::string readFileOfHead(const std::string& folder, const std::string& file, const ports::GitWatch& watch = {})
    {
        // Can go online, for a file that was not fetched yet.
        std::string text = git::run({ "show", "HEAD:" + file }, online(folder, watch, "Reading " + file, k_shortOnline)).output;
        if (text.size() > k_longestReadme) text = text.substr(0, k_longestReadme) + "\n\n(The rest is not shown)";
        return text;
    }

    // Or else git would look for a repository in the folders around it.
    std::string cloneProblem(const std::string& folder)
    {
        std::error_code ignored;
        return !folder.empty() && fs::exists(fs::u8path(folder) / ".git", ignored) ? "" : "There is no clone in " + folder;
    }

    std::string branchToFetch(const std::string& branch)
    {
        return "+refs/heads/" + branch + ":refs/remotes/origin/" + branch;
    }

    // Like our own clones. Others follow all branches.
    bool followsSomeBranches(const std::string& folder)
    {
        const std::string followed = git::run({ "config", "--get-all", "remote.origin.fetch" }, in(folder)).output;
        return !followed.empty() && followed.find("refs/heads/*:") == std::string::npos;
    }

    // Whether a sparse checkout with these folders has the file. It also has the
    // files next to them, and next to the folders they are in.
    bool isCheckedOut(const std::string& file, const std::vector<std::string>& folders)
    {
        const size_t slash = file.rfind('/');
        if (slash == std::string::npos) return true;
        const std::string parent = file.substr(0, slash + 1);
        return std::any_of(folders.begin(), folders.end(), [&](const std::string& folder)
            { return parent.rfind(folder + "/", 0) == 0 || (folder + "/").rfind(parent, 0) == 0; });
    }

    // Our clones have no file contents until they are needed. Git would get them
    // by itself when it writes the files, but without saying how far it is. So
    // this downloads what the commit needs before that. Returns the problem.
    std::string downloadFiles(const std::string& folder, const std::string& commit, const ports::GitWatch& watch)
    {
        const auto setting = [&](const char* name) { return firstLine(git::run({ "config", "--type=bool", "--get", name }, in(folder)).output) == "true"; };
        if (!setting("remote.origin.promisor")) return {};
        const bool isSparse = setting("core.sparseCheckout");
        if (isSparse && !setting("core.sparseCheckoutCone")) return {};   // patterns, leave those to git
        std::vector<std::string> folders;
        if (isSparse) folders = split(git::run({ "sparse-checkout", "list" }, in(folder)).output, '\n');

        std::set<std::string> missing;
        for (const std::string& line : split(git::run({ "rev-list", "--objects", "--no-walk", "--missing=print", commit }, in(folder)).output, '\n'))
            if (line.rfind('?', 0) == 0) missing.insert(line.substr(1));

        std::string wanted;
        // "100644 blob <hash><tab>STLs/a.stl"
        for (const std::string& line : split(git::run({ "ls-tree", "-r", "-z", commit }, in(folder)).output, '\0'))
        {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos || (isSparse && !isCheckedOut(line.substr(tab + 1), folders))) continue;
            const std::string hash = line.substr(line.rfind(' ', tab) + 1, tab - line.rfind(' ', tab) - 1);
            if (missing.erase(hash) != 0) wanted += hash + "\n";
        }
        if (wanted.empty()) return {};

        git::Options options = online(folder, watch, "Downloading the files", k_longOnline, 2);
        options.input = wanted;
        const git::Result result = git::run({ "-c", "fetch.negotiationAlgorithm=noop", "fetch", "--progress", "--no-tags", "--no-write-fetch-head",
            "--no-recurse-submodules", "--filter=blob:none", "--stdin", "origin" }, options);
        // Before 2.29 git does not know some of these. Then it has to do it itself.
        constexpr int wrongUsage = 129;
        return result.exitCode == wrongUsage ? std::string{} : result.problem;
    }

}

ports::GitProgram GitClient::program()
{
    ports::GitProgram program;
    if (git::findProgram().empty())
    {
        program.problem = "Git is not installed. Pistachio needs it for repositories";
        return program;
    }
    const git::Result result = git::run({ "--version" });
    if (!result.ok)
        program.problem = result.problem;
    else if (program.version = versionFrom(result.output); !isNewEnough(program.version))
        program.problem = "Git " + program.version + " is too old. Pistachio needs 2.25 or newer";
    return program;
}

ports::GitRemote GitClient::inspect(const std::string& url, const std::string& branch, const ports::GitWatch& watch)
{
    ports::GitRemote remote;
    remote.problem = domain::v1::repositoryUrlProblem(url);
    if (!remote.problem.empty()) return remote;

    const git::Result refs = git::run({ "ls-remote", "--symref", "--", url, "HEAD", "refs/heads/*" },
        online({}, watch, "Looking for the repository", k_shortOnline));
    remote.problem = refs.problem;
    if (!refs.ok) return remote;
    readBranches(refs.output, remote.branches, &remote.branch);
    if (!branch.empty()) remote.branch = branch;
    if (remote.branches.empty()) remote.problem = "This repository is empty";
    else if (remote.branch.empty()) remote.branch = remote.branches.front();
    if (!remote.problem.empty()) return remote;

    // The newest commit with its folders and file names, but no files.
    const git::TemporaryFolder temporary;
    const std::string folder = (temporary.path() / "repository").u8string();
    const git::Result cloned = git::run({ "clone", "--depth", "1", "--filter=blob:none", "--no-checkout", "--no-tags",
        "--progress", "--branch", remote.branch, "--", url, folder }, online({}, watch, "Reading the list of files", k_shortOnline));
    remote.problem = cloned.problem;
    if (!cloned.ok) return remote;

    const std::vector<std::string> files = split(git::run({ "ls-tree", "-r", "-z", "--name-only", "HEAD" }, in(folder)).output, '\0');
    std::map<std::string, int> folders;
    for (const std::string& file : files)
    {
        const bool isPart = adapters::isPartFile(fs::u8path(file));
        remote.partFiles += isPart;
        if (const size_t slash = file.find('/'); slash != std::string::npos) folders[file.substr(0, slash)] += isPart;
    }
    for (const auto& [name, partFiles] : folders) remote.folders.push_back({ name, partFiles });

    if (const std::string file = findReadme(files); !file.empty()) remote.readme = readFileOfHead(folder, file, watch);

    if (std::find(files.begin(), files.end(), ".gitattributes") != files.end()
        && readFileOfHead(folder, ".gitattributes", watch).find("filter=lfs") != std::string::npos
        && !git::run({ "lfs", "version" }).ok)
        remote.warning = "This repository keeps big files with Git LFS, which is not installed. Those models can't be opened";
    return remote;
}

std::string GitClient::clone(const domain::v1::GitRepository& repository, const ports::GitWatch& watch)
{
    if (const std::string problem = domain::v1::repositoryUrlProblem(repository.url); !problem.empty()) return problem;

    const fs::path folder = fs::u8path(repository.folder);
    std::error_code error;
    if (fs::exists(folder, error) && !fs::is_empty(folder, error)) return "There are already files in " + repository.folder;

    // Under another name until it is complete, so that half a clone is never
    // taken for a whole one.
    fs::path partial = folder;
    partial += ".pistachio-partial";
    git::removeFolder(partial);
    fs::create_directories(folder.parent_path(), error);
    if (error) return "The folder " + folder.parent_path().u8string() + " could not be made";

    const std::string partialName = partial.u8string();
    const auto steps = [&]() -> std::string
        {
            // Files exactly as they are in the repository, so that they have the
            // same hash on every computer.
            std::vector<std::string> arguments{ "clone", "--depth", k_depth, "--filter=blob:none", "--no-checkout", "--no-tags",
                "--progress", "-c", "core.longpaths=true", "-c", "core.autocrlf=false" };
            if (!repository.branch.empty()) arguments.insert(arguments.end(), { "--branch", repository.branch });
            arguments.insert(arguments.end(), { "--", repository.url, partialName });
            git::Result result = git::run(arguments, online({}, watch, "Reading the list of files", k_longOnline, 1));
            if (!result.ok) return result.problem;

            // Only the chosen folders, and the files next to them. A name that
            // looks like an option can't be given, then everything is fetched.
            const auto& parts = repository.partFolders;
            if (!parts.empty() && std::none_of(parts.begin(), parts.end(), [](const std::string& name) { return name.empty() || name.front() == '-'; }))
            {
                result = git::run({ "sparse-checkout", "init", "--cone" }, in(partialName));
                if (!result.ok) return result.problem;
                std::vector<std::string> set{ "sparse-checkout", "set" };
                set.insert(set.end(), parts.begin(), parts.end());
                result = git::run(set, in(partialName));
                if (!result.ok) return result.problem;
            }
            if (std::string problem = downloadFiles(partialName, "HEAD", watch); !problem.empty()) return problem;
            return git::run({ "checkout", "--progress" }, online(partialName, watch, "Extracting the files", k_longOnline, 3)).problem;
        };
    std::string problem = steps();

    if (problem.empty())
    {
        fs::remove(folder, error);   // only if it is empty
        // A virus scanner can still be reading the new files.
        for (int attempt = 0; attempt < 10; ++attempt)
        {
            fs::rename(partial, folder, error);
            if (!error) return {};
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        problem = "The new files could not be moved to " + repository.folder;
    }
    git::removeFolder(partial);
    return problem;
}

std::string GitClient::fetch(const std::string& folder, const ports::GitWatch& watch)
{
    return fetchCommits(folder, watch, 0);
}

std::string GitClient::fetchCommits(const std::string& folder, const ports::GitWatch& watch, int step)
{
    if (const std::string problem = cloneProblem(folder); !problem.empty()) return problem;
    std::vector<std::string> arguments{ "fetch", "--progress", "--no-recurse-submodules" };
    // Only this branch, because git stops if one of the others is gone from the
    // server. That does not happen to clones that follow all branches.
    const std::string branch = firstLine(git::run({ "symbolic-ref", "--quiet", "--short", "HEAD" }, in(folder)).output);
    if (!branch.empty() && followsSomeBranches(folder)) arguments.insert(arguments.end(), { "origin", branchToFetch(branch) });
    return git::run(arguments, online(folder, watch, "Looking for new commits", k_longOnline, step)).problem;
}

// Not the pull of git: that also fetches the other branches, and can be set to
// rebase.
std::string GitClient::pull(const std::string& folder, const ports::GitWatch& watch)
{
    if (const std::string problem = fetchCommits(folder, watch, 1); !problem.empty()) return problem;
    // Otherwise the merge stops, and says why.
    if (git::run({ "merge-base", "--is-ancestor", "HEAD", "@{upstream}" }, in(folder)).ok)
        if (const std::string problem = downloadFiles(folder, "@{upstream}", watch); !problem.empty()) return problem;
    // The statistics would download files that are not checked out.
    return git::run({ "merge", "--ff-only", "--no-stat", "--progress", "@{upstream}" }, online(folder, watch, "Extracting the files", k_longOnline, 3)).problem;
}

std::string GitClient::switchBranch(const std::string& folder, const std::string& branch, const ports::GitWatch& watch)
{
    if (const std::string problem = cloneProblem(folder); !problem.empty()) return problem;
    if (branch.empty() || branch.front() == '-') return "There is no branch " + branch;
    const std::string here = "refs/heads/" + branch, there = "refs/remotes/origin/" + branch;

    std::vector<std::string> arguments{ "fetch", "--progress", "--no-tags", "--no-recurse-submodules" };
    // Without this, a shallow clone would get all commits there ever were. A
    // whole one would lose its old commits with it.
    const bool isKnown = git::run({ "rev-parse", "--verify", "--quiet", there }, in(folder)).ok;
    if (!isKnown && firstLine(git::run({ "rev-parse", "--is-shallow-repository" }, in(folder)).output) == "true")
        arguments.insert(arguments.end(), { "--depth", k_depth });
    arguments.insert(arguments.end(), { "origin", branchToFetch(branch) });
    const git::Result fetched = git::run(arguments, online(folder, watch, "Looking for the branch", k_longOnline, 1));
    if (!fetched.ok) return fetched.problem;

    // A shallow clone only follows the branch it was made with. Git needs this to
    // know where the branch is on the server.
    if (followsSomeBranches(folder) && !isKnown)
    {
        const git::Result followed = git::run({ "remote", "set-branches", "--add", "origin", branch }, in(folder));
        if (!followed.ok) return followed.problem;
    }

    // Neither of these throws away changes.
    const bool isHere = git::run({ "rev-parse", "--verify", "--quiet", here }, in(folder)).ok;
    if (const std::string problem = downloadFiles(folder, isHere ? here : there, watch); !problem.empty()) return problem;
    const std::vector<std::string> change = isHere
        ? std::vector<std::string>{ "switch", "--progress", "--no-guess", branch }
        : std::vector<std::string>{ "switch", "--progress", "--create", branch, "--track", "origin/" + branch };
    return git::run(change, online(folder, watch, "Extracting the files", k_longOnline, 3)).problem;
}

ports::GitStatus GitClient::status(const std::string& folder)
{
    ports::GitStatus status;
    if (!cloneProblem(folder).empty()) return status;
    status.isCloned = true;

    const git::Result result = git::run({ "--no-optional-locks", "status", "--porcelain=v2", "--branch", "--no-renames" }, in(folder));
    status.problem = result.problem;
    for (const std::string& line : split(result.output, '\n'))
    {
        if (line.empty()) continue;
        if (line[0] != '#') ++status.changedFiles;
        else if (line.rfind("# branch.head ", 0) == 0) status.branch = line.substr(14);
        // Only there if the branch is also known to be on the server.
        else if (std::sscanf(line.c_str(), "# branch.ab +%d -%d", &status.ahead, &status.behind) == 2) status.hasUpstream = true;
    }
    if (status.branch == "(detached)") status.branch.clear();

    const auto commit = split(firstLine(git::run({ "log", "-1", "--format=%h %cs" }, in(folder)).output), ' ');
    if (commit.size() == 2)
    {
        status.commit = commit[0];
        status.commitDate = commit[1];
    }
    return status;
}

ports::GitLog GitClient::log(const std::string& folder)
{
    ports::GitLog log;
    log.problem = cloneProblem(folder);
    if (!log.problem.empty()) return log;

    const auto read = [&](const std::string& commits, bool isNew)
        {
            const git::Result result = git::run({ "log", "-n", k_logLength, "-z", "--format=%h%x1f%cs%x1f%an%x1f%s", "--encoding=UTF-8", commits }, in(folder));
            for (const std::string& line : split(result.output, '\0'))
            {
                auto fields = split(line, '\x1f');
                fields.resize(4);
                log.commits.push_back({ fields[0], fields[1], fields[2], fields[3], isNew });
            }
            return result.problem;
        };
    // Fails if the branch is not on the server, and then there is nothing new.
    if (git::run({ "rev-parse", "--verify", "--quiet", "@{upstream}" }, in(folder)).ok) read("HEAD..@{upstream}", true);
    log.problem = read("HEAD", false);
    return log;
}

std::string GitClient::readme(const std::string& folder)
{
    if (!cloneProblem(folder).empty()) return {};
    const std::string file = findReadme(split(git::run({ "ls-tree", "-r", "-z", "--name-only", "HEAD" }, in(folder)).output, '\0'));
    return file.empty() ? std::string{} : readFileOfHead(folder, file);
}

ports::GitClone GitClient::identify(const std::string& folder)
{
    ports::GitClone clone;
    std::error_code ignored;
    if (!fs::is_directory(fs::u8path(folder), ignored))
    {
        clone.problem = "There is no folder " + folder;
        return clone;
    }
    const git::Result root = git::run({ "rev-parse", "--show-toplevel" }, in(folder));
    clone.problem = root.problem;
    if (!root.ok) return clone;

    clone.root = firstLine(root.output);
    clone.inside = firstLine(git::run({ "rev-parse", "--show-prefix" }, in(folder)).output);
    if (!clone.inside.empty() && clone.inside.back() == '/') clone.inside.pop_back();
    clone.url = domain::v1::cleanRepositoryUrl(firstLine(git::run({ "remote", "get-url", "origin" }, in(folder)).output));
    if (clone.url.empty()) clone.problem = "This repository was not cloned from a server";
    else clone.problem = domain::v1::repositoryUrlProblem(clone.url);
    return clone;
}

ports::GitBranches GitClient::branches(const std::string& folder, const ports::GitWatch& watch)
{
    ports::GitBranches branches;
    branches.problem = cloneProblem(folder);
    if (!branches.problem.empty()) return branches;
    const git::Result result = git::run({ "ls-remote", "--heads", "origin" }, online(folder, watch, "Reading the branches", k_shortOnline));
    branches.problem = result.problem;
    readBranches(result.output, branches.names, nullptr);
    return branches;
}
