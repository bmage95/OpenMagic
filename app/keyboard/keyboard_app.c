#include <string.h>
/*
 * OpenMagic Keyboard Settings Application
 *
 * Tray icon + settings window for Magic Keyboard configuration.
 * Modifier remapping, function key settings, ISO swap, app launch keys.
 */

#include <windows.h>
#include <commctrl.h>
#include <setupapi.h>
#include <strsafe.h>
#include "../common/apple_hid_um.h"
#include "../common/tray.h"
#include "../common/device_monitor.h"
#include "openmagic_kb_wire.h"

// {B28812FC-53E1-4035-9EE6-190ED0EF6025}
static const GUID GUID_DEVINTERFACE_MAGICKEYBOARD_PDO = {
    0xB28812FC, 0x53E1, 0x4035, {0x9E, 0xE6, 0x19, 0x0E, 0xD0, 0xEF, 0x60, 0x25}
};
#define IOCTL_MAGICKB_SET_SETTINGS \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)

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

#define APP_CLASS  L"OpenMagicKeyboardApp"
#define APP_TITLE  L"OpenMagic Keyboard"
#define REG_PATH   L"SOFTWARE\\OpenMagic\\MagicKeyboard"

// Control IDs
#define IDC_TAB              2000
// Modifiers tab
#define IDC_CMB_CMD_LEFT     2100
#define IDC_CMB_CMD_RIGHT    2101
#define IDC_CMB_CTRL_LEFT    2102
#define IDC_CMB_CTRL_RIGHT   2103
#define IDC_CMB_OPT_LEFT     2104
#define IDC_CMB_OPT_RIGHT    2105
#define IDC_CMB_FN           2106
#define IDC_CMB_CAPSLOCK     2107
// Function keys tab
#define IDC_CHK_DIRECT_FKEYS 2200
#define IDC_CHK_F13_PRTSC    2201
#define IDC_CHK_F14_SCRLK    2202
#define IDC_CHK_F15_PAUSE    2203
#define IDC_CHK_F16_APP      2204
#define IDC_CHK_F17_APP      2205
#define IDC_CHK_F18_APP      2206
#define IDC_CHK_F19_APP      2207
#define IDC_EDT_F16_PATH     2208
#define IDC_EDT_F17_PATH     2209
#define IDC_EDT_F18_PATH     2210
#define IDC_EDT_F19_PATH     2211
#define IDC_BTN_F16_BROWSE   2212
#define IDC_BTN_F17_BROWSE   2213
#define IDC_BTN_F18_BROWSE   2214
#define IDC_BTN_F19_BROWSE   2215
// Layout tab
#define IDC_CHK_ISO_SWAP     2300
#define IDC_CMB_EJECT        2301
#define IDC_CHK_SLEEP        2302
#define IDC_CMB_LAYOUT       2303

static HINSTANCE      g_hInst;
static HWND           g_hWnd;
static HWND           g_hTab;
static HWND           g_tabPages[3];
static DeviceMonitor  g_devMon;
static TrayIcon       g_tray;
static KB_SETTINGS_UM g_kbSettings;

static const WCHAR* g_modNames[] = {
    L"(None)",         // 0
    L"Shift Left",     // 1
    L"Shift Right",    // 2
    L"Ctrl Left",      // 3
    L"Ctrl Right",     // 4
    L"Alt Left",       // 5
    L"Alt Right",      // 6
    L"Win Left",       // 7
    L"Win Right",      // 8
    L"Fn",             // 9
    L"Caps Lock"       // 10
};
#define MOD_NAME_COUNT 11

// Eject ("disk") key reassignment. Names shown in the dropdown, with the
// matching HID keyboard usage the driver emits (0x00 = pass through, 0xFF = off).
static const WCHAR* g_ejectNames[] = {
    L"Print Screen (default)",
    L"Delete",
    L"Insert",
    L"Scroll Lock",
    L"Pause / Break",
    L"Media Eject (pass through)",
    L"Disabled"
};
static const ULONG g_ejectUsages[] = {
    0x46,  /* Print Screen */
    0x4C,  /* Delete Forward */
    0x49,  /* Insert */
    0x47,  /* Scroll Lock */
    0x48,  /* Pause */
    0x00,  /* pass through */
    0xFF   /* disabled */
};
#define EJECT_OPTION_COUNT (sizeof(g_ejectUsages)/sizeof(g_ejectUsages[0]))

static const WCHAR* g_layoutNames[] = {
    L"ANSI (US)",
    L"ISO (International)",
    L"JIS (Japanese)"
};

static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
static void CreateTabControl(HWND parent);
static HWND CreateModifiersPage(HWND parent);
static HWND CreateFunctionPage(HWND parent);
static HWND CreateLayoutPage(HWND parent);
static void ShowTabPage(int index);
static void LoadSettings(void);
static void SaveSettings(void);
static void ApplySettingsToUI(void);
static void ReadSettingsFromUI(void);
static void NotifyServiceSettingsChanged(void);
static void PushSettingsToDriver(void);
static void BrowseForApp(HWND editCtrl);

// Tab pages are plain STATIC windows; forward their children's
// notifications to the main window so setting changes are seen.
static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l,
                                 UINT_PTR id, DWORD_PTR ref)
{
    UNREFERENCED_PARAMETER(id);
    UNREFERENCED_PARAMETER(ref);
    if (m == WM_COMMAND || m == WM_NOTIFY || m == WM_HSCROLL)
        return SendMessage(GetParent(h), m, w, l);
    return DefSubclassProc(h, m, w, l);
}

static HWND MakeCombo(HWND parent, int id, int x, int y, int w,
                      const WCHAR** items, int count, int sel)
{
    HWND h = CreateWindow(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        x, y, w, 200, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    for (int i = 0; i < count; i++)
        SendMessage(h, CB_ADDSTRING, 0, (LPARAM)items[i]);
    SendMessage(h, CB_SETCURSEL, sel, 0);
    return h;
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

static HWND MakeLabel(HWND parent, const WCHAR* text, int x, int y, int w)
{
    HWND h = CreateWindow(L"STATIC", text, WS_CHILD | WS_VISIBLE,
        x, y, w, 20, parent, NULL, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

static HWND MakeEdit(HWND parent, int id, int x, int y, int w)
{
    HWND h = CreateWindowEx(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        x, y, w, 22, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

static HWND MakeButton(HWND parent, int id, const WCHAR* text,
                       int x, int y, int w)
{
    HWND h = CreateWindow(L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        x, y, w, 24, parent, (HMENU)(INT_PTR)id, g_hInst, NULL);
    SendMessage(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return h;
}

// ---------------------------------------------------------------------------
// WinMain
// ---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrev,
                   LPSTR lpCmdLine, int nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrev);

    g_hInst = hInstance;

    HANDLE mutex = CreateMutex(NULL, FALSE, L"OpenMagicKeyboardApp_Mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindow(APP_CLASS, NULL);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TAB_CLASSES };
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
        CW_USEDEFAULT, CW_USEDEFAULT, 500, 480,
        NULL, NULL, hInstance, NULL);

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
        PushSettingsToDriver();

        DeviceMonitorInit(&g_devMon, hwnd);
        DeviceMonitorStart(&g_devMon);
        TrayIconCreate(&g_tray, hwnd, g_hInst, &g_devMon);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_MOUSE_SETTINGS:
            ShellExecute(NULL, L"open", L"OpenMagicMouse.exe",
                NULL, NULL, SW_SHOW);
            break;
        case IDM_KEYBOARD_SETTINGS:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;
        case IDM_ABOUT:
            MessageBox(hwnd,
                L"OpenMagic Keyboard v1.1\n\n"
                L"Open-source driver and utilities for\n"
                L"Apple Magic Keyboard on Windows.\n\n"
                L"github.com/bmage95/OpenMagic",
                L"About OpenMagic", MB_OK | MB_ICONINFORMATION);
            break;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            break;
        case IDC_BTN_F16_BROWSE: BrowseForApp(GetDlgItem(g_tabPages[1], IDC_EDT_F16_PATH)); break;
        case IDC_BTN_F17_BROWSE: BrowseForApp(GetDlgItem(g_tabPages[1], IDC_EDT_F17_PATH)); break;
        case IDC_BTN_F18_BROWSE: BrowseForApp(GetDlgItem(g_tabPages[1], IDC_EDT_F18_PATH)); break;
        case IDC_BTN_F19_BROWSE: BrowseForApp(GetDlgItem(g_tabPages[1], IDC_EDT_F19_PATH)); break;
        default:
            if (HIWORD(wParam) == BN_CLICKED || HIWORD(wParam) == CBN_SELCHANGE) {
                ReadSettingsFromUI();
                SaveSettings();
                PushSettingsToDriver();
                NotifyServiceSettingsChanged();
            }
            break;
        }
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
        DeviceMonitorScan(&g_devMon);
        TrayIconUpdateTooltip(&g_tray);
        TrayIconUpdateIcon(&g_tray);
        // A reconnected keyboard starts with driver defaults: resend ours
        PushSettingsToDriver();
        return TRUE;

    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        TrayIconDestroy(&g_tray);
        DeviceMonitorDestroy(&g_devMon);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Tab control
// ---------------------------------------------------------------------------
static void CreateTabControl(HWND parent)
{
    g_hTab = CreateWindowEx(0, WC_TABCONTROL, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        8, 8, 470, 425, parent, (HMENU)IDC_TAB, g_hInst, NULL);
    SendMessage(g_hTab, WM_SETFONT,
        (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);

    TCITEM tie = {0};
    tie.mask = TCIF_TEXT;

    tie.pszText = L"Modifiers";
    TabCtrl_InsertItem(g_hTab, 0, &tie);
    tie.pszText = L"Function Keys";
    TabCtrl_InsertItem(g_hTab, 1, &tie);
    tie.pszText = L"Layout";
    TabCtrl_InsertItem(g_hTab, 2, &tie);

    g_tabPages[0] = CreateModifiersPage(parent);
    g_tabPages[1] = CreateFunctionPage(parent);
    g_tabPages[2] = CreateLayoutPage(parent);

    for (int i = 0; i < 3; i++)
        SetWindowSubclass(g_tabPages[i], PageProc, 1, 0);

    // The tab control was created first, so it sits above the pages and
    // paints over them; push it to the bottom of the z-order.
    SetWindowPos(g_hTab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    ShowTabPage(0);
}

static void ShowTabPage(int index)
{
    for (int i = 0; i < 3; i++)
        ShowWindow(g_tabPages[i], (i == index) ? SW_SHOW : SW_HIDE);
}

static HWND CreateModifiersPage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 454, 390, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeLabel(page, L"Map Apple modifier keys to Windows equivalents:", 20, y, 400);
    y += 30;

    struct { const WCHAR* label; int id; } rows[] = {
        { L"Command Left:",  IDC_CMB_CMD_LEFT },
        { L"Command Right:", IDC_CMB_CMD_RIGHT },
        { L"Control Left:",  IDC_CMB_CTRL_LEFT },
        { L"Control Right:", IDC_CMB_CTRL_RIGHT },
        { L"Option Left:",   IDC_CMB_OPT_LEFT },
        { L"Option Right:",  IDC_CMB_OPT_RIGHT },
        { L"Fn:",            IDC_CMB_FN },
        { L"Caps Lock:",     IDC_CMB_CAPSLOCK },
    };

    for (int i = 0; i < 8; i++) {
        MakeLabel(page, rows[i].label, 20, y + 3, 130);
        MakeCombo(page, rows[i].id, 160, y, 180,
            g_modNames, MOD_NAME_COUNT, 0);
        y += 32;
    }

    return page;
}

static HWND CreateFunctionPage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 454, 390, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeCheckBox(page, IDC_CHK_DIRECT_FKEYS, L"Use F1-F12 as standard function keys (no Fn needed)", 20, y, 400);
    y += 32;

    MakeCheckBox(page, IDC_CHK_F13_PRTSC, L"F13 -> Print Screen",  20, y, 300); y += 26;
    MakeCheckBox(page, IDC_CHK_F14_SCRLK, L"F14 -> Scroll Lock",   20, y, 300); y += 26;
    MakeCheckBox(page, IDC_CHK_F15_PAUSE, L"F15 -> Pause/Break",   20, y, 300); y += 32;

    MakeLabel(page, L"App launch keys:", 20, y, 200); y += 24;

    struct { int chkId; int edtId; int btnId; const WCHAR* label; } fkeys[] = {
        { IDC_CHK_F16_APP, IDC_EDT_F16_PATH, IDC_BTN_F16_BROWSE, L"F16:" },
        { IDC_CHK_F17_APP, IDC_EDT_F17_PATH, IDC_BTN_F17_BROWSE, L"F17:" },
        { IDC_CHK_F18_APP, IDC_EDT_F18_PATH, IDC_BTN_F18_BROWSE, L"F18:" },
        { IDC_CHK_F19_APP, IDC_EDT_F19_PATH, IDC_BTN_F19_BROWSE, L"F19:" },
    };

    for (int i = 0; i < 4; i++) {
        MakeCheckBox(page, fkeys[i].chkId, fkeys[i].label, 20, y, 50);
        MakeEdit(page, fkeys[i].edtId, 75, y, 280);
        MakeButton(page, fkeys[i].btnId, L"...", 360, y, 30);
        y += 30;
    }

    return page;
}

static HWND CreateLayoutPage(HWND parent)
{
    HWND page = CreateWindow(L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS,
        16, 36, 454, 390, parent, NULL, g_hInst, NULL);

    int y = 10;
    MakeLabel(page, L"Keyboard layout:", 20, y + 3, 130);
    MakeCombo(page, IDC_CMB_LAYOUT, 160, y, 180,
        g_layoutNames, 3, 0);
    y += 38;

    MakeCheckBox(page, IDC_CHK_ISO_SWAP,
        L"Swap backtick/section keys (ISO keyboards)", 20, y, 380);
    y += 32;

    MakeLabel(page, L"Eject key action:", 20, y + 3, 130);
    MakeCombo(page, IDC_CMB_EJECT, 160, y, 180,
        g_ejectNames, (int)EJECT_OPTION_COUNT, 0);
    y += 38;

    MakeCheckBox(page, IDC_CHK_SLEEP,
        L"Power key sends sleep command", 20, y, 350);

    return page;
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
static void LoadSettings(void)
{
    // Defaults from the user's current config
    g_kbSettings.directFKeys = TRUE;
    g_kbSettings.isoSwapKeys = TRUE;
    g_kbSettings.sleepShortcut = TRUE;
    g_kbSettings.ejectMapping = 0;  // Print Screen (default)
    g_kbSettings.f13PrintScreen = TRUE;
    g_kbSettings.f14ScrollLock = TRUE;
    g_kbSettings.f15PauseBreak = TRUE;

    g_kbSettings.mkCommandLeft  = MODMAP_CTRL_LEFT;
    g_kbSettings.mkCommandRight = MODMAP_WIN_RIGHT;
    g_kbSettings.mkControlLeft  = MODMAP_WIN_LEFT;
    g_kbSettings.mkControlRight = MODMAP_CTRL_RIGHT;
    g_kbSettings.mkOptionLeft   = MODMAP_ALT_LEFT;
    g_kbSettings.mkOptionRight  = MODMAP_ALT_RIGHT;
    g_kbSettings.mkFn           = MODMAP_FN;
    g_kbSettings.mkCapsLock     = MODMAP_CAPSLOCK;

    g_kbSettings.f16InApp = TRUE;
    g_kbSettings.f17InApp = TRUE;
    g_kbSettings.f18InApp = TRUE;
    g_kbSettings.f19InApp = TRUE;
    wcscpy_s(g_kbSettings.f16App, MAX_PATH, L"explorer.exe");
    wcscpy_s(g_kbSettings.f17App, MAX_PATH, L"calc.exe");
    wcscpy_s(g_kbSettings.f18App, MAX_PATH, L"notepad.exe");
    wcscpy_s(g_kbSettings.f19App, MAX_PATH, L"taskmgr.exe");

    g_kbSettings.layout = KB_LAYOUT_ANSI;

    HKEY hKey;
    if (RegOpenKeyEx(HKEY_CURRENT_USER, REG_PATH, 0, KEY_READ, &hKey)
        == ERROR_SUCCESS) {
        DWORD val, size;

        #define RD(name, field) \
            size = sizeof(DWORD); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)&val, &size) \
                == ERROR_SUCCESS) g_kbSettings.field = val;

        RD("DirectFKeys", directFKeys);
        RD("IsoSwapKeys", isoSwapKeys);
        RD("SleepShortcut", sleepShortcut);
        RD("EjectMapping", ejectMapping);
        RD("F13PrintScreen", f13PrintScreen);
        RD("F14ScrollLock", f14ScrollLock);
        RD("F15PauseBreak", f15PauseBreak);
        RD("mkCommandLeft", mkCommandLeft);
        RD("mkCommandRight", mkCommandRight);
        RD("mkControlLeft", mkControlLeft);
        RD("mkControlRight", mkControlRight);
        RD("mkOptionLeft", mkOptionLeft);
        RD("mkOptionRight", mkOptionRight);
        RD("mkFn", mkFn);
        RD("mkCapsLock", mkCapsLock);
        RD("F16InApp", f16InApp);
        RD("F17InApp", f17InApp);
        RD("F18InApp", f18InApp);
        RD("F19InApp", f19InApp);
        RD("Layout", layout);

        WCHAR buf[MAX_PATH]; DWORD bufSize;
        #define RDS(name, field) \
            bufSize = sizeof(buf); \
            if (RegQueryValueEx(hKey, L##name, NULL, NULL, (LPBYTE)buf, &bufSize) \
                == ERROR_SUCCESS) wcscpy_s(g_kbSettings.field, MAX_PATH, buf);

        RDS("F16App", f16App);
        RDS("F17App", f17App);
        RDS("F18App", f18App);
        RDS("F19App", f19App);

        #undef RD
        #undef RDS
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
    #define WRS(name, val) \
        RegSetValueEx(hKey, L##name, 0, REG_SZ, (LPBYTE)(val), \
            (DWORD)((wcslen(val) + 1) * sizeof(WCHAR)));

    WR("DirectFKeys", g_kbSettings.directFKeys);
    WR("IsoSwapKeys", g_kbSettings.isoSwapKeys);
    WR("SleepShortcut", g_kbSettings.sleepShortcut);
    WR("EjectMapping", g_kbSettings.ejectMapping);
    WR("F13PrintScreen", g_kbSettings.f13PrintScreen);
    WR("F14ScrollLock", g_kbSettings.f14ScrollLock);
    WR("F15PauseBreak", g_kbSettings.f15PauseBreak);
    WR("mkCommandLeft", g_kbSettings.mkCommandLeft);
    WR("mkCommandRight", g_kbSettings.mkCommandRight);
    WR("mkControlLeft", g_kbSettings.mkControlLeft);
    WR("mkControlRight", g_kbSettings.mkControlRight);
    WR("mkOptionLeft", g_kbSettings.mkOptionLeft);
    WR("mkOptionRight", g_kbSettings.mkOptionRight);
    WR("mkFn", g_kbSettings.mkFn);
    WR("mkCapsLock", g_kbSettings.mkCapsLock);
    WR("F16InApp", g_kbSettings.f16InApp);
    WR("F17InApp", g_kbSettings.f17InApp);
    WR("F18InApp", g_kbSettings.f18InApp);
    WR("F19InApp", g_kbSettings.f19InApp);
    WR("Layout", g_kbSettings.layout);
    WRS("F16App", g_kbSettings.f16App);
    WRS("F17App", g_kbSettings.f17App);
    WRS("F18App", g_kbSettings.f18App);
    WRS("F19App", g_kbSettings.f19App);

    #undef WR
    #undef WRS
    RegCloseKey(hKey);
}

static void ApplySettingsToUI(void)
{
    // Modifiers
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_CMD_LEFT,  CB_SETCURSEL, g_kbSettings.mkCommandLeft, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_CMD_RIGHT, CB_SETCURSEL, g_kbSettings.mkCommandRight, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_CTRL_LEFT, CB_SETCURSEL, g_kbSettings.mkControlLeft, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_CTRL_RIGHT,CB_SETCURSEL, g_kbSettings.mkControlRight, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_OPT_LEFT,  CB_SETCURSEL, g_kbSettings.mkOptionLeft, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_OPT_RIGHT, CB_SETCURSEL, g_kbSettings.mkOptionRight, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_FN,        CB_SETCURSEL, g_kbSettings.mkFn, 0);
    SendDlgItemMessage(g_tabPages[0], IDC_CMB_CAPSLOCK,  CB_SETCURSEL, g_kbSettings.mkCapsLock, 0);

    // Function keys
    CheckDlgButton(g_tabPages[1], IDC_CHK_DIRECT_FKEYS, g_kbSettings.directFKeys ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F13_PRTSC,    g_kbSettings.f13PrintScreen ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F14_SCRLK,    g_kbSettings.f14ScrollLock ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F15_PAUSE,    g_kbSettings.f15PauseBreak ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F16_APP,      g_kbSettings.f16InApp ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F17_APP,      g_kbSettings.f17InApp ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F18_APP,      g_kbSettings.f18InApp ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(g_tabPages[1], IDC_CHK_F19_APP,      g_kbSettings.f19InApp ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemText(g_tabPages[1], IDC_EDT_F16_PATH, g_kbSettings.f16App);
    SetDlgItemText(g_tabPages[1], IDC_EDT_F17_PATH, g_kbSettings.f17App);
    SetDlgItemText(g_tabPages[1], IDC_EDT_F18_PATH, g_kbSettings.f18App);
    SetDlgItemText(g_tabPages[1], IDC_EDT_F19_PATH, g_kbSettings.f19App);

    // Layout
    SendDlgItemMessage(g_tabPages[2], IDC_CMB_LAYOUT, CB_SETCURSEL, g_kbSettings.layout, 0);
    CheckDlgButton(g_tabPages[2], IDC_CHK_ISO_SWAP, g_kbSettings.isoSwapKeys ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessage(g_tabPages[2], IDC_CMB_EJECT, CB_SETCURSEL, g_kbSettings.ejectMapping, 0);
    CheckDlgButton(g_tabPages[2], IDC_CHK_SLEEP, g_kbSettings.sleepShortcut ? BST_CHECKED : BST_UNCHECKED);
}

static void ReadSettingsFromUI(void)
{
    // Modifiers
    g_kbSettings.mkCommandLeft  = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_CMD_LEFT,  CB_GETCURSEL, 0, 0);
    g_kbSettings.mkCommandRight = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_CMD_RIGHT, CB_GETCURSEL, 0, 0);
    g_kbSettings.mkControlLeft  = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_CTRL_LEFT, CB_GETCURSEL, 0, 0);
    g_kbSettings.mkControlRight = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_CTRL_RIGHT,CB_GETCURSEL, 0, 0);
    g_kbSettings.mkOptionLeft   = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_OPT_LEFT,  CB_GETCURSEL, 0, 0);
    g_kbSettings.mkOptionRight  = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_OPT_RIGHT, CB_GETCURSEL, 0, 0);
    g_kbSettings.mkFn           = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_FN,        CB_GETCURSEL, 0, 0);
    g_kbSettings.mkCapsLock     = (ModifierMapId)SendDlgItemMessage(g_tabPages[0], IDC_CMB_CAPSLOCK,  CB_GETCURSEL, 0, 0);

    // Function keys
    g_kbSettings.directFKeys   = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_DIRECT_FKEYS) == BST_CHECKED;
    g_kbSettings.f13PrintScreen= IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F13_PRTSC)    == BST_CHECKED;
    g_kbSettings.f14ScrollLock = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F14_SCRLK)    == BST_CHECKED;
    g_kbSettings.f15PauseBreak = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F15_PAUSE)    == BST_CHECKED;
    g_kbSettings.f16InApp      = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F16_APP)      == BST_CHECKED;
    g_kbSettings.f17InApp      = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F17_APP)      == BST_CHECKED;
    g_kbSettings.f18InApp      = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F18_APP)      == BST_CHECKED;
    g_kbSettings.f19InApp      = IsDlgButtonChecked(g_tabPages[1], IDC_CHK_F19_APP)      == BST_CHECKED;
    GetDlgItemText(g_tabPages[1], IDC_EDT_F16_PATH, g_kbSettings.f16App, MAX_PATH);
    GetDlgItemText(g_tabPages[1], IDC_EDT_F17_PATH, g_kbSettings.f17App, MAX_PATH);
    GetDlgItemText(g_tabPages[1], IDC_EDT_F18_PATH, g_kbSettings.f18App, MAX_PATH);
    GetDlgItemText(g_tabPages[1], IDC_EDT_F19_PATH, g_kbSettings.f19App, MAX_PATH);

    // Layout
    g_kbSettings.layout       = (KeyboardLayoutType)SendDlgItemMessage(g_tabPages[2], IDC_CMB_LAYOUT, CB_GETCURSEL, 0, 0);
    g_kbSettings.isoSwapKeys  = IsDlgButtonChecked(g_tabPages[2], IDC_CHK_ISO_SWAP) == BST_CHECKED;
    g_kbSettings.ejectMapping = (BYTE)SendDlgItemMessage(g_tabPages[2], IDC_CMB_EJECT, CB_GETCURSEL, 0, 0);
    g_kbSettings.sleepShortcut= IsDlgButtonChecked(g_tabPages[2], IDC_CHK_SLEEP) == BST_CHECKED;
}

static void PushSettingsToDriver(void)
{
    KB_WIRE_SETTINGS w;
    HDEVINFO di;
    SP_DEVICE_INTERFACE_DATA ifd;
    BYTE detailBuf[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W det = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)detailBuf;
    DWORD i, bytes;

    ZeroMemory(&w, sizeof(w));
    w.Version        = KB_WIRE_VERSION;
    w.DirectFKeys    = g_kbSettings.directFKeys ? 1 : 0;
    w.IsoSwapKeys    = g_kbSettings.isoSwapKeys ? 1 : 0;
    w.F13PrintScreen = g_kbSettings.f13PrintScreen ? 1 : 0;
    w.F14ScrollLock  = g_kbSettings.f14ScrollLock ? 1 : 0;
    w.F15PauseBreak  = g_kbSettings.f15PauseBreak ? 1 : 0;
    w.Layout         = (ULONG)g_kbSettings.layout;
    // Shift has no UI row; keep it identity unless set in the registry
    w.MkShiftLeft    = g_kbSettings.mkShiftLeft  ? g_kbSettings.mkShiftLeft  : MODMAP_SHIFT_LEFT;
    w.MkShiftRight   = g_kbSettings.mkShiftRight ? g_kbSettings.mkShiftRight : MODMAP_SHIFT_RIGHT;
    w.MkControlLeft  = (ULONG)g_kbSettings.mkControlLeft;
    w.MkControlRight = (ULONG)g_kbSettings.mkControlRight;
    w.MkOptionLeft   = (ULONG)g_kbSettings.mkOptionLeft;
    w.MkOptionRight  = (ULONG)g_kbSettings.mkOptionRight;
    w.MkCommandLeft  = (ULONG)g_kbSettings.mkCommandLeft;
    w.MkCommandRight = (ULONG)g_kbSettings.mkCommandRight;
    w.EjectKeyUsage  = (g_kbSettings.ejectMapping < EJECT_OPTION_COUNT)
                           ? g_ejectUsages[g_kbSettings.ejectMapping]
                           : 0x46;  /* default Print Screen */

    di = SetupDiGetClassDevs(&GUID_DEVINTERFACE_MAGICKEYBOARD_PDO, NULL, NULL,
                             DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return;

    ifd.cbSize = sizeof(ifd);
    for (i = 0; SetupDiEnumDeviceInterfaces(di, NULL, &GUID_DEVINTERFACE_MAGICKEYBOARD_PDO, i, &ifd); i++) {
        HANDLE h;
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(di, &ifd, det, sizeof(detailBuf), NULL, NULL)) continue;
        h = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        DeviceIoControl(h, IOCTL_MAGICKB_SET_SETTINGS, &w, sizeof(w), NULL, 0, &bytes, NULL);
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(di);
}

static void NotifyServiceSettingsChanged(void)
{
    HANDLE hPipe = CreateFile(PIPE_KEYBOARD,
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

static void BrowseForApp(HWND editCtrl)
{
    WCHAR path[MAX_PATH] = L"";
    OPENFILENAME ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hWnd;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Programs (*.exe)\0*.exe\0All Files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileName(&ofn)) {
        SetWindowText(editCtrl, path);
        ReadSettingsFromUI();
        SaveSettings();
        NotifyServiceSettingsChanged();
    }
}
