param([Parameter(Mandatory)][string]$Sdk, [Parameter(Mandatory)][string]$Scratch)
$ErrorActionPreference='Stop'
$sdk=(Resolve-Path -LiteralPath $Sdk).Path
$parent=$PWD.ProviderPath
$work=Join-Path $parent $Scratch
if([IO.Path]::IsPathRooted($Scratch)){$work=$Scratch}
if(Test-Path -LiteralPath $work){throw 'Scratch directory must be new'}
[void][IO.Directory]::CreateDirectory($work)
$start=Join-Path $work 'Caller [空 格]'
[void][IO.Directory]::CreateDirectory($start)
$engine=Join-Path $sdk 'engine'
$src=Join-Path $sdk 'templates\lua-game'
$package=Join-Path $sdk 'scripts\package_game.ps1'
$open=Join-Path $work 'Absolute result'
$negative=Join-Path $work 'Author negative'
Copy-Item -LiteralPath $src -Destination $negative -Recurse
[IO.File]::WriteAllText((Join-Path $negative 'disallowed.cpp'),'// must not be staged')
function MustReject([scriptblock]$operation,[string]$expected) {
    $detail=$null
    try { & $operation | Out-Null } catch { $detail=$_.Exception.Message }
    if (-not $detail -or $detail -notlike "*$expected*") {
        throw "Expected $expected, got $detail"
    }
    "SDK_PATH_REJECTION_OK $expected"
}
Push-Location -LiteralPath $start
try{
 & $package -GameDir $src -BuildDir $engine -OutDir '.\Relative result' -SkipLuaCheck -VerifyGraphics
 $actual=Join-Path $start 'Relative result'
 if(-not (Test-Path -LiteralPath (Join-Path $actual 'Run.cmd'))){throw 'Relative output ignored PowerShell location'}
 $before=(Get-FileHash -LiteralPath (Join-Path $actual 'RELEASE_MANIFEST.json')).Hash
 & $package -GameDir $src -BuildDir $engine -OutDir $open -SkipLuaCheck -VerifyGraphics
 if(-not (Test-Path -LiteralPath (Join-Path $open 'Run.cmd'))){throw 'Absolute output missing'}
 MustReject { & $package -GameDir $src -BuildDir $engine -OutDir '.\Relative result' -SkipLuaCheck } 'new output directory'
 if($before -cne (Get-FileHash -LiteralPath (Join-Path $actual 'RELEASE_MANIFEST.json')).Hash){throw 'Existing output changed'}
 MustReject { & $package -GameDir $negative -BuildDir $engine -OutDir '.\Should not exist' -SkipLuaCheck } 'author tree may contain only'
 MustReject { & $package -GameDir $src -BuildDir $engine -OutDir '.\Overlap' -SdkOutDir '.\Overlap\Nested' -SkipLuaCheck } 'must not overlap'
 if((Test-Path -LiteralPath '.\Should not exist') -or (Test-Path -LiteralPath '.\Overlap')){throw 'Invalid output created folders'}
 "SDK_PATHS_OK relative=$actual absolute=$open"
} finally { Pop-Location }
