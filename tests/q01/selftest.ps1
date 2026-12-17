param($dir)

# Keep the valid pair intact. All fault injection uses fresh sibling directories.
Assert-Empty $dir
[void][IO.Directory]::CreateDirectory($dir)
$good = Join-Path $dir valid
[void](New-Item -ItemType Directory -Path $good)
Add-Type -AssemblyName System.Drawing
$bitmap = [Drawing.Bitmap]::new(3,2)
try {
    $bitmap.SetPixel(1,1,[Drawing.Color]::Blue)
    $bitmap.Save((Join-Path $good 'tick_0001.png'),[Drawing.Imaging.ImageFormat]::Png)
} finally { $bitmap.Dispose() }

function New-Manifest($mode) {
    $rows = foreach ($i in 0,1,2) {
        $r = @{tick=$i; state_digest=('{0:x16}' -f $i); event_digest=('{0:x16}' -f ($i+10))
               confirmed=$true; p1_hp=0; p2_hp=0; camera=@{cx=0; cz=0; scale=1.5}}
        if ($i -eq 1 -and $mode -eq 'visual') {
            $r += @{image='tick_0001.png'; width=3; height=2}
        }
        $r
    }
    @{mode=$mode; scenario='sample'; version='1.0'; rules_version=1; seed=42; preset=0
      max_tick=2; capture_ticks=@(1); ticks=$rows}
}

function Save-Pair($folder,$h,$v) {
    foreach ($m in $h,$v) {
        $path = Join-Path $folder "$($m.mode).json"
        [IO.File]::WriteAllText($path,($m | ConvertTo-Json -Depth 8 -Compress))
    }
}
Save-Pair $good (New-Manifest headless) (New-Manifest visual)
Test-Evidence $good | Out-Null

$script:count = 0
function Expect-Failure($reason,$field,$action) {
    try { & $action | Out-Null } catch {
        if ($_.Exception.Message -notlike "reason=$reason * field=$field tick=*") { throw }
        $script:count++
        return
    }
    throw "unexpected_pass reason=$reason field=$field"
}

function Test-Fault($reason,$field,$edit) {
    $case = Join-Path $dir "case-$script:count"
    [void](New-Item -ItemType Directory -Path $case)
    $png = Join-Path $case 'tick_0001.png'
    Copy-Item -LiteralPath (Join-Path $good 'tick_0001.png') -Destination $png
    $h = New-Manifest headless
    $v = New-Manifest visual
    & $edit
    Save-Pair $case $h $v
    Expect-Failure $reason $field { Test-Evidence $case }
}

Test-Fault empty_list ticks { $h.ticks=@(); $v.ticks=@() }
Test-Fault empty_list capture_ticks { $h.capture_ticks=@() }
Test-Fault invalid_metadata seed { $h.Remove('seed'); $v.Remove('seed') }
Test-Fault invalid_digest state_digest { $h.ticks[0].Remove('state_digest'); $v.ticks[0].Remove('state_digest') }
Test-Fault tick_sequence tick { $v.ticks[1].tick=0 }
Test-Fault tick_sequence tick { $h.ticks=$h.ticks[0,2]; $v.ticks=$v.ticks[0,2] }
Test-Fault tick_count ticks { $v.ticks=$v.ticks[0,1] }
Test-Fault invalid_capture capture_ticks { $h.capture_ticks=@(1,1) }
Test-Fault mismatch state_digest { $v.ticks[1].state_digest='abcdef1234567890' }
Test-Fault mismatch event_digest { $v.ticks[2].event_digest='abcdef1234567890' }
Test-Fault invalid_flag confirmed { $v.ticks[2].confirmed='true' }
Test-Fault invalid_camera camera.scale { $v.ticks[1].camera.scale=0 }
Test-Fault missing_png image { $v.ticks[1].image='absent.png' }
Test-Fault invalid_image image { $v.ticks[1].image='../old.png' }
Test-Fault corrupt_png image { [IO.File]::WriteAllText($png,'broken') }
Test-Fault size_mismatch dimensions { $v.ticks[1].width=4 }

Test-Fault corrupt_png image {
    $bytes = [IO.File]::ReadAllBytes($png)
    $pos = [Text.Encoding]::ASCII.GetString($bytes).IndexOf("IDAT") + 5
    $bytes[$pos] = $bytes[$pos] -bxor 1
    [IO.File]::WriteAllBytes($png,$bytes)
}
$bad = Join-Path $dir malformed
[void](New-Item -ItemType Directory -Path $bad)
$sentinel = Join-Path $bad headless.json
[IO.File]::WriteAllText($sentinel,'{')
Expect-Failure invalid_json manifest { Test-Evidence $bad }
Expect-Failure request_mismatch seed { Test-Evidence $good @{seed=99} }
$Scenario = 'sample'
Expect-Failure missing_host BuildDir { Invoke-Pair $bad (Join-Path $dir unused) }
Expect-Failure occupied OutDir { Invoke-Pair $bad $bad }
if ([IO.File]::ReadAllText($sentinel) -ne '{') { throw 'sentinel changed' }
Test-Evidence $good | Out-Null
"validator_only=true negatives=$script:count"
