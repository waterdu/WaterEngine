param(
    [Parameter(Mandatory)][string]$GameDir,
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$RuntimeRedistDir,
    [Parameter(Mandatory)][string]$Work,
    [switch]$VerifyGraphics
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$pack=Join-Path $root 'scripts\package_game.ps1'
if (Test-Path -LiteralPath $Work) { throw 'Choose a new test output directory' }
$null=New-Item -ItemType Directory -Path $Work
$testArgs=@('-GameDir',$GameDir,'-BuildDir',$BuildDir,'-RuntimeRedistDir',$RuntimeRedistDir)
function Invoke-Pack([string[]]$args2,[string]$name) {
    # Native stderr on Windows PowerShell is expected for negative fixtures.
    $ErrorActionPreference='Continue'
    $lines = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $pack @args2 2>&1 | ForEach-Object { "$_" }
    $rc=$LASTEXITCODE
    $lines | Set-Content -LiteralPath (Join-Path $Work "$name.log") -Encoding UTF8
    return @{ Code=$rc; Text=($lines -join "`n") }
}
# Fixture input is a launcher-created project only, not the source/offline tree.
foreach($case in 'unreferenced','bad-header') {
    $data=Join-Path $Work "$case-game"
    Copy-Item -LiteralPath $GameDir -Destination $data -Recurse
    if($case -eq 'unreferenced'){
        Copy-Item -LiteralPath (Join-Path $GameDir 'assets\studio-reflections.ktx') -Destination (Join-Path $data 'assets\extra.ktx')
        $expect='author tree may contain only Lua, JSON and assets: assets/extra.ktx'
    }else{
        [IO.File]::WriteAllBytes((Join-Path $data 'assets\studio-reflections.ktx'),[byte[]]::new(64))
        $expect='expected a bounded scene KTX1 cubemap: assets/studio-reflections.ktx'
    }
    $badOut=Join-Path $Work "$case-output"
    $r=Invoke-Pack @('-GameDir',$data,'-BuildDir',$BuildDir,'-RuntimeRedistDir',$RuntimeRedistDir,'-OutDir',$badOut,'-SkipLuaCheck') $case
    if($r.Code -eq 0 -or -not $r.Text.Contains($expect) -or (Test-Path -LiteralPath $badOut)) {
        throw "Fixture $case did not fail safely: $($r.Text)"
    }
    Write-Output "STUDIO PACKAGE rejected $case without creating a player"
}
$allowPath=Join-Path $Work 'media-ledger.json'
$files=@( Get-ChildItem -File -LiteralPath (Join-Path $GameDir 'assets') | Where-Object { $_.Extension.ToLowerInvariant() -notin '.json','.lua' } | ForEach-Object {
    [pscustomobject]@{path="assets/$($_.Name)";sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}
})
[IO.File]::WriteAllText($allowPath,(@{assets=$files}|ConvertTo-Json -Depth 4),[Text.UTF8Encoding]::new($false))
$out=Join-Path $Work 'player'
$args2=$testArgs+@('-OutDir',$out,'-AssetAllowlist',$allowPath)
if($VerifyGraphics){$args2+='-VerifyGraphics'}
$r=Invoke-Pack $args2 'verified'
if($r.Code -ne 0 -or -not $r.Text.Contains('PACKAGE PASS') -or
   ($VerifyGraphics -and -not $r.Text.Contains('RUNNER_SCENE_RADIANCE sky=0 reflections=1'))) {
    throw "Studio package did not validate/render: $($r.Text)"
}
$m=Get-Content -LiteralPath (Join-Path $out 'RELEASE_MANIFEST.json') -Encoding UTF8 -Raw | ConvertFrom-Json
if(-not $m.reviewed_media -or $m.files.path -notcontains 'game/assets/studio-reflections.ktx' -or
   $m.files.path -notcontains 'Run.cmd'){ throw 'Manifest or entry is incomplete' }
if((Get-ChildItem -LiteralPath (Join-Path $out 'game') -Recurse -File).Extension -contains '.py'){ throw 'Offline source is present in player' }
Write-Output "STUDIO PACKAGE PASS player=$out files=$($m.files.Count)"
