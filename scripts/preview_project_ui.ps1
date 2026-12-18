[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$RunnerPath,
    [ValidatePattern('^[a-z0-9_-]{1,48}$')][string]$Page,
    [ValidatePattern('^[a-z0-9_-]{1,48}$')][string]$Fixture,
    [ValidateSet('zh','en','ja')][string]$Language,
    [switch]$Mobile,
    [switch]$Verify,
    [switch]$FromShortcut
)
$ErrorActionPreference='Stop'

$root=[IO.Path]::GetFullPath($Project)
$exe=[IO.Path]::GetFullPath($RunnerPath)
$runDir=[IO.Path]::GetDirectoryName($exe)
$utf8=New-Object System.Text.UTF8Encoding($false)
$log=$null
function Get-PreviewFileHash([string]$Path) {
    $sha=[Security.Cryptography.SHA256]::Create()
    $stream=[IO.File]::OpenRead($Path)
    try {return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','')}
    finally {$stream.Dispose();$sha.Dispose()}
}
function Invoke-PreviewProcess([string[]]$Tokens) {
    # All arguments are controlled paths or validated short IDs. No command shell.
    foreach($item in $Tokens){if ($item.Contains('"')) {throw 'Unexpected quotation mark in an argument.'}}
    $start=New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName=$exe
    $start.WorkingDirectory=$root
    $start.Arguments=($Tokens | ForEach-Object {'"'+$_+'"'}) -join ' '
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.RedirectStandardError=$true
    $start.RedirectStandardOutput=$true
    $start.StandardOutputEncoding=$utf8
    $start.StandardErrorEncoding=$utf8
    $proc=New-Object System.Diagnostics.Process
    $proc.StartInfo=$start
    try {
        if (!$proc.Start()) {throw 'Could not start the WaterEngine authoring process.'}
        $o=$proc.StandardOutput.ReadToEndAsync()
        $e=$proc.StandardError.ReadToEndAsync()
        $proc.WaitForExit()
        return [pscustomobject]@{Code=$proc.ExitCode;Output=$o.GetAwaiter().GetResult();Errors=$e.GetAwaiter().GetResult()}
    } finally { $proc.Dispose() }
}
try {
    if ($FromShortcut -and !$Verify) {
        $dir=Join-Path $root 'build\ui-preview\launch-logs'
        [IO.Directory]::CreateDirectory($dir)|Out-Null
        $session=(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'-'+$PID
        $log=Join-Path $dir ('launch-'+$session+'.log')
        [IO.File]::WriteAllText($log,("WaterEngine UI Preview | PowerShell "+$PSVersionTable.PSVersion+[Environment]::NewLine),$utf8)
    }
    foreach ($dependency in @('waterengine_runner.exe','SDL3.dll','hud_overlay.filamat','arena_floor.filamat','toon.filamat','toon_alpha.filamat')){
        $file=Join-Path $runDir $dependency
        if (!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing preview runtime file: $file"}
    }
    $cap=Invoke-PreviewProcess @('--build-info')
    if ($cap.Code -ne 0 -or $cap.Output -notmatch 'author-ui-preview-v1') {
        throw ('Wrong WaterEngine build or unsupported runtime: '+$cap.Errors)
    }
    $adapter=Join-Path $root 'authoring\ui_preview.lua'
    if ([IO.File]::Exists($adapter) -and $cap.Output -notmatch 'author-ui-adapter-v1') {
        throw 'Rebuild the Runner to a version that advertises author-ui-adapter-v1.'
    }
    if ($Fixture -and !$Page) {throw 'Choose a page for the requested fixture.'}
    $argsList=@('--game',$root,'--ui-preview')
    if ($Page) {$argsList+=@('--ui-page',$Page)}
    if ($Fixture) {$argsList+=@('--ui-state',$Fixture)}
    if ($Language) {$argsList+=@('--ui-language',$Language)}
    if ($Mobile) {$argsList+='--mobile-touch-preview'}
    if ($Verify) {
        if ($Mobile) {throw 'The headless check cannot emulate touch.'}
        $argsList+=@('--headless','--ticks','2')
    } else {
        $out=Join-Path $root 'build\ui-preview\feedback'
        [IO.Directory]::CreateDirectory($out)|Out-Null
        $list=@($exe,(Join-Path $root 'game.json'),(Join-Path $root 'authoring\ui_preview.json'))
        if ([IO.File]::Exists($adapter)) {$list+=$adapter}
        foreach ($sub in @('lua','scripts','data')){
            $path=Join-Path $root $sub
            if ([IO.Directory]::Exists($path)) {
                $match=if($sub -eq 'data'){'*.json'}else{'*.lua'}
                $files=[IO.Directory]::GetFiles($path,$match,[IO.SearchOption]::TopDirectoryOnly)
                [Array]::Sort($files,[StringComparer]::OrdinalIgnoreCase)
                $list+=$files
            }
        }
        $outTag=($list|ForEach-Object{Get-PreviewFileHash $_}) -join ':'
        $provider=[Security.Cryptography.SHA256]::Create()
        try { $sha=[BitConverter]::ToString($provider.ComputeHash([Text.Encoding]::ASCII.GetBytes($outTag))).Replace('-','').ToLowerInvariant() }
        finally { $provider.Dispose() }
        $argsList+=@('--ui-output',$out,'--ui-build',('ui-'+$sha.Substring(0,12)))
    }
    if ($log) {[IO.File]::AppendAllText($log,"Starting "+$exe+[Environment]::NewLine,$utf8)}
    $result=Invoke-PreviewProcess $argsList
    if ($log) {
        [IO.File]::AppendAllText($log,$result.Output+$result.Errors+"Runner exit "+$result.Code+[Environment]::NewLine,$utf8)
    }
    if ($result.Code -ne 0) {
        $detail=($result.Errors.Trim() -split '\r?\n' | Select-Object -Last 1)
        if (!$detail) {$detail='The Runner exited with code '+$result.Code}
        throw $detail
    }
    if (!$FromShortcut) {[Console]::Write($result.Output)}
    exit 0
} catch {
    $detail=$_.Exception.Message
    $message="WATERENGINE_UI_PREVIEW_ERROR $detail"
    [Console]::Error.WriteLine($message)
    if ($log) {[IO.File]::AppendAllText($log,$message+[Environment]::NewLine,$utf8)}
    if ($FromShortcut) {
        Add-Type -AssemblyName System.Windows.Forms
        if ($log){$detail+=[Environment]::NewLine+[Environment]::NewLine+"Log: $log"}
        [void][Windows.Forms.MessageBox]::Show($detail,'WaterEngine UI Preview',[Windows.Forms.MessageBoxButtons]::OK,[Windows.Forms.MessageBoxIcon]::Error)
    }
    exit 1
}
