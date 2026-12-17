# Offline asset checks

Use Python 3.10+ (standard library only). Run from WaterEngine or pass the absolute path to the tool from your project:

```text
python -B tools/assets/asset_tool.py level path/to/level.json
python -B tools/assets/asset_tool.py level --clear-spawns path/to/level.json
python -B tools/assets/asset_tool.py rig --joints-only path/to/model.glb
python -B tools/assets/test_asset_tools.py
```

The level and rig commands read inputs only. They emit JSON on stdout and a source/field diagnostic on stderr (exit 1) when input is invalid.

- **Level** validates the engine's schema-v1 integer AABBs, relative asset path, spawn bounds and direction, IDs and collider masks, with at least one spawn and optional colliders. It reports IDs, bounds, spawn positions, and collider boxes. Use UTF-8 with literal Unicode characters (not Unicode escapes), no duplicate keys and no floating-point JSON literals. `--clear-spawns` additionally rejects spawn points inside/on any collider. It is an opt-in authoring check, not a runtime rule. The tool does not load the referenced asset, enforce licensing, or impose any project's wall, spawn, naming, or coordinate conventions.
- **Rig** measures the origin of each node using default transforms from a GLB 2.0 JSON chunk. It composes parent transforms, column-major matrices or translation/rotation/scale as specified by [Khronos glTF 2.0](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html). It measures nodes across all hierarchy roots; same-name nodes remain distinct by index. `--joints-only` selects the union of skin joint indices, keeping transformations inherited from non-joint ancestors. It does not read mesh/image bytes or linked resources, apply inverse bind matrices, sample animations, retarget rigs, or assign gameplay hitboxes. This tool is not a full glTF validator.

For Python callers, place the engine's `tools` directory on the import path. Use `assets.level_manifest.load_strict()`, `validate_level_manifest()`, `require_clear_spawns()`, and `assets.gltf_rig.load_glb_json()` / `measure_node_origins()`. Input failures raise `assets.AssetError`. These are offline development commands, not game runtime dependencies.

The tests build a small synthetic project beneath `build/T3-round3/`, run the CLI from that project's working directory, and check invalid files as well as exact geometry. No game assets, game scripts, Unity installation, Blender or CMake are needed.


## Static procedural scenery

`python -B tools/assets/asset_tool.py scene recipe.json --out build/scene.glb` compiles bounded
integer JSON boxes, ramps, capped cylinders, repeated placements and named materials to a self-contained GLB (new output only). The manifest
cannot reference paths. The source caps are 128 KiB, 128 expanded objects, and 32 materials; GLB output is
visual-only and does not create collision. Validation and color/GLB tests:
`python -B tools/assets/test_scene_compiler.py`. See
[the scenery authoring guide](../../docs/AUTHORING_SCENERY.md) for the source schema, the pure
Lua Runner example, and what the engine does not yet expose.
