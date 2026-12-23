#include <string.h>
/*
 * OpenMagic Mouse Settings Application
 *
 * Tray icon + settings window for Magic Mouse configuration.
 * Reads/writes settings from HKCU\SOFTWARE\OpenMagic\MagicMouse.
 * Communicates with the kernel driver via the service named pipe.
 */

#include <windows.h>
#include <dbt.h>
#include <commctrl.h>
#include <strsafe.h>
#include "../common/apple_hid_um.h"
#include "../common/tray.h"
#include "../common/device_monitor.h"
#include "gesture_engine.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "shell32.lib")

#pragma comment(linker, "/manifestdependency:\"type='win32' " \
    "name='Microsoft.Windows.Common-Controls' version='6.0.0.0' " \
    "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' " \
    "language='*'\"")

#define APP_CLASS  L"OpenMagicMouseApp"
#define APP_TITLE  L"OpenMagic Mouse"
#define REG_PATH   L"SOFTWARE\\OpenMagic\\MagicMouse\\UserSettings"

// Control IDs
#define IDC_TAB              1000
// Scroll tab
#define IDC_CHK_SCROLL       1100
#define IDC_CHK_SMOOTH       1101
#define IDC_CHK_INVERT_V     1102
#define IDC_CHK_INVERT_H     1103
#define IDC_CHK_ORTHO        1104
#define IDC_CHK_NO_HORIZ     1105
#define IDC_CHK_ACCEL        1106
#define IDC_SLD_SPEED        1107
#define IDC_LBL_SPEED        1108
// Pointer tab
#define IDC_SLD_PTR_SPEED    1200
#define IDC_CHK_LEFT_HAND    1201
#define IDC_SLD_SPLIT        1202
#define IDC_LBL_PTR_SPEED    1203
#define IDC_LBL_SPLIT        1204
// Gesture tab
#define IDC_CHK_SWIPE_LEFT   1300
#define IDC_CHK_SWIPE_RIGHT  1301
#define IDC_CHK_SWAP_NAV     1302
#define IDC_CHK_TAP_CLICK    1303
#define IDC_CHK_MIDDLE       1304

// App state
static HINSTANCE      g_hInst;
static HWND           g_hWnd;
static HWND           g_hTab;
static HWND           g_tabPages[3];
static DeviceMonitor  g_devMon;
static TrayIcon       g_tray;
static GestureEngine  g_engine;
static GestureSettings g_settings;
static BOOL           g_settingsDirty = FALSE;

// Forward declarations
static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
static void CreateTabControl(HWND parent);
static HWND CreateScrollPage(HWND parent);
static HWND CreatePointerPage(HWND parent);
static HWND CreateGesturePage(HWND parent);
static void ShowTabPage(int index);
static void LoadSettings(void);
static void SaveSettings(void);
static void ApplySettingsToUI(void);
static void ReadSettingsFromUI(void);
static void NotifyServiceSettingsChanged(void);

// Tab pages are plain STATIC windows; forward their children's
// notifications (checkboxes, sliders) to the main window.
static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l,
                                 UINT_PTR id, DWORD_PTR ref)
{
    UNREFERENCED_PARAMETER(id);
    UNREFERENCED_PARAMETER(ref);
    if (m == WM_COMMAND || m == WM_NOTIFY || m == WM_HSCROLL)
        return SendMessage(GetParent(h), m, w, l);
    return DefSubclassProc(h, m, w, l);
}
static void OnDeviceEvent(int idx, BOOL connected, void* ctx);
static void OnBatteryUpdate(int idx, BYTE level, BOOL charging, void* ctx);

// ---------------------------------------------------------------------------
// WinMain
// ---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrev,
                   LPSTR lpCmdLine, int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrev);

    g_hInst = hInstance;

    // Single instance check
    HANDLE mutex = CreateMutex(NULL, FALSE, L"OpenMagicMouseApp_Mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Already running in the tray: bring its window up instead
        HWND existing = FindWindow(APP_CLASS, NULL);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TAB_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEX wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = APP_CLASS;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    RegisterClassEx(&wc);

    g_hWnd = CreateWindowEx(0, APP_CLASS, APP_TITLE,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 480, 420,
        NULL, NULL, hInstance, NULL);

    // Start hidden (tray only), show on demand
    // Login autostart passes /tray: live in the tray, no window
    ShowWindow(g_hWnd, (strstr(lpCmdLine, "/tray") || nCmdShow == SW_SHOWMINIMIZED) ? SW_HIDE : nCmdShow);
    UpdateWindow(g_hWnd);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    CloseHandle(mutex);
    return (int)msg.wParam;
}

// ---------------------------------------------------------------------------
// WndProc
// ---------------------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE:
        LoadSettings();
        CreateTabControl(hwnd);
        ApplySettingsToUI();

        DeviceMonitorInit(&g_devMon, hwnd);
        g_devMon.onDeviceEvent = OnDeviceEvent;
        g_devMon.onBatteryUpdate = OnBatteryUpdate;
        g_devMon.callbackCtx = NULL;
        DeviceMonitorStart(&g_devMon);

        TrayIconCreate(&g_tray, hwnd, g_hInst, &g_devMon);

        GestureEngineInit(&g_engine);
        g_engine.settings = g_settings;
        GestureEngineStart(&g_engine);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_MOUSE_SETTINGS:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;
        case IDM_KEYBOARD_SETTINGS:
            // Launch keyboard app
            ShellExecute(NULL, L"open", L"OpenMagicKeyboard.exe",
                NULL, NULL, SW_SHOW);
            break;
        case IDM_ABOUT:
            MessageBox(hwnd,
                L"OpenMagic Mouse v1.1\n\n"
                L"Open-source driver and utilities for\n"
                L"Apple Magic Mouse on Windows.\n\n"
                L"github.com/bmage95/OpenMagic",
                L"About OpenMagic", MB_OK | MB_ICONINFORMATION);
            break;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            break;
        default:
            // Checkbox/control changes
            if (HIWORD(wParam) == BN_CLICKED) {
                ReadSettingsFromUI();
                SaveSettings();
                g_engine.settings = g_settings;
                NotifyServiceSettingsChanged();
            }
            break;
        }
        return 0;

    case WM_HSCROLL:
        // Slider changes
        ReadSettingsFromUI();
        SaveSettings();
        g_engine.settings = g_settings;
        NotifyServiceSettingsChanged();
        return 0;

    case WM_NOTIFY: {
        NMHDR* nmhdr = (NMHDR*)lParam;
        if (nmhdr->idFrom == IDC_TAB && nmhdr->code == TCN_SELCHANGE) {
            ShowTabPage(TabCtrl_GetCurSel(g_hTab));
        }
        return 0;
    }

    case WM_TRAYICON:
        switch (LOWORD(lParam)) {
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            TrayIconShowContextMenu(&g_tray);
            break;
        case WM_LBUTTONDBLCLK:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;
        }
        return 0;

    case WM_DEVICECHANGE:
        if (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) {
            DeviceMonitorScan(&g_devMon);
            TrayIconUpdateTooltip(&g_tray);
            TrayIconUpdateIcon(&g_tray);
        }
        return TRUE;

    case WM_CLOSE:
        // Minimize to tray instead of closing
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        GestureEngineStop(&g_engine);
        GestureEngineDestroy(&g_engine);
        TrayIconDestroy(&g_tray);
        DeviceMonitorDestroy(&g_devMon);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Tab control and pages
// ---------------------------------------------------------------------------
static void CreateTabControl(HWND parent)
{
    g_hTab = CreateWindowEx(0, WC_TABCONTROL, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        8, 8, 450, 365, parent, (HMENU)IDC_TAB, g_hInst, NULL);

    SendMessage(g_hTab, WM_SETFONT,
        (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);

    TCITEM tie = {0};
    tie.mask = TCIF_TEXT;

    tie.pszText = L"Scrolling";
    TabCtrl_InsertItem(g_hTab, 0, &tie);
    tie.pszText = L"Pointer";
    TabCtrl_InsertItem(g_hTab, 1, &tie);
    tie.pszText = L"Gestures";
    TabCtrl_InsertItem(g_hTab, 2, &tie);

    g_tabPages[0] = CreateScrollPage(parent);
    g_tabPages[1] = CreatePointerPage(parent);
    g_tabPages[2] = CreateGesturePage(parent);

    for (int i = 0; i < 3; i++)
        SetWindowSubclass(g_tabPages[i], PageProc, 1, 0);

    // The tab control was created first and would paint over the pages
    SetWindowPos(g_hTab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    ShowTabPage(0);
}

static HWND MakeCheckBox(HWND parent, int id, const WCHAR* text,
                         int x, int y, int w)
{
    HWND h = CreateWindow(L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        x, y, w, 22, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

static HWND MakeLabel(HWND parent, int id, const WCHAR* text,
                      int x, int y, int w)
{
    HWND h = CreateWindow(L"STATIC", text, WS_CHILD | WS_VISIBLE,
        x, y, w, 20, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

static HWND MakeSlider(HWND parent, int id, int x, int y, int w,
                       int rangeMin, int rangeMax)
{
    HWND h = CreateWindow(TRACKBAR_CLASS, L"",
        WS_CHILD | WS_VISIBLE | TBS_AUTOTICKS,
        x, y, w, 30, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, TBM_SETRANGE, TRUE, MAKELPARAM(rangeMin, rangeMax));
    SendMessage(h, TBM_SETTICFREQ, 10, 0);
    return h;
}

static HWND CreateScrollPage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 434, 330, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeCheckBox(page, IDC_CHK_SCROLL,   L"Enable scrolling",         20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_SMOOTH,   L"Smooth scrolling",         20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_INVERT_V, L"Natural scroll (invert vertical)", 20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_INVERT_H, L"Invert horizontal scroll", 20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_ORTHO,    L"Orthogonal scroll lock",   20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_NO_HORIZ, L"Disable horizontal scroll",20, y, 300); y += 28;
    MakeCheckBox(page, IDC_CHK_ACCEL,    L"Accelerated scrolling",    20, y, 300); y += 36;

    MakeLabel(page, IDC_LBL_SPEED, L"Scroll speed: 65", 20, y, 180);
    MakeSlider(page, IDC_SLD_SPEED, 200, y - 4, 200, 1, 100);

    return page;
}

static HWND CreatePointerPage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 434, 330, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeLabel(page, IDC_LBL_PTR_SPEED, L"Pointer speed: 2", 20, y, 180);
    MakeSlider(page, IDC_SLD_PTR_SPEED, 200, y - 4, 200, 1, 10);
    y += 44;

    MakeCheckBox(page, IDC_CHK_LEFT_HAND, L"Left-handed mode", 20, y, 300);
    y += 36;

    MakeLabel(page, IDC_LBL_SPLIT, L"L/R button split: 55%", 20, y, 200);
    MakeSlider(page, IDC_SLD_SPLIT, 200, y - 4, 200, 30, 70);

    return page;
}

static HWND CreateGesturePage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 434, 330, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeCheckBox(page, IDC_CHK_SWIPE_LEFT,  L"Two-finger swipe: Navigate back",    20, y, 350); y += 28;
    MakeCheckBox(page, IDC_CHK_SWIPE_RIGHT, L"Two-finger swipe: Navigate forward",  20, y, 350); y += 28;
    MakeCheckBox(page, IDC_CHK_SWAP_NAV,    L"Swap swipe direction",                20, y, 350); y += 36;
    MakeCheckBox(page, IDC_CHK_TAP_CLICK,   L"Tap to click",                        20, y, 350); y += 28;
    MakeCheckBox(page, IDC_CHK_MIDDLE,      L"Three-finger middle click",            20, y, 350);

    return page;
}

static void ShowTabPage(int index)
{
    for (int i = 0; i < 3; i++)
        ShowWindow(g_tabPages[i], (i == index) ? SW_SHOW : SW_HIDE);
}

// ---------------------------------------------------------------------------
// Settings read/write
// ---------------------------------------------------------------------------
static void LoadSettings(void)
{
    // Defaults matching the user's current configuration
    g_settings.scrollEnabled = TRUE;
    g_settings.smoothScroll = TRUE;
    g_settings.invertVertical = TRUE;
    g_settings.invertHorizontal = TRUE;
    g_settings.orthogonalOnly = TRUE;
    g_settings.noHorizontalScroll = TRUE;
    g_settings.accelerated = TRUE;
    g_settings.scrollSpeed = 65;
    g_settings.swipeNavigateLeft = TRUE;
    g_settings.swipeNavigateRight = TRUE;
    g_settings.swapNavigate = TRUE;
    g_settings.swipeUp = FALSE;
    g_settings.swipeDown = FALSE;
    g_settings.tapToClick = FALSE;
    g_settings.doubleTapDrag = FALSE;
    g_settings.basePointerSpeed = 2;
    g_settings.leftHanded = FALSE;
    g_settings.leftRightSplit = 55;
    g_settings.middleClick = FALSE;
    g_settings.middleClickKind = 0;

    HKEY hKey;
    if (RegOpenKeyEx(HKEY_CURRENT_USER, REG_PATH, 0, KEY_READ, &hKey)
        == ERROR_SUCCESS) {
        DWORD val, size;

        #define RD(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) \
                == ERROR_SUCCESS) g_settings.field = (val != 0);

        #define RDI(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) \
                == ERROR_SUCCESS) g_settings.field = (int)val;

        RD("usScrolling", scrollEnabled);
        RD("usScrollingSmooth", smoothScroll);
        RD("usScrollingInverseVerti", invertVertical);
        RD("usScrollingInverseHori", invertHorizontal);
        RD("usScrollOrthogonalOnly", orthogonalOnly);
        RD("usScrollingNoHorizontal", noHorizontalScroll);
        RD("usScrollAccelerated", accelerated);
        RDI("usScrollSpeed", scrollSpeed);
        RD("usSwipeNavigateLeft", swipeNavigateLeft);
        RD("usSwipeNavigateRight", swipeNavigateRight);
        RD("usSwapNavigate", swapNavigate);
        RD("m1TapToClick", tapToClick);
        RDI("usBasePointerSpeed", basePointerSpeed);
        RD("dsLeftHanded", leftHanded);
        RDI("dsLeftRightButtonSplit", leftRightSplit);
        RD("usMiddleClick", middleClick);

        #undef RD
        #undef RDI
        RegCloseKey(hKey);
    }
}

static void SaveSettings(void)
{
    HKEY hKey;
    DWORD disp;
    if (RegCreateKeyEx(HKEY_CURRENT_USER, REG_PATH, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, &disp)
        != ERROR_SUCCESS) return;

    #define WR(name, val) { \
        DWORD d = (DWORD)(val); \
        RegSetValueEx(hKey, L##name, 0, REG_DWORD, (LPBYTE)&d, sizeof(DWORD)); \
    }

    WR("usScrolling", g_settings.scrollEnabled);
    WR("usScrollingSmooth", g_settings.smoothScroll);
    WR("usScrollingInverseVerti", g_settings.invertVertical);
    WR("usScrollingInverseHori", g_settings.invertHorizontal);
    WR("usScrollOrthogonalOnly", g_settings.orthogonalOnly);
    WR("usScrollingNoHorizontal", g_settings.noHorizontalScroll);
    WR("usScrollAccelerated", g_settings.accelerated);
    WR("usScrollSpeed", g_settings.scrollSpeed);
    WR("usSwipeNavigateLeft", g_settings.swipeNavigateLeft);
    WR("usSwipeNavigateRight", g_settings.swipeNavigateRight);
    WR("usSwapNavigate", g_settings.swapNavigate);
    WR("m1TapToClick", g_settings.tapToClick);
    WR("usBasePointerSpeed", g_settings.basePointerSpeed);
    WR("dsLeftHanded", g_settings.leftHanded);
    WR("dsLeftRightButtonSplit", g_settings.leftRightSplit);
    WR("usMiddleClick", g_settings.middleClick);

    #undef WR
    RegCloseKey(hKey);
}

static void ApplySettingsToUI(void)
{
    // Scroll page
    CheckDlgButton(g_tabPages[0], IDC_CHK_SCROLL,   g_settings.scrollEnabled   ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_SMOOTH,   g_settings.smoothScroll    ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_INVERT_V, g_settings.invertVertical  ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_INVERT_H, g_settings.invertHorizontal? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_ORTHO,    g_settings.orthogonalOnly  ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_NO_HORIZ, g_settings.noHorizontalScroll ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[0], IDC_CHK_ACCEL,    g_settings.accelerated     ? BST_CHECKED : BST_UNCHECKED);

    HWND sldSpeed = GetDlgItem(g_tabPages[0], IDC_SLD_SPEED);
    SendMessage(sldSpeed, TBM_SETPOS, TRUE, g_settings.scrollSpeed);

    WCHAR buf[32];
    StringCchPrintf(buf, 32, L"Scroll speed: %d", g_settings.scrollSpeed);
    SetDlgItemText(g_tabPages[0], IDC_LBL_SPEED, buf);

    // Pointer page
    HWND sldPtr = GetDlgItem(g_tabPages[1], IDC_SLD_PTR_SPEED);
    SendMessage(sldPtr, TBM_SETPOS, TRUE, g_settings.basePointerSpeed);

    StringCchPrintf(buf, 32, L"Pointer speed: %d", g_settings.basePointerSpeed);
    SetDlgItemText(g_tabPages[1], IDC_LBL_PTR_SPEED, buf);

    CheckDlgButton(g_tabPages[1], IDC_CHK_LEFT_HAND, g_settings.leftHanded ? BST_CHECKED : BST_UNCHECKED);

    HWND sldSplit = GetDlgItem(g_tabPages[1], IDC_SLD_SPLIT);
    SendMessage(sldSplit, TBM_SETPOS, TRUE, g_settings.leftRightSplit);

    StringCchPrintf(buf, 32, L"L/R button split: %d%%", g_settings.leftRightSplit);
    SetDlgItemText(g_tabPages[1], IDC_LBL_SPLIT, buf);

    // Gesture page
    CheckDlgButton(g_tabPages[2], IDC_CHK_SWIPE_LEFT,  g_settings.swipeNavigateLeft  ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[2], IDC_CHK_SWIPE_RIGHT, g_settings.swipeNavigateRight ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[2], IDC_CHK_SWAP_NAV,    g_settings.swapNavigate       ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[2], IDC_CHK_TAP_CLICK,   g_settings.tapToClick         ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[2], IDC_CHK_MIDDLE,      g_settings.middleClick        ? BST_CHECKED : BST_UNCHECKED);
}

static void ReadSettingsFromUI(void)
{
    g_settings.scrollEnabled     = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_SCROLL)   == BST_CHECKED;
    g_settings.smoothScroll      = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_SMOOTH)   == BST_CHECKED;
    g_settings.invertVertical    = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_INVERT_V) == BST_CHECKED;
    g_settings.invertHorizontal  = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_INVERT_H) == BST_CHECKED;
    g_settings.orthogonalOnly    = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_ORTHO)    == BST_CHECKED;
    g_settings.noHorizontalScroll= IsDlgButtonChecked(g_tabPages[0], IDC_CHK_NO_HORIZ) == BST_CHECKED;
    g_settings.accelerated       = IsDlgButtonChecked(g_tabPages[0], IDC_CHK_ACCEL)    == BST_CHECKED;

    HWND sldSpeed = GetDlgItem(g_tabPages[0], IDC_SLD_SPEED);
    g_settings.scrollSpeed = (int)SendMessage(sldSpeed, TBM_GETPOS, 0, 0);

    WCHAR buf[32];
    StringCchPrintf(buf, 32, L"Scroll speed: %d", g_settings.scrollSpeed);
    SetDlgItemText(g_tabPages[0], IDC_LBL_SPEED, buf);

    HWND sldPtr = GetDlgItem(g_tabPages[1], IDC_SLD_PTR_SPEED);
    g_settings.basePointerSpeed = (int)SendMessage(sldPtr, TBM_GETPOS, 0, 0);

    StringCchPrintf(buf, 32, L"Pointer speed: %d", g_settings.basePointerSpeed);
    SetDlgItemText(g_tabPages[1], IDC_LBL_PTR_SPEED, buf);

    g_settings.leftHanded = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_LEFT_HAND) == BST_CHECKED;

    HWND sldSplit = GetDlgItem(g_tabPages[1], IDC_SLD_SPLIT);
    g_settings.leftRightSplit = (int)SendMessage(sldSplit, TBM_GETPOS, 0, 0);

    StringCchPrintf(buf, 32, L"L/R button split: %d%%", g_settings.leftRightSplit);
    SetDlgItemText(g_tabPages[1], IDC_LBL_SPLIT, buf);

    g_settings.swipeNavigateLeft  = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_SWIPE_LEFT)  == BST_CHECKED;
    g_settings.swipeNavigateRight = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_SWIPE_RIGHT) == BST_CHECKED;
    g_settings.swapNavigate       = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_SWAP_NAV)    == BST_CHECKED;
    g_settings.tapToClick         = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_TAP_CLICK)   == BST_CHECKED;
    g_settings.middleClick        = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_MIDDLE)      == BST_CHECKED;
}

// ---------------------------------------------------------------------------
// Service notification
// ---------------------------------------------------------------------------
static void NotifyServiceSettingsChanged(void)
{
    HANDLE hPipe = CreateFile(PIPE_MOUSE,
        GENERIC_READ | GENERIC_WRITE, 0, NULL,
        OPEN_EXISTING, 0, NULL);
    if (hPipe == INVALID_HANDLE_VALUE) return;

    IPC_HEADER msg = {0};
    msg.size = sizeof(IPC_HEADER);
    msg.type = MSG_SETTINGS_CHANGED;
    DWORD written;
    WriteFile(hPipe, &msg, sizeof(msg), &written, NULL);

    CloseHandle(hPipe);
}

// ---------------------------------------------------------------------------
// Callbacks
// ---------------------------------------------------------------------------
static void OnDeviceEvent(int idx, BOOL connected, void* ctx)
{
    UNREFERENCED_PARAMETER(ctx);
    MagicDevice* dev = &g_devMon.devices[idx];

    WCHAR title[64], body[128];
    if (connected) {
        StringCchPrintf(title, 64, L"%s Connected", dev->name);
        StringCchPrintf(body, 128, L"%s is now available.",  dev->name);
    } else {
        StringCchPrintf(title, 64, L"%s Disconnected", dev->name);
        StringCchPrintf(body, 128, L"%s has been disconnected.", dev->name);
    }
    TrayIconShowBalloon(&g_tray, title, body,
        connected ? NIIF_INFO : NIIF_WARNING);
    TrayIconUpdateTooltip(&g_tray);
    TrayIconUpdateIcon(&g_tray);
}

static void OnBatteryUpdate(int idx, BYTE level, BOOL charging, void* ctx)
{
    UNREFERENCED_PARAMETER(ctx);
    UNREFERENCED_PARAMETER(idx);
    UNREFERENCED_PARAMETER(level);
    UNREFERENCED_PARAMETER(charging);

    TrayIconUpdateTooltip(&g_tray);
    TrayIconUpdateIcon(&g_tray);

    // Low battery warning
    if (!charging && level > 0 && level <= 10) {
        MagicDevice* dev = &g_devMon.devices[idx];
        WCHAR body[128];
        StringCchPrintf(body, 128, L"%s battery is at %d%%!", dev->name, level);
        TrayIconShowBalloon(&g_tray, L"Low Battery", body, NIIF_WARNING);
    }
}
