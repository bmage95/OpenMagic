#pragma once
#include <windows.h>
#include "device_monitor.h"

#define WM_TRAYICON      (WM_USER + 100)
#define TRAY_ICON_ID     1

// Context menu IDs
#define IDM_MOUSE_SETTINGS    40001
#define IDM_KEYBOARD_SETTINGS 40002
#define IDM_ABOUT             40003
#define IDM_EXIT              40004
#define IDM_DEVICE_BASE       40100  // + device index

typedef struct {
    HWND            hwnd;
    NOTIFYICONDATA  nid;
    HICON           iconFallback;   // stock icon, used if drawing fails
    HICON           curIcon;        // dynamically drawn battery icon (owned)
    DeviceMonitor*  monitor;
    BOOL            owner;          // TRUE if this process owns the shared tray icon
    HANDLE          hOwnerMutex;    // held only by the owner
} TrayIcon;

BOOL TrayIconCreate(TrayIcon* tray, HWND hwnd, HINSTANCE hInst,
                    DeviceMonitor* monitor);
void TrayIconDestroy(TrayIcon* tray);
void TrayIconUpdateTooltip(TrayIcon* tray);
void TrayIconUpdateIcon(TrayIcon* tray);
void TrayIconShowBalloon(TrayIcon* tray, const WCHAR* title,
                         const WCHAR* msg, DWORD flags);
void TrayIconShowContextMenu(TrayIcon* tray);
