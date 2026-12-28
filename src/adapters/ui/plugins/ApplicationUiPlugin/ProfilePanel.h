#pragma once

#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

#include <imgui.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

// What the current project is printed with: its printer, toolheads, filaments
// and print profile, the settings in them, and a button to slice. A setting that
// is changed here only changes for this project, and not in the profile.
class ProfilePanel
{
public:
    ProfilePanel(ApplicationContext& ctx, WorkspaceActions& actions, IGuiHost& host)
        : m_ctx(ctx), m_actions(actions)
        , m_panel(host, "Project Profile", "Close, the Profile button opens it again", 330.0f, true) {}

    bool isOpen() const { return m_panel.isOpen(); }
    void toggle() { m_panel.setOpen(!m_panel.isOpen()); }

    // See FloatingPanel.
    float coveredWidth(float maxWidth, float height) const { return m_panel.coveredWidth(maxWidth, height); }
    void render(ImVec2 topLeft, float maxWidth, float height);

private:
    // One of the profiles of the project, with its settings.
    struct Section
    {
        std::string title;
        const char* type;
        std::string profileId;
        size_t place = 0;
    };

    void renderChoices(const domain::v1::Project& project, const domain::v1::ProjectProfile& used);
    void renderSection(const domain::v1::Project& project, const Section& section,
        const std::vector<ports::SettingInfo>& settings);
    void renderSetting(const domain::v1::Project& project, const Section& section, const ports::SettingInfo& setting);
    void renderSliceButton();

    // The value that is being dragged or typed. It becomes an override when
    // that is done, so that it is one undo step.
    struct Edit
    {
        std::string projectId, ns, key;
        nlohmann::json value;
        nlohmann::json profileValue;
        bool isShown = false;   // in this frame
    };
    void finishEdit();

    void change(const domain::v1::Project& project, const domain::v1::ProjectProfile& profile);

    ApplicationContext& m_ctx;
    WorkspaceActions& m_actions;
    FloatingPanel m_panel;
    std::optional<Edit> m_edit;

    // Done once the panel is drawn, because it changes the workspace.
    std::function<void()> m_pendingChange;
};
