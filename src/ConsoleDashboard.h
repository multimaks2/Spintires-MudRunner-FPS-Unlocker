#pragma once

#include <windows.h>

typedef struct ConsoleDashboard {
    HANDLE output;
    CONSOLE_CURSOR_INFO savedCursor;
    DWORD savedInputMode;
    DWORD processId;
    DWORD monitorRefreshRate;
    ULONGLONG lastDrawTick;
    BOOL isConsole;
    BOOL cursorSaved;
    BOOL inputModeSaved;
    BOOL processHandleOpen;
    BOOL fpsPatchActive;
    BOOL timestepPatchActive;
    BOOL uiPatchActive;
    BOOL cameraPatchActive;
    BOOL hasError;
    WCHAR gameStatus[48];
    WCHAR gameVersion[48];
    WCHAR supportedGameVersion[48];
    WCHAR gameSha256[65];
    WCHAR status[96];
    WCHAR message[128];
} ConsoleDashboard;

BOOL ConsoleDashboardInitialize(ConsoleDashboard* dashboard);
void ConsoleDashboardShutdown(ConsoleDashboard* dashboard);
void ConsoleDashboardSetStatus(ConsoleDashboard* dashboard, const WCHAR* status, BOOL isError);
void ConsoleDashboardSetGameStatus(ConsoleDashboard* dashboard, const WCHAR* status);
void ConsoleDashboardSetGameVersion(ConsoleDashboard* dashboard, const WCHAR* version);
void ConsoleDashboardSetSupportedGameVersion(ConsoleDashboard* dashboard, const WCHAR* version);
void ConsoleDashboardSetGameSha256(ConsoleDashboard* dashboard, const WCHAR* sha256);
void ConsoleDashboardSetProcess(ConsoleDashboard* dashboard, DWORD processId,
    BOOL processHandleOpen, DWORD monitorRefreshRate);
void ConsoleDashboardSetPatchStates(ConsoleDashboard* dashboard, BOOL fpsActive,
    BOOL timestepActive, BOOL uiActive, BOOL cameraActive);
void ConsoleDashboardSetMessage(ConsoleDashboard* dashboard, const WCHAR* message);
BOOL ConsoleDashboardRender(ConsoleDashboard* dashboard, BOOL force);
