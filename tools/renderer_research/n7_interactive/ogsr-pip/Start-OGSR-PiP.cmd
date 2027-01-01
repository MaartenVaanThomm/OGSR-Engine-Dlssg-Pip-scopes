@echo off
rem OGSR PiP Scopes native preview by GPT-6.3 Astra (Codex)
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
set "sys=%SystemRoot%\System32"
set "db=0 1 2 3 4 5 6 7 8 9 a b c d"
if not exist "%sys%\vcomp140.dll" goto vc
if exist "Play\.n7-pip-ready" goto ready
if exist "Play" goto occupied
if exist "Setup.tmp" goto occupied
set "source=%OGSR_TEST_INSTALL%"
if not "%~1"=="" set "source=%~f1"
if not defined source for %%P in ("..") do set "source=%%~fP"
for %%D in (%db%) do if not exist "%source%\gamedata.db%%D" goto missing

echo Preparing a separate OGSR PiP Scopes game. Keep this folder writable.
mkdir "Setup.tmp" || goto failed
"%sys%\tar.exe" -xf OGSR.zip -C Setup.tmp || goto failed
mkdir "Setup.tmp\_appdata_\savedgames" || goto failed
mkdir "Setup.tmp\mods" || goto failed
if exist "%source%\bin_x64\OpenAL32.dll" (
    copy /b "%source%\bin_x64\OpenAL32.dll" "Setup.tmp\bin_x64\OpenAL32.dll" >nul || goto failed
) else (
    echo Fetching OpenAL Soft 1.24.3 for Windows x64...
    "%sys%\curl.exe" -fSL --proto "=https" --proto-redir "=https" --retry 2 -o "Setup.tmp\oal.zip" "https://openal-soft.org/openal-binaries/openal-soft-1.24.3-bin.zip" || goto failed
    "%sys%\certutil.exe" -hashfile "Setup.tmp\oal.zip" SHA256 | "%sys%\findstr.exe" /ixc:"03C8C0C0BCDBA9D3FB54B0D3C2F9A565F81B3E2A19A538DD394F9B8CB6CAAA22" >nul || goto failed
    "%sys%\tar.exe" -xf "Setup.tmp\oal.zip" -C "Setup.tmp" openal-soft-1.24.3-bin/bin/Win64/soft_oal.dll || goto failed
    copy /b "Setup.tmp\openal-soft-1.24.3-bin\bin\Win64\soft_oal.dll" "Setup.tmp\bin_x64\OpenAL32.dll" >nul || goto failed
)
echo Linking the base game archives. Cross-drive copies can take several minutes.
for %%D in (%db%) do (
    mklink /H "Setup.tmp\gamedata.db%%D" "%source%\gamedata.db%%D" >nul 2>nul || (
        copy /b "%source%\gamedata.db%%D" "Setup.tmp\gamedata.db%%D" >nul || goto failed
    )
)
echo OGSR-N7-PiP>Setup.tmp\.n7-pip-ready
ren Setup.tmp Play || goto failed

:ready
for %%D in (%db%) do if not exist "Play\gamedata.db%%D" goto failed
for %%F in (fsgame.ltx gamedata\shaders.xr gamedata\config\pip_scopes.ltx bin_x64\xrEngine-N7.exe bin_x64\OpenAL32.dll _appdata_\n7_pip.ltx) do if not exist "Play\%%F" goto failed
set "mode=new"
if exist "Play\_appdata_\savedgames\all.sav" set "mode=load"
echo Starting N7 native DX12 / Cordon / %mode%. F10 quits without saving.
if defined OGSR_PIP_VERIFY_ONLY goto done
pushd Play\bin_x64 || goto failed
".\xrEngine-N7.exe" -ltx n7_pip.ltx -nodlssg -r5_native -n7_interactive -level_live -level_live_no_import -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui -start server(all/single/alife/%mode%) client(localhost)
set "result=%errorlevel%"
popd
if not "%result%"=="0" goto failed
:done
popd
exit /b 0

:missing
echo Drag your OGSR PiP Scopes game folder onto Start-OGSR-PiP.cmd.
echo It must contain the original gamedata.db0 through gamedata.dbd archives.
goto stop
:vc
echo Install Microsoft Visual C++ x64 Redistributable from https://aka.ms/vs/17/release/vc_redist.x64.exe
goto stop
:occupied
echo This folder contains a different or incomplete installation. Extract to a fresh folder.
goto stop
:failed
echo Setup or launch failed. Check free space, OpenAL and Play\_appdata_\logs.
echo If Setup.tmp exists, extract to a fresh folder before retrying.
:stop
popd
pause
exit /b 1
