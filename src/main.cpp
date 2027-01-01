#include <iostream>
#include <memory>
#include <filesystem>

#include "core/Application.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <combaseapi.h>
#endif


#include "rootstock/ui/DesktopUi.h"


#include "adapters/loaders/StlMeshLoader.h"
#ifdef USE_OPENCASCADE
#include "adapters/loaders/StepFileLoader.h"
#endif
#include "adapters/exporters/ObjExporter.h"
#include "adapters/exporters/StlExporter.h"


// Default renderer for the 3D viewport.
// OCCT is still available, but this OpenGL renderer guarantees we see a 3D scene
// even when OCCT isn't wired up yet.
#include "adapters/rendering/GlCubeViewRenderer.h"
#ifdef USE_OPENCASCADE
#include "adapters/rendering/OcctRenderer.h"
#endif
#include "adapters/persistence/JsonSketchDocumentAdapter.h"
#include "adapters/solvers/BasicConstraintSolver.h"

#include "adapters/slicers/planarSlicer.h"

#include "../PistachioIcon.embed"

int main(int argc, char** argv)
{
#ifdef _WIN32
    // Required before any COM usage, including the native IFileOpenDialog
    // used by core::showOpenFileDialog(). STA (COINIT_APARTMENTTHREADED) is
    // required for that API specifically. This must live on the UI thread
    // for the app's lifetime, so it's done once here rather than per-call.
    // Without this, CoCreateInstance(CLSID_FileOpenDialog, ...) fails with
    // CO_E_NOTINITIALIZED (0x800401F0) regardless of which thread calls it.
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool comInitializedHere = SUCCEEDED(comHr);
    if (comHr == RPC_E_CHANGED_MODE) {
        std::cerr << "[main] Main thread COM already initialized as MTA; "
            "native file dialogs will be unavailable.\n";
    }
#endif

    try {
        std::cout << "===========================================\n";
        std::cout << "          Pistachio CAD Converter\n";
        std::cout << "     Hexagonal Architecture Demo\n";
        std::cout << "===========================================\n\n";

        std::cout << "CWD: " << std::filesystem::current_path().string() << std::endl;

        auto app = std::make_unique<core::Application>();

        std::cout << "Configuring adapters...\n";

        // The window and the UI plugins
        adapters::WindowOptions window;
        window.windowTitle = "Pistachio - CAD Converter";
        window.title = "Pistachio";
        window.logoPng = g_PistachioIcon;
        window.logoPngSize = sizeof(g_PistachioIcon);

        app->setUIAdapter(std::make_unique<adapters::DesktopUi>(*app, window, std::vector<std::string>{
            "pistachio_ui.dll",      // old single plugin, replaced by the others
            "pistachio_ui_stub.dll", // only for testing the loader
        }));

        // Renderer / IO / Solver
        // For now we default to a lightweight OpenGL demo renderer so the 3D viewport
        // always shows a scene (grid + cube) even before OCCT is fully wired up.
       // app->setRenderer(std::make_unique<adapters::GlCubeViewRenderer>());
        //app->setRenderer(std::make_unique<adapters::OcctRenderer>());

#ifdef USE_OPENCASCADE
        app->addFileLoader(std::make_unique<adapters::StepFileLoader>());
#endif
        app->addFileLoader(std::make_unique<adapters::StlMeshLoader>());
        app->addExporter(std::make_unique<adapters::ObjExporter>());
        app->addExporter(std::make_unique<adapters::StlExporter>());
        app->setResolverAdapter(std::make_unique<adapters::solver::BasicConstraintSolver>());

        app->setSlicerAdapter(std::make_unique<adapters::PlanarSlicer>());


        std::cout << "Initializing application...\n";
        if (!app->initialize()) {
            std::cerr << "Failed to initialize application\n";
            return 1;
        }

        std::cout << "Setup application menus...\n";

        std::cout << "Load Sketch Document...\n";
        if (!app->loadSketchDocument("test.pistachio.json")) {
            std::cout << "[WARN] test.pistachio.json not found - creating default sketch document\n";
            app->createDefaultSketchDocument();
        }

        std::cout << "Application started successfully!\n";
        std::cout << "Press ESC or close window to exit\n\n";

        app->runSolver();
        app->run();

        std::cout << "\nShutting down...\n";
        app->shutdown();

        std::cout << "Application closed successfully\n";
#ifdef _WIN32
        if (comInitializedHere) CoUninitialize();
#endif
        return 0;
    }
    catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
#ifdef _WIN32
        if (comInitializedHere) CoUninitialize();
#endif
        return 1;
    }
}