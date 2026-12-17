# Rebuild WaterEngine from source (Windows x64)

This is a source-only candidate. It does not include dependency archives, installed tools, build outputs, a game, or any private module. Use these commands for the current preview.

## Toolchain and dependencies

Use Windows x64 with an OpenGL-capable driver, an x64 Visual Studio C++ Developer command prompt or developer PowerShell (MSVC and a Windows SDK), CMake 3.21 or newer, Ninja, and Windows tar. PowerShell 5.1 or newer is supported by the Windows setup and package scripts. Python and Blender are only for optional offline tools. Use the source archive from a new directory, without an existing CMake cache or build tree.

### Configure and test engine, desktop and scripting

From the extracted source root in the x64 developer shell:

~~~powershell
.\scripts\setup.ps1
# For an offline build, provide the exact five original archives/files instead:
# .\scripts\setup.ps1 -FromArchives <directory>
cmake -S . -B build/preview -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DWATERENGINE_SCRIPT=ON -DWATERENGINE_DESKTOP=ON
cmake --build build/preview --parallel
ctest --test-dir build/preview --output-on-failure
.\scripts\check_lua.ps1 -BuildDir build/preview
.\build\preview\waterengine_runner.exe --game .\templates\lua-game --headless --ticks 3
.\build\preview\waterengine_runner.exe --game .\templates\lua-game --desktop-smoke
~~~

The exact archive names, official download URLs and SHA-256 digests are in [the Windows dependency lock](../scripts/dependencies-win-x64.json). Setup verifies archives before extraction and does not overwrite unrecognized pre-existing dependencies. For core-only CTest, leave both feature options off; no dependency install is required. For Lua without desktop, use the Lua dependency profile and keep desktop off. This setup does not install the compiler, SDK, or components system-wide.

### Binary distribution is outside this source preview

Use the from-source commands above for this preview. Do not assume a prebuilt Windows SDK is ready to redistribute: separately validate the runnable DLL/import closure on a clean Windows installation and review notices/redistribution terms for the actual dependencies bundled. Game runtime plugins and proprietary content are not distributed here.

[Android preview and its device-validation boundary](../android/ANDROID_PLAYER.md).
