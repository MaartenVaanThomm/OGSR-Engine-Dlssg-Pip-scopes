# One fresh load per fixture. Run all validation after the shared GPU/focus lease ends.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Install,
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string[]]$Scenario,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet('Off','On')][string]$Mode = 'Off',
    [switch]$CaptureRoute,
    [ValidateSet(90,120)][int]$CaptureFps = 90,
    [string]$Save = 'test',
    [string]$TestLockPath = $env:OGSR_TEST_LOCK
)
$ErrorActionPreference = 'Stop'
$runner = Join-Path $PSScriptRoot 'run_replay.ps1'
if (!$TestLockPath) {
    $TestLockPath = Join-Path $HOME '.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1'
}
if (!(Test-Path -LiteralPath $TestLockPath -PathType Leaf) -or [IO.Path]::GetExtension($TestLockPath) -ne '.ps1') {
    throw "Shared test lock script unavailable at '$TestLockPath'. Set -TestLockPath or OGSR_TEST_LOCK."
}
$mutex = (Resolve-Path -LiteralPath $TestLockPath).ProviderPath
$failures = @()
foreach ($path in $Scenario) {
    $label = [IO.Path]::GetFileNameWithoutExtension($path)
    $folder = Join-Path $OutDir $label
    if (Test-Path -LiteralPath $folder) { throw "Output already exists: $folder" }
    $options = @{Install=$Install; Exe=$Exe; Save=$Save; Scenario=$path; Label=$label; OutDir=$OutDir; OptimizationMode=$Mode}
    if ($CaptureRoute) {
        $options.ExtraArgs = '-scope_capture'
        $options.Fps = $CaptureFps
        $options.CaptureQuality = 17
    }
    try {
        & $mutex -Owner "OGSR fixtures / $label" -WaitSeconds 600 -Run {
            if (Get-Process -Name 'xrEngine*','ffmpeg' -ErrorAction SilentlyContinue) { throw 'Existing game or capture process' }
            try {
                & $runner @options -StrictInstall -TimingOnly:(!$CaptureRoute) -ScopeInventory -DeferInventoryAnalysis
            } finally {
                # Windows can still enumerate the game briefly after WaitForExit returns.
                # run_replay waits for its own encoder. Never extend the lease for unrelated CPU encodes.
                while (Get-Process -Name xrEngine_immersion -ErrorAction SilentlyContinue) {
                    Start-Sleep -Milliseconds 250
                }
            }
        }
        if ($CaptureRoute) { continue }
        & python -I (Join-Path $PSScriptRoot 'scope_inventory.py') $folder
        if ($LASTEXITCODE) { throw "Inventory rejected ($LASTEXITCODE)" }
    } catch {
        if (!(Test-Path -LiteralPath (Join-Path $folder 'meta.json'))) { throw }
        Write-Warning "$label failed: $_"
        $failures += $label
    }
}
if ($failures.Count) { throw "Rejected fixtures: $($failures -join ', ')" }
