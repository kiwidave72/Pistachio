#pragma once

#include "adapters/plugins/ComponentResolverPlugin/FeatureStore.h"
#include "ports/IComponentResolver.h"

#include <utility>

namespace ports { class IComponentFeatureReader; }

// See ports::IComponentResolver.
class ComponentResolver final : public ports::IComponentResolver
{
public:
    explicit ComponentResolver(std::function<ports::IComponentFeatureReader*()> reader, FeatureStore store = FeatureStore())
        : m_reader(std::move(reader)), m_store(std::move(store)) {}

    ports::ComponentResolveResult resolve(const std::string& printer, const std::vector<std::string>& files,
        const std::function<bool(const std::string&, double)>& progress) override;

private:
    std::function<ports::IComponentFeatureReader*()> m_reader;   // null without the STEP plugin
    FeatureStore m_store;
};
