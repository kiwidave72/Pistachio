#include "adapters/plugins/ApplicationPlugin/SliceService.h"

#include "domain/MeshParts.h"
#include "ports/ISlicingEngine.h"
#include "ports/ProjectProfiles.h"

#include <algorithm>
#include <utility>

std::string SliceService::whyNot(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) const
{
    const auto* cache = m_services.resolve<domain::v1::ModelCache>();
    const auto showsSomething = [&](const auto& part)
        {
            if (!part || !part->visible) return false;
            const auto model = cache && !part->hiddenParts.empty() ? cache->getModel(part->modelHash) : nullptr;
            return !model || !model->mesh || !domain::v1::visibleRanges(*model->mesh, part->hiddenParts).empty();
        };

    std::string reason = "Nothing to slice, because the build plate does not exist";
    store.read([&](const domain::v1::Workspace& ws)
        {
            for (const auto* project : ws.projects)
            {
                if (!project) continue;
                for (const auto* plate : project->buildPlates)
                {
                    if (!plate || plate->Id != buildPlateId) continue;

                    const auto& parts = plate->modelInstances;
                    if (!plate->visible)
                        reason = "Nothing to slice, because " + plate->name + " is hidden";
                    else if (parts.empty())
                        reason = "Nothing to slice, because " + plate->name + " has no parts";
                    else if (std::none_of(parts.begin(), parts.end(), showsSomething))
                        reason = "Nothing to slice, because every part on " + plate->name + " is hidden";
                    else
                        reason.clear();
                    return;
                }
            }
        });

    if (const auto* config = m_services.resolve<ports::IConfigPort>(); reason.empty() && config)
    {
        const auto missing = ports::missingProfiles(*config, ports::profileOfPlate(store, buildPlateId));
        if (!missing.empty())
            reason = "Can't slice, because the project uses the profile \"" + missing.front()
                + "\", which is not in the settings. Pick another one for the project or its toolhead";
    }
    if (reason.empty() && !m_services.isRegistered<ports::ISlicingEngine>())
        reason = "Can't slice, because no slicing plugin is loaded";
    return reason;
}

std::string SliceService::start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId)
{
    std::string reason = whyNot(store, buildPlateId);
    if (reason.empty()) m_services.resolve<ports::ISlicingEngine>()->start(store, buildPlateId);
    return reason;
}

std::string SliceService::start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
    ports::SliceCallback onResult)
{
    std::string reason = whyNot(store, buildPlateId);
    if (reason.empty()) m_services.resolve<ports::ISlicingEngine>()->start(store, buildPlateId, std::move(onResult));
    return reason;
}
