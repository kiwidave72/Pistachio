#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"

#include <imgui_internal.h>

namespace {

    constexpr float k_margin = 12.0f;            // around the panel
    constexpr float k_minWidth = 200.0f;
    constexpr float k_minHeight = 290.0f;        // what the contents need at their smallest
    constexpr float k_backgroundAlpha = 0.65f;

}

void FloatingPanel::setOpen(bool open)
{
    m_open = open;
    m_host.rememberWindowOpen(m_name, open);
}

float FloatingPanel::coveredWidth(float maxWidth, float height) const
{
    if (!m_open || height - k_margin * 2.0f < k_minHeight || maxWidth < k_minWidth) return 0.0f;
    return k_margin + ImClamp(m_width, k_minWidth, maxWidth);
}

bool FloatingPanel::begin(ImVec2 topLeft, float maxWidth, float height, const std::string& title)
{
    const float covered = coveredWidth(maxWidth, height);
    if (covered == 0.0f) return false;

    m_topLeft = ImVec2(topLeft.x + k_margin, topLeft.y + k_margin);
    m_size = ImVec2(covered - k_margin, height - k_margin * 2.0f);
    m_maxWidth = maxWidth;

    // A child window, because those are always drawn on top of their parent and
    // keep the mouse from it.
    ImVec4 background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    background.w = k_backgroundAlpha;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::SetCursorScreenPos(m_topLeft);
    ImGui::PushID(m_name);
    ImGui::BeginChild("##panel", m_size, true, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // The sections inside show the panel's background, not one of their own.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));

    ImGui::TextUnformatted(title.c_str());
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - ImGui::GetFontSize());
    if (ImGui::SmallButton("X##close"))
        setOpen(false);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", m_closeTip);
    return true;
}

void FloatingPanel::end()
{
    ImGui::PopStyleColor();
    ImGui::EndChild();
    renderWidthHandle();
    ImGui::PopID();
}

// Along the right edge, just outside the panel.
void FloatingPanel::renderWidthHandle()
{
    const float handleWidth = 6.0f;
    const ImVec2 topLeft(m_topLeft.x + m_size.x, m_topLeft.y);
    ImGui::SetCursorScreenPos(topLeft);
    ImGui::InvisibleButton("##width", ImVec2(handleWidth, m_size.y));

    if (ImGui::IsItemActive())
        m_width = ImClamp(m_size.x + ImGui::GetIO().MouseDelta.x, k_minWidth, m_maxWidth);
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(topLeft.x + 1.0f, topLeft.y),
            ImVec2(topLeft.x + 3.0f, topLeft.y + m_size.y), ImGui::GetColorU32(ImGuiCol_SeparatorHovered));
    }
}
