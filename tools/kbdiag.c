/*
 * kbdiag - OpenMagic keyboard driver diagnostics.
 *
 *   kbdiag            print one snapshot of the captured input reports
 *   kbdiag --watch    poll every 250 ms, append new reports to
 *                     logs\keyboard_diag.log next to the project root
 *
 * Use it to identify unusual keys (e.g. the Eject key): run `kbdiag --watch`,
 * press the key a few times, then read the log to see which report ID / byte
 * changes.
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <share.h>

/* {B28812FC-53E1-4035-9EE6-190ED0EF6025} - keyboard PDO interface */
static const GUID G = {0xB28812FC,0x53E1,0x4035,{0x9E,0xE6,0x19,0x0E,0xD0,0xEF,0x60,0x25}};

#ifndef FILE_DEVICE_KEYBOARD
#define FILE_DEVICE_KEYBOARD 0x0000000b
#endif
#define IOCTL_GET_DIAG CTL_CODE(FILE_DEVICE_KEYBOARD, 0x804, METHOD_BUFFERED, FILE_READ_ACCESS)
#define RING 64

typedef struct { ULONG ReportId, Length; UCHAR Data[24]; } DiagEntry;
typedef struct { ULONG Count; DiagEntry E[RING]; } Diag;

static HANDLE OpenPdo(void)
{
    HDEVINFO di = SetupDiGetClassDevsW(&G, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd;
    BYTE b[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W d = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)b;
    HANDLE h = INVALID_HANDLE_VALUE;

    if (di == INVALID_HANDLE_VALUE) return h;
    ifd.cbSize = sizeof(ifd);
    d->cbSize = sizeof(*d);
    if (SetupDiEnumDeviceInterfaces(di, NULL, &G, 0, &ifd) &&
        SetupDiGetDeviceInterfaceDetailW(di, &ifd, d, sizeof(b), NULL, NULL))
        h = CreateFileW(d->DevicePath, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL);
    SetupDiDestroyDeviceInfoList(di);
    return h;
}

static void Stamp(FILE* f)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
}

static void PrintEntry(FILE* f, const DiagEntry* e)
{
    ULONG k;
    Stamp(f);
    fprintf(f, "  id=0x%02lX len=%2lu |", e->ReportId, e->Length);
    for (k = 0; k < 24 && k < e->Length; k++) fprintf(f, " %02X", e->Data[k]);
    fprintf(f, "\n");
}

static int Watch(void)
{
    WCHAR path[MAX_PATH], *slash;
    FILE* f;
    HANDLE h = INVALID_HANDLE_VALUE;
    Diag x, prev;
    DWORD n, lastErrLog = 0;
    BOOL havePrev = FALSE;

    GetModuleFileNameW(NULL, path, MAX_PATH);
    for (n = 0; n < 3 && (slash = wcsrchr(path, L'\\')) != NULL; n++) *slash = 0;
    wcscat_s(path, MAX_PATH, L"\\logs");
    CreateDirectoryW(path, NULL);
    wcscat_s(path, MAX_PATH, L"\\keyboard_diag.log");
    f = _wfsopen(path, L"a", _SH_DENYNO); if (f == NULL) return 1;

    Stamp(f); fprintf(f, "=== keyboard watcher started ===\n"); fflush(f);

    for (;;) {
        if (h == INVALID_HANDLE_VALUE) h = OpenPdo();
        if (h == INVALID_HANDLE_VALUE ||
            !DeviceIoControl(h, IOCTL_GET_DIAG, NULL, 0, &x, sizeof(x), &n, NULL)) {
            if (GetTickCount() - lastErrLog > 30000) {
                Stamp(f);
                fprintf(f, "driver not reachable (err %lu) - keyboard off, or old driver still loaded\n", GetLastError());
                fflush(f);
                lastErrLog = GetTickCount();
            }
            if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); h = INVALID_HANDLE_VALUE; }
            havePrev = FALSE;
            Sleep(2000);
            continue;
        }

        if (!havePrev || x.Count != prev.Count) {
            ULONG fresh = havePrev ? x.Count - prev.Count : (x.Count < RING ? x.Count : RING);
            ULONG i;
            if (fresh > RING) {
                Stamp(f); fprintf(f, "  (%lu reports not captured)\n", fresh - RING);
                fresh = RING;
            }
            for (i = fresh; i > 0; i--) PrintEntry(f, &x.E[(x.Count - i) % RING]);
            fflush(f);
        }
        if (ftell(f) > 20L * 1024 * 1024) { fclose(f); f = _wfsopen(path, L"w", _SH_DENYNO); if (f == NULL) return 1; }
        prev = x;
        havePrev = TRUE;
        Sleep(250);
    }
}

int wmain(int argc, wchar_t** argv)
{
    HANDLE h;
    Diag x;
    DWORD n, i;

    if (argc > 1 && wcscmp(argv[1], L"--watch") == 0) return Watch();

    h = OpenPdo();
    if (h == INVALID_HANDLE_VALUE) { printf("keyboard driver interface not found\n"); return 1; }
    if (!DeviceIoControl(h, IOCTL_GET_DIAG, NULL, 0, &x, sizeof(x), &n, NULL)) {
        printf("diag request failed (%lu) - old driver still loaded?\n", GetLastError());
        return 1;
    }
    printf("captured reports: %lu\n", x.Count);
    for (i = (x.Count < RING ? x.Count : RING); i > 0; i--) PrintEntry(stdout, &x.E[(x.Count - i) % RING]);
    return 0;
}
