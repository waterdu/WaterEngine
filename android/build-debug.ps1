#requires -Version 7.0
param(
    [string]$Jdk = $env:JAVA_HOME,
    [string]$Sdk = $env:ANDROID_HOME,
    [string]$Ndk = $env:ANDROID_NDK_HOME,
    [string]$CMake = 'cmake.exe',
    [string]$Ninja = 'ninja.exe'
)

$ErrorActionPreference = 'Stop'
function Invoke-BuildTool([string]$Tool) {
    & $Tool @args
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited with $LASTEXITCODE" }
}

$root = Split-Path $PSScriptRoot
$out = Join-Path $root 'build/a03-arm64'
$native = "$out/native"
$tools = Join-Path $Sdk 'build-tools/34.0.0'
$platform = Join-Path $Sdk 'platforms/android-35/android.jar'
$toolchain = Join-Path $Ndk 'build/cmake/android.toolchain.cmake'
$java = Join-Path $Jdk 'bin/java.exe'
$ninjaPath = (Get-Command $Ninja -CommandType Application).Source
$apk = "$out/WaterEngine-debug.apk"

Invoke-BuildTool $CMake --fresh -S $root -B $native -G Ninja `
    "-DCMAKE_MAKE_PROGRAM=$ninjaPath" "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
    '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=OFF `
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 -DANDROID_STL=c++_static `
    "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384"
Invoke-BuildTool $CMake --build $native --target waterengine
$version = Get-Content "$native/version.txt" -Raw

$classes = "$out/classes"
New-Item -ItemType Directory -Force -Path $classes | Out-Null
Invoke-BuildTool "$Jdk/bin/javac.exe" --release 8 -classpath $platform -d $classes "$PSScriptRoot/MainActivity.java"
Invoke-BuildTool $java -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 --debug --min-api 23 `
    --lib $platform --output $out "$classes/org/waterengine/debug/MainActivity.class"

$unsigned = "$out/unsigned.apk"
Invoke-BuildTool "$tools/aapt.exe" package -f -M "$PSScriptRoot/AndroidManifest.xml" `
    -I $platform --version-code 1 --version-name $version -F $unsigned
$zip = [IO.Compression.ZipFile]::Open($unsigned, 'Update')
try {
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$out/classes.dex", 'classes.dex') | Out-Null
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, "$native/libwaterengine.so",
        'lib/arm64-v8a/libwaterengine.so') | Out-Null
} finally {
    $zip.Dispose()
}
Invoke-BuildTool "$tools/zipalign.exe" -f 4 $unsigned "$out/aligned.apk"

# Use the standard Android debug key convention in this project's ignored build directory.
$key = "$root/build/android-debug.keystore"
if (!(Test-Path -LiteralPath $key)) {
    Invoke-BuildTool "$Jdk/bin/keytool.exe" -genkeypair -keystore $key -alias androiddebugkey `
        -storepass android -keypass android -keyalg RSA -keysize 2048 -validity 10000 `
        -dname 'CN=Android Debug,O=Android,C=US'
}
$signer = "$tools/lib/apksigner.jar"
Invoke-BuildTool $java -jar $signer sign --ks $key --ks-key-alias androiddebugkey `
    --ks-pass pass:android --out $apk "$out/aligned.apk"
Invoke-BuildTool $java -jar $signer verify --verbose $apk
Invoke-BuildTool "$tools/zipalign.exe" -c 4 $apk
Write-Output "WaterEngine $version (arm64-v8a Debug) $apk"
