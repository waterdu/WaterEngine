#requires -Version 7.0
param(
 [Parameter(Mandatory)][string]$Source, [Parameter(Mandatory)][string]$GameDir,
 [Parameter(Mandatory)][string]$OutDir, [Parameter(Mandatory)][string]$Jdk,
 [Parameter(Mandatory)][string]$Sdk, [Parameter(Mandatory)][string]$Ndk,
 [Parameter(Mandatory)][string]$CMake, [Parameter(Mandatory)][string]$Ninja,
 [ValidatePattern('^[a-z0-9_-]{1,64}$')][string]$Module,
 [switch]$Playable, [string]$FilamentAndroidDir, [string]$AssetAllowlist,
 [string]$NativeBuildDir, [string]$D8Jar,
 [ValidatePattern('^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)+$')][string]$PackageId,
 [ValidateRange(1,2147483647)][int]$VersionCode=1,
 [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9.-]{0,63}$')][string]$VersionName,
 [string]$PinnedNativeManifest
)
$ErrorActionPreference='Stop'
function Tool([string]$exe) { & $exe @args; if($LASTEXITCODE -ne 0){throw "$exe exit $LASTEXITCODE"} }
$provider=$null
$drive=$null
$out=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir,[ref]$provider,[ref]$drive)
if(-not $provider -or $provider.Name -ne 'FileSystem'){throw 'Android package output must be on the filesystem'}
$game=(Resolve-Path -LiteralPath $GameDir).Path
if ((Test-Path -LiteralPath $out) -or $out.Equals($game,[StringComparison]::OrdinalIgnoreCase) -or
    $out.StartsWith(($game.TrimEnd('\')+'\'),[StringComparison]::OrdinalIgnoreCase)) {
    throw 'Android output must be a new directory outside the author project'
}
$javac=Join-Path $Jdk 'bin\javac.exe'
if($Playable){
    $jv=(& $javac -version 2>&1 | Out-String).Trim()
    if($jv -notmatch '^javac\s+(\d+)' -or [int]$Matches[1] -lt 21){throw "Filament 1.81.2 requires JDK 21 or later (found $jv)"}
}
$native=Join-Path $out 'native'
if($NativeBuildDir){
    $native=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($NativeBuildDir)
    if($native.Equals($game,[StringComparison]::OrdinalIgnoreCase) -or
       $native.StartsWith(($game.TrimEnd('\')+'\'),[StringComparison]::OrdinalIgnoreCase)){
        throw 'Android native build directory must be outside the author project'
    }
}
$classes=Join-Path $out 'classes'
$assetRoot=Join-Path $out 'assets'
$project=Join-Path $assetRoot 'project'
[void][IO.Directory]::CreateDirectory($classes)
function CopyProject([string]$from,[string]$to) {
    [void][IO.Directory]::CreateDirectory($to)
    foreach($f in Get-ChildItem -LiteralPath $from -Force) {
        if(($f.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $f.Name.StartsWith('.')) { throw "Unsafe project path: $($f.Name)" }
        $d=Join-Path $to $f.Name
        if($f.PSIsContainer){CopyProject $f.FullName $d}
        elseif($f.Name -eq 'README.md' -and $from -eq $game){continue}
        elseif($f.Extension -ceq '.ktx'){
            $rel=$f.FullName.Substring($game.Length+1).Replace('\','/')
            if(-not $AssetAllowlist -or -not $rel.StartsWith('assets/',[StringComparison]::Ordinal) -or
                $f.Length -lt 64 -or $f.Length -gt 2200000){throw "KTX requires a reviewed assets/*.ktx entry and valid byte budget: $rel"}
            [IO.File]::Copy($f.FullName,$d)
        }
        elseif($f.Extension -in '.lua','.json','.glb','.wav','.ogg','.png','.jpg','.jpeg','.webp','.ttf','.otf'){[IO.File]::Copy($f.FullName,$d)}
        else{throw "Non-author file: $($f.FullName)"}
    }
}
CopyProject $game $project
if($AssetAllowlist){
    $reviewed=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    $ledger=Get-Content -LiteralPath $AssetAllowlist -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach($a in $ledger.assets){$reviewed.Add($a.path,$a.sha256.ToLowerInvariant())}
    $checked=0
    foreach($f in Get-ChildItem -LiteralPath $project -File -Recurse){
        if($f.Extension -in '.lua','.json'){continue}
        $rel=$f.FullName.Substring($project.Length+1).Replace('\','/')
        if(-not $reviewed.ContainsKey($rel) -or $reviewed[$rel] -cne (Get-FileHash -LiteralPath $f.FullName).Hash.ToLowerInvariant()){
            throw "Android media missing from reviewed allowlist or changed: $rel"
        }
        ++$checked
    }
    if($checked -ne $reviewed.Count){throw 'Android allowlist contains missing media'}
}
$m=Get-Content -LiteralPath (Join-Path $project 'game.json') -Raw -Encoding UTF8 | ConvertFrom-Json
if([string]$m.match_module -cne [string]$Module){throw 'Native module argument must match the packaged game.json'}
if($PinnedNativeManifest -and -not $NativeBuildDir){throw 'Pinned native manifest requires NativeBuildDir'}
$android=Join-Path $PSScriptRoot 'project'
$platform=Join-Path $Sdk 'platforms\android-35\android.jar'
$tools=Join-Path $Sdk 'build-tools\34.0.0'
if($PinnedNativeManifest){
    $approved=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    $proof=Get-Content -LiteralPath $PinnedNativeManifest -Raw -Encoding UTF8|ConvertFrom-Json
    foreach($entry in $proof.native){$approved.Add([string]$entry.path,[string]$entry.sha256)}
    $required=@('android-package/libwaterengine_project.so')
    if($Module){$required+=('plugins/lib'+$Module+'.so')}
    if($required.Count -ne $approved.Count){throw 'Native proof must contain exactly the requested Android libraries'}
    foreach($rel in $required){
        $p=Join-Path $native $rel
        if(-not $approved.ContainsKey($rel) -or $approved[$rel] -notmatch '^[0-9a-f]{64}$' -or
            -not (Test-Path -LiteralPath $p -PathType Leaf) -or
            (Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant() -cne $approved[$rel]){
            throw "Android native input missing or changed: $rel"
        }
    }
    [Console]::WriteLine('ANDROID_PINNED_NATIVE_OK libraries='+$required.Count)
}else{
    Tool $CMake -S $Source -B $native -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" "-DCMAKE_TOOLCHAIN_FILE=$Ndk\build\cmake\android.toolchain.cmake" '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' '-DCMAKE_BUILD_TYPE=Release' '-DBUILD_TESTING=OFF' '-DWATERENGINE_SCRIPT=ON' '-DWATERENGINE_DESKTOP=OFF' '-DANDROID_ABI=arm64-v8a' '-DANDROID_PLATFORM=android-26' '-DANDROID_STL=c++_static' '-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-z,max-page-size=16384' '-DCMAKE_MODULE_LINKER_FLAGS=-Wl,-z,max-page-size=16384'
    $targets=@('waterengine_project')
    if($Module){$targets+=$Module}
    Tool $CMake --build $native --parallel 4 --target @targets
}
$java=Join-Path $Jdk 'bin\java.exe'
$manifest='AndroidManifest.xml'
$javaSources=@((Join-Path $android 'MainActivity.java'))
$jarInputs=@()
$jniInputs=@()
if($Playable){
    $manifest='AndroidPlayerManifest.xml'
    if(-not $FilamentAndroidDir){$FilamentAndroidDir=Join-Path (Split-Path -Parent $PSScriptRoot) 'build\deps\filament-android-1.81.2'}
    $versioned=[ordered]@{
        'filament-v1.81.2-android.aar'=@('981f6c1439decfc0eb556741efe12da8da6b5c47f232d8f635f625dfa2e89db2','libfilament-jni.so')
        'gltfio-v1.81.2-android.aar'=@('633723f93dedc95bd692611f23017c3ad6b446f1005cb7a9d074b9895c4f2522','libgltfio-jni.so')
    }
    Add-Type -AssemblyName System.IO.Compression
    foreach($name in $versioned.Keys){
        $file=Join-Path $FilamentAndroidDir $name
        if(-not (Test-Path -LiteralPath $file -PathType Leaf) -or (Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant() -cne $versioned[$name][0]){
            throw "Missing or changed official Filament Android AAR: $name. See android/ANDROID_PLAYER.md."
        }
        $opened=[IO.Compression.ZipFile]::OpenRead($file)
        try{
            $library=$versioned[$name][1]
            $c=$opened.GetEntry('classes.jar')
            $j=$opened.GetEntry('jni/arm64-v8a/'+$library)
            if($null -eq $c -or $null -eq $j){throw "Filament AAR lacks Java or arm64 implementation: $name"}
            $jarName=Join-Path $out ($name+'.jar')
            $jniName=Join-Path $out $library
            [IO.Compression.ZipFileExtensions]::ExtractToFile($c,$jarName)
            [IO.Compression.ZipFileExtensions]::ExtractToFile($j,$jniName)
            $jarInputs+=$jarName
            $jniInputs+=$jniName
        }finally{$opened.Dispose()}
    }
    foreach($name in 'PlayerActivity.java','AuthoredUiView.java','SceneRenderer.java','ProjectAudio.java','TouchControls.java'){$javaSources+=Join-Path $android $name}
    $notices=Join-Path $assetRoot 'notices'
    [void][IO.Directory]::CreateDirectory($notices)
    $root=Split-Path -Parent $PSScriptRoot
    Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination (Join-Path $notices 'WaterEngine-LICENSE.txt')
    Copy-Item -LiteralPath (Join-Path $root 'THIRD_PARTY_NOTICES.md') -Destination $notices
    Copy-Item -LiteralPath (Join-Path $root 'build\deps\filament-1.81.2\LICENSE') -Destination (Join-Path $notices 'Filament-LICENSE.txt')
    Copy-Item -LiteralPath (Join-Path $root 'build\deps\lua-5.4.9\doc\readme.html') -Destination (Join-Path $notices 'Lua-5.4.9-LICENSE.html')
    Copy-Item -LiteralPath (Join-Path $root 'build\deps\zstd-LICENSE.txt') -Destination $notices
}
# SDK 34 extracts native libraries from this APK. Check the ELF mappings themselves:
# ZIP alignment alone cannot make an older 4 KiB module usable on 16 KiB systems.
function ConfirmArm64Mapping([string]$path){
    $reader=[IO.BinaryReader]::new([IO.File]::OpenRead($path))
    try{
        if($reader.ReadUInt32() -ne 0x464c457f -or $reader.ReadByte() -ne 2 -or $reader.ReadByte() -ne 1){
            throw "Expected 64-bit little-endian ELF: $path"
        }
        $reader.BaseStream.Position=18
        if($reader.ReadUInt16() -ne 183){throw "Expected AArch64 native library: $path"}
        $reader.BaseStream.Position=32
        $offset=$reader.ReadUInt64()
        $reader.BaseStream.Position=54
        $stride=$reader.ReadUInt16(); $count=$reader.ReadUInt16()
        if($offset -lt 64 -or $offset -gt $reader.BaseStream.Length -or $stride -lt 56 -or
            $count -lt 1 -or ($stride*$count) -gt ($reader.BaseStream.Length-$offset)){
            throw "Invalid ELF program header table: $path"
        }
        $loaded=0
        for($i=0;$i -lt $count;++$i){
            $reader.BaseStream.Position=[long]$offset+$stride*$i
            if($reader.ReadUInt32() -ne 1){continue}
            [void]$reader.ReadUInt32()
            $fileOffset=$reader.ReadUInt64(); $address=$reader.ReadUInt64()
            $reader.BaseStream.Position=[long]$offset+$stride*$i+48
            $align=$reader.ReadUInt64()
            if($align -lt 16384 -or $fileOffset%16384 -ne $address%16384){
                throw "Native load segment is not 16 KiB compatible: $path"
            }
            ++$loaded
        }
        if($loaded -eq 0){throw "No ELF load segments: $path"}
    } finally {$reader.Dispose()}
}
if($Playable){
    ConfirmArm64Mapping (Join-Path $native 'android-package\libwaterengine_project.so')
    foreach($library in $jniInputs){ConfirmArm64Mapping $library}
    if($Module){ConfirmArm64Mapping (Join-Path ($native+'\plugins') ('lib'+$Module+'.so'))}
}
$classpath=(@($platform)+$jarInputs) -join [IO.Path]::PathSeparator
Tool $javac --release 8 -encoding UTF-8 -classpath $classpath -d $classes @javaSources
$appJar=Join-Path $out 'waterengine-project.jar'
Tool (Join-Path $Jdk 'bin\jar.exe') -cf $appJar -C $classes .
if (-not $D8Jar) {
    if ($Playable) {
        $D8Jar=Join-Path (Split-Path -Parent $PSScriptRoot) 'build\deps\r8-8.13.25\r8lib.jar'
        if((Test-Path -LiteralPath $D8Jar -PathType Leaf) -and
           (Get-FileHash -LiteralPath $D8Jar).Hash -cne '0D4F2F68C4FCBC9434EFF122F41FEB6FB1D98EFD2FAA530CEC1ABACAB1CEA03D'){
            throw 'Default D8 archive failed its SHA-256 check; see android/ANDROID_PLAYER.md'
        }
    }
    else { $D8Jar=Join-Path $tools 'lib\d8.jar' }
}
if(-not (Test-Path -LiteralPath $D8Jar -PathType Leaf)){throw 'Java 21-capable D8 not found; supply -D8Jar'}
Tool $java -cp $D8Jar com.android.tools.r8.D8 --debug --min-api 26 --lib $platform --output $out $appJar @jarInputs
$unsigned=Join-Path $out 'unsigned.apk'
$tag=if($VersionName){$VersionName}elseif($Playable){'0.1.0-preview'}else{'0.1.0-check'}
# aapt1 requires a canonical manifest basename, even when -M is supplied.
$stagedManifest=Join-Path $out 'AndroidManifest.xml'
Copy-Item -LiteralPath (Join-Path $android $manifest) -Destination $stagedManifest
if($PackageId){
    $manifestXml=[xml](Get-Content -LiteralPath $stagedManifest -Raw -Encoding UTF8)
    $manifestXml.DocumentElement.SetAttribute('package',$PackageId)
    $manifestXml.Save($stagedManifest)
}
Tool (Join-Path $tools 'aapt.exe') package -f -M $stagedManifest -I $platform -A $assetRoot --version-code $VersionCode --version-name $tag -F $unsigned
$zip=[IO.Compression.ZipFile]::Open($unsigned,'Update')
try {
  [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $out 'classes.dex'),'classes.dex')
  [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $native 'android-package\libwaterengine_project.so'),'lib/arm64-v8a/libwaterengine_project.so',[IO.Compression.CompressionLevel]::NoCompression)
  foreach($library in $jniInputs){
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$library,('lib/arm64-v8a/'+(Split-Path -Leaf $library)),[IO.Compression.CompressionLevel]::NoCompression)
  }
  if($Module){
   $name='lib'+$Module+'.so'
   [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path ($native+'\plugins') $name),('lib/arm64-v8a/'+$name),[IO.Compression.CompressionLevel]::NoCompression)
  }
} finally { $zip.Dispose() }
$aligned=Join-Path $out 'aligned.apk'
$label=if($Playable){'WaterEngine-Game-Preview-arm64.apk'}else{'WaterEngine-Project-Check-arm64.apk'}
$apk=Join-Path $out $label
# SDK 34 has no -P 16: align all stored entries on 16 KiB boundaries.
Tool (Join-Path $tools 'zipalign.exe') -f 16384 $unsigned $aligned
$key=Join-Path $out 'debug-signing.keystore'
Tool (Join-Path $Jdk 'bin\keytool.exe') -genkeypair -keystore $key -alias androiddebugkey -storepass android -keypass android -keyalg RSA -keysize 2048 -validity 10000 -dname 'CN=Android Debug,O=Android,C=US'
$signer=Join-Path $tools 'lib\apksigner.jar'
Tool $java -jar $signer sign --ks $key --ks-key-alias androiddebugkey --ks-pass pass:android --out $apk $aligned
Tool $java -jar $signer verify --verbose $apk
Tool (Join-Path $tools 'zipalign.exe') -c 16384 $apk
$mode=if($Playable){'PLAYER'}else{'DIAGNOSTIC'}
"ANDROID_PROJECT_$($mode)_BUILD_OK $((Get-FileHash -LiteralPath $apk).Hash) $apk"
