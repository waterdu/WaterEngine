param(
    [string]$BuildDir = "build\win-x64",
    [switch]$SimulateFailure
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$dir = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }

try {
    Push-Location -LiteralPath $dir
    try {
        $cache = Get-Content -LiteralPath CMakeCache.txt
        $ctest = ($cache -match '^CMAKE_CTEST_COMMAND:INTERNAL=')[0] -replace '^.*?=', ''
        if (-not (Test-Path -LiteralPath $ctest -PathType Leaf)) { throw "missing CTest: $ctest" }
        if ($cache -notcontains 'BUILD_TESTING:BOOL=ON') { throw "BUILD_TESTING must be ON" }

        $required = @('core.version','move.600','move.10000','input.camera','input.kit','level.manifest','audio.cue',
            'animation.tracks','animation.playback','animation.rotation','animation.invalid','animation.allocations',
            'animation.skeleton.hierarchy','animation.skeleton.affine','animation.skeleton.sampling','animation.skeleton.invalid','animation.skeleton.deep','animation.skeleton.allocations',
            'animation.pose_blend.basic','animation.pose_blend.rotation','animation.pose_blend.weights','animation.pose_blend.invalid','animation.pose_blend.allocations',
            'animation.skinning.basic','animation.skinning.joint_map','animation.skinning.col_major','animation.skinning.invalid','animation.skinning.allocations',
            'animation.glb_clip.valid_pipeline','animation.glb_clip.edge_features','animation.glb_clip.malformed_negatives',
            'animation.anim_player.basic','animation.anim_player.blend','animation.anim_player.invalid','animation.anim_player.allocations',
            'animation.spring_bone.rest_and_gravity','animation.spring_bone.external_force_and_cone','animation.spring_bone.colliders','animation.spring_bone.teleport_and_reset','animation.spring_bone.reproducibility','animation.spring_bone.invalid','animation.spring_bone.allocations',
            'geometry.spheres','geometry.sphere_box','geometry.boxes','geometry.invalid','geometry.extremes','geometry.properties',
            'geometry.segment.basic','geometry.segment.tangent','geometry.segment.degenerate','geometry.segment.parallel_and_point','geometry.segment.invalid','geometry.segment.extremes','geometry.segment.properties',
            'geometry.segment_cast.basic','geometry.segment_cast.tangent_and_degenerate','geometry.segment_cast.invalid_and_extremes','geometry.segment_cast.sorting','geometry.segment_cast.properties',
            'geometry.capsule.basic_and_tangent','geometry.capsule.degenerate','geometry.capsule.invalid_and_extremes','geometry.capsule.properties','geometry.capsule.segment_sphere','geometry.capsule.capsule_capsule','geometry.capsule.capsule_extremes','geometry.capsule.capsule_properties',
            'geometry.hit_volume.transforms','geometry.hit_volume.sphere_obb','geometry.hit_volume.sphere_hull','geometry.hit_volume.capsule_and_obb','geometry.hit_volume.rig_query','geometry.hit_volume.invalid_and_buffers','geometry.hit_volume.allocations')
        if ($cache -contains 'WATERENGINE_SCRIPT:BOOL=ON') {
            $required += 'script.lua_host'
        } elseif ($cache -notcontains 'WATERENGINE_SCRIPT:BOOL=OFF') {
            throw "missing or invalid WATERENGINE_SCRIPT option"
        }

        if ($SimulateFailure) {
            # Inject only into this process. Never edit the generated CTest files.
            & .\waterengine_core_tests.exe '0.0.0-mismatch'
            throw "fixture=core.version exit=$LASTEXITCODE (simulated version mismatch)"
        }

        $filter = '^(' + (($required | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')$'
        $report = "headless-$([guid]::NewGuid()).xml"
        try {
            & $ctest -C Release -R $filter --output-on-failure --no-tests=error --output-junit $report
            if ($LASTEXITCODE -ne 0) { throw "CTest exit=$LASTEXITCODE" }
            [xml]$result = Get-Content -LiteralPath $report -Raw -Encoding UTF8
            $passed = @($result.testsuite.testcase | Where-Object status -eq 'run' | ForEach-Object name)
            foreach ($name in $required) {
                if ($passed -cnotcontains $name) { throw "fixture=$name missing or skipped" }
            }
        } finally {
            if (Test-Path -LiteralPath $report) { Remove-Item -LiteralPath $report }
        }
    } finally {
        Pop-Location
    }
} catch {
    Write-Output "B05 FAIL: $_"
    exit 1
}
Write-Output "B05 PASS: $($passed.Count)/$($required.Count) headless fixtures ok ($($passed -join ', '))"
exit 0
