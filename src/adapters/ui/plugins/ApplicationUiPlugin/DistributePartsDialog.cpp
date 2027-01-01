#include "DistributePartsDialog.h"

#include "ModalPanel.h"

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

namespace {

    constexpr float k_width = 460.0f;
    constexpr float k_padding = 24.0f;
    constexpr float k_buttonWidth = 90.0f;
    constexpr float k_gap = 14.0f;   // between the choices

    std::string counted(size_t count, const char* noun)
    {
        return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
    }

}

void DistributePartsDialog::open(std::vector<std::string> stlPaths)
{
    std::set<std::filesystem::path> folders;
    for (const std::string& path : stlPaths) folders.insert(std::filesystem::path(path).parent_path());

    m_folderCount = folders.size();
    m_paths = std::move(stlPaths);
    m_choice = Choice{};
    m_open = true;
}

void DistributePartsDialog::render(
    const std::function<void(const std::vector<std::string>& stlPaths, const Choice&)>& onAccept)
{
    if (!m_open) return;

    const float lineHeight = ImGui::GetTextLineHeight();
    const float frameHeight = lineHeight + 12.0f;   // with ModalPanel's frame padding
    const float choiceHeight = frameHeight + lineHeight + k_gap;
    const float width = std::min(k_width, ModalPanel::area().size.x - k_padding);
    const float height = k_padding * 2.0f + lineHeight * 2.0f + 6.0f + k_gap
        + choiceHeight * 3.0f + 8.0f + frameHeight;

    const ModalPanel panel("##DistributeParts", ImVec2(width, height));
    const float left = panel.min().x + k_padding;
    float y = panel.min().y + k_padding;

    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::TextUnformatted(("Add " + counted(m_paths.size(), "model") + " from "
        + counted(m_folderCount, "folder")).c_str());
    y += lineHeight + 6.0f;
    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::TextDisabled("How should they be spread over the build plates?");
    y += lineHeight + k_gap;

    // The dimmed line under a choice lines up with its label.
    const float labelX = left + frameHeight + ImGui::GetStyle().ItemInnerSpacing.x;
    auto explain = [&](const char* text)
        {
            ImGui::SetCursorScreenPos(ImVec2(labelX, y + frameHeight));
            ImGui::TextDisabled("%s", text);
            y += choiceHeight;
        };

    // The panel's own frame color is hard to see on an empty circle or box.
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(72, 78, 74, 255));
    ImGui::SetCursorScreenPos(ImVec2(left, y));
    if (ImGui::RadioButton("Fit to any plate", !m_choice.platePerFolder)) m_choice.platePerFolder = false;
    explain("Adds a new plate when none has room");

    ImGui::SetCursorScreenPos(ImVec2(left, y));
    if (ImGui::RadioButton("One plate for each folder", m_choice.platePerFolder)) m_choice.platePerFolder = true;
    explain("Nested folders get their own plate, or more if needed");

    ImGui::SetCursorScreenPos(ImVec2(left, y));
    ImGui::Checkbox("Create a new workspace", &m_choice.newWorkspace);
    explain("Replaces the open workspace, Undo brings it back");
    ImGui::PopStyleColor();

    y += 8.0f;
    ImGui::SetCursorScreenPos(ImVec2(panel.max().x - k_padding - k_buttonWidth * 2.0f - 8.0f, y));
    const bool accepted = ImGui::Button("OK", ImVec2(k_buttonWidth, 0.0f))
        || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeyPadEnter, false);
    ImGui::SameLine();
    const bool cancelled = ImGui::Button("Cancel", ImVec2(k_buttonWidth, 0.0f))
        || ImGui::IsKeyPressed(ImGuiKey_Escape, false);

    panel.end();

    if (!accepted && !cancelled) return;
    m_open = false;
    const std::vector<std::string> paths = std::move(m_paths);
    m_paths.clear();
    if (accepted) onAccept(paths, m_choice);
}
