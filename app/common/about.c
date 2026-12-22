/*
 * OpenMagic About Dialog
 * Programmatic Win32 dialog — no .rc resource needed.
 */

#include "about.h"
#include "version.h"
#include <windowsx.h>
#include <commctrl.h>
#include <stdio.h>

#pragma comment(lib, "comctl32.lib")

#define ABOUT_DLG_WIDTH   420
#define ABOUT_DLG_HEIGHT  380
#define IDC_OK_BTN        1001
#define IDC_URL_LINK      1002
#define IDC_BATTERY_BAR   1003

// Per-dialog state passed through GWLP_USERDATA
typedef struct {
    const AboutDeviceInfo* devices;
    int                    deviceCount;
    HFONT                  hTitleFont;
    HFONT                  hBodyFont;
} AboutState;

static void PaintBatteryBar(HDC hdc, RECT* rc, int level, BOOL charging)
{
    // Background
    HBRUSH bgBrush = CreateSolidBrush(RGB(220, 220, 220));
    FillRect(hdc, rc, bgBrush);
    DeleteObject(bgBrush);

    if (level < 0) return;

    // Fill
    COLORREF color;
    if (level <= 10)       color = RGB(220, 50, 50);
    else if (level <= 25)  color = RGB(230, 160, 30);
    else                   color = RGB(60, 180, 75);
    if (charging)          color = RGB(50, 140, 220);

    RECT fill = *rc;
    fill.right = fill.left + (int)((float)(rc->right - rc->left) * level / 100.0f);
    HBRUSH fgBrush = CreateSolidBrush(color);
    FillRect(hdc, &fill, fgBrush);
    DeleteObject(fgBrush);

    // Border
    FrameRect(hdc, rc, (HBRUSH)GetStockObject(GRAY_BRUSH));
}

static LRESULT CALLBACK AboutDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    AboutState* state = (AboutState*)(LONG_PTR)GetWindowLongPtr(hWnd, GWLP_USERDATA);

    switch (msg) {

    case WM_CREATE: {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        state = (AboutState*)cs->lpCreateParams;
        SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)state);

        state->hTitleFont = CreateFont(28, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        state->hBodyFont = CreateFont(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

        // Title label
        HWND hTitle = CreateWindow(L"STATIC", OPENMAGIC_PRODUCT_NAMEW,
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            20, 15, ABOUT_DLG_WIDTH - 40, 35, hWnd, NULL, NULL, NULL);
        SendMessage(hTitle, WM_SETFONT, (WPARAM)state->hTitleFont, TRUE);

        // Version
        WCHAR verText[128];
        swprintf_s(verText, 128, L"Version %s", OPENMAGIC_VERSION_STRINGW);
        HWND hVer = CreateWindow(L"STATIC", verText,
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            20, 50, ABOUT_DLG_WIDTH - 40, 18, hWnd, NULL, NULL, NULL);
        SendMessage(hVer, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);

        // Copyright
        HWND hCopy = CreateWindow(L"STATIC", OPENMAGIC_COPYRIGHTW,
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            20, 70, ABOUT_DLG_WIDTH - 40, 18, hWnd, NULL, NULL, NULL);
        SendMessage(hCopy, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);

        // Separator
        CreateWindow(L"STATIC", NULL,
            WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
            20, 95, ABOUT_DLG_WIDTH - 40, 2, hWnd, NULL, NULL, NULL);

        // Device info
        int y = 108;
        for (int d = 0; d < state->deviceCount && d < 4; d++) {
            const AboutDeviceInfo* dev = &state->devices[d];

            // Device name + model
            WCHAR line[256];
            swprintf_s(line, 256, L"%s  (%s)", dev->deviceName, dev->modelName);
            HWND hName = CreateWindow(L"STATIC", line,
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                30, y, ABOUT_DLG_WIDTH - 60, 18, hWnd, NULL, NULL, NULL);
            SendMessage(hName, WM_SETFONT, (WPARAM)state->hTitleFont ? state->hBodyFont : NULL, TRUE);
            y += 20;

            // Connection + MAC
            swprintf_s(line, 256, L"%s   MAC: %s", dev->connectionType, dev->btMac);
            HWND hConn = CreateWindow(L"STATIC", line,
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                45, y, ABOUT_DLG_WIDTH - 70, 16, hWnd, NULL, NULL, NULL);
            SendMessage(hConn, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);
            y += 18;

            // Serial / Firmware
            if (dev->serialNumber[0] || dev->firmwareVersion[0]) {
                swprintf_s(line, 256, L"S/N: %s   FW: %s",
                    dev->serialNumber[0] ? dev->serialNumber : L"N/A",
                    dev->firmwareVersion[0] ? dev->firmwareVersion : L"N/A");
                HWND hSer = CreateWindow(L"STATIC", line,
                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                    45, y, ABOUT_DLG_WIDTH - 70, 16, hWnd, NULL, NULL, NULL);
                SendMessage(hSer, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);
                y += 18;
            }

            // Battery bar label
            WCHAR batLabel[64];
            if (dev->batteryLevel >= 0) {
                swprintf_s(batLabel, 64, L"Battery: %d%%%s",
                    dev->batteryLevel, dev->isCharging ? L" (charging)" : L"");
            } else {
                wcscpy_s(batLabel, 64, L"Battery: Unknown");
            }
            HWND hBatLabel = CreateWindow(L"STATIC", batLabel,
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                45, y, 180, 16, hWnd, NULL, NULL, NULL);
            SendMessage(hBatLabel, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);

            // Battery progress bar
            HWND hBar = CreateWindow(PROGRESS_CLASS, NULL,
                WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                230, y, ABOUT_DLG_WIDTH - 270, 14,
                hWnd, (HMENU)(LONG_PTR)(IDC_BATTERY_BAR + d), NULL, NULL);
            SendMessage(hBar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
            SendMessage(hBar, PBM_SETPOS, dev->batteryLevel >= 0 ? dev->batteryLevel : 0, 0);
            if (dev->batteryLevel <= 10 && dev->batteryLevel >= 0) {
                SendMessage(hBar, PBM_SETBARCOLOR, 0, RGB(220, 50, 50));
            } else if (dev->isCharging) {
                SendMessage(hBar, PBM_SETBARCOLOR, 0, RGB(50, 140, 220));
            }
            y += 24;

            // Separator between devices
            if (d < state->deviceCount - 1) {
                CreateWindow(L"STATIC", NULL,
                    WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
                    30, y, ABOUT_DLG_WIDTH - 60, 1, hWnd, NULL, NULL, NULL);
                y += 8;
            }
        }

        if (state->deviceCount == 0) {
            HWND hNone = CreateWindow(L"STATIC", L"No Apple devices connected.",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                20, y, ABOUT_DLG_WIDTH - 40, 18, hWnd, NULL, NULL, NULL);
            SendMessage(hNone, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);
            y += 24;
        }

        // Bottom separator
        int bottomY = ABOUT_DLG_HEIGHT - 85;
        CreateWindow(L"STATIC", NULL,
            WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
            20, bottomY, ABOUT_DLG_WIDTH - 40, 2, hWnd, NULL, NULL, NULL);

        // Project URL
        HWND hUrl = CreateWindow(L"STATIC", OPENMAGIC_PROJECT_URLW,
            WS_CHILD | WS_VISIBLE | SS_CENTER | SS_NOTIFY,
            20, bottomY + 10, ABOUT_DLG_WIDTH - 40, 16,
            hWnd, (HMENU)(LONG_PTR)IDC_URL_LINK, NULL, NULL);
        SendMessage(hUrl, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);

        // OK button
        HWND hOk = CreateWindow(L"BUTTON", L"OK",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            (ABOUT_DLG_WIDTH - 80) / 2, bottomY + 35, 80, 28,
            hWnd, (HMENU)(LONG_PTR)IDC_OK_BTN, NULL, NULL);
        SendMessage(hOk, WM_SETFONT, (WPARAM)state->hBodyFont, TRUE);

        return 0;
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_OK_BTN || LOWORD(wParam) == IDCANCEL) {
            DestroyWindow(hWnd);
            return 0;
        }
        if (LOWORD(wParam) == IDC_URL_LINK && HIWORD(wParam) == STN_CLICKED) {
            ShellExecute(NULL, L"open", OPENMAGIC_PROJECT_URLW, NULL, NULL, SW_SHOWNORMAL);
            return 0;
        }
        break;

    case WM_DESTROY:
        if (state) {
            if (state->hTitleFont) DeleteObject(state->hTitleFont);
            if (state->hBodyFont) DeleteObject(state->hBodyFont);
        }
        return 0;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hWnd);
            return 0;
        }
        break;
    }

    return DefWindowProc(hWnd, msg, wParam, lParam);
}

void ShowAboutDialog(HWND hParent, const AboutDeviceInfo* devices, int deviceCount)
{
    static BOOL registered = FALSE;
    if (!registered) {
        WNDCLASS wc = {0};
        wc.lpfnWndProc = AboutDlgProc;
        wc.hInstance = GetModuleHandle(NULL);
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"OpenMagicAbout";
        wc.hIcon = LoadIcon(NULL, IDI_INFORMATION);
        RegisterClass(&wc);
        registered = TRUE;
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

    AboutState* state = (AboutState*)HeapAlloc(GetProcessHeap(),
        HEAP_ZERO_MEMORY, sizeof(AboutState));
    state->devices = devices;
    state->deviceCount = deviceCount;

    // Center on parent or screen
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (hParent) {
        RECT pr;
        GetWindowRect(hParent, &pr);
        x = pr.left + ((pr.right - pr.left) - ABOUT_DLG_WIDTH) / 2;
        y = pr.top + ((pr.bottom - pr.top) - ABOUT_DLG_HEIGHT) / 2;
    }

    HWND hDlg = CreateWindowEx(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"OpenMagicAbout",
        L"About OpenMagic",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, ABOUT_DLG_WIDTH, ABOUT_DLG_HEIGHT,
        hParent, NULL, GetModuleHandle(NULL), state);

    if (hParent) EnableWindow(hParent, FALSE);

    MSG msg;
    while (IsWindow(hDlg) && GetMessage(&msg, NULL, 0, 0)) {
        if (!IsDialogMessage(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    if (hParent) EnableWindow(hParent, TRUE);
    if (hParent) SetForegroundWindow(hParent);

    HeapFree(GetProcessHeap(), 0, state);
}
