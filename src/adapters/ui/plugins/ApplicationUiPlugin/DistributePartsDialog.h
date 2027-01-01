#pragma once

#include <functional>
#include <string>
#include <vector>

// Asks how to spread several dropped models over the build plates. Modal, see
// ModalPanel. Only asks: WorkspaceActions::distributeParts() does the work.
class DistributePartsDialog
{
public:
    struct Choice
    {
        // One plate for each folder, instead of wherever there is room.
        bool platePerFolder = false;
        // Put them in a new workspace, which replaces the open one.
        bool newWorkspace = false;
    };

    // Starts with the default choice every time.
    void open(std::vector<std::string> stlPaths);
    bool isOpen() const { return m_open; }

    // onAccept runs after the dialog has closed. Not called on Cancel.
    void render(const std::function<void(const std::vector<std::string>& stlPaths, const Choice&)>& onAccept);

private:
    bool m_open = false;
    std::vector<std::string> m_paths;
    size_t m_folderCount = 0;
    Choice m_choice;
};
