#include "rootstock/core/Runtime.h"
#include "rootstock/core/EventBus.h"

#include <iostream>
#include <utility>

namespace core {

    Runtime::Runtime(std::string configPath)
        : m_configPath(std::move(configPath))
        , m_taskRunner(std::make_unique<TaskRunner>())
        , m_eventBus(std::make_unique<adapters::EventBus>())
    {
        m_services.registerService<ports::IConfigPort>(&m_config);
        m_services.registerService<TaskRunner>(m_taskRunner.get());
        m_services.registerService<ports::IEventBus>(m_eventBus.get());
    }

    Runtime::~Runtime() = default;

    void Runtime::setUIAdapter(std::unique_ptr<ports::IUIPort> uiAdapter)
    {
        m_uiAdapter = std::move(uiAdapter);
    }

    void Runtime::releaseUIAdapter()
    {
        m_uiAdapter.reset();
    }

    void Runtime::attachTaskProgressReporter(std::unique_ptr<ports::ITaskProgressReporter> reporter)
    {
        m_taskProgressReporter = std::move(reporter);
        m_services.registerService<ports::ITaskProgressReporter>(m_taskProgressReporter.get());
    }

    bool Runtime::initialize()
    {
        std::cout << "\n=== APPLICATION INITIALIZATION ===" << std::endl;

        registerSettings();
        printSettings();

        // Values only. Plugins register the rest of the settings when they load.
        (void)m_config.loadFromFile(m_configPath);
        std::cout << "=== CONFIGURATION FILE LOADED ===" << std::endl;

        if (!registerServices())
            return false;

        // Before the UI plugins, which use the services of these.
        const int loaded = m_servicePlugins.loadAll(*this);
        std::cout << "[OK] " << loaded << " service plugin(s) loaded" << std::endl;

        // The plugins have registered their files and settings now.
        if (!m_config.createMissingFiles())
            std::cout << "[X] Could not create all settings files" << std::endl;

        if (!m_uiAdapter)
        {
            std::cout << "[OK] No UI adapter, running without a window" << std::endl;
        }
        else if (!m_uiAdapter->initialize())
        {
            updateStatus("Error: Failed to initialize UI");
            std::cout << "[X] UI initialization failed" << std::endl;
            return false;
        }
        else
        {
            std::cout << "[OK] UI initialized" << std::endl;
        }

        updateStatus("Application initialized");
        std::cout << "=================================\n" << std::endl;
        return true;
    }

    void Runtime::run()
    {
        if (!m_uiAdapter) return;

        std::cout << "Starting main loop...\n" << std::endl;

        while (!m_uiAdapter->shouldClose())
        {
            m_uiAdapter->beginFrame();
            m_uiAdapter->render();
            m_uiAdapter->endFrame();
        }
    }

    void Runtime::shutdown()
    {
        // Everything below can wait for background work, with the window still
        // on screen. This shows that the app is closing.
        if (m_uiAdapter) m_uiAdapter->showWaitCursor();

        beforeShutdown();
        m_eventBus->publish(k_closing, "");

        // Tasks are code inside the plugins, so they have to end first.
        m_taskRunner->shutdown();

        if (m_uiAdapter) m_uiAdapter->shutdown();
        m_servicePlugins.unloadAll(*this);

        // Not without a UI: values set by the command line are only for that run.
        if (m_uiAdapter) (void)m_config.save();

        m_servicePlugins.removeOldCopies();

        updateStatus("Application shut down");
    }

    void Runtime::setMenubarCallback(const std::function<void()>& menubarCallback)
    {
        if (m_uiAdapter) m_uiAdapter->setMenubarCallback(menubarCallback);
    }

    void Runtime::setRibbonbarCallback(const std::function<void()>& ribbonbarCallback)
    {
        if (m_uiAdapter) m_uiAdapter->setRibbonbarCallback(ribbonbarCallback);
    }

    std::string Runtime::getStatus() const
    {
        std::lock_guard<std::mutex> lock(m_statusMutex);
        return m_status;
    }

    void Runtime::updateStatus(const std::string& message)
    {
        std::lock_guard<std::mutex> lock(m_statusMutex);
        m_status = message;
    }

    void Runtime::printSettings() const
    {
        std::cout << "=== CONFIGURATION INITIALIZATION ===" << std::endl;

        std::cout << "=== Settings ===" << std::endl;
        for (const auto& s : m_config.listSettings())
            std::cout << s.ns << "->" << s.key << std::endl;

        std::cout << "=== Namespaces ===" << std::endl;
        for (const auto& s : m_config.listNamespaces())
            std::cout << s.ns << "->" << s.parentNs << "->" << s.displayName << std::endl;

        std::cout << "=== CONFIGURATION END ===" << std::endl;
    }

} // namespace core
