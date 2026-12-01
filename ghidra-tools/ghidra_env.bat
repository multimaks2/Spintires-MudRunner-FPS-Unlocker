@echo off
set "GHIDRA_TOOLS_DIR=%~dp0"
for %%I in ("%GHIDRA_TOOLS_DIR%") do set "GHIDRA_TOOLS_DIR=%%~fI"
set "GHIDRA_PROJECT_DIR=%GHIDRA_TOOLS_DIR%\analysis"
rem Личные пути хранятся только в игнорируемом локальном файле.
if exist "%~dp0ghidra_env.local.bat" call "%~dp0ghidra_env.local.bat"
if not defined GHIDRA_HEADLESS if defined GHIDRA_HOME set "GHIDRA_HEADLESS=%GHIDRA_HOME%\support\analyzeHeadless.bat"
if not defined GHIDRA_HEADLESS (
  echo Set GHIDRA_HOME or GHIDRA_HEADLESS in the environment or ghidra_env.local.bat.
  exit /b 2
)
if not defined JAVA_HOME (
  echo Set JAVA_HOME in the environment or ghidra_env.local.bat.
  exit /b 2
)
if not exist "%GHIDRA_HEADLESS%" (
  echo Не найден headless-запуск Ghidra: %GHIDRA_HEADLESS%
  exit /b 2
)
if not exist "%JAVA_HOME%\bin\java.exe" (
  echo Не найден Java: %JAVA_HOME%\bin\java.exe
  exit /b 2
)
if not defined GHIDRA_IMPORT_MODE if not exist "%GHIDRA_PROJECT_DIR%\MudRunnerFPS.gpr" (
  echo Не найден проект анализа: %GHIDRA_PROJECT_DIR%\MudRunnerFPS.gpr
  exit /b 2
)
exit /b 0
