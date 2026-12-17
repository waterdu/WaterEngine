param(
    [string]$ScriptsDir = "tests\lua_samples",
    [string]$BuildDir = "build\win-x64",
    [switch]$VerifyNegatives
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }
$luacExe = Join-Path $build "luac.exe"
$lualsExe = Join-Path $root "build\deps\lua-language-server-3.19.4\bin\lua-language-server.exe"
$luarcPath = Join-Path $root "tools\lua_defs\.luarc.json"
$syncScript = Join-Path $root "scripts\sync_lua_api.ps1"

if (-not (Test-Path -LiteralPath $luacExe -PathType Leaf)) {
    [Console]::WriteLine("D02B FAIL: missing luac tool: $luacExe")
    exit 1
}
if (-not (Test-Path -LiteralPath $lualsExe -PathType Leaf)) {
    [Console]::WriteLine("D02B FAIL: missing LuaLS tool: $lualsExe")
    exit 1
}
if (-not (Test-Path $luarcPath)) {
    [Console]::WriteLine("D02B FAIL: missing LuaLS config: $luarcPath")
    exit 1
}

function Run-LuaLSCheck([string]$targetPath, [string]$outDir) {
    New-Item -ItemType Directory -Path $outDir -Force | Out-Null
    $reportPath = Join-Path $outDir "check.json"
    $meta = Join-Path $outDir "meta"
    $resolvedLuarc = Join-Path $outDir "luarc.resolved.json"
    $defsAbs = (Join-Path $root "tools\lua_defs") -replace '\\', '/'
    $cfgRaw = Get-Content $luarcPath -Raw -Encoding UTF8
    $cfgRaw = $cfgRaw -replace '"tools/lua_defs"', "`"$defsAbs`""
    [System.IO.File]::WriteAllText($resolvedLuarc, $cfgRaw, (New-Object System.Text.UTF8Encoding($false)))
    $null = & $lualsExe --check $targetPath --configpath $resolvedLuarc --checklevel=Warning --logpath $outDir --metapath $meta --check_out_path $reportPath
    $code = $LASTEXITCODE
    if (-not (Test-Path $reportPath)) {
        return @{ Ok = $false; Reason = "missing_diagnostic_report"; Diagnostics = @(); ReportPath = $reportPath }
    }
    $raw = Get-Content $reportPath -Raw -Encoding UTF8
    if ([string]::IsNullOrWhiteSpace($raw)) {
        return @{ Ok = $false; Reason = "empty_diagnostic_report"; Diagnostics = @(); ReportPath = $reportPath }
    }
    $parsed = $raw | ConvertFrom-Json
    $diags = @()
    if ($null -ne $parsed -and -not ($parsed -is [System.Array]) -and ($parsed -is [PSCustomObject])) {
        foreach ($prop in $parsed.PSObject.Properties) {
            foreach ($d in $prop.Value) {
                $diags += @{ File = $prop.Name; Code = "$($d.code)"; Message = "$($d.message)"; Severity = $d.severity }
            }
        }
    }
    if (($raw -notmatch "^\s*\[\s*\]\s*$" -and $parsed -isnot [PSCustomObject]) -or
        ($code -ne [int]($diags.Count -gt 0))) {
        throw "D02B FAIL: inconsistent LuaLS report exit=$code report=$reportPath"
    }
    return @{ Ok = $true; Reason = ""; Diagnostics = $diags; ReportPath = $reportPath }
}

# 1. Verify API manifest <-> LuaLS defs <-> C++ header sync (no drift).
$syncOut = & powershell -NoProfile -ExecutionPolicy Bypass -File $syncScript -Check
if ($LASTEXITCODE -ne 0) {
    [Console]::WriteLine("D02B FAIL: declaration_drift ($($syncOut -join ' '))")
    exit 1
}


$docSync = Join-Path $root "scripts\sync_public_api_docs.ps1"
$docSyncOut = & powershell -NoProfile -ExecutionPolicy Bypass -File $docSync -Check
if ($LASTEXITCODE -ne 0) {
    [Console]::WriteLine("D02B FAIL: api_docs_drift ($($docSyncOut -join ' '))")
    exit 1
}

# 2. Check runtime scripts directory (never load tools/lua_defs as runtime scripts).
$targetDir = if ([System.IO.Path]::IsPathRooted($ScriptsDir)) { $ScriptsDir } else { Join-Path $root $ScriptsDir }
if (-not (Test-Path -LiteralPath $targetDir -PathType Container)) {
    [Console]::WriteLine("D02B FAIL: scripts directory not found: $targetDir")
    exit 1
}
$luaFiles = @(Get-ChildItem -LiteralPath $targetDir -Filter *.lua -Recurse -File)
if ($luaFiles.Count -eq 0) {
    [Console]::WriteLine("D02B FAIL: zero runtime scripts found in $targetDir")
    exit 1
}

# 3. Syntax check each script with version-matched luac -p.
foreach ($f in $luaFiles) {
    & $luacExe -p $f.FullName
    if ($LASTEXITCODE -ne 0) {
        [Console]::WriteLine("D02B FAIL: syntax_error file=$($f.FullName)")
        exit 1
    }
}

# 4. Run LuaLS batch diagnostics and inspect actual report JSON.
# Keep external diagnostics outside the engine and isolate concurrent invocations.
$base = if ($PSBoundParameters.ContainsKey("ScriptsDir")) { [IO.Path]::GetTempPath() } else { $build }
$reports = Join-Path $base "d02b-$([guid]::NewGuid())"
$runDir = Join-Path $reports "positive"
$res = Run-LuaLSCheck $targetDir $runDir
if (-not $res.Ok) {
    [Console]::WriteLine("D02B FAIL: luals_report_error reason=$($res.Reason) report=$($res.ReportPath)")
    exit 1
}
if ($res.Diagnostics.Count -gt 0) {
    $first = $res.Diagnostics[0]
    [Console]::WriteLine("D02B FAIL: static_diagnostic count=$($res.Diagnostics.Count) first_code=$($first.Code) file=$($first.File) msg=$($first.Message) report=$($res.ReportPath)")
    exit 1
}


if ($VerifyNegatives) {
    $negDir = Join-Path $root "tests\lua_negatives"

    # Negative A: syntax error rejected by luac -p
    $synFile = Join-Path $negDir "syntax_missing_end.lua"
    if (-not (Test-Path -LiteralPath $synFile -PathType Leaf)) { throw "Missing fixture $synFile" }
    # Windows PowerShell treats redirected native stderr as an error record.
    $ErrorActionPreference = "Continue"
    $syntaxError = & $luacExe -p $synFile 2>&1
    $ErrorActionPreference = "Stop"
    if ($LASTEXITCODE -ne 1 -or "$syntaxError" -notmatch "expected") {
        [Console]::WriteLine("D02B NEG FAIL: syntax_missing_end.lua was not rejected by luac -p")
        exit 1
    }
    [Console]::WriteLine("D02B NEG PASS [syntax/luac]: syntax_missing_end.lua rejected")

    # Negative B/C/D: static errors rejected by LuaLS diagnostic report
    $staticCases = @(
        @{ File = "static_typo_heath.lua";     ExpectedCode = "undefined-field" },
        @{ File = "static_param_type.lua";     ExpectedCode = "param-type-mismatch" },
        @{ File = "static_unknown_global.lua"; ExpectedCode = "undefined-global" },
        @{ File = "static_presentation_type.lua"; ExpectedCode = "param-type-mismatch" }
    )
    foreach ($c in $staticCases) {
        $fp = Join-Path $negDir $c.File
        $nOutDir = Join-Path $reports "neg-$($c.ExpectedCode)"
        $nSrcDir = Join-Path $nOutDir "src"

        New-Item -ItemType Directory -Path $nSrcDir -Force | Out-Null
        Copy-Item $fp (Join-Path $nSrcDir $c.File) -Force
        $nr = Run-LuaLSCheck $nSrcDir $nOutDir
        $codes = @($nr.Diagnostics | ForEach-Object { $_.Code })
        if (-not $nr.Ok -or ($codes -notcontains $c.ExpectedCode)) {
            [Console]::WriteLine("D02B NEG FAIL [static/luals]: $($c.File) expected=$($c.ExpectedCode) got=($($codes -join ',')) report=$($nr.ReportPath)")
            exit 1
        }
        [Console]::WriteLine("D02B NEG PASS [static/luals]: $($c.File) rejected with $($c.ExpectedCode)")
    }

    # Negative E: deliberate declaration drift must fail sync check
    $sandbox = Join-Path $reports "drift"
    foreach ($file in @("scripts\sync_lua_api.ps1", "src\script\api_manifest.json",
                        "include\waterengine\script_api_generated.hpp", "tools\lua_defs\waterengine.lua")) {
        $dest = Join-Path $sandbox $file
        New-Item -ItemType Directory -Path (Split-Path -Parent $dest) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $root $file) -Destination $dest
    }
    $copyDef = Join-Path $sandbox "tools\lua_defs\waterengine.lua"
    [IO.File]::AppendAllText($copyDef, "-- deliberate drift")
    $copySync = Join-Path $sandbox "scripts\sync_lua_api.ps1"
    $driftOut = & powershell -NoProfile -ExecutionPolicy Bypass -File $copySync -Check
    if ($LASTEXITCODE -ne 1 -or "$driftOut" -notlike "*drift detected in *waterengine.lua*") {
        throw "D02B NEG FAIL [drift]: $driftOut"
    }
    [Console]::WriteLine("D02B NEG PASS [drift/sync]: deliberate declaration drift rejected")

    $docScript = Join-Path $sandbox "scripts\sync_public_api_docs.ps1"
    $docCopy = Join-Path $sandbox "docs\LUA_API_SIGNATURES.md"
    New-Item -ItemType Directory -Path (Split-Path -Parent $docCopy) -Force | Out-Null
    Copy-Item -LiteralPath $docSync -Destination $docScript
    Copy-Item -LiteralPath (Join-Path $root "docs\LUA_API_SIGNATURES.md") -Destination $docCopy
    $docsOk = & powershell -NoProfile -ExecutionPolicy Bypass -File $docScript -Check
    if ($LASTEXITCODE -ne 0) { throw "D02B NEG FAIL [api docs setup]: $docsOk" }
    [IO.File]::AppendAllText($docCopy, "deliberate documentation drift")
    $docsDrift = & powershell -NoProfile -ExecutionPolicy Bypass -File $docScript -Check
    if ($LASTEXITCODE -ne 1 -or "$docsDrift" -notlike "*drift detected in docs/LUA_API_SIGNATURES.md*") {
        throw "D02B NEG FAIL [api docs drift]: $docsDrift"
    }
    [Console]::WriteLine("D02B NEG PASS [api docs/sync]: deliberate documentation drift rejected")

}
[Console]::WriteLine("D02B PASS: scripts=$($luaFiles.Count) luac=ok luals=0_diagnostics sync=ok report=$($res.ReportPath)")
exit 0
