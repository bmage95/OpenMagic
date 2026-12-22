#pragma once
#include <windows.h>

// Show the About dialog. hParent may be NULL.
// deviceInfo is optional — if non-NULL, the dialog shows device details.
typedef struct {
    WCHAR   deviceName[64];
    WCHAR   modelName[64];
    WCHAR   btMac[24];          // e.g. "AA:BB:CC:DD:EE:FF"
    WCHAR   serialNumber[48];
    WCHAR   firmwareVersion[32];
    WCHAR   connectionType[16]; // "Bluetooth" or "USB"
    int     batteryLevel;       // 0-100, or -1 if unknown
    BOOL    isCharging;
} AboutDeviceInfo;

void ShowAboutDialog(HWND hParent, const AboutDeviceInfo* devices, int deviceCount);
