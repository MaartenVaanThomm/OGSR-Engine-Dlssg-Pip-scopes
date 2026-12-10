# Restore_Backup.ps1 - Przywraca stan sprzed instalacji WpnAttachMenu (20261209_233631)
$ErrorActionPreference = "Stop"
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
Copy-Item -LiteralPath (Join-Path $src "_custom_ext.script") -Destination "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\scripts\_custom_ext.script" -Force
if (Test-Path -LiteralPath "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\scripts\wpn_attach_menu.script") { Remove-Item -LiteralPath "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\scripts\wpn_attach_menu.script" -Force }
if (Test-Path -LiteralPath "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\config\misc\wpn_attach_menu.ltx") { Remove-Item -LiteralPath "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl\gamedata\config\misc\wpn_attach_menu.ltx" -Force }
Write-Host "[OK] Przywrocono kopie zapasowa sprzed instalacji WpnAttachMenu (20261209_233631)." -ForegroundColor Yellow