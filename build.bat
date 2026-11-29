@echo off
setlocal EnableExtensions DisableDelayedExpansion

if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" if defined VCToolsVersion goto msvc_ready
set "FD_VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%FD_VSWHERE%" goto missing_msvc
set "FD_VS_ROOT="
for /f "usebackq delims=" %%I in (`"%FD_VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "FD_VS_ROOT=%%I"
if not defined FD_VS_ROOT goto missing_msvc
call "%FD_VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1

:msvc_ready
where ninja.exe >nul 2>&1 || if exist "%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" set "PATH=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
where cmake.exe >nul 2>&1 || goto missing_cmake
cmake -P "%~dp0cmake\Build.cmake"
exit /b %ERRORLEVEL%

:missing_msvc
echo Install the MSVC x64 build tools and a Windows SDK from the Visual Studio Installer. >&2
exit /b 1

:missing_cmake
echo Install CMake 3.21 or later and add it to PATH. >&2
exit /b 1
