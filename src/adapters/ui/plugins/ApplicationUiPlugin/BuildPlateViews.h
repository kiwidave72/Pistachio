#pragma once

#include "adapters/rendering/ViewportController.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/ApplicationContext.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/AssemblyGLRender.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/EditableSceneGLRender.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/MultiPlateSceneGLRender.h"

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

// The 3D scenes, the camera they share, and switching between them:
// - editable_scene shows the current plate, centered at the world origin.
// - multi_plate_scene shows all plates of the project in a grid.
// - toolpath_ribbon, from another plugin, shows a toolpath on its plate.
// - assembly_scene shows a printer with a toolhead. It has nothing to do with the
//   workspace, and the camera comes back to where it was there.
class BuildPlateViews
{
public:
    explicit BuildPlateViews(ApplicationContext& ctx);
    ~BuildPlateViews();

    BuildPlateViews(const BuildPlateViews&) = delete;
    BuildPlateViews& operator=(const BuildPlateViews&) = delete;

    // Once, after the first library scan. Until then ready() is false and the
    // functions below do nothing.
    void create();
    bool ready() const { return m_editableScene && m_multiPlateScene; }

    // Point both scenes at the current workspace. Call after anything that
    // changes or replaces its projects, plates or parts.
    void refresh();

    // Call once per frame, before drawing. Follows navigation() and finishes
    // a switch between the views.
    void update();

    // Between one plate and all plates, animated.
    void toggle();
    void switchToMultiPlate();
    // The same, or if all plates are already shown, zooms to fit them.
    void showAllPlates();
    void switchToEditable(domain::v1::BuildPlate* targetPlate);

    // The toolpath on its plate, without animation.
    void showToolpath();
    bool canShowToolpath() const;

    // From the toolpath or the assembly back to one plate or all plates, whichever
    // was shown last.
    void showPlates();

    // Opens the printer of last time the first time.
    void showAssembly();
    // Zooms in on a part, or out to the whole printer. The part is a mod, by its place
    // in Assembly::found, or -1 for the toolhead.
    void showAssemblyPart(int mod);
    void showWholeAssembly();
    bool isWholeAssemblyShown() const { return !m_zoomsToPart; }
    int assemblyPart() const { return m_assemblyPart; }
    // Zooms in on something for as long as the user points at it. Without a value, the
    // camera goes back to where it was. Call it when Assembly::isOnlyLooking changes too.
    void peekAtAssemblyPart(std::optional<int> mod);

    // No animation. For the plate cycler.
    void showPlateNow(domain::v1::BuildPlate* plate);

    // The selected parts, as far as the active view shows them. Empty if it
    // shows none, or is still switching to another view.
    struct SelectedParts
    {
        domain::v1::BoundingBox bounds;   // around all of them, in plate coordinates, without the drag offset
        glm::vec2 plateOrigin;            // world X and Z of position 0, 0 on the plate
    };
    std::optional<SelectedParts> selectedParts();

    // Shows the selected parts away from their place, while the workspace stays
    // as it is. In mm along the X and Y of the plate.
    void setDragOffset(glm::vec2 offset);

    // Where the drag has put the parts. With all plates shown, that can be on
    // another plate. They stay there on screen until the next refresh().
    std::vector<ports::PartMove> finishDrag();
    // The same without ending the drag. When nothing is dragged, there may be
    // none, or the parts at their place in the workspace.
    std::vector<ports::PartMove> dragMoves() const;
    void cancelDrag();

    // The clear glass box around the build volume of every plate. For a menu
    // item. update() saves a change in the settings.
    bool* buildVolumeShown() { return &m_buildVolumeShown; }

    bool isEditableActive() const { return m_controller.activeId() == "editable_scene"; }
    bool isMultiPlateActive() const { return m_controller.activeId() == "multi_plate_scene"; }

    bool isAssemblyActive() const { return m_controller.activeId() == "assembly_scene"; }
    bool isToolpathActive() const { return m_controller.activeId() == "toolpath_ribbon"; }
    bool isPlatesActive() const { return isEditableActive() || isMultiPlateActive(); }

    // The view that is shown, or that a running switch is going to.
    bool isShowingAllPlates() const { return isMultiPlateActive() && !m_pendingSwitchToEditable; }

    ViewportController& controller() { return m_controller; }
    // Null until ready().
    AssemblyGLRender* assemblyScene() { return m_assemblyScene.get(); }
    MultiPlateSceneLayout* multiPlateLayout() { return m_multiPlateScene ? &m_multiPlateScene->sceneLayout() : nullptr; }

    // Call every frame with the size of the viewport and how much of its left
    // side is covered by a panel. The camera aims at the middle of the rest, and
    // plates that are zoomed to fit stay so when the size of the rest changes.
    void setViewArea(float width, float height, float coveredLeft);

    // Of the part of the viewport that is not covered.
    float aspect() const { return m_aspect; }

private:
    // Shows the whole active plate. Its far plane is not applied by
    // animateTo(), see makeRoomFor().
    CameraState editableSceneDefaultCamera() const;

    // What the active view zooms to, and whether the camera is still there.
    CameraState fitCamera();
    bool isZoomedToFit();
    void makeRoomFor(const CameraState& camera);
    void animateToAllPlates();

    // Puts the camera back on the plate. Does nothing in the other views.
    void leaveAssembly();
    // Zooms to a newly opened printer.
    void followAssembly();

    // Makes the settings those of the current project's profile, and shows its
    // plates if it was not the current project before.
    void followProject();

    // Shows the plates in their new size after the settings have changed.
    void followBedSize();

    ApplicationContext& m_ctx;
    ViewportController m_controller;
    std::unique_ptr<EditableSceneGLRender> m_editableScene;
    std::unique_ptr<MultiPlateSceneGLRender> m_multiPlateScene;
    std::unique_ptr<AssemblyGLRender> m_assemblyScene;

    bool m_wasShowingAllPlates = false;   // before the toolpath or the assembly
    bool m_zoomsToPart = false;           // or else to the whole printer
    int m_assemblyPart = -1;
    bool m_hasToZoom = false;             // once the part is shown
    struct Peek
    {
        int part = -1;                    // before
        bool zoomsToPart = false;
        CameraState camera;
    };
    std::optional<Peek> m_peek;
    bool m_isPeekOver = false;            // since the last update()
    int m_foundVersion = 0;
    bool isAssemblyPartShown() const;
    void zoomAssembly(const CameraState& camera);
    std::optional<CameraState> m_assemblyGoal;   // where a camera move goes
    std::string m_shownPrinter;           // that the camera was zoomed to
    std::optional<CameraState> m_assemblyCamera;   // while another view is shown

    // True while multi_plate_scene is fading itself out ahead of an
    // impending swap to editable_scene -- see switchToEditable() and
    // update(). multi_plate_scene must stay
    // the active renderer for the ghost fade to actually be visible
    // (it's the one drawing itself translucent), so the renderer swap is
    // deferred until the fade completes rather than happening immediately.
    bool m_pendingSwitchToEditable = false;

    std::string m_shownProjectId;

    bool m_buildVolumeShown = false;
    bool m_savedBuildVolumeShown = false;

    // Switching views needs it, and can be started from outside the viewport.
    float m_aspect = 16.0f / 9.0f;

    // Set on every frame the camera is mid-animateTo(); used to detect
    // the exact frame a transition settles, so we can log what the
    // camera actually ended up at -- confirms whether the transition
    // truly converges to what animateTo() was given, or something else
    // changes it afterward.
    bool m_wasCameraAnimating = false;
};
