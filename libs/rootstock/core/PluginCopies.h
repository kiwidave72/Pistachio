#pragma once

#include <filesystem>

// Plugins run from a copy in pluginsDir/_loaded, so that a build can replace the
// original while the program is open. Every start makes new copies.
//
// Deletes the old ones, but keeps the newest copy of each plugin and everything
// that belongs to a program that is still running. Copies of a plugin that is
// no longer in pluginsDir all go. Call it after the plugins are unloaded.
void removeOldPluginCopies(const std::filesystem::path& pluginsDir);
