[CmdletBinding(DefaultParameterSetName='Edit')]
param(
    [Parameter(ParameterSetName='Export',Mandatory=$true)][switch]$Export,
    [Parameter(ParameterSetName='Prepare',Mandatory=$true)][switch]$PrepareOnly,
    [Parameter(ParameterSetName='Edit')][switch]$Wait,
    [string]$Blender,
    [string]$Project,
    [Parameter(ParameterSetName='Export')][string]$OutDir,
    [string]$Rig = 'WorkbenchRig',
    [string]$Action = 'reach',
    [string]$Hand = 'hand.R'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$base = Join-Path $repo 'build\animation-workbench'
$tool = Join-Path $repo 'tools\blender\animation_workbench.py'
$exporter = Join-Path $repo 'tools\blender\export_character.py'

function Find-Blender {
    foreach ($candidate in @($Blender,$env:BLENDER_EXE)) {
        if (-not $candidate) { continue }
        if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            throw "Blender executable not found: $candidate"
        }
        return (Resolve-Path -LiteralPath $candidate).ProviderPath
    }
    $onPath = Get-Command blender.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    $locations = @($env:ProgramFiles,$env:ProgramW6432)
    $locations += @(Get-PSDrive -PSProvider FileSystem | ForEach-Object { Join-Path $_.Root 'Program Files' })
    $found = foreach ($location in $locations | Where-Object { $_ } | Select-Object -Unique) {
        $folder = Join-Path $location 'Blender Foundation'
        if (Test-Path -LiteralPath $folder -PathType Container) {
            Get-ChildItem -LiteralPath $folder -Filter blender.exe -Recurse -File -ErrorAction SilentlyContinue |
                Select-Object -ExpandProperty FullName
        }
    }
    if ($onPath) { $found = @($onPath.Source) + @($found) }
    foreach ($exe in @($found | Select-Object -Unique | Sort-Object @{Expression={$_ -notmatch 'Blender 4\.5|blender-4\.5'}})) {
        $version = & $exe --version 2>$null | Select-Object -First 1
        if ($version -match '^Blender 4\.5\.') { return $exe }
    }
    throw 'Install Blender 4.5 LTS separately, or point BLENDER_EXE (or -Blender) at blender.exe.'
}

function Invoke-Blender([string[]]$Arguments) {
    & $exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Blender exited with code $LASTEXITCODE" }
}

$exe = Find-Blender
$line = & $exe --version 2>$null | Select-Object -First 1
if ($line -notmatch '^Blender 4\.5\.') { throw "This workbench requires Blender 4.5 LTS; found: $line" }
$common = @('--factory-startup','--disable-autoexec','--offline-mode','--python-exit-code','1')
$defaultProject = -not $Project
if ($defaultProject) { $Project = Join-Path $base 'PoseLab.blend' }
$Project = [IO.Path]::GetFullPath($Project)
if ([IO.Path]::GetExtension($Project) -ne '.blend') { throw 'Project must be a .blend file.' }
if (-not (Test-Path -LiteralPath $Project -PathType Leaf)) {
    if (-not $defaultProject) { throw "Project does not exist: $Project" }
    if ($Export) { throw 'Open the workbench and save your pose before exporting.' }
    Invoke-Blender (@('--background') + $common + @('--python',$tool,'--','create',$Project))
}
if ($PrepareOnly) {
    Write-Output "WORKBENCH_PROJECT $Project"
    exit 0
}
if ($Export) {
    if (-not $OutDir) {
        $OutDir = Join-Path (Join-Path $base 'exports') ((Get-Date -Format 'yyyyMMdd-HHmmss-fff') + ('-'+[guid]::NewGuid().ToString('N').Substring(0,8)))
    }
    $OutDir = [IO.Path]::GetFullPath($OutDir)
    if (Test-Path -LiteralPath $OutDir) { throw "Export directory already exists: $OutDir" }
    if ($Action -notmatch '^[A-Za-z][A-Za-z0-9_-]{0,63}$') { throw 'Export action must have a simple ASCII name.' }
    $stage = Join-Path $OutDir 'inputs'
    Invoke-Blender (@('--background') + $common + @($Project,'--python',$tool,'--','stage',$stage,$Rig,$Action))
    Invoke-Blender (@('--background') + $common + @('--python',$exporter,'--','--model',(Join-Path $stage 'model.fbx'),
        '--anim-clips',(Join-Path $stage ($Action+'.fbx')),'--out-dir',(Join-Path $OutDir 'export')))
    Write-Output "WORKBENCH_GLB $(Join-Path $OutDir 'export\character.glb')"
    Write-Output "WORKBENCH_REPORT $(Join-Path $OutDir 'export\report.json')"
    exit 0
}
$argsToOpen = $common + @($Project,'--python',$tool,'--','focus',$Rig,$Action,$Hand)
if ($Wait) { Invoke-Blender $argsToOpen } else {
    # These values are paths or positional arguments; quotes cannot safely be handed to Start-Process's Windows command line.
    if (@($argsToOpen | Where-Object { $_ -match '["\x00-\x1f]' }).Count) { throw 'Invalid launch argument.' }
    $quoted = @($argsToOpen | ForEach-Object { '"' + ($_ -replace '(\\+)$','$1$1') + '"' })
    Start-Process -FilePath $exe -ArgumentList $quoted -WindowStyle Normal
}
