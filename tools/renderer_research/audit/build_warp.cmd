@echo off
rem Builds warp_probe.exe into %1 (default: _build next to this file). MSVC x64 only.
setlocal
set "OUT=%~1"
if "%OUT%"=="" set "OUT=%~dp0_build"
where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
:have_cl
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /EHsc /O2 /Zi /W3 /DNOMINMAX /Fo"%OUT%\\" /Fd"%OUT%\\" /Fe"%OUT%\warp_probe.exe" "%~dp0warp_probe.cpp" "%~dp0..\..\..\ogsr_engine\Layers\xrRenderDX10\r5_audit.cpp" /link /DEBUG d3d11.lib d3d12.lib dxgi.lib dxguid.lib shell32.lib user32.lib
if errorlevel 1 exit /b 1
cl /nologo /LD /O2 /Fo"%OUT%\\" /Fe"%OUT%\tail_dll.dll" "%~dp0tail_dll.cpp"
exit /b %errorlevel%
