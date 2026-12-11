# Update_CrysisPose_v2_2.ps1
# Minimalna korekta domyslnej pozycji broni w player_hud.cpp (1 plik),
# zeby caly gumowy okular lunety (np. PSO-1) miescil sie z zapasem po prawej krawedzi ekranu:
#   g_attach_pose_x: 0.06 -> 0.00  (lekkie przesuniecie w lewo, ~9-10% ekranu)
#   g_attach_pose_z: 0.22 -> 0.26  (minimalne wysuniecie do przodu)

$ErrorActionPreference = "Stop"

$repo = "C:\Users\Maarten\OGSR-Fork"
$file = Join-Path $repo "ogsr_engine\xrGame\player_hud.cpp"
if (-not (Test-Path -LiteralPath $file)) { throw "Brak pliku: $file" }

$enc  = [System.Text.Encoding]::GetEncoding(28591)
$text = [System.IO.File]::ReadAllText($file, $enc)
$eol  = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }

$find = (@'
float g_attach_pose_x{0.06f};
float g_attach_pose_y{0.09f};
float g_attach_pose_z{0.22f};
'@) -replace "`r?`n", $eol

$repl = (@'
float g_attach_pose_x{0.00f};
float g_attach_pose_y{0.09f};
float g_attach_pose_z{0.26f};
'@) -replace "`r?`n", $eol

$idx = $text.IndexOf($find, [System.StringComparison]::Ordinal)
if ($idx -lt 0) {
    throw "Nie znaleziono domyslnych wartosci v2.1 (0.06 / 0.09 / 0.22) w player_hud.cpp."
}

$stamp     = Get-Date -Format "yyyyMMdd_HHmmss"
$backupDir = Join-Path $repo ("Backups\CrysisPose_v2_2_" + $stamp)
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null
Copy-Item -LiteralPath $file -Destination (Join-Path $backupDir "player_hud.cpp") -Force
Write-Host "[BACKUP] Zapisano w: $backupDir" -ForegroundColor Cyan

$newText = $text.Substring(0, $idx) + $repl + $text.Substring($idx + $find.Length)
[System.IO.File]::WriteAllText($file, $newText, $enc)
Write-Host "[OK] Zaktualizowano domyslna pozycje w player_hud.cpp (x=0.00, y=0.09, z=0.26)" -ForegroundColor Green
Write-Host "Skompiluj w Visual Studio 2022 (Ctrl+Shift+B) i podmien XR_3DA.exe." -ForegroundColor Cyan
