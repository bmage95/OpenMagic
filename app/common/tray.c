#include "tray.h"
#include <shellapi.h>
#include <strsafe.h>

#pragma comment(lib, "shell32.lib")

// Stock icons: IDI_APPLICATION as normal, IDI_WARNING as low battery
static HICON LoadBatteryIcon(BYTE level, BOOL charging)
{
    if (charging)
        return LoadIcon(NULL, IDI_INFORMATION);
    if (level <= 10)
        return LoadIcon(NULL, IDI_WARNING);
    return LoadIcon(NULL, IDI_APPLICATION);
}

BOOL TrayIconCreate(TrayIcon* tray, HWND hwnd, HINSTANCE hInst,
                    DeviceMonitor* monitor)
{
    ZeroMemory(tray, sizeof(TrayIcon));
    tray->hwnd = hwnd;
    tray->monitor = monitor;

    tray->iconNormal   = LoadIcon(NULL, IDI_APPLICATION);
    tray->iconLow      = LoadIcon(NULL, IDI_WARNING);
    tray->iconCharging = LoadIcon(NULL, IDI_INFORMATION);

    UNREFERENCED_PARAMETER(hInst);

    tray->nid.cbSize = sizeof(NOTIFYICONDATA);
    tray->nid.hWnd = hwnd;
    tray->nid.uID = TRAY_ICON_ID;
    tray->nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    tray->nid.uCallbackMessage = WM_TRAYICON;
    tray->nid.hIcon = tray->iconNormal;
    tray->nid.uVersion = NOTIFYICON_VERSION_4;
    StringCchCopy(tray->nid.szTip, ARRAYSIZE(tray->nid.szTip), L"OpenMagic");

    Shell_NotifyIcon(NIM_ADD, &tray->nid);
    Shell_NotifyIcon(NIM_SETVERSION, &tray->nid);

    TrayIconUpdateTooltip(tray);
    return TRUE;
}

void TrayIconDestroy(TrayIcon* tray)
{
    Shell_NotifyIcon(NIM_DELETE, &tray->nid);
}

void TrayIconUpdateTooltip(TrayIcon* tray)
{
    if (!tray->monitor) return;

    WCHAR tip[128] = L"OpenMagic";
    int pos = 9;

    EnterCriticalSection(&tray->monitor->lock);
    for (int i = 0; i < tray->monitor->deviceCount && i < MAX_DEVICES; i++) {
        MagicDevice* dev = &tray->monitor->devices[i];
        if (!dev->present) continue;

        WCHAR line[80];
        if (dev->isCharging) {
            StringCchPrintf(line, 80, L"\n%s: %d%% (charging)",
                dev->name, dev->batteryLevel);
        } else if (dev->batteryLevel > 0) {
            StringCchPrintf(line, 80, L"\n%s: %d%%",
                dev->name, dev->batteryLevel);
        } else {
            StringCchPrintf(line, 80, L"\n%s: connected", dev->name);
        }

        size_t lineLen;
        StringCchLength(line, 80, &lineLen);
        if (pos + (int)lineLen < 126) {
            StringCchCat(tip, 128, line);
            pos += (int)lineLen;
        }
    }
    LeaveCriticalSection(&tray->monitor->lock);

    StringCchCopy(tray->nid.szTip, ARRAYSIZE(tray->nid.szTip), tip);
    tray->nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    Shell_NotifyIcon(NIM_MODIFY, &tray->nid);
}

void TrayIconUpdateIcon(TrayIcon* tray)
{
    BYTE minBattery = 100;
    BOOL anyCharging = FALSE;

    if (tray->monitor) {
        EnterCriticalSection(&tray->monitor->lock);
        for (int i = 0; i < tray->monitor->deviceCount; i++) {
            if (!tray->monitor->devices[i].present) continue;
            if (tray->monitor->devices[i].batteryLevel < minBattery)
                minBattery = tray->monitor->devices[i].batteryLevel;
            if (tray->monitor->devices[i].isCharging)
                anyCharging = TRUE;
        }
        LeaveCriticalSection(&tray->monitor->lock);
    }

    HICON newIcon = LoadBatteryIcon(minBattery, anyCharging);
    tray->nid.hIcon = newIcon;
    tray->nid.uFlags = NIF_ICON;
    Shell_NotifyIcon(NIM_MODIFY, &tray->nid);
}

void TrayIconShowBalloon(TrayIcon* tray, const WCHAR* title,
                         const WCHAR* msg, DWORD flags)
{
    tray->nid.uFlags = NIF_INFO;
    tray->nid.dwInfoFlags = flags;
    StringCchCopy(tray->nid.szInfoTitle, ARRAYSIZE(tray->nid.szInfoTitle), title);
    StringCchCopy(tray->nid.szInfo, ARRAYSIZE(tray->nid.szInfo), msg);
    Shell_NotifyIcon(NIM_MODIFY, &tray->nid);
}

void TrayIconShowContextMenu(TrayIcon* tray)
{
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    // Device entries at top
    if (tray->monitor) {
        EnterCriticalSection(&tray->monitor->lock);
        for (int i = 0; i < tray->monitor->deviceCount; i++) {
            MagicDevice* dev = &tray->monitor->devices[i];
            if (!dev->present) continue;

            WCHAR label[128];
            if (dev->batteryLevel > 0) {
                StringCchPrintf(label, 128, L"%s  %d%%%s",
                    dev->name, dev->batteryLevel,
                    dev->isCharging ? L" (charging)" : L"");
            } else {
                StringCchPrintf(label, 128, L"%s  (connected)", dev->name);
            }
            AppendMenu(hMenu, MF_STRING | MF_GRAYED,
                IDM_DEVICE_BASE + i, label);
        }
        LeaveCriticalSection(&tray->monitor->lock);
        AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    }

    AppendMenu(hMenu, MF_STRING, IDM_MOUSE_SETTINGS, L"Mouse Settings...");
    AppendMenu(hMenu, MF_STRING, IDM_KEYBOARD_SETTINGS, L"Keyboard Settings...");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, IDM_ABOUT, L"About OpenMagic");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, IDM_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(tray->hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
        pt.x, pt.y, 0, tray->hwnd, NULL);
    PostMessage(tray->hwnd, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
}
