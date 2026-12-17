[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$InputVideo,
    [Parameter(Mandatory=$true)][string]$CaptureWork,
    [Parameter(Mandatory=$true)][string]$MpfbZip,
    [Parameter(Mandatory=$true)][string]$OutDir,
    [Parameter(Mandatory=$true)][ValidatePattern('^[A-Za-z][A-Za-z0-9_-]{0,63}$')][string]$ActionName,
    [Parameter(Mandatory=$true)][ValidateRange(12,250)][int]$ExpectedFrames,
    [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string]$SourceNote,
    [string]$Blender = $env:BLENDER_EXE,
    [string]$MpfbProfile
)
$ErrorActionPreference = 'Stop'
function Get-Sha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace('-', '') }
    finally { $sha.Dispose(); $stream.Dispose() }
}
$repo = Split-Path -Parent $PSScriptRoot
$tool = Join-Path $repo 'tools/blender'
$asset = Join-Path $repo 'tools/assets/asset_tool.py'
$enc = [Text.UTF8Encoding]::new($false)
$commit = '543a7473a3445d498cd4bfaec7667abe68c2aee7'
$zipHash = 'C075B3E9B94B8E5556A5F03F4653602D02EA306DE08126E8F55ED6DEE28A2DAD'
$modelHash = '5134A3AAD27A58B93DA0088D431F366DA362B44E3CCFBE3462B3827A839011B1'
if ([string]::IsNullOrWhiteSpace($SourceNote)) { throw 'Record the source, license and exact source-video cut.' }
if (-not $Blender) { throw 'Set BLENDER_EXE or pass the absolute Blender 4.5.10 LTS executable path.' }
$Blender = (Resolve-Path -LiteralPath $Blender).ProviderPath
$py = Join-Path (Split-Path -Parent $Blender) '4.5/python/bin/python.exe'
if (-not (Test-Path -LiteralPath $py -PathType Leaf)) { throw 'The bundled Blender Python 3.11 executable is missing.' }
$version = & $Blender --version | Select-Object -First 1
if ($version -notmatch '^Blender 4\.5\.10 LTS') { throw "Expected Blender 4.5.10 LTS; got: $version" }
$InputVideo = (Resolve-Path -LiteralPath $InputVideo).ProviderPath
$CaptureWork = (Resolve-Path -LiteralPath $CaptureWork).ProviderPath
$MpfbZip = (Resolve-Path -LiteralPath $MpfbZip).ProviderPath
$OutDir = [IO.Path]::GetFullPath($OutDir)
if (Test-Path -LiteralPath $OutDir) { throw 'Output already exists. Use a new -OutDir; no overwrite supported.' }
if (-not $MpfbProfile) { $MpfbProfile = Join-Path (Split-Path -Parent $MpfbZip) 'blender-profile' }
$MpfbProfile = [IO.Path]::GetFullPath($MpfbProfile)
if ((Get-Sha256 $MpfbZip) -ne $zipHash) { throw 'MPFB 2.0.18 ZIP SHA-256 mismatch.' }
$model = Join-Path $CaptureWork 'models/pose_landmarker_full.task'
if (-not (Test-Path -LiteralPath $model -PathType Leaf) -or (Get-Sha256 $model) -ne $modelHash) {
    throw 'Missing or incorrect official MediaPipe Full v1 model.'
}
if (-not (Test-Path -LiteralPath (Join-Path $CaptureWork 'verified-pydeps') -PathType Container)) { throw 'Restore pinned Windows wheels under verified-pydeps.' }
$nx = Join-Path $CaptureWork 'blendarmocap_nx'
$got = & git -C $nx rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $got -ne $commit) { throw "Expected the official NX checkout at $commit" }
$changes = & git -C $nx status --porcelain --untracked-files=no
if ($LASTEXITCODE -ne 0 -or @($changes | Where-Object { $_ -cne ' M src/cgt_core/cgt_utils/prefs.json' }).Count) {
    throw 'NX tracked source files are modified; only the generated unstaged prefs.json may differ.'
}
$prefs = & git -C $nx show HEAD:src/cgt_core/cgt_utils/prefs.json
if ($LASTEXITCODE -ne 0 -or -not $prefs) { throw 'Unable to read pinned NX preferences.' }

function Invoke-Step([string]$Name,[string]$Program,[string[]]$Arguments) {
    Write-Host "ANIMATION $Name"
    & $Program @Arguments | Tee-Object -FilePath (Join-Path $OutDir ($Name+'.log')) | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$Name failed with code $LASTEXITCODE" }
}

[IO.Directory]::CreateDirectory($OutDir) | Out-Null
$state = [ordered]@{ status='incomplete'; source_note=$SourceNote; video_sha256=(Get-Sha256 $InputVideo)
    nx_commit=$commit; model_sha256=$modelHash; mpfb_archive_sha256=$zipHash; blender=$version
    expected_frames=$ExpectedFrames; capture_action=$ActionName }
function Write-State {
    [IO.File]::WriteAllText((Join-Path $OutDir 'run.json'),($state | ConvertTo-Json -Depth 4),$enc)
}
Write-State
$keys = @('BLENDER_USER_RESOURCES','BLENDER_USER_CONFIG','BLENDER_USER_SCRIPTS','BLENDER_USER_EXTENSIONS',
          'PYTHONNOUSERSITE','PYTHONDONTWRITEBYTECODE','MPLCONFIGDIR')
$before = @{}
foreach ($name in $keys) { $before[$name] = [Environment]::GetEnvironmentVariable($name,'Process'); [Environment]::SetEnvironmentVariable($name,$null,'Process') }
try {
    $env:BLENDER_USER_RESOURCES = Join-Path $OutDir 'nx-profile'
    $env:PYTHONNOUSERSITE = '1'
    $env:PYTHONDONTWRITEBYTECODE = '1'
    $env:MPLCONFIGDIR = Join-Path $OutDir 'matplotlib-cache'
    $common = @('--background','--factory-startup','--disable-autoexec','--offline-mode','--python-exit-code','23')
    $capture = Join-Path $OutDir 'capture'
    $prefFile = Join-Path $OutDir 'nx-prefs.json'
    [IO.File]::WriteAllLines($prefFile,[string[]]$prefs,$enc)
    Invoke-Step 'capture-nx' $Blender ($common + @('--python',(Join-Path $tool 'capture_nx.py'),'--',
        '--work',$CaptureWork,'--input',$InputVideo,'--output',$capture,'--action-name',$ActionName,'--prefs',$prefFile))
    $body = Get-Content -LiteralPath (Join-Path $capture 'capture-report.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($body.decoded_frames -ne $ExpectedFrames -or $body.tracked_frames -ne $ExpectedFrames -or $body.missed_frames.Count -ne 0) {
        throw 'The video duration or tracking coverage differs from -ExpectedFrames. Review the original cut before exporting.'
    }
    Invoke-Step 'readback-nx' $Blender ($common + @('--python',(Join-Path $tool 'verify_nx_motion.py'),'--',$capture))
    $env:BLENDER_USER_RESOURCES = $MpfbProfile
    $manifest = Join-Path $MpfbProfile 'extensions/user_default/mpfb/blender_manifest.toml'
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) {
        Invoke-Step 'install-mpfb' $Blender @('--offline-mode','--command','extension','install-file','-r','user_default','-e',$MpfbZip)
    }
    if ((Get-Content -LiteralPath $manifest -Raw) -notmatch '(?m)^version\s*=\s*"2\.0\.18"\s*$') { throw 'MPFB profile is not version 2.0.18.' }
    $rig = Join-Path $OutDir 'human'
    Invoke-Step 'autorig' $Blender @('--background','--disable-autoexec','--offline-mode','--python-exit-code','23',
        '--python',(Join-Path $tool 'auto_rig_human.py'),'--','--out-dir',$rig)
    $env:BLENDER_USER_RESOURCES = Join-Path $OutDir 'nx-profile'
    $fbx = Join-Path $capture 'nx-exercise.fbx'
    $out = Join-Path $OutDir 'export'
    Invoke-Step 'retarget' $Blender ($common + @('--python',(Join-Path $tool 'export_character.py'),'--',
        '--model',(Join-Path $rig 'model.fbx'),'--retarget-anim',$fbx,
        '--retarget-map',(Join-Path $tool 'maps/rigify_basic_to_mpfb_game.json'),'--out-dir',$out))
    $fbxHash = (Get-Sha256 $fbx)
    $seconds = (($ExpectedFrames-1)/24).ToString([Globalization.CultureInfo]::InvariantCulture)
    $glb = Join-Path $out 'character.glb'
    $report = Join-Path $out 'report.json'
    Invoke-Step 'audit' $py @('-B',$asset,'animation',$glb,'--report',$report,
        '--clip','nx-exercise','--expect-seconds',$seconds,'--expect-source-sha256',$fbxHash)
    $result = Get-Content -LiteralPath (Join-Path $OutDir 'audit.log') -Raw | ConvertFrom-Json
    if ($result.clips[0].reported_bake.matched_bone_count -ne 22 -or
        $result.skin_joint_counts.Count -ne 1 -or $result.skin_joint_counts[0] -ne 53) {
        throw 'GLB does not have the expected 22 remaps and 53 skin joints.'
    }
    $state['status'] = 'technical_validation_passed'
    $state['fbx_sha256'] = $fbxHash
    $state['glb_sha256'] = (Get-Sha256 $glb)
    $state['report_sha256'] = (Get-Sha256 $report)
    $state['clip'] = 'nx-exercise'
    Write-State
    Write-Output "ANIMATION_GLB $glb"
    Write-Output "ANIMATION_REPORT $report"
} catch {
    $state['error'] = $_.Exception.Message
    Write-State
    throw
} finally {
    foreach ($name in $keys) { [Environment]::SetEnvironmentVariable($name,$before[$name],'Process') }
}
