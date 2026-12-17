param(
    [string]$NdkPath = "",
    [string]$BuildDir = "build\we-d1\android-arm64",
    [string]$AndroidPlatform = "android-26"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$outDir = if ([IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $root $BuildDir }

function Find-AndroidNdk([string]$Explicit) {
    if ($Explicit) {
        $tc = Join-Path $Explicit "build\cmake\android.toolchain.cmake"
        if (Test-Path -LiteralPath $tc -PathType Leaf) {
            return (Resolve-Path -LiteralPath $Explicit).Path
        }
        throw "Specified -NdkPath does not contain build\cmake\android.toolchain.cmake: $Explicit"
    }

    $directCandidates = @()
    foreach ($v in @($env:ANDROID_NDK_HOME, $env:ANDROID_NDK_ROOT, $env:NDK_HOME)) {
        if ($v) { $directCandidates += $v }
    }
    foreach ($c in $directCandidates) {
        $tc = Join-Path $c "build\cmake\android.toolchain.cmake"
        if (Test-Path -LiteralPath $tc -PathType Leaf) {
            return (Resolve-Path -LiteralPath $c).Path
        }
    }

    $parentRoots = @()
    foreach ($v in @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT)) {
        if ($v) {
            $parentRoots += (Join-Path $v "ndk")
            $parentRoots += (Join-Path $v "ndk-bundle")
        }
    }
    if ($env:LOCALAPPDATA) {
        $parentRoots += (Join-Path $env:LOCALAPPDATA "Android\Sdk\ndk")
        $parentRoots += (Join-Path $env:LOCALAPPDATA "Android\Sdk\ndk-bundle")
    }
    if($env:ProgramData){$parentRoots+=Join-Path $env:ProgramData 'Microsoft\AndroidNDK'}
    if($env:SystemDrive){$parentRoots+=Join-Path ($env:SystemDrive+'\') 'Android\Sdk\ndk'}
    $unityRoots = @()
    foreach ($drv in (Get-PSDrive -PSProvider FileSystem -ErrorAction SilentlyContinue | Where-Object { $_.Root -match '^[A-Z]:\\$' })) {
        $unityRoots += (Join-Path $drv.Root "Unity")
        $unityRoots += (Join-Path $drv.Root "Program Files\Unity\Hub\Editor")
    }
    foreach ($ur in ($unityRoots | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -Unique)) {
        $editors = Get-ChildItem -LiteralPath $ur -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending
        foreach ($ed in $editors) {
            $uNdk = Join-Path $ed.FullName "Editor\Data\PlaybackEngines\AndroidPlayer\NDK"
            if (Test-Path -LiteralPath (Join-Path $uNdk "build\cmake\android.toolchain.cmake") -PathType Leaf) {
                return (Resolve-Path -LiteralPath $uNdk).Path
            }
        }
    }

    $found = @()
    foreach ($r in ($parentRoots | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -Unique)) {
        $directTc = Join-Path $r "build\cmake\android.toolchain.cmake"
        if (Test-Path -LiteralPath $directTc -PathType Leaf) {
            $found += (Resolve-Path -LiteralPath $r).Path
        } else {
            $subs = Get-ChildItem -LiteralPath $r -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending
            foreach ($s in $subs) {
                $subTc = Join-Path $s.FullName "build\cmake\android.toolchain.cmake"
                if (Test-Path -LiteralPath $subTc -PathType Leaf) {
                    $found += $s.FullName
                }
            }
        }
    }
    if ($found.Count -gt 0) { return $found[0] }
    return $null
}

function Resolve-Tool([string]$Name) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $vsPath = & $vswhere -latest -products * -property installationPath
        if ($vsPath) {
            $hit = Get-ChildItem -Path (Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake") -Filter "$Name.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($hit) { return $hit.FullName }
        }
    }
    return $null
}

try {
    $ndk = Find-AndroidNdk $NdkPath
    if (-not $ndk) {
        Write-Output "WE-D1 SKIP/FAIL: Android NDK not found on this machine. Install Android NDK (r26+/r27+) or pass -NdkPath <ndk_root> (no auto-download)."
        exit 2
    }

    $cmake = Resolve-Tool "cmake"
    $ninja = Resolve-Tool "ninja"
    if (-not $cmake) { throw "cmake not found on PATH or Visual Studio CMake tools" }
    if (-not $ninja) { throw "ninja not found on PATH or Visual Studio CMake tools" }

    $toolchain = Join-Path $ndk "build\cmake\android.toolchain.cmake"
    $hostTag = "windows-x86_64"
    $prebuiltDir = Join-Path $ndk "toolchains\llvm\prebuilt\$hostTag"
    if (-not (Test-Path -LiteralPath $prebuiltDir -PathType Container)) {
        $hostTag = "windows"
        $prebuiltDir = Join-Path $ndk "toolchains\llvm\prebuilt\$hostTag"
    }
    $readelf = Join-Path $prebuiltDir "bin\llvm-readelf.exe"
    if (-not (Test-Path -LiteralPath $readelf -PathType Leaf)) {
        throw "llvm-readelf.exe not found at $readelf"
    }

    $cc = Join-Path $prebuiltDir "bin\clang.exe"
    $cxx = Join-Path $prebuiltDir "bin\clang++.exe"
    if (-not (Test-Path -LiteralPath $cc -PathType Leaf)) {
        throw "clang.exe not found at $cc"
    }
    if (-not (Test-Path -LiteralPath $cxx -PathType Leaf)) {
        throw "clang++.exe not found at $cxx"
    }

    if (-not $env:PROCESSOR_ARCHITECTURE -and [Environment]::Is64BitOperatingSystem) {
        $env:PROCESSOR_ARCHITECTURE = "AMD64"
    }
    if (Test-Path -LiteralPath $outDir -PathType Container) {
        Remove-Item -LiteralPath (Join-Path $outDir "CMakeCache.txt") -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath (Join-Path $outDir "CMakeFiles") -Recurse -Force -ErrorAction SilentlyContinue
    }
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $sw = [Diagnostics.Stopwatch]::StartNew()

    Write-Output "WE-D1 NDK=$ndk HostTag=$hostTag Platform=$AndroidPlatform BuildDir=$outDir"
    & $cmake -S $root -B $outDir -G Ninja `
        "-DCMAKE_MAKE_PROGRAM=$ninja" `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
        "-DANDROID_ABI=arm64-v8a" `
        "-DANDROID_PLATFORM=$AndroidPlatform" `
        "-DCMAKE_BUILD_TYPE=Release" `
        "-DWATERENGINE_DESKTOP=OFF" `
        "-DWATERENGINE_SCRIPT=OFF" `
        "-DBUILD_TESTING=OFF" `
        "-DCMAKE_CXX_FLAGS=-Wall -Wextra -Werror"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }

    & $cmake --build $outDir --target waterengine_core
    if ($LASTEXITCODE -ne 0) { throw "CMake build waterengine_core failed ($LASTEXITCODE)" }

    $libPath = Join-Path $outDir "libwaterengine_core.a"
    if (-not (Test-Path -LiteralPath $libPath -PathType Leaf)) {
        throw "Missing output archive: $libPath"
    }

    $symOut = & $readelf --syms --wide $libPath
    if ($LASTEXITCODE -ne 0) { throw "llvm-readelf failed ($LASTEXITCODE)" }

    $forbidden = @($symOut | Where-Object { $_ -match '(^|[^A-Za-z0-9_])(lua_|SDL_|filament)' })
    if ($forbidden.Count -gt 0) {
        Write-Output "WE-D1 FAIL: forbidden symbols detected in libwaterengine_core.a:"
        $forbidden | Select-Object -First 20 | ForEach-Object { Write-Output $_ }
        exit 1
    }

    $sw.Stop()
    $sizeBytes = (Get-Item -LiteralPath $libPath).Length
    Write-Output ("WE-D1 PASS: libwaterengine_core.a size={0} bytes elapsed={1:F2}s forbidden_symbols=0" -f $sizeBytes, $sw.Elapsed.TotalSeconds)
    exit 0
} catch {
    Write-Output "WE-D1 FAIL: $_"
    exit 1
}
