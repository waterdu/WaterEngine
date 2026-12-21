# World-pack authoring (Windows)

A **world pack** describes an offline collection of GLB files and optionally a pair of Blender-authored LOD GLBs per static object. It extends the existing `scene_models` author path; it does not create fighters, physics objects, navigation, or new Lua functions. It is intended for original walkable scenery, large scene slices and 3D shows, not for gameplay streaming or mesh compression.

```json
{
  "world_pack": {
    "enabled": true,
    "read_mib": 24,
    "resident_mib": 96,
    "fallback_instances": 16,
    "chunks": [
      {
        "id": "orchard-west",
        "models": [
          {
            "model_id": 103,
            "model": "assets/terrain-west.glb",
            "region": "west"
          },
          {
            "model_id": 104,
            "model": "assets/peach.glb",
            "lod1": "assets/peach-lod1.glb",
            "lod2": "assets/peach-lod2.glb",
            "lod1_distance_cm": 1350,
            "lod2_distance_cm": 2850
          }
        ]
      },
      { "id": "acting-prop", "models": [{ "model_id": 2 }] }
    ]
  }
}
```

- IDs 1–65535 are unique. A scene-only ID provides a `model` and does not share an ID with `characters`. An existing animated `characters` model is a distinct route: refer to its already declared ID without a `model` and keep its existing material, pose and retargeting contract. The catalog does not associate model slots with simulation entities.
- Use `scene_models` with that `model` ID, a separate stable cue ID and real world transforms. Use the existing `scene_region` option to keep only that region plus global props. Region changes evict inactive pools; empty means do not filter. Chunk IDs organize source files, not collision or portals. Registration alone does not load unreferenced models. Both native real-world scenes use ordinary `preview_arena`/cinema controls.
- Model files and both optional companions are local project assets under `assets/`, `.glb`, with a canonical path inside the project. Maximum 24 chunks and 128 model entries per pack. Source-read budget 1–64 MiB (sum of base and companions per job); retained source budget up to 256 MiB, no smaller than the read budget. A bounded file read is asynchronous, followed by the renderer's independent asynchronous resource pump; one stream job at a time. GLB container parsing/create and resource submission still have a render-thread section. The source budget is not a cap on decompressed VRAM.
- Use closed opaque meshes (enable back-face culling in Blender), one origin/orientation, preserve material ordering/colour, and genuinely reduce triangles in each tier. Keep LOD alignment within similar per-material bounds. The renderer applies both baked tiers atomically or reuses existing runtime-generated tiers if the companions fail. It does not modify source assets. This is an offline authoring step, not an automatic decimator for all scenes.
- Plain untextured static meshes use the existing GPU static batches and three LOD tiers. Textured, double-sided, morph/skinned and PBR models stay on bounded glTF instances, not claimed as a batch. The opt-in fallback allocation cap is per model+PBR pool (1–64); stable prior instances remain, new requests beyond cap are skipped until capacity frees. Test transparent or animated assets individually. Content corruption in a valid registered base is logged and skips that asset; a broken optional LOD leaves the base usable. An invalid manifest is rejected up front.
- With `enabled:false` the same catalog can supply static scene IDs while loading through the original synchronous scene-model route. Omitting `world_pack` preserves project behavior. Loading readiness depends on local IO; wait until the intended models are resident before checking fixed-tick rendering. Nothing in the world streams the simulation or changes its clock.
- During a distance change, Windows static batches blend adjacent tiers through complementary masked pixel coverage. Each pixel selects one tier where the meshes overlap; no transparent sort or single blended geometry. Both tiers still submit triangles and cast according to the existing material policy. A central single-tier hold region prevents a small camera oscillation from pulsing the coverage pattern; the gradual transitions are on either side before the hysteresis exits. On first appearance, hard camera jumps or changed residency the viewer uses a stable valid tier, not an empty or double draw. The existing distance fields remain the anchors; no author or Lua fields were added. Near geometry, baked and generated tiers, and pack scopes keep their prior permissions.
- Active complementary draws are bounded per rendered update (96 moving instances, worst-case 384 added primitives and 180,000 added triangles). If the pair cannot be made resident within those limits, hold the settled tier rather than submit half the transition. Retired masked chunks are reclaimed after a short idle grace. Missing the optional Windows mask material retains old threshold rendering. This does not apply to PBR/non-batched, translucent, animated or skinned meshes. If silhouettes diverge substantially, transitional edges will be stippled; author aligned tiers instead of hiding a changed shape with longer fades. Native opt-in diagnostics in capture report RUNNER_SCENE_LOD_COVERAGE (fading count, budget-capped count, coverage range, submitted triangle delta and settled tier counts).
- Relevant native logs: `RUNNER_WORLD_REQUEST/READY`, `RUNNER_WORLD_LOD`, `RUNNER_WORLD_LOD_READ_FALLBACK`, `RUNNER_WORLD_SKIP`, `RUNNER_WORLD_FALLBACK_LIMIT`, plus existing `RUNNER_RENDER_BUDGET`. CPU submit and GPU render timings are separate; the existing triangle field counts static batches only.

Use `waterengine_runner.exe --game <project>` with your own paths and owned or licensed scene data. Fixture-specific graphics verification is separate and its datasets are not included in this source preview. Android, generic skinned crowd batching, portal/occlusion traversal and decompressed VRAM limits are not implied.
