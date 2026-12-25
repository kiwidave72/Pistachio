#pragma once

#include <imgui.h>

// A panel in the middle of the app that blocks everything behind it, for the
// splash screen and dialogs. Everything drawn between the constructor and
// end() is inside the panel.
//
// Not an ImGui popup: those close whenever another window, such as the task
// progress one, appears. While one is shown, code that reads the mouse or
// keyboard directly, rather than through ImGui items, must ignore it.
class ModalPanel
{
public:
    static constexpr float k_rounding = 8.0f;

    struct Area { ImVec2 pos, size; };

    // Between the title bar and the status bar.
    static Area area();

    ModalPanel(const char* id, ImVec2 size);

    // Always call this, exactly once.
    void end() const;

    // On the screen.
    ImVec2 min() const { return m_min; }
    ImVec2 max() const { return m_max; }

private:
    ImVec2 m_min, m_max;
};
