@echo off
rem Builds and runs the unit tests. Needs only MSVC (cl.exe); no engine build, no third-party downloads.
rem Usage: tests\run_tests.cmd [filter]     (filter = substring of "Suite.Name")
setlocal

set "ROOT=%~dp0.."
set "OUT=%~dp0_build"

where cl >nul 2>&1
if not errorlevel 1 goto have_cl

rem No parenthesised blocks below: %ProgramFiles(x86)% contains ')' and would end the block early.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto no_vs
rem vcvars64.bat calls vswhere itself and needs the Installer dir on PATH (same as build.bat).
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 2

:have_cl
if not exist "%OUT%" mkdir "%OUT%"

cl /nologo /std:c++20 /EHsc /W4 /WX /permissive- /Zc:__cplusplus /I"%ROOT%\ogsr_engine\Include" /Fo"%OUT%\\" /Fe"%OUT%\tests.exe" "%~dp0*.cpp"
if errorlevel 1 goto build_failed

"%OUT%\tests.exe" --root "%ROOT%" %*
exit /b %errorlevel%

:no_vswhere
echo ERROR: cl.exe not on PATH and vswhere.exe not found. Run from a VS developer prompt.
exit /b 2
:no_vs
echo ERROR: no Visual Studio with the C++ x64 tools found.
exit /b 2
:build_failed
echo Test build FAILED.
exit /b 1
