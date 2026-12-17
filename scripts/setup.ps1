#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('Desktop','Lua')][string]$Profile='Desktop',
    [string]$FromArchives
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$lock=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'dependencies-win-x64.json') -Raw -Encoding UTF8 | ConvertFrom-Json
if($lock.schema -ne 1){throw 'Unsupported dependency lock schema'}
$deps=Join-Path $root 'build\deps'
foreach($p in ($root,(Join-Path $root 'build'),$deps)){
    if(Test-Path -LiteralPath $p){
        $item=Get-Item -LiteralPath $p -Force
        if(-not $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Expected an ordinary build directory: $p"
        }
    }
}
[void][IO.Directory]::CreateDirectory($deps)
$archiveDir=if($FromArchives){(Resolve-Path -LiteralPath $FromArchives).ProviderPath}else{Join-Path $deps 'downloads'}
if(-not $FromArchives){[void][IO.Directory]::CreateDirectory($archiveDir)}
$tar=(Get-Command tar.exe -CommandType Application -ErrorAction Stop).Source
if($PSVersionTable.PSEdition -eq 'Desktop'){
    [Net.ServicePointManager]::SecurityProtocol=[Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
}
foreach($dep in $lock.files){
    if($Profile -eq 'Lua' -and $dep.profile -ne 'Lua'){continue}
    $destination=Join-Path $deps $dep.destination
    $marker=if($dep.kind -eq 'file'){$destination}else{Join-Path $destination '.waterengine-sha256'}
    if(Test-Path -LiteralPath $destination){
        $target=Get-Item -LiteralPath $destination -Force
        if($target.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Redirected dependency target: $destination"}
        if($dep.kind -eq 'file'){
            if((Get-FileHash -LiteralPath $marker).Hash -ne $dep.sha256){throw "Existing dependency differs: $destination"}
        }else{
            if(-not (Test-Path -LiteralPath $marker -PathType Leaf) -or
                (Get-Content -LiteralPath $marker -Raw).Trim() -ne $dep.sha256 -or
                -not (Test-Path -LiteralPath (Join-Path $destination $dep.probe) -PathType Leaf)){
                throw "Existing dependency is not a verified installation: $destination. Use a clean source copy or move the dependency yourself."
            }
        }
        "DEPENDENCY_REUSED $($dep.file) $($dep.sha256)"
        continue
    }
    $archive=Join-Path $archiveDir $dep.file
    if(-not (Test-Path -LiteralPath $archive -PathType Leaf)){
        if($FromArchives){throw "Missing pinned dependency archive: $($dep.file)"}
        if(([uri]$dep.url).Scheme -cne 'https'){throw "Dependencies must use HTTPS: $($dep.file)"}
        $part=$archive+'.'+[Guid]::NewGuid().ToString('N')+'.download'
        Invoke-WebRequest -UseBasicParsing -Uri $dep.url -OutFile $part
        if((Get-FileHash -LiteralPath $part).Hash -ne $dep.sha256){throw "Download SHA-256 mismatch: $($dep.file)"}
        [IO.File]::Move($part,$archive)
    }
    $entry=Get-Item -LiteralPath $archive -Force
    if($entry.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Redirected dependency archive: $archive"}
    if((Get-FileHash -LiteralPath $archive).Hash -ne $dep.sha256){throw "Archive SHA-256 mismatch: $($dep.file)"}
    if($dep.kind -eq 'file'){
        [IO.File]::Copy($archive,$destination)
    }else{
        $temp=Join-Path $deps ('.setup-'+[Guid]::NewGuid().ToString('N'))
        [void][IO.Directory]::CreateDirectory($temp)
        & $tar -xf $archive -C $temp
        if($LASTEXITCODE){throw "Could not extract $($dep.file); tar exit $LASTEXITCODE; scratch: $temp"}
        $staged=if($dep.kind -eq 'nested'){Join-Path $temp $dep.destination}else{$temp}
        if(-not (Test-Path -LiteralPath (Join-Path $staged $dep.probe) -PathType Leaf)){
            throw "Unexpected archive structure: $($dep.file); scratch: $temp"
        }
        [IO.File]::WriteAllText((Join-Path $staged '.waterengine-sha256'),$dep.sha256,[Text.Encoding]::ASCII)
        [IO.Directory]::Move($staged,$destination)
        if($dep.kind -eq 'nested' -and -not @(Get-ChildItem -LiteralPath $temp -Force).Count){
            [IO.Directory]::Delete($temp,$false)
        }
    }
    "DEPENDENCY_OK $($dep.file) $($dep.sha256)"
}
"WATERENGINE_DEPENDENCIES_READY $Profile"
