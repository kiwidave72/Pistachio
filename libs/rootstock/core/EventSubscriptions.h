#pragma once

// -----------------------------------------------------------------------
// EventSubscriptions.h
//
// Holds a plugin's event subscriptions so they can all be removed at once.
//
// Every plugin that subscribes must call clear() in onUnload(). The event
// bus outlives the plugins, and a handler is code inside the plugin's DLL.
// A handler left behind crashes the app when the event fires, or when the
// bus is destroyed at exit.
// -----------------------------------------------------------------------

#include "rootstock/core/IEventBus.h"

#include <string>
#include <utility>
#include <vector>

namespace ports {

    class EventSubscriptions
    {
    public:
        EventSubscriptions() = default;
        ~EventSubscriptions() { clear(); }

        EventSubscriptions(const EventSubscriptions&) = delete;
        EventSubscriptions& operator=(const EventSubscriptions&) = delete;

        void add(IEventBus& bus, const std::string& eventKey, EventHandler handler)
        {
            const SubscriptionId id = bus.subscribe(eventKey, std::move(handler));
            m_entries.push_back({ &bus, eventKey, id });
        }

        void clear()
        {
            for (const auto& entry : m_entries)
                entry.bus->unsubscribe(entry.eventKey, entry.id);
            m_entries.clear();
        }

    private:
        struct Entry
        {
            IEventBus* bus;
            std::string eventKey;
            SubscriptionId id;
        };

        std::vector<Entry> m_entries;
    };

} // namespace ports
