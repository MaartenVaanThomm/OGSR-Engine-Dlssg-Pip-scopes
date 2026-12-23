<#
.SYNOPSIS
  Compares base and opt PiP bench runs (via their run manifests) and writes the results markdown.

.DESCRIPTION
  Reads the newest pip_run_base_*.json / pip_run_opt_*.json manifests in
  <Install>\_appdata_\logs (or the manifests given with -BaseRun / -OptRun) and uses ONLY the
  artifacts those manifests list: summary CSV, frame CSV, tracy CPU export (tracy-csvexport,
  mean_ns column) and GPU export (tracy-csvexport -g, per-event; mean per zone name is
  aggregated here), plus the screenshot files created during the run.

  The default base/opt runs are picked by the manifest's exe_variant AND a null ablation_cvar,
  not by filename glob alone, so a newer ablation manifest (pip_run_opt_no_*.json) never
  replaces the normal opt run. A tracy export the manifest marks as failed/null is skipped and
  reported as "Tracy data missing for <run>: <reason>".

  Writes -Out (default docs\SCOPE_OPTIMIZATION_RESULTS.md) with the results table, PiP cost
  base vs opt with % change, noise band, valid-segment counts, the PiP-pass sub-zone table
  (pip_* zones) plus the main-pass rr_/rl_ zones, and a screenshots table pairing the base and
  opt shots by segment (the seg the runner matched via the "[pip_bench] screenshot
  seg=<i> attempt=<a> requested" log lines; on segments are 1, 3, 5; files copied into
  docs/optimization/screens/ with a tag prefix; missing ones marked "(missing)"). Manifests
  whose screenshots are a plain file list (runner found no request lines) are paired by order
  instead and the report says so. Prints the verdict line.

  Verdict: "inconclusive" with the reason unless both runs' cost rows exist and have valid=1;
  otherwise the threshold is noise_base + noise_opt: d > threshold -> better,
  d < -threshold -> worse, else "no measurable change". A missing or null summary CSV (the
  report shows "(missing)" for it) or a missing cost row (e.g. an aborted run) does not abort
  the report - the verdict is "inconclusive" and the rest of the report is written where data
  exists.

  Tracy csvexport times are in nanoseconds; the script converts to ms. The CPU CSV parser is
  header-driven (columns matched by name from the real csvexport header
  "name,src_file,src_line,total_ns,total_perc,counts,mean_ns,min_ns,max_ns,std_ns").

.EXAMPLE
  pwsh tools\compare_scope_bench.ps1 -Install E:\Gry\OGSR-GA
  pwsh tools\compare_scope_bench.ps1 -Install E:\Gry\OGSR-GA -BaseRun <manifest.json> -OptRun <manifest.json>
#>
[CmdletBinding()]
param(
    # Game install whose _appdata_\logs holds the run manifests. Pass -Install or set $env:OGSR_TEST_INSTALL.
    [string]$Install = $(if ($env:OGSR_TEST_INSTALL) { $env:OGSR_TEST_INSTALL } else { '' }),
    # Results markdown to write.
    [string]$Out = 'docs\SCOPE_OPTIMIZATION_RESULTS.md',
    # Explicit run manifests (pip_run_<tag>_<time>.json). Default: newest per variant in the logs dir.
    [string]$BaseRun,
    [string]$OptRun,
    # Explicit -Ablate manifests from one batch. Use an all-on -OptRun as the control.
    [string[]]$AblationRuns
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

function Info($msg) { Write-Host "  $msg" }

# Leaf of a path that may be null/missing (a null summary_csv must not throw here): "(missing)".
function Leaf($p) { if ($p) { Split-Path -Leaf $p } else { '(missing)' } }

if (-not $Install) { throw 'No test install specified. Pass -Install <game folder> or set $env:OGSR_TEST_INSTALL.' }
$Install = (Resolve-Path -LiteralPath $Install).Path
$logsDir = Join-Path $Install '_appdata_\logs'
if (-not (Test-Path -LiteralPath $logsDir)) { throw "No logs dir: $logsDir" }
if (-not (Test-Path -LiteralPath (Join-Path $repo 'docs\optimization'))) { throw "Missing $(Join-Path $repo 'docs\optimization')" }
$Out = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $repo ($Out -replace '/', '\') }

# --- run manifests -----------------------------------------------------------------------------------------------

# Default run per variant: newest manifest whose exe_variant matches AND whose ablation_cvar
# is null. The filename glob alone would also match ablation runs (pip_run_opt_no_*.json), so
# a newer ablation could silently replace the normal opt run (R11).
function Get-NewestManifest([string]$Variant) {
    Get-ChildItem -LiteralPath $logsDir -Filter 'pip_run_*.json' -File |
        Where-Object {
            try { $m = Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json } catch { return $false }
            if ("$($m.exe_variant)" -ne $Variant) { return $false }
            if ($null -ne $m.ablation_cvar -and "$($m.ablation_cvar)" -ne '') { return $false }
            return $true
        } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
$manBasePath = if ($BaseRun) { $BaseRun } else { Get-NewestManifest 'base' }
$manOptPath  = if ($OptRun)  { $OptRun  } else { Get-NewestManifest 'opt'  }
if (-not $manBasePath) { throw "No pip_run_base_*.json in $logsDir - run run_scope_bench.ps1 -Exe base first." }
if (-not $manOptPath)  { throw "No pip_run_opt_*.json in $logsDir - run run_scope_bench.ps1 -Exe opt first." }

function Read-Manifest([string]$Path, [string]$Variant) {
    if (-not (Test-Path -LiteralPath $Path)) { throw "Run manifest not found: $Path" }
    $m = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    # a missing summary/frame CSV is a warning, not an error (R14): the report is still written
    foreach ($f in 'summary_csv', 'frame_csv') {
        if (-not $m.$f) { Info "WARNING: $Variant manifest $Path lists no $f" }
        elseif (-not (Test-Path -LiteralPath $m.$f)) { Info "WARNING: $Variant manifest $Path lists $f=$($m.$f) which does not exist on disk" }
    }
    Info "$Variant manifest: $Path (tag=$($m.tag), game_exit_code=$($m.game_exit_code))"
    return $m
}
$manBase = Read-Manifest $manBasePath 'base'
$manOpt  = Read-Manifest $manOptPath  'opt'

# --- summary CSVs ------------------------------------------------------------------------------------------------

# R14: a missing summary or a missing row (e.g. an aborted run without a cost row) must not
# abort compare; the row is null, the verdict becomes "inconclusive" with the reason, and the
# rest of the report is written where data exists.
function Get-SummaryRows([string]$CsvPath) {
    if (-not $CsvPath -or -not (Test-Path -LiteralPath $CsvPath)) { return $null }
    return @(Import-Csv -LiteralPath $CsvPath)
}
function Get-Row($rows, [string]$RowName) {
    if (-not $rows) { return $null }
    return @($rows | Where-Object { $_.row -eq $RowName }) | Select-Object -First 1
}

$sumBase = $manBase.summary_csv; $sumOpt = $manOpt.summary_csv
$rowsBase = Get-SummaryRows $sumBase
$rowsOpt  = Get-SummaryRows $sumOpt
$base = @{ off = Get-Row $rowsBase 'off'; on = Get-Row $rowsBase 'on'; cost = Get-Row $rowsBase 'cost' }
$opt  = @{ off = Get-Row $rowsOpt  'off'; on = Get-Row $rowsOpt  'on'; cost = Get-Row $rowsOpt  'cost' }
$summaryProblems = @()
if (-not $rowsBase) { $summaryProblems += "base: no readable summary CSV ($(Leaf $sumBase))" }
elseif (-not $base.cost) { $summaryProblems += 'base: summary CSV has no cost row (aborted run?)' }
if (-not $rowsOpt) { $summaryProblems += "opt: no readable summary CSV ($(Leaf $sumOpt))" }
elseif (-not $opt.cost) { $summaryProblems += 'opt: summary CSV has no cost row (aborted run?)' }
foreach ($p in $summaryProblems) { Info "WARNING: $p" }

# --- tracy exports (from the manifest paths only) ----------------------------------------------------------------
# CPU export: header "name,src_file,src_line,total_ns,total_perc,counts,mean_ns,min_ns,max_ns,std_ns"
# GPU export (-g): header "name,src_file,Time from start of program,GPU execution time", one row
# per event; mean per zone name is aggregated here. Both converted ns -> ms.

# tracy-csvexport does not quote fields, and zone names can contain commas (C++ templates,
# e.g. "xr_fixed_map<float,...>::resize"). The name is always column 0 and no other column
# contains a comma, so merge the surplus leading pieces back into the name.
function Split-TracyRow([string]$Line, [int]$ColumnCount) {
    $cols = $Line -split ','
    $extra = $cols.Count - $ColumnCount
    if ($extra -le 0) { return ,$cols }
    $name = ($cols[0..$extra]) -join ','
    return ,(@($name) + $cols[($extra + 1)..($cols.Count - 1)])
}

function Get-CpuZoneMeans([string]$CsvPath) {
    if (-not $CsvPath -or -not (Test-Path -LiteralPath $CsvPath)) { return $null }
    Info "tracy cpu csv: $CsvPath"
    $lines = [System.IO.File]::ReadAllLines($CsvPath)
    if ($lines.Count -lt 2) { return $null }
    $header = $lines[0] -split ','
    $nameIdx = [array]::IndexOf($header, 'name')
    $meanIdx = [array]::IndexOf($header, 'mean_ns')
    if ($nameIdx -lt 0 -or $meanIdx -lt 0) { throw "Unexpected tracy CPU CSV header (need name/mean_ns): $($lines[0])" }
    $result = @{}
    foreach ($line in $lines[1..($lines.Count - 1)]) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $cols = Split-TracyRow $line $header.Count
        if ($cols.Count -le [Math]::Max($nameIdx, $meanIdx)) { continue }
        $name = $cols[$nameIdx].Trim().Trim('"')
        $ns = [double]::Parse($cols[$meanIdx].Trim().Trim('"'), [System.Globalization.CultureInfo]::InvariantCulture)
        $result[$name] = $ns / 1e6
    }
    return $result
}

function Get-GpuZoneMeans([string]$CsvPath) {
    if (-not $CsvPath -or -not (Test-Path -LiteralPath $CsvPath)) { return $null }
    Info "tracy gpu csv: $CsvPath"
    $lines = [System.IO.File]::ReadAllLines($CsvPath)
    if ($lines.Count -lt 2) { return $null }
    $header = $lines[0] -split ','
    $nameIdx = [array]::IndexOf($header, 'name')
    $execIdx = [array]::IndexOf($header, 'GPU execution time')
    if ($nameIdx -lt 0 -or $execIdx -lt 0) { throw "Unexpected tracy GPU CSV header (need name and 'GPU execution time'): $($lines[0])" }
    $sum = @{}; $cnt = @{}
    foreach ($line in $lines[1..($lines.Count - 1)]) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        $cols = Split-TracyRow $line $header.Count
        if ($cols.Count -le [Math]::Max($nameIdx, $execIdx)) { continue }
        $name = $cols[$nameIdx].Trim().Trim('"')
        $ns = [double]::Parse($cols[$execIdx].Trim().Trim('"'), [System.Globalization.CultureInfo]::InvariantCulture)
        if (-not $sum.ContainsKey($name)) { $sum[$name] = 0.0; $cnt[$name] = 0 }
        $sum[$name] += $ns; $cnt[$name]++
    }
    $result = @{}
    foreach ($k in $sum.Keys) { $result[$k] = ($sum[$k] / $cnt[$k]) / 1e6 }
    return $result
}

# R11/R12: consume a tracy export only if the manifest records it (the run script records a
# path only when the file exists and the exporter exited 0). A failed/null export is skipped
# and reported as "Tracy data missing for <run>: <reason>".
$tracyNotes = @()
function Get-TracyData($m, [string]$Kind) {
    $path = $m."tracy_${Kind}_csv"
    if ($path -and (Test-Path -LiteralPath $path)) {
        $zones = if ($Kind -eq 'cpu') { Get-CpuZoneMeans $path } else { Get-GpuZoneMeans $path }
        if ($null -ne $zones) { return @{ zones = $zones; note = $null } }
        return @{ zones = $null; note = "$Kind export $path has no data rows" }
    }
    $reason = $m."tracy_${Kind}_reason"
    if (-not $reason) {
        $code = $m."${Kind}_export_code"
        if ($null -ne $code) { $reason = "$Kind export exit code $code" }
        else { $reason = "no $Kind export recorded in the manifest" }
    }
    return @{ zones = $null; note = $reason }
}
$r = Get-TracyData $manBase 'cpu'; $cpuBase = $r.zones; if ($r.note) { $tracyNotes += "Tracy data missing for base (tag $($manBase.tag)): $($r.note)" }
$r = Get-TracyData $manOpt  'cpu'; $cpuOpt  = $r.zones; if ($r.note) { $tracyNotes += "Tracy data missing for opt (tag $($manOpt.tag)): $($r.note)" }
$r = Get-TracyData $manBase 'gpu'; $gpuBase = $r.zones; if ($r.note) { $tracyNotes += "Tracy data missing for base (tag $($manBase.tag)): $($r.note)" }
$r = Get-TracyData $manOpt  'gpu'; $gpuOpt  = $r.zones; if ($r.note) { $tracyNotes += "Tracy data missing for opt (tag $($manOpt.tag)): $($r.note)" }
foreach ($n in $tracyNotes) { Info "WARNING: $n" }

function Merge-Zones($a, $b) {
    $r = @{}
    if ($a) { foreach ($k in $a.Keys) { $r[$k] = $true } }
    if ($b) { foreach ($k in $b.Keys) { $r[$k] = $true } }
    return $r.Keys
}
function Get-ZoneMs($zones, [string]$Name) {
    if ($zones -and $zones.ContainsKey($Name)) { return $zones[$Name] }
    return $null
}

# --- screenshots listed in the manifests -------------------------------------------------------------------------

$screensDst = Join-Path $repo 'docs\optimization\screens'
New-Item -ItemType Directory -Force -Path $screensDst | Out-Null

# A manifest screenshot entry is either {seg, attempt, file} (the runner matched the engine's
# "[pip_bench] screenshot seg=<i> attempt=<a> requested" log lines) or a plain path string
# (fallback: no request lines were logged).
function Get-ShotFile($s) {
    if ($null -eq $s) { return $null }
    if ($s -is [string]) { return $s }
    if ($null -ne $s.PSObject.Properties['file']) { return "$($s.file)" }
    return $null
}
function Get-ShotSeg($s) {
    if ($null -ne $s -and $null -ne $s.PSObject.Properties['seg'] -and $null -ne $s.seg) { return [int]$s.seg }
    return $null
}

function Copy-RunScreenshots($manifest, [string]$Tag) {
    $copied = @()
    foreach ($s in @($manifest.screenshots)) {
        $file = Get-ShotFile $s
        if ($file -and (Test-Path -LiteralPath $file)) {
            $name = Split-Path -Leaf $file
            $dst = Join-Path $screensDst "${Tag}_$name"
            Copy-Item -LiteralPath $file $dst -Force
            $copied += [pscustomobject]@{ seg = (Get-ShotSeg $s); path = [IO.Path]::GetRelativePath((Split-Path -Parent $Out), $dst).Replace('\', '/') }
        }
    }
    return $copied
}
$shotsBase = Copy-RunScreenshots $manBase 'base'
$shotsOpt  = Copy-RunScreenshots $manOpt  'opt'

# --- numbers -----------------------------------------------------------------------------------------------------

function F($x) { if ($null -eq $x -or "$x" -eq '') { '-' } else { [double]$x } }
function ToDouble($x) {
    $d = 0.0
    if ($null -ne $x -and [double]::TryParse("$x", [System.Globalization.NumberStyles]::Float, [System.Globalization.CultureInfo]::InvariantCulture, [ref]$d)) { return $d }
    return $null
}
function R3($x) { if ($null -eq $x) { '-' } else { [Math]::Round([double]$x, 3) } }
function RowField($row, [string]$Field) { if ($row) { "$($row.$Field)" } else { 'missing' } }

$costBase = if ($base.cost) { ToDouble $base.cost.mean_ms } else { $null }
$noiseBase = if ($base.cost) { ToDouble $base.cost.p95_ms } else { $null }
$costOpt  = if ($opt.cost)  { ToDouble $opt.cost.mean_ms }  else { $null }
$noiseOpt  = if ($opt.cost)  { ToDouble $opt.cost.p95_ms }  else { $null }
if ($base.cost -and $null -eq $costBase) { $summaryProblems += 'base: cost row mean_ms is not numeric' }
if ($opt.cost  -and $null -eq $costOpt)  { $summaryProblems += 'opt: cost row mean_ms is not numeric' }
if ($base.cost -and $null -eq $noiseBase) { $summaryProblems += 'base: cost row p95_ms (noise band) is not numeric' }
if ($opt.cost  -and $null -eq $noiseOpt)  { $summaryProblems += 'opt: cost row p95_ms (noise band) is not numeric' }
$d = if ($null -ne $costBase -and $null -ne $costOpt) { $costBase - $costOpt } else { $null }
$threshold = if ($null -ne $noiseBase -and $null -ne $noiseOpt) { $noiseBase + $noiseOpt } else { $null } # R14
$pct = if ($null -ne $d -and $null -ne $costBase -and $costBase -ne 0) { 100.0 * $d / $costBase } else { $null }
$validBase = ($null -ne $base.cost -and (ToDouble $base.cost.valid) -eq 1)
$validOpt  = ($null -ne $opt.cost  -and (ToDouble $opt.cost.valid)  -eq 1)
if ($null -ne $base.cost -and -not $validBase) { $summaryProblems += "base: cost row valid=$(RowField $base.cost 'valid') (run not complete)" }
if ($null -ne $opt.cost  -and -not $validOpt)  { $summaryProblems += "opt: cost row valid=$(RowField $opt.cost 'valid') (run not complete)" }
# R14: inconclusive unless both runs' cost rows exist and have valid=1
$verdict = if ($summaryProblems.Count -gt 0) { 'inconclusive' }
    elseif ($d -gt $threshold) { 'better' }
    elseif ($d -lt -$threshold) { 'worse' }
    else { 'no measurable change' }
$verdictReason = if ($summaryProblems.Count -gt 0) { $summaryProblems -join '; ' } else { $null }

$passCpuBase = Get-ZoneMs $cpuBase 'pip_scope_pass'; $passCpuOpt = Get-ZoneMs $cpuOpt 'pip_scope_pass'
$renderGpuBase = Get-ZoneMs $gpuBase 'pip_render';  $renderGpuOpt = Get-ZoneMs $gpuOpt 'pip_render'

# --- markdown ----------------------------------------------------------------------------------------------------

function Ms($x) { if ($null -eq $x -or "$x" -eq '') { '-' } else { '{0:F3}' -f [double]$x } }
function Get-AblationTable {
    if (-not $AblationRuns) { return }
    $overrides = @($manOpt.variant_lines | Where-Object { $_ })
    if ($manOpt.ablation_cvar -or ($overrides -notmatch '^r_3dss_pip_opt_\w+ 1$') -or $manOpt.exe_variant -ne 'opt' -or
        $manOpt.game_exit_code -ne 0 -or -not $validOpt -or $null -eq $costOpt -or $null -eq $noiseOpt) {
        throw 'Ablation needs a completed all-on opt control.'
    }
    '## One option disabled per run'
    ''
    'Delta = cost with the option disabled minus control cost. Positive values favour enabling it. The threshold sums both noise bands. Effects overlap.'
    ''
    '| Disabled | Off FPS | On FPS | pip_render GPU ms | Cost ms | Noise ms | Delta ms | Threshold ms | Effect of enabling | Manifest |'
    '|---|---:|---:|---:|---:|---:|---:|---:|---|---|'
    $seen = @{}
    foreach ($path in $AblationRuns) {
        $m = Read-Manifest $path 'ablation'
        $name = $m.ablation_cvar
        if ($name -notmatch '^r_3dss_pip_opt_\w+$' -or $seen[$name] -or $m.exe_variant -ne 'opt' -or
            !$m.exe_hash -or $m.exe_hash -ne $manOpt.exe_hash -or $m.save -ne $manOpt.save) {
            throw "Duplicate or incompatible ablation: $path"
        }
        $seen[$name] = $true
        if ($overrides.Count -and "$name 1" -notin $overrides) {
            throw "Control missing $name 1"
        }
        $rows = Get-SummaryRows $m.summary_csv
        $cost = Get-Row $rows 'cost'
        $off = Get-Row $rows 'off'
        $on = Get-Row $rows 'on'
        $value = ToDouble $cost.mean_ms
        $noise = ToDouble $cost.p95_ms
        $delta = $limit = $null
        $effect = 'inconclusive'
        if ($m.game_exit_code -eq 0 -and $cost.valid -eq '1' -and $cost.tag -eq $m.tag -and
            $null -ne $value -and $null -ne $noise) {
            $delta = $value - $costOpt
            $limit = $noise + $noiseOpt
            $effect = if ($delta -gt $limit) { 'faster' } elseif ($delta -lt -$limit) { 'slower' } else { 'within noise' }
        }
        $gpu = Get-GpuZoneMeans $m.tracy_gpu_csv
        $pass = Get-ZoneMs $gpu 'pip_render'
        "| $($name -replace '^r_3dss_pip_opt_', '') | $(F $off.avg_fps) | $(F $on.avg_fps) | $(Ms $pass) | $(Ms $value) | $(Ms $noise) | $(Ms $delta) | $(Ms $limit) | $effect | $(Leaf $path) |"
    }
    ''
}
function ZoneTable($prefixes) {
    $names = @(Merge-Zones $cpuBase $cpuOpt) + @(Merge-Zones $gpuBase $gpuOpt)
    $rows = ($names | Where-Object { $n = $_; $prefixes | Where-Object { $n.StartsWith($_, [System.StringComparison]::Ordinal) } } |
        Sort-Object -Unique | ForEach-Object {
            $cpuB = Get-ZoneMs $cpuBase $_; $cpuO = Get-ZoneMs $cpuOpt $_
            $gpuB = Get-ZoneMs $gpuBase $_; $gpuO = Get-ZoneMs $gpuOpt $_
            "| $_ | $(Ms $cpuB) | $(Ms $cpuO) | $(Ms $gpuB) | $(Ms $gpuO) |"
        })
    if (-not $rows) { return '_none_' }
    return ($rows -join "`n")
}
$pipTable  = ZoneTable @('pip_')   # PiP-pass zones: the main sub-zone table
$mainTable = ZoneTable @('rr_', 'rl_')

# Side-by-side table: base and opt screenshots paired by segment (the bench shoots at the end
# of each on segment: 1, 3, 5). The runner tags each screenshot with its seg via the
# "[pip_bench] screenshot seg=<i> attempt=<a> requested" lines in the game log; manifests that
# carry a plain file list (no request lines) are paired by order here and the report says so.
$pairedMode = (@($shotsBase) + @($shotsOpt) | Where-Object { $null -ne $_.seg } | Select-Object -First 1) -ne $null
$shotRows = @()
if ($pairedMode) {
    $segs = @(@($shotsBase) + @($shotsOpt) | ForEach-Object { $_.seg } | Where-Object { $null -ne $_ } | Sort-Object -Unique)
    foreach ($seg in $segs) {
        $label = "on-segment $seg"
        $b = @($shotsBase | Where-Object { $_.seg -eq $seg }) | Select-Object -First 1
        $o = @($shotsOpt  | Where-Object { $_.seg -eq $seg }) | Select-Object -First 1
        $bCell = if ($b) { "![$label base](<$($b.path)>)" } else { '(missing)' }
        $oCell = if ($o) { "![$label opt](<$($o.path)>)"  } else { '(missing)' }
        $shotRows += "| $label | $bCell | $oCell |"
    }
    $pairNote = 'Paired by segment via the `[pip_bench] screenshot seg=... attempt=... requested` lines in the run log (last attempt per segment).'
} else {
    $onSegLabels = @('on-segment 1', 'on-segment 3', 'on-segment 5')
    $shotMax = [Math]::Max(@($shotsBase).Count, @($shotsOpt).Count)
    for ($i = 0; $i -lt $shotMax; $i++) {
        $label = if ($i -lt $onSegLabels.Count) { $onSegLabels[$i] } else { "shot $($i + 1)" }
        $b = if ($i -lt @($shotsBase).Count) { "![$label base](<$($shotsBase[$i].path)>)" } else { '(missing)' }
        $o = if ($i -lt @($shotsOpt).Count)  { "![$label opt](<$($shotsOpt[$i].path)>)"  } else { '(missing)' }
        $shotRows += "| $label | $b | $o |"
    }
    $pairNote = 'No `[pip_bench] screenshot seg=... requested` lines were found in the run log - fell back to pairing by order.'
}
$shotsMd = if ($shotRows) {
    "Screenshots are taken at the end of each PiP-on segment (1, 3, 5). $pairNote`n`n| On-segment | base | opt |`n|---|---|---|`n" + ($shotRows -join "`n")
} else {
    'No screenshots recorded in either manifest.'
}
$tracyMd = if ($tracyNotes) { ($tracyNotes | ForEach-Object { "- $_" }) -join "`n" }
    else { '- both runs have CPU and GPU exports (see the zone tables below)' }
$md = @"
# PiP scope optimization results

Generated $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') by tools\compare_scope_bench.ps1.

- base manifest: ``$(Split-Path -Leaf $manBasePath)`` (summary ``$(Leaf $sumBase)``, game exit code $($manBase.game_exit_code))
- opt manifest:  ``$(Split-Path -Leaf $manOptPath)`` (summary ``$(Leaf $sumOpt)``, game exit code $($manOpt.game_exit_code))
- tracy zone times are tracy-csvexport means, converted from ns to ms (CPU: mean_ns column; GPU: per-event export aggregated per zone name).
$(if ($summaryProblems) { "- data problems: $($summaryProblems -join '; ')`n" })
## Tracy data

$tracyMd

| Exe | PiP | Avg FPS | 1% low | Frame time mean / p95 | PiP CPU (QPC) | pip_scope_pass CPU | pip_render GPU |
|---|---|---:|---:|---:|---:|---:|---:|
| base | off | $(F $base.off.avg_fps) | $(F $base.off.low1_fps) | $(Ms $base.off.mean_ms) / $(Ms $base.off.p95_ms) | - | - | - |
| base | on  | $(F $base.on.avg_fps)  | $(F $base.on.low1_fps)  | $(Ms $base.on.mean_ms) / $(Ms $base.on.p95_ms)  | $(Ms $base.on.pip_cpu_ms) | $(Ms $passCpuBase) | $(Ms $renderGpuBase) |
| opt  | off | $(F $opt.off.avg_fps)  | $(F $opt.off.low1_fps)  | $(Ms $opt.off.mean_ms) / $(Ms $opt.off.p95_ms)  | - | - | - |
| opt  | on  | $(F $opt.on.avg_fps)   | $(F $opt.on.low1_fps)   | $(Ms $opt.on.mean_ms) / $(Ms $opt.on.p95_ms)   | $(Ms $opt.on.pip_cpu_ms)  | $(Ms $passCpuOpt)  | $(Ms $renderGpuOpt)  |

PiP cost (on - off frame time mean): base $(Ms $costBase) ms, opt $(Ms $costOpt) ms, change $(if ($null -ne $pct) { "$([Math]::Round($pct, 1)) %" } else { '-' }).
Noise band (max segment-mean range, on and off): base $(Ms $noiseBase) ms, opt $(Ms $noiseOpt) ms. Verdict threshold = noise_base + noise_opt = $(R3 $threshold) ms.
cost row: frames = valid off segments, discarded = valid on segments. base cost row valid=$(RowField $base.cost 'valid') (frames=$(RowField $base.cost 'frames'), discarded=$(RowField $base.cost 'discarded')), opt cost row valid=$(RowField $opt.cost 'valid') (frames=$(RowField $opt.cost 'frames'), discarded=$(RowField $opt.cost 'discarded')).
Discarded frames: base off=$(RowField $base.off 'discarded') on=$(RowField $base.on 'discarded'), opt off=$(RowField $opt.off 'discarded') on=$(RowField $opt.on 'discarded').

$((Get-AblationTable) -join "`n")
## PiP-pass sub-zones (mean ms, base vs opt)

| Zone | CPU base | CPU opt | GPU base | GPU opt |
|---|---:|---:|---:|---:|
$pipTable

## Main-pass sub-zones (mean ms, base vs opt)

| Zone | CPU base | CPU opt | GPU base | GPU opt |
|---|---:|---:|---:|---:|
$mainTable

## Screenshots

$shotsMd

## Verdict

$verdict$(if ($verdictReason) { " - reason: $verdictReason" } else { " (d = cost_base - cost_opt = $(R3 $d) ms, threshold = noise_base + noise_opt = $(R3 $threshold) ms)" }) (cost rows valid: base=$(RowField $base.cost 'valid') opt=$(RowField $opt.cost 'valid'))
"@

[System.IO.File]::WriteAllText($Out, $md.ReplaceLineEndings("`r`n"), [System.Text.Encoding]::UTF8)
Info "Wrote $Out"
$verdictLine = "Verdict: $verdict"
if ($verdictReason) { $verdictLine += " - $verdictReason" }
else { $verdictLine += " (d=$(R3 $d) ms, threshold=$(R3 $threshold) ms)" }
Write-Host "`n$verdictLine" -ForegroundColor Green
