#define WIN32_LEAN_AND_MEAN

#include "timesplit.hpp"
#include "timesplit_commands.hpp"
#include <Windows.h>
#include <Windowsx.h>

#pragma comment(lib, "user32")
#pragma comment(lib, "kernel32")

#define CONFIG_FILE_NAME "config.bin"

static AppState sAppState;
static HMENU sMenu;
static POINT sDragOrigin;
static POINT sWindowOrigin;
static bool sIsDragging;
static bool sWindowVisible;
static HWND sHwnd;

static POINT Win32GetWindowPosition(HWND hwnd)
{
    RECT windowRect;
    GetWindowRect(hwnd, &windowRect);

    POINT windowPos;
    windowPos.x = windowRect.left;
    windowPos.y = windowRect.top;
    return windowPos;
}

static BOOL MonitorEnumProc(HMONITOR monitor, HDC hdc, LPRECT rect, LPARAM userData)
{
    MONITORINFO info;
    info.cbSize = sizeof(MONITORINFO);
    GetMonitorInfo(monitor, &info);

    if (PtInRect(&info.rcMonitor, sWindowOrigin))
    {
        sWindowVisible = true;
        return FALSE;
    }

    return TRUE;
}

static void Win32EnsureWindowIsVisible(HWND hwnd)
{
    sWindowOrigin = Win32GetWindowPosition(hwnd);
    sWindowVisible = false;
    EnumDisplayMonitors(NULL, NULL, MonitorEnumProc, 0);

    if (!sWindowVisible)
    {
        MoveWindow(hwnd, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, FALSE);
    }
}

static LRESULT WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_DISPLAYCHANGE: {
        // This message arrives when a display is removed.
        // If the window is only visible on the removed display
        // we ensure it's moved to a better location.
        Win32EnsureWindowIsVisible(hwnd);
        break;
    }
    case WM_CONTEXTMENU: {
        TrackPopupMenu(sMenu, TPM_LEFTALIGN | TPM_LEFTBUTTON, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), 0, hwnd,
                       NULL);
        break;
    }
    case WM_COMMAND: {
        switch (LOWORD(wParam))
        {
        case COMMAND_RESET:
            sAppState.elapsed = 0;
            break;
        case COMMAND_COUNT_UP:
            sAppState.timerStatus = TIMER_STATUS_INCREASING;
            break;
        case COMMAND_QUIT:
            PostQuitMessage(0);
            break;
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        sIsDragging = true;
        sWindowOrigin = Win32GetWindowPosition(hwnd);
        sDragOrigin.x = GET_X_LPARAM(lParam);
        sDragOrigin.y = GET_Y_LPARAM(lParam);

        ClientToScreen(hwnd, &sDragOrigin);
        SetCapture(hwnd);
        break;
    }
    case WM_LBUTTONUP: {
        sIsDragging = false;
        ReleaseCapture();
        break;
    }
    case WM_MOUSEMOVE: {
        if (sIsDragging)
        {
            POINT dragPos;
            dragPos.x = (int)(short)LOWORD(lParam);
            dragPos.y = (int)(short)HIWORD(lParam);
            ClientToScreen(hwnd, &dragPos);

            int offsetX = dragPos.x - sDragOrigin.x;
            int offsetY = dragPos.y - sDragOrigin.y;
            int posX = sWindowOrigin.x + offsetX;
            int posY = sWindowOrigin.y + offsetY;

            MoveWindow(hwnd, posX, posY, WINDOW_WIDTH, WINDOW_HEIGHT, FALSE);
        }

        break;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_ESCAPE)
        {
            PostQuitMessage(0);
        }

        break;
    }
    case WM_DESTROY: {
        PostQuitMessage(0);
        break;
    }
    default: {
        return DefWindowProc(hwnd, message, wParam, lParam);
    }
    }

    return 0;
}

extern "C"
{
    void WinMainCRTStartup()
    {
        WinMain(GetModuleHandle(NULL), NULL, 0, 0);
        ExitProcess(0);
    }
}

int WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdLine, int showCmd)
{
    sIsDragging = false;
    sMenu = GetSubMenu(LoadMenu(instance, "Options"), 0);

    PlatformState platform = {};
    platform.renderWidth = WINDOW_WIDTH;
    platform.renderHeight = WINDOW_HEIGHT;

    POINT windowPos;

    // Read persistent config from disk
    {
        HANDLE file = CreateFile(CONFIG_FILE_NAME, GENERIC_READ, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD bytesRead;
        ReadFile(file, &sAppState, sizeof(sAppState), &bytesRead, NULL);
        ReadFile(file, &windowPos, sizeof(windowPos), &bytesRead, NULL);
        CloseHandle(file);
    }

    // Create window
    {
        WNDCLASS wndClass = {};
        wndClass.lpfnWndProc = WndProc;
        wndClass.hCursor = LoadCursor(NULL, IDC_ARROW);
        wndClass.lpszClassName = "Balance";
        RegisterClass(&wndClass);

        DWORD styleEx = 0;
        styleEx |= WS_EX_TOPMOST;    // Always on top
        styleEx |= WS_EX_LAYERED;    // Semi-transparent (configured later)
        styleEx |= WS_EX_TOOLWINDOW; // No alt-tab window, hidden

        DWORD style = 0;
        style |= WS_POPUP;   // No titlebar
        style |= WS_VISIBLE; // Show immediately

        sHwnd = CreateWindowEx(styleEx, wndClass.lpszClassName, "Balance", style, windowPos.x, windowPos.y,
                               WINDOW_WIDTH, WINDOW_HEIGHT, NULL, NULL, GetModuleHandle(NULL), NULL);

        // Slightly transparent
        SetLayeredWindowAttributes(sHwnd, 0, (int)(255 * 0.9f), LWA_ALPHA);

        // Since this window doesn't show up in the alt-tab or
        // task bar, it is important to ensure it is visible at all times.
        // We explicitly iterate the monitors to ensure we are on-screen.
        Win32EnsureWindowIsVisible(sHwnd);
    }

    // TODO(poe): Timing is handled like a classic game, but since this
    // is a timer app, maybe syncing the deltaTime to a 1-second (or longer)
    // interval would be more effecient. High-FPS (or even consistent
    // time-step) not needed?
    LARGE_INTEGER tickFrequency;
    QueryPerformanceFrequency(&tickFrequency);
    LARGE_INTEGER lastTick;
    QueryPerformanceCounter(&lastTick);

    R_Startup();
    Start(platform, &sAppState);

    bool isRunning = true;
    while (isRunning)
    {
        // Process win32 messages
        MSG msg;

        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                isRunning = false;
            }

            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        // Calculate delta time
        LARGE_INTEGER currentTick;
        QueryPerformanceCounter(&currentTick);
        LONGLONG elapsedTicks = currentTick.QuadPart - lastTick.QuadPart;
        platform.deltaTime = (float)elapsedTicks / (float)tickFrequency.QuadPart;
        lastTick = currentTick;

        // Update mouse state
        POINT mousePosition;
        GetCursorPos(&mousePosition);
        ScreenToClient(sHwnd, &mousePosition);
        platform.mouseX = mousePosition.x;
        platform.mouseY = mousePosition.y;
        platform.mouseHeld = GetKeyState(VK_LBUTTON) < 0;

        Update(platform);
        R_Present();
    }

    // Save persistent config to disk, right before we quit.
    {
        POINT windowPos = Win32GetWindowPosition(sHwnd);
        HANDLE file = CreateFile(CONFIG_FILE_NAME, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD bytesRead;
        WriteFile(file, &sAppState, sizeof(sAppState), &bytesRead, NULL);
        WriteFile(file, &windowPos, sizeof(windowPos), &bytesRead, NULL);
        CloseHandle(file);
    }
}

void *OS_GetNativeWindowHandle()
{
    return sHwnd;
}

Resource OS_LoadResource(const char *name)
{
    HRSRC resInfo = FindResourceA(NULL, name, "CUSTOM");
    HGLOBAL resData = LoadResource(NULL, resInfo);
    void *resPtr = LockResource(resData);
    Resource resource;
    resource.data = resPtr;
    resource.length = SizeofResource(NULL, resInfo);
    return resource;
}
