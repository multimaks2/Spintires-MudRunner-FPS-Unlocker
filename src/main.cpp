#include <windows.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <conio.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "PatchDefinitions.h"
#include "ConsoleDashboard.h"

#define PATCH_RVA FRAME_PACING_PATCH.rva
#define ORIGINAL_BYTES FRAME_PACING_PATCH.originalBytes
#define PATCH_BYTES FRAME_PACING_PATCH.patchedBytes

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")

#define MAX_GAME_PROCESSES 2
#define HASH_BUFFER_SIZE 65536

static const WCHAR GAME_EXE[] = L"MudRunner.exe";
static const WCHAR GAME_RELEASE_VERSION[] = L"28.09.22";
static const WCHAR STEAM_URI[] = L"steam://run/675010/";
static const char EXPECTED_SHA256[] = "d030802772c9148a2e986abd99de94eda47b8ba92b94ee44cee8503cfefbd926";
struct SearchResult {
    DWORD processIds[MAX_GAME_PROCESSES];
    DWORD count;
    DWORD error;
};

struct PatchSession {
    HANDLE process;
    uintptr_t address;
    DWORD originalProtection;
    uintptr_t secondaryAddress;
    DWORD secondaryOriginalProtection;
    uintptr_t mouseAddress;
    DWORD mouseOriginalProtection;
    uintptr_t cameraMouseHookAddress;
    DWORD cameraMouseHookOriginalProtection;
    uintptr_t cameraMouseStubAddress;
    BYTE cameraMouseHookPatchedBytes[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
    BOOL active;
    BOOL secondaryActive;
    BOOL mouseActive;
    BOOL cameraMouseHookActive;
};

struct ConsoleControlContext {
    HANDLE stopEvent;
    HANDLE cleanupCompleteEvent;
    PatchSession* session;
    BOOL handlerInstalled;
};

static BOOL ClosePatchSession(PatchSession* session);

static SRWLOCK g_consoleControlLock = SRWLOCK_INIT;
static HANDLE g_stopEvent = NULL;
static HANDLE g_cleanupCompleteEvent = NULL;

static BOOL WINAPI ConsoleControlHandler(DWORD eventType) {
    switch (eventType) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        // CTRL_CLOSE_EVENT terminates the process as soon as this handler returns.
        // Only the main thread owns the patch session; wait for its cleanup.
        AcquireSRWLockShared(&g_consoleControlLock);
        if (g_stopEvent != NULL) SetEvent(g_stopEvent);
        if (g_cleanupCompleteEvent != NULL) {
            WaitForSingleObject(g_cleanupCompleteEvent, INFINITE);
        }
        ReleaseSRWLockShared(&g_consoleControlLock);
        return TRUE;
    default:
        return FALSE;
    }
}

static BOOL StartConsoleControlContext(ConsoleControlContext* context, PatchSession* session) {
    if (context == NULL) return FALSE;
    context->stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    context->cleanupCompleteEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    context->session = session;
    context->handlerInstalled = FALSE;
    if (context->stopEvent == NULL || context->cleanupCompleteEvent == NULL) {
        if (context->stopEvent != NULL) CloseHandle(context->stopEvent);
        if (context->cleanupCompleteEvent != NULL) CloseHandle(context->cleanupCompleteEvent);
        context->stopEvent = NULL;
        context->cleanupCompleteEvent = NULL;
        return FALSE;
    }

    g_stopEvent = context->stopEvent;
    g_cleanupCompleteEvent = context->cleanupCompleteEvent;
    context->handlerInstalled = SetConsoleCtrlHandler(ConsoleControlHandler, TRUE);
    if (!context->handlerInstalled) {
        g_stopEvent = NULL;
        g_cleanupCompleteEvent = NULL;
        CloseHandle(context->stopEvent);
        CloseHandle(context->cleanupCompleteEvent);
        context->stopEvent = NULL;
        context->cleanupCompleteEvent = NULL;
        return FALSE;
    }
    return TRUE;
}

static void StopConsoleControlContext(ConsoleControlContext* context) {
    if (context == NULL) return;
    // This also covers early returns, before the RAII fallback runs.
    // Never let the close handler return while a patch session is still open.
    ClosePatchSession(context->session);
    if (context->cleanupCompleteEvent != NULL) SetEvent(context->cleanupCompleteEvent);
    // Signal first: an executing handler holds the shared lock while waiting.
    // The exclusive lock then protects both handles from use-after-close.
    AcquireSRWLockExclusive(&g_consoleControlLock);
    if (context->handlerInstalled) {
        SetConsoleCtrlHandler(ConsoleControlHandler, FALSE);
        context->handlerInstalled = FALSE;
    }
    g_stopEvent = NULL;
    g_cleanupCompleteEvent = NULL;
    if (context->stopEvent != NULL) {
        CloseHandle(context->stopEvent);
        context->stopEvent = NULL;
    }
    if (context->cleanupCompleteEvent != NULL) {
        CloseHandle(context->cleanupCompleteEvent);
        context->cleanupCompleteEvent = NULL;
    }
    context->session = NULL;
    ReleaseSRWLockExclusive(&g_consoleControlLock);
}

static void InitializePatchSession(PatchSession* session) {
    if (session == NULL) return;
    session->process = NULL;
    session->address = 0;
    session->originalProtection = 0;
    session->secondaryAddress = 0;
    session->secondaryOriginalProtection = 0;
    session->mouseAddress = 0;
    session->mouseOriginalProtection = 0;
    session->cameraMouseHookAddress = 0;
    session->cameraMouseHookOriginalProtection = 0;
    session->cameraMouseStubAddress = 0;
    ZeroMemory(session->cameraMouseHookPatchedBytes, sizeof(session->cameraMouseHookPatchedBytes));
    session->active = FALSE;
    session->secondaryActive = FALSE;
    session->mouseActive = FALSE;
    session->cameraMouseHookActive = FALSE;
}

static BOOL BytesEqual(const BYTE* left, const BYTE* right, SIZE_T length) {
    if (left == NULL || right == NULL) return FALSE;
    return memcmp(left, right, length) == 0;
}

static BOOL MousePatchBytesKnown(const BYTE* current,
    const MouseDeltaPatchDefinition* patch) {
    SIZE_T i;
    if (current == NULL || patch == NULL) return FALSE;
    for (i = 0; i < MOUSE_DELTA_PATCH_BYTE_COUNT; ++i) {
        if (current[i] != patch->originalBytes[i] &&
            current[i] != patch->patchedBytes[i]) return FALSE;
    }
    return TRUE;
}

static void WaitForUserClose(HANDLE stopEvent) {
    if (stopEvent == NULL) return;
    WaitForSingleObject(stopEvent, INFINITE);
}

static SearchResult FindGameProcesses(void) {
    SearchResult result = {};
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        result.error = GetLastError();
        return result;
    }

    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (CompareStringOrdinal(entry.szExeFile, -1, GAME_EXE, -1, TRUE) == CSTR_EQUAL) {
                if (result.count >= MAX_GAME_PROCESSES) {
                    result.error = ERROR_BUFFER_OVERFLOW;
                    break;
                }
                result.processIds[result.count++] = entry.th32ProcessID;
            }
        } while (Process32NextW(snapshot, &entry));

        if (result.error == ERROR_SUCCESS) {
            DWORD error = GetLastError();
            if (error != ERROR_NO_MORE_FILES) result.error = error;
        }
    } else {
        DWORD error = GetLastError();
        if (error != ERROR_NO_MORE_FILES) result.error = error;
    }

    CloseHandle(snapshot);
    return result;
}

static BOOL GetProcessPath(HANDLE process, WCHAR* path, DWORD capacity) {
    DWORD length;
    if (process == NULL || path == NULL || capacity == 0) return FALSE;
    length = capacity;
    if (!QueryFullProcessImageNameW(process, 0, path, &length)) return FALSE;
    if (length >= capacity) return FALSE;
    path[length] = L'\0';
    return TRUE;
}

static BOOL HashFileSha256(const WCHAR* path, char* hashText, SIZE_T hashTextCapacity) {
    HANDLE file = INVALID_HANDLE_VALUE;
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    PUCHAR hashObject = NULL;
    PUCHAR digest = NULL;
    DWORD objectLength = 0;
    DWORD digestLength = 0;
    DWORD returned = 0;
    DWORD bytesRead = 0;
    BYTE buffer[HASH_BUFFER_SIZE];
    NTSTATUS status = 0;
    static const char hex[] = "0123456789abcdef";
    DWORD i;

    if (path == NULL || hashText == NULL || hashTextCapacity < 65) return FALSE;
    hashText[0] = '\0';

    file = CreateFileW(path, GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;

    status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    if (status >= 0) {
        status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
            (PUCHAR)&objectLength, sizeof(objectLength), &returned, 0);
    }
    if (status >= 0) {
        status = BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH,
            (PUCHAR)&digestLength, sizeof(digestLength), &returned, 0);
    }
    if (status >= 0 && (objectLength == 0 || digestLength != 32)) status = (NTSTATUS)-1;

    if (status >= 0) {
        hashObject = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, objectLength);
        digest = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, digestLength);
        if (hashObject == NULL || digest == NULL) status = (NTSTATUS)-1;
    }
    if (status >= 0) status = BCryptCreateHash(algorithm, &hash, hashObject, objectLength, NULL, 0, 0);

    while (status >= 0) {
        if (!ReadFile(file, buffer, sizeof(buffer), &bytesRead, NULL)) {
            status = (NTSTATUS)-1;
            break;
        }
        if (bytesRead == 0) break;
        status = BCryptHashData(hash, buffer, bytesRead, 0);
    }
    if (status >= 0) status = BCryptFinishHash(hash, digest, digestLength, 0);

    if (status >= 0) {
        for (i = 0; i < digestLength; ++i) {
            hashText[i * 2] = hex[digest[i] >> 4];
            hashText[i * 2 + 1] = hex[digest[i] & 0x0F];
        }
        hashText[64] = '\0';
    }

    if (hash != NULL) BCryptDestroyHash(hash);
    if (algorithm != NULL) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (hashObject != NULL) HeapFree(GetProcessHeap(), 0, hashObject);
    if (digest != NULL) HeapFree(GetProcessHeap(), 0, digest);
    CloseHandle(file);
    return status >= 0;
}

static BOOL FindGameModule(DWORD pid, uintptr_t* moduleBase) {
    HANDLE snapshot;
    MODULEENTRY32W module;
    BOOL found = FALSE;

    if (moduleBase == NULL) return FALSE;
    *moduleBase = 0;
    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE) return FALSE;

    ZeroMemory(&module, sizeof(module));
    module.dwSize = sizeof(module);
    if (Module32FirstW(snapshot, &module)) {
        do {
            if (CompareStringOrdinal(module.szModule, -1, GAME_EXE, -1, TRUE) == CSTR_EQUAL) {
                *moduleBase = (uintptr_t)module.modBaseAddr;
                found = TRUE;
                break;
            }
        } while (Module32NextW(snapshot, &module));
    }

    CloseHandle(snapshot);
    return found;
}

struct GameWindowSearch {
    DWORD processId;
    HWND window;
};

static BOOL CALLBACK FindVisibleGameWindow(HWND window, LPARAM parameter) {
    GameWindowSearch* search = (GameWindowSearch*)parameter;
    DWORD windowProcessId = 0;

    if (search == NULL) return FALSE;
    GetWindowThreadProcessId(window, &windowProcessId);
    if (windowProcessId == search->processId && IsWindowVisible(window) &&
        GetWindow(window, GW_OWNER) == NULL) {
        search->window = window;
        return FALSE;
    }
    return TRUE;
}

static DWORD GetGameMonitorRefreshRate(DWORD processId) {
    GameWindowSearch search = { processId, NULL };
    HMONITOR monitor;
    MONITORINFOEXW monitorInfo = {};
    DEVMODEW displayMode = {};

    EnumWindows(FindVisibleGameWindow, (LPARAM)&search);
    if (search.window == NULL) return 0;
    monitor = MonitorFromWindow(search.window, MONITOR_DEFAULTTONEAREST);
    if (monitor == NULL) return 0;
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (!GetMonitorInfoW(monitor, (MONITORINFO*)&monitorInfo)) return 0;
    displayMode.dmSize = sizeof(displayMode);
    if (!EnumDisplaySettingsW(monitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &displayMode)) return 0;
    return displayMode.dmDisplayFrequency > 1 ? displayMode.dmDisplayFrequency : 0;
}

static BOOL RestoreSimulationTimestepPatch(PatchSession* session) {
    BYTE current[RUNTIME_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD temporaryProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL readBack;

    if (session == NULL || !session->secondaryActive) return TRUE;
    if (!ReadProcessMemory(session->process, (LPCVOID)session->secondaryAddress,
        current, sizeof(current), &bytesRead) || bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча шага времени. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (BytesEqual(current, SIMULATION_TIMESTEP_PATCH.originalBytes, sizeof(current))) {
        session->secondaryActive = FALSE;
        return TRUE;
    }
    if (!BytesEqual(current, SIMULATION_TIMESTEP_PATCH.patchedBytes, sizeof(current))) {
        fwprintf(stderr, L"В месте патча шага времени появились неизвестные байты; менять их не стал.\n");
        return FALSE;
    }
    if (!VirtualProtectEx(session->process, (LPVOID)session->secondaryAddress,
        sizeof(current), PAGE_EXECUTE_READWRITE, &temporaryProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча шага времени для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }

    wrote = WriteProcessMemory(session->process, (LPVOID)session->secondaryAddress,
        SIMULATION_TIMESTEP_PATCH.originalBytes, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
    flushed = FlushInstructionCache(session->process, (LPCVOID)session->secondaryAddress, sizeof(current));
    protectionRestored = VirtualProtectEx(session->process, (LPVOID)session->secondaryAddress,
        sizeof(current), session->secondaryOriginalProtection, &ignoredProtection);
    bytesRead = 0;
    readBack = ReadProcessMemory(session->process, (LPCVOID)session->secondaryAddress,
        current, sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, SIMULATION_TIMESTEP_PATCH.originalBytes, sizeof(current));
    if (readBack) session->secondaryActive = FALSE;
    if (!wrote || !flushed || !protectionRestored || !readBack) {
        fwprintf(stderr, L"Возврат патча шага времени не удалось полностью подтвердить.\n");
        return FALSE;
    }
    return TRUE;
}

static BOOL RestoreMouseSensitivityPatch(PatchSession* session) {
    BYTE current[MOUSE_DELTA_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD temporaryProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL readBack;

    if (session == NULL || !session->mouseActive) return TRUE;
    if (!ReadProcessMemory(session->process, (LPCVOID)session->mouseAddress,
        current, sizeof(current), &bytesRead) || bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча чувствительности мыши. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (!MousePatchBytesKnown(current, &MOUSE_SENSITIVITY_PATCH)) {
        fwprintf(stderr, L"В месте патча чувствительности мыши появились неизвестные байты; менять их не стал.\n");
        return FALSE;
    }
    if (BytesEqual(current, MOUSE_SENSITIVITY_PATCH.originalBytes, sizeof(current))) {
        session->mouseActive = FALSE;
        return TRUE;
    }
    if (!VirtualProtectEx(session->process, (LPVOID)session->mouseAddress,
        sizeof(current), PAGE_EXECUTE_READWRITE, &temporaryProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча чувствительности мыши для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }

    wrote = WriteProcessMemory(session->process, (LPVOID)session->mouseAddress,
        MOUSE_SENSITIVITY_PATCH.originalBytes, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
    flushed = FlushInstructionCache(session->process, (LPCVOID)session->mouseAddress, sizeof(current));
    protectionRestored = VirtualProtectEx(session->process, (LPVOID)session->mouseAddress,
        sizeof(current), session->mouseOriginalProtection, &ignoredProtection);
    bytesRead = 0;
    readBack = ReadProcessMemory(session->process, (LPCVOID)session->mouseAddress,
        current, sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, MOUSE_SENSITIVITY_PATCH.originalBytes, sizeof(current));
    if (readBack) session->mouseActive = FALSE;
    if (!wrote || !flushed || !protectionRestored || !readBack) {
        fwprintf(stderr, L"Возврат патча чувствительности мыши не удалось полностью подтвердить.\n");
        return FALSE;
    }
    return TRUE;
}

static BOOL RestoreCameraMouseHook(PatchSession* session) {
    BYTE current[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD temporaryProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL readBack;

    if (session == NULL || !session->cameraMouseHookActive) return TRUE;
    if (!ReadProcessMemory(session->process, (LPCVOID)session->cameraMouseHookAddress,
        current, sizeof(current), &bytesRead) || bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать вызов камеры для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (!BytesEqual(current, CAMERA_MOUSE_HOOK.originalCallBytes, sizeof(current)) &&
        !BytesEqual(current, session->cameraMouseHookPatchedBytes, sizeof(current))) {
        fwprintf(stderr, L"В вызове камеры появились неизвестные байты; менять их не стал.\n");
        return FALSE;
    }
    if (BytesEqual(current, session->cameraMouseHookPatchedBytes, sizeof(current))) {
        if (!VirtualProtectEx(session->process, (LPVOID)session->cameraMouseHookAddress,
            sizeof(current), PAGE_EXECUTE_READWRITE, &temporaryProtection)) {
            fwprintf(stderr, L"Не удалось открыть вызов камеры для возврата. Код Windows: %lu\n", GetLastError());
            return FALSE;
        }

        wrote = WriteProcessMemory(session->process, (LPVOID)session->cameraMouseHookAddress,
            CAMERA_MOUSE_HOOK.originalCallBytes, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
        flushed = FlushInstructionCache(session->process, (LPCVOID)session->cameraMouseHookAddress, sizeof(current));
        protectionRestored = VirtualProtectEx(session->process, (LPVOID)session->cameraMouseHookAddress,
            sizeof(current), session->cameraMouseHookOriginalProtection, &ignoredProtection);
        bytesRead = 0;
        readBack = ReadProcessMemory(session->process, (LPCVOID)session->cameraMouseHookAddress,
            current, sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
            BytesEqual(current, CAMERA_MOUSE_HOOK.originalCallBytes, sizeof(current));
        if (!wrote || !flushed || !protectionRestored || !readBack) {
            fwprintf(stderr, L"Возврат вызова камеры не удалось полностью подтвердить.\n");
            return FALSE;
        }
    }

    if (session->cameraMouseStubAddress != 0 &&
        !VirtualFreeEx(session->process, (LPVOID)session->cameraMouseStubAddress, 0, MEM_RELEASE)) {
        fwprintf(stderr, L"Не удалось освободить trampoline камеры. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    session->cameraMouseStubAddress = 0;
    session->cameraMouseHookActive = FALSE;
    return TRUE;
}

static BOOL RestoreRuntimePatch(PatchSession* session) {
    BYTE current[2];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD processState;
    DWORD temporaryProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote = TRUE;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL readBack;

    BOOL secondaryRestored = TRUE;
    BOOL mouseRestored = TRUE;
    BOOL cameraMouseRestored = TRUE;

    if (session == NULL || (!session->active && !session->secondaryActive && !session->mouseActive && !session->cameraMouseHookActive) || session->process == NULL) return TRUE;

    processState = WaitForSingleObject(session->process, 0);
    if (processState == WAIT_OBJECT_0) {
        session->active = FALSE;
        session->secondaryActive = FALSE;
        session->mouseActive = FALSE;
        session->cameraMouseHookActive = FALSE;
        session->cameraMouseStubAddress = 0;
        return TRUE;
    }
    if (processState == WAIT_FAILED) {
        fwprintf(stderr, L"Не удалось проверить состояние MudRunner.exe. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }

    if (session->secondaryActive) secondaryRestored = RestoreSimulationTimestepPatch(session);
    if (session->mouseActive) mouseRestored = RestoreMouseSensitivityPatch(session);
    if (session->cameraMouseHookActive) cameraMouseRestored = RestoreCameraMouseHook(session);
    if (!session->active) return secondaryRestored && mouseRestored && cameraMouseRestored;

    if (!ReadProcessMemory(session->process, (LPCVOID)session->address,
        current, sizeof(current), &bytesRead) || bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (!BytesEqual(current, ORIGINAL_BYTES, sizeof(current)) &&
        !BytesEqual(current, PATCH_BYTES, sizeof(current))) {
        fwprintf(stderr, L"В месте патча появились неизвестные байты; менять их не стал.\n");
        session->active = FALSE;
        return FALSE;
    }

    if (!VirtualProtectEx(session->process, (LPVOID)session->address,
        sizeof(ORIGINAL_BYTES), PAGE_EXECUTE_READWRITE, &temporaryProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }

    if (BytesEqual(current, PATCH_BYTES, sizeof(current))) {
        wrote = WriteProcessMemory(session->process, (LPVOID)session->address,
            ORIGINAL_BYTES, sizeof(ORIGINAL_BYTES), &bytesWritten) && bytesWritten == sizeof(ORIGINAL_BYTES);
    }
    flushed = FlushInstructionCache(session->process, (LPCVOID)session->address, sizeof(ORIGINAL_BYTES));
    protectionRestored = VirtualProtectEx(session->process, (LPVOID)session->address,
        sizeof(ORIGINAL_BYTES), session->originalProtection, &ignoredProtection);

    bytesRead = 0;
    readBack = ReadProcessMemory(session->process, (LPCVOID)session->address,
        current, sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, ORIGINAL_BYTES, sizeof(current));
    if (readBack) session->active = FALSE;

    if (!wrote || !flushed || !protectionRestored || !readBack ||
        !secondaryRestored || !mouseRestored || !cameraMouseRestored) {
        fwprintf(stderr, L"Возврат патча не удалось полностью подтвердить.\n");
        return FALSE;
    }

    wprintf(L"Исходные байты патчей восстановлены в MudRunner.exe.\n");
    return TRUE;
}

static BOOL ClosePatchSession(PatchSession* session) {
    BOOL restored;
    if (session == NULL) return TRUE;
    restored = RestoreRuntimePatch(session);
    if (session->process != NULL) CloseHandle(session->process);
    InitializePatchSession(session);
    return restored;
}

class PatchSessionCleanup {
public:
    explicit PatchSessionCleanup(PatchSession* session) : session_(session) {}
    ~PatchSessionCleanup() {
        if (session_ != NULL && !ClosePatchSession(session_)) {
            fwprintf(stderr, L"Автоматическое снятие патчей при завершении не удалось подтвердить.\n");
        }
    }

private:
    PatchSession* session_;
    PatchSessionCleanup(const PatchSessionCleanup&);
    PatchSessionCleanup& operator=(const PatchSessionCleanup&);
};

static BOOL ApplySimulationTimestepPatch(HANDLE process, uintptr_t moduleBase, PatchSession* session) {
    const RuntimePatchDefinition* patch = &SIMULATION_TIMESTEP_PATCH;
    uintptr_t address = moduleBase + patch->rva;
    BYTE current[RUNTIME_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD originalProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL verified;

    if (process == NULL || session == NULL) return FALSE;
    if (!ReadProcessMemory(process, (LPCVOID)address, current, sizeof(current), &bytesRead) ||
        bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча шага времени. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (!BytesEqual(current, patch->originalBytes, sizeof(current)) &&
        !BytesEqual(current, patch->patchedBytes, sizeof(current))) {
        fwprintf(stderr, L"Байты в месте патча шага времени отличаются от ожидаемых; ничего не менял.\n");
        fwprintf(stderr, L"Прочитано: %02X %02X\n", current[0], current[1]);
        return FALSE;
    }

    session->secondaryAddress = address;
    if (BytesEqual(current, patch->patchedBytes, sizeof(current))) {
        MEMORY_BASIC_INFORMATION memoryInfo;
        if (VirtualQueryEx(process, (LPCVOID)address, &memoryInfo, sizeof(memoryInfo)) == 0) {
            fwprintf(stderr, L"Не удалось определить защиту места патча шага времени. Код Windows: %lu\n", GetLastError());
            return FALSE;
        }
        session->secondaryOriginalProtection = memoryInfo.Protect;
        session->secondaryActive = TRUE;
        return TRUE;
    }

    if (!VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        PAGE_EXECUTE_READWRITE, &originalProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча шага времени для записи. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    session->secondaryOriginalProtection = originalProtection;
    session->secondaryActive = TRUE;
    wrote = WriteProcessMemory(process, (LPVOID)address,
        patch->patchedBytes, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
    flushed = FlushInstructionCache(process, (LPCVOID)address, sizeof(current));
    protectionRestored = VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        originalProtection, &ignoredProtection);
    bytesRead = 0;
    verified = ReadProcessMemory(process, (LPCVOID)address, current,
        sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, patch->patchedBytes, sizeof(current));
    if (!wrote || !flushed || !protectionRestored || !verified) {
        fwprintf(stderr, L"Установку патча шага времени не удалось полностью подтвердить.\n");
        return FALSE;
    }
    return TRUE;
}

static BOOL ApplyMouseSensitivityPatch(HANDLE process, uintptr_t moduleBase,
    PatchSession* session) {
    const MouseDeltaPatchDefinition* patch = &MOUSE_SENSITIVITY_PATCH;
    uintptr_t address = moduleBase + patch->rva;
    BYTE current[MOUSE_DELTA_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD originalProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL verified;

    if (process == NULL || session == NULL) return FALSE;
    if (!ReadProcessMemory(process, (LPCVOID)address, current, sizeof(current), &bytesRead) ||
        bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча чувствительности мыши. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (!MousePatchBytesKnown(current, patch)) {
        fwprintf(stderr, L"Инструкции мышиного ввода отличаются от проверенной версии; патч не применён.\n");
        return FALSE;
    }

    session->mouseAddress = address;
    if (BytesEqual(current, patch->patchedBytes, sizeof(current))) {
        MEMORY_BASIC_INFORMATION memoryInfo;
        if (VirtualQueryEx(process, (LPCVOID)address, &memoryInfo, sizeof(memoryInfo)) == 0) {
            fwprintf(stderr, L"Не удалось определить защиту места патча чувствительности мыши. Код Windows: %lu\n", GetLastError());
            return FALSE;
        }
        session->mouseOriginalProtection = memoryInfo.Protect;
        session->mouseActive = TRUE;
        return TRUE;
    }

    if (!VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        PAGE_EXECUTE_READWRITE, &originalProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча чувствительности мыши для записи. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    session->mouseOriginalProtection = originalProtection;
    session->mouseActive = TRUE;

    wrote = WriteProcessMemory(process, (LPVOID)address,
        patch->patchedBytes, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
    flushed = FlushInstructionCache(process, (LPCVOID)address, sizeof(current));
    protectionRestored = VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        originalProtection, &ignoredProtection);
    bytesRead = 0;
    verified = ReadProcessMemory(process, (LPCVOID)address, current,
        sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, patch->patchedBytes, sizeof(current));

    if (!wrote || !flushed || !protectionRestored || !verified) {
        fwprintf(stderr, L"Установку патча чувствительности мыши не удалось подтвердить; возвращаю исходные инструкции.\n");
        RestoreMouseSensitivityPatch(session);
        return FALSE;
    }
    return TRUE;
}

static BOOL RestoreLegacyCameraStaticPatch(HANDLE process, uintptr_t moduleBase) {
    uintptr_t address = moduleBase + CAMERA_MOUSE_LEGACY_PATCH_RVA;
    BYTE current[CAMERA_MOUSE_LEGACY_PATCH_BYTE_COUNT];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD temporaryProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL verified;

    if (!ReadProcessMemory(process, (LPCVOID)address, current, sizeof(current), &bytesRead) ||
        bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось проверить прежний патч камеры. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (BytesEqual(current, CAMERA_MOUSE_LEGACY_ORIGINAL_BYTES, sizeof(current))) return TRUE;
    if (!BytesEqual(current, CAMERA_MOUSE_LEGACY_PATCHED_BYTES, sizeof(current))) {
        fwprintf(stderr, L"Байты старого места компенсации камеры неизвестны; менять их не стал.\n");
        return FALSE;
    }
    if (!VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        PAGE_EXECUTE_READWRITE, &temporaryProtection)) {
        fwprintf(stderr, L"Не удалось открыть прежний множитель камеры для возврата. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }

    wrote = WriteProcessMemory(process, (LPVOID)address,
        CAMERA_MOUSE_LEGACY_ORIGINAL_BYTES, sizeof(current), &bytesWritten) && bytesWritten == sizeof(current);
    flushed = FlushInstructionCache(process, (LPCVOID)address, sizeof(current));
    protectionRestored = VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        temporaryProtection, &ignoredProtection);
    bytesRead = 0;
    verified = ReadProcessMemory(process, (LPCVOID)address, current,
        sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, CAMERA_MOUSE_LEGACY_ORIGINAL_BYTES, sizeof(current));

    if (!wrote || !flushed || !protectionRestored || !verified) {
        fwprintf(stderr, L"Возврат старого множителя камеры не удалось полностью подтвердить.\n");
        return FALSE;
    }
    return TRUE;
}

static LPVOID AllocateRemoteStubNear(HANDLE process, uintptr_t callSite, SIZE_T codeSize) {
    SYSTEM_INFO systemInfo;
    uintptr_t allocationGranularity;
    uintptr_t minimumAddress;
    uintptr_t maximumAddress;
    uintptr_t offset;

    GetSystemInfo(&systemInfo);
    allocationGranularity = (uintptr_t)systemInfo.dwAllocationGranularity;
    minimumAddress = (uintptr_t)systemInfo.lpMinimumApplicationAddress;
    maximumAddress = (uintptr_t)systemInfo.lpMaximumApplicationAddress;
    if (allocationGranularity == 0) return NULL;

    for (offset = 0x01000000; offset < 0x70000000; offset += 0x01000000) {
        uintptr_t candidates[2] = { 0, 0 };
        SIZE_T i;

        if (callSite <= UINTPTR_MAX - offset - allocationGranularity) {
            uintptr_t above = callSite + offset;
            candidates[0] = (above + allocationGranularity - 1) & ~(allocationGranularity - 1);
        }
        if (callSite > offset) {
            candidates[1] = (callSite - offset) & ~(allocationGranularity - 1);
        }

        for (i = 0; i < 2; ++i) {
            uintptr_t candidate = candidates[i];
            LPVOID allocation;
            int64_t displacement;

            if (candidate == 0 || candidate < minimumAddress || candidate > maximumAddress - codeSize) continue;
            displacement = (int64_t)candidate - (int64_t)(callSite + CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT);
            if (displacement < -2147483648LL || displacement > 2147483647LL) continue;

            allocation = VirtualAllocEx(process, (LPVOID)candidate, codeSize,
                MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (allocation != NULL) {
                int64_t actualDisplacement = (int64_t)(uintptr_t)allocation -
                    (int64_t)(callSite + CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT);
                if (actualDisplacement >= -2147483648LL && actualDisplacement <= 2147483647LL) return allocation;
                VirtualFreeEx(process, allocation, 0, MEM_RELEASE);
            }
        }
    }
    return NULL;
}

static BOOL BuildRelativeCall(uintptr_t callSite, uintptr_t target, BYTE callBytes[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT]) {
    int64_t displacement;
    LONG relativeDisplacement;

    if (callBytes == NULL) return FALSE;
    displacement = (int64_t)target - (int64_t)(callSite + CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT);
    if (displacement < -2147483648LL || displacement > 2147483647LL) return FALSE;

    relativeDisplacement = (LONG)displacement;
    callBytes[0] = 0xE8;
    memcpy(callBytes + 1, &relativeDisplacement, sizeof(relativeDisplacement));
    return TRUE;
}

static BOOL TryAdoptCameraMouseHook(HANDLE process, uintptr_t callSite,
    const BYTE current[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT], const BYTE* expectedStub,
    SIZE_T stubSize, PatchSession* session) {
    int32_t displacement;
    uintptr_t returnAddress;
    uintptr_t stubAddress;
    BYTE expectedCall[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
    BYTE remoteStub[256];
    SIZE_T bytesRead = 0;
    MEMORY_BASIC_INFORMATION stubInfo;
    MEMORY_BASIC_INFORMATION callInfo;
    DWORD stubProtection;

    if (process == NULL || current == NULL || expectedStub == NULL || session == NULL ||
        stubSize == 0 || stubSize > sizeof(remoteStub) || current[0] != 0xE8) return FALSE;
    memcpy(&displacement, current + 1, sizeof(displacement));
    returnAddress = callSite + CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT;
    if (displacement < 0) {
        uintptr_t distance = (uintptr_t)(-(int64_t)displacement);
        if (distance > returnAddress) return FALSE;
        stubAddress = returnAddress - distance;
    } else {
        if (returnAddress > UINTPTR_MAX - (uintptr_t)displacement) return FALSE;
        stubAddress = returnAddress + (uintptr_t)displacement;
    }
    if (!BuildRelativeCall(callSite, stubAddress, expectedCall) ||
        !BytesEqual(current, expectedCall, sizeof(expectedCall))) return FALSE;
    if (VirtualQueryEx(process, (LPCVOID)stubAddress, &stubInfo, sizeof(stubInfo)) == 0 ||
        stubInfo.State != MEM_COMMIT || stubInfo.Type != MEM_PRIVATE ||
        (uintptr_t)stubInfo.AllocationBase != stubAddress || stubInfo.RegionSize < stubSize) return FALSE;
    stubProtection = stubInfo.Protect & 0xFF;
    if (stubProtection != PAGE_EXECUTE_READ && stubProtection != PAGE_EXECUTE_READWRITE &&
        stubProtection != PAGE_EXECUTE_WRITECOPY) return FALSE;
    if (!ReadProcessMemory(process, (LPCVOID)stubAddress, remoteStub, stubSize, &bytesRead) ||
        bytesRead != stubSize || !BytesEqual(remoteStub, expectedStub, stubSize)) return FALSE;
    if (VirtualQueryEx(process, (LPCVOID)callSite, &callInfo, sizeof(callInfo)) == 0 ||
        callInfo.Protect == 0) return FALSE;

    session->cameraMouseHookAddress = callSite;
    session->cameraMouseHookOriginalProtection = callInfo.Protect;
    session->cameraMouseStubAddress = stubAddress;
    memcpy(session->cameraMouseHookPatchedBytes, current, sizeof(expectedCall));
    session->cameraMouseHookActive = TRUE;
    return TRUE;
}

static BOOL ApplyCameraMouseSensitivityPatch(HANDLE process, uintptr_t moduleBase,
    PatchSession* session) {
    const CameraMouseHookDefinition* patch = &CAMERA_MOUSE_HOOK;
    uintptr_t address = moduleBase + patch->callRva;
    uintptr_t localStart = (uintptr_t)CameraMouseDeltaHookStart;
    uintptr_t localEnd = (uintptr_t)CameraMouseDeltaHookEnd;
    uintptr_t localCallSlot = (uintptr_t)CameraMouseOriginalCallSlot;
    uintptr_t originalReaderAddress = moduleBase + patch->mouseReaderRva;
    SIZE_T stubSize;
    SIZE_T callSlotOffset;
    BYTE current[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
    BYTE patchedCall[CAMERA_MOUSE_CALL_PATCH_BYTE_COUNT];
    BYTE stubBytes[256];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD originalProtection = 0;
    DWORD ignoredProtection = 0;
    DWORD stubOriginalProtection = 0;
    LPVOID remoteStub = NULL;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL verified;

    if (process == NULL || session == NULL) return FALSE;
    if (!RestoreLegacyCameraStaticPatch(process, moduleBase)) return FALSE;
    if (!ReadProcessMemory(process, (LPCVOID)address, current, sizeof(current), &bytesRead) ||
        bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать вызов считывания мыши камеры. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    if (localEnd <= localStart || localCallSlot < localStart ||
        localCallSlot + sizeof(originalReaderAddress) > localEnd) {
        fwprintf(stderr, L"ASM-хук камеры собран с некорректными границами.\n");
        return FALSE;
    }

    stubSize = (SIZE_T)(localEnd - localStart);
    callSlotOffset = (SIZE_T)(localCallSlot - localStart);
    if (stubSize > sizeof(stubBytes)) {
        fwprintf(stderr, L"ASM-хук камеры превышает допустимый размер.\n");
        return FALSE;
    }
    memcpy(stubBytes, (const void*)localStart, stubSize);
    memcpy(stubBytes + callSlotOffset, &originalReaderAddress, sizeof(originalReaderAddress));

    if (!BytesEqual(current, patch->originalCallBytes, sizeof(current))) {
        if (TryAdoptCameraMouseHook(process, address, current, stubBytes, stubSize, session)) {
            fwprintf(stdout, L"Найден ранее установленный ASM-хук камеры; подключился к нему.\n");
            return TRUE;
        }
        fwprintf(stderr, L"Вызов камеры отличается от исходного и не совпадает с нашим ASM-хуком. Байты: %02X %02X %02X %02X %02X; не перезаписывал.\n",
            current[0], current[1], current[2], current[3], current[4]);
        return FALSE;
    }

    remoteStub = AllocateRemoteStubNear(process, address, stubSize);
    if (remoteStub == NULL) {
        fwprintf(stderr, L"Не удалось выделить память рядом с камерным вызовом для ASM-хука. Код Windows: %lu\n", GetLastError());
        return FALSE;
    }
    wrote = WriteProcessMemory(process, remoteStub, stubBytes, stubSize, &bytesWritten) && bytesWritten == stubSize;
    flushed = FlushInstructionCache(process, remoteStub, stubSize);
    protectionRestored = VirtualProtectEx(process, remoteStub, stubSize,
        PAGE_EXECUTE_READ, &stubOriginalProtection);
    if (!wrote || !flushed || !protectionRestored) {
        fwprintf(stderr, L"Не удалось подготовить исполняемый ASM-хук камеры. Код Windows: %lu\n", GetLastError());
        VirtualFreeEx(process, remoteStub, 0, MEM_RELEASE);
        return FALSE;
    }
    if (!BuildRelativeCall(address, (uintptr_t)remoteStub, patchedCall)) {
        fwprintf(stderr, L"Trampoline камеры оказался вне диапазона относительного вызова.\n");
        VirtualFreeEx(process, remoteStub, 0, MEM_RELEASE);
        return FALSE;
    }
    if (!VirtualProtectEx(process, (LPVOID)address, sizeof(current),
        PAGE_EXECUTE_READWRITE, &originalProtection)) {
        fwprintf(stderr, L"Не удалось открыть вызов камеры для установки ASM-хука. Код Windows: %lu\n", GetLastError());
        VirtualFreeEx(process, remoteStub, 0, MEM_RELEASE);
        return FALSE;
    }

    session->cameraMouseHookAddress = address;
    session->cameraMouseHookOriginalProtection = originalProtection;
    session->cameraMouseStubAddress = (uintptr_t)remoteStub;
    memcpy(session->cameraMouseHookPatchedBytes, patchedCall, sizeof(patchedCall));
    session->cameraMouseHookActive = TRUE;

    wrote = WriteProcessMemory(process, (LPVOID)address,
        patchedCall, sizeof(patchedCall), &bytesWritten) && bytesWritten == sizeof(patchedCall);
    flushed = FlushInstructionCache(process, (LPCVOID)address, sizeof(patchedCall));
    protectionRestored = VirtualProtectEx(process, (LPVOID)address, sizeof(patchedCall),
        originalProtection, &ignoredProtection);
    bytesRead = 0;
    verified = ReadProcessMemory(process, (LPCVOID)address, current,
        sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, patchedCall, sizeof(current));

    if (!wrote || !flushed || !protectionRestored || !verified) {
        fwprintf(stderr, L"Установку динамического ASM-хука камеры не удалось подтвердить; возвращаю исходный вызов.\n");
        RestoreCameraMouseHook(session);
        return FALSE;
    }
    return TRUE;
}

static void UpdateDashboardPatchState(ConsoleDashboard* dashboard, const PatchSession* session) {
    if (dashboard == NULL || session == NULL) return;
    ConsoleDashboardSetPatchStates(dashboard, session->active, session->secondaryActive,
        session->mouseActive, session->cameraMouseHookActive);
    ConsoleDashboardRender(dashboard, TRUE);
}

static BOOL IsAsciiDigitByte(BYTE value) {
    return value >= (BYTE)'0' && value <= (BYTE)'9';
}

static BOOL ReadGameVersionString(const WCHAR* path, WCHAR* version, SIZE_T versionCapacity) {
    static const BYTE versionMarker[] = { 'v', 0, 'e', 0, 'r', 0, '.', 0, 0, 0 };
    HANDLE file = INVALID_HANDLE_VALUE;
    LARGE_INTEGER fileSize;
    BYTE* fileBytes = NULL;
    DWORD totalRead = 0;
    DWORD bytesRead = 0;
    DWORD requestSize = 0;
    DWORD index;
    SIZE_T markerOffset = 0;
    SIZE_T searchStart;
    SIZE_T searchEnd;
    DWORD markerCount = 0;
    DWORD versionCount = 0;
    BOOL found = FALSE;

    if (path == NULL || version == NULL || versionCapacity < 9) return FALSE;
    version[0] = L'\0';
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart <= 0 ||
        fileSize.QuadPart > 64LL * 1024LL * 1024LL) goto cleanup;

    fileBytes = (BYTE*)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)fileSize.QuadPart);
    if (fileBytes == NULL) goto cleanup;
    while (totalRead < (DWORD)fileSize.QuadPart) {
        requestSize = (DWORD)fileSize.QuadPart - totalRead;
        if (requestSize > 1024 * 1024) requestSize = 1024 * 1024;
        bytesRead = 0;
        if (!ReadFile(file, fileBytes + totalRead, requestSize, &bytesRead, NULL) || bytesRead == 0) goto cleanup;
        totalRead += bytesRead;
    }

    for (index = 0; (SIZE_T)index + sizeof(versionMarker) <= totalRead; ++index) {
        if (memcmp(fileBytes + index, versionMarker, sizeof(versionMarker)) == 0) {
            markerOffset = index;
            ++markerCount;
            if (markerCount > 1) goto cleanup;
        }
    }
    if (markerCount != 1) goto cleanup;

    searchStart = markerOffset + sizeof(versionMarker);
    searchEnd = searchStart + 512;
    if (searchEnd > totalRead) searchEnd = totalRead;
    for (index = (DWORD)searchStart; (SIZE_T)index + 18 <= searchEnd; ++index) {
        const BYTE* candidate = fileBytes + index;
        if (((SIZE_T)index & 1) != (markerOffset & 1)) continue;
        if (!IsAsciiDigitByte(candidate[0]) || candidate[1] != 0 ||
            !IsAsciiDigitByte(candidate[2]) || candidate[3] != 0 ||
            candidate[4] != '.' || candidate[5] != 0 ||
            !IsAsciiDigitByte(candidate[6]) || candidate[7] != 0 ||
            !IsAsciiDigitByte(candidate[8]) || candidate[9] != 0 ||
            candidate[10] != '.' || candidate[11] != 0 ||
            !IsAsciiDigitByte(candidate[12]) || candidate[13] != 0 ||
            !IsAsciiDigitByte(candidate[14]) || candidate[15] != 0 ||
            candidate[16] != 0 || candidate[17] != 0) continue;
        ++versionCount;
        if (versionCount > 1) goto cleanup;
        version[0] = (WCHAR)candidate[0];
        version[1] = (WCHAR)candidate[2];
        version[2] = L'.';
        version[3] = (WCHAR)candidate[6];
        version[4] = (WCHAR)candidate[8];
        version[5] = L'.';
        version[6] = (WCHAR)candidate[12];
        version[7] = (WCHAR)candidate[14];
        version[8] = L'\0';
    }
    found = versionCount == 1;

cleanup:
    if (fileBytes != NULL) HeapFree(GetProcessHeap(), 0, fileBytes);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!found) version[0] = L'\0';
    return found;
}

static BOOL ApplyRuntimePatch(DWORD pid, PatchSession* session, ConsoleDashboard* dashboard) {
    const DWORD access = PROCESS_QUERY_INFORMATION | PROCESS_VM_READ |
        PROCESS_VM_WRITE | PROCESS_VM_OPERATION | SYNCHRONIZE;
    HANDLE process;
    WCHAR path[32768];
    WCHAR gameVersion[48];
    WCHAR hashWide[65];
    char hashText[65];
    DWORD hashIndex;
    uintptr_t moduleBase = 0;
    uintptr_t address;
    DWORD monitorRefreshRate = 0;
    BYTE current[2];
    SIZE_T bytesRead = 0;
    SIZE_T bytesWritten = 0;
    DWORD originalProtection = 0;
    DWORD ignoredProtection = 0;
    BOOL wrote;
    BOOL flushed;
    BOOL protectionRestored;
    BOOL verified;

    if (session == NULL) return FALSE;
    InitializePatchSession(session);
    if (dashboard != NULL) {
        ConsoleDashboardSetProcess(dashboard, pid, FALSE, 0);
        ConsoleDashboardSetStatus(dashboard, L"Проверяю процесс игры", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Открываю MudRunner.exe");
        ConsoleDashboardRender(dashboard, TRUE);
    }

    process = OpenProcess(access, FALSE, pid);
    if (process == NULL) {
        DWORD error = GetLastError();
        fwprintf(stderr, L"Не удалось открыть MudRunner.exe для патча. Код Windows: %lu\n", error);
        if (error == ERROR_ACCESS_DENIED) {
            fwprintf(stderr, L"Обычно права администратора не нужны. Если игра запущена от имени администратора, запустите анлокер на том же уровне.\n");
        }
        return FALSE;
    }
    if (dashboard != NULL) {
        ConsoleDashboardSetProcess(dashboard, pid, TRUE, 0);
        ConsoleDashboardSetStatus(dashboard, L"Подключение открыто", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Проверяю версию файла игры");
        ConsoleDashboardRender(dashboard, TRUE);
    }

    if (!GetProcessPath(process, path, sizeof(path) / sizeof(path[0]))) {
        fwprintf(stderr, L"Не удалось прочитать путь к MudRunner.exe. Код Windows: %lu\n", GetLastError());
        CloseHandle(process);
        return FALSE;
    }
    if (!HashFileSha256(path, hashText, sizeof(hashText))) {
        fwprintf(stderr, L"Не удалось проверить MudRunner.exe по SHA-256. Патч не применён.\n");
        CloseHandle(process);
        return FALSE;
    }
    for (hashIndex = 0; hashIndex < 64; ++hashIndex) hashWide[hashIndex] = (WCHAR)(BYTE)hashText[hashIndex];
    hashWide[64] = L'\0';
    if (!ReadGameVersionString(path, gameVersion, ARRAYSIZE(gameVersion))) {
        if (dashboard != NULL) {
            ConsoleDashboardSetGameVersion(dashboard, L"не определена");
            ConsoleDashboardSetGameSha256(dashboard, hashWide);
            ConsoleDashboardSetStatus(dashboard, L"Версия игры не прочитана", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Патч не применён: не найдена встроенная версия");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Не удалось прочитать встроенную версию MudRunner.exe. Патч не применён.\n");
        fwprintf(stderr, L"SHA-256 файла: %hs\n", hashText);
        CloseHandle(process);
        return FALSE;
    }
    if (dashboard != NULL) {
        ConsoleDashboardSetGameVersion(dashboard, gameVersion);
        ConsoleDashboardSetGameSha256(dashboard, hashWide);
    }
    if (lstrcmpW(gameVersion, GAME_RELEASE_VERSION) != 0 || strcmp(hashText, EXPECTED_SHA256) != 0) {
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Версия или SHA-256 не совпали", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Поддерживается только MudRunner 28.09.22");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Обнаружена версия игры %ls; поддерживается только %ls. Патч не применён.\n",
            gameVersion, GAME_RELEASE_VERSION);
        fwprintf(stderr, L"SHA-256 файла: %hs\n", hashText);
        CloseHandle(process);
        return FALSE;
    }
    if (dashboard != NULL) {
        ConsoleDashboardSetStatus(dashboard, L"Версия игры подтверждена", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Версия 28.09.22 и SHA-256 совпали");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (!FindGameModule(pid, &moduleBase)) {
        fwprintf(stderr, L"Не удалось найти MudRunner.exe в памяти процесса. Патч не применён.\n");
        CloseHandle(process);
        return FALSE;
    }

    monitorRefreshRate = GetGameMonitorRefreshRate(pid);
    if (dashboard != NULL) {
        ConsoleDashboardSetProcess(dashboard, pid, TRUE, monitorRefreshRate);
        ConsoleDashboardSetStatus(dashboard, L"Проверяю сигнатуры патчей", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Файл игры не меняется на диске");
        ConsoleDashboardRender(dashboard, TRUE);
    }

    address = moduleBase + PATCH_RVA;
    if (!ReadProcessMemory(process, (LPCVOID)address, current, sizeof(current), &bytesRead) ||
        bytesRead != sizeof(current)) {
        fwprintf(stderr, L"Не удалось прочитать место патча. Код Windows: %lu\n", GetLastError());
        CloseHandle(process);
        return FALSE;
    }

    if (!BytesEqual(current, ORIGINAL_BYTES, sizeof(current)) &&
        !BytesEqual(current, PATCH_BYTES, sizeof(current))) {
        fwprintf(stderr, L"Байты в месте патча отличаются от ожидаемых; ничего не менял.\n");
        fwprintf(stderr, L"Прочитано: %02X %02X\n", current[0], current[1]);
        CloseHandle(process);
        return FALSE;
    }

    if (BytesEqual(current, PATCH_BYTES, sizeof(current))) {
        MEMORY_BASIC_INFORMATION memoryInfo;
        SIZE_T queryResult = VirtualQueryEx(process, (LPCVOID)address, &memoryInfo, sizeof(memoryInfo));
        if (queryResult == 0) {
            fwprintf(stderr, L"Не удалось определить защиту места патча. Код Windows: %lu\n", GetLastError());
            CloseHandle(process);
            return FALSE;
        }
        session->process = process;
        session->address = address;
        session->originalProtection = memoryInfo.Protect;
        session->active = TRUE;
        UpdateDashboardPatchState(dashboard, session);
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Основной патч уже найден", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Проверяю состояние дополнительных патчей");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        if (!ApplySimulationTimestepPatch(process, moduleBase, session)) {
            RestoreRuntimePatch(session);
            UpdateDashboardPatchState(dashboard, session);
            return FALSE;
        }
        UpdateDashboardPatchState(dashboard, session);
        if (!ApplyMouseSensitivityPatch(process, moduleBase, session)) {
            RestoreRuntimePatch(session);
            UpdateDashboardPatchState(dashboard, session);
            return FALSE;
        }
        UpdateDashboardPatchState(dashboard, session);
        if (!ApplyCameraMouseSensitivityPatch(process, moduleBase, session)) {
            RestoreRuntimePatch(session);
            UpdateDashboardPatchState(dashboard, session);
            return FALSE;
        }
        UpdateDashboardPatchState(dashboard, session);
        return TRUE;
    }

    if (!VirtualProtectEx(process, (LPVOID)address, sizeof(PATCH_BYTES),
        PAGE_EXECUTE_READWRITE, &originalProtection)) {
        fwprintf(stderr, L"Не удалось открыть место патча для записи. Код Windows: %lu\n", GetLastError());
        CloseHandle(process);
        return FALSE;
    }

    session->process = process;
    session->address = address;
    session->originalProtection = originalProtection;
    session->active = TRUE;

    wrote = WriteProcessMemory(process, (LPVOID)address,
        PATCH_BYTES, sizeof(PATCH_BYTES), &bytesWritten) && bytesWritten == sizeof(PATCH_BYTES);
    flushed = FlushInstructionCache(process, (LPCVOID)address, sizeof(PATCH_BYTES));
    protectionRestored = VirtualProtectEx(process, (LPVOID)address, sizeof(PATCH_BYTES),
        originalProtection, &ignoredProtection);

    bytesRead = 0;
    verified = ReadProcessMemory(process, (LPCVOID)address, current,
        sizeof(current), &bytesRead) && bytesRead == sizeof(current) &&
        BytesEqual(current, PATCH_BYTES, sizeof(current));

    if (!wrote || !flushed || !protectionRestored || !verified) {
        fwprintf(stderr, L"Установку патча не удалось полностью подтвердить; возвращаю исходные байты.\n");
        RestoreRuntimePatch(session);
        UpdateDashboardPatchState(dashboard, session);
        return FALSE;
    }

    UpdateDashboardPatchState(dashboard, session);
    if (dashboard != NULL) {
        ConsoleDashboardSetStatus(dashboard, L"FPS-патч подтверждён", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Устанавливаю шаг симуляции");
        ConsoleDashboardRender(dashboard, TRUE);
    }

    if (!ApplySimulationTimestepPatch(process, moduleBase, session)) {
        RestoreRuntimePatch(session);
        UpdateDashboardPatchState(dashboard, session);
        return FALSE;
    }
    UpdateDashboardPatchState(dashboard, session);
    if (dashboard != NULL) {
        ConsoleDashboardSetStatus(dashboard, L"Шаг симуляции установлен", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Устанавливаю отдельную поправку UI");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (!ApplyMouseSensitivityPatch(process, moduleBase, session)) {
        RestoreRuntimePatch(session);
        UpdateDashboardPatchState(dashboard, session);
        return FALSE;
    }
    UpdateDashboardPatchState(dashboard, session);
    if (dashboard != NULL) {
        ConsoleDashboardSetStatus(dashboard, L"Патч UI установлен", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Устанавливаю динамический хук камеры");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (!ApplyCameraMouseSensitivityPatch(process, moduleBase, session)) {
        RestoreRuntimePatch(session);
        UpdateDashboardPatchState(dashboard, session);
        return FALSE;
    }
    UpdateDashboardPatchState(dashboard, session);
    if (dashboard != NULL) {
        ConsoleDashboardSetStatus(dashboard, L"Все патчи активны", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Закрой окно или нажми Ctrl+C для восстановления");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    return TRUE;
}

static void PrintMultiplePids(const SearchResult* result) {
    DWORD i;
    fwprintf(stderr, L"Найдено несколько процессов MudRunner.exe; выбор отменён. PID:");
    for (i = 0; i < result->count; ++i) fwprintf(stderr, L" %lu", result->processIds[i]);
    fwprintf(stderr, L"\n");
}

static BOOL LaunchThroughSteam(void) {
    INT_PTR result = (INT_PTR)ShellExecuteW(NULL, L"open", STEAM_URI, NULL, NULL, SW_SHOWNORMAL);
    if (result <= 32) {
        fwprintf(stderr, L"Steam не открыл запуск MudRunner. Код ShellExecute: %Id\n", result);
        return FALSE;
    }
    return TRUE;
}

static BOOL WaitForGame(DWORD timeoutMilliseconds, HANDLE stopEvent,
    SearchResult* result, BOOL* cancelled, ConsoleDashboard* dashboard, BOOL waitingForSteam) {
    DWORD waited = 0;
    if (result == NULL || cancelled == NULL) return FALSE;
    *cancelled = FALSE;
    ZeroMemory(result, sizeof(*result));

    while (timeoutMilliseconds == INFINITE || waited < timeoutMilliseconds) {
        DWORD delay;
        DWORD waitResult;
        if (WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0) {
            *cancelled = TRUE;
            return FALSE;
        }

        *result = FindGameProcesses();
        if (result->error != ERROR_SUCCESS || result->count != 0) return TRUE;
        if (dashboard != NULL) {
            WCHAR waitText[96];
            ConsoleDashboardSetGameStatus(dashboard, waitingForSteam ?
                L"Ожидание запуска из Steam" : L"Игра закрыта");
            if (waitingForSteam) {
                swprintf_s(waitText, ARRAYSIZE(waitText), L"Steam запущен; жду MudRunner.exe: %lu с", waited / 1000);
                ConsoleDashboardSetStatus(dashboard, L"Ожидание запуска игры", FALSE);
                ConsoleDashboardSetMessage(dashboard, waitText);
            } else {
                ConsoleDashboardSetStatus(dashboard, L"Жду повторного запуска игры", FALSE);
                ConsoleDashboardSetMessage(dashboard, L"Запустите MudRunner, чтобы снова включить патчи");
            }
            ConsoleDashboardRender(dashboard, FALSE);
        }

        if (timeoutMilliseconds == INFINITE) {
            delay = 500;
        } else {
            delay = timeoutMilliseconds - waited;
            if (delay > 500) delay = 500;
        }
        waitResult = WaitForSingleObject(stopEvent, delay);
        if (waitResult == WAIT_OBJECT_0) {
            *cancelled = TRUE;
            return FALSE;
        }
        if (waitResult == WAIT_FAILED) {
            result->error = GetLastError();
            return TRUE;
        }
        if (timeoutMilliseconds != INFINITE) waited += delay;
    }
    return FALSE;
}

static int Run(ConsoleDashboard* dashboard) {
    ConsoleControlContext control = {};
    PatchSession session = {};
    PatchSessionCleanup patchCleanup(&session);
    SearchResult found;
    BOOL cancelled = FALSE;
    HANDLE waitHandles[2];
    DWORD waitResult;
    BOOL restored;

    InitializePatchSession(&session);
    if (dashboard != NULL) {
        ConsoleDashboardSetProcess(dashboard, 0, FALSE, 0);
        ConsoleDashboardSetGameStatus(dashboard, L"Игра закрыта");
        ConsoleDashboardSetGameVersion(dashboard, L"не подтверждена");
        ConsoleDashboardSetPatchStates(dashboard, FALSE, FALSE, FALSE, FALSE);
        ConsoleDashboardSetStatus(dashboard, L"Запуск анлокера", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Ищу MudRunner.exe");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (!StartConsoleControlContext(&control, &session)) {
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Не удалось настроить консоль", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Патч не запускался");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Не удалось настроить обработку закрытия окна. Патч не запускал.\n");
        _getwch();
        return 1;
    }

    found = FindGameProcesses();
    if (found.error != ERROR_SUCCESS) {
        if (dashboard != NULL) {
            ConsoleDashboardSetGameStatus(dashboard, L"Статус неизвестен");
            ConsoleDashboardSetStatus(dashboard, L"Ошибка поиска процесса", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Не удалось перечислить процессы Windows");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Ошибка поиска MudRunner.exe. Код Windows: %lu\n", found.error);
        WaitForUserClose(control.stopEvent);
        StopConsoleControlContext(&control);
        return 1;
    }
    if (found.count > 1) {
        if (dashboard != NULL) {
            ConsoleDashboardSetGameStatus(dashboard, L"Запущена");
            ConsoleDashboardSetStatus(dashboard, L"Найдено несколько процессов игры", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Закройте лишние MudRunner.exe; нужна одна копия игры");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        PrintMultiplePids(&found);
        WaitForUserClose(control.stopEvent);
        StopConsoleControlContext(&control);
        return 1;
    }

    if (found.count == 0) {
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Игра не найдена", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Передаю запуск Steam");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        if (!LaunchThroughSteam()) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, L"Игра закрыта");
                ConsoleDashboardSetStatus(dashboard, L"Steam не запустил игру", TRUE);
                ConsoleDashboardSetMessage(dashboard, L"Проверьте Steam и повторите запуск");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return 1;
        }
        if (dashboard != NULL) {
            ConsoleDashboardSetGameStatus(dashboard, L"Ожидание запуска из Steam");
            ConsoleDashboardSetStatus(dashboard, L"Ожидание запуска игры", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Жду появления MudRunner.exe от Steam");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        if (!WaitForGame(120000, control.stopEvent, &found, &cancelled, dashboard, TRUE)) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, cancelled ? L"Ожидание запуска из Steam" : L"Игра закрыта");
                ConsoleDashboardSetStatus(dashboard, cancelled ? L"Запуск отменён" : L"Игра не запустилась", !cancelled);
                ConsoleDashboardSetMessage(dashboard, cancelled ? L"Патчи не применялись" : L"MudRunner.exe не появился за 120 секунд");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            if (!cancelled) fwprintf(stderr, L"MudRunner.exe не появился за 120 секунд.\n");
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return cancelled ? 0 : 1;
        }
        if (found.error != ERROR_SUCCESS) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, L"Статус неизвестен");
                ConsoleDashboardSetStatus(dashboard, L"Ошибка поиска процесса", TRUE);
                ConsoleDashboardSetMessage(dashboard, L"Windows вернул ошибку перечисления процессов");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            fwprintf(stderr, L"Ошибка поиска MudRunner.exe. Код Windows: %lu\n", found.error);
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return 1;
        }
        if (found.count != 1) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, L"Запущена");
                ConsoleDashboardSetStatus(dashboard, L"Найдено несколько процессов игры", TRUE);
                ConsoleDashboardSetMessage(dashboard, L"Закройте лишние MudRunner.exe; нужна одна копия игры");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            PrintMultiplePids(&found);
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return 1;
        }
    }

AttachGame:
    if (dashboard != NULL) {
        ConsoleDashboardSetProcess(dashboard, found.processIds[0], FALSE, 0);
        ConsoleDashboardSetGameStatus(dashboard, L"Запущена");
        ConsoleDashboardSetStatus(dashboard, L"Процесс найден", FALSE);
        ConsoleDashboardSetMessage(dashboard, L"Проверяю версию игры и сигнатуры");
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (!ApplyRuntimePatch(found.processIds[0], &session, dashboard)) {
        if (!ClosePatchSession(&session)) {
            fwprintf(stderr, L"Не удалось полностью отменить попытку патча. Закройте MudRunner.exe, чтобы сбросить память игры.\n");
        }
        UpdateDashboardPatchState(dashboard, &session);
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Патчи не установлены", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Подробность ошибки указана под панелью");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        WaitForUserClose(control.stopEvent);
        StopConsoleControlContext(&control);
        return 1;
    }

    waitHandles[0] = session.process;
    waitHandles[1] = control.stopEvent;
    for (;;) {
        waitResult = WaitForMultipleObjects(2, waitHandles, FALSE, 250);
        if (waitResult != WAIT_TIMEOUT) break;
        if (dashboard != NULL) {
            DWORD monitorRefreshRate = GetGameMonitorRefreshRate(found.processIds[0]);
            ConsoleDashboardSetProcess(dashboard, found.processIds[0], TRUE, monitorRefreshRate);
            ConsoleDashboardRender(dashboard, FALSE);
        }
    }

    if (waitResult == WAIT_OBJECT_0) {
        if (dashboard != NULL) {
            ConsoleDashboardSetProcess(dashboard, 0, FALSE, 0);
            ConsoleDashboardSetGameStatus(dashboard, L"Игра закрыта");
            ConsoleDashboardSetGameVersion(dashboard, L"не подтверждена");
            ConsoleDashboardSetGameSha256(dashboard, L"не получен");
            ConsoleDashboardSetStatus(dashboard, L"MudRunner.exe завершился", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Временные патчи исчезают вместе с процессом игры");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        session.active = FALSE;
    } else if (waitResult == WAIT_OBJECT_0 + 1) {
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Снимаю патчи", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Возвращаю исходные инструкции игры");
            ConsoleDashboardRender(dashboard, TRUE);
        }
    } else {
        if (dashboard != NULL) {
            ConsoleDashboardSetGameStatus(dashboard, L"Статус неизвестен");
            ConsoleDashboardSetStatus(dashboard, L"Ошибка ожидания процесса", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Проверяю и возвращаю установленные байты");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Ожидание завершилось с ошибкой Windows: %lu\n", GetLastError());
    }

    restored = ClosePatchSession(&session);
    if (!restored) {
        UpdateDashboardPatchState(dashboard, &session);
        if (dashboard != NULL) {
            ConsoleDashboardSetStatus(dashboard, L"Не удалось подтвердить возврат", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Смотри сообщение ниже; закрой MudRunner для сброса памяти");
            ConsoleDashboardRender(dashboard, TRUE);
        }
        fwprintf(stderr, L"Не удалось подтвердить возврат. Закройте MudRunner.exe, чтобы сбросить патч в памяти.\n");
        WaitForUserClose(control.stopEvent);
        StopConsoleControlContext(&control);
        return 1;
    }
    UpdateDashboardPatchState(dashboard, &session);
    if (dashboard != NULL) {
        if (waitResult == WAIT_OBJECT_0) {
            ConsoleDashboardSetStatus(dashboard, L"Игра завершена", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Процесс закрыт; активных патчей нет");
        } else if (waitResult == WAIT_OBJECT_0 + 1) {
            ConsoleDashboardSetStatus(dashboard, L"Патчи сняты", FALSE);
            ConsoleDashboardSetMessage(dashboard, L"Исходные инструкции возвращены");
        } else {
            ConsoleDashboardSetStatus(dashboard, L"Патчи сняты после ошибки ожидания", TRUE);
            ConsoleDashboardSetMessage(dashboard, L"Возврат подтверждён");
        }
        ConsoleDashboardRender(dashboard, TRUE);
    }
    if (waitResult == WAIT_OBJECT_0) {
        if (!WaitForGame(INFINITE, control.stopEvent, &found, &cancelled, dashboard, FALSE)) {
            StopConsoleControlContext(&control);
            return cancelled ? 0 : 1;
        }
        if (found.error != ERROR_SUCCESS) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, L"Статус неизвестен");
                ConsoleDashboardSetStatus(dashboard, L"Ошибка поиска процесса", TRUE);
                ConsoleDashboardSetMessage(dashboard, L"Не удалось проверить повторный запуск");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            fwprintf(stderr, L"Ошибка поиска MudRunner.exe. Код Windows: %lu\n", found.error);
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return 1;
        }
        if (found.count != 1) {
            if (dashboard != NULL) {
                ConsoleDashboardSetGameStatus(dashboard, L"Запущена");
                ConsoleDashboardSetStatus(dashboard, L"Найдено несколько процессов игры", TRUE);
                ConsoleDashboardSetMessage(dashboard, L"Закройте лишние MudRunner.exe; нужна одна копия игры");
                ConsoleDashboardRender(dashboard, TRUE);
            }
            PrintMultiplePids(&found);
            WaitForUserClose(control.stopEvent);
            StopConsoleControlContext(&control);
            return 1;
        }
        InitializePatchSession(&session);
        goto AttachGame;
    }
    if (waitResult == WAIT_FAILED) WaitForUserClose(control.stopEvent);
    StopConsoleControlContext(&control);
    return waitResult == WAIT_OBJECT_0 + 1 ? 0 : 1;
}

int wmain(void) {
    ConsoleDashboard dashboard;
    HANDLE instanceMutex;
    DWORD mutexError;
    int result;

    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);
    SetLastError(ERROR_SUCCESS);
    instanceMutex = CreateMutexW(NULL, FALSE, L"Local\\MudRunnerFpsUnlocker.SingleInstance");
    if (instanceMutex == NULL) {
        fwprintf(stderr, L"Не удалось проверить, запущена ли другая копия анлокера. Код Windows: %lu\n", GetLastError());
        return 1;
    }
    mutexError = GetLastError();
    if (mutexError == ERROR_ALREADY_EXISTS) {
        CloseHandle(instanceMutex);
        fwprintf(stderr, L"MudRunnerFpsUnlocker.exe уже запущен. Вторую копию не запускаю.\n");
        return 1;
    }

    ConsoleDashboardInitialize(&dashboard);
    ConsoleDashboardSetSupportedGameVersion(&dashboard, GAME_RELEASE_VERSION);
    ConsoleDashboardRender(&dashboard, TRUE);
    result = Run(&dashboard);
    ConsoleDashboardShutdown(&dashboard);
    CloseHandle(instanceMutex);
    return result;
}
