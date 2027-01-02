cmake_minimum_required(VERSION 3.15)
project(Pistachio VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# RelWithDebInfo is for debugging with libraries that only come as release
# builds (OpenCASCADE). It keeps the release runtime, but not the optimization,
# so that variables and stepping are right in the debugger.
if(MSVC)
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/MD /Zi /Od /Ob0 /DNDEBUG")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/MD /Zi /Od /Ob0 /DNDEBUG")
endif()



# -------------------------
# Output directories (multi-config safe)
# -------------------------
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CFGU} ${CMAKE_BINARY_DIR}/bin/${cfg})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${CFGU} ${CMAKE_BINARY_DIR}/lib/${cfg})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${CFGU} ${CMAKE_BINARY_DIR}/lib/${cfg})
endforeach()

if(NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
endif()

# -------------------------
# Windows: export symbols from SHARED libs automatically (fast-path for plugins)
# Later you can replace this with explicit __declspec(dllexport/dllimport) macros.
# -------------------------
if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

# -------------------------
# OpenCASCADE Configuration
#
# Fully optional. Source investigation found exactly two .cpp files that
# actually #include real OCC headers: OcctRenderer.cpp (whose only
# constructor call, in main.cpp, is already commented out -- entirely
# unused at runtime) and StepFileLoader.cpp (one live call site in
# main.cpp, for STEP file import). Nothing else in the codebase transitively
# needs it. This flag drops both from the build, the OCC include/link
# directories, and the whole TKernel...TKCDF link list below -- this is
# what let RelWithDebInfo (and the whole TKernel.dll/tbb12.dll runtime-DLL
# saga) be sidestepped rather than chased further. Re-enable with
# -DUSE_OPENCASCADE=ON once that's worth revisiting; nothing here is
# deleted, just conditionally compiled out.
# -------------------------
option(USE_OPENCASCADE "Enable OpenCASCADE integration (STEP import via StepFileLoader; OcctRenderer, currently unused/dead code)" OFF)

if(USE_OPENCASCADE)
    if(DEFINED ENV{OpenCASCADE_DIR})
        set(OpenCASCADE_DIR $ENV{OpenCASCADE_DIR})
    else()
        set(OpenCASCADE_DIR "C:/opencascade-7.9.3/opencascade-7.9.3-vc14-64" CACHE PATH "OpenCASCADE installation directory")
    endif()

    if(EXISTS "${OpenCASCADE_DIR}/inc")
        set(OpenCASCADE_INCLUDE_DIR "${OpenCASCADE_DIR}/inc")
    elseif(EXISTS "${OpenCASCADE_DIR}/include/opencascade")
        set(OpenCASCADE_INCLUDE_DIR "${OpenCASCADE_DIR}/include/opencascade")
    else()
        message(FATAL_ERROR "Could not find OpenCASCADE include dir under: ${OpenCASCADE_DIR}")
    endif()

    if(EXISTS "${OpenCASCADE_DIR}/win64/vc14/lib")
        set(OpenCASCADE_LIBRARY_DIR "${OpenCASCADE_DIR}/win64/vc14/lib")
        set(OpenCASCADE_BINARY_DIR "${OpenCASCADE_DIR}/win64/vc14/bin")
    elseif(EXISTS "${OpenCASCADE_DIR}/lib")
        set(OpenCASCADE_LIBRARY_DIR "${OpenCASCADE_DIR}/lib")
        set(OpenCASCADE_BINARY_DIR "${OpenCASCADE_DIR}/bin")
    else()
        message(FATAL_ERROR "Could not find OpenCASCADE lib dir under: ${OpenCASCADE_DIR}")
    endif()

    message(STATUS "OpenCASCADE root: ${OpenCASCADE_DIR}")
    message(STATUS "OpenCASCADE includes: ${OpenCASCADE_INCLUDE_DIR}")
    message(STATUS "OpenCASCADE libraries: ${OpenCASCADE_LIBRARY_DIR}")
    message(STATUS "OpenCASCADE binaries: ${OpenCASCADE_BINARY_DIR}")
else()
    message(STATUS "OpenCASCADE: disabled (USE_OPENCASCADE=OFF) -- StepFileLoader (STEP import) will not be built; OcctRenderer was already unused")
endif()

# -------------------------
# Packages
# -------------------------
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)


## GLAD (OpenGL loader)
# We keep OpenGL 3.x symbols/defines available on Windows by using GLAD.
# Expected layout (generated GLAD files):
#   external/glad-generated/include/glad/glad.h
#   external/glad-generated/include/KHR/khrplatform.h
#   external/glad-generated/src/glad.c
# The external/glad submodule is only the generator; the generated files are kept here.
set(GLAD_DIR ${CMAKE_SOURCE_DIR}/external/glad-generated)
if (EXISTS ${GLAD_DIR}/include/glad/glad.h AND EXISTS ${GLAD_DIR}/src/glad.c)
    add_library(glad STATIC ${GLAD_DIR}/src/glad.c)
    target_include_directories(glad PUBLIC ${GLAD_DIR}/include)
    target_compile_definitions(glad PUBLIC GLFW_INCLUDE_NONE)
else()
    message(FATAL_ERROR
        "GLAD not found or not generated.
"
        "Expected:
"
        "  external/glad-generated/include/glad/glad.h
"
        "  external/glad-generated/src/glad.c
"
        "Generate GLAD 1 files for OpenGL 3.3 core into external/glad-generated.
")
endif()

# -------------------------
# Walnut (Image helper)
# -------------------------
# ImGuiHost uses Walnut::Image (Decode + ctor/dtor). Build it as a tiny static
# library and link it into the host EXE (and plugin, if desired).
set(WALNUT_IMAGE_CPP "${CMAKE_CURRENT_SOURCE_DIR}/Walnut/Image.cpp")
set(WALNUT_IMAGE_H   "${CMAKE_CURRENT_SOURCE_DIR}/Walnut/Image.h")
if(NOT EXISTS "${WALNUT_IMAGE_CPP}")
    # Fallback if Walnut is vendored under src/
    set(WALNUT_IMAGE_CPP "${CMAKE_CURRENT_SOURCE_DIR}/src/Walnut/Image.cpp")
    set(WALNUT_IMAGE_H   "${CMAKE_CURRENT_SOURCE_DIR}/src/Walnut/Image.h")
endif()

add_library(walnut STATIC ${WALNUT_IMAGE_CPP} ${WALNUT_IMAGE_H})
target_include_directories(walnut PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Walnut"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/stb"
)
target_link_libraries(walnut PUBLIC glad OpenGL::GL)

# -------------------------
# External deps: GLFW + ImGui + GLM + STB + nlohmann-json
# -------------------------
set(EXTERNAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external")
set(GLFW_DIR     "${EXTERNAL_DIR}/glfw")
set(IMGUI_DIR    "${EXTERNAL_DIR}/imgui-fork")
set(GLM_DIR      "${EXTERNAL_DIR}/glm")
set(STB_DIR      "${EXTERNAL_DIR}/stb")
set(NLOHMANN_JSON_DIR "${EXTERNAL_DIR}/nlohmann_json")
set(CLIPPER2_DIR "${EXTERNAL_DIR}/Clipper2")

set(IMGUI_CUSTOM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ImGui")

# ---- GLFW from submodule ----
add_subdirectory("${GLFW_DIR}")

# ---- Clipper2 (polygon clipping/offsetting) from submodule ----
# Repo: https://github.com/AngusJohnson/Clipper2.git
# The actual CMake project for the C++ library lives under CPP/, and
# produces a "Clipper2" target (plus "Clipper2Z" if CLIPPER2_USINGZ is ON).
# We don't need its tests/examples/benchmarks, so they're disabled below.
if(EXISTS "${CLIPPER2_DIR}/CPP/CMakeLists.txt")
    set(CLIPPER2_TESTS OFF CACHE BOOL "" FORCE)
    set(CLIPPER2_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CLIPPER2_UTILS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CLIPPER2_DIR}/CPP" "${CMAKE_BINARY_DIR}/Clipper2")
    target_compile_options(Clipper2 PRIVATE /EHsc)


else()
    message(FATAL_ERROR
        "Clipper2 not found under: ${CLIPPER2_DIR}
"
        "Add it as a submodule, e.g.:
"
        "  git submodule add https://github.com/AngusJohnson/Clipper2.git external/Clipper2
")
endif()
 
 
# ---- FreeType (reads fonts) from submodule ----
# Static, for the plugins that write names on the plinths. The optional libraries are off,
# so that it never picks up one that happens to be on this computer.
if(NOT EXISTS "${EXTERNAL_DIR}/freetype/CMakeLists.txt")
    message(FATAL_ERROR
        "FreeType not found under: ${EXTERNAL_DIR}/freetype
"
        "Run build.ps1, or fetch it with:
"
        "  git submodule update --init --depth 1 --checkout external/freetype
")
endif()
foreach(lib ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    set(FT_DISABLE_${lib} ON CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${EXTERNAL_DIR}/freetype" "${CMAKE_BINARY_DIR}/freetype" EXCLUDE_FROM_ALL)

# ---- meshoptimizer (simplifies meshes) from submodule ----
# Static, only pistachio_application uses it.
if(NOT EXISTS "${EXTERNAL_DIR}/meshoptimizer/CMakeLists.txt")
    message(FATAL_ERROR
        "meshoptimizer not found under: ${EXTERNAL_DIR}/meshoptimizer
"
        "Run build.ps1, or fetch it with:
"
        "  git submodule update --init --depth 1 external/meshoptimizer
")
endif()
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory("${EXTERNAL_DIR}/meshoptimizer" "${CMAKE_BINARY_DIR}/meshoptimizer" EXCLUDE_FROM_ALL)

# ---- miniz (ZIP archives) and Expat (XML) from submodules ----
# Static, only pistachio_core uses them, for 3MF files.
foreach(lib miniz libexpat)
    if(NOT EXISTS "${EXTERNAL_DIR}/${lib}/.git")
        message(FATAL_ERROR
            "${lib} not found under: ${EXTERNAL_DIR}/${lib}
"
            "Run build.ps1, or fetch it with:
"
            "  git submodule update --init --depth 1 external/miniz external/libexpat
")
    endif()
endforeach()
add_subdirectory("${EXTERNAL_DIR}/miniz" "${CMAKE_BINARY_DIR}/miniz" EXCLUDE_FROM_ALL)
foreach(option BUILD_TOOLS BUILD_EXAMPLES BUILD_TESTS BUILD_DOCS BUILD_PKGCONFIG SHARED_LIBS ENABLE_INSTALL)
    set(EXPAT_${option} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${EXTERNAL_DIR}/libexpat/expat" "${CMAKE_BINARY_DIR}/expat" EXCLUDE_FROM_ALL)

# ---- nlohmann-json (header-only) ----
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json INTERFACE
    "${NLOHMANN_JSON_DIR}/single_include"
)

# ---- ImGui (SHARED) ----
# IMPORTANT: Host + plugin must share a single ImGui context (GImGui),
# so ImGui must NOT be statically linked into both.
add_library(imgui SHARED
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/imgui_demo.cpp"

    "${IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"

    # IMPORTANT:
    # Your repo also has ImGui/ImGuiBuild.cpp, which is a "unity build" TU that
    # *also* compiles ImGui + backends by including their .cpp files. If we compile
    # both the real .cpp files AND ImGuiBuild.cpp you get LNK2005 multiply-defined
    # symbols (exactly what you're seeing).
    #
    # Therefore: do NOT compile ImGuiBuild.cpp here.
    "${IMGUI_CUSTOM_DIR}/ImGuiTheme.cpp"
    "${IMGUI_CUSTOM_DIR}/Image.cpp"


    # stb_image implementation TU (required for stbi_* exports)
    "${IMGUI_CUSTOM_DIR}/StbImageImpl.cpp"

    # Handles for moving things in a 3D view. In this DLL because its header
    # exports through IMGUI_API, like ImGui itself.
    "${EXTERNAL_DIR}/ImGuizmo/ImGuizmo.cpp"
)

target_include_directories(imgui PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${IMGUI_CUSTOM_DIR}"
    "${EXTERNAL_DIR}/ImGuizmo"
    "${GLM_DIR}"
    "${STB_DIR}"
)

target_include_directories(imgui PUBLIC ${GLAD_DIR}/include)
target_link_libraries(imgui PUBLIC OpenGL::GL glfw glad)

# IMPORTANT (Windows / hot-reload):
# Host EXE and UI plugin DLL must share a single ImGui context (GImGui).
# Therefore we build ImGui as a DLL and export/import its API properly.
#
# Do NOT pass raw "IMGUI_API=__declspec(...)" on the compiler command line.
# MSBuild can mangle those parens and you can end up with weird system-header
# compile errors. Instead, use ImGui's supported IMGUI_USER_CONFIG hook.
#
# We define IMGUI_USER_CONFIG to point at our own config header (in ./ImGui)
# and set IMGUI_BUILD_DLL on the imgui target to enable __declspec(dllexport).
if(WIN32)
    target_compile_definitions(imgui PUBLIC IMGUI_USER_CONFIG=\"imconfig_pistachio.h\"
        IMGUI_DLL
     IMGUI_IMPL_OPENGL_LOADER_GLAD)
    target_compile_definitions(imgui PRIVATE
        IMGUI_BUILD_DLL
    )
endif()

# -------------------------
# Include OpenCASCADE
# -------------------------
if(USE_OPENCASCADE)
    include_directories(${OpenCASCADE_INCLUDE_DIR})
endif()

# -------------------------
# Rootstock, the plugin framework. Never includes Pistachio code.
# -------------------------
add_subdirectory(libs/rootstock)

# -------------------------
# pistachio_core (SHARED)
# -------------------------
file(GLOB_RECURSE SOLVER_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/adapters/solver/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/adapters/solvers/*.cpp"
)

# CONFIGURE_DEPENDS makes CMake re-glob whenever you build, so new domain
# files get picked up without needing to re-run cmake configure manually.
# (Re-running configure is still the more "correct" CMake workflow if you
# ever see stale results, but this covers the common case.)
file(GLOB_RECURSE DOMAIN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/domain/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/domain/*.h"
)

# See the USE_OPENCASCADE option comment above -- these two files are the
# only ones in the whole codebase that actually #include real OCC headers.
set(OCC_SOURCES "")
if(USE_OPENCASCADE)
    list(APPEND OCC_SOURCES
        src/adapters/rendering/OcctRenderer.cpp
        src/adapters/loaders/StepFileLoader.cpp
    )
endif()

add_library(pistachio_core SHARED
    # Domain
    ${DOMAIN_SOURCES}

    # Core
    src/core/Application.cpp
    src/core/rendering/SketchRenderBuilder.cpp
    src/core/ThreadPool.cpp
    src/core/FileDialog.cpp

    # Adapters
    src/adapters/loaders/BuildPlateMesh.cpp
    src/adapters/loaders/GcodeToolpathLoader.cpp
    src/adapters/loaders/PartMeshLoader.cpp
    src/adapters/loaders/StepArchive.cpp
    src/adapters/loaders/StepFileCache.cpp
    src/adapters/loaders/StlMeshLoader.cpp
    src/adapters/loaders/StlLoaderAdapter.cpp
    src/adapters/loaders/ThreeMfReader.cpp

    src/adapters/process/ProcessRunner.cpp
    src/adapters/scanning/FolderScanner.cpp

    ${OCC_SOURCES}

    src/adapters/exporters/ObjExporter.cpp
    src/adapters/exporters/StlExporter.cpp

    # Persistence
    src/adapters/persistence/SketchDocumentMapper.cpp
    src/adapters/persistence/SketchDocumentJson.cpp
    src/adapters/persistence/JsonSketchDocumentAdapter.cpp

    # Slicers
    src/adapters/slicers/planarSlicer.cpp

    ${SOLVER_SOURCES}
)

target_include_directories(pistachio_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
    ${GLM_DIR}
    ${STB_DIR}
    "${NLOHMANN_JSON_DIR}/single_include"
)
if(WIN32)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(USE_OPENCASCADE)
    target_link_directories(pistachio_core PUBLIC ${OpenCASCADE_LIBRARY_DIR})
endif()

# Must stay free of ImGui and OpenGL, so that it also works without a window.
target_link_libraries(pistachio_core PUBLIC
    rootstock_core
    nlohmann_json
    Threads::Threads
)
target_link_libraries(pistachio_core PRIVATE
    miniz
    expat
)

if(USE_OPENCASCADE)
    target_link_libraries(pistachio_core PUBLIC
        TKernel
        TKMath
        TKG2d
        TKG3d
        TKGeomBase
        TKGeomAlgo
        TKBRep
        TKTopAlgo
        TKPrim
        TKMesh
        TKService
        TKOpenGl
        TKV3d
        TKXCAF
        TKBin
        TKBinXCAF
        TKXSBase
        TKDESTEP
        TKLCAF
        TKCAF
        TKCDF
    )
    # PUBLIC so consumers (main.cpp) can #ifdef USE_OPENCASCADE around the
    # StepFileLoader construction and #include of OcctRenderer.h -- the
    # latter pulls in real OCC headers itself, so it can't just be included
    # unconditionally when the OCC include dir isn't even on the path.
    target_compile_definitions(pistachio_core PUBLIC USE_OPENCASCADE)
endif()

# -------------------------
# pistachio_ui plugin (SHARED)
# -------------------------
add_library(pistachio_ui SHARED
    src/adapters/ui/ImGuiAdapter.cpp
    src/adapters/ui/UI.cpp
    libs/rootstock/ui/ThemeColors.cpp
    src/adapters/ui/plugins/PistachioUiModule.cpp
)

target_include_directories(pistachio_ui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${IMGUI_CUSTOM_DIR}"
    ${GLM_DIR}
    ${STB_DIR}
)

target_link_libraries(pistachio_ui PRIVATE
    pistachio_core
    imgui
    OpenGL::GL
    nlohmann_json
    # glad comes transitively through imgui.
    # Linking them here again would produce a second static copy in the DLL
    # with separate global state (GLAD function tables, stb_image globals)
    # which causes heap corruption when the DLL is hot-reloaded.
)



# Put the plugin DLL next to the exe in bin/<cfg>/plugins
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_ui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# Main executable
# -------------------------
add_executable(${PROJECT_NAME}
    src/main.cpp

    # --- OpenGL 3D viewport (offscreen FBO -> ImGui::Image) ---
    src/adapters/rendering/GLLoader.cpp
    src/adapters/rendering/FramebufferManager.cpp
    src/adapters/rendering/OpenGlRenderer.cpp
    src/adapters/rendering/GlCubeViewRenderer.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
    ${GLM_DIR}
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${IMGUI_CUSTOM_DIR}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    rootstock_ui
    pistachio_core
    imgui
    OpenGL::GL
    glfw
    nlohmann_json
    glad
    walnut
)


if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE opengl32)

    # The program icon
    target_sources(${PROJECT_NAME} PRIVATE src/Pistachio.rc)
endif()

# Assets and pistachio.config.json are found relative to the working directory,
# so F5 in Visual Studio has to start the app from the repo root.
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# -------------------------
# pistachio_config plugin
# -------------------------
add_library(pistachio_config SHARED
    src/adapters/ui/plugins/PistachioConfigPlugin.cpp
)

target_include_directories(pistachio_config PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${IMGUI_CUSTOM_DIR}"
    ${GLM_DIR}
    ${STB_DIR}
)

target_link_libraries(pistachio_config PRIVATE
    pistachio_core
    imgui
    nlohmann_json
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_config PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_toolpath_visualization (ToolpathVisualizationPlugin � IUiModule)
# -------------------------
add_library(pistachio_toolpath_visualization SHARED
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathVisualizationPlugin.cpp
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/TestGridGLRender.cpp
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathRibbonGLRender.cpp 
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathRibbonGLMesh.cpp
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/DebugComparisonGLRender.cpp
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathPlate.cpp
    src/adapters/ui/plugins/ToolpathVisualizationPlugin/ToolpathParts.cpp

    src/adapters/rendering/AxisArrows.cpp
    src/adapters/rendering/FontFace.cpp
    src/adapters/rendering/MeshBuffers.cpp
    src/adapters/rendering/PlatePlinths.cpp
    src/adapters/rendering/PlateReflection.cpp
    src/adapters/rendering/RenderModel.cpp
    src/adapters/rendering/SimplifiedParts.cpp
)

target_include_directories(pistachio_toolpath_visualization PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${IMGUI_CUSTOM_DIR}"
    ${GLM_DIR}
    ${STB_DIR}
)

target_link_libraries(pistachio_toolpath_visualization PRIVATE
    pistachio_core
    imgui
    freetype
)

# Output directory is "plugins", not "services" � this is an IUiModule,
# loaded in Phase 2 by UiPluginRegistry, not ServiceModuleRegistry.
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_toolpath_visualization PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_kinetica (ToolpathEnginePlugin � IServiceModule)
# -------------------------
add_library(pistachio_kinetica SHARED
    src/adapters/plugins/ToolpathEnginePlugin/ToolpathEnginePlugin.cpp
    src/adapters/plugins/ToolpathEnginePlugin/ImportPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/ValidationPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/AccelerationPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/SlicerSettings.cpp
    src/adapters/plugins/ToolpathEnginePlugin/SlicingPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/ExtractionPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/TopologyPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/LayerBitmapDebug.cpp
    src/adapters/plugins/ToolpathEnginePlugin/WallGenerationPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/InfillRegionPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/SolidLayersPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/BridgePhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/FlowAndSpeedPhase.cpp
    src/adapters/plugins/ToolpathEnginePlugin/MotionSettings.cpp
    src/adapters/plugins/ToolpathEnginePlugin/LineFill.cpp
    src/adapters/plugins/ToolpathEnginePlugin/RectilinearInfillStrategy.cpp
    src/adapters/plugins/ToolpathEnginePlugin/TopologyRepairPhase.cpp


)

target_include_directories(pistachio_kinetica PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
     "${CLIPPER2_DIR}/CPP/Clipper2Lib/include"
)

target_link_libraries(pistachio_kinetica PRIVATE
    pistachio_core
    Clipper2
)

# Output directory is "services", not "plugins" � this is what
# ServiceModuleRegistry::getServicesDir() scans.
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_kinetica PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_ui_stub (minimal hot-reload test plugin)
# -------------------------
add_library(pistachio_ui_stub SHARED
    src/adapters/ui/plugins/StubUiModule.cpp
)

target_include_directories(pistachio_ui_stub PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_ui_stub PRIVATE
    pistachio_core
    imgui
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_ui_stub PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_service_stub (minimal IServiceModule test plugin)
# -------------------------
add_library(pistachio_service_stub SHARED
    src/adapters/plugins/StubServiceModule.cpp
)

target_include_directories(pistachio_service_stub PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_service_stub PRIVATE
    pistachio_core
)

# NOTE: output directory is "services", not "plugins" � this is what
# ServiceModuleRegistry::getServicesDir() scans. Every other plugin
# target in this file outputs to bin/<cfg>/plugins; this one must not.
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_service_stub PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_application (ApplicationPlugin, IServiceModule)
# Business logic. Must not link imgui or OpenGL.
# -------------------------
add_library(pistachio_application SHARED
    src/adapters/plugins/ApplicationPlugin/ApplicationPlugin.cpp
    src/adapters/plugins/ApplicationPlugin/AssemblyFile.cpp
    src/adapters/plugins/ApplicationPlugin/AssemblyService.cpp
    src/adapters/plugins/ApplicationPlugin/BuildPlateModels.cpp
    src/adapters/plugins/ApplicationPlugin/FormerStlFolder.cpp
    src/adapters/plugins/ApplicationPlugin/MeshLodService.cpp
    src/adapters/plugins/ApplicationPlugin/MeshSimplifier.cpp
    src/adapters/plugins/ApplicationPlugin/ModelInstanceFactory.cpp
    src/adapters/plugins/ApplicationPlugin/NavigationManager.cpp
    src/adapters/plugins/ApplicationPlugin/PartFileCache.cpp
    src/adapters/plugins/ApplicationPlugin/PlateArranger.cpp
    src/adapters/plugins/ApplicationPlugin/PrinterSettings.cpp
    src/adapters/plugins/ApplicationPlugin/RecentWorkspaces.cpp
    src/adapters/plugins/ApplicationPlugin/RepositoryList.cpp
    src/adapters/plugins/ApplicationPlugin/RepositoryService.cpp
    src/adapters/plugins/ApplicationPlugin/SelectionManager.cpp
    src/adapters/plugins/ApplicationPlugin/SliceService.cpp
    src/adapters/plugins/ApplicationPlugin/StlLibrary.cpp
    src/adapters/plugins/ApplicationPlugin/WorkspaceHistory.cpp
    src/adapters/plugins/ApplicationPlugin/WorkspaceService.cpp
)

target_include_directories(pistachio_application PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_application PRIVATE
    pistachio_core
    meshoptimizer
)

# Service plugins are loaded from "services", UI plugins from "plugins".
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_application PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_prusa (PrusaSlicerPlugin, IServiceModule)
# Runs PrusaSlicer, which is a separate program. Must not link imgui or OpenGL.
# -------------------------
add_library(pistachio_prusa SHARED
    src/adapters/plugins/PrusaSlicerPlugin/PlateStl.cpp
    src/adapters/plugins/PrusaSlicerPlugin/PrusaSettings.cpp
    src/adapters/plugins/PrusaSlicerPlugin/PrusaSlicer.cpp
    src/adapters/plugins/PrusaSlicerPlugin/PrusaSlicerPlugin.cpp
)

target_include_directories(pistachio_prusa PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_prusa PRIVATE
    pistachio_core
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_prusa PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_git (GitPlugin, IServiceModule)
# Runs git, which is a separate program. Must not link imgui or OpenGL.
# -------------------------
add_library(pistachio_git SHARED
    src/adapters/plugins/GitPlugin/GitClient.cpp
    src/adapters/plugins/GitPlugin/GitPlugin.cpp
    src/adapters/plugins/GitPlugin/GitRun.cpp
)

target_include_directories(pistachio_git PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_git PRIVATE
    pistachio_core
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_git PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_component_resolver (ComponentResolverPlugin, IServiceModule)
# Finds how toolheads fit on a printer. Gets what is in STEP files from
# pistachio_step, and must not use OpenCASCADE itself. Must not link imgui or OpenGL.
# -------------------------
add_library(pistachio_component_resolver SHARED
    src/adapters/plugins/ComponentResolverPlugin/ComponentResolver.cpp
    src/adapters/plugins/ComponentResolverPlugin/ComponentResolverPlugin.cpp
    src/adapters/plugins/ComponentResolverPlugin/Connectors.cpp
    src/adapters/plugins/ComponentResolverPlugin/FeatureStore.cpp
    src/adapters/plugins/ComponentResolverPlugin/BeamMount.cpp
    src/adapters/plugins/ComponentResolverPlugin/FrameMount.cpp
    src/adapters/plugins/ComponentResolverPlugin/LeftOut.cpp
    src/adapters/plugins/ComponentResolverPlugin/Mating.cpp
    src/adapters/plugins/ComponentResolverPlugin/MeshFeatures.cpp
    src/adapters/plugins/ComponentResolverPlugin/Mods.cpp
    src/adapters/plugins/ComponentResolverPlugin/Solid.cpp
    src/adapters/plugins/ComponentResolverPlugin/WholePrinter.cpp
)

target_include_directories(pistachio_component_resolver PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_component_resolver PRIVATE
    pistachio_core
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_component_resolver PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_abtest (AbTestPlugin, IServiceModule)
# Compares our own slicer with another one. Must not link imgui or OpenGL.
# -------------------------
add_library(pistachio_abtest SHARED
    src/adapters/plugins/AbTestPlugin/AbTestPlugin.cpp
    src/adapters/plugins/AbTestPlugin/AbTestService.cpp
    src/adapters/plugins/AbTestPlugin/ResultFile.cpp
    src/adapters/plugins/AbTestPlugin/ToolpathComparison.cpp
)

target_include_directories(pistachio_abtest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(pistachio_abtest PRIVATE
    pistachio_core
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_abtest PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_step (StepPlugin, IServiceModule)
# STEP files, the only target that may use OpenCASCADE. Skipped when OpenCASCADE
# is not installed: run install-opencascade.ps1 to get it. Does not need
# USE_OPENCASCADE, which is for the older code in pistachio_core.
# -------------------------
set(STEP_OCCT_DIR "C:/opencascade-7.9.3/opencascade-7.9.3-vc14-64")
if(DEFINED ENV{OpenCASCADE_DIR})
    file(TO_CMAKE_PATH "$ENV{OpenCASCADE_DIR}" STEP_OCCT_DIR)
endif()

if(WIN32 AND EXISTS "${STEP_OCCT_DIR}/inc/STEPControl_Reader.hxx")
    message(STATUS "OpenCASCADE for pistachio_step: ${STEP_OCCT_DIR}")

    add_library(pistachio_step SHARED
        src/adapters/plugins/StepPlugin/StepDocument.cpp
        src/adapters/plugins/StepPlugin/StepFeatures.cpp
        src/adapters/plugins/StepPlugin/StepPartWriter.cpp
        src/adapters/plugins/StepPlugin/StepPlugin.cpp
        src/adapters/plugins/StepPlugin/StepReader.cpp
    )

    target_include_directories(pistachio_step PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_include_directories(pistachio_step SYSTEM PRIVATE
        "${STEP_OCCT_DIR}/inc"
    )
    target_link_directories(pistachio_step PRIVATE
        "${STEP_OCCT_DIR}/win64/vc14/lib"
    )

    target_link_libraries(pistachio_step PRIVATE
        pistachio_core
        TKernel
        TKMath
        TKG3d
        TKBRep
        TKTopAlgo
        TKMesh
        TKXSBase
        TKLCAF
        TKXCAF
        TKDESTEP
    )

    foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
        string(TOUPPER "${cfg}" CFGU)
        set_target_properties(pistachio_step PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
            LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/services"
            ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
        )
    endforeach()

    # The ready-made OpenCASCADE uses the release runtime, which must not be
    # mixed with a debug build.
    set_target_properties(pistachio_step PROPERTIES
        EXCLUDE_FROM_DEFAULT_BUILD_DEBUG TRUE)

    # The STEP reader needs these DLLs, directly or through each other. They go
    # next to the exe, because the app loads every DLL in "services" as a plugin.
    set(STEP_OCCT_DLLS)
    foreach(name
        TKBO TKBRep TKCAF TKCDF TKDE TKDESTEP TKernel TKG2d TKG3d TKGeomAlgo
        TKGeomBase TKHLR TKLCAF TKMath TKMesh TKPrim TKService TKShHealing
        TKTopAlgo TKV3d TKVCAF TKXCAF TKXSBase)
        list(APPEND STEP_OCCT_DLLS "${STEP_OCCT_DIR}/win64/vc14/bin/${name}.dll")
    endforeach()
    foreach(file
        ffmpeg-3.3.4-64/bin/avcodec-57.dll
        ffmpeg-3.3.4-64/bin/avformat-57.dll
        ffmpeg-3.3.4-64/bin/avutil-55.dll
        ffmpeg-3.3.4-64/bin/swscale-4.dll
        freeimage-3.18.0-x64/bin/FreeImage.dll
        freetype-2.13.3-x64/bin/freetype.dll
        jemalloc-vc14-64/bin/jemalloc.dll
        openvr-1.14.15-64/bin/win64/openvr_api.dll
        tbb-2021.13.0-x64/bin/tbb12.dll)
        list(APPEND STEP_OCCT_DLLS "${STEP_OCCT_DIR}/../3rdparty-vc14-64/${file}")
    endforeach()
    add_custom_command(TARGET pistachio_step POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${STEP_OCCT_DLLS} "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
        VERBATIM)
else()
    message(STATUS "OpenCASCADE not found, pistachio_step (STEP files) is not built. Run install-opencascade.ps1 to get it.")
endif()

# -------------------------
# pistachio_application_ui (ApplicationUiPlugin, IUiModule)
# -------------------------
add_library(pistachio_application_ui SHARED
    src/adapters/ui/plugins/ApplicationUiPlugin/ApplicationUiPlugin.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/AssemblyGLRender.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/AssemblyPanel.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/AssemblyPictures.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViewport.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/BuildPlateViews.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/CameraGizmoOverlay.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/DistributePartsDialog.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/EditableSceneGLRender.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/FloatingPanel.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/ModalPanel.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/MultiPlateMinimap.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/MultiPlateSceneGLRender.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/PartMoveGizmo.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/PartSearch.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/PartsPanel.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/PlateCycler.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/ProfilePanel.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/ReadmeText.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/RepositoriesTab.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/StartupSplash.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/StlPreviewRenderer.cpp
    src/adapters/ui/plugins/ApplicationUiPlugin/WorkspaceActions.cpp

    src/adapters/rendering/AxisArrows.cpp
    src/adapters/rendering/BuildVolume.cpp
    src/adapters/rendering/CameraGizmoGLRender.cpp
    src/adapters/rendering/FontFace.cpp
    src/adapters/rendering/MeshBuffers.cpp
    src/adapters/rendering/MeshEdges.cpp
    src/adapters/rendering/PartEdgeRenderer.cpp
    src/adapters/rendering/PlatePlinths.cpp
    src/adapters/rendering/PlateReflection.cpp
    src/adapters/rendering/RenderModel.cpp
    src/adapters/rendering/SimplifiedParts.cpp
)

target_include_directories(pistachio_application_ui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
)

target_compile_definitions(pistachio_application_ui PRIVATE
    PISTACHIO_VERSION="${PROJECT_VERSION}")

target_link_libraries(pistachio_application_ui PRIVATE
    pistachio_core
    imgui
    freetype
)

# The app loads every DLL in "plugins", so the plugin this one replaces has to
# go from existing build folders. Both would draw the same windows.
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    file(REMOVE "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins/pistachio_slicer_core.dll")
endforeach()

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_application_ui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_gcode_ui (GcodeUiPlugin, IUiModule)
# -------------------------
add_library(pistachio_gcode_ui SHARED
    src/adapters/ui/plugins/GcodeUiPlugin/GcodeUiPlugin.cpp
)

target_include_directories(pistachio_gcode_ui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ports
)

target_link_libraries(pistachio_gcode_ui PRIVATE
    pistachio_core
    imgui
)

foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${cfg}" CFGU)
    set_target_properties(pistachio_gcode_ui PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        LIBRARY_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/bin/${cfg}/plugins"
        ARCHIVE_OUTPUT_DIRECTORY_${CFGU} "${CMAKE_BINARY_DIR}/lib/${cfg}"
    )
endforeach()

# -------------------------
# pistachio_cli (runs without a window)
# Must not link imgui or OpenGL. Finds the service plugins next to itself.
# -------------------------
add_executable(pistachio_cli
    src/cli/main.cpp
)

target_link_libraries(pistachio_cli PRIVATE
    pistachio_core
)

# Loaded at run time, so CMake does not see that they are needed.
add_dependencies(pistachio_cli pistachio_application pistachio_kinetica pistachio_prusa pistachio_abtest pistachio_component_resolver)

set_target_properties(pistachio_cli PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# -------------------------
# Switch between real and stub UI plugin
# cmake -DUSE_STUB_UI=ON to test hot-reload with the stub
# -------------------------
option(USE_STUB_UI "Use stub UI plugin for hot-reload testing" OFF)
if(USE_STUB_UI)
    target_compile_definitions(${PROJECT_NAME} PRIVATE USE_STUB_UI=1)
endif()