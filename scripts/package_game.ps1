param(
    [Parameter(Mandatory)][string]$GameDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BuildDir='build\we-runner',
    [string]$PluginDir,
    [string]$RuntimeRedistDir,
    [string]$AssetAllowlist,
    [string]$SdkOutDir,
    [switch]$SkipLuaCheck,
    [switch]$VerifyGraphics
)

$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$utf8=[Text.UTF8Encoding]::new($false)
$NL=[Environment]::NewLine
function ResolveOrdinary([string]$p,[switch]$Directory) {
    $item=Get-Item -LiteralPath $p -Force
    if ($item.PSIsContainer -ne $Directory.IsPresent -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "PACKAGE FAIL: unexpected or redirected path $p"
    }
    return $item.FullName
}
function ContentFiles([string]$dir) {
    foreach ($item in Get-ChildItem -LiteralPath $dir -Force) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "PACKAGE FAIL: redirected item $($item.FullName)" }
        if ($item.PSIsContainer) { ContentFiles $item.FullName }
        else { $item }
    }
}
function SameOrUnder([string]$child,[string]$parent) {
    $cmp=[StringComparison]::OrdinalIgnoreCase
    $separator=[IO.Path]::DirectorySeparatorChar
    $parent=$parent.TrimEnd('\','/')
    $child=$child.TrimEnd('\','/')
    return $child.Equals($parent,$cmp) -or $child.StartsWith(($parent+$separator),$cmp)
}
function OutputPath([string]$p,[string]$source) {
    # PowerShell's provider location changes independently of the process working directory.
    $provider=$null
    $drive=$null
    $candidate=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($p,[ref]$provider,[ref]$drive)
    if (-not $provider -or $provider.Name -ne 'FileSystem') {
        throw "PACKAGE FAIL: output must use the filesystem: $p"
    }
    $final=[IO.Path]::GetFullPath($candidate).TrimEnd('\','/')
    if ((SameOrUnder $final $source) -or (Test-Path -LiteralPath $final)) {
        throw "PACKAGE FAIL: choose a new output directory outside the author project: $final"
    }
    # Refuse redirects along the ancestor chain before creating any directories.
    for ($parent=[IO.Path]::GetDirectoryName($final); $parent; $parent=[IO.Path]::GetDirectoryName($parent)) {
        if (Test-Path -LiteralPath $parent) { $null=ResolveOrdinary $parent -Directory }
    }
    return $final
}
function Stage([string]$final) {
    $parent=[IO.Path]::GetDirectoryName($final)
    [void][IO.Directory]::CreateDirectory($parent)
    $null=ResolveOrdinary $parent -Directory
    $stage=Join-Path $parent ('.pending-'+[Guid]::NewGuid().ToString('N'))
    [void][IO.Directory]::CreateDirectory($stage)
    return @{path=$stage; final=$final}
}
function Put([string]$from,[string]$to) {
    $file=ResolveOrdinary $from
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
    [IO.File]::Copy($file,$to)
}
function PackageHash([string]$path) {
    $file = [IO.File]::OpenRead($path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($file)).Replace('-', '').ToLowerInvariant() }
    finally { $sha.Dispose(); $file.Dispose() }
}
function HashIndex([string]$dir) {
    $rows=foreach($item in ContentFiles $dir) {
        [pscustomobject][ordered]@{path=$item.FullName.Substring($dir.Length+1).Replace('\','/');bytes=$item.Length;sha256=(PackageHash $item.FullName)}
    }
    return @($rows | Sort-Object -Property path)
}
$game=ResolveOrdinary $GameDir -Directory
if (-not $PSBoundParameters.ContainsKey('BuildDir')) { $BuildDir=Join-Path $root $BuildDir }
$build=ResolveOrdinary $BuildDir -Directory
$config=Get-Content -LiteralPath (ResolveOrdinary (Join-Path $game 'game.json')) -Raw -Encoding UTF8 | ConvertFrom-Json
if ($config.match_module -and $config.match_module -cnotmatch '^[a-z0-9_-]{1,64}$') { throw 'PACKAGE FAIL: bad match module id' }
$studioProfile=$config.render_profile -is [string] -and $config.render_profile -like 'studio-*-v1'
if ($studioProfile) {
    $buildInfo=& (ResolveOrdinary (Join-Path $build 'waterengine_runner.exe')) --build-info
    if ($LASTEXITCODE -ne 0 -or ($buildInfo -join ' ') -notmatch '(?:[=,])studio-render-profile-v1(?:,|$)') {
        throw 'PACKAGE FAIL: Studio render profile requires studio-render-profile-v1'
    }
}
if (-not $PluginDir) { $PluginDir=Join-Path $build 'plugins' }
$runtime=@('waterengine_runner.exe','SDL3.dll','hud_overlay.filamat','arena_floor.filamat','toon.filamat','toon_alpha.filamat')
# Optional in older SDKs, part of current desktop builds.
foreach ($asset in @('toon_mask.filamat','vfx_unlit.filamat')) {
    if (Test-Path -LiteralPath (Join-Path $build $asset) -PathType Leaf) { $runtime += $asset }
}
$crt=@('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll')
if (-not $RuntimeRedistDir) {
    $bundled=$build
    if (Test-Path -LiteralPath (Join-Path $bundled 'vcruntime140.dll') -PathType Leaf) { $RuntimeRedistDir=$bundled }
}
if (-not $RuntimeRedistDir) { throw 'PACKAGE FAIL: specify -RuntimeRedistDir with the official x64 Visual C++ runtime redist directory' }
$redist=ResolveOrdinary $RuntimeRedistDir -Directory
$licenses=[ordered]@{
    'WaterEngine-LICENSE.txt'='LICENSE'
    'THIRD_PARTY_NOTICES.md'='THIRD_PARTY_NOTICES.md'
    'SDL3-LICENSE.txt'='build\deps\SDL3-3.4.22\LICENSE.txt'
    'Filament-LICENSE.txt'='build\deps\filament-1.81.2\LICENSE'
    'zstd-LICENSE.txt'='build\deps\zstd-LICENSE.txt'
    'Lua-5.4.9-license.html'='build\deps\lua-5.4.9\doc\readme.html'
}
function LicenseSource([string]$name) {
    if (Test-Path -LiteralPath (Join-Path $build 'notices')) { return Join-Path (Join-Path $build 'notices') $name }
    return Join-Path $root $licenses[$name]
}

$allow=@{}
if ($AssetAllowlist) {
    $ledger=Get-Content -LiteralPath (ResolveOrdinary $AssetAllowlist) -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach ($entry in $ledger.assets) {
        if ($entry.path -cnotmatch '^assets/[\w./-]+$' -or $entry.sha256 -notmatch '^[a-fA-F0-9]{64}$' -or $allow.ContainsKey($entry.path)) {
            throw 'PACKAGE FAIL: malformed asset allowlist'
        }
        $allow[$entry.path]=$entry.sha256.ToLowerInvariant()
    }
}
$radiance=@{}
# KTX1 is only the renderer's already-supported scene cubemap, not an arbitrary
# second texture format. The staged Runner validates mip spans and packed pixels.
if ($config.presentation -is [string] -and $config.presentation -cnotmatch '(^|/)\.' -and
    $config.presentation -cmatch '^[A-Za-z0-9_-]+(?:/[A-Za-z0-9_.-]+)*\.json$') {
    $present=Get-Content -LiteralPath (ResolveOrdinary (Join-Path $game $config.presentation)) -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($present.levels) {
        foreach ($level in $present.levels.PSObject.Properties) {
            $r=$level.Value.environment.radiance
            foreach ($rel in @($r.sky,$r.reflections,$r.mobile_sky)) {
                if ($rel -is [string] -and $rel -cmatch '^assets/(?:[A-Za-z0-9_-]+/)*[A-Za-z0-9_.-]+\.ktx$' -and $rel -cnotmatch '(^|/)\.') {
                    $radiance[$rel]=$true
                }
            }
        }
    }
}
$files=@(ContentFiles $game)
$media=0
foreach ($item in $files) {
    $rel=$item.FullName.Substring($game.Length+1).Replace('\','/')
    if ($rel -match '(^|/)\.') { throw "PACKAGE FAIL: hidden author path $rel" }
    $ext=$item.Extension.ToLowerInvariant()
    if ($ext -in '.lua','.json') { continue }
    $isSceneKtx=$ext -ceq '.ktx' -and $radiance.ContainsKey($rel)
    if ($isSceneKtx) {
        $header=[byte[]]::new(12)
        $stream=[IO.File]::OpenRead($item.FullName)
        try {
            if ($stream.Length -lt 64 -or $stream.Length -gt 8500000 -or $stream.Read($header,0,12) -ne 12 -or
                [BitConverter]::ToString($header) -cne 'AB-4B-54-58-20-31-31-BB-0D-0A-1A-0A') {
                throw "PACKAGE FAIL: expected a bounded scene KTX1 cubemap: $rel"
            }
        } finally { $stream.Dispose() }
    }
    if (-not $rel.StartsWith('assets/') -or (-not $isSceneKtx -and
        $ext -notin '.glb','.wav','.ogg','.png','.jpg','.jpeg','.webp','.bmp','.ktx2','.ttf','.otf','.ico')) {
        throw "PACKAGE FAIL: author tree may contain only Lua, JSON and assets: $rel"
    }
    if ($AssetAllowlist -and (-not $allow.ContainsKey($rel) -or $allow[$rel] -cne (PackageHash $item.FullName))) {
        throw "PACKAGE FAIL: media not on reviewed allowlist or changed: $rel"
    }
    ++$media
}
if ($AssetAllowlist -and $allow.Count -ne $media) { throw 'PACKAGE FAIL: absent allowlisted media' }
if (-not $SkipLuaCheck -and @($files | Where-Object { $_.Extension -ieq '.lua' }).Count -gt 0) {
    $check=Join-Path $PSScriptRoot 'check_lua.ps1'
    if (-not (Test-Path -LiteralPath $check)) { throw 'PACKAGE FAIL: use -SkipLuaCheck for a prebuilt SDK with no LuaLS' }
    & powershell -NoProfile -ExecutionPolicy Bypass -File $check -ScriptsDir $game -BuildDir $build
    if ($LASTEXITCODE -ne 0) { throw 'PACKAGE FAIL: Lua validation failed' }
}
$outPath=OutputPath $OutDir $game
if ($SdkOutDir) {
    $sdkPath=OutputPath $SdkOutDir $game
    if ((SameOrUnder $outPath $sdkPath) -or (SameOrUnder $sdkPath $outPath)) {
        throw 'PACKAGE FAIL: player package and SDK output directories must not overlap'
    }
}
$out=Stage $outPath
if ($SdkOutDir) { $sdk=Stage $sdkPath }
foreach ($item in $files) { Put $item.FullName (Join-Path ($out.path+'\game') ($item.FullName.Substring($game.Length+1))) }
foreach ($item in $runtime) { Put (Join-Path $build $item) (Join-Path ($out.path+'\engine') $item) }
foreach ($item in $crt) { Put (Join-Path $redist $item) (Join-Path ($out.path+'\engine') $item) }
foreach ($item in $licenses.Keys) { Put (LicenseSource $item) (Join-Path ($out.path+'\notices') $item) }
$run='"%~dp0engine\waterengine_runner.exe" --game "%~dp0game"'
$native=@()
if ($config.match_module) {
    $PluginDir=ResolveOrdinary $PluginDir -Directory
    $id=[string]$config.match_module+'.dll'
    Put (Join-Path $PluginDir $id) (Join-Path ($out.path+'\engine\plugins') $id)
    foreach ($item in $crt) { Put (Join-Path $redist $item) (Join-Path ($out.path+'\engine\plugins') $item) }
    $run+=' --native'
    $native+='--native'
}
[IO.File]::WriteAllText((Join-Path $out.path 'Run.cmd'),('@echo off'+$NL+$run+$NL+'exit /b %errorlevel%'+$NL),[Text.Encoding]::ASCII)
$runner=Join-Path $out.path 'engine\waterengine_runner.exe'
$v=& $runner --version
if ($LASTEXITCODE -ne 0 -or -not $v) { throw 'PACKAGE FAIL: Runner unavailable' }
& $runner --game (Join-Path $out.path 'game') @native --headless --verify-install
if ($LASTEXITCODE -ne 0) { throw 'PACKAGE FAIL: install/ABI self-test failed' }
if ($VerifyGraphics) {
    & $runner --game (Join-Path $out.path 'game') @native --desktop-smoke --verify-install
    if ($LASTEXITCODE -ne 0) { throw 'PACKAGE FAIL: graphics self-test failed' }
    if ($studioProfile) {
        & $runner --game (Join-Path $out.path 'game') @native --desktop-smoke
        if ($LASTEXITCODE -ne 0) { throw 'PACKAGE FAIL: authored Studio scene failed to render' }
    }

}
$m=[ordered]@{schema=1;platform='windows-x64';engine=[string]$v;game=[string]$config.id;match_module=[string]$config.match_module
    match_abi=$(if ($config.match_module) {1} else {0}); reviewed_media=[bool]$AssetAllowlist; graphics_probe=[bool]$VerifyGraphics; files=(HashIndex $out.path)}
[IO.File]::WriteAllText((Join-Path $out.path 'RELEASE_MANIFEST.json'),($m | ConvertTo-Json -Depth 7)+$NL,$utf8)
[IO.Directory]::Move($out.path,$out.final)
"PACKAGE PASS out=$($out.final) files=$($m.files.Count)"

if ($SdkOutDir) {
    foreach ($item in $runtime) { Put (Join-Path $build $item) (Join-Path ($sdk.path+'\engine') $item) }
    foreach ($item in $crt) { Put (Join-Path $redist $item) (Join-Path ($sdk.path+'\engine') $item) }
    foreach ($item in $licenses.Keys) { Put (LicenseSource $item) (Join-Path ($sdk.path+'\engine\notices') $item) }
    foreach ($item in @('scripts\package_game.ps1','tools\lua_defs\waterengine.lua','tools\blender\export_static_glb.py','include\waterengine\runner\match_module.h')) {
        Put (Join-Path $root $item) (Join-Path $sdk.path $item)
    }
    $template=ResolveOrdinary (Join-Path $root 'templates\lua-game') -Directory
    Put (Join-Path $template 'README.md') (Join-Path $sdk.path 'README.md')
    foreach ($item in ContentFiles $template) {
        if ($item.FullName -ceq (Join-Path $template 'README.md')) { continue }
        Put $item.FullName (Join-Path ($sdk.path+'\templates\lua-game') ($item.FullName.Substring($template.Length+1)))
    }
    $sm=[ordered]@{schema=1; platform='windows-x64';engine=[string]$v;files=(HashIndex $sdk.path)}
    [IO.File]::WriteAllText((Join-Path $sdk.path 'SDK_MANIFEST.json'),($sm | ConvertTo-Json -Depth 7)+$NL,$utf8)
    [IO.Directory]::Move($sdk.path,$sdk.final)
    "SDK PASS out=$($sdk.final) files=$($sm.files.Count)"
}
