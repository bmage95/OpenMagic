#pragma once
#include <windows.h>
#include "apple_hid_um.h"

#define MAX_DEVICES 8

typedef enum {
    DEV_TYPE_MOUSE = 0,
    DEV_TYPE_KEYBOARD
} DeviceType;

typedef struct {
    BOOL    present;
    DeviceType type;
    USHORT  productId;
    WCHAR   name[64];
    WCHAR   devicePath[MAX_PATH];
    BYTE    batteryLevel;
    BOOL    isCharging;
    APPLE_CONNECTION_TYPE connection;
    DWORD   lastBatteryPoll;
} MagicDevice;

typedef void (*DeviceEventCallback)(int deviceIndex, BOOL connected, void* ctx);
typedef void (*BatteryUpdateCallback)(int deviceIndex, BYTE level, BOOL charging, void* ctx);

typedef struct {
    MagicDevice devices[MAX_DEVICES];
    int         deviceCount;
    HANDLE      pollThread;
    BOOL        running;
    HWND        notifyWindow;
    HDEVNOTIFY  hDevNotifyMouse;
    HDEVNOTIFY  hDevNotifyKeyboard;
    DeviceEventCallback  onDeviceEvent;
    BatteryUpdateCallback onBatteryUpdate;
    void*       callbackCtx;
    CRITICAL_SECTION lock;
} DeviceMonitor;

BOOL DeviceMonitorInit(DeviceMonitor* mon, HWND hwnd);
void DeviceMonitorDestroy(DeviceMonitor* mon);
void DeviceMonitorScan(DeviceMonitor* mon);
BOOL DeviceMonitorStart(DeviceMonitor* mon);
void DeviceMonitorStop(DeviceMonitor* mon);
int  DeviceMonitorGetMouse(DeviceMonitor* mon);
int  DeviceMonitorGetKeyboard(DeviceMonitor* mon);
const WCHAR* DeviceProductName(USHORT pid);
