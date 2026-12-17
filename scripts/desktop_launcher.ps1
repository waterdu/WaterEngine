$ErrorActionPreference = 'Stop'
trap {
    [Console]::Error.WriteLine("Desktop: " + $_.Exception.Message)
    exit 1
}
$root = Split-Path $PSScriptRoot
$mode, $rest = $args
$opts = @($rest | Where-Object { $null -ne $_ })
$dir = $env:WATERENGINE_BUILD_DIR
if (!$dir) { $dir = Join-Path $root 'build\desktop' }
if ($opts.Count -and $opts[0] -in '-BuildDir','--build-dir') {
    if (!$opts[1]) { throw 'Missing build directory' }
    $dir = $opts[1]
    $opts = @($opts | Select-Object -Skip 2)
}
$dir = [IO.Path]::GetFullPath($dir)
$marker = Join-Path $dir 'desktop.failed'
$app = Join-Path $dir 'demo\waterengine_desktop.exe'

function Invoke-Checked($tool) {
    & $tool @args
    if ($LASTEXITCODE -ne 0) { throw "$tool failed ($LASTEXITCODE)" }
}

function Initialize-Compiler {
    if ($env:VSCMD_ARG_TGT_ARCH -eq 'x64' -and (Get-Command cl.exe -ErrorAction SilentlyContinue)) { return }
    $finder = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $finder -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'Install Visual Studio x64 C++ tools and CMake.' }
    $vars = & cmd.exe /d /c "call `"$vs\Common7\Tools\VsDevCmd.bat`" -arch=x64 -host_arch=x64 -no_logo >nul && set"
    if ($LASTEXITCODE) { throw 'VS x64 environment setup failed' }
    foreach ($line in $vars) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
    }
}

if ($mode -eq 'Build') {
    if ($opts.Count) { throw 'Usage: BuildDesktop.cmd [-BuildDir folder]' }
    [IO.Directory]::CreateDirectory($dir) | Out-Null
    [IO.File]::WriteAllText($marker, 'Build or tests incomplete. Run BuildDesktop.cmd again.')
    Initialize-Compiler
    Invoke-Checked cmake -S $root -B $dir -G Ninja -DCMAKE_BUILD_TYPE=Release -DWATERENGINE_DESKTOP=ON -DWATERENGINE_SCRIPT=ON -DBUILD_TESTING=ON
    Invoke-Checked cmake --build $dir --parallel 6
    Invoke-Checked ctest --test-dir $dir --output-on-failure --no-tests=error
    if (!(Test-Path -LiteralPath $app -PathType Leaf)) { throw "Missing $app" }
    Remove-Item -LiteralPath $marker
    exit 0
}

if ($mode -eq 'PreviewC02') {
    $usage = 'Usage: PreviewC02.cmd [-BuildDir folder] model.glb [--verify front.png side.png] [--clean | --no-hud | --hud-script file.lua]'
    if (!$opts.Count) { [Console]::Error.WriteLine($usage); exit 2 }
    $model = $opts[0]
    $hud = $null
    $front = $null
    $clean = $false
    $noHud = $false
    for ($i = 1; $i -lt $opts.Count; $i++) {
        if ($opts[$i] -eq '--hud-script' -and !$hud -and $opts[$i+1]) {
            $hud = $opts[++$i]
        } elseif ($opts[$i] -eq '--verify' -and !$front -and $opts[$i+1] -and $opts[$i+2]) {
            $front = $opts[++$i]
            $side = $opts[++$i]
        } elseif ($opts[$i] -eq '--clean') {
            $clean = $true
        } elseif ($opts[$i] -eq '--no-hud') {
            $noHud = $true
        } else { throw $usage }
    }
    if ($hud -and ($clean -or $noHud)) { throw 'Cannot combine --hud-script with --clean or --no-hud' }
    foreach ($path in @($model,$hud)) {
        if ($path -and !(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing file: $path" }
    }
    $opts = @('--c02', $model)
    if ($front) { $opts = @('--c02-verify', $model, $front, $side) }
    if ($hud) { $opts += @('--hud-script', $hud) }
    if ($clean) { $opts += '--clean' } elseif ($noHud) { $opts += '--no-hud' }
} elseif ($mode -ne 'Play') { throw 'Unknown desktop action' }

if (Test-Path -LiteralPath $marker) { throw "Build incomplete in $dir. Run BuildDesktop.cmd again." }
if (!(Test-Path -LiteralPath $app -PathType Leaf)) { throw "Missing $app. Run BuildDesktop.cmd first." }
& $app @opts
exit $LASTEXITCODE
