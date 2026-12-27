#pragma once

#include "rootstock/core/ServiceRegistry.h"
#include "ports/ISliceService.h"

#include <string>

class SliceService final : public ports::ISliceService
{
public:
    explicit SliceService(const core::ServiceRegistry& services) : m_services(services) {}

    std::string whyNot(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) const override;
    std::string start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId) override;
    std::string start(const domain::v1::WorkspaceStore& store, const std::string& buildPlateId,
        ports::SliceCallback onResult) override;

private:
    // The engine is looked up on every use, because its plugin can load later.
    const core::ServiceRegistry& m_services;
};
