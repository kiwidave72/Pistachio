#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include "RepositoriesTab.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

using ports::RepositoryInfo;

namespace {

    const ImVec4 k_errorColor(0.94f, 0.51f, 0.43f, 1.0f);
    const ImVec4 k_newColor(0.68f, 0.84f, 0.50f, 1.0f);
    constexpr float k_listWidth = 230.0f;
    constexpr float k_gap = 8.0f;

    std::string counted(int count, const char* noun)
    {
        return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
    }

    std::string percent(float fraction)
    {
        return std::to_string(static_cast<int>(fraction * 100.0f + 0.5f)) + "%";
    }

    std::string shortStatus(const RepositoryInfo& info)
    {
        if (info.isBusy) return info.progress.doing + (info.progress.fraction < 0.0f ? "..." : " " + percent(info.progress.fraction));
        if (!info.problem.empty()) return info.repository.isPlainFolder ? "Not there" : "Problem";
        if (info.repository.isPlainFolder) return "Folder";
        if (!info.status.isCloned) return "Not cloned";
        if (info.status.behind > 0) return counted(info.status.behind, "new commit");
        return info.status.branch.empty() ? info.status.commit : info.status.branch;
    }

    std::string longStatus(const ports::GitStatus& status)
    {
        if (!status.isCloned) return "Not on this computer yet";

        std::string text = "Commit " + status.commit + " of " + status.commitDate + ". ";
        if (status.branch.empty()) text += "Not on a branch, switch to one to get updates";
        else if (!status.hasUpstream) text += "This branch is not on the server";
        else if (status.behind > 0) text += counted(status.behind, "new commit") + " to pull";
        else text += "Nothing new at the last fetch";
        if (status.ahead > 0) text += ". " + counted(status.ahead, "commit") + " of your own";
        if (status.changedFiles > 0) text += ". " + counted(status.changedFiles, "file") + " changed here";
        return text;
    }

    void wrappedText(const std::string& text, const ImVec4& color)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    // Cut off at the edge, with all of it in a tooltip.
    void dimmedLine(const std::string& text)
    {
        ImGui::TextDisabled("%s", text.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text.c_str());
    }

    void space(float height) { ImGui::Dummy(ImVec2(0.0f, height)); }

    void tooltip(const char* text)
    {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", text);
    }

    // With room around the text, which the panel does not have by itself.
    void beginBox(const char* id, ImVec2 size)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(24, 26, 25, 255));
        ImGui::BeginChild(id, size, true);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }

    // A block that moves along the bar, if it is not known how much is done.
    void progressBar(float fraction, float width)
    {
        if (fraction >= 0.0f) return ImGui::ProgressBar(fraction, ImVec2(width, 0.0f), percent(fraction).c_str());

        ImGui::ProgressBar(0.0f, ImVec2(width, 0.0f), "");
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float block = (max.x - min.x) * 0.2f;
        const float along = 0.5f - 0.5f * std::cos(static_cast<float>(ImGui::GetTime()) * 2.0f);
        const float left = min.x + along * (max.x - min.x - block);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(left, min.y), ImVec2(left + block, max.y),
            ImGui::GetColorU32(ImGuiCol_PlotHistogram), ImGui::GetStyle().FrameRounding);
    }

    void openGitWebsite()
    {
#ifdef _WIN32
        ShellExecuteW(nullptr, L"open", L"https://git-scm.com/downloads/win", nullptr, nullptr, SW_SHOWNORMAL);
#endif
    }

}

void RepositoriesTab::runAction()
{
    if (m_action) std::exchange(m_action, nullptr)();
}

void RepositoriesTab::render(ImVec2 topLeft, ImVec2 size)
{
    auto* service = m_ctx.repositories();
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::BeginChild("##repositories", size, false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ports::GitProgram& git = service->git();
    renderGit(git);

    // Plain folders work without git.
    const bool isGitReady = git.problem.empty() && !git.version.empty();
    const ImVec2 left = ImGui::GetContentRegionAvail();
    if (m_isAdding && isGitReady) renderAddPage(*service, left);
    else                          renderListPage(*service, left);

    ImGui::EndChild();
}

// Nothing, if all is well.
void RepositoriesTab::renderGit(const ports::GitProgram& git)
{
    if (git.problem.empty()) return;

    wrappedText(git.problem + ". Install it, and then click Check again. Until then repositories can't be added or updated.", k_errorColor);
    space(6.0f);
    if (ImGui::Button("Get Git")) m_action = openGitWebsite;
    tooltip("Opens git-scm.com in the browser. The settings that its installer suggests are fine");
    ImGui::SameLine();
    if (ImGui::Button("Check again")) m_action = [this]() { m_ctx.repositories()->start(); };
    space(k_gap);
}

void RepositoriesTab::renderListPage(ports::IRepositoryService& service, ImVec2 size)
{
    const auto& all = service.repositories();
    if (std::none_of(all.begin(), all.end(), [&](const RepositoryInfo& info) { return info.repository.id == m_selected; }))
        m_selected = all.empty() ? std::string{} : all.front().repository.id;

    ImGui::BeginGroup();
    renderList(service, ImVec2(k_listWidth, size.y));
    ImGui::EndGroup();
    ImGui::SameLine(0.0f, 16.0f);

    ImGui::BeginChild("##selected", ImVec2(0.0f, size.y), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!service.problem().empty())
    {
        wrappedText(service.problem(), k_errorColor);
        space(k_gap);
    }
    const auto selected = std::find_if(all.begin(), all.end(), [&](const RepositoryInfo& info) { return info.repository.id == m_selected; });
    if (selected != all.end()) renderSelected(service, *selected);
    else wrappedText("Parts can come from git repositories with STL, STEP and 3MF files. Add one by its address, "
        "or add a folder on this computer.", ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::EndChild();
}

void RepositoriesTab::renderList(ports::IRepositoryService& service, ImVec2 size)
{
    const float buttonHeight = ImGui::GetFrameHeight();
    beginBox("##list", ImVec2(size.x, size.y - (buttonHeight + k_gap) * 2.0f));
    for (const RepositoryInfo& info : service.repositories())
    {
        ImGui::PushID(info.repository.id.c_str());
        const ImVec2 start = ImGui::GetCursorPos();
        const float lineHeight = ImGui::GetTextLineHeight();
        if (ImGui::Selectable("##row", info.repository.id == m_selected, 0, ImVec2(0.0f, lineHeight * 2.0f + 6.0f)))
        {
            m_selected = info.repository.id;
            m_removing.clear();
        }
        const ImGuiCol statusColor = ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled;
        const ImVec2 end = ImGui::GetCursorPos();
        ImGui::SetCursorPos(ImVec2(start.x + 4.0f, start.y + 2.0f));
        ImGui::TextUnformatted(info.repository.name.c_str());
        ImGui::SetCursorPos(ImVec2(start.x + 4.0f, start.y + 4.0f + lineHeight));
        const bool isProblem = !info.isBusy && !info.problem.empty();
        const bool isNew = !info.isBusy && !isProblem && info.status.behind > 0;
        ImGui::TextColored(isProblem ? k_errorColor : isNew ? k_newColor : ImGui::GetStyleColorVec4(statusColor),
            "%s", !service.git().problem.empty() && !info.repository.isPlainFolder ? "Needs Git" : shortStatus(info).c_str());
        ImGui::SetCursorPos(ImVec2(end.x, end.y + 4.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();

    space(k_gap);
    const bool isGitReady = service.git().problem.empty() && !service.git().version.empty();
    if (!isGitReady) ImGui::BeginDisabled();
    if (ImGui::Button("Add repository...", ImVec2(size.x, 0.0f))) m_action = [this]() { openAddPage(); };
    if (!isGitReady) ImGui::EndDisabled();
    space(k_gap);
    if (ImGui::Button("Add folder...", ImVec2(size.x, 0.0f)))
        m_action = [this]()
        {
            if (const auto folder = m_browseFolder()) m_ctx.repositories()->addFolder(*folder);
        };
    tooltip("For parts that are already on this computer. A folder in a clone is added as a repository, with only the parts in that folder");
}

void RepositoriesTab::renderSelected(ports::IRepositoryService& service, const RepositoryInfo& info)
{
    ImGui::PushID(info.repository.id.c_str());
    if (info.repository.isPlainFolder) return renderPlainFolder(info);
    // Not without a clone: there is nothing to read, and it would clear the
    // message of a clone that failed.
    if (!info.hasDetails && !info.isBusy && info.status.isCloned && !service.git().version.empty())
        m_action = m_action ? m_action : [this, id = info.repository.id]() { m_ctx.repositories()->showDetails(id); };

    ImGui::TextUnformatted(info.repository.name.c_str());
    space(2.0f);
    dimmedLine(info.repository.url);
    dimmedLine(info.repository.folder);
    space(k_gap);
    if (!service.git().problem.empty())
    {
        renderRemove(info);   // only Git knows the rest
        ImGui::PopID();
        return;
    }

    if (info.isBusy)
    {
        const ports::GitProgress& progress = info.progress;
        if (progress.steps > 0) ImGui::Text("Step %d of %d: %s", progress.step, progress.steps, progress.doing.c_str());
        else                    ImGui::TextUnformatted(progress.doing.c_str());
        progressBar(progress.fraction, ImGui::GetContentRegionAvail().x - 90.0f);
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(-1.0f, 0.0f))) m_action = [this, id = info.repository.id]() { m_ctx.repositories()->cancel(id); };
        ImGui::TextDisabled("%s", progress.detail.c_str());   // also if empty, so that nothing jumps
    }
    else
    {
        renderButtons(service, info);
    }
    space(k_gap);

    if (!info.problem.empty() && !info.isBusy) wrappedText(info.problem, k_errorColor);
    else if (!info.isBusy || info.status.isCloned) wrappedText(longStatus(info.status), info.status.behind > 0 ? k_newColor : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    space(k_gap);

    if (info.status.isCloned)
    {
        renderBranch(service, info);
        space(k_gap);
        if (ImGui::BeginTabBar("##details"))
        {
            if (ImGui::BeginTabItem("Log"))
            {
                beginBox("##log", ImVec2(0.0f, 0.0f));
                renderLog(info.log);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("README"))
            {
                beginBox("##readme", ImVec2(0.0f, 0.0f));
                m_readme.set(info.readme.empty() ? "This repository has no README" : info.readme);
                m_readme.render();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::PopID();
}

// The right mouse button on the field above it, for those who don't use Ctrl+C
// and Ctrl+V. Both are about all of the text.
void RepositoriesTab::renderFieldMenu(char* text, std::size_t size)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
    if (ImGui::BeginPopupContextItem())
    {
        if (ImGui::MenuItem("Copy", nullptr, false, text[0] != 0)) ImGui::SetClipboardText(text);
        if (ImGui::MenuItem("Paste"))
            if (const char* copied = ImGui::GetClipboardText(); copied && *copied)
                std::snprintf(text, size, "%.*s", static_cast<int>(std::strcspn(copied, "\r\n")), copied);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

void RepositoriesTab::renderButtons(ports::IRepositoryService& service, const RepositoryInfo& info)
{
    const std::string id = info.repository.id;
    if (!info.status.isCloned)
    {
        if (ImGui::Button("Clone")) m_action = [this, id]() { m_ctx.repositories()->clone(id); };
        tooltip("Fetches the repository to the folder above");
    }
    else
    {
        if (ImGui::Button("Pull")) m_action = [this, id]() { m_ctx.repositories()->pull(id); };
        tooltip("Updates the files to the newest ones on the server");
        ImGui::SameLine();
        if (ImGui::Button("Fetch")) m_action = [this, id]() { m_ctx.repositories()->fetch(id); };
        tooltip("Looks for new commits on the server, without changing the files");
        ImGui::SameLine();
        if (ImGui::Button("Status")) m_action = [this, id]() { m_ctx.repositories()->refreshStatus(id); m_ctx.library()->scan(); };
        tooltip("Looks again at the files on this computer");
    }
    ImGui::SameLine();
    renderRemove(info);
}

void RepositoriesTab::renderPlainFolder(const RepositoryInfo& info)
{
    ImGui::TextUnformatted(info.repository.name.c_str());
    space(2.0f);
    dimmedLine(info.repository.folder);
    space(k_gap);
    if (ImGui::Button("Scan"))
        m_action = [this, id = info.repository.id]()
        {
            m_ctx.repositories()->refreshStatus(id);
            m_ctx.library()->scan();
        };
    tooltip("Looks again for STL, STEP and 3MF files in this folder");
    ImGui::SameLine();
    renderRemove(info);
    space(k_gap);
    if (!info.problem.empty()) wrappedText(info.problem, k_errorColor);
    else wrappedText("A folder on this computer, without git", ImGui::GetStyleColorVec4(ImGuiCol_Text));
    ImGui::PopID();
}

void RepositoriesTab::renderRemove(const RepositoryInfo& info)
{
    const std::string id = info.repository.id;
    // Asks by changing the button, and not in a window on top of this one.
    const bool isAsking = m_removing == id;
    if (ImGui::Button(isAsking ? "Yes, remove it###remove" : "Remove###remove"))
        m_action = [this, id, isAsking]()
        {
            m_removing = isAsking ? std::string{} : id;
            if (isAsking) m_ctx.repositories()->remove(id);
        };
    tooltip("Takes it out of this list. The files stay in their folder");
}

void RepositoriesTab::renderBranch(ports::IRepositoryService& service, const RepositoryInfo& info)
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Branch");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (!ImGui::BeginCombo("##branch", info.status.branch.empty() ? "(none)" : info.status.branch.c_str())) return;

    if (ImGui::IsWindowAppearing())
        m_action = [this, id = info.repository.id]() { m_ctx.repositories()->loadBranches(id); };
    for (const std::string& branch : info.branches.names)
        if (ImGui::Selectable(branch.c_str(), branch == info.status.branch) && branch != info.status.branch)
            m_action = [this, id = info.repository.id, branch]() { m_ctx.repositories()->switchBranch(id, branch); };
    if (info.branches.names.empty()) ImGui::TextDisabled("%s", info.isBusy ? "Reading the branches..." : "No branches found");
    ImGui::EndCombo();
}

void RepositoriesTab::renderLog(const ports::GitLog& log)
{
    if (!log.problem.empty()) wrappedText(log.problem, k_errorColor);
    for (const ports::GitCommit& commit : log.commits)
    {
        ImGui::TextColored(commit.isNew ? k_newColor : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), "%s", commit.date.c_str());
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::TextUnformatted(commit.subject.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s\n%s by %s%s", commit.subject.c_str(), commit.commit.c_str(), commit.author.c_str(),
                commit.isNew ? "\nNot here yet, Pull brings it" : "");
        space(3.0f);
    }
}

void RepositoriesTab::openAddPage()
{
    m_isAdding = true;
    m_focusUrl = true;
    m_url[0] = m_folder[0] = '\0';
    m_chosenFor.clear();
    m_addProblem.clear();
}

void RepositoriesTab::startChoices(const ports::IRepositoryService& service, const ports::RepositoryPreview& preview)
{
    const std::string found = preview.url + "\n" + preview.remote.branch;
    if (m_chosenFor == found) return;

    // Another branch keeps the folder that was typed.
    if (m_chosenFor.rfind(preview.url + "\n", 0) != 0)
        std::snprintf(m_folder, sizeof(m_folder), "%s", service.suggestedFolder(domain::v1::repositoryNameFromUrl(preview.url)).c_str());
    m_chosenFor = found;
    m_folders.clear();
    for (const auto& folder : preview.remote.folders)
        if (folder.partFiles > 0) m_folders[folder.name] = true;
}

void RepositoriesTab::renderAddPage(ports::IRepositoryService& service, ImVec2 size)
{
    const ports::RepositoryPreview& preview = service.preview();
    const std::string url = domain::v1::cleanRepositoryUrl(m_url);
    const std::string urlProblem = domain::v1::repositoryUrlProblem(url);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Address");
    ImGui::SameLine(84.0f);
    ImGui::SetNextItemWidth(size.x - 84.0f - 164.0f);
    if (std::exchange(m_focusUrl, false)) ImGui::SetKeyboardFocusHere();
    const bool entered = ImGui::InputTextWithHint("##url", "https://github.com/VoronDesign/Voron-2", m_url, sizeof(m_url), ImGuiInputTextFlags_EnterReturnsTrue);
    renderFieldMenu(m_url, sizeof(m_url));
    ImGui::SameLine();
    const bool canCheck = urlProblem.empty() && !preview.isBusy;
    if (!canCheck) ImGui::BeginDisabled();
    if ((ImGui::Button("Check", ImVec2(70.0f, 0.0f)) || entered) && canCheck)
        m_action = [this, url]()
        {
            m_addProblem.clear();
            m_ctx.repositories()->preview(url);
        };
    if (!canCheck) ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Back", ImVec2(70.0f, 0.0f)))
        m_action = [this]()
        {
            m_ctx.repositories()->closePreview();
            m_isAdding = false;
        };
    space(k_gap);

    // What was found is only about the address that is still there.
    if (!urlProblem.empty())
    {
        if (!url.empty()) wrappedText(urlProblem, k_errorColor);
    }
    else if (preview.url != url) ImGui::TextDisabled("Check looks at the repository before anything is cloned");
    else if (preview.isBusy) ImGui::TextDisabled("Reading the repository...");
    else if (!preview.remote.problem.empty()) wrappedText(preview.remote.problem, k_errorColor);
    else if (preview.isDone) renderChoices(service, preview);
}

void RepositoriesTab::renderChoices(ports::IRepositoryService& service, const ports::RepositoryPreview& preview)
{
    startChoices(service, preview);
    const ports::GitRemote& remote = preview.remote;

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Branch");
    ImGui::SameLine(84.0f);
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::BeginCombo("##branch", remote.branch.c_str()))
    {
        for (const std::string& branch : remote.branches)
            if (ImGui::Selectable(branch.c_str(), branch == remote.branch) && branch != remote.branch)
                m_action = [this, url = preview.url, branch]() { m_ctx.repositories()->preview(url, branch); };
        ImGui::EndCombo();
    }
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::Text("%s", remote.partFiles == 0 ? "No STL, STEP or 3MF files in it" : (counted(remote.partFiles, "STL, STEP or 3MF file") + " in it").c_str());
    space(k_gap);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Clone to");
    ImGui::SameLine(84.0f);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 164.0f);
    ImGui::InputText("##folder", m_folder, sizeof(m_folder));
    renderFieldMenu(m_folder, sizeof(m_folder));
    ImGui::SameLine();
    if (ImGui::Button("Browse...", ImVec2(76.0f, 0.0f)))
        m_action = [this, name = domain::v1::repositoryNameFromUrl(preview.url)]()
        {
            // The clone gets a folder of its own in the chosen one.
            if (const auto folder = m_browseFolder()) std::snprintf(m_folder, sizeof(m_folder), "%s", (*folder + "\\" + name).c_str());
        };
    ImGui::SameLine();
    const bool canClone = m_folder[0] != '\0'
        && (m_folders.empty() || std::any_of(m_folders.begin(), m_folders.end(), [](const auto& folder) { return folder.second; }));
    if (!canClone) ImGui::BeginDisabled();
    if (ImGui::Button("Clone", ImVec2(-1.0f, 0.0f)))
        m_action = [this, url = preview.url, branch = remote.branch]()
        {
            domain::v1::GitRepository repository;
            repository.url = url;
            repository.branch = branch;
            repository.folder = m_folder;
            for (const auto& [name, isChosen] : m_folders)
                if (isChosen) repository.partFolders.push_back(name);

            m_addProblem = m_ctx.repositories()->add(repository);
            if (!m_addProblem.empty()) return;
            m_ctx.repositories()->closePreview();
            m_selected = m_ctx.repositories()->repositories().back().repository.id;
            m_isAdding = false;
        };
    if (!canClone) ImGui::EndDisabled();
    space(k_gap);

    if (!m_addProblem.empty())
    {
        wrappedText(m_addProblem, k_errorColor);
        space(k_gap);
    }
    if (!remote.warning.empty())
    {
        wrappedText(remote.warning, k_errorColor);
        space(k_gap);
    }

    // Left: which folders. Right: the README.
    const float height = ImGui::GetContentRegionAvail().y;
    if (!m_folders.empty())
    {
        beginBox("##folders", ImVec2(k_listWidth, height));
        ImGui::TextDisabled("Folders to fetch");
        space(4.0f);
        for (const auto& folder : remote.folders)
        {
            const auto choice = m_folders.find(folder.name);
            if (choice == m_folders.end()) continue;
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(72, 78, 74, 255));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f, 2.0f));
            ImGui::Checkbox((folder.name + "  (" + std::to_string(folder.partFiles) + ")###" + folder.name).c_str(), &choice->second);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();
            space(3.0f);
        }
        ImGui::EndChild();
        ImGui::SameLine(0.0f, 16.0f);
    }
    beginBox("##readme", ImVec2(0.0f, height));
    m_readme.set(remote.readme.empty() ? "This repository has no README" : remote.readme);
    m_readme.render();
    ImGui::EndChild();
}
