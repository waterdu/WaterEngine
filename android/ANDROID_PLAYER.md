# WaterEngine Android project player (arm64 preview)

The player reuses the engine's 60 Hz native Runner, read-only presentation bridge, Lua flow, supported native match ABI, project data and private application saves. Android renders glTF/GLB with Filament and gltfio. The separate Project Check APK is a diagnostics-only package and does not run the interactive player.

## Pinned inputs

Use JDK 21 or later (Filament 1.81.2 uses classfile major 65), Android SDK platform 35 and build-tools 34.0.0, Android NDK, CMake, and Ninja. The preview additionally requires a Java 21-capable D8, for example [Google's R8/D8 8.13.25 archive](https://storage.googleapis.com/r8-releases/raw/8.13.25/r8lib.jar) at build/deps/r8-8.13.25/r8lib.jar, or pass -D8Jar. Default D8 archive SHA-256: `0d4f2f68c4fcbc9434eff122f41feb6fb1d98efd2faa530cec1abacab1cea03d` (verified by the package script). If overriding -D8Jar, use a trusted Java 21-capable build. Build-tools 34.0.0's bundled D8 is only used for the diagnostics APK. For player builds, place the following files from the [official Filament 1.81.2 release](https://github.com/google/filament/releases/tag/v1.81.2) in build/deps/filament-android-1.81.2 (or pass -FilamentAndroidDir). Both hashes are checked before use:

| AAR | SHA-256 |
|---|---|
| filament-v1.81.2-android.aar | 981f6c1439decfc0eb556741efe12da8da6b5c47f232d8f635f625dfa2e89db2 |
| gltfio-v1.81.2-android.aar | 633723f93dedc95bd692611f23017c3ad6b446f1005cb7a9d074b9895c4f2522 |

Pass -Playable to android/build-project-debug.ps1, plus -Source, -GameDir, -OutDir, -Jdk, -Sdk, -Ndk, -CMake and -Ninja. A game with match_module also passes the matching native CMake target via -Module (this is built separately from WaterEngine). -AssetAllowlist optionally restricts the package to a reviewed media list. The player package requires arm64 with OpenGL ES 3 support. The build checks that every bundled ELF is AArch64 with 16 KiB-compatible load segments, including optional modules, and validates both the APK signature and ZIP alignment separately. Native libraries are extracted by Android with this SDK build. This is a locally signed debug preview, not a distribution-signing or device acceptance result.

- The Android source uses no game-specific hard-coded role, stage, logo, or rules. Optional game.touch_layout names a relative JSON file; the default data/touch_layout.json is detected if present. Authored left/right/up/down/confirm/back/reset and battle controls are mapped to the platform-independent per-tick input.
- Touch bounds are derived from the Android system bar/cutout insets. Hardware keyboard/Xbox-style face buttons are accepted where mapped, without assuming manufacturer key layout. Frame simulation pauses when the app is not visible or the render surface is absent; audio focus is relinquished offscreen.
- Verify on an authorized physical device: menu selections, 60 Hz fixed-input replay, move and simultaneous touch, KO/rematch, OK/cancel in paused flows, cold-start save, audio and surface after background/foreground, APK upgrade and rendering across device/GPU variants. Do not treat APK contents, signature, cross-compilation or an automated desktop replay as Android gameplay acceptance.

### HDR asset packaging and private builds

`build-project-debug.ps1` accepts optional `-VersionCode` (default 1) and
`-VersionName` (defaults remain the existing preview/check names). Packing a
`.ktx` requires a path under `assets/`, 64–2,200,000 bytes and an explicit
`-AssetAllowlist` with matching individual path + SHA-256. The shared runtime
environment parser checks that the file is the supported HDR cubemap; see
[scene environment](../docs/AUTHORING_ENVIRONMENT.md#authored-hdr-sky-and-baked-environment-reflections).
Do not include source panoramas or unrelated private media in a production APK.
