#pragma once

#include "rootstock/core/IConfigPort.h"

#include <string>

// The setting with the one folder that parts came from, before there was a list
// of repositories and folders. RepositoryService moves it to that list once.
// The value stays in the config, because older workspaces have paths with it.
class FormerStlFolder
{
public:
    explicit FormerStlFolder(ports::IConfigPort& config) : m_config(config) {}

    // As it was typed, UTF-8. It can be relative to the folder of the app.
    std::string folder() const;
    bool isMoved() const;
    void setMoved();

private:
    ports::IConfigPort& m_config;
};
