#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <wdmsec.h>
#include "../common/bth_filter.h"
#include "../common/apple_hid.h"
#include "../common/openmagic_kb_wire.h"

// PDO device interface GUID for user-mode communication
// {B28812FC-53E1-4035-9EE6-190ED0EF6025}
DEFINE_GUID(GUID_DEVINTERFACE_MAGICKEYBOARD_PDO,
    0xB28812FC, 0x53E1, 0x4035,
    0x9E, 0xE6, 0x19, 0x0E, 0xD0, 0xEF, 0x60, 0x25);

#define KB_TAG 'bKgM'

#define IOCTL_MAGICKB_HELLO_DRIVER  \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICKB_GET_SETTINGS  \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICKB_SET_SETTINGS  \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_MAGICKB_GET_BATTERY   \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICKB_GET_DIAG      \
    CTL_CODE(FILE_DEVICE_KEYBOARD, 0x804, METHOD_BUFFERED, FILE_READ_ACCESS)

// Diagnostics: records every raw HID input report so unusual keys (e.g. the
// Eject key) can be identified. Read with the kbdiag tool.
#define KB_DIAG_RING 64
typedef struct _KB_DIAG_ENTRY {
    ULONG ReportId;
    ULONG Length;
    UCHAR Data[24];
} KB_DIAG_ENTRY;

typedef struct _KB_DIAG {
    ULONG Count;
    KB_DIAG_ENTRY E[KB_DIAG_RING];
} KB_DIAG, *PKB_DIAG;

typedef enum {
    MODMAP_SHIFT_LEFT     = 1,
    MODMAP_SHIFT_RIGHT    = 2,
    MODMAP_CTRL_LEFT      = 3,
    MODMAP_CTRL_RIGHT     = 4,
    MODMAP_ALT_LEFT       = 5,
    MODMAP_ALT_RIGHT      = 6,
    MODMAP_WIN_LEFT       = 7,
    MODMAP_WIN_RIGHT      = 8,
    MODMAP_FN             = 9,
    MODMAP_CAPSLOCK       = 10
} ModifierMapId;

typedef enum {
    KB_LAYOUT_ANSI = 0,
    KB_LAYOUT_ISO  = 1,
    KB_LAYOUT_JIS  = 2
} KeyboardLayoutType;

typedef struct _KEY_REMAP {
    USHORT  fromScanCode;
    USHORT  toScanCode;
    BOOLEAN fnRequired;
} KEY_REMAP, *PKEY_REMAP;

typedef struct _KB_SETTINGS {
    BOOLEAN directFKeys;
    BOOLEAN isoSwapKeys;
    BOOLEAN f13PrintScreen;
    BOOLEAN f14ScrollLock;
    BOOLEAN f15PauseBreak;

    ModifierMapId mkShiftLeft;
    ModifierMapId mkShiftRight;
    ModifierMapId mkControlLeft;
    ModifierMapId mkControlRight;
    ModifierMapId mkOptionLeft;
    ModifierMapId mkOptionRight;
    ModifierMapId mkCommandLeft;
    ModifierMapId mkCommandRight;

    KeyboardLayoutType layout;

    UCHAR ejectKeyUsage;   // HID usage the Eject key emits; 0 = passthrough, 0xFF = disabled
} KB_SETTINGS, *PKB_SETTINGS;

typedef struct _KB_DEVICE_CONTEXT {
    WDFDEVICE    Device;
    WDFIOTARGET  IoTarget;
    WDFQUEUE     DefaultQueue;
    WDFDEVICE    RawPdoDevice;

    USHORT       ProductId;
    BTH_CHANNELS Channels;

    KB_SETTINGS  Settings;
    BOOLEAN      FnPressed;

    UCHAR        BatteryLevel;
    BOOLEAN      IsCharging;

    KEY_REMAP    RemapTable[32];
    ULONG        RemapCount;
    KSPIN_LOCK   Lock;

    KB_DIAG      Diag;
} KB_DEVICE_CONTEXT, *PKB_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(KB_DEVICE_CONTEXT, GetKbDeviceContext)

typedef struct _KB_RAW_PDO_CONTEXT {
    PKB_DEVICE_CONTEXT ParentContext;
} KB_RAW_PDO_CONTEXT, *PKB_RAW_PDO_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(KB_RAW_PDO_CONTEXT, GetKbRawPdoContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD  MagicKbDeviceAdd;
EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL MagicKbInternalIoctl;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL MagicKbPdoIoctl;
EVT_WDF_REQUEST_COMPLETION_ROUTINE MagicKbOpenComplete;
EVT_WDF_REQUEST_COMPLETION_ROUTINE MagicKbAclInComplete;

NTSTATUS MagicKbCreateRawPdo(_In_ WDFDEVICE Device);
NTSTATUS MagicKbReadSettings(_In_ PKB_DEVICE_CONTEXT Context);
void     MagicKbBuildRemapTable(_In_ PKB_DEVICE_CONTEXT Context);
void     MagicKbProcessHidReport(_In_ PKB_DEVICE_CONTEXT Context,
                                 _Inout_ PUCHAR ReportBuffer,
                                 _In_ ULONG ReportLength);
void     MagicKbDiagRecord(_In_ PKB_DEVICE_CONTEXT Context,
                           _In_ PUCHAR Report, _In_ ULONG Length);
