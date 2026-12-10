# Restore_Backup.ps1 - Cofniecie zmian C++ (Crysis 2 Pose + Walkable Menu z 20261210_105924)
$ErrorActionPreference = "Stop"
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
$dst = "C:\Users\Maarten\OGSR-Fork"
Get-ChildItem -LiteralPath $src -Recurse -File | Where-Object { $_.Name -ne "Restore_Backup.ps1" } | ForEach-Object {
    $rel = $_.FullName.Substring($src.Length + 1)
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $dst $rel) -Force
    Write-Host "[RESTORE] $rel" -ForegroundColor Green
}
Write-Host "Przywrocono 6 plikow C++ sprzed patcha CrysisPose (20261210_105924)." -ForegroundColor Yellow