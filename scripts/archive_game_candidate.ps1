param([Parameter(Mandatory)][string]$CandidateDir,
      [Parameter(Mandatory)][string]$OutputZip,
      [string]$Manifest='RELEASE_MANIFEST.json')
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression
function FileSystemPath([string]$path) {
    $provider=$null
    $drive=$null
    $absolute=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path,[ref]$provider,[ref]$drive)
    if(-not $provider -or $provider.Name -ne 'FileSystem'){throw 'Archive paths must use the filesystem'}
    return [IO.Path]::GetFullPath($absolute)
}
function OrdinaryDirectory([string]$path) {
    for($parent=$path;$parent;$parent=[IO.Path]::GetDirectoryName($parent)){
        $item=Get-Item -LiteralPath $parent -Force
        if(-not $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Redirected archive directory: $parent"
        }
    }
}
$candidate=FileSystemPath $CandidateDir
$root=$candidate.TrimEnd('\','/')
if($root.Length -le [IO.Path]::GetPathRoot($candidate).TrimEnd('\','/').Length){
    throw 'Archive candidate cannot be a filesystem root'
}
$null=OrdinaryDirectory $root
$out=FileSystemPath $OutputZip
if((Test-Path -LiteralPath $out) -or $out.StartsWith(($root+'\'),[StringComparison]::OrdinalIgnoreCase)){
    throw 'Use a new archive path outside the candidate directory'
}
$null=OrdinaryDirectory ([IO.Path]::GetDirectoryName($out))
if($Manifest -notin 'RELEASE_MANIFEST.json','SDK_MANIFEST.json'){throw 'Unexpected manifest name'}
function RegularFiles([string]$dir) {
    foreach($item in Get-ChildItem -LiteralPath $dir -Force) {
        if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Redirected candidate path: $($item.FullName)"}
        if($item.PSIsContainer){RegularFiles $item.FullName} else { $item }
    }
}
$all=[Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
foreach($item in RegularFiles $root){
    $key=$item.FullName.Substring($root.Length+1).Replace('\','/')
    $all.Add($key,$item.FullName)
}
if(-not $all.ContainsKey($Manifest)){throw 'Missing candidate manifest'}
$m=Get-Content -LiteralPath $all[$Manifest] -Raw -Encoding UTF8 | ConvertFrom-Json
if($m.schema -ne 1 -or $m.platform -ne 'windows-x64'){throw 'Bad candidate manifest version or platform'}
$seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach($entry in $m.files){
    if($entry.path -eq $Manifest -or -not $seen.Add($entry.path) -or -not $all.ContainsKey($entry.path)){
        throw "Unknown or duplicate candidate path $($entry.path)"
    }
    if((Get-Item -LiteralPath $all[$entry.path]).Length -ne $entry.bytes -or
       (Get-FileHash -LiteralPath $all[$entry.path]).Hash.ToLowerInvariant() -cne $entry.sha256){
        throw "Candidate bytes differ: $($entry.path)"
    }
}
if($seen.Count+1 -ne $all.Count){throw 'Candidate has unlisted entries'}
[string[]]$paths=@($all.Keys)
[Array]::Sort($paths,[StringComparer]::Ordinal)
$tmp=$out+'.pending'
$stream=[IO.File]::Open($tmp,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try{
    $archive=[IO.Compression.ZipArchive]::new($stream,[IO.Compression.ZipArchiveMode]::Create,$true)
    try{
        foreach($path in $paths){
            # No host paths, directory timestamps or localized ordering enter the archive.
            $entry=$archive.CreateEntry($path,[IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime=[DateTimeOffset]::new(2000,1,1,0,0,0,[TimeSpan]::Zero)
            $entry.ExternalAttributes=0
            $in=[IO.File]::OpenRead($all[$path])
            try{$dest=$entry.Open();try{$in.CopyTo($dest)}finally{$dest.Dispose()}}finally{$in.Dispose()}
        }
    }finally{$archive.Dispose()}
}finally{$stream.Dispose()}
[IO.File]::Move($tmp,$out)
"ARCHIVE PASS files=$($all.Count) sha256=$((Get-FileHash -LiteralPath $out).Hash) path=$out"
