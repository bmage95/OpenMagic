#include "device_monitor.h"
#include <setupapi.h>
#include <devguid.h>
#include <dbt.h>
#include <initguid.h>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

// {7D55502A-2C87-441F-9993-0761990E0C7A} — Mouse PDO
DEFINE_GUID(GUID_DEVINTERFACE_MAGICMOUSE_PDO,
    0x7D55502A, 0x2C87, 0x441F,
    0x99, 0x93, 0x07, 0x61, 0x99, 0x0E, 0x0C, 0x7A);

// {B28812FC-53E1-4035-9EE6-190ED0EF6025} — Keyboard PDO
DEFINE_GUID(GUID_DEVINTERFACE_MAGICKEYBOARD_PDO,
    0xB28812FC, 0x53E1, 0x4035,
    0x9E, 0xE6, 0x19, 0x0E, 0xD0, 0xEF, 0x60, 0x25);

// IOCTLs matching the driver headers
#define IOCTL_MAGICMOUSE_GET_BATTERY \
    CTL_CODE(0x000F, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICKB_GET_BATTERY \
    CTL_CODE(0x000B, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)

#define BATTERY_POLL_INTERVAL_MS  60000

const WCHAR* DeviceProductName(USHORT pid)
{
    switch (pid) {
    case MM1_PID:     return L"Magic Mouse 2009";
    case MM1_PID_ALT: return L"Magic Mouse 2009";
    case MM2_PID:     return L"Magic Mouse 2015";
    case MM3_PID:     return L"Magic Mouse 2024";
    case MK1_PID:     return L"Magic Keyboard 2015";
    case MKN1_PID:    return L"Magic Keyboard w/ Numpad";
    case MK2_PID:     return L"Magic Keyboard 2021";
    case MK2T_PID:    return L"Magic Keyboard w/ Touch ID";
    case MKN2T_PID:   return L"Magic Keyboard w/ Touch ID + Numpad";
    case MK3_PID:     return L"Magic Keyboard 2024";
    case MK3T_PID:    return L"Magic Keyboard w/ Touch ID 2024";
    case MKN3T_PID:   return L"Magic Keyboard w/ Touch ID + Numpad 2024";
    default:          return L"Unknown Apple Device";
    }
}

static BOOL IsMousePid(USHORT pid)
{
    return pid == MM1_PID || pid == MM1_PID_ALT ||
           pid == MM2_PID || pid == MM3_PID;
}

static HANDLE OpenPdoInterface(const GUID* guid)
{
    HDEVINFO devInfo = SetupDiGetClassDevs(guid, NULL, NULL,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    SP_DEVICE_INTERFACE_DATA ifd;
    ifd.cbSize = sizeof(ifd);
    HANDLE hDev = INVALID_HANDLE_VALUE;

    if (SetupDiEnumDeviceInterfaces(devInfo, NULL, guid, 0, &ifd)) {
        DWORD reqSize;
        SetupDiGetDeviceInterfaceDetail(devInfo, &ifd, NULL, 0, &reqSize, NULL);
        PSP_DEVICE_INTERFACE_DETAIL_DATA detail =
            (PSP_DEVICE_INTERFACE_DETAIL_DATA)HeapAlloc(GetProcessHeap(), 0, reqSize);
        if (detail) {
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);
            if (SetupDiGetDeviceInterfaceDetail(devInfo, &ifd, detail, reqSize, NULL, NULL)) {
                hDev = CreateFile(detail->DevicePath,
                    GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
            }
            HeapFree(GetProcessHeap(), 0, detail);
        }
    }
    SetupDiDestroyDeviceInfoList(devInfo);
    return hDev;
}

static BOOL ReadBattery(const GUID* pdoGuid, DWORD ioctlCode,
                        BYTE* outLevel, BOOL* outCharging)
{
    HANDLE h = OpenPdoInterface(pdoGuid);
    if (h == INVALID_HANDLE_VALUE) return FALSE;

    APPLE_BATTERY_REPORT bat = {0};
    DWORD returned;
    BOOL ok = DeviceIoControl(h, ioctlCode, NULL, 0,
        &bat, sizeof(bat), &returned, NULL);
    CloseHandle(h);

    if (ok && returned >= sizeof(bat)) {
        *outLevel = bat.level;
        *outCharging = bat.charging ? TRUE : FALSE;
        return TRUE;
    }
    return FALSE;
}

// Scan for connected Apple HID devices via SetupDi
void DeviceMonitorScan(DeviceMonitor* mon)
{
    HDEVINFO devInfo;
    SP_DEVINFO_DATA devData;
    DWORD idx = 0;

    EnterCriticalSection(&mon->lock);

    for (int i = 0; i < MAX_DEVICES; i++)
        mon->devices[i].present = FALSE;
    mon->deviceCount = 0;

    // Enumerate HID devices
    static const GUID GUID_HID = {
        0x4D1E55B2, 0xF16F, 0x11CF,
        {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}
    };

    devInfo = SetupDiGetClassDevs(&GUID_HID, NULL, NULL,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devInfo == INVALID_HANDLE_VALUE) {
        LeaveCriticalSection(&mon->lock);
        return;
    }

    devData.cbSize = sizeof(SP_DEVINFO_DATA);
    while (SetupDiEnumDeviceInfo(devInfo, idx++, &devData)) {
        WCHAR hwId[512] = {0};
        if (!SetupDiGetDeviceRegistryProperty(devInfo, &devData,
                SPDRP_HARDWAREID, NULL, (PBYTE)hwId, sizeof(hwId), NULL))
            continue;

        // Check for Apple VID
        _wcslwr_s(hwId, 512);
        BOOL isApple = (wcsstr(hwId, L"vid_05ac") != NULL ||
                        wcsstr(hwId, L"vid&0001004c") != NULL ||
                        wcsstr(hwId, L"vid&000205ac") != NULL);
        if (!isApple) continue;

        // Extract PID
        USHORT pid = 0;
        WCHAR* pidStr = wcsstr(hwId, L"pid_");
        if (pidStr) {
            pid = (USHORT)wcstoul(pidStr + 4, NULL, 16);
        } else {
            pidStr = wcsstr(hwId, L"pid&");
            if (pidStr) pid = (USHORT)wcstoul(pidStr + 4, NULL, 16);
        }
        if (pid == 0) continue;

        // Check if it's a device we support
        BOOL isMouse = IsMousePid(pid);
        BOOL isKeyboard = !isMouse && (
            pid == MK1_PID || pid == MKN1_PID ||
            pid == MK2_PID || pid == MK2T_PID || pid == MKN2T_PID ||
            pid == MK3_PID || pid == MK3T_PID || pid == MKN3T_PID);
        if (!isMouse && !isKeyboard) continue;

        if (mon->deviceCount >= MAX_DEVICES) break;

        MagicDevice* dev = &mon->devices[mon->deviceCount];
        dev->present = TRUE;
        dev->type = isMouse ? DEV_TYPE_MOUSE : DEV_TYPE_KEYBOARD;
        dev->productId = pid;
        dev->connection = (wcsstr(hwId, L"bthenum") != NULL) ?
            CONNECTION_BLUETOOTH : CONNECTION_USB;
        wcscpy_s(dev->name, 64, DeviceProductName(pid));
        dev->batteryLevel = 0;
        dev->isCharging = FALSE;
        dev->lastBatteryPoll = 0;
        mon->deviceCount++;
    }

    SetupDiDestroyDeviceInfoList(devInfo);

    // Read battery for each device
    for (int i = 0; i < mon->deviceCount; i++) {
        MagicDevice* dev = &mon->devices[i];
        if (dev->type == DEV_TYPE_MOUSE) {
            ReadBattery(&GUID_DEVINTERFACE_MAGICMOUSE_PDO,
                IOCTL_MAGICMOUSE_GET_BATTERY,
                &dev->batteryLevel, &dev->isCharging);
        } else {
            ReadBattery(&GUID_DEVINTERFACE_MAGICKEYBOARD_PDO,
                IOCTL_MAGICKB_GET_BATTERY,
                &dev->batteryLevel, &dev->isCharging);
        }
        dev->lastBatteryPoll = GetTickCount();
    }

    LeaveCriticalSection(&mon->lock);
}

static DWORD WINAPI BatteryPollThread(LPVOID param)
{
    DeviceMonitor* mon = (DeviceMonitor*)param;

    while (mon->running) {
        Sleep(BATTERY_POLL_INTERVAL_MS);
        if (!mon->running) break;

        EnterCriticalSection(&mon->lock);
        for (int i = 0; i < mon->deviceCount; i++) {
            MagicDevice* dev = &mon->devices[i];
            if (!dev->present) continue;

            BYTE oldLevel = dev->batteryLevel;
            BOOL oldCharging = dev->isCharging;

            if (dev->type == DEV_TYPE_MOUSE) {
                ReadBattery(&GUID_DEVINTERFACE_MAGICMOUSE_PDO,
                    IOCTL_MAGICMOUSE_GET_BATTERY,
                    &dev->batteryLevel, &dev->isCharging);
            } else {
                ReadBattery(&GUID_DEVINTERFACE_MAGICKEYBOARD_PDO,
                    IOCTL_MAGICKB_GET_BATTERY,
                    &dev->batteryLevel, &dev->isCharging);
            }
            dev->lastBatteryPoll = GetTickCount();

            if (mon->onBatteryUpdate &&
                (dev->batteryLevel != oldLevel || dev->isCharging != oldCharging)) {
                mon->onBatteryUpdate(i, dev->batteryLevel, dev->isCharging,
                    mon->callbackCtx);
            }
        }
        LeaveCriticalSection(&mon->lock);
    }
    return 0;
}

BOOL DeviceMonitorInit(DeviceMonitor* mon, HWND hwnd)
{
    ZeroMemory(mon, sizeof(DeviceMonitor));
    InitializeCriticalSection(&mon->lock);
    mon->notifyWindow = hwnd;

    // Register for device notifications
    DEV_BROADCAST_DEVICEINTERFACE filter = {0};
    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;

    filter.dbcc_classguid = GUID_DEVINTERFACE_MAGICMOUSE_PDO;
    mon->hDevNotifyMouse = RegisterDeviceNotification(hwnd, &filter,
        DEVICE_NOTIFY_WINDOW_HANDLE);

    filter.dbcc_classguid = GUID_DEVINTERFACE_MAGICKEYBOARD_PDO;
    mon->hDevNotifyKeyboard = RegisterDeviceNotification(hwnd, &filter,
        DEVICE_NOTIFY_WINDOW_HANDLE);

    DeviceMonitorScan(mon);
    return TRUE;
}

BOOL DeviceMonitorStart(DeviceMonitor* mon)
{
    mon->running = TRUE;
    mon->pollThread = CreateThread(NULL, 0, BatteryPollThread, mon, 0, NULL);
    return mon->pollThread != NULL;
}

void DeviceMonitorStop(DeviceMonitor* mon)
{
    mon->running = FALSE;
    if (mon->pollThread) {
        WaitForSingleObject(mon->pollThread, BATTERY_POLL_INTERVAL_MS + 2000);
        CloseHandle(mon->pollThread);
        mon->pollThread = NULL;
    }
}

void DeviceMonitorDestroy(DeviceMonitor* mon)
{
    DeviceMonitorStop(mon);
    if (mon->hDevNotifyMouse) UnregisterDeviceNotification(mon->hDevNotifyMouse);
    if (mon->hDevNotifyKeyboard) UnregisterDeviceNotification(mon->hDevNotifyKeyboard);
    DeleteCriticalSection(&mon->lock);
}

int DeviceMonitorGetMouse(DeviceMonitor* mon)
{
    for (int i = 0; i < mon->deviceCount; i++)
        if (mon->devices[i].present && mon->devices[i].type == DEV_TYPE_MOUSE)
            return i;
    return -1;
}

int DeviceMonitorGetKeyboard(DeviceMonitor* mon)
{
    for (int i = 0; i < mon->deviceCount; i++)
        if (mon->devices[i].present && mon->devices[i].type == DEV_TYPE_KEYBOARD)
            return i;
    return -1;
}
