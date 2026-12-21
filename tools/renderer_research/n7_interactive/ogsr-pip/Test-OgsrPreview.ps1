#requires -Version 7.0
# Offline Cordon regression check by GPT-6.3 Astra (Codex).
# Supply the two logs from a fresh kit followed by its first reload.
# Inspect the actual scene separately. Presents alone can include a movie or a loading screen.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$NewLog,
    [Parameter(Mandatory)][string]$LoadLog,
    [switch]$N8M1
)
$ErrorActionPreference = 'Stop'
function Test-OgsrLog([string]$Path, [string]$Mode) {
    $cmd = $native = $binary = $textures = $false
    $grades = 0
    $frames = 0
    $last = -1
    $cascade = 0
    foreach ($line in [IO.File]::ReadLines((Resolve-Path -LiteralPath $Path).Path)) {
        if ($line -match 'LEVEL[A-Z_]* (?:error|failed) |LEVEL[A-Z_]*REJECT |FATAL ERROR|ExceptionCode:|Saved dump file') {
            throw "$Mode failed at $line"
        }
        if ($line -match 'CommandLine:') {
            $cmd = $line.Contains('-n7_interactive ') -and $line.Contains('-level_fx ') -and
                $line.Contains('-level_live_no_import ') -and $line.Contains("server(all/single/alife/$Mode)")
            if ($N8M1) {
                $cmd = $cmd -and $line.Contains('-level_grade_present ') -and $line.Contains('-ltx n8_m1.ltx ')
            }
        } elseif ($N8M1 -and $line -match 'LEVELGRADE present=\d+ frame=[1-9]\d* gen=[1-9]\d* .* scale=') {
            $grades++
        } elseif ($line.Contains('R5NATIVE active=renderer_r5_native api=d3d12 ')) {
            $native = $true
        } elseif ($line -match 'Loading shader file: \[.*[\\/]shaders\.xr\]') {
            $binary = $true
        } elseif ($line -match 'LEVELLIFE load .* textures=[1-9]\d* texBytes=[1-9]\d* .* stale=0') {
            $textures = $true
        } elseif ($line -match 'LEVELSUN (\d+) \1 main ([012]) ') {
            if ($Matches[2] -eq '0') { $frame = $Matches[1]; $cascade = 0 }
            if ($Matches[1] -eq $frame -and [int]$Matches[2] -eq $cascade) { $cascade++ }
        } elseif ($line -match 'LEVELIVE present (\d+) \1 [1-9]\d* .* import=0') {
            if ($cascade -ne 3 -or $Matches[1] -ne $frame -or [long]$Matches[1] -le $last) {
                throw "$Mode missing ordered main cascades or duplicate frame at $line"
            }
            $last = [long]$Matches[1]
            $frames++
            $cascade = 0
        }
    }
    if ($N8M1 -and $grades -lt 90) { throw "$Mode incomplete M1 exposure history ($grades frames)." }
    if (!$cmd -or !$native -or !$binary -or !$textures -or $frames -lt 90) {
        throw "$Mode incomplete. Command $cmd, native $native, binary shaders $binary, textures $textures, frames $frames"
    }
    [pscustomobject]@{Mode=$Mode; NativeFrames=$frames; Log=$Path}
}
Test-OgsrLog $NewLog new
Test-OgsrLog $LoadLog load
