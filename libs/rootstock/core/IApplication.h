#pragma once

// -----------------------------------------------------------------------
// IApplication.h
//
// Narrow interface that plugins depend on instead of the full concrete
// Application class. The only thing a plugin should need from "the app"
// is access to the service registry — everything else (config, task
// runner, event bus, future services) is resolved through it.
//
// Application implements this. UiHostServices::application points at the
// same Application instance, typed through this interface.
// -----------------------------------------------------------------------

namespace core {

    // Published on the main thread when the app closes, before it waits for
    // background work. Whoever started work that can take long should stop it.
    inline constexpr const char* k_closing = "app.closing";

    class ServiceRegistry;

    class IApplication
    {
    public:
        virtual ~IApplication() = default;

        virtual ServiceRegistry& services() = 0;
    };

} // namespace core