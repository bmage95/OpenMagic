#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <wdmsec.h>
#include "../common/bth_filter.h"
#include "../common/apple_hid.h"

// PDO device interface GUID for user-mode communication
// {7D55502A-2C87-441F-9993-0761990E0C7A}
DEFINE_GUID(GUID_DEVINTERFACE_MAGICMOUSE_PDO,
    0x7D55502A, 0x2C87, 0x441F,
    0x99, 0x93, 0x07, 0x61, 0x99, 0x0E, 0x0C, 0x7A);

#define DEVICE_TAG 'mMgM'

#define IOCTL_MAGICMOUSE_GET_TOUCH_DATA  \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICMOUSE_SET_SETTINGS    \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x801, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_MAGICMOUSE_GET_BATTERY     \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MAGICMOUSE_HELLO_DRIVER    \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)

#define IOCTL_MAGICMOUSE_GET_DIAG        \
    CTL_CODE(FILE_DEVICE_MOUSE, 0x810, METHOD_BUFFERED, FILE_READ_ACCESS)

// Diagnostics: the last IN transfers as received from the Bluetooth stack
#define MM_DIAG_RING 128
typedef struct _MM_DIAG_ENTRY {
    ULONG Channel;        // 1 interrupt, 2 control, 0 unknown
    ULONG BufferSize;
    ULONG Remaining;
    ULONG Information;
    UCHAR Data[32];
} MM_DIAG_ENTRY;

typedef struct _MM_DIAG {
    ULONG Count;
    ULONG MtSends;
    LONG  MtLastStatus;
    ULONG HaveControl;
    ULONG HaveInterrupt;
    ULONG BthIfValid;
    ULONG Frames;
    ULONG Trimmed;
    MM_DIAG_ENTRY E[MM_DIAG_RING];
} MM_DIAG, *PMM_DIAG;

typedef struct _MOUSE_DRIVER_SETTINGS {
    BOOLEAN BthDirectSdp;
    BOOLEAN BthSmoothScrolling;
    BOOLEAN BthKeepAlive;
    ULONG   BthKeepAlivePeriod;
} MOUSE_DRIVER_SETTINGS, *PMOUSE_DRIVER_SETTINGS;

typedef struct _DEVICE_CONTEXT {
    WDFDEVICE               Device;
    WDFIOTARGET             IoTarget;
    WDFQUEUE                DefaultQueue;
    WDFDEVICE               RawPdoDevice;
    WDFQUEUE                PendingReads;

    USHORT                  ProductId;
    APPLE_MOUSE_MODEL       Model;

    // Bluetooth L2CAP state
    BTH_CHANNELS            Channels;
    BTH_PROFILE_DRIVER_INTERFACE BthIf;
    BOOLEAN                 BthIfValid;
    WDFTIMER                MtTimer;
    LONG                    MtSendPending;
    ULONGLONG               MtLastSend;
    UCHAR                   MtBuffer[4];

    // Latest touch frame
    MM2_TOUCH_REPORT        Frame;
    KSPIN_LOCK              TouchLock;

    UCHAR                   BatteryLevel;
    BOOLEAN                 IsCharging;

    MOUSE_DRIVER_SETTINGS   Settings;
    MM_DIAG                 Diag;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext)

// HidBth posts interrupt reads sized for the 8-byte descriptor report, so a
// longer multi-touch report would arrive split across several reads. We
// lend the stack a full-size buffer per read and hand HidBth a clean copy.
#define MM_READ_BUFFER 512
typedef struct _MM_READ_TRACK {
    PDEVICE_CONTEXT Ctx;
    PVOID           OrigBuffer;
    PMDL            OrigMdl;
    ULONG           OrigSize;
    ULONG           OrigFlags;
    UCHAR           Big[MM_READ_BUFFER];
} MM_READ_TRACK, *PMM_READ_TRACK;

typedef struct _RAW_PDO_CONTEXT {
    PDEVICE_CONTEXT ParentContext;
} RAW_PDO_CONTEXT, *PRAW_PDO_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(RAW_PDO_CONTEXT, GetRawPdoContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD  MagicMouseDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE MagicMousePrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE MagicMouseReleaseHardware;
EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL MagicMouseInternalIoctl;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL MagicMousePdoIoctl;
EVT_WDF_REQUEST_COMPLETION_ROUTINE MagicMouseOpenComplete;
EVT_WDF_REQUEST_COMPLETION_ROUTINE MagicMouseAclInComplete;
EVT_WDF_REQUEST_COMPLETION_ROUTINE MagicMouseMtSendComplete;
EVT_WDF_TIMER MagicMouseMtTimer;

NTSTATUS MagicMouseCreateRawPdo(_In_ WDFDEVICE Device);
NTSTATUS MagicMouseReadSettings(_In_ PDEVICE_CONTEXT Context);
BOOLEAN  MagicMouseProcessReport(_In_ PDEVICE_CONTEXT Context,
                                 _In_reads_(Length) PUCHAR Report, _In_ ULONG Length);
VOID     MagicMouseNotifyUserMode(_In_ PDEVICE_CONTEXT Context);
