#requires -Version 7.4
# CPU-only N0 identity audit by GLM 5.3 Flash (Z.ai) and GPT-6.3 Astra (Codex).
# Supply the original DX12 JSON. Mismatches are reported, an incomplete manifest is an error.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$Manifest
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ContentHash from ad9dcf4b0:tools/renderer_research/timing/run_r5.ps1 (GPT-6.3 Astra).
function NoLinks([string]$path) {
    $item = Get-Item -LiteralPath $path -Force
    while ($null -ne $item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point is not allowed: $($item.FullName)" }
        $parentPath = [IO.Path]::GetDirectoryName($item.FullName.TrimEnd('\')); if ([string]::IsNullOrEmpty($parentPath)) { break }; $item = Get-Item -LiteralPath $parentPath -Force
    }
}
function Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
function ContentHash {
    $files = [Collections.Generic.List[string]]::new()
    foreach ($dir in @('gamedata', 'mods')) {
        $root = Join-Path $gamePath $dir
        if (Test-Path -LiteralPath $root) {
            NoLinks $root
            foreach ($item in Get-ChildItem -LiteralPath $root -Force -Recurse) {
                if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point in content: $($item.FullName)" }
                if (-not $item.PSIsContainer) { $files.Add($item.FullName) }
            }
        }
    }
    foreach ($item in Get-ChildItem -LiteralPath (Join-Path $gamePath 'bin_x64') -File -Force -Filter '*.dll') { NoLinks $item.FullName; $files.Add($item.FullName) }
    foreach ($item in Get-ChildItem -LiteralPath $gamePath -File -Force) {
        if ($item.Name -ieq 'fsgame.ltx' -or $item.Name -match '(?i)\.(sq_[^.]+|db\d*|xdb\d*|pack)$') { NoLinks $item.FullName; $files.Add($item.FullName) }
    }
    $lines = [Collections.Generic.List[string]]::new()
    foreach ($file in $files) { $lines.Add(([IO.Path]::GetRelativePath($gamePath, $file).Replace('\','/').ToLowerInvariant()) + "`t" + (Hash $file)) }
    $array = $lines.ToArray(); [Array]::Sort($array, [StringComparer]::Ordinal)
    $bytes = [Text.Encoding]::UTF8.GetBytes(($array -join "`n") + "`n")
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
}

$gamePath = (Resolve-Path -LiteralPath $Root).Path
NoLinks $gamePath
$pin = Get-Content -Raw -LiteralPath $Manifest | ConvertFrom-Json
$files = [ordered]@{
    'bin_x64/xrEngine.exe' = $pin.exe_sha256
    '_appdata_/savedgames/test.sav' = $pin.save_sha256
    '_appdata_/immersion_replay/r4_static.imr' = $pin.replay_sha256
    '_appdata_/user_ogsr.ltx' = $pin.profile_sha256
}
foreach ($stage in 'vs','gs','ps') {
    $files["gamedata/shaders/r3/3dss_reticle.$stage"] = $pin.stock_shader_sha256.$stage
}
$files['content'] = $pin.content_sha256
foreach ($digest in $files.Values) {
    if ($digest -notmatch '^[a-fA-F0-9]{64}$') { throw 'Invalid reference digest' }
}
$result = [ordered]@{}
foreach ($name in $files.Keys) {
    $path = Join-Path $gamePath $name
    $actual = if ($name -eq 'content') { ContentHash }
              elseif (Test-Path -LiteralPath $path -PathType Leaf) { NoLinks $path; Hash $path }
    $result[$name] = @{sha256=$actual; match=($actual -eq $files[$name])}
}

# Hash loose shader sources separately using the same ordering and root-relative paths.
$shaderRoot = Join-Path $gamePath 'gamedata/shaders'
$rows = [string[]]@(foreach ($file in Get-ChildItem -LiteralPath $shaderRoot -File -Force -Recurse) {
    [IO.Path]::GetRelativePath($gamePath,$file.FullName).Replace('\','/').ToLowerInvariant() + "`t" + (Hash $file.FullName)
})
if (!$rows.Count) { throw 'Missing shader set' }
[Array]::Sort($rows,[StringComparer]::Ordinal)
$bytes = [Text.Encoding]::UTF8.GetBytes(($rows -join "`n") + "`n")
[ordered]@{
    reference=$pin.revision
    comparison=$result
    loose_shader_files=$rows.Count
    loose_shader_sha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
    unverified=@('archive internals including level and cform','adapter and driver','runtime state')
} | ConvertTo-Json -Depth 5
