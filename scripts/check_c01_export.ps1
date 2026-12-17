param(
    [ValidateNotNullOrEmpty()][string]$Blender,
    [ValidateNotNullOrEmpty()][string]$Model,
    [ValidateNotNullOrEmpty()][string]$Anim,
    [ValidateNotNullOrEmpty()][string]$UnityMaterialsDir,
    [ValidateNotNullOrEmpty()][string]$UnityTexturesDir,
    [ValidateNotNullOrEmpty()][string]$Texture,
    [ValidateNotNullOrEmpty()][string]$OutBase = "build\c01-runs"
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest
$root = Split-Path -Parent $PSScriptRoot
$pyScript = Join-Path $root "tools\blender\export_character.py"

function Resolve-InputPath([string]$path, [string]$kind) {
    if (-not (Test-Path -LiteralPath $path -PathType $kind)) {
        throw "missing or wrong input type ($kind): $path"
    }
    (Get-Item -LiteralPath $path).FullName
}

function Assert-Count($value, [string]$field, $minimum = 1, $maximum = [long]::MaxValue) {
    if (($value -isnot [int] -and $value -isnot [long]) -or $value -lt $minimum -or $value -gt $maximum) {
        throw "invalid $field=$value (expected $minimum..$maximum)"
    }
}

function Test-Glb([string]$path, $size) {
    Assert-Count $size $path 20
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($path))
    try {
        if ($reader.BaseStream.Length -ne $size -or $reader.ReadUInt32() -ne 0x46546c67 -or
            $reader.ReadUInt32() -ne 2 -or $reader.ReadUInt32() -ne $size) {
            throw "invalid GLB header or length: $path"
        }
        $length = $reader.ReadUInt32()
        if ($length -gt ($size - 20) -or $reader.ReadUInt32() -ne 0x4e4f534a) {
            throw "invalid GLB JSON chunk: $path"
        }
        $doc = [Text.Encoding]::UTF8.GetString($reader.ReadBytes($length)) | ConvertFrom-Json
        if ($doc.asset.version -ne "2.0") { throw "invalid glTF version: $path" }
        return $doc
    } finally {
        $reader.Dispose()
    }
}

function Get-Sha256([string]$path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    $file = [IO.File]::OpenRead($path)
    try {
        [BitConverter]::ToString($sha.ComputeHash($file)).Replace("-", "")
    } finally {
        $file.Dispose()
        $sha.Dispose()
    }
}

function Invoke-Export([string]$dir) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    & $Blender --background --factory-startup --python-exit-code 1 --python $pyScript -- --model $Model --out-dir $dir @options | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Blender exited with $LASTEXITCODE in $dir" }
    $timer.Stop()
    $raw = Get-Content -LiteralPath (Join-Path $dir "report.json") -Raw -Encoding UTF8
    $rep = $raw | ConvertFrom-Json
    if ($rep.schema_version -ne 3 -or -not $rep.blender_version -or
        $rep.source_model -cne [IO.Path]::GetFileName($Model) -or
        $rep.exported_character_glb -cne "character.glb") { throw "invalid report in $dir" }
    $char = $rep.character
    Assert-Count $char.total_vertices "vertices"
    Assert-Count $char.total_polygons "polygons"
    Assert-Count $char.total_bone_count "bones"
    Assert-Count $char.total_skinned_bone_count "skinned bones"
    $risk = $rep.filament_risk_assessment
    Assert-Count $risk.max_skinned_bones_in_single_mesh "mesh bones" 1 256
    Assert-Count $risk.max_exported_gltf_joints "exported joints" 1 256
    Assert-Count $risk.max_weights_per_vertex "weights" 1 4
    Assert-Count $risk.vertices_over_4_weights "over4" 0 0
    if ($risk.exceeds_256_ubo_joint_limit -isnot [bool] -or $risk.exceeds_256_ubo_joint_limit) {
        throw "invalid or exceeded joint budget"
    }
    $path = Join-Path $dir "character.glb"
    $doc = Test-Glb $path $rep.exported_character_glb_bytes
    $counts = @($doc.skins | ForEach-Object { $_.joints.Count })
    if (($counts -join ',') -ne ($risk.exported_gltf_skin_joints -join ',') -or
        ($counts | Measure-Object -Maximum).Maximum -ne $risk.max_exported_gltf_joints) {
        throw "skin joint count mismatch"
    }
    $hash = Get-Sha256 $path
    if ($Anim) {
        $motion = $rep.animation
        if ($motion.source_file -cne [IO.Path]::GetFileName($Anim) -or -not $motion.actions) {
            throw "invalid animation report"
        }
        $animPath = Join-Path $dir "animation.glb"
        $clip = Test-Glb $animPath $motion.exported_glb_bytes
        if (-not $clip.animations) { throw "missing GLB animations" }
        $hash += "/" + (Get-Sha256 $animPath)
    }
    return @{ Raw=$raw; Report=$rep; Hash=$hash; Ms=$timer.ElapsedMilliseconds }
}

try {
    if ($args.Count -or [string]::IsNullOrWhiteSpace($Model)) { throw "expected -Model and named options" }
    $Model = Resolve-InputPath $Model Leaf
    $options = @()
    foreach ($item in @(
        @{Name="Anim"; Flag="--anim"; Kind="Leaf"},
        @{Name="Texture"; Flag="--texture"; Kind="Leaf"},
        @{Name="UnityMaterialsDir"; Flag="--unity-materials-dir"; Kind="Container"},
        @{Name="UnityTexturesDir"; Flag="--unity-textures-dir"; Kind="Container"}
    )) {
        if ($PSBoundParameters.ContainsKey($item.Name)) {
            $options += @($item.Flag, (Resolve-InputPath $PSBoundParameters[$item.Name] $item.Kind))
        }
    }
    if (-not $Blender -and $env:BLENDER_EXE) { $Blender = $env:BLENDER_EXE }
    if (-not $Blender) { $Blender = (Get-Command blender.exe -CommandType Application).Source }
    $Blender = Resolve-InputPath $Blender Leaf
    if ([string]::IsNullOrWhiteSpace($OutBase)) { throw "empty output root" }
    if (-not [IO.Path]::IsPathRooted($OutBase)) { $OutBase = Join-Path $root $OutBase }
    $batch = New-Item -ItemType Directory -Path (Join-Path $OutBase "batch-$([guid]::NewGuid())")
    Write-Host "C01 batch=$($batch.FullName)"
    $first = Invoke-Export (Join-Path $batch.FullName "run1")
    $second = Invoke-Export (Join-Path $batch.FullName "run2")
    Write-Host "C01 SHA256 run1=$($first.Hash) run2=$($second.Hash)"
    if ($first.Raw -cne $second.Raw) { throw "semantic report mismatch in $batch" }
    $rep = $first.Report
    $risk = $rep.filament_risk_assessment
    Write-Host "C01 PASS: blender=$($rep.blender_version) bones=$($rep.character.total_bone_count) max_mesh_skinned=$($risk.max_skinned_bones_in_single_mesh) max_w=$($risk.max_weights_per_vertex) over4=$($risk.vertices_over_4_weights) glb_bytes=$($rep.exported_character_glb_bytes) glb_byte_identical=$($first.Hash -eq $second.Hash) run1_ms=$($first.Ms) run2_ms=$($second.Ms) report=$($batch.FullName)\run1\report.json"
} catch {
    Write-Host "C01 FAIL: $_"
    Write-Host "Usage: CheckC01.cmd -Model model.fbx [-Blender blender.exe] [-Anim motion.fbx] [-Texture image.png] [-UnityMaterialsDir dir] [-UnityTexturesDir dir] [-OutBase dir]"
    exit 1
}
exit 0
