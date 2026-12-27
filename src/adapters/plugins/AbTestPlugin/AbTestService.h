#pragma once

#include "ports/IAbTestService.h"
#include "rootstock/core/IApplication.h"

class AbTestService final : public ports::IAbTestService
{
public:
    explicit AbTestService(core::IApplication& app) : m_app(app) {}

    std::string start(const domain::v1::WorkspaceStore& store, const ports::AbTestRequest& request) override;
    bool running() const override { return m_running; }
    std::shared_ptr<const ports::AbTestResult> latest() const override { return m_latest; }

private:
    struct Run;

    // Everything after Pistachio's own engine is done.
    void sliceWithOtherAndCompare(const std::shared_ptr<Run>& run);
    void finish(const std::shared_ptr<Run>& run);

    // Services are looked up on every use, because their plugins can load later.
    core::IApplication& m_app;

    // Only used on the UI thread.
    bool m_running = false;
    std::shared_ptr<const ports::AbTestResult> m_latest;
};
