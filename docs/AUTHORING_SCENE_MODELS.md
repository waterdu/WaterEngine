# Lua-authorable desktop scene models

WaterEngine lets an author display up to **16** independently positioned, animated model instances together in an already-registered preview arena. It does not create physics bodies, network actors, time, input, or combat rules. To build a tactics board, diorama, multi-character selection, or display case, keep the logical board in Lua and use this API as its view.

## Minimal use

In your project presentation JSON register level ID **showroom** under **levels** and model IDs **1** and **2** under **characters**. Each model entry points to a project-relative, licensed GLB. Models may share the same GLB. A character entry's existing scale/ground alignment and animation aliases still apply. The camera and lights come from that level. Use the **pbr** environment if requesting physically based material on model instances.

~~~lua
-- In your flow script. Keep the real game logic outside this view.
local frame = 0
function on_runner_update(_, input)
    if not engine.scene_models_version or engine.scene_models_version() < 1 then return end
    frame = frame + 1
    local ok, err = engine.set_ui_frame({{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}}, true, {
        preview_arena = "showroom",
        scene_models = {
            { id=11, model=1, x=-1.4, y=0, z=0, yaw_deg=25,
              clip="idle", tick=frame % 3600, loop=true, pbr=true },
            { id=12, model=2, x= 1.4, y=0, z=0, yaw_deg=-25,
              scale=1.15, clip="idle", tick=frame % 3600, loop=true, pbr=true }
        }
    })
    assert(ok, err)
end
~~~

## Contract and limits

- **scene_models_version()** returns schema version 1. Headless supports validation only; actual multi-GLB rendering in this release is Windows Desktop, not Android. An older Runner may not supply this probe. Do not treat it as proof of successful graphics or asset loading.
- Use a dense array. Each **id** is unique within its frame; **id** and registered **model** are integers 1–65,535. Each instance uses authored **x/y/z** in meters in the arena's world space. x/z: –200..200, y: –80..100; **yaw_deg**: –360..360, positive yaw rotates +Z toward +X. **scale** multiplies the entry's prior configured scale and defaults to 1, range 0.05..8.
- **clip** is an optional GLB animation name of at most 96 bytes. Omitted or unavailable clip falls back to the registered idle/default pose; a bad name is not a test of missing media. **tick** is a caller-owned integer time in 1/60-second units, 0..216,000. **loop** defaults to true; false clamps at the end of the animation. **pbr** defaults to false. If the level is not configured for pbr, these instances use the existing toon material path.
- Two new GLBs at most are uploaded per presentation update. Keep IDs stable and resend only desired instances; transforms and time samples update without reloading. Leaving out an ID removes it immediately. Changing its model/renderer requires another upload. Changing arenas removes all old instances. Two cues using the same GLB keep independent poses.
- A present **scene_models** array, even empty, requires nonempty **preview_arena** and must not be combined with **preview_fighter**. A malformed array/record returns false, "invalid_scene_models", without changing the currently accepted frame. IDs are resolved at rendering time; unknown model IDs are omitted and reported once in the graphics log. Project paths are never read directly from a model cue.
- This API does not provide collisions, multi-model game simulation, automatic sorting of turns, animation callbacks, nonuniform scale, authored highlights, or a per-model budget. Asset load/VRAM still depends on model size. Use stable registered content paths and reduced LODs when needed.

Binding and rejection regression: **ctest --test-dir build -R ^script.scene_models$ --output-on-failure**. The executable Lua fixture is in **tests/lua_samples/scene_model_cues.lua**; it fails if a hostile/malformed field replaces the previously accepted frame. Test real appearance separately with Desktop replay.
