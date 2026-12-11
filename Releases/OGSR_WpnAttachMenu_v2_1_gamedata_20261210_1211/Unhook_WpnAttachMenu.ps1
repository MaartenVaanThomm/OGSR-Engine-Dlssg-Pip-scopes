# Unhook_WpnAttachMenu.ps1
# Usuwa linijke startowa wpn_attach_menu.start() z _custom_ext.script lub bind_stalker.script.

param(
    [string]$GameRoot = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($GameRoot)) {
    $GameRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
}
$GameRoot = $GameRoot.TrimEnd("\")
$scrDir   = Join-Path $GameRoot "gamedata\scripts"
$enc      = [System.Text.Encoding]::GetEncoding(28591)

$removed = 0
foreach ($fn in @("_custom_ext.script", "bind_stalker.script")) {
    $p = Join-Path $scrDir $fn
    if (-not (Test-Path -LiteralPath $p)) { continue }
    $text = [System.IO.File]::ReadAllText($p, $enc)
    if (-not $text.Contains("wpn_attach_menu.start()")) { continue }
    $eol = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
    $lines = $text -split "`r?`n"
    $filtered = @($lines | Where-Object { $_ -notmatch "wpn_attach_menu\.start\(\)" })
    [System.IO.File]::WriteAllText($p, ($filtered -join $eol), $enc)
    Write-Host "[OK] Usunieto hook wpn_attach_menu.start() z: $fn" -ForegroundColor Yellow
    $removed++
}

if ($removed -eq 0) {
    Write-Host "[INFO] Nie znaleziono aktywnego hooka wpn_attach_menu.start() w $scrDir" -ForegroundColor Cyan
}
