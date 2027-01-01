#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"

#include <vector>

// Ctrl+Q-style build-plate switcher, editable_scene only. Holding
// Ctrl opens an overlay listing every plate; each Q press
// (edge-detected, not auto-repeat -- one step per press) advances to
// the next plate and applies it live immediately, same as the OS
// switcher previewing as you tab through. Releasing Ctrl just closes
// the overlay -- there's no separate "commit" step since each press
// already committed live.
//
// Key choice, in order of rejection:
// - Alt+Tab: intercepted by Windows' own task switcher before this
//   app ever sees it.
// - Ctrl+Tab: collides with ImGui's own built-in docking
//   window-switcher specifically (this app has
//   ImGuiConfigFlags_DockingEnable set in ImGuiHost.cpp) --
//   confirmed by testing it: pressing Tab while Ctrl was held opened
//   ImGui's native docked-window switcher and closed this overlay,
//   not a "Ctrl in general" problem -- ImGui specifically reserves
//   Ctrl+TAB, not Ctrl+other-keys.
// - Alt+` (backtick), then Ctrl+PageDown as a stopgap: ImGuiHost.cpp
//   uses ImGui's legacy io.KeyMap[]/io.KeysDown[] input scheme and
//   originally only mapped a specific, limited set of keys (Tab,
//   arrows, PageUp/Down, Home/End, Insert/Delete, Backspace, Space,
//   Enter, Escape, KeyPadEnter, A/C/V/X/Y/Z) -- IsKeyDown() for any
//   unmapped key (Alt, backtick, Q, ...) always returned false
//   regardless of what was physically pressed, so PageDown was used
//   as a working substitute until Ctrl+Q was specifically requested.
// Landed on Ctrl+Q: io.KeyMap[ImGuiKey_Q] = GLFW_KEY_Q was added to
// ImGuiHost.cpp (same pattern as the existing A/C/V/X/Y/Z entries)
// so Q registers properly instead of picking around the gap again.
// io.KeyCtrl (a separate legacy "is some Ctrl held" boolean,
// correctly maintained by ImGuiHost.cpp's callback) is used for the
// modifier since ImGuiKey_LeftCtrl/RightCtrl have the same
// io.KeyMap[] gap Alt did.
//
// Scoped to editable_scene: if the multi-plate view is active (or
// becomes active mid-hold), this does nothing and the overlay stays
// closed, per "when in edit mode" from the request.
class PlateCycler
{
public:
    PlateCycler(ApplicationContext& ctx, BuildPlateViews& views) : m_ctx(ctx), m_views(views) {}

    // Every frame, outside any window: the overlay floats over the whole app.
    void update();

private:
    void renderOverlay(const std::vector<domain::v1::BuildPlate*>& buildPlates);

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    bool m_active = false;
    int m_index = -1;
};
