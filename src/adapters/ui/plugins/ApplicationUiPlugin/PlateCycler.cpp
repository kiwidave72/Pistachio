#include "adapters/ui/plugins/ApplicationUiPlugin/PlateCycler.h"

#include <imgui.h>

#include <cstdio>
#include <string>

void PlateCycler::update()
{
    bool inEditableScene = m_views.isEditableActive();
    // ImGuiKey_LeftCtrl/RightCtrl are NOT usable here -- same
    // io.KeyMap[] gap as ImGuiKey_LeftAlt/RightAlt (see the class
    // comment in PlateCycler.h for the full story). Ctrl
    // isn't in that map either, so IsKeyDown() for it would always
    // return false; io.KeyCtrl (a separate legacy boolean) IS
    // correctly maintained by ImGuiHost.cpp's callback regardless,
    // so it's used here instead. Q was added to io.KeyMap[] in
    // ImGuiHost.cpp specifically for this, so ImGuiKey_Q works
    // normally via IsKeyDown()/IsKeyPressed().
    bool modifierHeld = ImGui::GetIO().KeyCtrl;
    bool qHeld = ImGui::IsKeyDown(ImGuiKey_Q);

    // Debug: confirm this function runs every frame, and log the
    // raw key state + gating decision on the rising edge of either
    // key so we can see exactly what's (not) being detected --
    // fires at most once per state change, not every frame.
    static bool s_dbgModifierWasHeld = false, s_dbgQWasHeld = false;
    static int s_dbgHeartbeat = 0;
    if (++s_dbgHeartbeat % 180 == 0)
        printf("[ApplicationUi][platecycler] heartbeat: activeId=%s inEditableScene=%d\n",
            m_views.controller().activeId().c_str(), inEditableScene ? 1 : 0);
    if (modifierHeld != s_dbgModifierWasHeld)
    {
        printf("[ApplicationUi][platecycler] Ctrl held=%d (activeId=%s inEditableScene=%d)\n",
            modifierHeld ? 1 : 0, m_views.controller().activeId().c_str(), inEditableScene ? 1 : 0);
        s_dbgModifierWasHeld = modifierHeld;
    }
    if (qHeld != s_dbgQWasHeld)
    {
        printf("[ApplicationUi][platecycler] Q held=%d\n", qHeld ? 1 : 0);
        s_dbgQWasHeld = qHeld;
    }

    if (!inEditableScene || !modifierHeld)
    {
        m_active = false;
        return;
    }

    auto* project = m_ctx.navigation().currentProject();
    if (!project || project->buildPlates.empty())
    {
        m_active = false;
        return;
    }

    if (!m_active)
    {
        // Modifier freshly pressed -- open the overlay, starting
        // from whichever plate is already active so the first Q
        // press moves forward from there rather than jumping to
        // plate 0.
        m_active = true;
        m_index = 0;
        const std::string& currentId = m_ctx.navigation().currentBuildPlateId();
        for (size_t i = 0; i < project->buildPlates.size(); i++)
        {
            if (project->buildPlates[i] && project->buildPlates[i]->Id == currentId)
            {
                m_index = (int)i;
                break;
            }
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Q, false))
    {
        // To the next plate that is not hidden, if there is one.
        const int count = (int)project->buildPlates.size();
        for (int step = 1; step < count; step++)
        {
            const int next = (m_index + step) % count;
            auto* plate = project->buildPlates[next];
            if (!plate || !plate->visible) continue;

            m_index = next;
            m_views.showPlateNow(plate);
            break;
        }
    }

    renderOverlay(project->buildPlates);
}

void PlateCycler::renderOverlay(const std::vector<domain::v1::BuildPlate*>& buildPlates)
{
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

    if (ImGui::Begin("##PlateCycler", nullptr, flags))
    {
        ImGui::TextDisabled("Build Plates -- hold Ctrl, tap Q");
        ImGui::Separator();
        for (int i = 0; i < (int)buildPlates.size(); i++)
        {
            auto* p = buildPlates[i];
            if (!p) continue;
            const std::string& label = p->name.empty() ? p->Id : p->name;
            bool isActive = (i == m_index);
            if (isActive)
            {
                // Same blue accent as the multi-plate view's
                // active-plate highlight, for a consistent "this one
                // is active" visual language across both views.
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.60f, 0.95f, 1.0f));
                ImGui::Text("> %s", label.c_str());
                ImGui::PopStyleColor();
            }
            else if (!p->visible)
            {
                ImGui::TextDisabled("   %s", label.c_str());
            }
            else
            {
                ImGui::Text("   %s", label.c_str());
            }
        }
    }
    ImGui::End();
}
