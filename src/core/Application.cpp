
#include "core/Application.h"
#include "domain/WorkspaceStore.h"
#include <algorithm>
#include <variant>
#include "adapters/persistence/JsonSketchDocumentAdapter.h"
#include <iostream>
#include <sstream>
#include <cmath>
#include <ctime>

namespace core {

    Application::Application()
        : Runtime("pistachio.config.json"),
        m_isLoading(false),
        m_loadingProgress(0.0f){
    }
    Application::~Application() {
        if (m_loadingThread.joinable()) {
            m_loadingThread.join();
        }
        releaseUIAdapter();
    }

    bool Application::registerServices() {
        m_modelCache = std::make_unique<domain::v1::ModelCache>();
        services().registerService<domain::v1::ModelCache>(m_modelCache.get());

        m_workspaceStore = std::make_unique<domain::v1::WorkspaceStore>(&eventBus());
        services().registerService<domain::v1::WorkspaceStore>(m_workspaceStore.get());

        m_viewportRendererRegistry = std::make_unique<core::ViewportRendererRegistry>();
        services().registerService<ports::IViewportRendererRegistry>(m_viewportRendererRegistry.get());

        m_toolpathStore = std::make_unique<domain::v1::ToolpathStore>(&eventBus());
        services().registerService<domain::v1::ToolpathStore>(m_toolpathStore.get());

        if (m_slicerAdapter && !m_slicerAdapter->initialize(config())) {
            updateStatus("Error: Failed to initialize slicer");
            std::cout << "[X] Slicer initialization failed" << std::endl;
            return false;
        }

        // Creates its own window and GL context, before the UI adapter.
        if (m_renderer && !m_renderer->initialize()) {
            updateStatus("Error: Failed to initialize renderer");
            std::cout << "[X] Renderer initialization failed" << std::endl;
            return false;
        }

        if (m_renderer) {
            std::cout << "[OK] Renderer initialized" << std::endl;
            auto backend = m_renderer->getBackend();
            std::cout << "  Backend: " <<
                (backend == ports::RendererBackend::Occt ? "OCCT" : "OpenGL")
                << std::endl;
        }

        // Ensure there's always a sketch document so the 2D sketch UI has something to show.
        if (!m_sketchDoc) {
            createDefaultSketchDocument();
        }
        return true;
    }

    void Application::beforeShutdown() {
        if (m_loadingThread.joinable()) {
            m_loadingThread.join();
        }

        if (m_renderer) {
            m_renderer->shutdown();
        }
    }

    void Application::setSlicerAdapter(std::unique_ptr<ports::ISlicerPort> slicer) {
        m_slicerAdapter = std::move(slicer);
    }

    void Application::setResolverAdapter(std::unique_ptr<ports::ISketchResolverPort> resolver) {
        m_resolverAdapter = std::move(resolver);
    }

    void Application::setRenderer(std::unique_ptr<ports::IRendererPort> renderer) {
        m_renderer = std::move(renderer);
    }

    void Application::addFileLoader(std::unique_ptr<ports::IFileLoaderPort> loader) {
        m_loaders.push_back(std::move(loader));
    }
 
    void Application::addExporter(std::unique_ptr<ports::IExporterPort> exporter) {
        m_exporters.push_back(std::move(exporter));
    }

    void Application::createDefaultSketchDocument() {
        auto doc = std::make_shared<domain::sketch::Document>();
        doc->id = 1;
        doc->name = "Untitled";

        domain::sketch::Sketch sk;
        sk.id = 1;
        sk.name = "Sketch 1";
        sk.visible = true;

        // A small starter sketch so you can see the 2D viewport immediately.
        // NOTE: In this data model, entities store geometry directly (Vec2), not references to other entities.
        {
            const domain::sketch::EntityId p1Id = sk.nextEntityId++;
            domain::sketch::Point2D p1;
            p1.h.id = p1Id;
            p1.h.name = "P1";
            p1.p = { 100.0, 100.0 };
            sk.entities.addPoint(p1);

            const domain::sketch::EntityId p2Id = sk.nextEntityId++;
            domain::sketch::Point2D p2;
            p2.h.id = p2Id;
            p2.h.name = "P2";
            p2.p = { 250.0, 180.0 };
            sk.entities.addPoint(p2);

            const domain::sketch::EntityId l1Id = sk.nextEntityId++;
            domain::sketch::Line2D ln;
            ln.h.id = l1Id;
            ln.h.name = "L1";
            ln.a = p1.p;
            ln.b = p2.p;
            sk.entities.addLine(ln);

            const domain::sketch::EntityId c1Id = sk.nextEntityId++;
            domain::sketch::Circle2D c;
            c.h.id = c1Id;
            c.h.name = "C1";
            c.center = { 200.0, 140.0 };
            c.radius = 60.0;
            sk.entities.addCircle(c);

            // Add one example constraint (Fix point P1) to exercise the solver path.
            domain::sketch::GeometricConstraint fix;
            fix.meta.id = sk.nextConstraintId++;
            fix.meta.name = "Fix P1";
            fix.meta.enabled = true;
            fix.type = domain::sketch::GeometricConstraintType::Fix;
            fix.refs.push_back(domain::sketch::EntityRef{ p1Id, domain::sketch::EntityAnchor::Point });
            sk.constraints.push_back(std::move(fix));
        }

        doc->sketches.push_back(std::move(sk));
        m_sketchDoc = std::move(doc);

        updateStatus("Created default sketch document");
    }

    bool Application::loadFile(const std::string& filepath) {
        return loadFileAsync(filepath);
    }



    bool Application::loadFileAsync(const std::string& filepath) {
        if (m_isLoading) {
            updateStatus("Error: Already loading a file");
            return false;
        }

        // Join previous thread if it exists
        if (m_loadingThread.joinable()) {
            m_loadingThread.join();
        }

        // Start loading in background thread
        m_loadingThread = std::thread(&Application::loadFileThreaded, this, filepath);

         

        return true;
    }

    void Application::loadFileThreaded(const std::string& filepath) {
        m_isLoading = true;
        m_loadingProgress = 0.0f;

        auto loader = findLoaderForFile(filepath);

        if (!loader) {
            updateStatus("Error: No loader found for file: " + filepath);
            m_isLoading = false;
            return;
        }
             

        try {
            updateStatus("Loading file...");

            // Progress callback
            auto progressCallback = [this](const std::string& message, float progress) {
                m_loadingProgress = progress;
                updateStatus(message);
                };

            auto model = loader->load(filepath, progressCallback);

            if (model && !model->isEmpty()) {
                m_currentModel = model;

                if (m_renderer) {
                    m_renderer->setModel(m_currentModel);
                    m_renderer->fitAll();
                }

                updateStatus("Loaded: " + filepath);
            }
            else {
                updateStatus("Error: Failed to load model");
            }

        }
        catch (const std::exception& e) {
            updateStatus("Error loading file: " + std::string(e.what()));
        }

        m_loadingProgress = 100.0f;
        m_isLoading = false;
    }
    

    bool Application::exportFile(const std::string& filepath, const std::string& format) {
        if (!m_currentModel || m_currentModel->isEmpty()) {
            updateStatus("Error: No model to export");
            return false;
        }

        auto exporter = findExporterForFormat(format);
        if (!exporter) {
            updateStatus("Error: No exporter found for format: " + format);
            return false;
        }

        try {
            if (exporter->exportModel(*m_currentModel, filepath)) {
                updateStatus("Exported: " + filepath);
                return true;
            }
        }
        catch (const std::exception& e) {
            updateStatus("Error exporting file: " + std::string(e.what()));
        }

        return false;
    }

    std::shared_ptr<domain::Model> Application::getCurrentModel() const {
        return m_currentModel;
    }

    ports::IRendererPort* Application::getRenderer() const {
        return m_renderer.get();
    }
    ports::ISlicerPort* Application::getSlicer()  {
        return m_slicerAdapter.get();
    }
    bool Application::isLoading() const {
        return m_isLoading;
    }

    float Application::getLoadingProgress() const {
        return m_loadingProgress;
    }

    ports::IFileLoaderPort* Application::findLoaderForFile(const std::string& filepath) {
        for (auto& loader : m_loaders) {
            if (loader->canLoad(filepath)) {
                return loader.get();
            }
        }
        return nullptr;
    }

    ports::IExporterPort* Application::findExporterForFormat(const std::string& format) {
        for (auto& exporter : m_exporters) {
            if (exporter->getSupportedExtension() == format) {
                return exporter.get();
            }
        }
        return nullptr;
    }
    bool Application::runSolver() {
        std::cout << "\n=== RUNING BASIC RESOLVER ===" << std::endl;

        ports::ResolvedSketch output = m_resolverAdapter->solve(getSketchDocument()->sketches[0]);

        if (output.report.converged) {
            std::cout << "[OK] Sketch Resolved successfully" << std::endl;

            output.sketch.name = "Updated with resolver";

            m_sketchDoc->sketches[0] = output.sketch;
            m_sketchDoc->name = "Updated with resolver";

        }
        else {
            std::cout << "[X] Resolver failed" << std::endl;
        }

        std::cout << "  Iterations: " << output.report.iterations << std::endl;
        return true;
    }

    bool Application::loadSketchDocument(const std::string& filepath)
    {
        std::cout << "\n=== LOADING SKETCH DOCUMENT ===" << std::endl;
        std::cout << "File: " << filepath << std::endl;

        adapters::persistence::JsonSketchDocumentAdapter io;
        auto loaded = io.loadDocument(filepath);

        if (loaded) {
            m_sketchDoc = loaded;
            std::cout << "[OK] Sketch document loaded successfully" << std::endl;
            std::cout << "  Sketches in document: " << m_sketchDoc->sketches.size() << std::endl;

            if (!m_sketchDoc->sketches.empty()) {
                auto& sketch = m_sketchDoc->sketches[0];
                std::cout << "  First sketch entities:" << std::endl;
                std::cout << "    Points: " << sketch.entities.points().size() << std::endl;
                std::cout << "    Lines: " << sketch.entities.lines().size() << std::endl;
                std::cout << "    Circles: " << sketch.entities.circles().size() << std::endl;
                std::cout << "    Arcs: " << sketch.entities.arcs().size() << std::endl;
                std::cout << "    Ellipses: " << sketch.entities.ellipses().size() << std::endl;
                std::cout << "    Curves: " << sketch.entities.curves().size() << std::endl;
            }

            // Ensure per-sketch ID generators are set after loading.
            for (auto& sk : m_sketchDoc->sketches) {
                domain::sketch::EntityId maxEnt = 0;
                for (const auto& p : sk.entities.points())   maxEnt = std::max(maxEnt, p.h.id);
                for (const auto& l : sk.entities.lines())    maxEnt = std::max(maxEnt, l.h.id);
                for (const auto& c : sk.entities.circles())  maxEnt = std::max(maxEnt, c.h.id);
                for (const auto& a : sk.entities.arcs())     maxEnt = std::max(maxEnt, a.h.id);
                for (const auto& e : sk.entities.ellipses()) maxEnt = std::max(maxEnt, e.h.id);
                for (const auto& cu : sk.entities.curves())  maxEnt = std::max(maxEnt, cu.h.id);
                sk.nextEntityId = maxEnt + 1;

                domain::sketch::ConstraintId maxC = 0;
                for (const auto& cst : sk.constraints) {
                    std::visit([&](auto&& c) { maxC = std::max(maxC, c.meta.id); }, cst);
                }
                sk.nextConstraintId = maxC + 1;
            }
            updateStatus("Loaded sketch: " + filepath);
        }
        else {
            std::cout << "[X] Failed to load sketch document" << std::endl;
            updateStatus("Failed to load sketch: " + filepath + " (using current document)");
        }
        std::cout << "===============================\n" << std::endl;

        return (loaded != nullptr);
    }

    bool Application::saveSketchDocument(const std::string& filepath)
    {
        std::cout << "\n=== SAVING SKETCH DOCUMENT ===" << std::endl;
        std::cout << "File: " << filepath << std::endl;

        if (!m_sketchDoc) {
            std::cout << "[X] No sketch document to save" << std::endl;
            updateStatus("Error: No sketch document loaded");
            return false;
        }

        try {
            adapters::persistence::JsonSketchDocumentAdapter io;
            io.saveDocument(*m_sketchDoc, filepath);
            
            std::cout << "[OK] Sketch document saved successfully" << std::endl;
            std::cout << "  Sketches in document: " << m_sketchDoc->sketches.size() << std::endl;
            
            if (!m_sketchDoc->sketches.empty()) {
                auto& sketch = m_sketchDoc->sketches[0];
                std::cout << "  First sketch entities:" << std::endl;
                std::cout << "    Points: " << sketch.entities.points().size() << std::endl;
                std::cout << "    Lines: " << sketch.entities.lines().size() << std::endl;
                std::cout << "    Circles: " << sketch.entities.circles().size() << std::endl;
                std::cout << "    Arcs: " << sketch.entities.arcs().size() << std::endl;
                std::cout << "    Constraints: " << sketch.constraints.size() << std::endl;
            }
            
            updateStatus("Sketch document saved: " + filepath);
            std::cout << "===============================\n" << std::endl;
            return true;
        }
        catch (const std::exception& e) {
            std::cout << "[X] Failed to save sketch document: " << e.what() << std::endl;
            updateStatus("Error saving sketch: " + std::string(e.what()));
            std::cout << "===============================\n" << std::endl;
            return false;
        }
    }

    std::shared_ptr<domain::sketch::Document> Application::getSketchDocument() const
    {
        return m_sketchDoc;
    }

    void Application::registerSettings() {
        // Register a few host-level settings.
        // These persist even if the UI plugin hot-reloads.
        using ports::SettingInfo;
        using ports::SettingType;
        using ports::NamespaceInfo;

        config().registerNamespace(NamespaceInfo("pistachio.UI.theme.selections", "pistachio", "", "", 0));
       
        config().registerSetting(SettingInfo(
            "pistachio.UI.theme.selections.0", "name", "name", "UI theme name", "UI", SettingType::String, "DARK", "", false
        ));
        config().registerSetting(SettingInfo(
            "pistachio.UI.theme.selections.1", "name", "name", "UI theme name", "UI", SettingType::String, "WHITE", "", false
        ));

        config().registerSetting(SettingInfo(
            "pistachio.UI", "theme", "Theme", "UI theme name", "UI", SettingType::Enum, "DARK", "pistachio.UI.theme.selections", false
        ));





      

        config().registerSetting(SettingInfo(
            "pistachio.Sketch", "grid.spacing", "Grid spacing", "Grid spacing in sketch units", "Sketch", SettingType::Float, 10.0, "", false
        ));
        config().registerSetting(SettingInfo(
            "pistachio.Sketch", "snap.enabled", "Snap", "Enable snapping in the sketch canvas", "Sketch", SettingType::Bool, true, "", false
        ));

        config().registerSetting(SettingInfo(
            "pistachio.Render", "msaa.samples", "MSAA samples", "Multisample AA samples (restart may be required)", "Rendering", SettingType::Int, 4,"", true
        ));

        /* config().registerSetting(SettingInfo(
             "plugin.Render", "plugin.msaa.samples", "MSAA samples", "Multisample AA samples (restart may be required)", "Render", SettingType::Int, 4, true
         ));*/
    }

} // namespace core