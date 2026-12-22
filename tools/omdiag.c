/*
 * omdiag ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Â OpenMagic mouse driver diagnostics.
 *
 *   omdiag            print one snapshot
 *   omdiag --watch    poll every 250 ms forever, appending new transfers
 *                     to logs\mouse_diag.log next to the project root
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <share.h>

static const GUID G = {0x7D55502A,0x2C87,0x441F,{0x99,0x93,0x07,0x61,0x99,0x0E,0x0C,0x7A}};
#define IOCTL_GET_DIAG CTL_CODE(FILE_DEVICE_MOUSE, 0x810, METHOD_BUFFERED, FILE_READ_ACCESS)
#define RING 128

typedef struct { ULONG Channel, BufferSize, Remaining, Information; UCHAR Data[32]; } DiagEntry;
typedef struct {
    ULONG Count, MtSends; LONG MtLastStatus;
    ULONG HaveControl, HaveInterrupt, BthIfValid, Frames, Trimmed;
    DiagEntry E[RING];
} Diag;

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
    fprintf(f, "  ch=%lu size=%3lu asked=%3lu info=%3lu |", e->Channel, e->BufferSize, e->Remaining, e->Information);
    for (k = 0; k < 32 && k < e->BufferSize; k++) fprintf(f, " %02X", e->Data[k]);
    fprintf(f, "\n");
}

static void PrintHeader(FILE* f, const Diag* x)
{
    Stamp(f);
    fprintf(f, "transfers=%lu frames=%lu trimmed=%lu mtSends=%lu mtStatus=0x%08lX control=%lu interrupt=%lu bthIf=%lu\n",
        x->Count, x->Frames, x->Trimmed, x->MtSends, (ULONG)x->MtLastStatus,
        x->HaveControl, x->HaveInterrupt, x->BthIfValid);
}

static int Watch(void)
{
    WCHAR path[MAX_PATH], *slash;
    FILE* f;
    HANDLE h = INVALID_HANDLE_VALUE;
    Diag x, prev;
    DWORD n, lastErrLog = 0;
    BOOL havePrev = FALSE;

    // <root>\build\Debug\omdiag.exe -> <root>\logs\mouse_diag.log
    GetModuleFileNameW(NULL, path, MAX_PATH);
    for (n = 0; n < 3 && (slash = wcsrchr(path, L'\\')) != NULL; n++) *slash = 0;
    wcscat_s(path, MAX_PATH, L"\\logs");
    CreateDirectoryW(path, NULL);
    wcscat_s(path, MAX_PATH, L"\\mouse_diag.log");
    f = _wfsopen(path, L"a", _SH_DENYNO); if (f == NULL) return 1;

    Stamp(f); fprintf(f, "=== watcher started ===\n"); fflush(f);

    for (;;) {
        if (h == INVALID_HANDLE_VALUE) h = OpenPdo();
        if (h == INVALID_HANDLE_VALUE ||
            !DeviceIoControl(h, IOCTL_GET_DIAG, NULL, 0, &x, sizeof(x), &n, NULL)) {
            if (GetTickCount() - lastErrLog > 30000) {
                Stamp(f);
                fprintf(f, "driver not reachable (err %lu) - mouse off, or old driver still loaded\n", GetLastError());
                fflush(f);
                lastErrLog = GetTickCount();
            }
            if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); h = INVALID_HANDLE_VALUE; }
            havePrev = FALSE;
            Sleep(2000);
            continue;
        }

        if (!havePrev || x.Count != prev.Count || x.MtSends != prev.MtSends || x.MtLastStatus != prev.MtLastStatus) {
            ULONG fresh = havePrev ? x.Count - prev.Count : (x.Count < RING ? x.Count : RING);
            ULONG i;
            if (fresh > RING) {
                Stamp(f); fprintf(f, "  (%lu transfers not captured)\n", fresh - RING);
                fresh = RING;
            }
            PrintHeader(f, &x);
            for (i = fresh; i > 0; i--) PrintEntry(f, &x.E[(x.Count - i) % RING]);
            fflush(f);
        }
        if (ftell(f) > 50L * 1024 * 1024) { fclose(f); f = _wfsopen(path, L"w", _SH_DENYNO); if (f == NULL) return 1; }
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
    if (h == INVALID_HANDLE_VALUE) { printf("driver interface not found\n"); return 1; }
    if (!DeviceIoControl(h, IOCTL_GET_DIAG, NULL, 0, &x, sizeof(x), &n, NULL)) {
        printf("diag request failed (%lu) - old driver still loaded?\n", GetLastError());
        return 1;
    }
    PrintHeader(stdout, &x);
    for (i = (x.Count < RING ? x.Count : RING); i > 0; i--) PrintEntry(stdout, &x.E[(x.Count - i) % RING]);
    return 0;
}
