#pragma once

#include "ports/IAbTestService.h"
#include "rootstock/core/IApplication.h"

class AbTestService final : public ports::IAbTestService
{
public:
    explicit AbTestService(core::IApplication& app) : m_app(app) {}

    std::string start(const domain::v1::WorkspaceStore& store, const ports::AbTestRequest& request) override;
    std::string startModels(const ports::AbModelsRequest& request) override;
    bool running() const override { return m_running || m_batch; }
    const std::vector<ports::AbModelResult>& models() const override { return m_models; }
    std::shared_ptr<const ports::AbTestResult> latest() const override { return m_latest; }

private:
    struct Run;
    struct Batch;

    std::string startRun(const domain::v1::WorkspaceStore& store, const ports::AbTestRequest& request);

    // Everything after Pistachio's own engine is done.
    void sliceWithOtherAndCompare(const std::shared_ptr<Run>& run);
    void finish(const std::shared_ptr<Run>& run);

    // Goes on until a test is running, or all models are done.
    void startNextModel();
    void finishModel(ports::AbTestResult result);

    // Services are looked up on every use, because their plugins can load later.
    core::IApplication& m_app;

    // Only used on the UI thread.
    bool m_running = false;
    std::shared_ptr<Batch> m_batch;   // while startModels() is at work
    std::vector<ports::AbModelResult> m_models;
    std::shared_ptr<const ports::AbTestResult> m_latest;
};
