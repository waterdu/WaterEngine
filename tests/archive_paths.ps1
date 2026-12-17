param([Parameter(Mandatory)][string]$CandidateDir,[Parameter(Mandatory)][string]$Scratch)
$ErrorActionPreference='Stop'
$archive=Join-Path (Split-Path -Parent $PSScriptRoot) 'scripts\archive_game_candidate.ps1'
$candidate=(Resolve-Path -LiteralPath $CandidateDir).Path
if(Test-Path -LiteralPath $Scratch){throw 'Scratch directory must be new'}
[void][IO.Directory]::CreateDirectory($Scratch)
$redirect=Join-Path $Scratch 'redirect target'
$target=Join-Path $Scratch 'ordinary target'
[void][IO.Directory]::CreateDirectory($target)
$null=New-Item -ItemType Junction -Path $redirect -Target $target
$redirectCandidate=Join-Path $Scratch 'redirect candidate'
$null=New-Item -ItemType Junction -Path $redirectCandidate -Target $candidate
function ExpectReject([scriptblock]$action,[string]$message){
    $actual=''
    try { & $action | Out-Null } catch { $actual=$_.Exception.Message }
    if($actual -notlike "*$message*"){throw "Expected $message; got $actual"}
}
Push-Location -LiteralPath $Scratch
try{
    & $archive $candidate '.\Relative archive.zip'
    $sealed=(Get-FileHash -LiteralPath '.\Relative archive.zip').Hash
    ExpectReject { & $archive $candidate '.\Relative archive.zip' } 'new archive path'
    if((Get-FileHash -LiteralPath '.\Relative archive.zip').Hash -cne $sealed){throw 'collision changed archive'}
    ExpectReject { & $archive $candidate (Join-Path $candidate 'archive.zip') } 'outside the candidate'
    ExpectReject { & $archive $candidate (Join-Path $redirect 'archive.zip') } 'Redirected archive directory'
    ExpectReject { & $archive $redirectCandidate '.\From redirect.zip' } 'Redirected archive directory'
    if((Test-Path -LiteralPath (Join-Path $target 'archive.zip')) -or (Test-Path -LiteralPath '.\From redirect.zip')){
        throw 'Redirected inputs produced archive files'
    }
    "ARCHIVE_PATH_REGRESSION_OK sha256=$sealed"
}finally{Pop-Location}
