#include "ConsoleDashboard.h"
#include <stdio.h>
#include <wchar.h>

#define DASHBOARD_WIDTH 96
#define DASHBOARD_HEIGHT 20
#define DASHBOARD_REFRESH_MS 200

static WORD DashboardColorText(void) {
    return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
}

static WORD DashboardColorFrame(void) {
    return FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
}

static WORD DashboardColorGood(void) {
    return FOREGROUND_GREEN | FOREGROUND_INTENSITY;
}

static WORD DashboardColorWarn(void) {
    return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
}

static WORD DashboardColorError(void) {
    return FOREGROUND_RED | FOREGROUND_INTENSITY;
}

static WORD DashboardGameStatusColor(const WCHAR* status) {
    if (status != NULL && wcscmp(status, L"Запущена") == 0) return DashboardColorGood();
    if (status != NULL && wcscmp(status, L"Игра закрыта") == 0) return DashboardColorText();
    return DashboardColorWarn();
}

static void DashboardCopyText(WCHAR* destination, SIZE_T capacity, const WCHAR* source) {
    if (destination == NULL || capacity == 0) return;
    if (source == NULL) source = L"";
    wcsncpy_s(destination, capacity, source, _TRUNCATE);
}

static void DashboardPutText(CHAR_INFO* cells, SHORT width, SHORT height,
    SHORT x, SHORT y, const WCHAR* text, WORD color) {
    SHORT column;
    if (cells == NULL || text == NULL || y < 0 || y >= height || x < 0 || x >= width) return;
    for (column = x; *text != L'\0' && column < width; ++column, ++text) {
        SIZE_T index = (SIZE_T)y * (SIZE_T)width + (SIZE_T)column;
        cells[index].Char.UnicodeChar = *text;
        cells[index].Attributes = color;
    }
}

static void DashboardPutCell(CHAR_INFO* cells, SHORT width, SHORT height,
    SHORT x, SHORT y, WCHAR character, WORD color) {
    SIZE_T index;
    if (cells == NULL || x < 0 || x >= width || y < 0 || y >= height) return;
    index = (SIZE_T)y * (SIZE_T)width + (SIZE_T)x;
    cells[index].Char.UnicodeChar = character;
    cells[index].Attributes = color;
}

static void DashboardDrawFrame(CHAR_INFO* cells, SHORT width, SHORT height) {
    SHORT x;
    SHORT y;
    WORD color = DashboardColorFrame();
    if (width < 2 || height < 2) return;

    for (x = 1; x < width - 1; ++x) {
        DashboardPutCell(cells, width, height, x, 0, L'═', color);
        DashboardPutCell(cells, width, height, x, height - 1, L'═', color);
    }
    for (y = 1; y < height - 1; ++y) {
        DashboardPutCell(cells, width, height, 0, y, L'║', color);
        DashboardPutCell(cells, width, height, width - 1, y, L'║', color);
    }
    DashboardPutCell(cells, width, height, 0, 0, L'╔', color);
    DashboardPutCell(cells, width, height, width - 1, 0, L'╗', color);
    DashboardPutCell(cells, width, height, 0, height - 1, L'╚', color);
    DashboardPutCell(cells, width, height, width - 1, height - 1, L'╝', color);

    if (height > 2) {
        DashboardPutCell(cells, width, height, 0, 2, L'╠', color);
        DashboardPutCell(cells, width, height, width - 1, 2, L'╣', color);
        for (x = 1; x < width - 1; ++x) DashboardPutCell(cells, width, height, x, 2, L'═', color);
    }
    if (height > 9) {
        DashboardPutCell(cells, width, height, 0, 9, L'╠', color);
        DashboardPutCell(cells, width, height, width - 1, 9, L'╣', color);
        for (x = 1; x < width - 1; ++x) DashboardPutCell(cells, width, height, x, 9, L'═', color);
    }
    if (height > 15) {
        DashboardPutCell(cells, width, height, 0, 15, L'╠', color);
        DashboardPutCell(cells, width, height, width - 1, 15, L'╣', color);
        for (x = 1; x < width - 1; ++x) DashboardPutCell(cells, width, height, x, 15, L'═', color);
    }
}

static void DashboardDrawPatch(CHAR_INFO* cells, SHORT width, SHORT height,
    SHORT row, const WCHAR* label, BOOL active) {
    WORD stateColor = active ? DashboardColorGood() : DashboardColorWarn();
    DashboardPutText(cells, width, height, 3, row, label, DashboardColorText());
    DashboardPutText(cells, width, height, width - 18, row,
        active ? L"АКТИВЕН" : L"ОЖИДАНИЕ", stateColor);
}

BOOL ConsoleDashboardInitialize(ConsoleDashboard* dashboard) {
    HANDLE input;
    DWORD mode = 0;
    if (dashboard == NULL) return FALSE;
    ZeroMemory(dashboard, sizeof(*dashboard));
    dashboard->output = GetStdHandle(STD_OUTPUT_HANDLE);
    DashboardCopyText(dashboard->gameStatus, ARRAYSIZE(dashboard->gameStatus), L"Игра закрыта");
    DashboardCopyText(dashboard->gameVersion, ARRAYSIZE(dashboard->gameVersion), L"не подтверждена");
    DashboardCopyText(dashboard->supportedGameVersion, ARRAYSIZE(dashboard->supportedGameVersion), L"не указана");
    DashboardCopyText(dashboard->gameSha256, ARRAYSIZE(dashboard->gameSha256), L"не получен");
    DashboardCopyText(dashboard->status, ARRAYSIZE(dashboard->status), L"Инициализация");
    DashboardCopyText(dashboard->message, ARRAYSIZE(dashboard->message), L"Патчи ещё не установлены");

    if (dashboard->output != NULL && dashboard->output != INVALID_HANDLE_VALUE &&
        GetConsoleMode(dashboard->output, &mode)) {
        dashboard->isConsole = TRUE;
        if (GetConsoleCursorInfo(dashboard->output, &dashboard->savedCursor)) {
            CONSOLE_CURSOR_INFO hidden = dashboard->savedCursor;
            dashboard->cursorSaved = TRUE;
            hidden.bVisible = FALSE;
            SetConsoleCursorInfo(dashboard->output, &hidden);
        }
        input = GetStdHandle(STD_INPUT_HANDLE);
        if (input != NULL && input != INVALID_HANDLE_VALUE &&
            GetConsoleMode(input, &dashboard->savedInputMode)) {
            DWORD inputMode = dashboard->savedInputMode | ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT;
            dashboard->inputModeSaved = TRUE;
            inputMode &= ~ENABLE_QUICK_EDIT_MODE;
            SetConsoleMode(input, inputMode);
        }
        SetConsoleTitleW(L"MudRunner FPS Unlocker | Live");
    }
    return dashboard->isConsole;
}

void ConsoleDashboardShutdown(ConsoleDashboard* dashboard) {
    HANDLE input;
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (dashboard == NULL) return;
    input = GetStdHandle(STD_INPUT_HANDLE);
    if (dashboard->inputModeSaved && input != NULL && input != INVALID_HANDLE_VALUE) {
        SetConsoleMode(input, dashboard->savedInputMode);
    }
    if (dashboard->isConsole && dashboard->output != NULL && dashboard->output != INVALID_HANDLE_VALUE) {
        if (dashboard->cursorSaved) SetConsoleCursorInfo(dashboard->output, &dashboard->savedCursor);
        if (GetConsoleScreenBufferInfo(dashboard->output, &info)) {
            SHORT row = (SHORT)(info.srWindow.Top + DASHBOARD_HEIGHT);
            if (row > info.srWindow.Bottom) row = info.srWindow.Bottom;
            COORD position;
            position.X = info.srWindow.Left;
            position.Y = row;
            SetConsoleCursorPosition(dashboard->output, position);
        }
    }
    dashboard->isConsole = FALSE;
}

void ConsoleDashboardSetStatus(ConsoleDashboard* dashboard, const WCHAR* status, BOOL isError) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->status, ARRAYSIZE(dashboard->status), status);
    dashboard->hasError = isError;
}

void ConsoleDashboardSetGameStatus(ConsoleDashboard* dashboard, const WCHAR* status) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->gameStatus, ARRAYSIZE(dashboard->gameStatus), status);
}

void ConsoleDashboardSetGameVersion(ConsoleDashboard* dashboard, const WCHAR* version) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->gameVersion, ARRAYSIZE(dashboard->gameVersion), version);
}

void ConsoleDashboardSetSupportedGameVersion(ConsoleDashboard* dashboard, const WCHAR* version) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->supportedGameVersion, ARRAYSIZE(dashboard->supportedGameVersion), version);
}

void ConsoleDashboardSetGameSha256(ConsoleDashboard* dashboard, const WCHAR* sha256) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->gameSha256, ARRAYSIZE(dashboard->gameSha256), sha256);
}

void ConsoleDashboardSetProcess(ConsoleDashboard* dashboard, DWORD processId,
    BOOL processHandleOpen, DWORD monitorRefreshRate) {
    if (dashboard == NULL) return;
    dashboard->processId = processId;
    dashboard->processHandleOpen = processHandleOpen;
    dashboard->monitorRefreshRate = monitorRefreshRate;
}

void ConsoleDashboardSetPatchStates(ConsoleDashboard* dashboard, BOOL fpsActive,
    BOOL timestepActive, BOOL uiActive, BOOL cameraActive) {
    if (dashboard == NULL) return;
    dashboard->fpsPatchActive = fpsActive;
    dashboard->timestepPatchActive = timestepActive;
    dashboard->uiPatchActive = uiActive;
    dashboard->cameraPatchActive = cameraActive;
}

void ConsoleDashboardSetMessage(ConsoleDashboard* dashboard, const WCHAR* message) {
    if (dashboard == NULL) return;
    DashboardCopyText(dashboard->message, ARRAYSIZE(dashboard->message), message);
}

BOOL ConsoleDashboardRender(ConsoleDashboard* dashboard, BOOL force) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    CHAR_INFO cells[DASHBOARD_WIDTH * DASHBOARD_HEIGHT];
    SHORT width;
    SHORT height;
    SHORT x;
    SHORT y;
    ULONGLONG now;
    SMALL_RECT area;
    COORD bufferSize;
    COORD bufferOrigin = { 0, 0 };
    WCHAR line[160];
    WORD textColor = DashboardColorText();
    WORD statusColor;
    BOOL result;

    if (dashboard == NULL || !dashboard->isConsole) return FALSE;
    now = GetTickCount64();
    if (!force && dashboard->lastDrawTick != 0 && now - dashboard->lastDrawTick < DASHBOARD_REFRESH_MS) return TRUE;
    if (!GetConsoleScreenBufferInfo(dashboard->output, &info)) return FALSE;

    width = (SHORT)(info.srWindow.Right - info.srWindow.Left + 1);
    height = (SHORT)(info.srWindow.Bottom - info.srWindow.Top + 1);
    if (width > DASHBOARD_WIDTH) width = DASHBOARD_WIDTH;
    if (height > DASHBOARD_HEIGHT) height = DASHBOARD_HEIGHT;
    if (width < 44 || height < 8) return FALSE;

    for (y = 0; y < height; ++y) {
        for (x = 0; x < width; ++x) {
            SIZE_T index = (SIZE_T)y * (SIZE_T)width + (SIZE_T)x;
            cells[index].Char.UnicodeChar = L' ';
            cells[index].Attributes = textColor;
        }
    }
    DashboardDrawFrame(cells, width, height);
    DashboardPutText(cells, width, height, 3, 1, L"MUDRUNNER FPS UNLOCKER", DashboardColorFrame());
    if (width >= 80) DashboardPutText(cells, width, height, width - 20, 1, L"Автор: LLIEPLLIEHb", DashboardColorGood());

    statusColor = dashboard->hasError ? DashboardColorError() : DashboardColorWarn();
    DashboardPutText(cells, width, height, 3, 3, L"СТАТУС:", textColor);
    DashboardPutText(cells, width, height, 12, 3, dashboard->status, statusColor);

    if (dashboard->processId != 0) {
        swprintf_s(line, ARRAYSIZE(line), L"MudRunner.exe       PID: %lu", dashboard->processId);
    } else {
        swprintf_s(line, ARRAYSIZE(line), L"MudRunner.exe       PID: ---");
    }
    DashboardPutText(cells, width, height, 3, 4, L"ПРОЦЕСС:", textColor);
    DashboardPutText(cells, width, height, 14, 4, line, textColor);

    DashboardPutText(cells, width, height, 3, 5, L"СТАТУС ПОДКЛЮЧЕНИЯ:", textColor);
    DashboardPutText(cells, width, height, 24, 5, dashboard->gameStatus,
        DashboardGameStatusColor(dashboard->gameStatus));

    swprintf_s(line, ARRAYSIZE(line), L"Версия игры: %ls (патч для %ls)",
        dashboard->gameVersion, dashboard->supportedGameVersion);
    DashboardPutText(cells, width, height, 3, 6, line, textColor);
    swprintf_s(line, ARRAYSIZE(line), L"SHA-256 файла: %ls", dashboard->gameSha256);
    DashboardPutText(cells, width, height, 3, 7, line, textColor);
    if (dashboard->monitorRefreshRate != 0) {
        swprintf_s(line, ARRAYSIZE(line), L"Монитор: %lu Гц", dashboard->monitorRefreshRate);
    } else {
        DashboardCopyText(line, ARRAYSIZE(line), L"Монитор: не определён");
    }
    DashboardPutText(cells, width, height, 3, 8, line, textColor);

    if (height > 10) DashboardPutText(cells, width, height, 3, 10, L"СОСТОЯНИЕ ПАТЧЕЙ", DashboardColorFrame());
    DashboardDrawPatch(cells, width, height, 11, L"Лимит кадров (60 FPS → снят)", dashboard->fpsPatchActive);
    DashboardDrawPatch(cells, width, height, 12, L"Шаг симуляции (Δt: 1/60 → фактический)", dashboard->timestepPatchActive);
    DashboardDrawPatch(cells, width, height, 13, L"Чувствительность интерфейса (без множителя Δt)", dashboard->uiPatchActive);
    DashboardDrawPatch(cells, width, height, 14, L"Камера (Δt/1/60: коэффициент 0,25–4×)", dashboard->cameraPatchActive);
    DashboardPutText(cells, width, height, 3, 16, L"ЗАКРЫТИЕ И ПОВТОРНАЯ УСТАНОВКА", DashboardColorFrame());
    DashboardPutText(cells, width, height, 3, 17, L"Ctrl+C — снять патчи и завершить анлокер.", textColor);
    DashboardPutText(cells, width, height, 3, 18, L"Чтобы поставить их снова, оставьте анлокер открытым и перезапустите игру.", textColor);

    bufferSize.X = width;
    bufferSize.Y = height;
    area.Left = info.srWindow.Left;
    area.Top = info.srWindow.Top;
    area.Right = (SHORT)(area.Left + width - 1);
    area.Bottom = (SHORT)(area.Top + height - 1);
    result = WriteConsoleOutputW(dashboard->output, cells, bufferSize, bufferOrigin, &area);
    if (result) dashboard->lastDrawTick = now;

    if (result) {
        SHORT cursorRow = (SHORT)(info.srWindow.Top + height);
        if (cursorRow > info.srWindow.Bottom) cursorRow = info.srWindow.Bottom;
        COORD position;
        position.X = info.srWindow.Left;
        position.Y = cursorRow;
        SetConsoleCursorPosition(dashboard->output, position);
    }
    return result;
}
