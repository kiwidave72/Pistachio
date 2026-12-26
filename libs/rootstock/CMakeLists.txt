# -------------------------
# Rootstock, the plugin framework
#
# Knows how to load plugins, share services, pass events, keep settings and run
# background tasks. It must never include code of the application built on it, so
# "libs" is the only include directory of its own that it gets.
#
# Expects the nlohmann_json target from the project that includes it.
# -------------------------
find_package(Threads REQUIRED)

# -------------------------
# rootstock_core (SHARED)
# Must stay free of ImGui and OpenGL, so that it also works without a window.
# -------------------------
add_library(rootstock_core SHARED
    core/ConfigStore.cpp
    core/EventBus.cpp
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
