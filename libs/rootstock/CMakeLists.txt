# -------------------------
# Rootstock, the plugin framework
#
# Knows how to load plugins, share services, pass events, keep settings and run
# background tasks. It must never include code of the application built on it, so
# "libs" is the only include directory of its own that it gets.
#
# Expects these targets from the project that includes it: nlohmann_json, glfw,
# glad and imgui. imgui has to be a DLL, because the program and all UI plugins
# share one ImGui context. It also has to provide ImGuiTheme.h, Image.h and
# stb_image.h (see the ImGui folder of Pistachio).
# -------------------------
find_package(Threads REQUIRED)

# -------------------------
# rootstock_core (SHARED)
# Must stay free of ImGui and OpenGL, so that it also works without a window.
# -------------------------
add_library(rootstock_core SHARED
    core/ConfigStore.cpp
    core/EventBus.cpp
    core/PluginCopies.cpp
    core/Runtime.cpp
    core/ServiceModuleLoader.cpp
    core/ServiceModuleRegistry.cpp
    core/TaskProgressReporterConsole.cpp
    core/TaskRunner.cpp
)

target_compile_features(rootstock_core PUBLIC cxx_std_17)

target_include_directories(rootstock_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(rootstock_core PUBLIC
    nlohmann_json
    Threads::Threads
)

if(WIN32)
    set_target_properties(rootstock_core PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    target_compile_definitions(rootstock_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# -------------------------
# rootstock_ui (STATIC)
# The window, menus, ribbon and hot reload of UI plugins. Only the program links
# it. A UI plugin uses the headers, and gets the host's objects when it loads.
# -------------------------
add_library(rootstock_ui STATIC
    ui/DesktopUi.cpp
    ui/ImGuiHost.cpp
    ui/TaskProgressReporterImGui.cpp
    ui/ThemeColors.cpp
    ui/UiPluginLoader.cpp
    ui/UiPluginRegistry.cpp
)

target_link_libraries(rootstock_ui PUBLIC
    rootstock_core
    imgui
    glfw
    glad
    OpenGL::GL
)

if(WIN32)
    target_compile_definitions(rootstock_ui PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
