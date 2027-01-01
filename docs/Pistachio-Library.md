# Pistachio Library

Where parts come from: several git repositories with STEP, 3MF and STL files, in place of one folder. This is the plan of 1 January 2027. Nothing here is built, except [what we have today](#today). **From Dave** marks what Dave has asked for. Everything else is **proposed**.

## What we want

**From Dave:**

- A git client that quickly clones projects with CAD files: STEP, 3MF and STL.
- The one folder setting is a shortcut for pointing at a git repository. Several git repositories, with their folder structure, replace it.
- Pistachio is the source of truth for files from git: what changed, and several copies of the same model.

## Today

- One setting, **STL Folder** (`slicer.library`, `folder`), which Dave calls the 'STL Files' setting. It starts as `../Voron-2/STLs`. `StlLibrary` scans it in the background.
- The scanner finds `.stl` files only. It does not know about git. The user clones and updates by hand.
- A part in a workspace is found again by the hash of its file, or else by its path. If a file changes in an update, its hash changes, and the link to the library is lost.

## Cloning only what is needed

These repositories are big because of photos, manuals and old versions, not because of the parts we want. Measured on 1 January 2027, from a cloud computer with a fast connection:

| What was fetched | Time | Size on disk |
| --- | --- | --- |
| StealthChanger, newest version with all files | 57 s | 2.4 GB |
| StealthChanger, only the **list** of files and folders | 0.4 s | 0.2 MB |
| After that, only its `STLs` and `CAD` folders | 4.2 s | 80 MB |
| Voron-2, only the list | 0.5 s | 0.2 MB |
| After that, only its `STLs` folder | 1.8 s | 154 MB |

So Pistachio can show the whole folder tree of a repository at once, and fetch files when a folder is opened or ticked. In git this is a shallow clone without file contents, and a sparse checkout:

```text
git clone --depth 1 --filter=blob:none --no-checkout <url> <folder>
git sparse-checkout set STLs CAD
git checkout
```

StealthChanger shows why the folder structure matters. It has 354 STL, 184 STEP and 53 3MF files, and many are in `UserMods` or `Legacy`. Nobody wants them all in one flat list.

## Which git

| | The `git` program | libgit2 library |
| --- | --- | --- |
| Partial clone and sparse checkout | Yes, as tested | No sign of either in its source code (checked 1 January 2027) |
| Signing in to private repositories | Uses what the user already has set up | We write it |
| Needs | Git installed, or a small copy shipped with Pistachio | Nothing extra |

**Proposed:** call the `git` program. The table above would not be possible with libgit2. We already run PrusaSlicer in the same way, with `ProcessRunner`.

## The list of repositories

A file of its own, `pistachio.library.json`, next to the other settings files:

```json
{
  "header": { "type": "library", "name": "Library", "version": 1 },
  "sources": [
    {
      "id": "stealthchanger",
      "name": "StealthChanger",
      "url": "https://github.com/DraftShift/StealthChanger.git",
      "branch": "main",
      "commit": "",
      "folders": [ "STLs", "CAD" ]
    },
    { "id": "my-parts", "name": "My parts", "path": "C:/Github/Voron-2/STLs" }
  ]
}
```

- A source is a git repository, or a plain folder. The old setting becomes the first plain folder, so nothing breaks.
- `commit` is the version in use. It only changes when the user updates.
- Files that Pistachio clones go to its own folder, `%LOCALAPPDATA%\Pistachio\Library`. They can be deleted and fetched again.
- A clone that the user already has, such as `C:\Github\Voron-2`, can be added as a folder. Pistachio reads which version it is, and never changes it.

## Knowing that it is the same part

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

## STEP as the source of truth

A repository often has the same part twice: in a STEP assembly and as an STL. Dave sees the STEP file as the source of truth.

- Show a STEP file and the STL files that belong to it together. The names rarely match exactly, so this needs a link that the user can correct.
- Warn if the STL is older than its STEP file.
- The [digital twin](Pistachio-Twin.md) uses the STEP files, and the build plates can use either.

## What has to change

| Part | Change |
| --- | --- |
| `ports::IStlLibrary` | Becomes a library with several sources. `folder()` and `setFolder()` go away |
| `FolderScanner` | Also find `.step`, `.stp` and `.3mf`. It has a place for extra file types. Don't show `.git` |
| `ModelInstance` | Add the source, the path in it and the commit. Older workspaces don't have them, and still find parts by hash and path |
| `ProcessRunner` | Move out of the PrusaSlicer plugin, so that git and [Manifold](Pistachio-Manifold.md) can use it. Add progress and Cancel |
| Scan cache | One for each source and commit |
| Parts panel | Sources at the top level, then the folders of the repository. Files that are not fetched yet are shown in grey |
| Settings | Add, update and remove sources, in place of **STL Folder** |
| `pistachio_cli` | `--library` still takes a folder. Add a way to fetch the sources |

**Proposed:** a service plugin, `pistachio_git`, so that the core does not know git.

## Things to look out for

- **Zip files.** Voron-2 has its STEP assembly only as `CAD/Voron_2.4r2_Assembly_STEP.zip`, 42 MB. The library has to look into zip files, or unpack them.
- **Git LFS.** Some repositories keep big files outside git. Without LFS, a small text file arrives in place of the model. None of the repositories tested use a `.gitattributes` file. Say so clearly instead of failing to read the model.
- **Long paths on Windows.** Mod repositories have deep folders with long names. Git needs `core.longpaths` for that.
- **Safety.** A repository is somebody else's content. Accept only `https` and `ssh` addresses, don't fetch submodules, and run nothing from it.
- **No network.** Everything that was fetched keeps working.
- **License.** Show the license of a repository. StealthChanger has one in its main folder.

## Order of work

1. **Several plain folders**, and all three file types. No git yet, but the interfaces and the panel are then right.
2. **Identity:** source, path and commit in the workspace.
3. **Clone:** add a repository by its address, show its tree, fetch folders.
4. **Update:** compare, mark changed parts, choose.
5. **STEP and STL together**, zip files, and links to the digital twin.

## Open questions

- Should Pistachio ship its own copy of git, or ask the user to install it?
- Is reading enough, or should Pistachio also commit and push, for example a changed 3MF file? **Proposed:** reading only, at first.
- Which repositories are on the list for a new user: none, or Voron-2 as today?
