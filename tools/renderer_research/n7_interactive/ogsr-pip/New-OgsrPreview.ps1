#requires -Version 7.0
# Package the fork resources and a supplied x64 Release build. GPT-6.3 Astra (Codex).
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Engine,
    [Parameter(Mandatory)][string]$Destination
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
$kit = Join-Path $stage 'OGSR-PiP-N7'
$game = Join-Path $stage 'payload'
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    New-Item -ItemType Directory -Path $kit, "$game/bin_x64", "$game/_appdata_" | Out-Null
    # Export only tracked files. Never pick up local saves, mods or game archives.
    git -C $root archive --format=tar --output="$stage/resources.tar" HEAD:Game/Resources_SoC_1.0006 gamedata
    if ($LASTEXITCODE) { throw 'Cannot export OGSR resources.' }
    tar -xf "$stage/resources.tar" -C $game
    if ($LASTEXITCODE) { throw 'Cannot extract OGSR resources.' }
    Copy-Item -LiteralPath $exe.FullName -Destination "$game/bin_x64/xrEngine-N7.exe"
    Copy-Item -LiteralPath "$PSScriptRoot/fsgame.ltx" -Destination $game
    Copy-Item -LiteralPath "$PSScriptRoot/n7_pip.ltx" -Destination "$game/_appdata_"
    Copy-Item -LiteralPath "$PSScriptRoot/README.txt", "$PSScriptRoot/Start-OGSR-PiP.cmd", "$root/LICENSE.md" -Destination $kit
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
