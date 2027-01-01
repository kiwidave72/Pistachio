#include "ModalPanel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace {

    // Top right corner of the app, holding ImGuiHost's minimize, maximize and
    // close buttons.
    const ImVec2 k_windowButtons(96.0f, 44.0f);

    constexpr ImU32 k_panelColor = IM_COL32(38, 41, 39, 255);
    constexpr ImU32 k_dimColor = IM_COL32(0, 0, 0, 120);
    constexpr ImU32 k_borderColor = IM_COL32(12, 14, 13, 255);

    // A list that was opened in the panel, such as the one of a combo box. It is
    // a window of its own.
    bool hasOpenList(const ImGuiWindow* panel)
    {
        const ImVector<ImGuiPopupData>& open = ImGui::GetCurrentContext()->OpenPopupStack;
        return !open.empty() && open[0].SourceWindow && open[0].SourceWindow->RootWindow == panel;
    }

}

ModalPanel::Area ModalPanel::area()
{
    if (const ImGuiWindow* dock = ImGui::FindWindowByName("DockSpaceWindow"))
        return { dock->Pos, dock->Size };

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    return { vp->Pos, vp->Size };
}

ModalPanel::ModalPanel(const char* id, ImVec2 size)
{
    const Area space = area();
    m_min = ImVec2(
        std::floor(space.pos.x + (space.size.x - size.x) * 0.5f),
        std::floor(space.pos.y + std::max(0.0f, (space.size.y - size.y) * 0.5f)));
    m_max = ImVec2(m_min.x + size.x, m_min.y + size.y);

    // A dimmed window over the whole app keeps the mouse away from everything
    // behind.
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, k_rounding);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, k_dimColor);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, k_panelColor);
    ImGui::PushStyleColor(ImGuiCol_Border, k_borderColor);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(24, 26, 25, 255));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(24, 26, 25, 255));
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(72, 78, 74, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(96, 130, 76, 255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(82, 114, 64, 255));

    constexpr ImGuiWindowFlags k_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin(id, nullptr, k_flags);
    ImGui::PopStyleVar(2);   // window padding and border, tooltips need their own
    // The list has to stay on top, and closes when the panel takes the focus.
    const bool hasList = hasOpenList(ImGui::GetCurrentWindow());
    if (!hasList) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    // The app itself can still be minimized and closed.
    ImGui::SetWindowHitTestHole(ImGui::GetCurrentWindow(),
        ImVec2(vp->Pos.x + vp->Size.x - k_windowButtons.x, vp->Pos.y), k_windowButtons);
    // Keeps the keyboard here too, windows that appear take the focus. Not
    // during a click on the minimize or close button, it would cancel it.
    if (!hasList && !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive())
        ImGui::SetWindowFocus();

    // Shadow
    for (int i = 6; i > 0; --i)
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(m_min.x - i * 2.0f, m_min.y - i * 2.0f + 4.0f),
            ImVec2(m_max.x + i * 2.0f, m_max.y + i * 2.0f + 4.0f),
            IM_COL32(0, 0, 0, 22), k_rounding + i * 2.0f);

    ImGui::SetCursorScreenPos(m_min);
    ImGui::BeginChild("##panel", size, false,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 0.0f));
}

void ModalPanel::end() const
{
    ImGui::PopStyleVar(3);
    ImGui::EndChild();
    ImGui::GetWindowDrawList()->AddRect(m_min, m_max, k_borderColor, k_rounding);
    ImGui::End();
    ImGui::PopStyleColor(8);
    ImGui::PopStyleVar();
}
