@echo off
setlocal
rem Поиск MSBuild без привязки к компьютеру автора.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio Installer with vswhere.exe is required.
  exit /b 2
)
set "VSINSTALL="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
  echo Install Visual Studio or Build Tools with Desktop development with C++.
  exit /b 2
)
set "MSBUILD=%VSINSTALL%\MSBuild\Current\Bin\MSBuild.exe"
if not exist "%MSBUILD%" (
  echo MSBuild.exe was not found in the selected Visual Studio installation.
  exit /b 2
)
if /i "%~1"=="--check" goto check_environment
pushd "%~dp0"
if errorlevel 1 exit /b 2
rem Дополнительные параметры позволяют явно выбрать установленный набор инструментов.
"%MSBUILD%" MudRunnerFpsUnlocker.sln /m /nologo /p:Configuration=Release /p:Platform=x64 %*
set "BUILD_EXIT=%ERRORLEVEL%"
if not "%BUILD_EXIT%"=="0" goto finish
if exist "bin\MudRunnerFpsUnlocker.exe" goto success
echo Build returned success but the executable is missing.
set "BUILD_EXIT=3"
goto finish
:success
echo Output: bin\MudRunnerFpsUnlocker.exe
:finish
popd
exit /b %BUILD_EXIT%
:check_environment
rem Только проверка обнаруженного MSBuild, без запуска компиляции.
"%MSBUILD%" /version /nologo
exit /b %ERRORLEVEL%