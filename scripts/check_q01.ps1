param(
    [string]$Scenario,
    [uint32]$Seed = 42,
    [string]$Ticks = "0,1,20,21,22,75",
    [string]$BuildDir = "build\win-x64",
    [string]$OutDir,
    [string]$VerifyDir,
    [switch]$SelfTest
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$timer = [Diagnostics.Stopwatch]::StartNew()

function Fail($reason, $file, $field, $tick = "-", $detail = "") {
    throw "reason=$reason file=[$file] field=$field tick=$tick $detail"
}

function Test-UInt($n) {
    ($n -is [int] -or $n -is [long]) -and $n -ge 0 -and $n -le [uint32]::MaxValue
}

function Test-Name($name) {
    $name -is [string] -and $name -cmatch '\A[\p{L}\p{Nd}_][\p{L}\p{Nd}_. -]*\z' -and
        $name -notmatch '[. ]$|\.\.|^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\.|$)'
}

# Some Windows decoders recover damaged IDAT streams. Check every PNG chunk
# before decoding, including its type in the standard reflected CRC-32.
function Test-PngChunks([byte[]]$bytes) {
    $offset = 8
    while ($offset -lt $bytes.Length) {
        $length = [Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($bytes,$offset))
        if ($length -lt 0 -or $length -gt $bytes.Length-$offset-12) { throw 'bad chunk' }
        $offset += 4
        $end = $offset + 4 + $length
        $crc = [uint32]::MaxValue
        for (; $offset -lt $end; $offset++) {
            $crc = ($crc -shr 8) -bxor $crcTable[($crc -bxor $bytes[$offset]) -band 255]
        }
        $stored = [Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($bytes,$offset))
        if (($crc -bxor [uint32]::MaxValue) -ne ([long]$stored -band 4294967295L)) { throw 'bad CRC' }
        $offset += 4
    }
}
function Test-Frame($dir, $row, $seen) {
    $t = $row.tick
    $name = $row.image
    if (!(Test-Name $name) -or $name -notmatch '\.png$' -or $seen.ContainsKey($name)) {
        Fail invalid_image visual.json image $t
    }
    $seen[$name] = $true
    $path = Join-Path $dir $name
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { Fail missing_png $path image $t }
    foreach ($k in 'width','height') {
        if (!(Test-UInt $row.$k) -or !$row.$k) { Fail invalid_size visual.json $k $t }
    }
    try {
        # OnLoad + CopyPixels forces decoding, including compressed scanlines.
        $bytes = [IO.File]::ReadAllBytes($path)
        if ($bytes.Length -lt 45 -or [BitConverter]::ToString($bytes,0,8) -ne '89-50-4E-47-0D-0A-1A-0A' -or
            [BitConverter]::ToString($bytes,$bytes.Length-12) -ne '00-00-00-00-49-45-4E-44-AE-42-60-82') { throw 'bad container' }
        Test-PngChunks $bytes
        $stream = [IO.MemoryStream]::new($bytes)
        try {
            $decoder = [Windows.Media.Imaging.PngBitmapDecoder]::new($stream,0,1)
            $frame = $decoder.Frames[0]
            $stride = [int][math]::Ceiling($frame.PixelWidth * $frame.Format.BitsPerPixel / 8)
            $frame.CopyPixels([byte[]]::new($stride * $frame.PixelHeight),$stride,0)
        } finally { $stream.Dispose() }
    } catch { Fail corrupt_png $path image $t }
    if ($frame.PixelWidth -ne $row.width -or $frame.PixelHeight -ne $row.height) {
        Fail size_mismatch $path dimensions $t
    }
}

function Read-Manifest($dir, $mode) {
    $file = Join-Path $dir "$mode.json"
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { Fail missing_manifest $file manifest }
    try {
        $raw = [IO.File]::ReadAllText($file,[Text.UTF8Encoding]::new($false,$true))
        $m = ConvertFrom-Json -InputObject $raw
    } catch { Fail invalid_json $file manifest }
    if ($raw -notmatch '^\s*\{' -or !$m) { Fail invalid_manifest $file manifest }
    if ($m.mode -cne $mode -or $m.mode -isnot [string]) { Fail invalid_mode $file mode }
    foreach ($k in 'version','scenario') {
        if ($m.$k -isnot [string] -or [string]::IsNullOrWhiteSpace($m.$k)) { Fail invalid_metadata $file $k }
    }
    foreach ($k in 'seed','rules_version','preset','max_tick') {
        if (!(Test-UInt $m.$k)) { Fail invalid_metadata $file $k }
    }
    foreach ($k in 'ticks','capture_ticks') {
        if ($m.$k -isnot [array] -or !$m.$k.Count) { Fail empty_list $file $k }
    }
    $last = -1
    foreach ($t in $m.capture_ticks) {
        if (!(Test-UInt $t) -or $t -le $last) { Fail invalid_capture $file capture_ticks $t }
        $last = $t
    }
    $i = 0
    foreach ($row in $m.ticks) {
        if (!(Test-UInt $row.tick) -or $row.tick -ne $i) { Fail tick_sequence $file tick $i "actual=$($row.tick)" }
        foreach ($k in 'state_digest','event_digest') {
            if ($row.$k -isnot [string] -or $row.$k -cnotmatch '\A[0-9a-fA-F]{16}\z') { Fail invalid_digest $file $k $i }
        }
        if ($row.confirmed -isnot [bool]) { Fail invalid_flag $file confirmed $i }
        foreach ($k in 'p1_hp','p2_hp') {
            if (!(Test-UInt $row.$k)) { Fail invalid_value $file $k $i }
        }
        foreach ($k in 'cx','cz','scale') {
            $v = $row.camera.$k
            if (($v -isnot [decimal] -and $v -isnot [double] -and $v -isnot [long] -and $v -isnot [int]) -or
                [double]::IsNaN($v) -or [double]::IsInfinity($v) -or ($k -eq 'scale' -and $v -le 0)) { Fail invalid_camera $file camera.$k $i }
        }
        $i++
    }
    $end = [math]::Max([long]$last,[long]$m.max_tick)
    if ($i -ne $end+1) { Fail tick_count $file ticks ([math]::Min([long]$i,$end+1)) }
    return $m
}

function Test-Evidence($dir, $request) {
    $h = Read-Manifest $dir headless
    $v = Read-Manifest $dir visual
    foreach ($k in 'scenario','seed','version','rules_version','preset','max_tick','capture_ticks') {
        if (($h.$k -join ',') -cne ($v.$k -join ',')) { Fail metadata_mismatch visual.json $k }
        if ($request -and $request.ContainsKey($k) -and ($h.$k -join ',') -cne "$($request[$k])") {
            Fail request_mismatch headless.json $k
        }
    }
    $seen = @{}
    foreach ($row in $h.ticks) {
        $t = $row.tick
        $other = $v.ticks[$t]
        foreach ($k in 'state_digest','event_digest','confirmed','p1_hp','p2_hp') {
            if ($row.$k -cne $other.$k) { Fail mismatch visual.json $k $t "headless=$($row.$k) visual=$($other.$k)" }
        }
        if ($t -in $h.capture_ticks) { Test-Frame $dir $other $seen }
    }
    "scenario=$($h.scenario) seed=$($h.seed) ticks=$($h.ticks.Count) captures=$($h.capture_ticks.Count)"
}

function Resolve-RootPath($path) {
    if (![IO.Path]::IsPathRooted($path)) { $path = Join-Path $root $path }
    [IO.Path]::GetFullPath($path)
}

function Assert-Empty($dir) {
    if (Test-Path -LiteralPath $dir) {
        if (!(Test-Path -LiteralPath $dir -PathType Container) -or
            (Get-ChildItem -LiteralPath $dir -Force | Select-Object -First 1)) { Fail occupied $dir OutDir }
    }
}

function Invoke-Pair($build,$dir) {
    if (!(Test-Name $Scenario)) { Fail invalid_scenario args Scenario }
    if ($Ticks -notmatch '\A[0-9]+(,[0-9]+)*\z') { Fail invalid_ticks args Ticks }
    $list = @($Ticks.Split(',') | ForEach-Object { [uint32]$_ } | Sort-Object -Unique)
    Assert-Empty $dir
    $head = Join-Path $build 'q01_headless.exe'
    $visual = Join-Path $build 'demo\waterengine_desktop.exe'
    foreach ($exe in $head,$visual) {
        if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { Fail missing_host $exe BuildDir }
    }
    if (!(Test-Path -LiteralPath $dir)) { [void](New-Item -ItemType Directory -Path $dir) }
    $lock = Join-Path $dir '.q01.lock'
    $guard = [IO.File]::Open($lock,'CreateNew','Write','None')
    try {
        if (Get-ChildItem -LiteralPath $dir -Force | Where-Object Name -ne '.q01.lock') { Fail occupied $dir OutDir }
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $log = & $head $Scenario $Seed $Ticks $dir
        if ($LASTEXITCODE) { Fail host_exit $head exit - "code=$LASTEXITCODE" }
        $ms = $clock.ElapsedMilliseconds
        Read-Manifest $dir headless | Out-Null
        if (Test-Path -LiteralPath (Join-Path $dir visual.json)) { Fail unexpected_manifest $dir visual.json }
        $clock.Restart()
        $log = & $visual --q01-batch $Scenario $Seed $Ticks $dir
        if ($LASTEXITCODE) { Fail host_exit $visual exit - "code=$LASTEXITCODE" }
        $timing = "headless_ms=$ms visual_ms=$($clock.ElapsedMilliseconds)"
        $result = Test-Evidence $dir @{scenario=$Scenario; seed=$Seed; capture_ticks=$list -join ','}
        "$result $timing"
    } finally {
        $guard.Dispose()
        [IO.File]::Delete($lock)
    }
}

try {
    Add-Type -AssemblyName PresentationCore
    $crcTable = foreach ($n in 0..255) {
        $c = [uint32]$n
        for ($j=0; $j -lt 8; $j++) {
            if ($c -band 1) { $c = ($c -shr 1) -bxor [uint32]3988292384 }
            else { $c = $c -shr 1 }
        }
        $c
    }
    if ($args.Count) { Fail unknown_option args option }
    if ($SelfTest) {
        if ($PSBoundParameters.Keys | Where-Object { $_ -notin 'SelfTest','OutDir' }) { Fail conflicting_modes args SelfTest }
        if (!$OutDir) { $OutDir = "build\q01-selftest\$([guid]::NewGuid())" }
        $dir = Resolve-RootPath $OutDir
        $mode = 'selftest'
        $result = & (Join-Path $root 'tests\q01\selftest.ps1') $dir
    } elseif ($PSBoundParameters.ContainsKey('VerifyDir')) {
        if (!$VerifyDir -or $PSBoundParameters.Count -ne 1) { Fail conflicting_modes args VerifyDir }
        $mode = 'offline'
        $dir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($VerifyDir)
        $result = Test-Evidence $dir
    } else {
        if (!$Scenario) {
            Write-Host 'CheckQ01.cmd -SelfTest (validator only) | -VerifyDir dir (offline) | -Scenario name [-BuildDir dir] [-Seed n] [-Ticks csv] [-OutDir dir] (external hosts)'
            if (!$PSBoundParameters.Count) { exit 0 }
            Fail missing_scenario args Scenario
        }
        $mode = 'host'
        if (!$OutDir) { $OutDir = "build\q01-runs\$([guid]::NewGuid())" }
        $dir = Resolve-RootPath $OutDir
        $result = Invoke-Pair (Resolve-RootPath $BuildDir) $dir
    }
    Write-Host "Q01 PASS: mode=$mode $result elapsed_ms=$($timer.ElapsedMilliseconds) evidence=[$dir]"
} catch {
    Write-Host "Q01 FAIL: $($_.Exception.Message)"
    exit 1
}
exit 0
