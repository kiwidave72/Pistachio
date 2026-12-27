#pragma once

#include "domain/ModelCache.h"
#include "ports/IExternalSlicer.h"
#include "rootstock/core/IConfigPort.h"

// Slices with PrusaSlicer 3.0. Its own presets decide every setting,
// except the overrides in PrusaSettings.cpp. See "The
// Prusa adapter" in docs/Pistachio-Profiles.md.
class PrusaSlicer final : public ports::IExternalSlicer
{
public:
    PrusaSlicer(domain::v1::ModelCache& cache, ports::IConfigPort& config) : m_cache(cache), m_config(config) {}

    std::string name() const override { return "PrusaSlicer"; }
    ports::ExternalSliceResult slice(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        const std::string& gcodeFile, ports::ExternalSettings settings) override;

private:
    domain::v1::ModelCache& m_cache;
    ports::IConfigPort& m_config;
};
