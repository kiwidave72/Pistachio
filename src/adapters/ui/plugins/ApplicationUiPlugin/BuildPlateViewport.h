#pragma once

#include "rootstock/ui/ContributionRegistry.h"
#include "rootstock/ui/IGuiHost.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/CameraGizmoOverlay.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PartMoveGizmo.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PartsPanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ProfilePanel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.h"

// The "Build Plate" window: draws the active 3D view with its overlays and its
// panels on top, and turns mouse input into camera moves and selection.
class BuildPlateViewport
{
public:
    // registry may be null, then nothing can be dropped on the viewport.
    BuildPlateViewport(ApplicationContext& ctx, BuildPlateViews& views, WorkspaceActions& actions,
        PartsPanel& parts, ProfilePanel& profile, AssemblyPanel& assembly, adapters::ContributionRegistry* registry, IGuiHost& host)
        : m_ctx(ctx), m_views(views), m_actions(actions), m_parts(parts), m_profile(profile), m_assembly(assembly), m_registry(registry), m_host(host) {}

    // inputEnabled is false while something modal is on top.
    void render(bool inputEnabled);

private:
    void renderView(bool inputEnabled);
    // Returns the bottom right corner of the renderer's checkboxes, or topLeft
    // if there are none.
    ImVec2 renderLayerControls(ImVec2 topLeft, ImVec2 avail, float bottomSpace);
    void renderHiddenPlateMessage(ImVec2 viewportTopLeft, ImVec2 avail);
    // Plates, Toolpath and Assembly, and under them for the plates one or all. Returns
    // the middle of the bottom edge.
    ImVec2 renderViewSwitcher(ImVec2 viewportTopLeft, ImVec2 avail, ImVec2 layerControlsEnd);
    void renderAssemblyMessage(ImVec2 viewportTopLeft, ImVec2 avail);
    void renderNotice(ImVec2 viewportTopLeft, ImVec2 avail, ImVec2 gizmoTopRight);

    // The ray through a pixel of the viewport.
    struct Ray { glm::vec3 origin, direction; };
    Ray mouseRay(ImVec2 viewportTopLeft, uint32_t w, uint32_t h);

    ApplicationContext& m_ctx;
    BuildPlateViews& m_views;
    WorkspaceActions& m_actions;
    PartsPanel& m_parts;
    ProfilePanel& m_profile;
    AssemblyPanel& m_assembly;
    adapters::ContributionRegistry* m_registry;
    IGuiHost& m_host;
    CameraGizmoOverlay m_gizmo;
    PartMoveGizmo m_moveGizmo;

    // Camera drag state. "Armed" means the button-down that
    // started the drag wasn't on top of a model part, decided once at
    // click time and held for the duration of that drag (re-testing every
    // frame would let a rotate flip into un-armed mid-drag if the cursor
    // happened to cross a part).
    bool m_orbiting = false;
    bool m_orbitArmed = false;
    bool m_panning = false;
    bool m_mayPick = false;   // the button went down in the assembly view
};
