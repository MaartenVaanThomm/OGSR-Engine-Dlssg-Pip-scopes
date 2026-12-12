# Run one process per GPU lease. Hashing and reference work stay outside it.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$CaptureRoot,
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
$identity = @($exePath, $shader, "$PSScriptRoot/bins.hlsli") | ForEach-Object { Get-Sha256 $_ }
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
    $before = Get-Sha256 $geometry
    & $Lock -Owner "OGSR R5 / visibility11 $case" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine,visibility11,frozen11,frozen12 -ErrorAction SilentlyContinue) {
            throw 'Renderer process already running'
        }
        & $exePath $geometry $shader 1> $mask 2> $diagnostics
        if ($LASTEXITCODE) { throw "D3D11 failed, see $diagnostics" }
    }
    $report = python -B $verify $mask @arguments
    if ($LASTEXITCODE) { throw "Mask verification failed for $case" }
    $data = $report | ConvertFrom-Json
    if ($before -ne $data.geometry_sha256 -or $before -ne (Get-Sha256 $geometry)) {
        throw 'Input identity mismatch'
    }
    $report | Set-Content "$dir/$case.json"
    if ($case -eq 'swapped') { continue }
    foreach ($view in 'pip','main') {
        $v = $data.$view
        [pscustomobject]@{
            run=$case; frame=$data.frame; view=$view; leaves=$data.leaves; visible=$v.visible
            slots=$v.slots; selected=$v.selected; fallback=$v.fallback; extra=$v.extra
            exceptions=($v.exceptions | ConvertTo-Json -Compress -AsArray)
            routes_sha256=$v.routes_sha256; geometry_sha256=$before; mask_sha256=$data.mask_sha256
            log_sha256=(Get-Sha256 $diagnostics); exe_sha256=$identity[0]
            cull_sha256=$identity[1]; bins_sha256=$identity[2]
        } | Export-Csv "$dir/results.csv" -NoTypeInformation -Append
    }
}
$after = @($exePath, $shader, "$PSScriptRoot/bins.hlsli") | ForEach-Object { Get-Sha256 $_ }
if (($identity -join ',') -ne ($after -join ',')) { throw 'Code changed during series' }
