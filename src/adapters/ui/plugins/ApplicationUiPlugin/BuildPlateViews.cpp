#include "adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.h"

#include "adapters/rendering/CameraFit.h"
#include "domain/ToolpathStore.h"
#include "ports/BedSize.h"
#include "ports/ProjectProfiles.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {
    constexpr const char* k_settingsNamespace = "pistachio.UI";
    constexpr const char* k_buildVolumeKey = "views.buildVolume";

    constexpr const char* k_optimizationsNamespace = "pistachio.Optimizations";
    constexpr const char* k_lightweightKey = "allPlates.lightweight";
    constexpr const char* k_simplifiedPartsKey = "allPlates.simplifiedParts";

    void registerOptimizations(ports::IConfigPort& config)
    {
        using ports::SettingInfo;
        using ports::SettingType;

        config.registerSetting(SettingInfo(k_optimizationsNamespace, k_lightweightKey, "Lighter all-plates view",
            "Faster with many parts: no parts mirrored in the plates, and black edge lines only on selected parts. The one-plate view does not change.",
            "3D view", SettingType::Bool, true, "", false));
        config.registerSetting(SettingInfo(k_optimizationsNamespace, k_simplifiedPartsKey, "Simplified parts in the all-plates view",
            "Faster with many parts: parts that are small on screen are drawn with fewer triangles. Slicing and the one-plate view always use the original parts.",
            "3D view", SettingType::Bool, true, "", false));
    }

    bool isOptimizationOn(const ports::IConfigPort& config, const char* key)
    {
        const nlohmann::json value = config.get(k_optimizationsNamespace, key);
        return value.is_boolean() && value.get<bool>();
    }
}

BuildPlateViews::BuildPlateViews(ApplicationContext& ctx)
    : m_ctx(ctx)
    , m_controller(*ctx.renderers)
{
    registerOptimizations(*ctx.config);

    const nlohmann::json shown = ctx.config->get(k_settingsNamespace, k_buildVolumeKey);
    m_buildVolumeShown = m_savedBuildVolumeShown = shown.is_boolean() && shown.get<bool>();
}

BuildPlateViews::~BuildPlateViews()
{
    // The registry outlives this plugin.
    m_ctx.renderers->unregisterRenderer("editable_scene");
    m_ctx.renderers->unregisterRenderer("multi_plate_scene");
    m_ctx.renderers->unregisterRenderer("assembly_scene");
}

void BuildPlateViews::create()
{
    m_editableScene = std::make_unique<EditableSceneGLRender>();
    m_ctx.renderers->registerRenderer("editable_scene", m_editableScene.get());
    m_controller.setActiveRenderer("editable_scene");

    m_multiPlateScene = std::make_unique<MultiPlateSceneGLRender>();
    m_ctx.renderers->registerRenderer("multi_plate_scene", m_multiPlateScene.get());

    m_assemblyScene = std::make_unique<AssemblyGLRender>([&ctx = m_ctx]() -> const ports::Assembly*
        {
            const auto* service = ctx.assembly();
            return service ? &service->assembly() : nullptr;
        });
    m_ctx.renderers->registerRenderer("assembly_scene", m_assemblyScene.get());

    const ComponentSource components = [this](const std::string& modelHash)
        { return m_ctx.partFiles()->extractedParts(modelHash); };
    m_editableScene->sceneLayout().setComponentSource(components);
    m_multiPlateScene->sceneLayout().setComponentSource(components);
}

void BuildPlateViews::refresh()
{
    if (!ready()) return;

    auto* project = m_ctx.navigation().currentProject();
    auto* buildPlate = m_ctx.navigation().currentBuildPlate();
    m_shownProjectId = project ? project->Id : std::string();

    m_editableScene->sceneLayout().setActiveBuildPlate(buildPlate, *m_ctx.modelCache);

    auto& allPlates = m_multiPlateScene->sceneLayout();
    const auto before = allPlates.plateMapEntries();
    allPlates.createLayout(
        project ? project->buildPlates : std::vector<domain::v1::BuildPlate*>{}, *m_ctx.modelCache);
    const auto after = allPlates.plateMapEntries();

    // Plates that came or went, by hiding one for example, move the others.
    const bool samePlates = std::equal(before.begin(), before.end(), after.begin(), after.end(),
        [](const auto& a, const auto& b) { return a.plateId == b.plateId; });
    if (!samePlates && isMultiPlateActive() && !m_pendingSwitchToEditable)
        animateToAllPlates();
}

void BuildPlateViews::followProject()
{
    const auto* project = m_ctx.navigation().currentProject();
    if (!project) return;

    // Every frame, because undo and the settings can change the profile too.
    ports::useProfile(*m_ctx.config, project->profile);
    if (project->Id == m_shownProjectId) return;

    refresh();
    if (isMultiPlateActive() && !m_pendingSwitchToEditable) animateToAllPlates();
    else if (isEditableActive()) showPlateNow(m_ctx.navigation().currentBuildPlate());
}

void BuildPlateViews::followBedSize()
{
    // Not while a value is still being dragged or typed in the settings.
    if (ImGui::IsAnyItemActive() || !m_ctx.workspaces()->updateBedSize(*m_ctx.workspace)) return;

    refresh();
    if (isMultiPlateActive() && !m_pendingSwitchToEditable)
        animateToAllPlates();   // the plates have moved
    else
        makeRoomFor(editableSceneDefaultCamera());
}

void BuildPlateViews::update()
{
    // Debug: log the camera the instant an animateTo() transition
    // settles -- confirms whether it truly converges to what was
    // requested (see the FROM/TO log in switchToMultiPlate()),
    // or something changes it afterward. bool edge-detected (only
    // fires once per transition, on the animating->not-animating
    // frame), not every frame.
    bool animatingNow = m_controller.isCameraAnimating();
    if (m_wasCameraAnimating && !animatingNow)
    {
        const CameraState& c = m_controller.camera();
        printf("[ApplicationUi][camera settle] target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f activeRenderer=%s\n",
            c.target.x, c.target.y, c.target.z, c.distance, c.yaw, c.pitch, m_controller.activeId().c_str());
    }
    m_wasCameraAnimating = animatingNow;

    if (m_buildVolumeShown != m_savedBuildVolumeShown)
    {
        m_savedBuildVolumeShown = m_buildVolumeShown;
        m_ctx.config->set(k_settingsNamespace, k_buildVolumeKey, m_buildVolumeShown);
        m_ctx.config->save();
    }

    if (!ready()) return;

    followAssembly();
    followProject();
    followBedSize();

    const float buildHeight = ports::buildHeight(*m_ctx.config);
    m_editableScene->sceneLayout().setBuildHeight(buildHeight);
    m_multiPlateScene->sceneLayout().setBuildHeight(buildHeight);
    m_editableScene->sceneLayout().setBuildVolumeShown(m_buildVolumeShown);
    m_multiPlateScene->sceneLayout().setBuildVolumeShown(m_buildVolumeShown);
    m_multiPlateScene->setLightweight(isOptimizationOn(*m_ctx.config, k_lightweightKey));
    m_multiPlateScene->setMeshLodService(
        isOptimizationOn(*m_ctx.config, k_simplifiedPartsKey) ? m_ctx.meshLod() : nullptr);

    // The project panel and the viewport only change navigation(); this is what
    // makes the 3D scenes follow it. Leaves the camera where it is.
    auto* activePlate = m_editableScene->sceneLayout().getActivePlate();
    if (!activePlate || activePlate->Id != m_ctx.navigation().currentBuildPlateId())
    {
        auto* wanted = m_ctx.navigation().currentBuildPlate();
        if (wanted != activePlate)
            m_editableScene->sceneLayout().setActiveBuildPlate(wanted, *m_ctx.modelCache);
    }

    const auto& selectedIds = m_ctx.navigation().selection().selectedIds();
    m_editableScene->sceneLayout().setSelectedInstances(selectedIds);
    m_multiPlateScene->sceneLayout().setSelectedInstances(selectedIds);

    // Keep the multi-plate view's active-plate highlight in sync
    // with whatever editable_scene is actually showing -- single
    // source of truth (EditableSceneLayout::getActivePlate()),
    // pulled fresh every frame here rather than pushed from each of
    // the several places that change the active plate (Arrange,
    // Load Workspace, startup, double-click), so there's no call
    // site that can forget and drift out of sync. setActivePlateId()
    // itself no-ops when the id hasn't changed.
    activePlate = m_editableScene->sceneLayout().getActivePlate();
    m_multiPlateScene->sceneLayout().setActivePlateId(activePlate ? activePlate->Id : std::string());

    // multi_plate_scene must stay the active renderer for its own
    // fade-out to be visible (see switchToEditable() above) --
    // so the actual renderer swap happens here, once that fade has
    // finished, rather than at the moment the toggle/double-click
    // was triggered.
    if (m_pendingSwitchToEditable && !m_multiPlateScene->sceneLayout().isGhostAnimating())
    {
        m_controller.setActiveRenderer("editable_scene");

        // multi_plate_scene was framing the target plate at its own
        // grid position (see switchToEditable() above);
        // editable_scene re-centers that same plate at world origin
        // the instant it becomes active, so the camera's target has
        // to snap there in this same frame to stay seamless --
        // distance/yaw/pitch already match (they were the eased
        // destination all along), only the target moves.
        m_controller.setTarget(m_editableScene->defaultTarget());

        m_pendingSwitchToEditable = false;
    }
}

std::optional<BuildPlateViews::SelectedParts> BuildPlateViews::selectedParts()
{
    if (!ready()) return std::nullopt;

    const auto& selectedIds = m_ctx.navigation().selection().selectedIds();
    std::optional<domain::v1::BoundingBox> bounds;
    glm::vec2 plateOrigin(0.0f);
    if (isEditableActive())
    {
        const auto& layout = m_editableScene->sceneLayout();
        bounds = layout.parts().boundsOf(selectedIds);
        plateOrigin = layout.plateOrigin();
    }
    else if (isMultiPlateActive() && !m_multiPlateScene->sceneLayout().isGhostAnimating())
    {
        bounds = m_multiPlateScene->sceneLayout().boundsOf(selectedIds, plateOrigin);
    }

    if (!bounds) return std::nullopt;
    return SelectedParts{ *bounds, plateOrigin };
}

void BuildPlateViews::setDragOffset(glm::vec2 offset)
{
    if (!ready()) return;

    const auto& selectedIds = m_ctx.navigation().selection().selectedIds();
    if (isMultiPlateActive())
        m_multiPlateScene->sceneLayout().setDragOffset(selectedIds, offset);
    else
        m_editableScene->sceneLayout().parts().setDragOffset(selectedIds, offset);
}

std::vector<ports::PartMove> BuildPlateViews::finishDrag()
{
    if (ready() && isMultiPlateActive()) return m_multiPlateScene->sceneLayout().finishDrag();
    return dragMoves();
}

std::vector<ports::PartMove> BuildPlateViews::dragMoves() const
{
    if (!ready()) return {};
    if (isMultiPlateActive()) return m_multiPlateScene->sceneLayout().dragMoves();

    std::vector<ports::PartMove> moves;
    const auto& layout = m_editableScene->sceneLayout();
    if (!layout.getActivePlate()) return moves;

    const auto& selectedIds = m_ctx.navigation().selection().selectedIds();
    for (const auto& part : layout.parts().currentPositions(selectedIds))
        moves.push_back({ part.id, layout.getActivePlate()->Id, part.position });
    return moves;
}

void BuildPlateViews::cancelDrag()
{
    if (!ready()) return;
    m_multiPlateScene->sceneLayout().cancelDrag();
    m_editableScene->sceneLayout().parts().setDragOffset({}, glm::vec2(0.0f));
}

// Animated via ViewportController::animateTo() so the camera eases between
// views instead of cutting, and via MultiPlateSceneLayout::
// animateGhostOutExcept()/animateGhostAllTo() so the multi-plate scene itself
// fades out/in rather than popping.
void BuildPlateViews::toggle()
{
    if (isShowingAllPlates())
        switchToEditable(nullptr);
    else
        showAllPlates();   // also turns back a switch to one plate that is still fading
}

// Swaps to multi_plate_scene immediately and fades every OTHER plate
// IN from invisible while the camera zooms out to frame all of them.
// The plate editable_scene was just showing is forced fully opaque
// immediately, not faded -- it was already on screen a moment ago,
// so there's nothing to reveal there.
//
// Immediate ghost set (not deferred like switchToEditable()
// below) because there's nothing for multi_plate_scene to fade out
// from -- it isn't the active renderer yet, so nothing of it is on
// screen to animate.
void BuildPlateViews::switchToMultiPlate()
{
    if (!ready()) return;

    leaveAssembly();
    m_pendingSwitchToEditable = false;

    auto* activePlate = m_editableScene->sceneLayout().getActivePlate();
    std::string keepPlateId = activePlate ? activePlate->Id : std::string();

    m_multiPlateScene->sceneLayout().setImmediateGhostExcept(keepPlateId, 0.0f);
    m_controller.setActiveRenderer("multi_plate_scene");

    // editable_scene always shows its active plate re-centered at
    // world origin; multi_plate_scene (just swapped in) shows that
    // same plate at its own grid position instead. Snap the camera
    // target to match the instant the geometry reappears there, so
    // the zoom-out animates from where the plate actually now is,
    // not from the origin it was centered on a frame ago.
    glm::vec2 plateCenter;
    if (!keepPlateId.empty() && m_multiPlateScene->sceneLayout().tryGetPlateWorldCenter(keepPlateId, plateCenter))
        m_controller.setTarget(glm::vec3(plateCenter.x, 0.0f, plateCenter.y));

    animateToAllPlates();
}

void BuildPlateViews::showAllPlates()
{
    if (!ready()) return;

    if (!isMultiPlateActive())
    {
        switchToMultiPlate();
        return;
    }
    m_pendingSwitchToEditable = false;
    animateToAllPlates();
}

// Zooms out to frame every plate and fades in those that are not visible.
void BuildPlateViews::animateToAllPlates()
{
    CameraState fromCam = m_controller.camera();
    CameraState toCam = m_multiPlateScene->computeOverviewCamera(fromCam.fovYRadians, m_aspect);

    // animateTo() carries farPlane over from the CURRENT camera, not
    // the target -- set it here first so the transition (and the
    // settled multi-plate view) actually get toCam's larger far
    // plane instead of silently keeping whatever editable_scene was
    // using. See setFarPlane()'s comment.
    m_controller.setFarPlane(toCam.farPlane);

    printf("[ApplicationUi][toggle->multi] lastViewportAspect=%.4f fovY=%.4f\n", m_aspect, fromCam.fovYRadians);
    printf("[ApplicationUi][toggle->multi] FROM target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f\n",
        fromCam.target.x, fromCam.target.y, fromCam.target.z, fromCam.distance, fromCam.yaw, fromCam.pitch);
    printf("[ApplicationUi][toggle->multi] TO   target=(%.2f,%.2f,%.2f) distance=%.2f yaw=%.4f pitch=%.4f\n",
        toCam.target.x, toCam.target.y, toCam.target.z, toCam.distance, toCam.yaw, toCam.pitch);

    m_controller.animateTo(toCam, 0.6f);
    m_multiPlateScene->sceneLayout().animateGhostAllTo(1.0f, 0.6f);
}

// Fades multi_plate_scene OUT while still active (so the fade is
// actually visible), then hands off to editable_scene once that fade
// completes -- see the m_pendingSwitchToEditable check in
// update(). targetPlate is the plate to make active in
// editable_scene; pass nullptr to keep whichever plate is already
// active there (the toggle button isn't switching plates, just views).
//
// The plate being handed off to stays fully opaque throughout --
// only the OTHER plates fade out. That plate is where the camera is
// headed and is exactly what editable_scene shows immediately after,
// so making it disappear too would just be a needless flicker.
void BuildPlateViews::switchToEditable(domain::v1::BuildPlate* targetPlate)
{
    if (!ready()) return;

    if (targetPlate)
    {
        m_ctx.navigation().setBuildPlate(targetPlate->Id);
        m_editableScene->sceneLayout().setActiveBuildPlate(targetPlate, *m_ctx.modelCache);
    }
    else
    {
        // Toggle-button case -- no plate was passed, so keep visible
        // whichever plate editable_scene is already showing.
        targetPlate = m_editableScene->sceneLayout().getActivePlate();
    }

    std::string keepPlateId = targetPlate ? targetPlate->Id : std::string();
    m_multiPlateScene->sceneLayout().animateGhostOutExcept(keepPlateId, 0.6f);

    // Camera eases toward the target plate's OWN grid position while
    // multi_plate_scene is still what's actually rendering -- it
    // hasn't been re-centered at the origin yet, that only happens
    // once editable_scene takes over (see the setTarget() snap in
    // update() below). Using editable_scene's default
    // target (the origin) here would send the camera toward empty
    // space in the grid unless the plate happens to sit in the
    // origin cell.
    CameraState midFadeCamera = editableSceneDefaultCamera();
    glm::vec2 plateCenter;
    if (!keepPlateId.empty() && m_multiPlateScene->sceneLayout().tryGetPlateWorldCenter(keepPlateId, plateCenter))
        midFadeCamera.target = glm::vec3(plateCenter.x, 0.0f, plateCenter.y);

    makeRoomFor(midFadeCamera);
    m_controller.animateTo(midFadeCamera, 0.6f);
    m_pendingSwitchToEditable = true;
}

// Instantly (no fade, no animation) makes `plate` the active plate
// in editable_scene -- used by PlateCycler, where each
// Q press needs to land immediately rather than fight a 0.6s
// animateTo() transition on every step. Unlike switchToEditable(),
// this never touches multi_plate_scene or the renderer selection --
// the cycler only runs while editable_scene is already active.
void BuildPlateViews::showPlateNow(domain::v1::BuildPlate* plate)
{
    if (!plate || !ready()) return;
    m_ctx.navigation().setBuildPlate(plate->Id);
    m_editableScene->sceneLayout().setActiveBuildPlate(plate, *m_ctx.modelCache);
    const CameraState camera = editableSceneDefaultCamera();
    makeRoomFor(camera);
    m_controller.setCameraImmediate(camera);
}

void BuildPlateViews::setViewArea(float width, float height, float coveredLeft)
{
    const float freeWidth = width - coveredLeft;
    if (height < 1.0f || freeWidth < 1.0f) return;

    m_controller.setCenterShiftX(coveredLeft / width);

    const float aspect = freeWidth / height;
    if (!ready())
    {
        m_aspect = aspect;
        return;
    }
    // A running switch ends where it was going, and is corrected after that.
    if (aspect == m_aspect || m_controller.isCameraAnimating() || m_pendingSwitchToEditable) return;

    const bool wasZoomedToFit = isZoomedToFit();   // with the old aspect
    m_aspect = aspect;
    if (!wasZoomedToFit) return;

    const CameraState camera = fitCamera();
    makeRoomFor(camera);
    m_controller.setCameraImmediate(camera);
}

CameraState BuildPlateViews::fitCamera()
{
    if (isAssemblyActive())
    {
        const float fovY = m_controller.camera().fovYRadians;
        const int part = isAssemblyPartShown() ? m_assemblyPart : -1;
        return m_zoomsToPart ? m_assemblyScene->cameraForPart(part, fovY, m_aspect)
            : AssemblyGLRender::cameraFor(m_assemblyScene->wholeBounds(), fovY, m_aspect);
    }
    return isMultiPlateActive()
        ? m_multiPlateScene->computeOverviewCamera(m_controller.camera().fovYRadians, m_aspect)
        : editableSceneDefaultCamera();
}

bool BuildPlateViews::isZoomedToFit()
{
    const CameraState& now = m_controller.camera();
    const CameraState fit = fitCamera();
    return glm::length(now.target - fit.target) < 0.01f
        && std::fabs(now.distance - fit.distance) < 0.01f
        && std::fabs(now.yaw - fit.yaw) < 0.001f
        && std::fabs(now.pitch - fit.pitch) < 0.001f;
}

// editable_scene always re-centers whichever plate is active at world
// origin, so its own default*() camera hooks are always the right
// "come back to the single-plate view" target. The distance is the one that
// fits the whole plate in the viewport -- shared by the
// toggle button and the multi-plate double-click handoff below.
CameraState BuildPlateViews::editableSceneDefaultCamera() const
{
    CameraState c;
    c.target = m_editableScene->defaultTarget();
    c.yaw = m_editableScene->defaultYaw();
    c.pitch = m_editableScene->defaultPitch();

    const glm::vec2 half = m_editableScene->sceneLayout().plateHalfSize();
    const float fovY = m_controller.camera().fovYRadians;
    c.distance = (std::max)(distanceToFitGroundRect(-half, half, c, fovY, m_aspect),
        distanceToFit(m_editableScene->plinthCorners(), c, fovY, m_aspect));
    c.farPlane = (c.distance + 2.0f * glm::length(half)) * 1.25f;
    return c;
}

// Like the one-plate view, the toolpath view has its plate at the world origin,
// so a camera from the all-plates view would look past it.
void BuildPlateViews::showToolpath()
{
    leaveAssembly();
    if (isPlatesActive()) m_wasShowingAllPlates = isShowingAllPlates();
    if (ready() && isMultiPlateActive())
    {
        m_pendingSwitchToEditable = false;
        const CameraState camera = editableSceneDefaultCamera();
        makeRoomFor(camera);
        m_controller.setCameraImmediate(camera);
    }
    m_controller.setActiveRenderer("toolpath_ribbon");
}

bool BuildPlateViews::canShowToolpath() const
{
    const auto* store = m_ctx.app.services().resolve<domain::v1::ToolpathStore>();
    return m_ctx.renderers->resolve("toolpath_ribbon") && store && store->hasToolpath();
}

void BuildPlateViews::showPlates()
{
    if (!ready() || isPlatesActive()) return;
    if (m_wasShowingAllPlates)
    {
        switchToMultiPlate();
        return;
    }
    leaveAssembly();
    m_controller.setActiveRenderer("editable_scene");
}

void BuildPlateViews::showAssembly()
{
    if (!ready() || isAssemblyActive()) return;

    if (isPlatesActive()) m_wasShowingAllPlates = isShowingAllPlates();
    m_pendingSwitchToEditable = false;
    m_controller.setActiveRenderer("assembly_scene");
    if (m_assemblyCamera) m_controller.setCameraImmediate(*m_assemblyCamera);
    m_ctx.assembly()->start();
}

void BuildPlateViews::leaveAssembly()
{
    if (!ready() || !isAssemblyActive()) return;

    m_assemblyCamera = m_controller.camera();
    m_controller.setActiveRenderer("editable_scene");
    const CameraState camera = editableSceneDefaultCamera();
    makeRoomFor(camera);
    m_controller.setCameraImmediate(camera);
}

// Not while its file is still being read.
bool BuildPlateViews::isAssemblyPartShown() const
{
    return m_assemblyPart < 0 || m_ctx.assembly()->assembly().shownMods.count(m_assemblyPart) != 0;
}

void BuildPlateViews::showAssemblyPart(int mod)
{
    m_peek.reset();
    m_zoomsToPart = true;
    m_assemblyPart = mod;
    m_hasToZoom = true;
}

void BuildPlateViews::showWholeAssembly()
{
    m_peek.reset();
    m_zoomsToPart = false;
    m_hasToZoom = true;
}

void BuildPlateViews::peekAtAssemblyPart(std::optional<int> mod)
{
    if (mod)
    {
        // From one toolhead to another the camera stays, to compare them.
        if (mod == m_assemblyPart && m_zoomsToPart) return;
        if (!m_peek) m_peek = Peek{ m_assemblyPart, m_zoomsToPart,
            m_controller.isCameraAnimating() && m_assemblyGoal ? *m_assemblyGoal : m_controller.camera() };
        m_zoomsToPart = true;
        m_assemblyPart = *mod;
        m_hasToZoom = true;
        return;
    }
    if (!m_peek) return;
    m_assemblyPart = m_peek->part;
    m_zoomsToPart = m_peek->zoomsToPart;
    m_hasToZoom = false;
    m_isPeekOver = true;
    zoomAssembly(m_peek->camera);
    m_peek.reset();
}

void BuildPlateViews::zoomAssembly(const CameraState& camera)
{
    m_assemblyGoal = camera;
    m_controller.animateTo(camera, 0.4f);
}

void BuildPlateViews::followAssembly()
{
    if (!isAssemblyActive()) return;
    const ports::Assembly& assembly = m_ctx.assembly()->assembly();
    if (m_foundVersion != assembly.foundVersion)
    {
        // The numbers mean other mods.
        m_foundVersion = assembly.foundVersion;
        m_peek.reset();
        m_assemblyPart = -1;
        m_isPeekOver = true;
        if (assembly.isOnlySaved) showWholeAssembly();   // a saved one was opened
    }
    const bool isShown = isAssemblyPartShown();
    if (!isShown && assembly.work != ports::Assembly::Work::LoadingToolhead && !m_hasToZoom) m_assemblyPart = -1;   // taken off
    // Skirts and doors are in front of the toolhead, where looking inside leaves them out.
    // That stays so after such a mod is taken off, until the camera goes somewhere else.
    if (isShown && m_assemblyPart >= 0) m_assemblyScene->setLooksAtOutside(AssemblyGLRender::isOutside(assembly.found.mods[m_assemblyPart]));
    else if (m_hasToZoom || m_isPeekOver) m_assemblyScene->setLooksAtOutside(false);
    m_isPeekOver = false;
    if (m_hasToZoom && isShown && !assembly.files.empty())
    {
        m_hasToZoom = false;
        zoomAssembly(fitCamera());
    }
    if (assembly.files.empty() || assembly.printer == m_shownPrinter) return;
    m_shownPrinter = assembly.printer;
    m_zoomsToPart = m_hasToZoom = false;
    m_controller.setCameraImmediate(fitCamera());
}

// The far plane only grows here: the other plates are still on screen while
// they fade out.
void BuildPlateViews::makeRoomFor(const CameraState& camera)
{
    m_controller.setFarPlane((std::max)(m_controller.camera().farPlane, camera.farPlane));
}
