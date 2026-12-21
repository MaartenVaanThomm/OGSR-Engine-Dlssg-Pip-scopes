#requires -Version 7.0
# Package the fork resources and a supplied x64 Release build. GPT-6.3 Astra (Codex).
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Engine,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$N8M1
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../../..").Path
$exe = Get-Item -LiteralPath $Engine
if ($exe.Extension -ne '.exe' -or $exe.Length -eq 0) { throw 'Expected a Release engine executable.' }
$output = [IO.Path]::GetFullPath($Destination, $PWD.Path)
if ([IO.Path]::GetExtension($output) -ne '.zip' -or (Test-Path -LiteralPath $output)) {
    throw 'Choose an unused .zip destination.'
}
$stage = Join-Path ([IO.Path]::GetTempPath()) ('n7-pip-' + [guid]::NewGuid().ToString('N'))
$version = if ($N8M1) { 'N8-M1' } else { 'N7' }
$kit = Join-Path $stage "OGSR-PiP-$version"
$game = Join-Path $stage 'payload'
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    New-Item -ItemType Directory -Path $kit, "$game/bin_x64", "$game/_appdata_" | Out-Null
    # Export only tracked files. Never pick up local saves, mods or game archives.
    git -C $root archive --format=tar --output="$stage/resources.tar" HEAD:Game/Resources_SoC_1.0006 gamedata
    if ($LASTEXITCODE) { throw 'Cannot export OGSR resources.' }
    tar -xf "$stage/resources.tar" -C $game
    if ($LASTEXITCODE) { throw 'Cannot extract OGSR resources.' }
    Copy-Item -LiteralPath $exe.FullName -Destination "$game/bin_x64/xrEngine-$version.exe"
    Copy-Item -LiteralPath "$PSScriptRoot/fsgame.ltx" -Destination $game
    Copy-Item -LiteralPath "$PSScriptRoot/n7_pip.ltx" -Destination "$game/_appdata_"
    Copy-Item -LiteralPath "$PSScriptRoot/Start-OGSR-PiP.cmd", "$root/LICENSE.md" -Destination $kit
    $readme = if ($N8M1) { 'README-N8-M1.txt' } else { 'README.txt' }
    Copy-Item -LiteralPath "$PSScriptRoot/$readme" -Destination "$kit/README.txt"
    if ($N8M1) {
        Rename-Item -LiteralPath "$game/_appdata_/n7_pip.ltx" -NewName n8_m1.ltx
        $cmd = "$kit/Start-OGSR-PiP.cmd"
        $launcher = [IO.File]::ReadAllText($cmd).Replace('N7', 'N8-M1').Replace('.n7-pip-ready', '.n8-m1-ready').Replace('n7_pip.ltx', 'n8_m1.ltx')
        # -n7_interactive is still the engine's live-input switch.
        $launcher = $launcher.Replace('-level_fx -level_ui', '-level_fx -level_grade_present -level_ui')
        if (!$launcher.Contains('-n7_interactive ') -or !$launcher.Contains('-level_grade_present ') -or
            !$launcher.Contains('xrEngine-N8-M1.exe') -or !$launcher.Contains('n8_m1.ltx')) {
            throw 'Unexpected launcher template.'
        }
        [IO.File]::WriteAllText($cmd, ($launcher -replace '\r?\n', "`r`n"), [Text.Encoding]::ASCII)
    }
    [IO.Compression.ZipFile]::CreateFromDirectory($game, "$kit/OGSR.zip")
    [IO.Compression.ZipFile]::CreateFromDirectory($kit, $output, [IO.Compression.CompressionLevel]::NoCompression, $true)
    Get-FileHash -LiteralPath $output
}
finally {
    if ((Split-Path $stage -Leaf) -match '^n7-pip-[0-9a-f]{32}$' -and
        (Resolve-Path -LiteralPath $stage).Path -eq [IO.Path]::GetFullPath($stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
}
