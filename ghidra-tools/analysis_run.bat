@echo off
setlocal
set "GHIDRA_IMPORT_MODE=1"
call "%~dp0ghidra_env.bat"
if errorlevel 1 exit /b %errorlevel%
if not defined GAME_EXE (
  echo Set GAME_EXE in the environment or ghidra_env.local.bat.
  exit /b 2
)
if not exist "%GAME_EXE%" (
  echo Game executable was not found.
  exit /b 2
)
if not exist "%GHIDRA_PROJECT_DIR%" mkdir "%GHIDRA_PROJECT_DIR%"
if not exist "%GHIDRA_PROJECT_DIR%" exit /b 2
call "%GHIDRA_HEADLESS%" "%GHIDRA_PROJECT_DIR%" MudRunnerFPS -import "%GAME_EXE%" -overwrite
exit /b %errorlevel%
