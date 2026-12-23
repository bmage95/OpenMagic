#include "tray.h"
#include <shellapi.h>
#include <strsafe.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "gdi32.lib")

// Shared across OpenMagicMouse.exe and OpenMagicKeyboard.exe. Whichever
// process starts first owns the single tray icon; the other runs headless
// (its settings window is still reachable from the owner's menu). This
// avoids two identical icons and duplicate balloon notifications.
#define TRAY_OWNER_MUTEX  L"Local\\OpenMagicTrayIconOwner"

// ---------------------------------------------------------------------------
// Drawn battery icon (per-pixel alpha, no GDI so alpha stays correct)
// ---------------------------------------------------------------------------
static void BatteryColor(BYTE level, BOOL charging, BOOL present,
                         BYTE* r, BYTE* g, BYTE* b)
{
    if (!present || level == 0) { *r = 0x9A; *g = 0xA0; *b = 0xA6; return; } // gray
    if (charging)               { *r = 0x30; *g = 0xD1; *b = 0x58; return; } // green
    if (level <= 10)            { *r = 0xF4; *g = 0x43; *b = 0x36; return; } // red
    if (level <= 30)            { *r = 0xFF; *g = 0x98; *b = 0x00; return; } // orange
    *r = 0x4C; *g = 0xAF; *b = 0x50;                                          // green
}

static HICON CreateBatteryIcon(BYTE level, BOOL charging, BOOL present)
{
    enum { W = 32, H = 32 };
    BITMAPINFO bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = W;
    bi.bmiHeader.biHeight      = -H;       // top-down
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = GetDC(NULL);
    DWORD* px = NULL;
    HBITMAP hColor = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS,
                                      (void**)&px, NULL, 0);
    ReleaseDC(NULL, hdc);
    if (!hColor || !px) { if (hColor) DeleteObject(hColor); return NULL; }

    // Fully transparent to start.
    for (int i = 0; i < W * H; i++) px[i] = 0;

    BYTE cr, cg, cb;
    BatteryColor(level, charging, present, &cr, &cg, &cb);

    // Battery body + terminal nub geometry.
    const int bx0 = 4,  bx1 = 25;   // body x range (inclusive)
    const int by0 = 10, by1 = 22;   // body y range (inclusive)
    const int nx0 = 26, nx1 = 28;   // nub  x range
    const int ny0 = 13, ny1 = 19;   // nub  y range

    const int innerX0 = bx0 + 2, innerX1 = bx1 - 2;
    const int innerW  = innerX1 - innerX0 + 1;
    int fill = present ? (int)(((int)level * innerW + 50) / 100) : 0;
    if (fill < 0) fill = 0;
    if (fill > innerW) fill = innerW;
    const int fillEdge = innerX0 + fill - 1;

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            BYTE a = 0, r = 0, g = 0, b = 0;

            BOOL inBody = (x >= bx0 && x <= bx1 && y >= by0 && y <= by1);
            BOOL inNub  = (x >= nx0 && x <= nx1 && y >= ny0 && y <= ny1);
            BOOL onBorder = inBody &&
                (x == bx0 || x == bx1 || y == by0 || y == by1);

            if (onBorder || inNub) {
                a = 255; r = cr; g = cg; b = cb;                // solid shell/nub
            } else if (inBody) {
                if (x <= fillEdge) { a = 255; r = cr; g = cg; b = cb; }   // charged
                else               { a = 70;  r = cr; g = cg; b = cb; }   // empty ghost
            }

            // Simple charging bolt: carve a bright diagonal through the body.
            if (charging && inBody && !onBorder) {
                int bolt = (x - bx0) + (y - by0);
                if (bolt == 14 || bolt == 15) { a = 255; r = 255; g = 255; b = 255; }
            }

            // DIB expects premultiplied BGRA for alpha icons.
            px[y * W + x] = ((DWORD)a << 24) |
                            ((DWORD)((r * a) / 255) << 16) |
                            ((DWORD)((g * a) / 255) << 8) |
                            ((DWORD)((b * a) / 255));
        }
    }

    // All-zero AND mask (alpha channel does the masking).
    HBITMAP hMask = CreateBitmap(W, H, 1, 1, NULL);
    if (!hMask) { DeleteObject(hColor); return NULL; }

    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon    = TRUE;
    ii.hbmColor = hColor;
    ii.hbmMask  = hMask;
    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hColor);
    DeleteObject(hMask);
    return hIcon;
}

// ---------------------------------------------------------------------------
// Tray lifecycle
// ---------------------------------------------------------------------------
BOOL TrayIconCreate(TrayIcon* tray, HWND hwnd, HINSTANCE hInst,
                    DeviceMonitor* monitor)
{
    ZeroMemory(tray, sizeof(TrayIcon));
    tray->hwnd = hwnd;
    tray->monitor = monitor;
    tray->iconFallback = LoadIcon(NULL, IDI_APPLICATION);
    UNREFERENCED_PARAMETER(hInst);

    // Claim ownership of the single shared tray icon.
    tray->hOwnerMutex = CreateMutex(NULL, TRUE, TRAY_OWNER_MUTEX);
    if (tray->hOwnerMutex == NULL ||
        GetLastError() == ERROR_ALREADY_EXISTS) {
        // Another OpenMagic process already shows the icon.
        if (tray->hOwnerMutex) { CloseHandle(tray->hOwnerMutex); tray->hOwnerMutex = NULL; }
        tray->owner = FALSE;
        return FALSE;
    }
    tray->owner = TRUE;

    tray->nid.cbSize = sizeof(NOTIFYICONDATA);
    tray->nid.hWnd = hwnd;
    tray->nid.uID = TRAY_ICON_ID;
    tray->nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    tray->nid.uCallbackMessage = WM_TRAYICON;
    tray->nid.hIcon = tray->iconFallback;
    tray->nid.uVersion = NOTIFYICON_VERSION_4;
    StringCchCopy(tray->nid.szTip, ARRAYSIZE(tray->nid.szTip), L"OpenMagic");

    Shell_NotifyIcon(NIM_ADD, &tray->nid);
    Shell_NotifyIcon(NIM_SETVERSION, &tray->nid);

    TrayIconUpdateTooltip(tray);
    TrayIconUpdateIcon(tray);
    return TRUE;
}

void TrayIconDestroy(TrayIcon* tray)
{
    if (tray->owner) {
        Shell_NotifyIcon(NIM_DELETE, &tray->nid);
        if (tray->curIcon) { DestroyIcon(tray->curIcon); tray->curIcon = NULL; }
    }
    if (tray->hOwnerMutex) {
        ReleaseMutex(tray->hOwnerMutex);
        CloseHandle(tray->hOwnerMutex);
        tray->hOwnerMutex = NULL;
    }
}

void TrayIconUpdateTooltip(TrayIcon* tray)
{
    if (!tray->owner || !tray->monitor) return;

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
    if (!tray->owner) return;

    BYTE minBattery = 100;
    BOOL anyCharging = FALSE;
    BOOL anyPresent = FALSE;

    if (tray->monitor) {
        EnterCriticalSection(&tray->monitor->lock);
        for (int i = 0; i < tray->monitor->deviceCount; i++) {
            if (!tray->monitor->devices[i].present) continue;
            anyPresent = TRUE;
            if (tray->monitor->devices[i].batteryLevel > 0 &&
                tray->monitor->devices[i].batteryLevel < minBattery)
                minBattery = tray->monitor->devices[i].batteryLevel;
            if (tray->monitor->devices[i].isCharging)
                anyCharging = TRUE;
        }
        LeaveCriticalSection(&tray->monitor->lock);
    }
    if (!anyPresent) minBattery = 0;

    HICON newIcon = CreateBatteryIcon(minBattery, anyCharging, anyPresent);
    tray->nid.hIcon = newIcon ? newIcon : tray->iconFallback;
    tray->nid.uFlags = NIF_ICON;
    Shell_NotifyIcon(NIM_MODIFY, &tray->nid);

    // Replace the previously drawn icon only after the shell has the new one.
    if (tray->curIcon) DestroyIcon(tray->curIcon);
    tray->curIcon = newIcon;   // may be NULL (fallback in use)
}

void TrayIconShowBalloon(TrayIcon* tray, const WCHAR* title,
                         const WCHAR* msg, DWORD flags)
{
    if (!tray->owner) return;
    tray->nid.uFlags = NIF_INFO;
    tray->nid.dwInfoFlags = flags;
    StringCchCopy(tray->nid.szInfoTitle, ARRAYSIZE(tray->nid.szInfoTitle), title);
    StringCchCopy(tray->nid.szInfo, ARRAYSIZE(tray->nid.szInfo), msg);
    Shell_NotifyIcon(NIM_MODIFY, &tray->nid);
}

void TrayIconShowContextMenu(TrayIcon* tray)
{
    if (!tray->owner) return;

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
