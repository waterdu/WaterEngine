# Third-Party Notices

WaterEngine integrates or supports the following third-party open-source components. For the optional features that use them, follow the README to download and extract the dependencies into `build/deps/`.

| Component | Version | License | SHA-256 | Source |
|---|---|---|---|---|
| **Lua** | 5.4.9 | MIT | `2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6` | https://www.lua.org/ftp/ |
| **SDL3** | 3.4.22 (VC) | zlib | `8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b` | https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22 |
| **Google Filament** | 1.81.2 (Windows) | Apache-2.0 | `ef2b1bd335328b7bf03f61507b22042729130e90bb0aa8a345382713c5b3373a` | https://github.com/google/filament/releases/tag/v1.81.2 |
| **zstd** (bundled in Filament) | — | BSD | `7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8` | https://raw.githubusercontent.com/google/filament/v1.81.2/third_party/zstd/LICENSE |
| **LuaLS** (dev-only static analyzer) | 3.19.4 | MIT | `2e4c5e5bf7c0efc88af194c16e5defe2bda684ed9c26bdcdfeb8408ca889e95c` | https://github.com/LuaLS/lua-language-server/releases |

When redistributing binaries built with SDL3, Filament, or zstd, retain their respective license files (`SDL3-LICENSE.txt`, `Filament-LICENSE.txt`, `zstd-LICENSE.txt`) alongside the executable.
