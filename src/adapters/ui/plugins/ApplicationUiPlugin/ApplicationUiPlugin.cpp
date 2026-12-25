#include "adapters/ui/plugins/UiModuleApi.h"

#include <cstdio>

// -----------------------------------------------------------------------
// ApplicationUiPlugin (pistachio_application_ui)
//
// The UI for what ApplicationPlugin provides: 3D views, panels, menus and
// the splash screen. ImGui and OpenGL are allowed here. Business logic
// belongs in ApplicationPlugin, reached through the service registry.
//
// It draws nothing yet. The UI moves here from SlicerCorePlugin, see
// "Splitting SlicerCorePlugin" in docs/Pistachio-Core.md.
// -----------------------------------------------------------------------

class ApplicationUiPlugin final : public IUiModule
{
public:
    void onLoad(UiHostServices&, domain::DataContext&) override
    {
        printf("[ApplicationUi] onLoad\n");
    }

    void onUnload(UiHostServices&, domain::DataContext&) override
    {
        printf("[ApplicationUi] onUnload\n");
    }

    void render(UiHostServices&, domain::DataContext&) override
    {
    }
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IUiModule* pistachio_create_ui_module()
{
    return new ApplicationUiPlugin();
}

void pistachio_destroy_ui_module(IUiModule* m) { delete m; }

static const UiPluginManifestV1 g_manifest = {
    sizeof(UiPluginManifestV1), 1,
    "pistachio.application_ui", "Pistachio Application UI", "0.1.0", "Application"
};

const UiPluginManifestV1* pistachio_get_ui_manifest() { return &g_manifest; }
