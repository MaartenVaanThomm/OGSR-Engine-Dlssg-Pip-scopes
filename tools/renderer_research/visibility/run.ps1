# Run one process per GPU lease. Hashing and reference work stay outside it.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$CaptureRoot,
    [switch]$Indirect,
    [string]$Lock = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1"
)
$ErrorActionPreference = 'Stop'
$exePath = (Resolve-Path -LiteralPath $Exe).Path
$shader = Join-Path $PSScriptRoot 'cull.hlsl'
$verify = Join-Path $PSScriptRoot '../overlap/compute.py'
$dir = (New-Item -ItemType Directory -Path $Output).FullName
function Get-Sha256([string]$File) {
    (Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash.ToLowerInvariant()
}
$inputs = @($exePath, $shader, "$PSScriptRoot/bins.hlsli")
$program = @($shader)
$api = 'visibility11'
if ($Indirect) {
    $api = 'visibility12'
    $program += "$PSScriptRoot/indirect.hlsl"
    $inputs += $program[1]
}
$identity = $inputs | ForEach-Object { Get-Sha256 $_ }
foreach ($case in 'synthetic', 'swapped', 'L064', 'L0192', 'L0319') {
    $mask = "$dir/$case.mask"
    $diagnostics = "$dir/$case.log"
    if ($case -eq 'synthetic') {
        $geometry = "$dir/controls.bin"
        python -B $verify --generate $geometry
        if ($LASTEXITCODE) { throw 'Control generation failed' }
        $arguments = @('--synthetic')
    } elseif ($case -eq 'swapped') {
        # Fault arm. Exchange only the two cameras, leaving rows untouched.
        $bytes = [IO.File]::ReadAllBytes("$dir/controls.bin")
        $geometry = "$dir/swapped.bin"
        [IO.File]::WriteAllBytes($geometry, [byte[]]($bytes[0..15] + $bytes[144..271] +
            $bytes[16..143] + $bytes[272..($bytes.Length-1)]))
        $arguments = @('--swapped')
    } else {
        $source = Join-Path $CaptureRoot "$case/visibility"
        $geometry = "$source/geometry.bin"
        $arguments = @('--capture', $source)
    }
    if ($Indirect) { $arguments += "--indirect" }
    $before = Get-Sha256 $geometry
    & $Lock -Owner "OGSR R5 / $api $case" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine,visibility11,visibility12,frozen11,frozen12 -ErrorAction SilentlyContinue) {
            throw 'Renderer process already running'
        }
        & $exePath $geometry @program 1> $mask 2> $diagnostics
        if ($LASTEXITCODE) { throw "$api failed, see $diagnostics" }
    }
    $report = python -B $verify $mask @arguments
    if ($LASTEXITCODE) { throw "Mask verification failed for $case" }
    $data = $report | ConvertFrom-Json
    if ($before -ne $data.geometry_sha256 -or $before -ne (Get-Sha256 $geometry)) {
        throw 'Input identity mismatch'
    }
    $report | Set-Content "$dir/$case.json"
    foreach ($view in 'pip','main') {
        $v = $data.$view
        $row = [ordered]@{
            run=$case; frame=$data.frame; view=$view; leaves=$data.leaves; visible=$v.visible
            slots=$v.slots; selected=$v.selected; fallback=$v.fallback; extra=$v.extra
            exceptions=if ($null -ne $v.slots) { ConvertTo-Json -InputObject $v.exceptions -Compress }
            routes_sha256=$v.routes_sha256; geometry_sha256=$before; mask_sha256=$data.mask_sha256
            log_sha256=(Get-Sha256 $diagnostics); exe_sha256=$identity[0]
            cull_sha256=$identity[1]; bins_sha256=$identity[2]
        }
        if ($Indirect) { $row.indirect_sha256 = $identity[3] }
        [pscustomobject]$row | Export-Csv "$dir/results.csv" -Append
    }
}
$after = $inputs | ForEach-Object { Get-Sha256 $_ }
if (($identity -join ',') -ne ($after -join ',')) { throw 'Code changed during series' }
