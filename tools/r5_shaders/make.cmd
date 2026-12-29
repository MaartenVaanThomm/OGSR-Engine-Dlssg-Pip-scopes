@echo off
rem Built-in native shaders (leads 470, 474). Needs MSVC (cl.exe) only.
rem   make.cmd          compile every native shader and write ogsr_engine\xr_3da\r5_shaders.bin and .txt
rem   make.cmd check [shaders dir]   compile again and compare with the file; exit code 1 on any difference.
rem                     Also proves for the shipped R4 shader files, or for the given folder, that a skinned model
rem                     gets the same bytes from every stage but the vertex shader (lead 492).
rem   make.cmd pipelines [nocache]   pipeline creation times on the real GPU
setlocal
for %%i in ("%~dp0..\..") do set "ROOT=%%~fi"
rem Own folder per run, so two runs at the same time do not lock each other out.
set "OUT=%~dp0_build\%RANDOM%%RANDOM%"
rem The packaged start command (Start-OGSR-PiP.cmd); the tool refuses a missing switch.
set "START=-r5_native_only -r5_native -level_live -level_live_no_import -level_grade_present -level_materials -level_surface -level_foliage -level_atmosphere -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui -n7_interactive"
set "BIN=%ROOT%\ogsr_engine\xr_3da\r5_shaders.bin"

where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto no_vs
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

:have_cl
if not exist "%OUT%" mkdir "%OUT%"
rem /source-charset as in Engine_properties.props: it changes the bytes of the shader text.
cl /nologo /source-charset:utf-8 /std:c++20 /EHsc /O1 /MD /bigobj /Zc:__cplusplus /I"%ROOT%\ogsr_engine\Include" /Fo"%OUT%\r5_shaders.obj" /Fe"%OUT%\r5_shaders.exe" "%~dp0r5_shaders.cpp"
if errorlevel 1 exit /b 1

if "%~1"=="check" goto check
if "%~1"=="pipelines" goto pipelines
"%OUT%\r5_shaders.exe" make "%BIN%" "%ROOT%\ogsr_engine\xr_3da\r5_shaders.txt" "%ROOT%" %START%
goto done
:check
"%OUT%\r5_shaders.exe" check "%BIN%" "%ROOT%" %START%
if errorlevel 1 goto done
set "R4DIR=%~2"
if not defined R4DIR set "R4DIR=%ROOT%\Game\Resources_SoC_1.0006\gamedata\shaders"
cl /nologo /source-charset:utf-8 /std:c++20 /EHsc /O1 /MD /I"%ROOT%\ogsr_engine\Include" /Fo"%OUT%\r4_skins.obj" /Fe"%OUT%\r4_skins.exe" "%~dp0r4_skins.cpp"
if errorlevel 1 exit /b 1
"%OUT%\r4_skins.exe" "%R4DIR%"
goto done
:pipelines
"%OUT%\r5_shaders.exe" %* %START%
goto done

:done
set "CODE=%errorlevel%"
rd /s /q "%OUT%" >nul 2>&1
exit /b %CODE%

:no_vs
echo ERROR: no Visual Studio with the C++ x64 tools found.
exit /b 1
