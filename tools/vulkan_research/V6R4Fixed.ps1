#Requires -Version 7.0
# The V6 role r4-fixed: R4 with one corrected line in accum_base.ps, swapped into the play folder for one run.
# Dot-sourced by the cycle 2 capture launchers; its SHA-256 is pinned with theirs (launcher_sha256).
# The corrected shader is made from the installed one, in a test folder; it is in no package and not in Git.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E

$V6R4Shadows = 'accum_omni_normal', 'accum_spot_normal', 'accum_spot_fullsize'
$V6R4Line = 's = shadow(PS);'
$V6R4Corrected = 's = PS.w > 0 ? shadow(PS) : 1.h;'
$V6R4TestFile = 'accum_base.R4_ONE_LINE_CORRECTED_TEST_ONLY.ps'

function Get-V6R4Paths([string]$Play) {
    @{
        Shader = "$Play\gamedata\shaders\r3\accum_base.ps"
        Cache  = "$Play\_appdata_\shaders_cache"
        Aside  = "$Play\_appdata_\shaders_cache.r4fixed-set-aside"
        Backup = "$Play\_appdata_\accum_base.ps.r4fixed-original"
        Marker = "$Play\_appdata_\r4fixed-not-restored.json"
    }
}

function Get-V6R4Sha([string]$Path) { (Get-FileHash -LiteralPath $Path).Hash.ToLowerInvariant() }

# Every file of the install's gamedata and shader cache. The view's placement override is the launcher's own.
function Get-V6R4Snapshot([string]$Play) {
    $override = [IO.Path]::GetFullPath("$Play\gamedata\scripts\bind_stalker.script")
    @(Get-ChildItem -LiteralPath "$Play\gamedata", (Get-V6R4Paths $Play).Cache -Recurse -File |
            Where-Object FullName -NE $override | Sort-Object FullName |
            ForEach-Object { "$(Get-V6R4Sha $_.FullName)  $($_.FullName)" })
}

# Refuses every run, of any role, in an install that holds anything of an r4-fixed run.
function Assert-V6R4Clean([string]$Play, $Pins) {
    $p = Get-V6R4Paths $Play
    foreach ($left in $p.Marker, $p.Aside, $p.Backup) {
        if (Test-Path -LiteralPath $left) { throw "an r4-fixed run was not restored: $left exists" }
    }
    if ((Get-V6R4Sha $p.Shader) -ne $Pins.accum_base_sha256) { throw "$($p.Shader) is not the pinned shipped shader" }
    foreach ($name in $V6R4Shadows) {
        foreach ($blob in @(Get-ChildItem -LiteralPath "$($p.Cache)\$name.ps" -File -ErrorAction SilentlyContinue)) {
            if ((Get-V6R4Sha $blob.FullName) -ne $Pins.shadow_blob_sha256.$name) {
                throw "$($blob.FullName) is not the pinned shipped blob"
            }
        }
    }
}

# Makes the corrected test file, sets the shader cache aside and swaps the shader in. The marker is written
# first, so a killed launcher leaves the install refused.
function Enter-V6R4Fixed([string]$Play, $Pins, [string]$TestDir) {
    Assert-V6R4Clean $Play $Pins
    $p = Get-V6R4Paths $Play
    if (-not (Test-Path -LiteralPath $p.Cache)) { throw "$($p.Cache) not found" }
    $latin = [Text.Encoding]::Latin1
    $text = [IO.File]::ReadAllText($p.Shader, $latin)
    $count = [regex]::Matches($text, [regex]::Escape($V6R4Line)).Count
    if ($count -ne 1) { throw "$($p.Shader) has the shadow line $count times, want 1" }
    New-Item -ItemType Directory -Force $TestDir | Out-Null
    $fixed = Join-Path $TestDir $V6R4TestFile
    [IO.File]::WriteAllText($fixed, $text.Replace($V6R4Line, $V6R4Corrected), $latin)
    if ((Get-V6R4Sha $fixed) -ne $Pins.accum_base_fixed_sha256) { throw "$fixed is not the pinned corrected shader" }
    ConvertTo-Json @(Get-V6R4Snapshot $Play) | Set-Content -LiteralPath $p.Marker
    Copy-Item -LiteralPath $p.Shader -Destination $p.Backup
    Move-Item -LiteralPath $p.Cache -Destination $p.Aside
    Copy-Item -LiteralPath $fixed -Destination $p.Shader -Force
}

# Puts the shader and the cache back and compares the install with the snapshot; on any difference the marker
# stays and every later run is refused. Does nothing without a marker, so it is safe in a finally block.
# $Keep: where the cache the corrected run built goes (a new folder); without it that cache is deleted.
function Exit-V6R4Fixed([string]$Play, [string]$Keep) {
    $p = Get-V6R4Paths $Play
    if (-not (Test-Path -LiteralPath $p.Marker)) { return }
    if (Test-Path -LiteralPath $p.Backup) { Copy-Item -LiteralPath $p.Backup -Destination $p.Shader -Force }
    if (Test-Path -LiteralPath $p.Aside) {
        if (Test-Path -LiteralPath $p.Cache) {
            if ($Keep -and -not (Test-Path -LiteralPath $Keep)) { Move-Item -LiteralPath $p.Cache -Destination $Keep }
            else { Remove-Item -LiteralPath $p.Cache -Recurse -Force }
        }
        Move-Item -LiteralPath $p.Aside -Destination $p.Cache
    }
    $before = @(Get-Content -LiteralPath $p.Marker -Raw | ConvertFrom-Json)
    $differ = @(Compare-Object $before @(Get-V6R4Snapshot $Play))
    if ($differ) {
        throw "the install differs after the r4-fixed run: $(($differ | Select-Object -First 3).InputObject -join '; ')"
    }
    Remove-Item -LiteralPath $p.Backup -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $p.Marker -Force
}

# After the game has exited and before the run is checked: the shadow blobs it ran with, added to hashes.json.
# For r4-fixed call it before Exit-V6R4Fixed, while the cache of the corrected shader is still in place.
function Add-V6R4Blobs([string]$OutDir, [string]$Play) {
    $p = Get-V6R4Paths $Play
    $entries = @(Get-Content -LiteralPath "$OutDir\hashes.json" -Raw | ConvertFrom-Json)
    foreach ($name in $V6R4Shadows) {
        $blob = @(Get-ChildItem -LiteralPath "$($p.Cache)\$name.ps" -File -ErrorAction SilentlyContinue)
        if ($blob.Count -ne 1) { throw "$($p.Cache)\$name.ps holds $($blob.Count) blobs, want 1" }
        # The text after the last dot is the scorer's name for the entry, so it differs per shader.
        $entries += [pscustomobject]@{ Path = "$($blob[0].FullName)#r4blob.$name"; Hash = (Get-FileHash -LiteralPath $blob[0].FullName).Hash }
    }
    ConvertTo-Json $entries | Set-Content -LiteralPath "$OutDir\hashes.json"
}
