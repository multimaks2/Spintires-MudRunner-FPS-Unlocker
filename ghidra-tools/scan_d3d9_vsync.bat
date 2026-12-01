@echo off
setlocal
call "%~dp0ghidra_env.bat"
if errorlevel 1 exit /b %errorlevel%
call "%GHIDRA_HEADLESS%" "%GHIDRA_PROJECT_DIR%" MudRunnerFPS -process MudRunner.exe -noanalysis -scriptPath "%GHIDRA_TOOLS_DIR%" -postScript ScanD3D9Vsync.java > "%GHIDRA_PROJECT_DIR%\d3d9_vsync_scan.txt" 2>&1
exit /b %errorlevel%
