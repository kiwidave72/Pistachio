#pragma once

// -----------------------------------------------------------------------
// Runtime.h
//
// Starts and stops a program that is built from plugins. It owns what every
// such program needs: the settings, the service registry, the event bus, the
// task runner and the service plugins.
//
// A program derives its application class from this one and overrides the
// hooks below to add its own settings and services.
//
//   initialize()  registerSettings(), load the settings file,
//                 registerServices(), service plugins, UI adapter
//   run()         frames, until the window is closed
//   shutdown()    beforeShutdown(), running tasks, UI adapter,
//                 service plugins, save the settings file
//
// The UI adapter is optional. Without one, the program runs without a window.
// -----------------------------------------------------------------------

#include "rootstock/core/ConfigStore.h"
#include "rootstock/core/IApplication.h"
#include "rootstock/core/IEventBus.h"
#include "rootstock/core/ITaskProgressReporter.h"
#include "rootstock/core/IUIPort.h"
#include "rootstock/core/ServiceModuleRegistry.h"
#include "rootstock/core/ServiceRegistry.h"
#include "rootstock/core/TaskRunner.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace core {

    class Runtime : public IApplication
    {
    public:
        // The settings file is looked for in the working directory.
        explicit Runtime(std::string configPath);
        ~Runtime() override;

        Runtime(const Runtime&) = delete;
        Runtime& operator=(const Runtime&) = delete;

        // Both before initialize().
        void setUIAdapter(std::unique_ptr<ports::IUIPort> uiAdapter);
        void attachTaskProgressReporter(std::unique_ptr<ports::ITaskProgressReporter> reporter);

        // Returns false if the program cannot start. getStatus() says why.
        bool initialize();
        void run();
        void shutdown();

        ServiceRegistry& services() override { return m_services; }
        ports::IConfigPort& config() { return m_config; }
        ports::IEventBus& eventBus() { return *m_eventBus; }
        TaskRunner& taskRunner() { return *m_taskRunner; }

        void setMenubarCallback(const std::function<void()>& menubarCallback);
        void setRibbonbarCallback(const std::function<void()>& ribbonbarCallback);

        std::string getStatus() const;
        void updateStatus(const std::string& message);

    protected:
        // Registers the program's settings, before the settings file is loaded.
        virtual void registerSettings() {}

        // Registers the program's own services, before any plugin loads. If it
        // returns false the program does not start, so set the status first.
        virtual bool registerServices() { return true; }

        // Called first at shutdown, while the plugins are still loaded.
        virtual void beforeShutdown() {}

        // Destroys the UI adapter. A program that owns services has to call
        // this in its destructor. After a failed start UI plugins can still be
        // loaded, and they use those services when they unload.
        void releaseUIAdapter();

    private:
        void printSettings() const;

        ConfigStore m_config;
        std::string m_configPath;

        std::unique_ptr<TaskRunner> m_taskRunner;
        std::unique_ptr<ports::IEventBus> m_eventBus;
        ServiceRegistry m_services;

        std::unique_ptr<ports::ITaskProgressReporter> m_taskProgressReporter;
        ServiceModuleRegistry m_servicePlugins;
        std::unique_ptr<ports::IUIPort> m_uiAdapter;

        mutable std::mutex m_statusMutex;
        std::string m_status = "Ready";
    };

} // namespace core
