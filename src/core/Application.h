#pragma once
#include <memory>
#include <vector>
#include <string>
#include <thread>
#include <atomic>
#include "domain/DataContext.h"
#include "ports/IFileLoaderPort.h"
#include "ports/IMeshFileLoaderPort.h"
#include "ports/IExporterPort.h"
#include "ports/IRendererPort.h"
#include "ports/ISketchResolverPort.h"
#include "ports/ISlicerPort.h"
#include "rootstock/core/Runtime.h"

#include "core/ViewportRendererRegistry.h"

#include "domain/ToolpathStore.h"
#include "domain/Model.h"
#include "domain/SketchModel.h"

namespace domain::v1 { class WorkspaceStore; }
namespace domain::v1 { class ToolpathStore; }

namespace core {


    // What Pistachio adds to the runtime: its data, its settings, and the
    // adapters for files, slicing and sketches.
    class Application : public Runtime {
    public:
        Application();
        ~Application() override;

        Application(const Application&) = delete;
        Application& operator=(const Application&) = delete;
        Application(Application&&) = delete;
        Application& operator=(Application&&) = delete;

        void setResolverAdapter(std::unique_ptr<ports::ISketchResolverPort> resolver);
        void setSlicerAdapter(std::unique_ptr<ports::ISlicerPort> slicer);

        void setRenderer(std::unique_ptr<ports::IRendererPort> renderer);
        void addFileLoader(std::unique_ptr<ports::IFileLoaderPort> loader);
        void addExporter(std::unique_ptr<ports::IExporterPort> exporter);

        bool loadFile(const std::string& filepath);
        bool loadFileAsync(const std::string& filepath);
        bool exportFile(const std::string& filepath, const std::string& format);


        std::shared_ptr<domain::Model> getCurrentModel() const;
        ports::IRendererPort* getRenderer() const;
        ports::ISlicerPort* getSlicer() ;

        bool isLoading() const;
        float getLoadingProgress() const;

    protected:
        void registerSettings() override;
        bool registerServices() override;
        void beforeShutdown() override;

    private:

        std::unique_ptr<domain::v1::ModelCache> m_modelCache;
        std::unique_ptr<domain::v1::WorkspaceStore> m_workspaceStore;
        std::unique_ptr<core::ViewportRendererRegistry> m_viewportRendererRegistry;
        std::unique_ptr<domain::v1::ToolpathStore> m_toolpathStore;

        std::unique_ptr<ports::IRendererPort> m_renderer;
        std::vector<std::unique_ptr<ports::IFileLoaderPort>> m_loaders;
        std::vector<std::unique_ptr<ports::IExporterPort>> m_exporters;
        std::shared_ptr<domain::Model> m_currentModel;
        std::unique_ptr<ports::ISketchResolverPort> m_resolverAdapter;
        std::unique_ptr<ports::ISlicerPort> m_slicerAdapter;

        std::atomic<bool> m_isLoading;
        std::atomic<float> m_loadingProgress;
        std::thread m_loadingThread;


        void loadFileThreaded(const std::string& filepath);
        void meshLoadFileThreaded(const std::string& filepath);

        void initializeConfigToolhead(int index);
        void initializeConfigFilament(int index,std::string name);
        
        ports::IFileLoaderPort* findLoaderForFile(const std::string& filepath);
        ports::IExporterPort* findExporterForFormat(const std::string& format);

    public:
        bool loadSketchDocument(const std::string& filepath);
        bool saveSketchDocument(const std::string& filepath);
        // Creates an in-memory document with a single sketch and a few entities.
        // Useful when no file is present so the 2D sketch UI always has something to show.
        void createDefaultSketchDocument();
        bool runSolver();
        std::shared_ptr<domain::sketch::Document> getSketchDocument() const;

    private:
        std::shared_ptr<domain::sketch::Document> m_sketchDoc;
         

    };

} // namespace core