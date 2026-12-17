# WaterEngine Animation Workspace / Asset Inspector (Windows)

A standalone, opt-in native C++ authoring tool. Configure this directory as its own
CMake project with x64 MSVC, Ninja/Release, and the existing WaterEngine
Filament 1.81.2 Windows SDK. It is not a subdirectory of the normal engine build,
has no scripting/toolchain additions for authors, and is not a Runner dependency
or a packaged game component.

```powershell
cmake -S tools/inspector -B build/asset-inspector-v1 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/asset-inspector-v1
```

## Project mode (developer tool)

Install this standalone project with `cmake --install <build> --prefix <tool dir>`.
Run `waterengine_inspector.exe --project [game.json [--blender <blender.exe>]]`.
With no project argument choose **Open game.json…**. This is an offline authoring
tool; the player and Runner do not include or execute it.

The Workspace reads the existing game presentation, lists characters, and
previews named clips in the actual model GLB. Search by clip name. Drag a
same-model clip to an existing string binding, review the diff, and explicitly
confirm **Apply bindings**. The existing JSON is updated atomically, preserving
unrelated rows and formatting. Close/Reopen before applying does not change the
project. The game sees the updated presentation on the next load, not live.

Optional author-only `animation_workspace.json` beside game.json, schema 1:

```json
{
  "schema": 1,
  "characters": {
    "1": {
      "label": "Example hero",
      "sources": {
        "Original idle": {
          "blend": "authoring/idle.blend",
          "action": "IdleEdit",
          "profile": "authoring/idle-profile.json",
          "preview": "authoring/idle.glb",
          "preview_clip": "IdleOriginal"
        }
      }
    }
  }
}
```

The character IDs refer to the presentation, not to a built-in roster. Preview
fields are optional. No registered Blender source means **preview-only for
editing**; the existing runtime clip can still be rebound. A source record uses
an explicit in-project .blend, named active Action slot, and data-only profile.
The installed, trusted tool disables embedded scripts and does not execute code
from the project. See [animation authoring and exporter](../blender/ANIMATION_AUTHORING.md).

Blender's **Export to Animation Workspace** creates an immutable GLB version
with the compatible bone tracks appended to the existing model. It preserves
all existing mesh/material/skeleton data and animation clips; incompatible
rigs are refused, not silently retargeted. Back in the Workspace, **Load
exported clip**, preview it, drag it to a binding, then **Apply bindings**. The
version asset and chosen binding update together. Its exact authored take can
be reopened. Authoring profiles, source .blend files, and .waterengine source
metadata are not game content and should not be included in player packages.

## Structured JSON editing

Choose **JSON Inspector...** from the project workspace to browse any local JSON and edit schema-approved fields or drag compatible JSON references. See [JSON authoring setup and test](JSON_AUTHORING.md).

## Legacy sandbox mode

Arguments: `<game root> <sandbox JSON> <numeric character ID>`. The only writable
input is `build/inspector-sandbox/presentation.sandbox.json` (or that basename
in a nested inspector-sandbox directory under the game's build directory).
Prepare it by copying the existing presentation JSON once. Never copy the GLB:
the tool reads the current model from the project's assets directory in place.

v0.1 supports the existing integer-only presentation schema 1, and only exposes
string entries in the selected character's animations object. Its rule is a typed
reference to a unique named clip in the current local, self-contained GLB.
Double-click a clip or binding to preview without changing data; mouse-drag a
clip onto a binding to stage it. Play/Pause, the scrub bar and the rotate buttons
affect preview only. Check the diff, Undo, then confirm Save sandbox. Reopen
loads the saved copy, not the current game configuration. Saves patch only the
original JSON value tokens, preserve all other bytes, and refuse to overwrite a
sandbox changed outside the window. Saving uses the shared atomic file helper.

The first viewport runs real Filament skeletal animation, not a battle:
attachments, visual effects, gameplay events, advanced camera fitting and
general JSON schema/asset editing are outside this version. Wide motions can
reach outside the viewport. No Lua, collision data or formal game file is edited.

The optional arguments `<Blender EXE> <editable .blend>` open that explicitly
chosen file with embedded scripts disabled. The public Inspector never
selects or runs a project plug-in. See [optional offline animation authoring](../blender/ANIMATION_AUTHORING.md)
for an explicit launcher and the independent comparison exporter.