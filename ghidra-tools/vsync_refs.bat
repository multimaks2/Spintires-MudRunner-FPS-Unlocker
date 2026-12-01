@echo off
setlocal
call "%~dp0ghidra_env.bat"
if errorlevel 1 exit /b %errorlevel%
call "%GHIDRA_HEADLESS%" "%GHIDRA_PROJECT_DIR%" MudRunnerFPS -process MudRunner.exe -noanalysis -scriptPath "%GHIDRA_TOOLS_DIR%" -postScript FindVsyncRefs.java > "%GHIDRA_PROJECT_DIR%\vsync_report.txt" 2>&1
exit /b %errorlevel%
