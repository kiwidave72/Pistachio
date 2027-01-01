# Pistachio Automation

This document covers testing Pistachio automatically, letting Claude or another tool query and control a running app, and querying several apps on different machines. Start with [Pistachio-Design](Pistachio-Design.md) for the overall picture.

**The plan here is proposed and none of it is built**, except where it says "today" or "built". Statements about the code were checked by reading it in December 2026.

**Built since this was written:** the [A/B tests](Pistachio-ABTesting.md). `pistachio_cli` can slice a folder of models with our slicer and with PrusaSlicer, and save the differences as JSON. That covers testing the slicer. Testing the app itself is still open, see [A smaller first version for testing](#a-smaller-first-version-for-testing).

## The questions behind this

Dave asked three things:

1. What can Claude not do when it tests the app, and would an MCP server in the app help? MCP (Model Context Protocol) is a standard way for AI tools to call other programs.
2. Would the command line program be just as good?
3. With several apps running on different machines, on the local network or on a web server, could they be queried through MCP?

The short answers:

1. Yes, mostly for reading the app's real state.
2. For testing the business logic, yes, and it is simpler. So the command line comes first.
3. Yes, and this is where MCP is better than the command line.

## What is hard to test today

Claude builds the app in the cloud, clicks it with a scripted mouse, and checks screenshots and the log. The weak points are:

| Problem | What would help |
| --- | --- |
| The app's state (selection, part positions, undo) has to be guessed from pictures and logs | State as JSON, from `pistachio_cli` or MCP |
| Clicks use screen positions, so they break when the layout changes | Commands instead of clicks, where the button itself is not what is being tested |
| Speed and feel on a real graphics card cannot be judged | Nothing here. This needs a real machine |
| The cloud has no PrusaSlicer 3.0, so A/B tests only run on the laptop | Nothing here |
| The cloud uses another compiler, so problems specific to Visual Studio builds are missed | Running the same tests on a Visual Studio build |

There are no automatic tests of workspaces, plates or slicing that pass or fail by themselves. An A/B test measures differences, but does not decide if they are too big. The tests in `src/tests` cover sketch constraints only, and `CMakeLists.txt` does not build them.

## Which tool for which job

| Job | `pistachio_cli` | MCP server in the app | Clicking the real app |
| --- | --- | --- | --- |
| Loading, adding parts, arranging, slicing, undo | Best | Possible | Slow |
| Automatic tests that give the same result every time | Best | Possible | Fragile |
| The state of an app that is already running | No | Best | Only from pictures |
| Several apps on different machines | No | Best, through a hub | No |
| Buttons, menus, windows and drawing | No | No, it skips the buttons | Best |
| Speed and feel | No | No | Only on a real machine |

So the real app still has to be clicked. Problems such as missed clicks, the Parts window not reopening, or a cut-off plates view would get past both the command line and MCP.

## Step 1: extend the command line

[`pistachio_cli`](Pistachio-Core.md#command-line) can already open a workspace, list its plates, arrange and slice one plate, save the workspace or the toolpath, slice with PrusaSlicer, and run A/B tests. The services behind most of the missing commands exist already:

| New command | Uses | Notes |
| --- | --- | --- |
| Create a workspace | `IWorkspaceService::createNew()` | Today a workspace file is always required, except for `--ab-models` |
| Add parts | `IWorkspaceService::addParts()` | It also arranges the plate. It returns the names of files that no model could be read from, so the command must report them |
| Add parts with a plate for each folder | `IWorkspaceService::addPartsByFolder()` | The same as [dropping several models](Pistachio-Core.md#dropping-several-models) |
| Pick the profile of a project, and override settings | `IWorkspaceService::setProjectProfile()` | Today only `--nozzle` and `--layer-height` change a run, and they are not saved |
| Move, rename, hide and show parts | `moveParts()`, `renamePart()`, `setPartVisible()` and `setPlateVisible()` of `IWorkspaceService` | |
| Undo and redo | `IWorkspaceHistory` | See below |
| Print the state as JSON | `WorkspaceStore`, `INavigationService` | New code. Projects with their profile and overrides, plates, parts, positions, selection, and parts with no mesh |

**Several commands in one run.** The undo history is only in memory, so it is gone when the program exits. Undo can only be tested if one run does several things in order. Today the options run in a fixed order, whatever order they are typed in. The program could read a list of commands from a file, one on each line:

```
add STLs/Skirts
arrange
state
undo
state
```

The names and the format are only an example.

### Automatic tests

- Each test runs the command line on a small workspace, then checks the exit code and the JSON.
- The test parts must be small STL files kept in this repository, so the tests do not need the Voron-2 repository.
- Compare positions with a small tolerance, and find parts and plates by name.
- Tests need their own settings and scan cache, so they do not change yours.
- The A/B tests can become automatic tests too, once there are [limits that fail a test](Pistachio-ABTesting.md#next). They need PrusaSlicer 3.0, or saved G-code from it (`--ab-gcode`).
- Running them on every change needs a build server, for example GitHub Actions on Windows with Visual Studio. The repository has none today.

This also finishes step 7 of the July plan, the headless test target.

## Step 2: a read-only MCP server

An MCP server is a new way into the application, next to the UI and the command line. All three call the same services, which fits the hexagonal structure.

```text
   UI plugins      pistachio_cli      MCP plugin
        |                |                |
        +----------------+----------------+
                         |
                         v
            services in pistachio_application
```

It would be a service plugin, for example `pistachio_mcp`, so it also works without a window. The first version only answers questions:

| Question | Where the answer is today |
| --- | --- |
| Which projects, plates and parts are there, and where are the parts? | `WorkspaceStore` |
| What is selected, and which plate is current? | `INavigationService` |
| What is running, and how far is it? | `TaskRunner` |
| What happened recently, and what went wrong? | Nowhere. Events are not kept, and errors are only printed to the log |
| Which windows are open? | `ImGuiHost`, which a service plugin cannot reach |
| What does the 3D view look like? | The UI plugins. A screenshot needs an interface that the UI provides |

The first three can be built directly. The others need new code first, so they can come later.

Later versions could also make changes: load, add parts, arrange, slice, undo. These should record undo steps, as the UI does.

**Things to get right:**

- **Threads.** Requests arrive on the server's own thread, but the app changes its workspace on the UI thread. Some calls return pointers that undo and load make invalid. So the plugin should hand each request to the main thread and wait for the answer. There is no general way to do that yet. `TaskRunner` only runs the callbacks of finished tasks there.
- **Slicing** goes through `ISliceService`, which says straight away why a plate can't be sliced. A caller that passes a callback also gets the reason if slicing fails later, but then the app does not show the toolpath.
- **Unloading.** The server has to stop, and finish its open requests, before its DLL is unloaded.
- **Loading.** Every plugin in the services folder is loaded by both the app and `pistachio_cli`. The server must therefore stay off until a setting turns it on.
- **Several workspaces.** Requests should name the workspace from the start, see [Several workspaces at once](Pistachio-Core.md#several-workspaces-at-once).

### A smaller first version for testing

**From Dave, 27 December 2026:** an MCP service may be the better way to test. It could use a trusted connection to the laptop, to speed up testing and development, or a few copies of Pistachio could run in the cloud.

**Proposed** answer, not decided yet:

- **Do both with one service.** The same plugin runs on the laptop and in the cloud.
- **Start with what testing needs:** load a workspace, slice, read the state, and take a screenshot. So this version makes changes from the start, unlike the read-only one above. Hiding a part and similar commands can follow.
- **In the cloud:** Pistachio already runs there as a Windows build under Wine. Try two or three copies at once, each with its own folder for settings and its own port. This has not been tried. It suits most feature tests, and leaves the laptop free.
- **On the laptop:** still needed for the Visual Studio build, the real graphics card and PrusaSlicer 3.0. Work there is started with Dave's approval, and the service only accepts connections from the laptop itself. Nothing is opened to the internet.
- **The slicer** does not need MCP. The command line tests it already.
- **The hub** can wait until there are many copies to manage.

### How Claude would reach it

A running app needs MCP's HTTP transport, where the app listens at an address such as `http://127.0.0.1:<port>/mcp`.

| Where the app runs | Who can connect |
| --- | --- |
| In the cloud, next to Claude's tools | That Claude session, locally |
| On your laptop | Claude Code running on the laptop |
| On another machine on your network | Claude Code on the laptop, by the machine's address. A cloud session cannot see your network |
| On a web server | Claude from anywhere, if the server has a public HTTPS address and a sign-in |

Connectors added on claude.ai connect [from Anthropic's cloud](https://support.claude.com/en/articles/11175166-get-started-with-custom-connectors-using-remote-mcp), not from your computer, so they need the last row.

## Step 3: several machines through a hub

Claude could connect to each app separately. With more than a few machines, a small hub is neater:

```text
   Pistachio (laptop)  ---+
                          |
   Pistachio (desktop) ---+-->  hub  <--- Claude
                          |
   Pistachio (server)  ---+
```

- Each app connects to the hub and reports its name, state and running tasks.
- Claude talks only to the hub, with questions such as "what is still slicing?" or "which app has an empty plate?".
- Only the hub has to be reachable from outside. The apps make outgoing connections.
- The hub is a separate program. It must show when an app was last heard from, so that old answers are not taken for current ones.

**On a server** Pistachio should run without a window and stay running. The service plugins can already run without a window, but `pistachio_cli` does its work and exits. This needs a version that keeps running and waits for requests. The build is Windows only today, so the server would have to run Windows.

**Pistachio knows about workspaces, not printers.** It has no connection to a printer, so "which machine has a free plate?" can only mean an empty plate in a workspace. Whether a real printer is free would need a printer connection, which is not planned here.

## Security

Anyone who can reach the server can read the workspace, and later control the app and make it load or save files. So:

- It is off by default, and at first accepts connections only from the same computer.
- It starts read-only. Making changes is a separate setting.
- Any connection from another machine needs a sign-in, and HTTPS when it goes over the web.
- An app is never opened to the web directly. Only the hub is.
- File commands, when they come, are limited to chosen folders.
- It follows the MCP rules for HTTP servers: [check the `Origin` header, listen only on localhost when running locally, and require a sign-in](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/streamable-http). Without the `Origin` check, a web page open in your browser could reach the app.

## Order of work

1. **Command line:** the new commands, state as JSON, then the automatic tests.
2. **MCP plugin:** read-only and on the same computer. Then changes, errors and screenshots. Or [the smaller version for testing](#a-smaller-first-version-for-testing), which has changes and screenshots from the start, and could come before step 1.
3. **Hub:** a version of Pistachio that keeps running without a window, then the hub and its sign-in.

Each step is useful without the next one. The JSON from step 1 can be reused by the other two.

## Open questions

- Do we build the MCP service for testing next, before extending the command line?
- Can the first version make changes, or does it start read-only?
- Is the hub part of this repository, or a project of its own?
- Which sign-in should the hub use?
- Is there a real need for several machines soon? If not, step 3 can wait without affecting steps 1 and 2.

**Answered:** whether this comes before or after separating Rootstock and the slicing interface. Both are done now, so nothing in the way is left.
