@echo off
echo Podpinanie hooka wpn_attach_menu.start() w biezacym katalogu gry...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Hook_WpnAttachMenu.ps1" -GameRoot "%~dp0"
if errorlevel 1 (
    echo [BLAD] Nie udalo sie podpiac hooka. Sprawdz komunikat powyzej.
)
pause
