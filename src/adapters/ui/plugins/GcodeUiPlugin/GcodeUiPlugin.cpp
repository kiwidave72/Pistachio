#include "adapters/loaders/GcodeToolpathLoader.h"
#include "core/FileDialog.h"
#include "domain/ToolpathStore.h"
#include "rootstock/core/EventSubscriptions.h"
#include "rootstock/core/IApplication.h"
#include "rootstock/core/IEventBus.h"
#include "rootstock/core/ServiceRegistry.h"
#include "rootstock/core/TaskRunner.h"
#include "rootstock/ui/ContributionRegistry.h"
#include "rootstock/ui/UiModuleApi.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <imgui.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

// -----------------------------------------------------------------------
// GcodeUiPlugin (pistachio_gcode_ui)
//
// File > Open G-code. Reads the file in the background and puts its toolpath
// in the toolpath store, like a slicing engine does. The toolpath view then
// shows it, so nothing is drawn in 3D here.
// -----------------------------------------------------------------------

class GcodeUiPlugin final : public IUiModule
{
public:
    void onLoad(UiHostServices& svc) override
    {
        auto& services = svc.application->services();
        m_store = services.resolve<domain::v1::ToolpathStore>();
        m_eventBus = services.resolve<ports::IEventBus>();
        m_taskRunner = services.resolve<TaskRunner>();
        m_registry = static_cast<adapters::ContributionRegistry*>(svc.registry);
        m_window = static_cast<GLFWwindow*>(svc.window);
        if (!m_store || !m_eventBus || !m_taskRunner || !m_registry)
        {
            printf("[GcodeUi] a service is missing, G-code can't be opened\n");
            return;
        }

        // Another toolpath is shown now, so these details are not about it.
        m_subscriptions.add(*m_eventBus, k_toolpathShown, [this](const std::string&) { m_details = {}; });

        m_registry->contributeMenu(k_pluginId, "File", 100)->addItem(
            "open_gcode", "Open G-code...", 20, [this]() { openDialog(); }, "",
            nullptr, [this]() { return !m_loading; });
    }

    void onUnload(UiHostServices&) override
    {
        m_subscriptions.clear();
        if (m_registry) m_registry->removeAllContributions(k_pluginId);
        m_registry = nullptr;
    }

    void render(UiHostServices&) override
    {
        if (m_details.fileName.empty()) return;

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(
            ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.8f),
            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

        bool open = true;
        const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse
            | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("G-code", &open, flags))
        {
            ImGui::TextUnformatted(m_details.fileName.c_str());
            ImGui::Separator();
            if (!m_details.problem.empty())
            {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
                ImGui::TextUnformatted(m_details.problem.c_str());
                ImGui::PopTextWrapPos();
            }
            else
            {
                row("Made by", m_details.generator);
                row("Layers", std::to_string(m_details.layerCount));
                row("Print time", m_details.printTime);
                row("Filament", m_details.filament);
            }
        }
        ImGui::End();
        if (!open) m_details = {};
    }

private:
    static constexpr const char* k_pluginId = "pistachio.gcode_ui";
    static constexpr const char* k_toolpathShown = "toolpathStore.updated";

    // What the window says about the last file. No window without a file name.
    struct Details
    {
        std::string fileName;
        std::string problem;   // why it could not be opened
        std::string generator, printTime, filament;
        int layerCount = 0;
    };

    static void row(const char* label, const std::string& value)
    {
        if (value.empty()) return;
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(ImGui::GetFontSize() * 6.0f);
        ImGui::TextUnformatted(value.c_str());
    }

    void openDialog()
    {
        const auto selected = core::showOpenFileDialog(L"Open G-code",
            { { L"G-code Files (*.gcode)", L"*.gcode" } }, glfwGetWin32Window(m_window));
        if (selected) load(std::filesystem::path(*selected));
    }

    void load(const std::filesystem::path& file)
    {
        struct Result
        {
            adapters::loaders::GcodeToolpath gcode;
            std::string problem;
        };
        auto result = std::make_shared<Result>();
        const std::string fileName = file.filename().u8string();

        m_loading = true;
        m_taskRunner->group("Open " + fileName).sequential()
            .step("Read G-code", [file, result](std::shared_ptr<TaskProgress> progress)
                {
                    try
                    {
                        result->gcode = adapters::loaders::loadGcodeToolpath(file);
                    }
                    catch (const std::exception& e)
                    {
                        result->problem = e.what();
                        progress->failed = true;
                    }
                })
            .completed([this, result, fileName](bool success)
                {
                    m_loading = false;
                    if (success)
                        show(std::move(result->gcode), fileName);
                    else
                    {
                        m_details = {};
                        m_details.fileName = fileName;
                        m_details.problem = result->problem;
                    }
                })
            .submit();
    }

    // On the UI thread, because the toolpath view uploads to the graphics card.
    void show(adapters::loaders::GcodeToolpath gcode, const std::string& fileName)
    {
        Details details;
        details.fileName = fileName;
        details.generator = gcode.generator;
        details.printTime = gcode.printTime;
        details.filament = gcode.filament;
        details.layerCount = gcode.toolpath.layerCount();

        m_store->set(std::move(gcode.toolpath), fileName);
        m_eventBus->publish(k_toolpathShown, "");
        m_details = std::move(details);   // after the event, which clears it
    }

    domain::v1::ToolpathStore* m_store = nullptr;
    ports::IEventBus* m_eventBus = nullptr;
    TaskRunner* m_taskRunner = nullptr;
    adapters::ContributionRegistry* m_registry = nullptr;
    GLFWwindow* m_window = nullptr;
    ports::EventSubscriptions m_subscriptions;

    Details m_details;
    bool m_loading = false;
};

// -----------------------------------------------------------------------
// Required exports
// -----------------------------------------------------------------------
IUiModule* rootstock_create_ui_module()
{
    return new GcodeUiPlugin();
}

void rootstock_destroy_ui_module(IUiModule* m) { delete m; }

static const UiPluginManifestV1 g_manifest = {
    sizeof(UiPluginManifestV1), 1,
    "pistachio.gcode_ui", "G-code Files", "0.1.0", "Slicer"
};

const UiPluginManifestV1* rootstock_get_ui_manifest() { return &g_manifest; }
