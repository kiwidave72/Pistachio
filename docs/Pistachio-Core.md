# Pistachio Core

This document covers the core and the plugin system: what each part is for, why it is built this way, and where it is heading. Start with [Pistachio-Design](Pistachio-Design.md) for the overall picture.

Sections marked **Proposed** are suggestions that have not been decided. Statements about the code were checked by reading it in December 2026, not by running it.

The second half of this document is the [service architecture refactor](#pistachio-service-architecture-refactor) plan from July 2026.

## Where the refactor stands

| Step in the July plan | State |
| --- | --- |
| 1. Service registry and `IApplication` | Done |
| 2. `UiHostServices.application` | Done |
| 3. Two-phase plugin loading | Done. Service plugins load first, then UI plugins |
| 4. `IContributionRegistry` split | The interface exists, but `ContributionRegistry` does not implement it yet |
| Event bus | Done |
| 5 and 6. Split `SlicerCorePlugin` into a service and a UI plugin | Done. See [Splitting SlicerCorePlugin](#splitting-slicercoreplugin) |
| 7. Headless test target | Partly. [`pistachio_cli`](#command-line) runs the core without a window, and [compares our slicer with PrusaSlicer](Pistachio-ABTesting.md). There are no tests that pass or fail by themselves yet |

## Why plugins are built this way

All plugins load before the splash screen appears, because `pistachio_application_ui` draws it. Loading them took 0.2 to 0.3 seconds on Dave's laptop. The STL library is scanned in the background, so the splash screen does not wait for it.

### Menus and toolbars belong to the host

Plugins used to create their menus and toolbars directly. Hot swapping a plugin then crashed the app, and it was hard to fix. Creating them was moved out of the plugins for that reason, so do not move it back.

How it works now:

- A plugin describes its menu, ribbon and drag-and-drop items to the host's `ContributionRegistry` (`libs/rootstock/ui/ContributionRegistry.h`).
- The registry owns the items, stores them under the plugin's ID, and draws them.
- When the plugin unloads, it calls `removeAllContributions(pluginId)` and its items are gone.

The old menu code in `Application::setupToolbarMenus()` is commented out.

The menus are in the title bar. The window below it has no menu bar of its own.

**Text size:** text is 17 pixels and icons are 19, set by `k_textSize` and `k_iconSize` in `ImGuiHost`. There is no setting for it. A control with a fixed width has to leave room for text of that size.

### The host remembers which windows are open

ImGui saves the position and size of a window in `imgui.ini`, but not whether it is open. The host adds that, in the same file:

```
[WindowOpen][Slicer]
Open=1
```

- A plugin asks `IGuiHost::wasWindowOpen(title, fallback)` when it loads, and calls `rememberWindowOpen(title, open)` when that changes.
- The code that reads and writes the file is in `ImGuiHost`, because ImGui keeps calling it after a plugin has unloaded.
- The host keeps the state while a plugin is unloaded, so a window is also still open after a hot reload.
- The two panels over the 3D view use this so far, through `FloatingPanel`. The parts panel is still called "Slicer" in the file, from when it was a window of its own.

### The title bar shows the open file

The host draws the title bar, but does not know about workspaces. `pistachio_application_ui` gives it the file name with `IGuiHost::setDocumentName()`, and the host shows "Pistachio - voron.json" there and in the taskbar. Without a file it is only "Pistachio".

- The path is `Workspace::filePath`. `IWorkspaceService` sets it on load and save, and clears it for a new workspace. It is not written to the workspace file.
- **Save** always asks for a file name, also when the workspace already has a file. There is no Save As, and nothing warns about unsaved changes.
- Undoing New or Load brings the previous file name back. Undoing any other change keeps the name, also if the workspace was saved in between.

### New Workspace in the File menu

**File > New Workspace** replaces the open workspace with an empty one: one project with one empty plate. It does the same as **New** on the splash screen, and both call `WorkspaceActions::newWorkspace()`, which uses `IWorkspaceService::createNew()`.

- It does not ask to save first. It is one undo step, so **Undo** brings the previous workspace and its file name back until the app closes.
- The new workspace has no file name until it is saved. Files that were already saved are not changed.
- In the toolpath view, the app switches to all plates, because the toolpath belongs to the previous workspace. Otherwise the view stays as it was.
- The item is grayed out until the STL library scan at startup has finished.

The app has one workspace open at a time. Opening a second one next to the first is planned, see [Several workspaces at once](#several-workspaces-at-once).

### UI plugins and service plugins are separate

There are two plugin interfaces, `IUiModule` and `IServiceModule`, for two reasons:

- Plugins that do not need ImGui build faster.
- Service plugins can run from a command line, with no window.

This split is not finished:

- Service plugins cannot add menu items, because `IContributionRegistry` is not connected.
- Only UI plugins hot reload. Service plugins, including the slicer, load once at startup.

### Other things plugins leave behind

Menus are cleaned up on unload, but other registrations are not always:

- **Events:** the event bus outlives the plugins, so a handler left behind points into an unloaded DLL. This caused the crash on exit. Plugins now keep their handlers in `ports::EventSubscriptions` and call `clear()` in `onUnload()`.
- **Tasks:** a background task is also code inside a plugin. `TaskRunner::shutdown()` waits for running tasks and drops the finished ones before the plugins unload at exit. The window stays on screen during that wait, so `Runtime::shutdown()` first shows the Windows wait cursor. A hot reload does not do this yet.
- **Copies on disk:** a plugin runs from a copy in the `_loaded` folder next to it, so that a build can replace the original while the app is open. When the app or `pistachio_cli` closes, `removeOldPluginCopies()` keeps the newest copy of each plugin and deletes the rest, except copies of a Pistachio that is still running. If the app is stopped in the debugger or crashes, the next normal close cleans up.
- **Shared data:** objects that stay in the core after a plugin unloads must be created by the core. For models, use `domain::v1::createModel()` instead of `std::make_shared`.
- **3D views:** the toolpath viewer removes one of its three renderers. `pistachio_application_ui` removes both of its own.

**Proposed:** use the menu pattern for everything a plugin registers: menus, events, services and 3D views. The host stores each registration under the plugin's ID and removes it on unload, so a plugin cannot forget.

## Rootstock: the plugin framework

The bigger goal is to move the plugin framework into its own repository, with Pistachio as an application built on top of it. That move is parked for now (**from Dave**). The framework is called **Rootstock**, after the root that a pistachio tree is grafted onto. It is a separate part of this repository, in `libs/rootstock`.

Rootstock knows how to load plugins, share services and pass events. It knows nothing about STL files, build plates or slicing.

This follows the hexagonal pattern: plugins sit on the outside and talk to the application, and the application decides what to do.

The names of the two `pistachio_application` projects are still **provisional**.

| Repository | Project | What it holds |
| --- | --- | --- |
| Rootstock | `rootstock_core` | Plugin loading, services, events, settings and background tasks |
| Rootstock | `rootstock_ui` | The window, menus, ribbon and hot reload of UI plugins |
| Pistachio | `pistachio_core` | Pistachio's data types and interfaces, such as workspace, plate, mesh and toolpath |
| Pistachio | `pistachio_application` | Service plugin: workspaces, plates, parts and the STL library. No ImGui or OpenGL |
| Pistachio | `pistachio_application_ui` | UI plugin: 3D views and panels for those |
| Pistachio | `pistachio_kinetica` | Service plugin: Kinetica, which makes the toolpaths, see [Pistachio-Slicer](Pistachio-Slicer.md) |
| Pistachio | `pistachio_prusa` | Service plugin: slices a plate with PrusaSlicer, see [Pistachio-Profiles](Pistachio-Profiles.md#the-prusa-adapter) |
| Pistachio | `pistachio_abtest` | Service plugin: compares the two, see [Pistachio-ABTesting](Pistachio-ABTesting.md) |
| Pistachio | `pistachio_toolpath_visualization` | UI plugin: draws toolpaths |
| Pistachio | `pistachio_config` | UI plugin: the settings window |
| Pistachio | `pistachio_gcode_ui` | UI plugin: opens G-code files, see [G-code in the 3D view](#g-code-in-the-3d-view) |
| Pistachio | `pistachio_cli` | Command line program that loads only service plugins |

**Proposed** rules:

- Only projects ending in `_ui`, and the desktop program itself, may use ImGui or OpenGL.
- Rootstock code never includes Pistachio code. The build enforces this: `libs` is the only folder with our own code that it can include from. The one exception is the `ImGui` folder, which holds the theme and the image helper that belong to our build of ImGui, and moves with it in step 6.
- Rootstock stays in this repository until step 6. Moving it out is then mostly moving files. Two repositories now would mean changing both for many fixes.
- Plugins share types and interfaces through `pistachio_core`, and find each other's services through the registry. A plugin must not link to another plugin. The loader runs a copy of each plugin DLL, so a direct link would load the DLL a second time, with its own separate data.
- `pistachio_application` holds only workspace, plate, part and library services. Slicing and CAD get their own plugins, so it does not become the next `SlicerCorePlugin`.

### Separating Rootstock from Pistachio

This is step 5 in the [order of work](#order-of-work). Everything stays in this repository, and the app looks and works the same as before. It was done in three parts:

| Part | What moves | Status |
| --- | --- | --- |
| 1 | `rootstock_core`: the service registry, events, settings, background tasks and the loader for service plugins | Done |
| 2 | `rootstock_ui`: the window, menus, ribbon and the loader for UI plugins | Done |
| 3 | `Runtime`: the startup code in `core::Application` | Done |

Include Rootstock headers by their full path, such as `#include "rootstock/core/IEventBus.h"`. A service plugin exports `rootstock_create_service_module`, `rootstock_destroy_service_module` and `rootstock_get_service_manifest`, and declares them with `ROOTSTOCK_SERVICE_EXPORT`. For a UI plugin they are `rootstock_create_ui_module`, `rootstock_destroy_ui_module` and `rootstock_get_ui_manifest`, with `ROOTSTOCK_UI_EXPORT`.

The program passes what is its own to the window: the window title, the logo and the plugin files to skip (`WindowOptions` and `UiPluginRegistry::setExcluded`).

The C++ namespaces have not changed yet. Rootstock classes are still in `core`, `ports` and `adapters`, next to Pistachio's own. They should become `rootstock` before other people write plugins, so before step 6. This is parked together with step 6.

**`core::Application` is split in two.** It used to be both the framework's startup code and the owner of Pistachio's data. Now `core::Application` derives from `core::Runtime` (`libs/rootstock/core/Runtime.h`):

| `Runtime`, in Rootstock | `Application`, in Pistachio |
| --- | --- |
| Starting up and shutting down | The workspace and toolpath stores, the mesh cache |
| The service registry, event bus and task runner | The current model and the sketch document |
| Loading and saving the settings file | The settings for the theme, sketches and rendering |
| Loading the service plugins, for the app and for `pistachio_cli` | File loaders, exporters, and the slicer and sketch solver adapters |

`Application` adds its own part by overriding `registerSettings()`, `registerServices()` and `beforeShutdown()`. The desktop app also gives the runtime a `DesktopUi` (`libs/rootstock/ui/DesktopUi.h`), which owns the window and the UI plugins. Without one, the program runs without a window, as `pistachio_cli` does.

It is called `Runtime` because "application" now means something else, and "host" is already used for the window, menus and ribbon.

**The plugin interface has no Pistachio types.** `IUiModule` used to pass a `domain::DataContext`, which holds a Pistachio workspace, to every UI plugin. No plugin used it, because they get the workspace store from the service registry, so it is gone.

**The registry for 3D views stays in Pistachio.** `IViewportRendererRegistry` itself is general, but only Pistachio's views are in it, and Rootstock does not need it. It can still move later.

### Calls and events (Proposed)

Plugins bring everything to the application, by one of two routes:

| Situation | Route | Example |
| --- | --- | --- |
| A plugin wants something done | Call an application service, which returns a result or an error | "Slice this plate" |
| Something has already happened | Raise an event | "Slice finished" |

Slicing works this way (**done**). The Slice button used to raise an event, and if nothing was listening, nobody found out. Now there are two interfaces in `src/ports`:

- `ports::ISliceService`, in `pistachio_application`, is what the UI and `pistachio_cli` call. It checks if the plate can be sliced, and returns the reason if it can't: the plate or all its parts are hidden, or no slicing plugin is loaded.
- `ports::ISlicingEngine` is what a plugin that makes toolpaths implements. `pistachio_kinetica` is the only one so far. Of [the later steps](Pistachio-Slicer.md#kinetica-and-the-slicer-engine), only flow, speeds, temperatures and fan are built. The engine puts the toolpath in the toolpath store and raises `toolpathStore.updated`. A caller that wants the result for itself, such as an [A/B test](Pistachio-ABTesting.md), passes a callback, and then the toolpath store is not touched.

**Limit:** only one engine is used, the last one that registers itself. Choosing between several engines does not exist yet, and is needed for [a plugin for each type of printer](Pistachio-Slicer.md#one-plugin-for-each-type-of-printer). PrusaSlicer is not one of them: it is a `ports::IExternalSlicer`, which writes a G-code file and is only used from the command line.

### Where settings are registered

Each plugin registers the settings it owns when it loads, with their names and defaults. The settings file is read before that, and keeps its values.

The printer, toolhead, filament and print settings are saved as profiles in their own files, and each project picks the ones it uses. See [How profiles are stored](Pistachio-Profiles.md#how-profiles-are-stored).

| Settings | Registered by |
| --- | --- |
| The profile files, bed size, toolheads, filaments | `pistachio_application`, because they describe the printer and not one slicing plugin (`PrinterSettings.cpp`) |
| Layers, walls, speed, infill | `pistachio_kinetica` (`SlicerSettings.cpp`) |
| Editor > Optimizations, 3D view | `pistachio_application_ui` (`BuildPlateViews.cpp`) |
| Editor > Optimizations, STEP files | `pistachio_application` (`PartMeshLoader.cpp`) |
| Theme, sketch, rendering | `core::Application` |

## Splitting SlicerCorePlugin

`SlicerCorePlugin` did too much, so it is now split into `pistachio_application` and `pistachio_application_ui`. The goals were:

- Split it into a plugin for business logic (3D models, build plates and so on) and a plugin for the UI.
- Move the controllers inside `SlicerCorePlugin.cpp` into their own files, or into services.
- Get a headless command line working, to prove that the core works without ImGui or OpenGL.

### Where the code went

| Code in `SlicerCorePlugin` | Now in |
| --- | --- |
| Load, save, arrange, add parts, undo snapshots, `ModelInstanceFactory` | `pistachio_application` (**done**) |
| `FolderScanner`, `CachedFolderScanner` | `src/adapters/scanning`, with `FolderScanner` built into `pistachio_core` (**done**), because `domain/Project` uses it |
| `RecentWorkspaces` and the library scan | `pistachio_application` (**done**) |
| `NavigationManager` and `SelectionManager` (current project, plate and selected parts) | `pistachio_application` (**done**). The part under the mouse stays in the UI |
| Opening and creating workspaces | `pistachio_application` (**done**), with the dialogs left in the UI |
| The rest of the `SlicerCorePlugin` class, about 2,300 lines | `pistachio_application_ui` (**done**), in the files listed below |
| The scene renderers and layouts, `StlPreviewRenderer`, `StartupSplash` | `pistachio_application_ui` (**done**) |
| `BuildPlateRenderer`, `SlicerService`, `domain/Project`, `domain/BoundaryBox` | Not moved. Nothing uses them, so they are no longer built. The files stay in `SlicerCorePlugin` until Dave says to delete them |
| `SceneController` | Deleted. It was declared but never used |

### Keeping the core headless

`pistachio_core` and the service plugins build without ImGui or OpenGL (**done**). `CMakeLists.txt` no longer links either to the core, so using one there is a build error.

- **OpenGL drawing code** is in `src/adapters/rendering`: `RenderModel`, `AnimatedModel`, `PartEdgeRenderer` (the black edge lines on parts), `AxisArrows` (the X, Y and Z arrows on the plates), `PlatePlinths` (the sloped planes around the plates, with their names), `SceneShader` (the shader for parts and plates), `PlateReflection` (the parts mirrored in the plate), `SimplifiedParts` (which parts are drawn with fewer triangles), the camera, and interfaces such as `I3DViewportGLRender`. It is built into the UI plugins that use it.
- **ImGui helpers** such as `ColourUtils.h` are in `src/adapters/ui`.
- `IViewportRendererRegistry` is still in the core. It only stores pointers and needs neither library.

### Order of work

Steps 1 to 5 are done, and step 6 is parked. The app should build and work after every step.

`pistachio_application` is in `src/adapters/plugins/ApplicationPlugin`. It provides these services, which `pistachio_application_ui` calls:

- `ports::IWorkspaceService`: create, load, save, add projects and set [their profile](Pistachio-Profiles.md#the-profile-of-a-project), add, move, rename and hide parts, arrange, and give the plates [the size in the settings](#build-plate-size-and-grid). Arranging a plate moves the parts that do not fit to the other plates of the project, and adds a plate when none has room. Adding parts arranges the plate too. Opening a workspace does not: `load()` leaves every part where it was saved. Parts can also be added with a plate for each folder, see [Dropping several models](#dropping-several-models).
- `ports::ISliceService`: checks if a plate can be sliced and starts it, see [Calls and events](#calls-and-events-proposed).
- `ports::IWorkspaceHistory`: undo and redo, with a separate history for each workspace. It publishes `workspace.history.changed` after every change.
- `ports::INavigationService`: the current project, build plate and selected parts of each workspace.
- `ports::IRepositoryService`: the list of [git repositories](Pistachio-Library.md#in-the-code), and clone, fetch, pull, log and branches in the background. The git part itself is in the plugin `pistachio_git`.
- `ports::IStlLibrary`: the background scan of the repositories and folders, and the files found. It publishes `library.scan.finished` when a scan ends.
- `ports::IRecentWorkspaces`: the list of recently opened or saved workspace files, kept in the config.
- `ports::IMeshLodService`: simplified copies of meshes, only for drawing. See [Simplified parts](#simplified-parts-level-of-detail).

The first four take the workspace to work on, and build plates are passed by id. The STL library, the recent files and the simplified meshes are shared by all workspaces. With this, step 1 is done.

`pistachio_application_ui` is in `src/adapters/ui/plugins/ApplicationUiPlugin`. Each part of the UI has its own file:

| File | What it does |
| --- | --- |
| `ApplicationUiPlugin` | Creates the parts below and connects them to the menus, the ribbon and events |
| `ApplicationContext` | The services and stores that the parts share |
| `WorkspaceActions` | What the menus and buttons do: new, open, save, undo, arrange, add and move parts, slice |
| `PartMoveGizmo` | Handles to drag the selected parts over the plate |
| `PartSearch` | Finds parts by name for the search box of the parts panel |
| `PartsPanel` | The panel over the left side of the 3D view: the tree, the properties and the part preview |
| `ProfilePanel` | The panel next to it: the profile of the current project, its overrides and the Slice button |
| `AssemblyPanel` | The panel of the assembly view: the printer, and the toolheads and mods that fit on it |
| `FloatingPanel` | What these panels share |
| `AssemblyGLRender` | The 3D scene of the assembly view |
| `BuildPlateViews` | The 3D scenes, their camera, and switching between them |
| `BuildPlateViewport` | The "Build Plate" window: draws the view with the panels on top, and handles the mouse |
| `CameraGizmoOverlay`, `MultiPlateMinimap` | Drawn on top of the viewport |
| `PlateCycler` | Switching plates with Ctrl+Q |
| `StartupSplash` | The startup splash screen, with the tabs Workspaces and Repositories |
| `RepositoriesTab`, `ReadmeText` | The Repositories tab, and the README in it |
| `DistributePartsDialog` | Asks how to spread several dropped models over the plates |
| `ModalPanel` | The panel that blocks the rest of the app, used by the splash screen and the dialog |

1. **Move the services** (done) into `pistachio_application`, behind interfaces in `pistachio_core`. The interfaces take a workspace from the start, as described in [Several workspaces at once](#several-workspaces-at-once).
2. **Clean the core** (done) so that `pistachio_core` and the service plugins build without ImGui or OpenGL.
3. **Build `pistachio_cli`** (done), which opens a workspace, arranges a plate and slices it. See [Command line](#command-line).
4. **Split the UI class** (done) into separate files and rename the plugin to `pistachio_application_ui`.
5. **Separate Rootstock** from Pistachio code inside this repository (done). See [Separating Rootstock from Pistachio](#separating-rootstock-from-pistachio).
6. **Move Rootstock** to its own repository, after the namespace change. Parked (**from Dave**).

This replaces steps 5 to 7 of the July plan below, and its names `pistachio_slicer_service` and `slicer_editor`.

**Open question:** are `pistachio_application` and `pistachio_application_ui` the final names?

## Parts panel

The parts panel floats over the 3D view, on the left with a margin, and the scene shows through its background:

- It is a child window of "Build Plate", so it is always on top of the scene and moves with the window.
- Clicks, drags, the wheel and drops on the panel do not reach the scene. `BuildPlateViewport` only uses the mouse while its own window is hovered, which also covers any other window in front of it.
- The layer sliders, their checkboxes, the mini-map and the camera gizmo go beside the panel, not behind it. The mini-map is under the button that switches the view, and the camera gizmo is in the bottom left corner, close to the panel (both **from Dave**). The layer sliders stop above the gizmo.
- The plates are kept beside the panel too. The camera aims at the middle of the space next to it (`CameraState::centerShiftX`, a shift of the projection), and zoom to fit uses the size of that space. The scene itself is still drawn behind the panel.
- Plates that are zoomed to fit stay so when the panel opens, closes or changes width, or when the window changes size (`BuildPlateViews::setViewArea()`). After the user has moved the camera, only the aim moves. Panning or zooming in can still put a plate behind the panel.
- Its right edge can be dragged to change the width. The width is not saved.
- The tree has scroll bars when it does not fit.
- The tree shows all projects of the workspace, then **New project**, and then the STL library, which all projects share. The 3D view shows the plates of the current project.

**The search box** above the tree finds parts by name (**from Dave**), and is in `PartSearch`:

- The search starts at two characters. A part is found if its name has that text anywhere in it, in capitals or not.
- It looks at the parts on all plates of all projects, the [nested parts of a STEP or 3MF file](#nested-parts-of-a-step-or-3mf-file) and the files in the STL library.
- The tree then only shows the parts that were found, with the projects, plates, folders and assemblies they are in. Those are not searched by name themselves, except assemblies, because they are parts too. The numbers behind plates and folders still count everything in them.
- Everything found starts open. After the search, the tree is open and closed as it was before.
- Searching only changes what the tree shows. Rows that are left out keep their selection, and the 3D view and slicing are not affected.
- **The eye button**, to the left of the X, hides all found parts, or shows them if they are all hidden (**from Dave**). It does the same as their [tickboxes](#hiding-parts-and-plates), for every part with the text in its name, on all plates of all projects, also where the tree is closed. Each press is one undo step (`setPartsVisible()`). Files in the STL library can't be hidden, so with only those found the button is off.
  - A found part inside a hidden assembly or on a hidden plate stays out of sight until that is shown too.

**Properties**, below the tree, are those of what was clicked last:

- **A part on a plate**, clicked in the tree or in a 3D view, has **Part Properties**: its name, the plate it is on, its location and its size (**from Dave**).
  - **Location** is the middle of the part in X and Y, measured from the front left corner of the plate, where the axis arrows are. It is not `Transform::position`, which places the origin of the STL file, and that can be anywhere. The plate and the location follow the part while it is dragged (`BuildPlateViews::dragMoves()`).
  - **Size** is the box around the part along the X, Y and Z of the plate, with its rotation and scale (`domain::v1::boundsOnPlate()`).
  - **X and Y can be typed** (**from Dave**). The part moves when the box loses the focus, or on Enter, and Esc cancels. Each is one undo step. The part stays on its plate, also when the location is beside it, and Arrange does not run.
  - The name can be changed. That is one undo step (`IWorkspaceService::renamePart()`), done when the text box is left. An empty name is not used.
  - With several parts selected, only their number is shown.
- **A file in the STL library** has **Asset Properties**. Clicking a file deselects the parts on the plates.

The preview at the bottom is always of the library file that was clicked last.

"Build Plate" has no tab bar, title or close button. It docks itself in the host's main area (`IGuiHost::mainDockspaceId()`) every frame, so it always fills the space below the ribbon, whatever `imgui.ini` says. The 3D view starts right at the border line of the app window, without a gap. Nothing can be docked over it, because without tabs there would be no way back to the 3D view.

## Profile panel

The profile panel floats over the 3D view like the parts panel, to the right of it, or on the left if the parts panel is closed. It shows [the profile of the current project](Pistachio-Profiles.md#the-profile-of-a-project), and settings can be [overridden](Pistachio-Profiles.md#overriding-settings) there for this project.

- **Slice** at the bottom does the same as the button in the ribbon: it slices the current plate. A value that is still being typed counts.
- **Profile** in the ribbon opens and closes the panel. It is open until it is closed for the first time, and the app remembers this.
- The plates and the controls on the left go beside both panels. With both open, each can take up to 36 % of the width of the view. In a small window that leaves little room for the plates.
- What the two panels share is in `FloatingPanel`: the see-through background, title, close button and the edge that changes the width.

## Dropping several models

Models can be dragged onto the build plate from the parts panel or from Windows Explorer, see [Files from Windows Explorer](#files-from-windows-explorer). Dropping one STL or STEP file adds it to the current plate. Dropping more than one opens a dialog first (`DistributePartsDialog`), which asks how to spread them over the build plates:

- **Fit to any plate** (the default) adds them to the current plate and arranges it. What does not fit goes to the other plates, and a new plate is added when none has room.
- **One plate for each folder** makes a plate for every folder that directly holds some of the dropped files, nested folders included. A plate only gets parts from its own folder.
  - The plate is named after the folder. If a plate for another folder has that name, the parent folder is put in front, as in `Skirts/Deep`.
  - Parts that do not fit go to further plates for the same folder, named `Skirts 2`, `Skirts 3` and so on.
  - Plates already in the project are not changed, except that an empty plate is used for the first folder if it is the project's only one.
- **Create a new workspace** can be ticked with either choice. The models then go into a new workspace.

**OK** adds the models and then shows all plates. **Cancel** adds nothing. Enter and Esc do the same. The whole drop is one undo step.

The dialog only asks. `WorkspaceActions::distributeParts()` acts on the answer, and the logic is in `ports::IWorkspaceService` (`addParts()` or `addPartsByFolder()`, which both arrange).

**Current limit:** the app has one workspace open at a time, so a new workspace replaces the open one. Undo brings it back until the app closes. This changes with [Several workspaces at once](#several-workspaces-at-once).

### Files from Windows Explorer

STL, [STEP](Pistachio-STEP.md#opening-step-files) and [3MF](Pistachio-3MF.md#opening-3mf-files) files can be dragged from Windows Explorer onto the build plate. They do not have to be in the STL library folder. One file is added to the current plate, and more than one opens the dialog above.

- `ImGuiHost` gets the files from GLFW and hands them to `ContributionRegistry` for one frame. `BuildPlateViewport` takes them if the mouse is over the 3D view, and `ApplicationUiPlugin::dropFiles()` keeps the STL, STEP and 3MF files. A drop anywhere else, or while the splash screen or the dialog is open, does nothing.
- Dropped folders and other kinds of files are ignored. If nothing else was dropped, a notice says that only STL, STEP and 3MF files work. Files that no model can be read from are listed in the notice too.
- A part whose file is not in the STL library keeps the path of the file in the workspace, as `fileLocation`. Opening the workspace looks in the library first and then at that path. The file has to be unchanged, because a part is identified by the hash of its file. If it was moved or changed, the part stays in the workspace but is not shown.
- The number of copies comes from the file name, as for library files: `clip_x2.stl` adds two. A number after a digit is a size, so `bracket_20x40.stl` adds one.

Windows blocks drops from Explorer onto a program that runs as administrator, for example when it is started from a Visual Studio that runs as administrator.

## Build plate size and grid

The build plates of a project have the size set by **Bed Size X** and **Bed Size Y** of [its printer](Pistachio-Profiles.md#the-profile-of-a-project), in Settings under Printers (`printer.Settings`, `bed.size.X` and `bed.size.Y`). The size belongs to the printer profile and is not saved in the workspace file. The repository's `pistachio.config.json` still has 350 x 350 mm, which the first printer starts with if there is no printer profile file, and the default without a setting is 250 x 250 mm. Sizes are limited to 20 to 2000 mm. **Bed Size Z** (`bed.size.Z`, 300 mm by default) is the height above the plate that the printer can use, read by `ports::buildHeight()`.

- **One place reads the setting:** `ports::bedSize()` in `src/ports/BedSize.h`.
- **The plate model is made to that size.** `attachBuildPlateModels()` in `pistachio_application` loads `Assets/STL/BuildPlate.stl` and moves its right and back sides, so the bevelled edges keep their shape. Arrange, zoom to fit, the all-plates view and the mini-map all measure this model, so they always agree with the plate on screen. The toolpath view makes the same model from the same setting. Both use `loadBuildPlateModel()` (`src/adapters/loaders/BuildPlateMesh.h`).
- **A new size shows straight away.** `BuildPlateViews` calls `ports::IWorkspaceService::updateBedSize()` every frame, except while a value is being dragged or typed. Settings changes raise no event yet.
- **Parts keep their distance to the front left corner.** On a smaller plate some can hang over the edge until Arrange is pressed.

The plate shows grid lines every 40 mm, starting at the front left corner, where parts have position 0, 0. If the size is not a multiple of 40, the last cells are smaller: at 350 mm the last one is 30 mm. The lines are calculated in the shader (`src/adapters/rendering/SceneShader.h`, used by all 3D views) and not read from an image, so they stay sharp at any zoom and fit any size.

The top of the plate is a little shiny. It reflects a soft light, which moves over the plate as the camera turns, and faintly mirrors the parts that stand on it. `PlateReflection` (`src/adapters/rendering`) first draws the parts upside down into a picture of half the size, and `SceneShader.h` mixes that picture into the plate. So parts are drawn twice per frame, unless the camera is below the plate or the all-plates view is the lighter one, see [Lighter all-plates view](#lighter-all-plates-view). The strength, blur and fade are constants in `SceneShader.h`.

When the camera goes below the plate, the plate becomes see-through, so that the bottom of the parts shows. It fades over the first 40 mm. The plate is then drawn last, by `drawSeeThroughPlate()` in `SceneShader.h`, and has no grid or reflections. This works in all 3D views. The lines of a toolpath only have a top side, which the toolpath view then draws from below too.

Three arrows start at position 0, 0, 0 and show where the axes point: X is red, Y is green and Z is blue. They are 50 mm long on every plate size. They are only drawn (`src/adapters/rendering/AxisArrows.h`), so they cannot be selected, arranged or sliced.

A glass box shows the build volume of a plate: Bed Size X by Y, and Bed Size Z high. It is off by default. **Views > Build Volume** shows it on every plate, and is saved in `pistachio.config.json` (`pistachio.UI`, `views.buildVolume`). While it is off, the box still appears in red on a plate that a selected part hangs over, see [Moving parts](#moving-parts). `BuildVolume` (`src/adapters/rendering`) draws it last in both 3D views, with a thin haze that gets denser the further you look through the box, a shine on the sides and lines along the edges. Parts hide the haze behind them, so they keep their own color. The box is only drawn, so it does not get in the way of the mouse. A new height shows straight away. The toolpath view does not have the box.

Every plate stands on a **plinth**, in all 3D views: four planes that slope down and out from the bottom edges of the plate at 35 degrees and meet at the corners. The front one has the name of the plate in purple Arial. "In front" is the side that is nearest in the default view.

- **Look:** the plinth has the color of the plate, also when the plate is blue because it is active, and the same soft light and mirrored parts. The shader code for this is shared (`k_plateSurfaceGLSL` in `SceneShader.h`). The name is dark purple on a silver plate and light purple on a blue one, because the purple of the parts is hard to read on both.
- **Size:** the planes are 46 mm deep along the slope. A name that is wider than the plate wraps onto more lines, and only the front plane gets deeper. After three lines the name is cut off with dots. With these limits plinths never touch in the all-plates view. The rows there are 200 mm apart, so that a plate does not hide the plinth behind it.
- **Code** (`src/adapters/rendering`): `FontFace` reads `arial.ttf` from the Windows fonts folder with FreeType and turns the name into a picture. `PlatePlinths` draws the planes and puts that picture on the front one, with its own shaders. All sizes are constants in `PlatePlinths.h`. The form is described by `PlatePlinths::Face` only, so a 3D model can replace the planes later.
- **Cameras** include the front plane when they zoom to fit. From below, the plinth is see-through like the plate, except planes whose outside faces the camera.
- On a computer without Arial the plinths have no names.

**In the toolpath view**, `ToolpathPlate` (in the toolpath view plugin) draws the plate, the arrows and the plinth with the same code, at the same place on the screen. The differences:

- The plinth has the name of the plate that was sliced, or of the G-code file. It comes with the toolpath, from `ToolpathStore::name()`. It has only one line and ends with dots if it is longer.
- The plate reflects the light, but not the toolpath. That would mean drawing every line twice.
- The plate does not come from the workspace, so it also shows when there is none, or when the plate is hidden.
- The near plane of the camera is further away, at 1 % of the camera distance. Otherwise the depth buffer cannot tell the first layer from the plate.

In the default view, X runs from front to back on the screen and Y from left to right.

**Current limit:** nothing checks the build height, and slicing does not check the plate size. A selected part that hangs over the edge brings up a red glass box, see below, but can still be sliced.

## Switching between one plate and all plates

Three buttons at the top centre of the 3D view choose what it shows. The **Views** menu has the same three.

| View | Shows | Keys |
| --- | --- | --- |
| **Plates** | The build plates of the project, one or all | Ctrl+1 |
| **Toolpath** | What was sliced, or a [G-code file](#g-code-in-the-3d-view). Off until there is one | Ctrl+2 |
| **Assembly** | A printer with one of the [toolheads that fit on it](Pistachio-Mating.md#in-the-app), and any number of mods. It has its own panel and camera, and nothing to do with the workspace | Ctrl+3 |

**Plates** goes back to one plate or all plates, whichever was shown before.

With the plates shown, a fourth button, centered under the three, switches between the one-plate view and the all-plates view. It is named after the view that a click goes to: **Multi view** or **Single view**. **Toggle View** in the ribbon does the same. From the other two views, **Toggle View** goes to all plates.

- **Loading a workspace** always ends in the all-plates view, zoomed to fit every plate.
- **During the change to one plate**, a second click turns back to all plates.
- **In a narrow window**, the buttons move beside or below the checkboxes of the toolpath view.

`BuildPlateViewport::renderViewSwitcher()` draws the buttons, and `BuildPlateViews` switches.

## G-code in the 3D view

**File > Open G-code** shows the toolpaths of a G-code file in the 3D view, each kind of line in its own color, and a small window with the slicer, layers, print time and filament. The sliders on the left choose which layers are shown, and a panel beside them which kinds of line.

- **The plugin:** `pistachio_gcode_ui` (`src/adapters/ui/plugins/GcodeUiPlugin`) has the menu item, the file dialog and the small window. It reads the file on a background thread with `GcodeToolpathLoader`, the same reader as the [A/B tests](Pistachio-ABTesting.md).
- **Drawing it:** the plugin puts the toolpath in the toolpath store and raises `toolpathStore.updated`, like a slicing engine does. The existing toolpath view draws it, so our own slices and G-code always look the same.
- **One toolpath at a time:** opening G-code replaces the slice that is shown, and slicing replaces the G-code. The build plates and the workspace do not change. The name of the file is on the plinth.
- **The camera:** from the all-plates view it moves to one plate. `BuildPlateViews::showToolpath()` does this for our own slices too. A new toolpath always starts with all of its layers shown.
- **Kinds of line:** the panel has a row for each kind in the toolpath, with its color, its description and a tickbox. **Hide all** and then one tick shows a single kind. The choice stays when another toolpath is opened or sliced, until the app closes. Only drawing changes. `ToolpathLineKinds.h` in the toolpath view plugin has the colors and descriptions, and works for our own slices too.
- **Tickboxes at the top:** **Show Ribbon** shows the lines, and **Show Mesh** the parts they were sliced from, see-through so that both can be compared. With **Solid Shading** the parts are solid. Show Mesh is off at the start. It is greyed out for a G-code file, which has no parts. The parts come with the toolpath, from `ToolpathStore::parts()`, so they stay as they were when they were sliced. `ToolpathParts` draws them, always at full height, whatever the layer sliders say.
- **If a file can't be read**, the small window says why.

The colors are the ones of PrusaSlicer's own preview, so that the two are easy to compare:

| Color | Lines |
| --- | --- |
| Orange | Outer walls |
| Yellow | Inner walls |
| Blue | Overhanging walls |
| Dark red | Infill |
| Purple | Solid infill |
| Red | Top solid infill |
| Light blue | Bridges |
| Salmon | Ironing |
| White | Gap fill |
| Green | Support |
| Dark green | Support interface |
| Teal | Skirt and brim |
| Light green | Wipe tower |
| Grey | Anything else |

Kinetica makes outer walls, inner walls, infill, solid infill, top solid infill and bridges so far. An A/B test counts top solid infill and bridges as solid layers, and support interface as support.

**Current limits:** only text G-code from PrusaSlicer can be read. Prusa's binary `.bgcode` files, which the CORE One profile makes by default, have to be converted to text first. PrusaSlicer 2.7 and later could do that in its File menu, which has not been checked in 3.0. Travel moves are not shown. The plate has the bed size of the current project's printer, not the one in the file.

## Lighter all-plates view

With many parts, the all-plates view can get slow. **Lighter all-plates view** in Settings, under Editor > Optimizations, leaves out what costs the most there. It is on by default (`pistachio.Optimizations`, `allPlates.lightweight`), and a change shows straight away. **Save** in the settings window keeps it for the next start.

- **No parts mirrored in the plates.** The reflection draws every part a second time and blurs the picture for each pixel of the plates. The soft light on the plates stays.
- **Black edge lines only on selected parts.** The lines of all parts are about half of what the graphics card has to calculate for the shapes.

Only drawing changes: selecting, moving and slicing parts work the same. The one-plate view always has the full look, so the reflection and the lines appear at the end of the zoom to one plate. `BuildPlateViews::update()` reads the setting, and `MultiPlateSceneGLRender::setLightweight()` applies it.

## Simplified parts (level of detail)

In the all-plates view, parts that are small on screen are drawn with a **simplified mesh**: a copy with far fewer triangles. 42 Voron parts went from 770,000 to 36,000 triangles, about 5%, in 0.3 seconds. **Simplified parts in the all-plates view** in Settings, under Editor > Optimizations, turns it off (`pistachio.Optimizations`, `allPlates.simplifiedParts`, on by default). It works with and without the [lighter all-plates view](#lighter-all-plates-view).

- **Making them:** `ports::IMeshLodService`, in `pistachio_application`, simplifies each mesh once, on its own thread, the first time the all-plates view needs it. All copies of a part share the result. Until it is ready, the original is drawn. `MeshSimplifier` does the work with the meshoptimizer library. The surface may move by about 0.25 mm (`k_maxError`). That is an estimate by the library: in tests it was up to twice as much in a few places.
- **Choosing:** `SimplifiedParts` (`src/adapters/rendering`) decides for each part and frame. A part is drawn simplified while those 0.25 mm are less than half a pixel on screen, so zooming in brings the original back. The black edge lines and the mirrored parts follow the same choice.
- **In the assembly view**, `AssemblyGLRender` uses the same service while the camera moves, and from far away. See [Mating](Pistachio-Mating.md#in-the-app).
- **Only for drawing:** slicing, the one-plate view, and clicking on parts always use the original. The simplified meshes are never put in the `ModelCache`, so the slicer cannot pick one up.
- **Only in memory:** nothing is saved to disk. A simplified mesh is dropped when its original is no longer loaded.

## Parts outside the view

Both 3D views skip the parts that are outside the view, so zooming in on a few parts is faster than showing all of them. This is always on, because the picture is the same. `AnimatedModel::isInView()` checks the box around each part in every frame, with `domain::v1::isBoxInView()`. The mirrored parts are always drawn, because a plate can show the reflection of a part that is outside the view.

## Moving parts

Selected parts have handles in both 3D views: a red arrow to drag them along X, a green one along Y, and a blue square for both at once. The height does not change. With several parts selected, the handles are in the middle of them and they move together. Hidden parts do not move.

- **Handles:** drawn by ImGuizmo (`external/ImGuizmo`), used in `PartMoveGizmo`. It gets a camera in plate coordinates, so the distances it shows are along the X and Y of the plate.
- **During a drag** only the 3D views change. The workspace changes when the mouse button is released, through `ports::IWorkspaceService::moveParts()`, so a drag is one undo step, also if it changes the plate.
- **Over the edge:** a plate has a red glass box while a selected part on it is not completely above the plate, also during the drag. `domain::v1::isOnPlate()` (`src/domain/PlateFit.h`) compares the box around the part with Bed Size X and Y. That box includes the rotation and scale of the part. Parts that are not selected or are hidden do not count, and neither does the height.
- **To another plate:** in the all-plates view, a part goes over to another plate as soon as the box around it enters that plate. During the drag only the red box shows this. When the mouse button is released, the part moves to the other plate in the workspace and the tree, at the place where it was dropped, and that plate becomes the current one. Arrange does not run.
  - A big part can be over two plates at once. It belongs to the one it entered last, or to the one that is left when it leaves the other. Between plates it stays with the last one.
  - Of several selected parts, each goes to the plate that its own box enters.
  - `MultiPlateSceneLayout::updateDragTarget()` decides this. Parts never go to a hidden plate.

Opening a workspace does not run Arrange (**from Dave**), so parts stay where they were saved.

**Current limit:** adding parts runs Arrange on the plate they are added to, which replaces the positions that were set there by hand, dragged or [typed](#parts-panel). Arrange also ignores the rotation and scale of a part.

## Hiding parts and plates

Every build plate and every part on it has a tickbox in the tree of the parts window. Unticking it hides the plate or part and leaves it out of slicing. It stays in the workspace, and its name turns grey. The arrow in front of a plate's tickbox only expands or collapses its list of parts. Plates start expanded, and this is not saved.

- **State:** `BuildPlate::visible` and `ModelInstance::visible`, changed through `setPlateVisible()` and `setPartVisible()` of `ports::IWorkspaceService`. Each change is one undo step. `setPartsVisible()` changes any number of parts and nested parts in one step, for the eye button of the [search box](#parts-panel). The workspace file has `"visible": false` for what is hidden, and nothing for the rest.
- **A hidden plate hides everything on it.** The parts keep their own tickboxes, so they come back as they were when the plate is shown again.
- **All-plates view:** the plates are laid out as if the hidden ones were not there, also in the mini-map. The camera zooms to fit whenever a plate comes or goes, also by undo.
- **One-plate view:** if the current plate is hidden, the view is empty except for a message and a **Show plate** button. Ctrl+Q skips hidden plates.
- **Slicing** a hidden plate, or one with only hidden parts, shows a notice instead. `pistachio_cli --slice` stops with an error.
- **Arrange** never moves parts to a hidden plate. Hidden parts are arranged with the others and keep their room on the plate.
- **Adding parts** to a hidden plate shows it again.

### Nested parts of a STEP or 3MF file

A STEP file can be an assembly: a tree of parts, with a name and a place for each. A 3MF file can hold several objects in the same way. That tree shows under the part, with a tickbox for every part in it. It starts collapsed. STL files have no nested parts, and no arrow.

- **They stay together.** On the plate it is still one part, so nested parts can't be moved or selected on their own, except for those that were extracted, see [components](#components). Clicking one selects the whole part. Hiding one never moves the others: each keeps its place in the assembly, even if nothing is left under it.
- **Hiding a nested part** also hides the parts in it. Those keep their own tickboxes, as on a hidden plate.
- **Names** are the part names from the CAD program, or the object names from the slicer. A part with several bodies lists them as Body 1, Body 2 and so on. If the whole file is one assembly, the part on the plate stands for it.
- **Extracting:** the right mouse button on an object or a nested part [saves it as files of their own](Pistachio-Library.md#extracting-nested-parts).
- **State:** `ModelInstance::hiddenParts` has the places of the hidden ones in `Mesh::parts`, and is changed through `setNestedPartVisible()`. In the workspace file it is `"hiddenParts"`, and only there if something is hidden. The places stay right because a workspace only accepts the exact file it was saved with.
- **In the mesh,** `Mesh::parts` lists every nested part directly followed by the parts in it, and the triangles are in that same order. So a part with all that is in it is one range, in `Mesh::partRanges`. `visibleRanges()` in `domain/MeshParts.h` turns the hidden parts into the ranges that are left, for drawing, edge lines, clicking and slicing. The simplified meshes have the same list with their own ranges.
- **The size, Arrange and the plate check** still use the whole part, as if nothing is hidden.

**Current limit:** Kinetica starts the first layer at the lowest point that is still visible. If only parts higher up are left, there is nothing under them, and no support is made.

### Components

**From Dave:** a nested part that was [extracted](Pistachio-Library.md#extracting-nested-parts) can be selected, moved, and hidden or shown on its own. The parts tree shows that it was extracted, with "(Component)" behind its name.

- **What is a component:** every part in the list of extracted parts that still has its file, also if it was extracted earlier or from another workspace. A part that was moved stays a component, also on a computer that does not have the file.
- **Selecting:** a click on it in the 3D view or in the tree. Clicking the object in the tree selects all of it. Once everything in an object is extracted, that is the only way to select the whole object.
- **Moving** works as for any part, with the handles or by typing the location, and can be undone. Components and other parts inside it move with it. Moving the object moves all its components.
- **It stays on the plate of its object.** Dragged over another plate, it is only beside its own. Moving the object does change the plate. **Proposed:** give a component a plate of its own.
- **It keeps its height** in the object, so a part from the top of an assembly stays in the air. **Proposed:** a command that puts it on the plate.
- **Slicing** uses the new places. **Arrange** keeps the components where they are in the object, and makes room for them.
- **The extracted file does not change.** Its place in the list is still the one from the source model.
- **State:** `ModelInstance::movedParts` has how far each one was moved in X and Y. In the workspace file it is `"movedParts"`, and only there if something was moved.
- **In the code:** `meshPieces()` in `domain/MeshPieces.h` splits an object into its components and the rest. The 3D views, both slicing engines and arrange use it. The id of a component is the one of its object with the number of the part, from `componentId()`. `ports::IPartFileCache::extractedParts()` says which parts were extracted.
- **Speed:** each component is drawn on its own. 2,000 of them took 13 ms more per frame in a test without a graphics card.

## Command line

`pistachio_cli` runs Pistachio without a window. It uses `pistachio_core` and the service plugins, and loads no UI plugins, ImGui or OpenGL. It opens a workspace, arranges and slices one plate, and saves the workspace or the toolpath. It can also slice the plate with PrusaSlicer, and [compare the two slicers](Pistachio-ABTesting.md#running-a-test) for one plate or a folder of models. The code is in `src/cli/main.cpp`.

```
build\bin\Release\pistachio_cli.exe example-workspace.json --plate "Plate 1" --arrange --toolpath plate1.bin
```

- Run it from the repository folder, like the app. The settings and the build plate model are found there. `--help` lists the options.
- It scans the STL library first, because a workspace finds its parts there by file hash. Parts from elsewhere are found by the path saved with them. `--library` uses only that folder for that run, and not the repositories and folders on the list.
- `--add part.step` adds an STL, [STEP](Pistachio-STEP.md#opening-step-files) or [3MF](Pistachio-3MF.md#opening-3mf-files) file to the plate and arranges it. Use it once for each file.
- `--extract` saves the [nested parts](Pistachio-Library.md#extracting-nested-parts) of the STEP and 3MF files on the plate as files of their own.
- `--resolve printer.step` finds [every toolhead and mod that fits on a printer](Pistachio-Mating.md#what-is-built), instead of opening a workspace. `--with` says where to look.
- It never changes `pistachio.config.json`. It creates the [profile files](Pistachio-Profiles.md#how-profiles-are-stored) if they are missing, and does update the scan results in `.cache`.
- Results go to stdout and errors to stderr. The exit code is 0 if everything worked, 1 if something failed, and 2 for a wrong command line. It stops with an error if a part is missing or is bigger than the plate.
- The toolpath is saved in Pistachio's own binary format, or as JSON if the file name ends in `.json`. JSON is only practical for small parts: plate 1 of the example workspace gives a 572 MB file.
- It cannot write G-code until that slicer phase exists.

To make this possible, `Application::initialize()` registers the core services itself and no longer needs a UI adapter.

**Limits:**

- `ports::ISliceService` says straight away why a plate can't be sliced. If slicing fails later, only a caller that passes a callback gets the reason, as the A/B test does. Otherwise it is only in the task list of the app and in the log, so `pistachio_cli --slice` needs `--verbose` to show it.
- There are no automatic tests yet that use it. A small test part in this repository would let them run without the Voron-2 repository.

**Proposed:** more commands, automatic tests, and an MCP server that uses the same services. See [Pistachio-Automation](Pistachio-Automation.md).

## Several workspaces at once

Pistachio should become a multi-document app. That means having several workspaces open at once, so in this section a document is a workspace. A workspace can already hold several projects, each with its own plates.

This is a major change, because the app assumes one open workspace today. `IApplication` is not the problem, since it only gives access to services. The assumption is in these places:

- `Application` owns one workspace store, one toolpath store, one current model and one sketch document.
- The two stores are registered once for the whole app, so every plugin gets "the" workspace and "the" toolpath.
- Events do not say which workspace they are about.
- `pistachio_application_ui` shows one workspace. The undo history and selection behind it are already kept separately for each workspace, in `pistachio_application`.

**Proposed:** split the state in two.

| Shared by the application | One per open workspace |
| --- | --- |
| Settings | Projects, plates and parts |
| Task runner | Toolpath |
| Event bus | Undo history |
| STL library and mesh cache | Selection |
| Plugins | File path and unsaved changes |

A workspace manager tracks the open workspaces and which one is active. New interfaces take a workspace from the start, for example "slice this plate in this workspace", while the app still opens only one. Opening several is then a smaller step later.

**Done so far:** the interfaces in `pistachio_application`, the slicing engine and the A/B tests all take the workspace to work on. The workspace manager, a toolpath for each workspace, and events that name their workspace are not built.

## Mesh cache and folder scanner

These exist to make STL files fast to load, and to let a build plate show many copies of a model while only one is held in memory.

- **Folder scanner:** finds the STL, STEP and 3MF files in a folder and hashes them. `CachedFolderScanner` saves the results in `.cache` and only hashes a file again if its size or modified time has changed.
- **`ModelCache`:** holds the library's file list and the loaded models and meshes. Each part on a plate refers to its model by file hash.

The cache is shared by the whole app today. It has some limits:

- Meshes are stored by file path and models by file hash. Two identical files in different folders can therefore be loaded twice.
- Nothing is removed, so memory only grows.
- Only `getModel()` takes the lock. Other code reads and writes the maps directly, which is not safe while a slice reads them on another thread.

**Open question:** with several workspaces open, should the cache belong to each workspace or to the whole application?

**Proposed:** keep one cache and one library scan for the whole application.

- Cached meshes are read-only. Editing a part's shape makes a new mesh.
- Each workspace stores only which parts it uses, with their position, rotation and count.
- Meshes are stored by file hash, so identical files share one copy.
- A mesh is released when no open workspace uses it, perhaps after a delay.
- The cache loads files itself, behind an interface, and handles its own locking.

The slicer would keep a second cache, of parts that are already cut into layers. See [Pistachio-Slicer](Pistachio-Slicer.md#preparing-parts-early).

## When a plugin crashes

Plugins run inside Pistachio's own process, so one bad plugin can close the whole app. Background tasks catch C++ exceptions. Loading and drawing a plugin do not, so an exception there ends the app. A bad memory access cannot be recovered from safely in the same process.

**Proposed:** three layers of protection.

1. **Catch exceptions** around every call into a plugin, then disable that plugin and show an error.
2. **Autosave** each open workspace and offer to recover it after a crash.
3. **Run risky plugins in a separate process**, starting with slicers. If one crashes, only that slice fails. PrusaSlicer already works this way, through its command line. UI plugins stay in the app, because they draw into its window.

The third layer affects the design now. If a slicer takes a plain copy of the plate and settings and returns a plain toolpath, the same interface works inside or outside the app. The cost is copying large meshes to the other process. Today `ISlicingEngine` gets the open workspace itself and reads the plate from it on another thread, so it is not ready for this.

---

# Pistachio Service Architecture Refactor

Status: steps 1 to 3, 5, 6 and the event bus are done, and 7 partly. Step 4 is not finished. See [Where the refactor stands](#where-the-refactor-stands).
Owner: Dave
Last updated: 2026-07-31, except the status line, this note and the open items

> The plan below is kept as written in July 2026, and some details are now out of date. The ImGui-free part of `SlicerCorePlugin.cpp` has since moved to `pistachio_application`.

## Why

Two goals are driving this:

1. **Headless mode** — run `pistachio_core` plus a set of `IServiceModule`
   plugins (slicer logic, asset library, etc.) with **no** `IUiModule`
   plugins loaded at all. No ImGui, no GLFW window, no render loop. This
   becomes the test harness for exercising the slicer service directly.
2. **Clean separation of UI from logic** at the *plugin* level, so a
   `slicer_editor` UI plugin can exist alongside (or be swapped for) other
   UI plugins, all talking to the same underlying services.

### Confirmed starting point

`pistachio_core`'s CMake target is **already** ImGui-free today — verified
directly against the CMakeLists source list, not assumed:

```
add_library(pistachio_core SHARED
    ${DOMAIN_SOURCES}
    src/core/Application.cpp
    src/core/ConfigStore.cpp
    src/core/TaskRunner.cpp
    src/adapters/rendering/OcctRenderer.cpp
    src/adapters/loaders/...
    src/adapters/exporters/...
    src/adapters/persistence/...
    src/adapters/slicers/planarSlicer.cpp
    ${SOLVER_SOURCES}
)
```

None of `adapters/ui/*` is in this list. `ImGuiHost.cpp`, `ImGuiAdapter.cpp`,
etc. compile into the main executable or into `pistachio_ui`, never into
`pistachio_core`. The `adapters/ui/` folder living next to
`adapters/loaders/` etc. in the source tree is a **folder layout**
observation, not a build-dependency one — the real separation already
exists at the target level.

**What still needs work is entirely at the plugin/adapter layer:**
1. `SlicerCorePlugin.cpp` mixes logic and UI in one file (see breakdown
   below).
2. `ContributionRegistry` is ImGui-coupled by design (documented in its own
   header comment: "Include in ImGuiHost.cpp only — depends on ImGui").

### Confirmed shape of `SlicerCorePlugin.cpp` (1,485 lines)

Checked directly — the file is already halfway split, just not physically:

| Range | Contents | ImGui calls |
|---|---|---|
| Lines 1–575 | `SceneController`, `SnapshotCommand`, `TestCommand`, `IWorkspaceService`/`WorkspaceService`, `ISlicerService`/`SlicerService` | **0** |
| Lines 576–1485 | `SlicerCorePlugin` (`IUiModule`): `onLoad`, `render`, tree view, properties panel | **118** (all of them) |

`BuildPlateRenderer.cpp/h` (2,677 + 436 lines) is unambiguously
rendering/GL/ImGui — stays in the UI plugin wholesale, no splitting needed
inside it.

---

## Design

### 1. Service Registry

Owned by `Application`, resolved by every plugin (service or UI) the same
way.

```cpp
class ServiceRegistry
{
public:
    template<typename TInterface>
    void registerService(TInterface* service) { m_services[typeid(TInterface)] = service; }

    template<typename TInterface>
    TInterface* resolve() const
    {
        auto it = m_services.find(typeid(TInterface));
        return (it != m_services.end()) ? static_cast<TInterface*>(it->second) : nullptr;
    }

private:
    std::unordered_map<std::type_index, void*> m_services;
};
```

Decisions:
- **Single-winner registration for v1** — no priority/override logic yet.
  API shaped so `resolveAll<T>()` can be added later without breaking
  callers (needed eventually for A/B slicer testing — see Future Work).
- **Late-bound resolution** — plugins hold the registry/app pointer and
  call `resolve<T>()` at point of use, every time. Never cache a resolved
  pointer long-term. This is what makes hot-reload safe: a service being
  swapped mid-session doesn't leave consumers holding dangling pointers.

### 2. `IApplication`

Narrow interface plugins depend on, instead of casting to the concrete
`Application` class.

```cpp
namespace core
{
    class IApplication
    {
    public:
        virtual ~IApplication() = default;
        virtual ServiceRegistry& services() = 0;
    };
}
```

`Application` implements it. `Application::registerCoreServices()` (new
method) registers `ConfigStore`, `TaskRunner`, and the new `EventBus` into
its own `m_services`, called once at startup before any plugin loads.

`ContributionRegistry` is owned by `ImGuiHost`, not `Application` — it gets
registered from `main.cpp`/`HotReloadUiAdapter`, not from
`Application::registerCoreServices()`, since `Application` has no reference
to it. (Ownership of `ContributionRegistry` itself is a known, deferred
smell — see "Deferred / explicitly not doing now" below.)

### 3. `UiHostServices` — additive change only

No breaking changes. Existing fields (`app`, `config`, `registry`,
`guiHost`, `taskRunner`) stay exactly as they are. One new field added:

```cpp
struct UiHostServices
{
    // existing fields, unchanged
    void* app;
    void* config;
    void* registry;
    void* guiHost;
    void* taskRunner;

    // new
    core::IApplication* application = nullptr;
};
```

Populated alongside the existing fields in `HotReloadUiAdapter::initialize()`:
```cpp
m_svc.application = m_app;   // same object as m_svc.app, typed as IApplication*
```

Plugins migrate to the new pattern (`svc.application->services().resolve<T>()`)
opportunistically, not all at once.

### 4. `IServiceModule` — new plugin kind

```cpp
class IServiceModule
{
public:
    virtual ~IServiceModule() = default;
    virtual void onLoad(core::IApplication& app) = 0;
    virtual void onUnload(core::IApplication& app) = 0;
    // no render() — services never touch ImGui
};
```

Distinct from `IUiModule` (which keeps `render()`). Plugin loader
distinguishes kind by which interface a plugin's factory returns.

### 5. Two-phase plugin loading

```
Phase 1 — Registration: load every IServiceModule plugin, call onLoad()
          (each one registers its services into app.services())
Phase 2 — UI: load every IUiModule plugin, call onLoad()
          (each one resolves whatever services it needs)
```

Guarantees no UI plugin resolves before a service it depends on has
registered. Combined with late-binding, edge cases degrade gracefully
(a `nullptr` resolve now, succeeding next frame) rather than failing hard.

**This is what makes headless mode possible**: headless just runs Phase 1
and stops — no Phase 2 at all.

### 6. `IContributionRegistry` — interface split

`ContributionRegistry.h` currently includes `<imgui.h>`/`<imgui_internal.h>`
directly and is documented as ImGui-only. Since it's header-only with
inline methods, **including the header at all requires ImGui on the
include path**, regardless of which methods are actually called. This
blocks service plugins from registering menu/ribbon/drag-drop
contributions without linking ImGui.

Fix: split registration (data-only) from rendering (ImGui-coupled):

```cpp
// ports/IContributionRegistry.h — zero ImGui, safe for service plugins
class IContributionRegistry
{
public:
    virtual ~IContributionRegistry() = default;
    virtual ports::MenuContribution* contributeMenu(const std::string&, const std::string&, int priority = 100) = 0;
    virtual ports::RibbonContribution* contributeRibbon(const std::string&, const std::string&, int priority = 100) = 0;
    virtual ports::DragDropContribution* contributeDragDrop(const std::string&, const std::string&, int priority = 100) = 0;
    virtual void removeMenuContributions(const std::string&) = 0;
    virtual void removeRibbonContributions(const std::string&) = 0;
    virtual void removeDragDropContributions(const std::string&) = 0;
};
```

`adapters::ContributionRegistry` implements it, keeping
`renderMenuBar()`/`renderRibbonBar()`/`renderDragDropTargets()` exactly as
they are (still ImGui-coupled, still only called from UI-side code).

### 7. Event Bus

New system. Owned by `Application`, registered into the service registry
like everything else.

```cpp
class IEventBus
{
public:
    virtual ~IEventBus() = default;
    virtual void publish(const std::string& eventKey, const std::string& payload) = 0;
    virtual void subscribe(const std::string& eventKey, std::function<void(const std::string&)> handler) = 0;
};
```

Decisions:
- **v1 payloads are strings** — data-model keys/ids, or plain
  error/warning messages. Deliberately avoids raw struct pointers crossing
  the DLL boundary (layout-mismatch risk across independently
  hot-reloaded DLLs). Richer payloads can be considered later.
- **Both direct service calls (via `resolve<T>()`) and events are allowed
  side by side.** No forced pattern yet. Expected convention once there's
  real usage: request/response → direct call, notification/broadcast →
  event. Not being decided prematurely.

### 8. Headless test target

Purpose: **test harness**, not a product feature. Loads Phase 1 only,
exercises the slicer service directly, no window, no ImGui, no GLFW.

```cpp
// new small executable, own main(), own CMake target
int main()
{
    auto app = std::make_unique<core::Application>();
    app->registerCoreServices();

    ServiceModuleLoader loader;
    loader.loadAll(app->services(), *app->getDataContext());

    auto* slicerService = app->services().resolve<ISlicerService>();
    // exercise directly — load workspace, arrange, export, assert, etc.

    loader.unloadAll(app->services(), *app->getDataContext());
}
```

CMake target explicitly does **not** link `imgui`/`glfw`/`walnut`. If it
ever fails to link because something service-side pulled in ImGui
transitively, that's the split breaking — caught at build time.

---

## Migration plan (grounded in actual file sizes)

| Step | Scope | Effort | Notes |
|---|---|---|---|
| 1 | `ServiceRegistry` + `IApplication` + `Application::registerCoreServices()` | Small | Fully designed above, mechanical |
| 2 | `UiHostServices.application` field, wire-up in `HotReloadUiAdapter` | Trivial | Additive only |
| 3 | Two-phase loader change in `UiPluginRegistry`/`UiPluginLoader` | Small–Medium | Needs care, contained blast radius |
| 4 | `IContributionRegistry` split | Small | One new header, no behavior change |
| 5 | New `pistachio_slicer_service` plugin: move `WorkspaceService`, `SlicerService`, `SnapshotCommand`, `TestCommand`, `SceneController` (lines 1–575 of `SlicerCorePlugin.cpp`) into it, implementing `IServiceModule` | Medium | Code is already ImGui-free — this is relocation + construction wiring, not a rewrite |
| 6 | New `slicer_editor` plugin: relocate `SlicerCorePlugin`'s UI half (lines 576–1485), `BuildPlateRenderer`, `NavigationManager`, `SelectionManager`. `onLoad()` changes from directly constructing `WorkspaceService`/`SlicerService` to resolving them via the service registry | Medium | Biggest behavioral-risk item — see below |
| 7 | Headless test target | Small | Validates 1–6 actually worked |

**Overall: ~2–4 sessions.** The hard analytical work (confirming the logic
classes have zero ImGui coupling) is already done — see the confirmed file
breakdown above.

**Biggest risk:** `SlicerCorePlugin::onLoad()` currently constructs
`WorkspaceService`/`SlicerService` directly and wires them to
`ModelCache`/`Workspace` in one intertwined sequence. Untangling "who
constructs what, in what order" once this is split across two DLLs with
two-phase loading is the part most likely to surface a surprise. Budget
buffer time specifically for this step, not the mechanical moves.

---

## Deferred / explicitly not doing now

- **`ContributionRegistry` ownership** currently lives on `ImGuiHost` as a
  value member (`adapters::ContributionRegistry m_registry;`), constructed
  implicitly as part of `HotReloadUiAdapter`'s construction. Real fix
  (inject via constructor, own it at `main()` level) identified but
  explicitly deferred — not touching `ContributionRegistry`/`ImGuiHost`
  structurally right now. If needed later: construct in `main()`, pass by
  reference into `HotReloadUiAdapter` → `ImGuiHost`'s constructor.
- **Multi-implementation service resolution** (`resolveAll<T>()`, needed
  for A/B slicer comparison) — API shaped to allow adding this later, not
  building it now.
- **Asset library as its own service plugin** — real, wanted, but scoped
  as a *follow-up* once the mechanism above is proven with something
  smaller first. Don't build the mechanism and migrate a real feature onto
  it in the same pass.
- **Forcing all cross-plugin communication through events** — direct
  registry-resolved calls remain allowed. No rule imposed yet.

---

## Open items unrelated to this refactor (tracked separately)

Carried over from other sessions, not part of this doc's scope:
- Shutdown crash (`0xc0000005`) on plugin unload. Fixed in December 2026
- `.gitignore`: `!_deps/` currently un-ignores `_deps/` — likely should be
  `_deps/` (no `!`) if the intent is to actually ignore it
