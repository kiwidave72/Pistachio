#pragma once
#include <utility>
#include <string>
#include <unordered_set>
#include "adapters/rendering/AnimatedModel.h"
#include "adapters/rendering/AxisArrows.h"
#include "adapters/rendering/BuildVolume.h"
#include "adapters/rendering/PlatePlinths.h"
#include "adapters/rendering/RenderModel.h"
#include "adapters/ui/plugins/ApplicationUiPlugin/PlacedParts.h"
#include "domain/BuildPlate.h"
#include "domain/ModelCache.h"
#include "domain/PlateOffsets.h"
#include "adapters/rendering/ModelRenderStrategies.h"
#include "adapters/rendering/I3DViewportGLRender.h"   // CameraState
#include "adapters/rendering/CameraFit.h"
#include "adapters/rendering/SceneShader.h"
#include "core/IEasedTransition.h"
#include "core/CubicEasedTransition.h"
#include "adapters/rendering/RaycastHit.h"
#include "ports/BedSize.h"
#include "ports/IWorkspaceService.h"   // PartMove

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

// -----------------------------------------------------------------------
// MultiPlateSceneLayout
//
// The multi-plate counterpart to EditableSceneLayout -- built the exact
// same way (AnimatedModel + RenderModel + IModelRenderStrategy, eased
// per-instance transitions), just laid out across a world-space grid
// instead of a single plate centered at the origin.
//
// Deliberately NOT built on top of the old (unused) slicer::SceneLayout
// in BuildPlateRenderer.h/.cpp -- that class predates AnimatedModel and
// the per-plate axisFix offset derivation entirely, and isn't wired into
// the current I3DViewportGLRender/ViewportController registry pattern.
// bestGrid() is the one piece of that class genuinely worth reusing (a
// clean, self-contained algorithm); it's reimplemented here rather than
// pulling in the whole legacy header.
//
// One PlateModelRenderStrategy PER PLATE (not shared, unlike
// EditableSceneLayout's single m_plateStrategy) since setHeightOffset()
// is instance state on that strategy -- plates with differently-sized
// plate meshes need their own height offset. StandardModelRenderStrategy
// is stateless and safe to share across every instance on every plate,
// same as EditableSceneLayout does.
// -----------------------------------------------------------------------
class MultiPlateSceneLayout
{
public:
    struct PlateEntry
    {
        std::string plateId;
        std::string name;
        glm::vec2 worldCenter{ 0.0f };            // this plate's grid-cell center in world space
        glm::vec2 plateRenderCenter{ 0.0f };       // worldCenter + this plate's plateOffset -- passed into render()/raycast()
        glm::vec2 instanceRenderCenter{ 0.0f };    // worldCenter + this plate's instanceOffset

        domain::v1::BoundingBox plateMeshBounds{};

        std::shared_ptr<PlateModelRenderStrategy> plateStrategy;
        std::shared_ptr<AnimatedModel> plateModel;
        PlacedParts parts;

        // Per-plate ghost state -- see animateGhostOutExcept() below for
        // why this needs to be per-plate rather than one scene-wide value.
        float ghostFactor = 1.0f;
        float ghostFrom = 1.0f, ghostTo = 1.0f;
    };

    void createLayout(std::vector<domain::v1::BuildPlate*> buildPlates, domain::v1::ModelCache& cache)
    {
        // Until the end, so that parts that are still there keep their buffers on
        // the graphics card, see MeshBuffers::shared().
        const auto previous = std::exchange(m_plates, {});

        // The others are laid out as if the hidden plates were not there.
        buildPlates.erase(std::remove_if(buildPlates.begin(), buildPlates.end(),
            [](const domain::v1::BuildPlate* plate) { return plate && !plate->visible; }), buildPlates.end());

        int nItems = (int)buildPlates.size();
        int cols = 1, rows = 1;
        if (nItems > 0) bestGrid(nItems, 3, 1, cols, rows);

        // Cells fit the largest plate. A plate's width (X) runs along world X,
        // where the rows are, and its depth (Y) along world Z, where the
        // columns are, see below.
        glm::vec2 largest(0.0f);
        for (auto* plate : buildPlates)
            if (plate && plate->buildPlateModel && plate->buildPlateModel->mesh)
                largest = glm::max(largest, glm::vec2(plate->buildPlateModel->mesh->bounds.size()));
        m_itemSize = (largest.x > 0.0f && largest.y > 0.0f) ? largest : kDefaultItemSize;

        float totalWidth = cols * m_itemSize.y + (cols - 1) * m_padding;
        float totalHeight = rows * m_itemSize.x + (rows - 1) * m_rowPadding;
        float leftEdge = -totalWidth * 0.5f;
        float topEdge = totalHeight * 0.5f;

        int i = 0;
        for (auto* plate : buildPlates)
        {
            if (!plate) { i++; continue; }

            int col = i % cols;
            int row = i / cols;

            float colOffset = leftEdge + col * (m_itemSize.y + m_padding) + m_itemSize.y * 0.5f;
            float rowOffset = topEdge - row * (m_itemSize.x + m_rowPadding) - m_itemSize.x * 0.5f;

            PlateEntry entry;
            entry.plateId = plate->Id;
            entry.name = plate->name;
            // Columns run along world Z (negated), rows along world X --
            // swapped from the "columns=X, rows=Z" convention this had
            // when the overview camera's yaw was 45 degrees. At yaw=0,
            // right = (sin(0),0,-cos(0)) = (0,0,-1) (see
            // computeOverviewCamera()), i.e. screen-right is world -Z,
            // not +X -- laying columns out along X (unchanged) would
            // make a single row of plates read as stacked front-to-back
            // instead of side-by-side. Negated so increasing column
            // index still moves rightward on screen (dot with right
            // increases with colOffset) rather than leftward.
            entry.worldCenter = glm::vec2(rowOffset, -colOffset);
            entry.plateRenderCenter = entry.worldCenter;
            entry.instanceRenderCenter = entry.worldCenter;
            entry.plateStrategy = std::make_shared<PlateModelRenderStrategy>();

            if (plate->buildPlateModel && plate->buildPlateModel->mesh)
            {
                const auto& b = plate->buildPlateModel->mesh->bounds;
                auto offsets = domain::v1::computePlateOffsets(b);

                entry.plateMeshBounds = b;
                entry.plateRenderCenter = entry.worldCenter + offsets.plateOffset;
                entry.instanceRenderCenter = entry.worldCenter + offsets.instanceOffset;
                entry.plateStrategy->setHeightOffset(offsets.plateHeightOffset);

                auto rm = std::make_shared<RenderModel>();
                if (rm->create(plate->buildPlateModel, entry.plateRenderCenter, true))
                {
                    entry.plateModel = std::make_shared<AnimatedModel>(rm, entry.plateStrategy,
                        std::make_unique<core::CubicEasedTransition>(), std::make_unique<core::CubicEasedTransition>());
                    entry.plateModel->setImmediateTransform(Transform{});
                    // Recolor immediately (no transition) to whichever
                    // plate is already tracked as active -- avoids a
                    // one-frame flash of the default silver before
                    // applyActivePlateHighlight() would otherwise catch
                    // up to it.
                    bool isActive = !m_activePlateId.empty() && entry.plateId == m_activePlateId;
                    entry.plateModel->setImmediateColor(isActive ? kActivePlateColor : kDefaultPlateColor);
                }
            }

            for (auto& instance : plate->modelInstances)
            {
                if (!instance || !instance->visible) continue;

                auto model = cache.getModel(instance->modelHash);
                if (!model || !model->mesh) continue;

                const auto components = m_componentSource ? m_componentSource(instance->modelHash) : nullptr;
                entry.parts.add(*instance, model, components ? *components : std::set<int>{}, m_standardStrategy,
                    entry.instanceRenderCenter, m_selectedIds, kSelectedPartColor);
            }

            m_plates.push_back(std::move(entry));
            i++;
        }

        rebuildSceneExtents(totalWidth, totalHeight);
        applyGhostFactors();   // keep whatever fade was in progress -- a re-layout (Arrange, workspace load) shouldn't pop new geometry to full opacity mid-fade

        printf("[MultiPlateSceneLayout] createLayout: %zu plates, grid=%dx%d\n", m_plates.size(), cols, rows);
    }

    // Which nested parts can be selected and moved on their own.
    void setComponentSource(ComponentSource source) { m_componentSource = std::move(source); }

    // How high the printer can print, in mm.
    void setBuildHeight(float height) { m_buildHeight = height; }

    // Off: the glass box only appears, in red, on a plate that a selected part
    // hangs over.
    void setBuildVolumeShown(bool shown) { m_buildVolumeShown = shown; }

    void tick(float dt)
    {
        if (m_ghostAnimating)
        {
            m_ghostTransition->tick(dt);
            float e = m_ghostTransition->progress();

            for (auto& p : m_plates)
                p.ghostFactor = glm::mix(p.ghostFrom, p.ghostTo, e);

            if (!m_ghostTransition->isAnimating())
            {
                for (auto& p : m_plates) p.ghostFactor = p.ghostTo;
                m_ghostAnimating = false;
            }
            applyGhostFactors();
        }

        for (auto& p : m_plates)
        {
            if (p.plateModel) p.plateModel->tick(dt);
            for (auto& part : p.parts) part.model->tick(dt);
        }
    }

    void render(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        for (auto& p : m_plates)
        {
            if (p.plateModel)
            {
                if (!isPlateSeenFromBelow(cameraContext))
                {
                    showPlateGrid(shader, p.plateMeshBounds);
                    p.plateModel->render(shader, cameraContext, p.plateRenderCenter);
                    hidePlateGrid(shader);
                }
                m_axisArrows.render(shader, cameraContext, p.instanceRenderCenter, p.ghostFactor);
            }
            for (auto& part : p.parts)
                if (part.model->isInView(cameraContext, p.instanceRenderCenter))
                    part.model->render(shader, cameraContext, p.instanceRenderCenter);
        }
    }

    // Draws the plates that render() leaves out when the camera is below them.
    // Has to come last, because the plates are then see-through.
    void renderPlatesFromBelow(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        if (!isPlateSeenFromBelow(cameraContext)) return;
        for (auto& p : m_plates)
        {
            if (!p.plateModel || p.ghostFactor <= 0.0f) continue;
            drawSeeThroughPlate(shader, cameraContext,
                [&] { p.plateModel->render(shader, cameraContext, p.plateRenderCenter); });
        }
    }

    // Before drawing, once per frame. The build plates have so few triangles that
    // they are always drawn with their own mesh.
    void chooseMeshes(SimplifiedParts& simplifiedParts)
    {
        for (auto& p : m_plates)
            for (auto& part : p.parts) part.model->chooseMesh(simplifiedParts, p.instanceRenderCenter);
    }

    // For the reflection in the plates, so without the plates themselves, but
    // with the parts outside the view. Leaves out plates that have faded away.
    void renderParts(GLuint shader, const domain::v1::RenderCameraContext& cameraContext)
    {
        for (auto& p : m_plates)
        {
            if (p.ghostFactor <= 0.0f) continue;
            for (auto& part : p.parts) part.model->render(shader, cameraContext, p.instanceRenderCenter);
        }
    }

    // Parts only, the build plates have no edge lines.
    void renderPartEdges(PartEdgeRenderer& edges, const domain::v1::RenderCameraContext& cameraContext, bool selectedOnly)
    {
        for (auto& p : m_plates)
            for (auto& part : p.parts)
                if ((!selectedOnly || part.isIn(m_selectedIds))
                    && part.model->isInView(cameraContext, p.instanceRenderCenter))
                    part.model->renderEdges(edges, cameraContext, p.instanceRenderCenter);
    }

    void renderPlinths(PlatePlinths& plinths)
    {
        for (auto& p : m_plates)
            if (p.plateModel)
                plinths.draw(plinthPlate(p));
    }

    void renderBuildVolume(BuildVolume& volume)
    {
        for (auto& p : m_plates)
            if (p.plateModel)
            {
                const bool onPlate = selectedPartsOnPlate(p);
                if (m_buildVolumeShown || !onPlate)
                    volume.draw(p.worldCenter, glm::vec2(p.plateMeshBounds.size()), m_buildHeight, onPlate, p.ghostFactor);
            }
    }

    // Parts always take priority over the bare plate underneath them --
    // same ordering as EditableSceneLayout::raycast(). On a hit,
    // RaycastHit::buildPlateId identifies which plate was hit -- the
    // multi-plate view has no other way to know, since every plate can
    // render identical geometry at different world offsets.
    //
    // One-shot debug logging: see debugLogNextRaycast() below.
    RaycastHit raycast(const glm::vec3& rayOrigin, const glm::vec3& rayDirection) const
    {
        bool debug = m_debugLogNextRaycast;
        m_debugLogNextRaycast = false;   // consumed regardless of outcome -- one shot per request

        if (debug)
            printf("[MultiPlateSceneLayout::raycast] origin=(%.2f,%.2f,%.2f) dir=(%.3f,%.3f,%.3f) plateCount=%zu\n",
                rayOrigin.x, rayOrigin.y, rayOrigin.z, rayDirection.x, rayDirection.y, rayDirection.z, m_plates.size());

        RaycastHit closest;
        closest.hit = false;
        closest.distance = (std::numeric_limits<float>::max)();

        for (auto& p : m_plates)
        {
            for (auto& part : p.parts)
            {
                RaycastHit hit;
                if (part.model->raycast(rayOrigin, rayDirection, p.instanceRenderCenter, hit) && hit.distance < closest.distance)
                {
                    closest = hit;
                    closest.isPlateHit = false;
                    closest.buildPlateId = p.plateId;
                    if (closest.renderModel) closest.instanceId = closest.renderModel->instanceId;
                }
            }
        }
        if (closest.hit)   // a part was hit on some plate -- don't test plates
        {
            if (debug)
                printf("[MultiPlateSceneLayout::raycast] part hit -- plate=%s point=(%.2f,%.2f,%.2f) dist=%.2f\n",
                    closest.buildPlateId.c_str(), closest.point.x, closest.point.y, closest.point.z, closest.distance);
            return closest;
        }

        for (auto& p : m_plates)
        {
            if (!p.plateModel) continue;

            RaycastHit hit;
            bool got = p.plateModel->raycast(rayOrigin, rayDirection, p.plateRenderCenter, hit, debug);

            if (debug)
            {
                // modelMatrix[3] is ground truth for where the plate's
                // local origin actually ends up in world space -- the
                // exact same strategy call render()/raycast() use, not a
                // hand-derived estimate. Compare this against rayOrigin/
                // rayDir above to see directly whether the ray comes
                // anywhere near where the geometry actually is.
                glm::mat4 mm = p.plateStrategy->computeModelMatrix(Transform{}, p.plateRenderCenter);
                glm::vec3 mmPos(mm[3]);
                printf("[MultiPlateSceneLayout::raycast] plate=%s worldCenter=(%.1f,%.1f) plateRenderCenter=(%.1f,%.1f) "
                    "modelMatrixPos=(%.2f,%.2f,%.2f) hit=%d\n",
                    p.plateId.c_str(), p.worldCenter.x, p.worldCenter.y, p.plateRenderCenter.x, p.plateRenderCenter.y,
                    mmPos.x, mmPos.y, mmPos.z, got ? 1 : 0);
                if (got)
                    printf("[MultiPlateSceneLayout::raycast]   -> point=(%.2f,%.2f,%.2f) dist=%.2f\n",
                        hit.point.x, hit.point.y, hit.point.z, hit.distance);
            }

            if (got && hit.distance < closest.distance)
            {
                closest = hit;
                closest.isPlateHit = true;
                closest.buildPlateId = p.plateId;
            }
        }

        if (debug && !closest.hit)
            printf("[MultiPlateSceneLayout::raycast] NO HIT on any plate/instance\n");

        return closest;
    }

    // One-shot: the NEXT raycast() call prints per-plate diagnostics
    // (world/render centers, bounds+mesh test result, hit point) instead
    // of computing silently. Consumed on that next call whether or not
    // it hit anything. Set right before the one raycast() call you want
    // to inspect -- see the double-click debug logging in
    // BuildPlateViews::update().
    void debugLogNextRaycast() const { m_debugLogNextRaycast = true; }

    // Unconditional dump of every plate's position data -- independent
    // of raycast() entirely, so it prints even if raycast() itself never
    // gets called or bails early. worldCenter/plateRenderCenter/
    // instanceRenderCenter as already used for layout and rendering,
    // plus the plate mesh's own local bounds (the same bounds
    // raycastBoundsOnly() reads) and instance count, so a genuinely
    // stale/duplicate/degenerate plate entry is visible directly rather
    // than inferred from a raycast miss.
    void debugDumpPlatePositions() const
    {
        printf("[MultiPlateSceneLayout] %zu plate(s) in layout:\n", m_plates.size());
        for (auto& p : m_plates)
        {
            printf("  plate=%s worldCenter=(%.2f,%.2f) plateRenderCenter=(%.2f,%.2f) instanceRenderCenter=(%.2f,%.2f) "
                "hasPlateModel=%d instanceCount=%zu ghostFactor=%.2f\n",
                p.plateId.c_str(), p.worldCenter.x, p.worldCenter.y,
                p.plateRenderCenter.x, p.plateRenderCenter.y,
                p.instanceRenderCenter.x, p.instanceRenderCenter.y,
                p.plateModel ? 1 : 0, p.parts.size(), p.ghostFactor);

            if (p.plateModel)
            {
                glm::mat4 mm = p.plateStrategy->computeModelMatrix(Transform{}, p.plateRenderCenter);
                glm::vec3 mmPos(mm[3]);
                printf("    modelMatrixPos=(%.2f,%.2f,%.2f)\n", mmPos.x, mmPos.y, mmPos.z);
            }
        }
        printf("  sceneCenter=(%.2f,%.2f,%.2f) sceneRadius=%.2f\n", m_sceneCenter.x, m_sceneCenter.y, m_sceneCenter.z, m_sceneRadius);
    }

    bool isEmpty() const { return m_plates.empty(); }

    // -----------------------------------------------------------------
    // Active-plate highlight -- recolors whichever plate matches
    // plateId so it's visually obvious which one editable_scene is
    // currently showing (and which one double-clicking a DIFFERENT
    // plate will replace it with). Called every frame from
    // BuildPlateViews::update(), pulling the id fresh from
    // EditableSceneLayout::getActivePlate() each time rather than being
    // pushed from every place that changes the active plate -- a no-op
    // most frames (see the early-out below), and it means there's no
    // call site that can forget to sync it and drift out of sync with
    // what's actually showing, the same class of bug as the camera/ghost
    // desync fixed earlier.
    // -----------------------------------------------------------------
    // Tints the parts whose instance ids are in `ids`. Cheap to call every
    // frame: does nothing unless the selection has changed.
    void setSelectedInstances(const std::unordered_set<std::string>& ids)
    {
        if (ids == m_selectedIds) return;
        m_selectedIds = ids;

        for (auto& p : m_plates)
            for (auto& part : p.parts)
            {
                const bool selected = part.isIn(ids);
                part.model->animateColorTo(selected ? kSelectedPartColor : part.color, 0.15f, selected);
            }
    }

    // -----------------------------------------------------------------
    // Dragging parts. A part goes over to another plate as soon as the box
    // around it enters that plate, see updateDragTarget(). Until the drag is
    // finished only the red glass box shows that.
    // -----------------------------------------------------------------

    // Around all these parts together, without the drag offset. Empty if none
    // is shown. In coordinates of the plate that has `plateOrigin`, although
    // the parts can be on several plates.
    std::optional<domain::v1::BoundingBox> boundsOf(const std::unordered_set<std::string>& ids,
        glm::vec2& plateOrigin) const
    {
        std::optional<domain::v1::BoundingBox> all;
        for (auto& p : m_plates)
        {
            const auto bounds = p.parts.boundsOf(ids);
            if (!bounds) continue;
            if (!all)
            {
                all = bounds;
                plateOrigin = p.instanceRenderCenter;
                continue;
            }
            const auto box = domain::v1::movedBy(*bounds, offsetBetween(p.instanceRenderCenter, plateOrigin));
            all->min = glm::min(all->min, box.min);
            all->max = glm::max(all->max, box.max);
        }
        return all;
    }

    void setDragOffset(const std::unordered_set<std::string>& ids, glm::vec2 offset)
    {
        for (auto& p : m_plates)
        {
            // An object with components is drawn in pieces, but changes plate as a whole.
            for (const auto& [id, box] : dragBoxes(p, ids))
                if (!m_dragTargets.count(id)) m_dragTargets[id] = { p.plateId, platesUnder(p, box) };

            p.parts.setDragOffset(ids, offset);
            for (const auto& [id, box] : dragBoxes(p, ids))
                if (domain::v1::splitComponentId(id).second < 0) updateDragTarget(p, id, box);
        }
    }

    // Where the dragged parts would go in the workspace if the drag ended now.
    // Empty if nothing is being dragged.
    std::vector<ports::PartMove> dragMoves() const
    {
        if (m_dragTargets.empty()) return {};

        std::unordered_set<std::string> ids;
        for (const auto& [id, target] : m_dragTargets) ids.insert(id);

        std::vector<ports::PartMove> moves;
        for (auto& p : m_plates)
            for (const auto& part : p.parts.currentPositions(ids))
            {
                const auto target = m_dragTargets.find(part.id);
                if (target == m_dragTargets.end()) continue;
                const auto* plate = findPlate(target->second.plateId);
                if (!plate) continue;   // hidden or removed during the drag
                moves.push_back({ part.id, plate->plateId, part.position
                    + offsetBetween(p.instanceRenderCenter, plate->instanceRenderCenter) });
            }
        return moves;
    }

    // Returns the moves for the workspace. The parts stay where they are drawn
    // until the layout is created again.
    std::vector<ports::PartMove> finishDrag()
    {
        auto moves = dragMoves();
        m_dragTargets.clear();
        return moves;
    }

    void cancelDrag()
    {
        m_dragTargets.clear();
        for (auto& p : m_plates) p.parts.setDragOffset({}, glm::vec2(0.0f));
    }

    void setActivePlateId(const std::string& plateId)
    {
        if (plateId == m_activePlateId) return;
        m_activePlateId = plateId;
        applyActivePlateHighlight(0.3f);
    }

    // -----------------------------------------------------------------
    // Ghost fade -- fades plates/models in this view in or out. Used by
    // BuildPlateViews to animate this scene while handing off to/from
    // editable_scene -- see beginSwitchToEditable()/beginSwitchToMultiPlate()
    // there.
    // -----------------------------------------------------------------

    // Fades every plate toward `target` uniformly (1 = opaque, 0 =
    // invisible). Used returning to the overview, where there's no
    // single plate that should stay put -- every plate is arriving
    // together.
    void animateGhostAllTo(float target, float durationSeconds)
    {
        for (auto& p : m_plates) p.ghostFrom = p.ghostFactor;
        for (auto& p : m_plates) p.ghostTo = target;
        m_ghostTransition->start(durationSeconds);
        m_ghostAnimating = true;
    }

    // Fades every plate toward invisible EXCEPT keepPlateId, which stays
    // fully opaque. Used zooming from the overview into one specific
    // plate: that plate is where the camera is headed and where
    // editable_scene will pick up immediately after, so it shouldn't
    // disappear along with everything around it -- only the plates
    // being left behind fade out.
    void animateGhostOutExcept(const std::string& keepPlateId, float durationSeconds)
    {
        for (auto& p : m_plates)
        {
            p.ghostFrom = p.ghostFactor;
            p.ghostTo = (p.plateId == keepPlateId) ? 1.0f : 0.0f;
        }
        m_ghostTransition->start(durationSeconds);
        m_ghostAnimating = true;
    }

    // Sets every plate's ghost factor immediately, with no easing,
    // EXCEPT keepPlateId which is forced fully opaque -- used right
    // before this scene becomes the active renderer again, so every
    // OTHER plate fades back in from nothing while keepPlateId (usually
    // whichever plate editable_scene was just showing) is already
    // visible with no fade needed, since it was on screen a moment ago.
    // Pass an empty keepPlateId for the plain "every plate starts
    // invisible" case.
    void setImmediateGhostExcept(const std::string& keepPlateId, float othersGhost)
    {
        for (auto& p : m_plates)
        {
            float g = (p.plateId == keepPlateId) ? 1.0f : othersGhost;
            p.ghostFrom = p.ghostTo = p.ghostFactor = g;
        }
        m_ghostAnimating = false;
        applyGhostFactors();
    }

    bool isGhostAnimating() const { return m_ghostAnimating; }

    // World-space center to point the camera at for a plate by id -- used
    // to keep the shared ViewportController camera pointed at the right
    // spot while this view and editable_scene hand off to each other,
    // since the same plate sits at a different world position in each
    // (this view's grid cell vs editable_scene's world origin).
    //
    // Deliberately worldCenter, NOT plateRenderCenter. plateRenderCenter
    // is worldCenter + plateOffset, and plateOffset exists specifically
    // to CANCEL OUT the plate mesh's own local-space asymmetry (its
    // bounds aren't centered on its own local origin) -- axisFixMatrix()
    // maps local(x,y,z) -> world(x,z,-y) (domain/AxisConvention.h), so
    // working through that mapping, the mesh's local bounds-center ends
    // up landing EXACTLY at world (worldCenter.x, *, worldCenter.y) once
    // rendered, regardless of the plateOffset shift baked into the
    // transform's input. plateRenderCenter is an intermediate parameter
    // fed into that transform, not where the plate is; a previous pass
    // aimed the camera at plateRenderCenter instead and made the
    // overview framing worse, not better -- see
    // BuildPlateViews::switchToEditable()/switchToMultiPlate().
    bool tryGetPlateWorldCenter(const std::string& plateId, glm::vec2& outCenter) const
    {
        for (auto& p : m_plates)
        {
            if (p.plateId != plateId) continue;
            outCenter = p.worldCenter;
            return true;
        }
        return false;
    }

    // -----------------------------------------------------------------
    // Minimap support -- a lightweight, render-state-free snapshot of
    // where every plate sits in the grid, for the overview minimap
    // overlay (see renderMultiPlateMinimap()).
    // Deliberately just id+worldCenter rather than handing out
    // PlateEntry itself: the minimap has no business touching
    // plateModel/parts/ghost state, only the same worldCenter
    // used for layout/camera framing elsewhere in this class.
    // -----------------------------------------------------------------
    struct PlateMapEntry
    {
        std::string plateId;
        glm::vec2 worldCenter{ 0.0f };
    };

    std::vector<PlateMapEntry> plateMapEntries() const
    {
        std::vector<PlateMapEntry> out;
        out.reserve(m_plates.size());
        for (auto& p : m_plates) out.push_back({ p.plateId, p.worldCenter });
        return out;
    }

    // Grid cell size along world X and Z -- a plate's minimap footprint is a
    // rectangle of this size centered on its worldCenter, same convention
    // rebuildSceneExtents() uses to derive m_sceneMinXZ/m_sceneMaxXZ.
    glm::vec2 itemSize() const { return m_itemSize; }

    // Already-computed bounds of the whole grid (all plates' worldCenter
    // +/- itemSize/2) -- see rebuildSceneExtents(). Reused as-is so the
    // minimap's world-to-screen mapping matches this layout exactly
    // rather than recomputing a slightly different bounding box.
    glm::vec2 sceneMinXZ() const { return m_sceneMinXZ; }
    glm::vec2 sceneMaxXZ() const { return m_sceneMaxXZ; }

    // True while any plate is short of fully opaque -- used to decide
    // whether GL_BLEND needs to be enabled this frame, independent of
    // whether a transition is actively in flight (covers the one frame
    // a transition finishes on, and any plate left mid-fade).
    bool anyPlateGhosted() const
    {
        for (auto& p : m_plates) if (p.ghostFactor < 0.999f) return true;
        return false;
    }

    // Camera state that frames every plate in the grid -- used by the
    // view toggle to zoom out when switching into this view.
    //
    // fovYRadians/aspect MUST be the actual current viewport's values,
    // not guesses -- distance is solved by fitting the scene's REAL
    // oriented footprint (all 4 corners of its XZ bounding box,
    // projected onto this camera's own right/up axes) into the frustum,
    // not from a single circular "radius" the way this used to work.
    // That collapsed a wide-but-shallow layout (many plates in one row)
    // into one number dominated by the wide axis, which either doesn't
    // fit the short axis or -- what actually happened -- backs the
    // camera off far more than either axis needed, since the previous
    // formula (radius/sin(fovY/2)) implicitly assumed a roughly
    // circular/square footprint filling the narrower of the two FOV
    // directions. right/up here are computed directly from yaw/pitch
    // (not via buildCameraContext(), which also needs camPos -- circular,
    // since camPos is exactly what distance determines).
    CameraState computeOverviewCamera(float fovYRadians, float aspect, PlatePlinths& plinths) const
    {
        CameraState s;
        s.yaw = m_defaultYaw;
        s.pitch = m_defaultPitch;
        s.target = m_sceneCenter;

        float fitDistance = distanceToFitGroundRect(m_sceneMinXZ, m_sceneMaxXZ, s, fovYRadians, aspect);
        for (auto& p : m_plates)
        {
            if (!p.plateModel) continue;
            const auto plinth = plinths.frontCorners(plinthPlate(p));
            fitDistance = (std::max)(fitDistance, distanceToFit(plinth, s, fovYRadians, aspect));
        }

        // Only a floor here, no ceiling. A hard upper clamp (previously
        // 3000.0f) silently overrides the fit computation above once a
        // grid's true required distance exceeds it -- fine for the
        // handful of plates this was tuned against, but for larger grids
        // (e.g. 30 plates) it stops the camera backing off far enough and
        // the outer rows/columns get cropped by the frustum edges. The
        // floor still matters: a 1-plate (or otherwise tiny) scene can
        // compute a near-zero fitDistance, which would put the camera
        // uncomfortably close.
        s.distance = (std::max)(fitDistance, 400.0f);

        // CameraState::farPlane defaults to a fixed 2000.0f (see
        // I3DViewportGLRender.h), sized for the single-plate editable
        // view, not a many-plate grid. Once s.distance above pushes the
        // camera out past that, the far corners of the grid -- while
        // correctly inside the frustum's screen-space bounds -- fall
        // beyond the GL far clip plane and get culled, which looks
        // exactly like the same "cropped edges" symptom the distance fix
        // above addressed, just from depth clipping instead of framing.
        // distance + the scene's own diagonal comfortably covers every
        // corner regardless of yaw/pitch, +25% margin to match
        // fitDistance's own margin above.
        float sceneDiagonal = glm::length(m_sceneMaxXZ - m_sceneMinXZ);
        s.farPlane = (s.distance + sceneDiagonal) * 1.25f;
        return s;
    }

private:
    struct DragTarget
    {
        std::string plateId;                      // the plate the part belongs to now
        std::unordered_set<std::string> under;    // the plates that were under the part last time
    };

    const PlateEntry* findPlate(const std::string& plateId) const
    {
        for (auto& p : m_plates)
            if (p.plateId == plateId) return &p;
        return nullptr;
    }

    // What to add to a position on one plate to get the same place in
    // coordinates of another. Plate Y runs against world Z.
    static glm::vec2 offsetBetween(glm::vec2 fromOrigin, glm::vec2 toOrigin)
    {
        return glm::vec2(fromOrigin.x - toOrigin.x, toOrigin.y - fromOrigin.y);
    }

    // `box` is in coordinates of plate `from`.
    static float areaOver(const PlateEntry& plate, const PlateEntry& from, const domain::v1::BoundingBox& box)
    {
        return domain::v1::areaOverPlate(
            domain::v1::movedBy(box, offsetBetween(from.instanceRenderCenter, plate.instanceRenderCenter)),
            glm::vec2(plate.plateMeshBounds.size()));
    }

    std::unordered_set<std::string> platesUnder(const PlateEntry& from, const domain::v1::BoundingBox& box) const
    {
        std::unordered_set<std::string> under;
        for (auto& p : m_plates)
            if (areaOver(p, from, box) > 0.0f) under.insert(p.plateId);
        return under;
    }

    // The box around each thing that is being dragged, where it is drawn now.
    static std::unordered_map<std::string, domain::v1::BoundingBox> dragBoxes(const PlateEntry& plate,
        const std::unordered_set<std::string>& ids)
    {
        std::unordered_map<std::string, domain::v1::BoundingBox> boxes;
        for (auto& part : plate.parts)
        {
            const auto* owner = part.ownerIn(ids);
            if (!owner) continue;
            const auto current = part.currentBounds();
            auto& box = boxes.try_emplace(owner->id, current).first->second;
            box.min = glm::min(box.min, current.min);
            box.max = glm::max(box.max, current.max);
        }
        return boxes;
    }

    // A part changes plate when it enters another one, or when it leaves its own
    // while it is still over another. Not just because it is over another one:
    // a big part can be over two plates at once, and would keep changing.
    // Not for components, which stay with their object.
    void updateDragTarget(const PlateEntry& from, const std::string& id, const domain::v1::BoundingBox& box)
    {
        DragTarget& target = m_dragTargets[id];
        auto under = platesUnder(from, box);
        const bool leftOwnPlate = !under.count(target.plateId);

        float largest = 0.0f;
        std::string next = target.plateId;
        for (auto& p : m_plates)
        {
            if (p.plateId == target.plateId || !under.count(p.plateId)) continue;
            if (!leftOwnPlate && target.under.count(p.plateId)) continue;   // not new
            const float area = areaOver(p, from, box);
            if (area <= largest) continue;
            largest = area;
            next = p.plateId;
        }
        target.plateId = next;
        target.under = std::move(under);
    }

    // Counts a dragged part for the plate it would go to.
    bool selectedPartsOnPlate(const PlateEntry& plate) const
    {
        const glm::vec2 size(plate.plateMeshBounds.size());
        if (m_dragTargets.empty()) return plate.parts.allOnPlate(m_selectedIds, size);

        for (auto& p : m_plates)
            for (auto& part : p.parts)
            {
                const auto* owner = part.ownerIn(m_selectedIds);
                if (!owner) continue;
                const auto target = m_dragTargets.find(owner->id);
                const std::string& plateId = target != m_dragTargets.end() ? target->second.plateId : p.plateId;
                if (plateId != plate.plateId) continue;

                const glm::vec2 offset = offsetBetween(p.instanceRenderCenter, plate.instanceRenderCenter);
                if (!domain::v1::isOnPlate(domain::v1::movedBy(part.currentBounds(), offset), size)) return false;
            }
        return true;
    }

    static PlatePlinths::Plate plinthPlate(const PlateEntry& p)
    {
        const glm::vec3 size = p.plateMeshBounds.size();
        return { p.name, p.worldCenter, glm::vec3(size.x, size.z, size.y), p.plateModel->currentColor(), p.ghostFactor };
    }

    void applyGhostFactors()
    {
        for (auto& p : m_plates)
        {
            if (p.plateModel) p.plateModel->setGhostFactor(p.ghostFactor);
            for (auto& part : p.parts) part.model->setGhostFactor(p.ghostFactor);
        }
    }

    void applyActivePlateHighlight(float durationSeconds)
    {
        for (auto& p : m_plates)
        {
            if (!p.plateModel) continue;
            glm::vec3 color = (p.plateId == m_activePlateId) ? kActivePlateColor : kDefaultPlateColor;
            if (durationSeconds > 0.0f) p.plateModel->animateColorTo(color, durationSeconds);
            else p.plateModel->setImmediateColor(color);
        }
    }

    void rebuildSceneExtents(float totalWidth, float totalHeight)
    {
        if (m_plates.empty())
        {
            m_sceneCenter = glm::vec3(0.0f);
            m_sceneRadius = 200.0f;
            m_sceneMinXZ = glm::vec2(-200.0f);
            m_sceneMaxXZ = glm::vec2(200.0f);
            return;
        }

        glm::vec2 minXZ(FLT_MAX), maxXZ(-FLT_MAX);
        for (auto& p : m_plates)
        {
            // worldCenter, NOT plateRenderCenter -- see
            // tryGetPlateWorldCenter() above: the plate mesh's own local
            // asymmetry is specifically cancelled out by plateOffset, so
            // it geometrically ends up centered at worldCenter once
            // rendered, not at plateRenderCenter (an intermediate
            // transform input).
            minXZ = glm::min(minXZ, p.worldCenter - m_itemSize * 0.5f);
            maxXZ = glm::max(maxXZ, p.worldCenter + m_itemSize * 0.5f);
        }

        glm::vec2 center2 = (minXZ + maxXZ) * 0.5f;
        m_sceneCenter = glm::vec3(center2.x, 0.0f, center2.y);
        m_sceneRadius = glm::length(maxXZ - minXZ) * 0.5f;
        m_sceneMinXZ = minXZ;
        m_sceneMaxXZ = maxXZ;
    }

    // Picks the cols x rows grid closest to the target aspect ratio for
    // nItems cells. Reimplementation of the (dead-code) slicer::SceneLayout
    // ::bestGrid() -- same algorithm, kept self-contained here rather than
    // pulling in BuildPlateRenderer.h.
    static void bestGrid(int nItems, int aspectW, int aspectH, int& bestCols, int& bestRows)
    {
        double targetRatio = static_cast<double>(aspectW) / aspectH;
        double bestDiff = (std::numeric_limits<double>::max)();

        bestCols = 1;
        bestRows = nItems;

        for (int cols = 1; cols <= nItems; ++cols)
        {
            int rows = static_cast<int>(std::ceil(static_cast<double>(nItems) / cols));
            double ratio = static_cast<double>(cols) / rows;
            double diff = std::fabs(ratio - targetRatio);

            if (diff < bestDiff)
            {
                bestDiff = diff;
                bestCols = cols;
                bestRows = rows;
            }
        }
    }

    std::vector<PlateEntry> m_plates;
    ComponentSource m_componentSource;
    std::unordered_map<std::string, DragTarget> m_dragTargets;   // by the id of an object or component, empty if nothing is being dragged
    AxisArrows m_axisArrows;   // the same arrows are drawn on every plate

    glm::vec3 m_sceneCenter{ 0.0f };
    float m_sceneRadius = 200.0f;
    glm::vec2 m_sceneMinXZ{ -200.0f }, m_sceneMaxXZ{ 200.0f };

    // When there is no plate mesh to measure.
    static inline const glm::vec2 kDefaultItemSize{ 350.0f };
    glm::vec2 m_itemSize = kDefaultItemSize;
    static constexpr float m_padding = 100.0f;
    static_assert(m_padding > PlatePlinths::kMinPlateGap, "the plinths of two plates would touch");
    // More room between rows, so that a plate does not hide the plinth behind it.
    static constexpr float m_rowPadding = 200.0f;
    float m_buildHeight = ports::k_defaultBuildHeight;
    bool m_buildVolumeShown = false;

    // Matches I3DViewportGLRender's own default*() conventions (radians) --
    // NOT the raw-degrees-into-a-radians-field bug in the old dead
    // slicer::SceneLayout::m_defaultPitch (45.0f used unconverted as
    // radians there, which is nonsense -- don't copy that).
    float m_defaultYaw = 0.0f;
    float m_defaultPitch = glm::radians(45.0f);

    bool m_ghostAnimating = false;
    std::unique_ptr<core::IEasedTransition> m_ghostTransition = std::make_unique<core::CubicEasedTransition>();

    std::string m_activePlateId;
    // Same near-white "silver" read as EditableSceneLayout's plate for
    // the default; a distinct blue accent for whichever one is active,
    // set via setActivePlateId(). inline (not constexpr) since GLM's
    // vec3 constructors aren't reliably constexpr-usable across the
    // versions this project might be pinned to.
    static inline const glm::vec3 kSelectedPartColor{ 1.0f, 0.6f, 0.15f };
    std::unordered_set<std::string> m_selectedIds;

    static inline const glm::vec3 kDefaultPlateColor = k_plateColor;
    static inline const glm::vec3 kActivePlateColor{ 0.35f, 0.60f, 0.95f };

    // One-shot flag for debugLogNextRaycast() -- mutable since raycast()
    // itself is logically const (it only queries, it just also needs to
    // consume this flag when set).
    mutable bool m_debugLogNextRaycast = false;

    std::shared_ptr<IModelRenderStrategy> m_standardStrategy = std::make_shared<StandardModelRenderStrategy>();
};