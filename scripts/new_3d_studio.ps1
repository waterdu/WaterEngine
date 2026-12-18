[CmdletBinding()]
param(
  [string]$Destination,
  [string]$RunnerPath,
  [switch]$Play,
  [switch]$Verify
)
$ErrorActionPreference = 'Stop'
if ($Verify -and $Play) { throw '-Verify and -Play cannot be combined' }
$root = Split-Path -Parent $PSScriptRoot
$template = Join-Path $root 'templates\studio-3d'
$game = $template
$files = @('game.json','presentation.json','scripts\entry.lua','scripts\studio.lua',
           'authoring\ui_preview.json','authoring\ui_preview.lua',
           'assets\calibration.glb','assets\display-ceramic.glb','assets\display-copper.glb',
           'assets\studio-reflections.ktx','assets\studio-irradiance.json')
if (-not $RunnerPath) { $RunnerPath = $env:WATERENGINE_STUDIO_RUNNER }
if (-not $RunnerPath) { $RunnerPath = Join-Path $root 'build\Studio3D\candidate\waterengine_runner.exe' }
$run = $Verify -or $Play -or -not $Destination
if ($run) {
  if (-not (Test-Path -LiteralPath $RunnerPath -PathType Leaf)) {
    throw "Runner not found: $RunnerPath. Build waterengine_runner and pass -RunnerPath."
  }
  $RunnerPath = (Resolve-Path -LiteralPath $RunnerPath).ProviderPath
  $info = & $RunnerPath --build-info
  if ($LASTEXITCODE -ne 0 -or ($info -join ' ') -notmatch '(?:[=,])studio-render-profile-v1(?:,|$)') {
    throw 'The Runner does not advertise studio-render-profile-v1; use a Studio-capable build.'
  }
}
if ($Destination) {
  $absolute = [IO.Path]::GetFullPath($Destination)
  if (Test-Path -LiteralPath $absolute) { throw "Destination already exists: $absolute" }
  $parent = Get-Item -LiteralPath (Split-Path -Parent $absolute)
  if (-not $parent.PSIsContainer -or ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'Destination parent must be an existing non-reparse directory.'
  }
  foreach ($rel in $files) {
    $item = Get-Item -LiteralPath (Join-Path $template $rel)
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
      throw "Expected a plain template file: $rel"
    }
  }
  $game = (New-Item -Path $absolute -ItemType Directory).FullName
  foreach ($dir in 'scripts','assets','authoring') {
    New-Item -Path (Join-Path $game $dir) -ItemType Directory | Out-Null
  }
  foreach ($rel in $files) {
    Copy-Item -LiteralPath (Join-Path $template $rel) -Destination (Join-Path $game $rel)
  }
  # Preview is separate from Play. Pick a locally built Runner that supports
  # the author's manifest and adapter; don't change the game's launch target.
  $reviewRuntime=$RunnerPath
  $reviewBuilds=@($RunnerPath,
      (Join-Path $root 'build\ui-preview\runtime-author\waterengine_runner.exe'),
      (Join-Path $root 'build\we-runner\waterengine_runner.exe'))
  $reviewReady=$false
  foreach($candidate in $reviewBuilds) {
      if (!(Test-Path -LiteralPath $candidate -PathType Leaf)) {continue}
      $features=& $candidate --build-info
      if ($LASTEXITCODE -eq 0 -and ($features -join ' ') -match 'author-ui-preview-v1' -and
          ($features -join ' ') -match 'author-ui-adapter-v1') {
          $reviewRuntime=$candidate
          $reviewReady=$true
          break
      }
  }
  if (!$reviewReady){Write-Warning 'Preview UI.lnk was created, but needs a current author-ui-adapter-v1 build.'}
  & (Join-Path $PSScriptRoot 'install_ui_preview_link.ps1') -Project $game -RunnerPath $reviewRuntime
  Write-Output "Created WaterEngine 3D Studio project: $game"
}
if ($Verify) {
  & $RunnerPath --game $game --headless --ticks 3
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  & $RunnerPath --game $game --desktop-smoke
  exit $LASTEXITCODE
}
if ($run) { & $RunnerPath --game $game; exit $LASTEXITCODE }
