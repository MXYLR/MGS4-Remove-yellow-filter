@echo off
setlocal
set "ROOT=%~dp0"
set "VCVARS="
set "PF86=C:\Program Files (x86)"
set "PF=C:\Program Files"

if exist "%PF86%\Microsoft Visual Studio\Installer\vswhere.exe" goto use_vswhere
goto try_paths

:use_vswhere
"%PF86%\Microsoft Visual Studio\Installer\vswhere.exe" -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TEMP%\mgs4_nyf_vs.txt" 2>nul
for /f "usebackq delims=" %%i in ("%TEMP%\mgs4_nyf_vs.txt") do call :try "%%i\VC\Auxiliary\Build\vcvars64.bat"
del "%TEMP%\mgs4_nyf_vs.txt" >nul 2>nul
if defined VCVARS goto have_vcvars

:try_paths
call :try "D:\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :try "%PF86%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :try "%PF%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :try "%PF%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
call :try "%PF%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
call :try "%PF%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"

:have_vcvars
if not defined VCVARS goto no_vcvars

call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

if not exist "%ROOT%build" mkdir "%ROOT%build"

cl /nologo /O2 /MT /W4 /c "%ROOT%src\main.cpp" /Fo:"%ROOT%build\main.obj"
if errorlevel 1 exit /b 1
link /nologo /DLL /OUT:"%ROOT%build\MGS4NoYellowFilter.asi" "%ROOT%build\main.obj" kernel32.lib d3d11.lib dxgi.lib user32.lib
if errorlevel 1 exit /b 1

echo Built: %ROOT%build\MGS4NoYellowFilter.asi
exit /b 0

:try
if defined VCVARS exit /b 0
if exist "%~1" set "VCVARS=%~1"
exit /b 0

:no_vcvars
echo Could not find MSVC Build Tools ^(vcvars64.bat^).
exit /b 1
