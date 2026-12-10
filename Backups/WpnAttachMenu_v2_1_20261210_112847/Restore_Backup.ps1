# Restore_Backup.ps1 - Przywraca stan sprzed aktualizacji WpnAttachMenu v2.1 (20261210_112847)
$ErrorActionPreference = "Stop"
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
Copy-Item -LiteralPath (Join-Path $src "_custom_ext.script") -Destination "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\scripts\_custom_ext.script" -Force
if (Test-Path -LiteralPath (Join-Path $src "wpn_attach_menu.script")) { Copy-Item -LiteralPath (Join-Path $src "wpn_attach_menu.script") -Destination "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\scripts\wpn_attach_menu.script" -Force }
if (Test-Path -LiteralPath (Join-Path $src "wpn_attach_menu.ltx"))    { Copy-Item -LiteralPath (Join-Path $src "wpn_attach_menu.ltx")    -Destination "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\config\misc\wpn_attach_menu.ltx" -Force }
Write-Host "[OK] Przywrocono backup sprzed WpnAttachMenu v2.1 (20261210_112847)." -ForegroundColor Yellow