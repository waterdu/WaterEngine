# Android character texture accounting (author-side)

Run from WaterEngine:

```powershell
py -3 -B tools/assets/asset_tool.py mobile-textures path/to/character.glb
py -3 -B tools/assets/asset_tool.py mobile-textures path/to/character.glb --strict-single-atlas
```

This does not change the GLB, run the player, compress textures or install a
codec. It reads local embedded PNG/JPEG/KTX2 headers; no GLB image URI is fetched.
For a KTX2 image the stored level count and header fields are descriptive; no
texture payload or transcoding support is signed off by this command. A missing
or unrecognised layout remains unknown rather than being counted as zero.

| Measure | Meaning |
|---|---|
| Encoded embedded source | Payload of each embedded image declaration (e.g. a PNG or KTX2 container); not the entire GLB |
| RGBA8 base | Width × height × 4, the old Studio estimate; no driver claims |
| Full mip estimates | Repeated floor-halving of each dimension down to 1, minimum 1; each format rounds every mip up to whole blocks |
| ETC2 RGB8 / ETC2 RGBA8 EAC | Hypothetical 4×4 blocks, 8 / 16 bytes respectively |
| ASTC 4×4 / 6×6 | Hypothetical 16-byte blocks in each layout |
| Actual GPU format, byte use and frame time | Unknown until measured on Android hardware; no row alignment, duplicated samplers, conversion/temporary allocations or driver overhead are assumed |

The mobile export-chain goal is one embedded, at most 1024×1024 atlas per
character. Its conservative provisional RGBA8 full mip planning target is
**5,592,404 bytes**; multiple/oversize images warn rather than globally
disabling valid GLBs. Use `--strict-single-atlas` for production recipes that
require exactly one atlas, not for an untextured or multi-texture general
asset. This policy does not revise triangle, stage, shadow, actor or FPS
budgets. Exit 2 means a checked hard input problem (external images, the
Android GLB file cap, or explicitly required atlas count), while exit 1 means
an unreadable/malformed GLB; a soft target warning by itself is exit 0.

The **100 MiB Android scene-loader GLB file cap**, **128 MiB Windows GLB
loader cap** and **256 MiB offline audit reader safety cap** are three
distinct file I/O limits. None is a texture or VRAM allowance. The Android
player uses Filament/gltfio ResourceLoader; which compressed layout is playable
or resident depends on the image metadata, input, hardware and Android
implementation. Never turn an ASTC/ETC2 projection into a device claim.

The shared source/policy ID is mirrored byte-for-byte in the character author
tool. Inventory is counted once per declared image, including unused
declarations conservatively; the player may retain different GPU objects.
Synchronise the canonical module with the Studio snapshot when updating this
policy. No runtime or Lua APIs change.

Sources: [Android texture guidance](https://developer.android.com/games/optimize/textures),
[KTX2 header and level-index standard](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html),
[Filament 1.81.2 Java providers](https://github.com/google/filament/blob/v1.81.2/android/gltfio-android/src/main/java/com/google/android/filament/gltfio/ResourceLoader.java#L39-L58),
[Android scene reader](../android/project/SceneRenderer.java) and
[Windows size guard](../src/desktop/glb_limits.hpp).
