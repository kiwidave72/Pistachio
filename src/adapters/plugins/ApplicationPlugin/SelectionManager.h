#pragma once

#include "ports/INavigation.h"

class SelectionManager final : public ports::ISelection
{
public:
    void select(const std::string& instanceId, bool additive) override;
    void toggle(const std::string& instanceId) override;
    void clear() override;
    bool isSelected(const std::string& instanceId) const override;
    const std::unordered_set<std::string>& selectedIds() const override;

private:
    std::unordered_set<std::string> m_selectedIds;
};
