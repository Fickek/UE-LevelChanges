# Level Changes

An editor plugin for **Unreal Engine 5.8** that shows Git changes of levels and assets in a readable form: actor names instead of file hashes, a property-level diff against the last commit, and stage/commit right from the editor.

## Why

World Partition levels use **One File Per Actor**: every actor is stored in its own file with a hashed name, like `Content/__ExternalActors__/.../7/1J/54T77B83G7EYUN3MO7YAGY.uasset`. In a Git client you can't tell which file belongs to which actor or what changed inside it. This plugin fixes that.

## Features

- **Change list** from `git status`: status (Modified / Added / Deleted / New), index state, actor name, class and file path.
- **Names instead of hashes.** Loaded actors use their label. Actors in unloaded World Partition cells are resolved through the actor descriptor in the Asset Registry.
- **Deleted actors are identified.** Name, class, location and Outliner folder are read from the HEAD version, so you can see exactly what was removed.
- **Filters:** current map only, actors only, by status, and text search by name, class or path.
- **Property diff against HEAD:** a "Property | Was | Now" table for the actor and its components.
  - New objects are compared to their class defaults.
  - Deleted objects show the values they had in HEAD.
- **Hide editor-only components** toggle (on by default): skips editor-only and transient components such as billboards and arrows. They exist on the live actor but are not created for the HEAD copy, so without the filter they show up as false "added" components (`- / exists`).
- **Focus in level:** selects the actor and moves the camera to it (also on double-click).
- **Open visual diff:** the built-in UE diff tool against HEAD for Blueprints, Data Assets and other assets.
- **Stage / Unstage / Commit** selected files directly from the tab.

## Requirements

- Unreal Engine 5.8
- Windows
- Git available in `PATH` (or set the full path in `GitExecutable` in `LevelChangesGit.cpp`)
- The project must be inside a Git repository (the project folder can be a subfolder of the repo)

## Installation

### As a Git submodule (recommended)
```bat
cd /d <YourProject>
git submodule add https://github.com/Fickek/UE-LevelChanges.git Plugins/LevelChanges
git commit -m "Add LevelChanges plugin"
```
Update later with `git submodule update --remote Plugins/LevelChanges`.
When cloning a project that uses it: `git clone --recurse-submodules <url>`.

### Manually
Download the repository (**Code → Download ZIP**) and unpack it to `<YourProject>/Plugins/LevelChanges`.

### Building
- **C++ project:** right-click the `.uproject` → **Generate Visual Studio project files**, then build (Development Editor), or open the `.uproject` and accept the rebuild prompt.
- **Blueprint-only project:** build the plugin once and drop the result into `Plugins/` (or `<UE_5.8>/Engine/Plugins/Marketplace/` to make it available in every project):
  ```bat
  "<UE_5.8>\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin ^
    -Plugin="<path>\LevelChanges\LevelChanges.uplugin" ^
    -Package="<output folder>" -TargetPlatforms=Win64
  ```

Make sure the plugin is enabled: **Edit → Plugins → Level Changes**.

## Usage

1. Save the level (**Ctrl+Shift+S**). Git can't see unsaved changes.
2. Open **Window → Level Changes** or click **Changes** on the toolbar.
3. Click **Refresh**.
4. Select a row to see the changed properties on the right.
5. Check the files you want → **Stage checked** → verify the **Index** column → write a message → **Commit staged**.
6. Push with `git push` from a console or your Git client. The plugin only creates a local commit on the current branch.

### Staged vs unstaged
- **Unstaged:** the file is changed on disk but won't be included in the commit.
- **Staged:** the file is in the index and will be included in the next commit.

This way you commit only what you changed on purpose and can leave out files that UE re-saved on its own. **Unstage** removes a file from the index without reverting its changes.

**Commit staged** commits **everything** in the index, including files staged outside the plugin.

## How it works

```
git status ──► LevelChangesGit ──► list of FChangeEntry
                                         │
           names and classes ◄── ResolveLabels (world actors / Asset Registry / HEAD for deleted)
                                         │
row selected ──► LevelChangesDiff:
                   git show HEAD:<file> > Saved/Diff/...   (committed version)
                   DiffUtils::LoadPackageForDiff          (load into a temp package)
                   compare FProperty values of old and current object
                                         │
                               "Was / Now" table
```

### Code structure

| File | Purpose |
|---|---|
| `LevelChangesModule` | Registers the tab, the Window menu entry and the toolbar button |
| `LevelChangesTypes.h` | `FChangeEntry`, `FPropertyChange`, change statuses and kinds |
| `LevelChangesGit` | Git calls: status, show HEAD, add, restore --staged, commit |
| `LevelChangesDiff` | Loads the HEAD version, finds objects, diffs properties and components |
| `SLevelChangesPanel` | Slate UI: lists, filters, buttons, commit area |

### Details
- `git status` is parsed line by line (`--porcelain`, `core.quotePath=false`), so non-ASCII paths are displayed correctly.
- The HEAD version of a file is written to disk through `cmd.exe`, because `ExecProcess` output is not binary-safe.
- Only editable properties (`CPF_Edit`) are compared, plus `ActorLabel` and `FolderPath`. Transient and deprecated properties are skipped.
- Subobject paths in the old version are remapped to the current ones, so component references aren't reported as changes.
- The commit message is passed through a file (`git commit -F`), so quotes, line breaks and non-Latin text work correctly.

## Limitations

- An actor must be loaded to compare its current state (load the World Partition cell first).
- No property view for actor folders (`__ExternalObjects__`) or non-content files.
- With **Hide editor-only components** off, editor-only components (billboards, arrows) appear as added, because the HEAD copy is loaded without them.
- Only editable properties are compared. For Blueprint graph changes use **Open visual diff**.
- An actor that was added and then deleted without being committed never existed for Git, so it won't appear in the list.
- If a file is marked Modified but no properties differ, UE most likely just re-saved it, and you can skip it.
- No push or branch management yet.

## Troubleshooting

| Symptom | What to check |
|---|---|
| "Git error" in the status bar | Git is in `PATH`, the project is inside a repository |
| Empty list | The level is saved, filters are off, **Refresh** was clicked |
| "Actor is not loaded" | Load its cell in the World Partition window |
| "Could not load HEAD version" | The file is new (not in HEAD), or check the Output Log |

## License

MIT, see [LICENSE](LICENSE).

## Author

Daniil Pavlov, [fickek.github.io](https://fickek.github.io)
