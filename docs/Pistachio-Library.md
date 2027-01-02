# Pistachio Library

Where parts come from: several git repositories with STEP, 3MF and STL files, and plain folders. **From Dave** marks what Dave has asked for. [What is built](#what-is-built) works today. Everything marked **proposed** is not built.

## What we want

**From Dave:**

- A git client that quickly clones projects with CAD files: STEP, 3MF and STL.
- The one folder setting is a shortcut for pointing at a git repository. Several git repositories, with their folder structure, replace it.
- Pistachio is the source of truth for files from git: what changed, and several copies of the same model.
- Several repositories. Check the address, clone, fetch, pull, status, log, switch branches, and read the README before cloning.
- The user has to install git, for now.
- Read only, for now.
- The splash screen gets tabs: Workspaces, and Repositories with the list, adding one, and updating the selected one.

## What is built

The splash screen has two tabs, and fills the app window. **File > Repositories...** opens the second one.

| Tab | What is there |
| --- | --- |
| **Workspaces** | New, Open and how many parts were found on the left. The recent files with their folders on the right, as many as fit |
| **Repositories** | The list on the left. On the right the selected one: **Pull**, **Fetch**, **Status**, **Remove**, its branch, its log and its README |

**Add repository...** asks for an address. **Check** goes online and shows the README, the branches and the folders with parts, before anything is cloned. Then the user picks the branch, the folders to fetch and where to put them. **Add folder...** is for parts that are already on the computer. A folder in a clone is added as that repository, and then only that folder is looked at for parts. Any other folder is added as a plain folder, which has only **Scan** and **Remove**.

| Action | What it does in git |
| --- | --- |
| Check | Clones only the list of files to a temporary folder, reads the README, and deletes it |
| Clone | Newest 50 commits, without file contents, then only the chosen folders |
| Fetch | Looks for new commits on the current branch. No file changes. The list then shows how many are new |
| Pull | Fetch, and then moves forward to the newest commit. It never merges, and stops if files were edited here |
| Status | Commit, branch, how far behind, and how many files were changed here |
| Log | The newest 50 commits, with the ones that are not pulled yet in green |
| Branch | Fetches the chosen branch and switches to it. It stops if edited files would be lost |
| Remove | Takes it off the list. The files stay on the computer |

- **Read only:** there is no commit or push. Pull and branch switching never throw away changes of the user.
- **Without git** the app says so in red on both tabs, with **Get Git** and **Check again**. Repositories can't be added or updated until it is installed. Workspaces, plain folders and parts that were cloned before still work. Git 2.25 (2020) or newer is needed.
- **The STL folder setting is gone** (**from Dave**). At the next start its folder moves to the list by itself, as a repository if it is in a clone, such as `C:\Github\Voron-2\STLs`, or else as a plain folder. That happens once. Older workspaces still find their parts.
- **Parts panel:** every repository is a folder at the top, with its own folders below it. The library is scanned again when files changed.
- **Progress** (**from Dave**): cloning, pulling and switching branches show three steps: reading the list of files or new commits, downloading, and extracting. Each has a bar, and the download also shows the number of files, the size and the speed. Git says nothing about the files it downloads by itself during a checkout, so `GitClient` downloads them before that. Git older than 2.29 can't, and then the download is part of the last step, without numbers.
- All of it runs in the background, with **Cancel**. Closing the app stops it, and a clone that is not finished is deleted.

### In the code

| Part | What it does |
| --- | --- |
| `domain::v1::GitRepository` | The data model, and the rules for addresses |
| `ports::IGitClient` | What git can do, one call for each action |
| `pistachio_git` (`GitPlugin`) | Service plugin that implements it by running the `git` program. The core does not know git |
| `ports::IRepositoryService` | The list and its actions for the windows. Implemented by `RepositoryService` in `pistachio_application`, which does the work in the background |
| `RepositoryList` | Reads and writes `pistachio.library.json`. A damaged file is never overwritten |
| `StlLibrary` | Scans all repositories and plain folders |
| `FormerStlFolder` | The old setting, until it is moved to the list |
| `ProcessRunner` | Moved from the PrusaSlicer plugin to `src/adapters/process`. Has progress and Cancel, and also stops the programs that git starts |
| `RepositoriesTab`, `ReadmeText` | The tab and the README in `pistachio_application_ui` |

## Cloning only what is needed

These repositories are big because of photos, manuals and old versions, not because of the parts we want. Measured on 1 January 2027, from a cloud computer with a fast connection:

| What was fetched | Time | Size on disk |
| --- | --- | --- |
| StealthChanger, newest version with all files | 57 s | 2.4 GB |
| StealthChanger, only the **list** of files and folders | 0.4 s | 0.2 MB |
| After that, only its `STLs` and `CAD` folders | 4.2 s | 80 MB |
| Voron-2, only the list | 0.5 s | 0.2 MB |
| After that, only its `STLs` folder | 1.8 s | 154 MB |

So Pistachio shows the folders of a repository at once, and only fetches the ones that are ticked. In git this is a shallow clone without file contents, and a sparse checkout:

```text
git clone --depth 50 --filter=blob:none --no-checkout <url> <folder>
git sparse-checkout set STLs CAD
git checkout
```

StealthChanger shows why the folder structure matters. It has 354 STL, 184 STEP and 53 3MF files, and many are in `UserMods` or `Legacy`. Nobody wants them all in one flat list.

## Downloads from Printables

**From Dave, 2 January 2027:** "downloading and importing files from Printables.com will be a common things."

**Works now:**

1. Download the files on the website, and unpack the ZIP file. If there is a CAD file (STEP), take it too: it says where everything goes.
2. Keep one folder for all downloads, with a folder in it for each of them. Put the CAD file and the STL files of one download in the same folder.
3. **Add folder...** on the **Repositories** tab, once. Later downloads in that folder are found with **Scan**.

The parts are then in the parts panel, and the [assembly view](Pistachio-Mating.md#stl-and-3mf-files) looks where they go. If a download has a STEP file, the assembly view uses that one and not its STL files. This works for other websites too, as nothing in it is made for Printables.

**Proposed, in this order:**

- **Take a ZIP file as it is:** drop it on the window or pick it, and Pistachio unpacks it into a folder of its own. Files with a path that leads out of that folder are refused.
- **Remember where it came from:** the address, the author, the license and the date, in a small file next to the parts. Many licenses ask for the name of the author.
- **Tell when there is a newer version.** Printables has no history like git, so the best that is possible is to compare the files.
- **Paste an address** and let Pistachio download it. First find out if Printables allows that for programs, and how signing in works. This was not looked at. Until then, the browser does the download.

## Which git

| | The `git` program | libgit2 library |
| --- | --- | --- |
| Partial clone and sparse checkout | Yes, as tested | No sign of either in its source code (checked 1 January 2027) |
| Signing in to private repositories | Uses what the user already has set up | We write it |
| Needs | Git installed, or a small copy shipped with Pistachio | Nothing extra |

We call the `git` program, which the user installs (**from Dave**). The table above would not be possible with libgit2. PrusaSlicer runs in the same way, with `ProcessRunner`.

## The list of repositories

A file of its own, `pistachio.library.json`, next to the other settings files. It is not in git, because the folders are different on every computer:

```json
{
  "header": { "type": "library", "name": "Library", "version": 1 },
  "repositories": [
    {
      "id": "voron-2",
      "name": "Voron-2",
      "url": "https://github.com/VoronDesign/Voron-2",
      "branch": "Voron2.4",
      "folder": "C:\\Github\\Voron-2",
      "partFolders": [ "STLs" ]
    },
    { "id": "my-parts", "type": "folder", "name": "My parts", "folder": "C:\\My parts" }
  ]
}
```

- `type` is `folder` for a plain folder. Repositories don't have it.
- `folder` is the copy on this computer. New ones go to `%LOCALAPPDATA%\Pistachio\Library`, unless the user picks another place.
- `branch` is the one to clone, and empty means the one the server suggests. Which branch and commit are in use now is always read from git, so it can't be out of date.
- `partFolders` are the folders to fetch and to look for parts in. Empty means all of them. Files in the main folder are always included.

## Extracting nested parts

Saves the parts nested in a STEP or 3MF file as files of their own, in a file cache next to the library.

**From Dave:** only when the user asks for it, files named after their hash, and no second file if it is already there. The same sub-part in several places is one file, and its positions are stored. Positions always come from the source model. A part of a STEP file becomes a STEP file too.

| How to ask for it | What is saved |
| --- | --- |
| Right-click the object in the parts tree, **Extract the parts in it** | The innermost parts, one file for each shape |
| The same on an assembly in it | The innermost parts of that assembly |
| Right-click a nested part, **Extract this part** | One file, with everything that is in it |
| `pistachio_cli --extract` | The innermost parts of every STEP and 3MF file on the plate |

It runs in the background. Then a notice says how many parts were extracted, to how many files, how many of those are new, and where they are. Each of them is then a [component](Pistachio-Core.md#components), which can be selected and moved on its own. The workspace does not change. Hidden parts are extracted too.

**The files** are in `%LOCALAPPDATA%\Pistachio\ExtractedParts`:

- **`<hash>.step`** is a part of a STEP file, in the part's own coordinates. It has the exact surfaces, names and colors, and an assembly keeps its parts.
- **`<hash>.stl`** is the same for a part of a 3MF file, which has only triangles.
- **The name** of both is the hash of the file's own contents, the same one that workspaces use to find a part.
- **`<hash>.json`** belongs to the object, and is named after the hash of its STEP or 3MF file. It lists every extracted part: its name, the assemblies it is in, its own file and its place. Extracting more from the same object adds to it.

**The place** of a part is the one in the STEP or 3MF file, not one that Pistachio worked out or that the user gave it on the plate. Three screws are one file and three entries like this one:

```json
{
  "name": "Screw",
  "in": [ "Sub" ],
  "nestedParts": 0,
  "file": "4a773e17a6392445.step",
  "position": [ 105.0, 6.0, 7.0 ],
  "axes": [ [ 1.0, 0.0, 0.0 ], [ 0.0, 1.0, 0.0 ], [ 0.0, 0.0, 1.0 ] ]
}
```

- `position` is where the origin of the part is in the source file, in mm.
- `axes` are the directions of its X, Y and Z axis there. They hold the rotation, and also scaling and mirroring, which a 3MF file can have.
- A point of the extracted file is at `position + x * axes[0] + y * axes[1] + z * axes[2]` in the source file.
- `originInFile` of the object is where the origin of the object in Pistachio is in the source file: the middle of its bounding box. Subtract it to get the place in the object.

**The same shape** means the same size, and every corner within 0.001 mm of a corner of the other one, each in its own coordinates. So it is also found if the source file has the part twice under two names.

**Limits:**

- STL has no colors, so those of a 3MF file are lost.
- A STEP file keeps the colors of the part itself, not one that an assembly gives to a single copy. If two parts have the same shape and other colors, the file has those of the first one.
- New parts of a STEP file are read from that file again, without making triangles. A big assembly takes a while. If everything asked for is there already, it is not read.
- The STEP file has to be where it was opened from, and unchanged.
- **Arrange moves the parts.** Adding files to a plate arranges it, so extracted parts that are dropped on a plate do not keep their places yet. **Proposed:** replace an object on the plate by its extracted parts, each in its place from the list.
- The library does not show the extracted parts. **Proposed:** list them with the names from the JSON files.
- Nothing is deleted to make room, unlike the [saved copies of STEP files](Pistachio-STEP.md#saved-copies), because a workspace can use these files.
- If the source file has copies of a shape at different places without saying that they are the same part, each gets a file, because their own coordinates differ. The bodies inside one part are an example.
- The same part in two different source files can get two files, because of rounding.
- A new version of OpenCASCADE can write a STEP file in another way, and then the parts get new files.

**In the code:** `extractedParts()` finds the parts of an object in its list again, by their name and place. Both readers put the place in `MeshPart::placement`, and the saved copies of STEP files keep it. `ports::IPartFileCache`, implemented by `PartFileCache` in `pistachio_application`. `ports::IStepReader::saveParts()` writes the STEP files, in `StepPartWriter` in `pistachio_step`. It leaves out the date and everything else that would change the hash. The triangles are only used to find out which parts have the same shape. `ownRanges()` in `domain/MeshParts.h` finds what belongs to one part only. Loose surfaces next to the bodies of a part get a file of their own, so nothing is left out. `adapters::scanning::FileHash` is the hash, shared with `FolderScanner`.

## Knowing that it is the same part (proposed)

Not built. A part in a workspace is still found by the hash of its file, or else by its path. If a pull changes a file, its hash changes, and the part is then found by its path.

A file's hash can't be the identity of a part, see [the rules in Pistachio-Design](Pistachio-Design.md#rules-that-keep-the-future-open-proposed). A part from the library is saved in a workspace with:

| Saved | For |
| --- | --- |
| Source and path in the repository | Which part it is. Stays the same when the file changes |
| Commit | Which version was used |
| Hash of the file | To be sure, and to find files that were moved |

When a source is updated:

- **Changed file:** parts on the plates are marked as changed. The user compares the old and the new one, and chooses. Nothing changes by itself.
- **Moved file:** found by its hash, and the path is corrected.
- **Removed file:** the part stays on the plate, with the version it has.
- **The same file in two places:** one mesh in memory, and both places are shown.

Before it updates, Pistachio has to keep the old file of every part that is in use, because a shallow clone does not have older versions. Another computer can fetch the saved commit to open the same workspace.

## STEP as the source of truth (proposed)

A repository often has the same part twice: in a STEP assembly and as an STL. Dave sees the STEP file as the source of truth.

- Show a STEP file and the STL files that belong to it together. The names rarely match exactly, so this needs a link that the user can correct.
- Warn if the STL is older than its STEP file.
- The [digital twin](Pistachio-Twin.md) uses the STEP files, and the build plates can use either.

## What still has to change

| Part | Change |
| --- | --- |
| `ModelInstance` | Add the repository, the path in it and the commit. Older workspaces don't have them, and still find parts by hash and path |
| Parts panel | Show files that are not fetched yet in grey |
| Repositories tab | Change the folders to fetch after cloning. Now they can only be chosen when a repository is added |
| `pistachio_cli` | `--library` uses one folder in place of the list. Add a way to fetch the repositories |

## Things to look out for

- **Zip files.** Voron-2 has its STEP assembly only as `CAD/Voron_2.4r2_Assembly_STEP.zip`, 42 MB. **Proposed:** look into zip files, or unpack them.
- **Git LFS.** Some repositories keep big files outside git. Without LFS, a small text file arrives in place of the model. None of the repositories tested use a `.gitattributes` file. **Proposed:** say so clearly instead of failing to read the model.
- **Long paths on Windows.** Mod repositories have deep folders with long names. Git runs with `core.longpaths` for that.
- **Safety.** A repository is somebody else's content. Only `https` and `ssh` addresses are accepted, submodules are not fetched, and nothing in it is run. An address with a password in it is refused, because it would be saved as text.
- **Signing in.** Git uses what the user has already set up, and never asks from inside Pistachio. If that is not enough, the app says so.
- **No network.** Everything that was fetched keeps working.
- **License.** **Proposed:** show the license of a repository. StealthChanger has one in its main folder.

## Order of work

1. **Several repositories:** add, clone, fetch, pull, branches, log. Done.
2. **Identity:** repository, path and commit in the workspace.
3. **Update:** compare, mark changed parts, choose.
4. **Downloads:** ZIP files as they are, with the address and license.
5. **STEP and STL together**, and links to the digital twin.

## Questions

| Question | Answer |
| --- | --- |
| Ship our own copy of git, or ask the user to install it? | **From Dave:** the user installs it, for now |
| Is reading enough, or also commit and push? | **From Dave:** read only, for now |
| Which repositories are on the list for a new user? | Open. Now it is none, unless there is a clone of Voron-2 next to this repository |
