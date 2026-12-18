[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$RunnerPath,
    [ValidatePattern('^[A-Za-z0-9 _-]{2,64}\.lnk$')][string]$Name='Preview UI.lnk',
    [string]$IconPath
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Project).ProviderPath
$exe=[IO.Path]::GetFullPath($RunnerPath)
$ps=Join-Path $env:WINDIR 'System32\WindowsPowerShell\v1.0\powershell.exe'
$launch=Join-Path $PSScriptRoot 'preview_project_ui.ps1'
$dest=Join-Path $root $Name
if ([IO.File]::Exists($dest)){throw "An author shortcut already exists: $dest"}
foreach ($p in @($root,$exe,$launch)) {if ($p.Contains('"')){throw 'Invalid quoted path'}}
$w=New-Object -ComObject WScript.Shell
$s=$w.CreateShortcut($dest)
$s.TargetPath=$ps
$s.Arguments='-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File "'+$launch+'" -Project "'+$root+'" -RunnerPath "'+$exe+'" -FromShortcut'
$s.WorkingDirectory=$root
$s.Description='WaterEngine author UI preview (offline; no player save access)'
if(!$IconPath){$IconPath=Join-Path (Split-Path -Parent $PSScriptRoot) 'tools\branding\water-engine.ico'}
if ([IO.File]::Exists($IconPath)) {$s.IconLocation=([IO.Path]::GetFullPath($IconPath)+',0')}
$s.Save()
$dest
