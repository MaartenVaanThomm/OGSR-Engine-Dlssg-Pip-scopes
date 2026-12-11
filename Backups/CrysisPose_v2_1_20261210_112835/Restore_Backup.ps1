# Restore_Backup.ps1 - Cofniecie aktualizacji C++ v2.1 (20261210_112835)
$ErrorActionPreference = "Stop"
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
$dst = "C:\Users\Maarten\OGSR-Fork"
Get-ChildItem -LiteralPath $src -Recurse -File | Where-Object { $_.Name -ne "Restore_Backup.ps1" } | ForEach-Object {
    $rel = $_.FullName.Substring($src.Length + 1)
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $dst $rel) -Force
    Write-Host "[RESTORE] $rel" -ForegroundColor Green
}
Write-Host "Przywrocono 3 pliki C++ sprzed aktualizacji v2.1 (20261210_112835)." -ForegroundColor Yellow