param([switch]$Check)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$manifest = Join-Path $root 'src\script\api_manifest.json'
$target = Join-Path $root 'docs\LUA_API_SIGNATURES.md'
$raw = [IO.File]::ReadAllText($manifest).Replace("`r`n","`n")
$m = $raw | ConvertFrom-Json
$sha = [Security.Cryptography.SHA256]::Create()
try { $hex = ([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($raw)))).Replace('-','').ToLowerInvariant() }
finally { $sha.Dispose() }
$lines = New-Object 'System.Collections.Generic.List[string]'
$lines.Add('# Lua API signatures')
$lines.Add('')
$lines.Add('Generated from [the signature manifest](../src/script/api_manifest.json). Do not edit this page manually.')
$lines.Add('For platform support, behavior, errors, and examples see [Public API](PUBLIC_API.md).')
$lines.Add('')
$lines.Add(('Manifest schema: {0}; pinned Lua: {1}; manifest SHA-256 (LF): {2}.' -f $m.manifest_version, $m.lua_version, $hex))
$lines.Add('')
$lines.Add('## Functions')
$lines.Add('')
$lines.Add('~~~text')
foreach ($g in $m.globals) {
    foreach ($fn in $g.functions) {
        $argsText = ($fn.params | ForEach-Object { '{0}: {1}' -f $_.name, $_.type }) -join ', '
        $rets = ($fn.returns | ForEach-Object { '{0}: {1}' -f $_.name, $_.type }) -join ', '
        $lines.Add(('{0}.{1}({2}) -> {3}' -f $g.name,$fn.name,$argsText,$rets))
    }
}
$lines.Add('~~~')
foreach ($c in $m.classes) {
    $lines.Add('')
    $lines.Add(('## {0}' -f $c.name))
    $lines.Add('')
    $lines.Add('~~~text')
    foreach ($field in $c.fields) { $lines.Add(('{0}: {1}' -f $field.name,$field.type)) }
    $lines.Add('~~~')
}
$expected = ($lines -join "`n") + "`n"
if ($Check) {
    if (-not (Test-Path -LiteralPath $target -PathType Leaf) -or
        [IO.File]::ReadAllText($target).Replace("`r`n","`n") -cne $expected) {
        [Console]::WriteLine('API_DOC_SYNC FAIL: drift detected in docs/LUA_API_SIGNATURES.md (run scripts/sync_public_api_docs.ps1)')
        exit 1
    }
    [Console]::WriteLine("API_DOC_SYNC PASS: manifest_sha256=$hex")
    exit 0
}
[IO.File]::WriteAllText($target,$expected,[Text.UTF8Encoding]::new($false))
[Console]::WriteLine("API_DOC_SYNC GENERATED: manifest_sha256=$hex")
