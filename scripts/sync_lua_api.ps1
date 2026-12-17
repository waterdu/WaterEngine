param(
    [switch]$Check
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$manifestPath = Join-Path $root "src\script\api_manifest.json"
$luaDefPath = Join-Path $root "tools\lua_defs\waterengine.lua"
$cppHeaderPath = Join-Path $root "include\waterengine\script_api_generated.hpp"

if (-not (Test-Path $manifestPath)) {
    [Console]::WriteLine("API_SYNC FAIL: missing manifest $manifestPath")
    exit 1
}

$raw = Get-Content $manifestPath -Raw -Encoding UTF8
$m = $raw | ConvertFrom-Json

# Compute stable SHA-256 of canonical manifest content (normalized LF).
$normRaw = $raw -replace "`r`n", "`n"
$sha = [System.Security.Cryptography.SHA256]::Create()
$hashBytes = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($normRaw))
$manifestHash = ([BitConverter]::ToString($hashBytes) -replace '-', '').ToLower()

# 1. Generate LuaLS declaration content (development-only, never loaded at runtime).
$luaLines = New-Object System.Collections.Generic.List[string]
$luaLines.Add("---@meta")
$luaLines.Add("-- AUTO-GENERATED from src/script/api_manifest.json (sha256=$manifestHash). Do not edit manually.")
$luaLines.Add("")
foreach ($cls in $m.classes) {
    $exactTag = if ($cls.exact) { " (exact)" } else { "" }
    $luaLines.Add("---@class $($cls.name)$exactTag")
    foreach ($f in $cls.fields) {
        $luaLines.Add("---@field $($f.name) $($f.type)")
    }
    $luaLines.Add("")
}
foreach ($g in $m.globals) {
    $luaLines.Add("---@class WaterEngineHostApi (exact)")
    $luaLines.Add("$($g.name) = {}")
    $luaLines.Add("")
    foreach ($fn in $g.functions) {
        foreach ($p in $fn.params) {
            $luaLines.Add("---@param $($p.name) $($p.type)")
        }
        foreach ($r in $fn.returns) {
            $luaLines.Add("---@return $($r.type) $($r.name)")
        }
        $paramNames = ($fn.params | ForEach-Object { $_.name }) -join ", "
        $luaLines.Add("function $($g.name).$($fn.name)($paramNames) end")
        $luaLines.Add("")
    }
}
$luaContent = ($luaLines -join "`n") + "`n"

# 2. Generate C++ contract header content.
$cppLines = New-Object System.Collections.Generic.List[string]
$cppLines.Add("#pragma once")
$cppLines.Add("// AUTO-GENERATED from src/script/api_manifest.json. Do not edit manually.")
$cppLines.Add("#include <array>")
$cppLines.Add("#include <cstdint>")
$cppLines.Add("#include <string_view>")
$cppLines.Add("")
$cppLines.Add("namespace waterengine::script::api {")
$cppLines.Add("inline constexpr uint32_t kManifestVersion = $($m.manifest_version)u;")
$cppLines.Add("inline constexpr std::string_view kManifestSha256 = `"$manifestHash`";")
$cppLines.Add("inline constexpr std::string_view kPinnedLuaVersion = `"$($m.lua_version)`";")
$simCls = $m.classes | Where-Object { $_.name -eq "SimSummary" } | Select-Object -First 1
$fieldLiterals = ($simCls.fields | ForEach-Object { "`"$($_.name)`"" }) -join ", "
$cppLines.Add("inline constexpr std::array<std::string_view, $($simCls.fields.Count)> kSimSummaryFields = {$fieldLiterals};")
$engGlobal = $m.globals | Where-Object { $_.name -eq "engine" } | Select-Object -First 1
$fnLiterals = ($engGlobal.functions | ForEach-Object { "`"$($_.name)`"" }) -join ", "
$cppLines.Add("inline constexpr std::array<std::string_view, $($engGlobal.functions.Count)> kEngineFunctions = {$fnLiterals};")
$cppLines.Add("} // namespace waterengine::script::api")
# Runtime registration also consumes the manifest so names cannot drift from LuaLS.
$cppLines.Add("")
$cppLines.Add('#define WATERENGINE_LUA_BINDINGS(X) ' + [char]92)
for ($i = 0; $i -lt $engGlobal.functions.Count; ++$i) {
    $suffix = if ($i -lt $engGlobal.functions.Count - 1) { " " + [char]92 } else { "" }
    $cppLines.Add("    X($($engGlobal.functions[$i].name))$suffix")
}
$cppContent = ($cppLines -join "`n") + "`n"

if ($Check) {
    if (-not (Test-Path $luaDefPath)) {
        [Console]::WriteLine("API_SYNC FAIL: drift detected (missing $luaDefPath)")
        exit 1
    }
    if (-not (Test-Path $cppHeaderPath)) {
        [Console]::WriteLine("API_SYNC FAIL: drift detected (missing $cppHeaderPath)")
        exit 1
    }
    $curLua = ((Get-Content $luaDefPath -Raw -Encoding UTF8) -replace "`r`n", "`n")
    $curCpp = ((Get-Content $cppHeaderPath -Raw -Encoding UTF8) -replace "`r`n", "`n")
    if ($curLua -ne $luaContent) {
        [Console]::WriteLine("API_SYNC FAIL: drift detected in $luaDefPath (run scripts/sync_lua_api.ps1)")
        exit 1
    }
    if ($curCpp -ne $cppContent) {
        [Console]::WriteLine("API_SYNC FAIL: drift detected in $cppHeaderPath (run scripts/sync_lua_api.ps1)")
        exit 1
    }
    [Console]::WriteLine("API_SYNC PASS: manifest_sha256=$manifestHash")
    exit 0
}

New-Item -ItemType Directory -Path (Split-Path -Parent $luaDefPath) -Force | Out-Null
New-Item -ItemType Directory -Path (Split-Path -Parent $cppHeaderPath) -Force | Out-Null
[System.IO.File]::WriteAllText($luaDefPath, $luaContent, (New-Object System.Text.UTF8Encoding($false)))
[System.IO.File]::WriteAllText($cppHeaderPath, $cppContent, (New-Object System.Text.UTF8Encoding($false)))
[Console]::WriteLine("API_SYNC GENERATED: manifest_sha256=$manifestHash")
exit 0
