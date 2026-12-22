/*
 * OpenMagic - Magic Keyboard KMDF Lower Filter Driver
 *
 * Sits below HidBth.sys on the BTHENUM device and edits keyboard input
 * reports inside L2CAP transfers (IOCTL_INTERNAL_BTH_SUBMIT_BRB) before HidBth
 * sees them: modifier remapping, F13-F15 remapping and the ISO key swap all
 * happen here with zero added latency. Settings arrive from the keyboard app
 * through the raw PDO.
 */

#include <initguid.h>
#include "magickeyboard.h"

DEFINE_GUID(GUID_DEVCLASS_HIDCLASS,
    0x745a17a0, 0x74d3, 0x11d0, 0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda);

#ifndef DECLARE_CONST_UNICODE_STRING
#define DECLARE_CONST_UNICODE_STRING(_var, _string) \
    const WCHAR _var##_buffer[] = _string; \
    const UNICODE_STRING _var = { sizeof(_string) - sizeof(WCHAR), sizeof(_string), (PWCH)_var##_buffer }
#endif

#ifdef ALLOC_PRAGMA
#pragma alloc_text(INIT, DriverEntry)
#pragma alloc_text(PAGE, MagicKbDeviceAdd)
#pragma alloc_text(PAGE, MagicKbCreateRawPdo)
#pragma alloc_text(PAGE, MagicKbReadSettings)
#endif

// Input report 0x01: [id][modifiers][vendor][key x6][consumer/fn]
#define KB_REPORT_MIN_LEN   9
#define KB_REPORT_MAX_KEYS  6

#define MOD_BIT_LEFT_CTRL    0x01
#define MOD_BIT_LEFT_SHIFT   0x02
#define MOD_BIT_LEFT_ALT     0x04
#define MOD_BIT_LEFT_GUI     0x08
#define MOD_BIT_RIGHT_CTRL   0x10
#define MOD_BIT_RIGHT_SHIFT  0x20
#define MOD_BIT_RIGHT_ALT    0x40
#define MOD_BIT_RIGHT_GUI    0x80

#define HID_KEY_F13          0x68
#define HID_KEY_F14          0x69
#define HID_KEY_F15          0x6A
#define HID_KEY_PRINTSCREEN  0x46
#define HID_KEY_SCROLLLOCK   0x47
#define HID_KEY_PAUSE        0x48
#define HID_KEY_GRAVE        0x35
#define HID_KEY_NONUS_BSLASH 0x64

// The Eject ("disk") key is reported in report 0x01's trailing consumer/fn
// byte (index 9), bit 0, not in the normal 6-key array. Captured from a
// Magic Keyboard: "01 00 00 00 00 00 00 00 00 01" down / "...00" up.
#define KB_EJECT_BYTE        9
#define KB_EJECT_BIT         0x01
// ejectKeyUsage sentinels: 0 = pass through untouched, 0xFF = suppress.
#define EJECT_PASSTHROUGH    0x00
#define EJECT_DISABLED       0xFF

static UCHAR MapModifierBit(ModifierMapId id)
{
    switch (id) {
    case MODMAP_SHIFT_LEFT:   return MOD_BIT_LEFT_SHIFT;
    case MODMAP_SHIFT_RIGHT:  return MOD_BIT_RIGHT_SHIFT;
    case MODMAP_CTRL_LEFT:    return MOD_BIT_LEFT_CTRL;
    case MODMAP_CTRL_RIGHT:   return MOD_BIT_RIGHT_CTRL;
    case MODMAP_ALT_LEFT:     return MOD_BIT_LEFT_ALT;
    case MODMAP_ALT_RIGHT:    return MOD_BIT_RIGHT_ALT;
    case MODMAP_WIN_LEFT:     return MOD_BIT_LEFT_GUI;
    case MODMAP_WIN_RIGHT:    return MOD_BIT_RIGHT_GUI;
    default:                  return 0;
    }
}

// 0 is "(None)": the key sends no modifier
static ModifierMapId ClampMod(ULONG v, ModifierMapId fallback)
{
    return (v <= MODMAP_CAPSLOCK) ? (ModifierMapId)v : fallback;
}

// ---------------------------------------------------------------------------
NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;

    WDF_DRIVER_CONFIG_INIT(&config, MagicKbDeviceAdd);
    config.DriverPoolTag = KB_TAG;
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES,
                           &config, WDF_NO_HANDLE);
}

NTSTATUS MagicKbDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDFDEVICE device;
    PKB_DEVICE_CONTEXT ctx;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_IO_QUEUE_CONFIG queueConfig;

    UNREFERENCED_PARAMETER(Driver);
    PAGED_CODE();

    WdfFdoInitSetFilter(DeviceInit);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, KB_DEVICE_CONTEXT);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    ctx = GetKbDeviceContext(device);
    RtlZeroMemory(ctx, sizeof(KB_DEVICE_CONTEXT));
    ctx->Device = device;
    ctx->IoTarget = WdfDeviceGetIoTarget(device);
    KeInitializeSpinLock(&ctx->Lock);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoInternalDeviceControl = MagicKbInternalIoctl;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &ctx->DefaultQueue);
    if (!NT_SUCCESS(status)) return status;

    MagicKbReadSettings(ctx);
    MagicKbBuildRemapTable(ctx);
    MagicKbCreateRawPdo(device);

    return STATUS_SUCCESS;
}

// ---------------------------------------------------------------------------
VOID MagicKbInternalIoctl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                          _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                          _In_ ULONG IoControlCode)
{
    PKB_DEVICE_CONTEXT ctx = GetKbDeviceContext(WdfIoQueueGetDevice(Queue));
    PFN_WDF_REQUEST_COMPLETION_ROUTINE routine = NULL;
    WDF_REQUEST_SEND_OPTIONS opts;
    PBRB brb;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    if (IoControlCode == IOCTL_INTERNAL_BTH_SUBMIT_BRB) {
        brb = BthRequestBrb(Request);
        if (brb != NULL) {
            switch (brb->BrbHeader.Type) {
            case BRB_L2CA_OPEN_CHANNEL:
            case BRB_L2CA_OPEN_CHANNEL_RESPONSE:
                routine = MagicKbOpenComplete;
                break;
            case BRB_L2CA_CLOSE_CHANNEL:
                BthTrackClose(&ctx->Channels, brb);
                break;
            case BRB_L2CA_ACL_TRANSFER:
                if (brb->BrbL2caAclTransfer.TransferFlags & ACL_TRANSFER_DIRECTION_IN) {
                    BthTrackInRead(&ctx->Channels, brb->BrbL2caAclTransfer.ChannelHandle);
                    routine = MagicKbAclInComplete;
                }
                break;
            default:
                break;
            }
        }
    }

    if (routine != NULL) {
        WdfRequestFormatRequestUsingCurrentType(Request);
        WdfRequestSetCompletionRoutine(Request, routine, ctx);
        if (!WdfRequestSend(Request, ctx->IoTarget, WDF_NO_SEND_OPTIONS))
            WdfRequestComplete(Request, WdfRequestGetStatus(Request));
        return;
    }

    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
    if (!WdfRequestSend(Request, ctx->IoTarget, &opts))
        WdfRequestComplete(Request, WdfRequestGetStatus(Request));
}

VOID MagicKbOpenComplete(_In_ WDFREQUEST Request, _In_ WDFIOTARGET Target,
                         _In_ PWDF_REQUEST_COMPLETION_PARAMS Params, _In_ WDFCONTEXT Context)
{
    PKB_DEVICE_CONTEXT ctx = (PKB_DEVICE_CONTEXT)Context;
    NTSTATUS status = Params->IoStatus.Status;

    UNREFERENCED_PARAMETER(Target);

    if (NT_SUCCESS(status)) BthTrackOpen(&ctx->Channels, BthRequestBrb(Request));
    WdfRequestCompleteWithInformation(Request, status, Params->IoStatus.Information);
}

// Record a raw input report into the diagnostic ring. Report points at the
// report-ID byte. Captures every report ID so unusual keys can be identified.
void MagicKbDiagRecord(_In_ PKB_DEVICE_CONTEXT Context, _In_ PUCHAR Report, _In_ ULONG Length)
{
    KIRQL irql;
    KB_DIAG_ENTRY* e;
    ULONG i, n;

    if (Length == 0) return;
    n = Length; if (n > sizeof(e->Data)) n = sizeof(e->Data);

    KeAcquireSpinLock(&Context->Lock, &irql);
    e = &Context->Diag.E[Context->Diag.Count % KB_DIAG_RING];
    e->ReportId = Report[0];
    e->Length = Length;
    for (i = 0; i < n; i++) e->Data[i] = Report[i];
    for (; i < sizeof(e->Data); i++) e->Data[i] = 0;
    Context->Diag.Count++;
    KeReleaseSpinLock(&Context->Lock, irql);
}

VOID MagicKbAclInComplete(_In_ WDFREQUEST Request, _In_ WDFIOTARGET Target,
                          _In_ PWDF_REQUEST_COMPLETION_PARAMS Params, _In_ WDFCONTEXT Context)
{
    PKB_DEVICE_CONTEXT ctx = (PKB_DEVICE_CONTEXT)Context;
    NTSTATUS status = Params->IoStatus.Status;
    struct _BRB_L2CA_ACL_TRANSFER* acl;
    PUCHAR buf;

    UNREFERENCED_PARAMETER(Target);

    if (NT_SUCCESS(status)) {
        acl = &BthRequestBrb(Request)->BrbL2caAclTransfer;
        buf = BthAclBuffer(acl);
        if (buf != NULL && acl->BufferSize >= 2 && buf[0] == BTHID_DATA_INPUT) {
            BthTrackInterrupt(&ctx->Channels, acl->ChannelHandle);
            MagicKbDiagRecord(ctx, buf + 1, acl->BufferSize - 1);
            MagicKbProcessHidReport(ctx, buf + 1, acl->BufferSize - 1);
        }
    }
    WdfRequestCompleteWithInformation(Request, status, Params->IoStatus.Information);
}

// ---------------------------------------------------------------------------
// ProcessHidReport — Report points at the report ID byte
// ---------------------------------------------------------------------------
void MagicKbProcessHidReport(_In_ PKB_DEVICE_CONTEXT Context, _Inout_ PUCHAR Report, _In_ ULONG Length)
{
    KB_SETTINGS s;
    KIRQL irql;
    UCHAR mods, newMods;
    PUCHAR keys;
    ULONG i;

    if (Report[0] == BATTERY_REPORT_ID && Length >= 3) {
        Context->BatteryLevel = Report[2];
        Context->IsCharging = (Report[1] & 0x02) ? TRUE : FALSE;
        return;
    }
    if (Report[0] != KB_INPUT_REPORT_ID || Length < KB_REPORT_MIN_LEN) return;

    KeAcquireSpinLock(&Context->Lock, &irql);
    s = Context->Settings;
    KeReleaseSpinLock(&Context->Lock, irql);

    mods = Report[1];
    newMods = 0;
    if (mods & MOD_BIT_LEFT_CTRL)   newMods |= MapModifierBit(s.mkControlLeft);
    if (mods & MOD_BIT_LEFT_SHIFT)  newMods |= MapModifierBit(s.mkShiftLeft);
    if (mods & MOD_BIT_LEFT_ALT)    newMods |= MapModifierBit(s.mkOptionLeft);
    if (mods & MOD_BIT_LEFT_GUI)    newMods |= MapModifierBit(s.mkCommandLeft);
    if (mods & MOD_BIT_RIGHT_CTRL)  newMods |= MapModifierBit(s.mkControlRight);
    if (mods & MOD_BIT_RIGHT_SHIFT) newMods |= MapModifierBit(s.mkShiftRight);
    if (mods & MOD_BIT_RIGHT_ALT)   newMods |= MapModifierBit(s.mkOptionRight);
    if (mods & MOD_BIT_RIGHT_GUI)   newMods |= MapModifierBit(s.mkCommandRight);
    Report[1] = newMods;

    keys = &Report[3];
    for (i = 0; i < KB_REPORT_MAX_KEYS; i++) {
        if (keys[i] == 0) continue;
        if (s.f13PrintScreen && keys[i] == HID_KEY_F13)      keys[i] = HID_KEY_PRINTSCREEN;
        else if (s.f14ScrollLock && keys[i] == HID_KEY_F14)  keys[i] = HID_KEY_SCROLLLOCK;
        else if (s.f15PauseBreak && keys[i] == HID_KEY_F15)  keys[i] = HID_KEY_PAUSE;
        else if (s.isoSwapKeys && s.layout == KB_LAYOUT_ISO) {
            if (keys[i] == HID_KEY_GRAVE)             keys[i] = HID_KEY_NONUS_BSLASH;
            else if (keys[i] == HID_KEY_NONUS_BSLASH) keys[i] = HID_KEY_GRAVE;
        }
    }

    // Eject key remap (lives in the consumer/fn byte, not the key array).
    if (Length > KB_EJECT_BYTE && (Report[KB_EJECT_BYTE] & KB_EJECT_BIT) &&
        s.ejectKeyUsage != EJECT_PASSTHROUGH) {
        Report[KB_EJECT_BYTE] &= (UCHAR)~KB_EJECT_BIT;   // consume the eject bit
        if (s.ejectKeyUsage != EJECT_DISABLED) {
            for (i = 0; i < KB_REPORT_MAX_KEYS; i++) {
                if (keys[i] == 0) { keys[i] = s.ejectKeyUsage; break; }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Settings — sensible defaults for a Magic Keyboard on Windows;
// the keyboard app overwrites them through IOCTL_MAGICKB_SET_SETTINGS.
// ---------------------------------------------------------------------------
NTSTATUS MagicKbReadSettings(_In_ PKB_DEVICE_CONTEXT Context)
{
    WDFKEY hKey = NULL;
    ULONG value;
    DECLARE_CONST_UNICODE_STRING(regPath, L"\\Registry\\Machine\\Software\\OpenMagic\\Driver");
    DECLARE_CONST_UNICODE_STRING(valDirect, L"DirectFKeys");
    DECLARE_CONST_UNICODE_STRING(valIso, L"IsoSwapKeys");
    DECLARE_CONST_UNICODE_STRING(valLayout, L"KeyboardLayout");

    PAGED_CODE();

    Context->Settings.directFKeys    = TRUE;
    Context->Settings.isoSwapKeys    = TRUE;
    Context->Settings.f13PrintScreen = TRUE;
    Context->Settings.f14ScrollLock  = TRUE;
    Context->Settings.f15PauseBreak  = TRUE;
    Context->Settings.mkCommandLeft  = MODMAP_CTRL_LEFT;
    Context->Settings.mkCommandRight = MODMAP_WIN_RIGHT;
    Context->Settings.mkControlLeft  = MODMAP_WIN_LEFT;
    Context->Settings.mkControlRight = MODMAP_CTRL_RIGHT;
    Context->Settings.mkOptionLeft   = MODMAP_ALT_LEFT;
    Context->Settings.mkOptionRight  = MODMAP_ALT_RIGHT;
    Context->Settings.mkShiftLeft    = MODMAP_SHIFT_LEFT;
    Context->Settings.mkShiftRight   = MODMAP_SHIFT_RIGHT;
    Context->Settings.layout         = KB_LAYOUT_ANSI;
    Context->Settings.ejectKeyUsage  = HID_KEY_PRINTSCREEN;  // Eject -> Print Screen

    if (NT_SUCCESS(WdfRegistryOpenKey(NULL, &regPath, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valDirect, &value)))
            Context->Settings.directFKeys = (BOOLEAN)value;
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valIso, &value)))
            Context->Settings.isoSwapKeys = (BOOLEAN)value;
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valLayout, &value)))
            Context->Settings.layout = (KeyboardLayoutType)value;
        WdfRegistryClose(hKey);
    }
    return STATUS_SUCCESS;
}

void MagicKbBuildRemapTable(_In_ PKB_DEVICE_CONTEXT Context)
{
    Context->RemapCount = 0;
}

static VOID ApplyWireSettings(_In_ PKB_DEVICE_CONTEXT Ctx, _In_ PKB_WIRE_SETTINGS w)
{
    KB_SETTINGS s;
    KIRQL irql;

    KeAcquireSpinLock(&Ctx->Lock, &irql);
    s = Ctx->Settings;
    KeReleaseSpinLock(&Ctx->Lock, irql);

    s.directFKeys    = w->DirectFKeys ? TRUE : FALSE;
    s.isoSwapKeys    = w->IsoSwapKeys ? TRUE : FALSE;
    s.f13PrintScreen = w->F13PrintScreen ? TRUE : FALSE;
    s.f14ScrollLock  = w->F14ScrollLock ? TRUE : FALSE;
    s.f15PauseBreak  = w->F15PauseBreak ? TRUE : FALSE;
    s.layout         = (w->Layout <= KB_LAYOUT_JIS) ? (KeyboardLayoutType)w->Layout : KB_LAYOUT_ANSI;
    s.mkShiftLeft    = ClampMod(w->MkShiftLeft,    s.mkShiftLeft);
    s.mkShiftRight   = ClampMod(w->MkShiftRight,   s.mkShiftRight);
    s.mkControlLeft  = ClampMod(w->MkControlLeft,  s.mkControlLeft);
    s.mkControlRight = ClampMod(w->MkControlRight, s.mkControlRight);
    s.mkOptionLeft   = ClampMod(w->MkOptionLeft,   s.mkOptionLeft);
    s.mkOptionRight  = ClampMod(w->MkOptionRight,  s.mkOptionRight);
    s.mkCommandLeft  = ClampMod(w->MkCommandLeft,  s.mkCommandLeft);
    s.mkCommandRight = ClampMod(w->MkCommandRight, s.mkCommandRight);
    s.ejectKeyUsage  = (UCHAR)(w->EjectKeyUsage & 0xFF);

    KeAcquireSpinLock(&Ctx->Lock, &irql);
    Ctx->Settings = s;
    KeReleaseSpinLock(&Ctx->Lock, irql);
}

// ---------------------------------------------------------------------------
// Raw PDO
// ---------------------------------------------------------------------------
NTSTATUS MagicKbCreateRawPdo(_In_ WDFDEVICE Device)
{
    NTSTATUS status;
    PKB_DEVICE_CONTEXT parentCtx = GetKbDeviceContext(Device);
    PWDFDEVICE_INIT pdoInit;
    WDFDEVICE pdoDevice;
    WDF_OBJECT_ATTRIBUTES pdoAttributes;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_DEVICE_PNP_CAPABILITIES caps;
    WCHAR instBuf[48];
    UNICODE_STRING inst;
    DECLARE_CONST_UNICODE_STRING(deviceId, L"{B28812FC-53E1-4035-9EE6-190ED0EF6025}\\MagicKeyboardRaePdo");
    DECLARE_CONST_UNICODE_STRING(desc, L"Magic Keyboard 1 Bluetooth device interface");
    DECLARE_CONST_UNICODE_STRING(location, L"Magic Keyboard");

    PAGED_CODE();

    if (!NT_SUCCESS(BthBuildPdoInstanceId(Device, instBuf, ARRAYSIZE(instBuf), &parentCtx->ProductId)))
        RtlStringCchCopyW(instBuf, ARRAYSIZE(instBuf), L"0000-1-OPENMAGIC");
    RtlInitUnicodeString(&inst, instBuf);

    pdoInit = WdfPdoInitAllocate(Device);
    if (pdoInit == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    status = WdfPdoInitAssignDeviceID(pdoInit, &deviceId);
    if (NT_SUCCESS(status)) status = WdfPdoInitAddHardwareID(pdoInit, &deviceId);
    if (NT_SUCCESS(status)) status = WdfPdoInitAssignInstanceID(pdoInit, &inst);
    if (NT_SUCCESS(status)) status = WdfPdoInitAssignRawDevice(pdoInit, &GUID_DEVCLASS_HIDCLASS);
    if (NT_SUCCESS(status)) status = WdfDeviceInitAssignSDDLString(pdoInit,
                                        &SDDL_DEVOBJ_SYS_ALL_ADM_RWX_WORLD_RWX_RES_RWX);
    if (NT_SUCCESS(status)) status = WdfPdoInitAddDeviceText(pdoInit, &desc, &location, 0x0409);
    if (!NT_SUCCESS(status)) { WdfDeviceInitFree(pdoInit); return status; }
    WdfPdoInitSetDefaultLocale(pdoInit, 0x0409);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&pdoAttributes, KB_RAW_PDO_CONTEXT);
    status = WdfDeviceCreate(&pdoInit, &pdoAttributes, &pdoDevice);
    if (!NT_SUCCESS(status)) { WdfDeviceInitFree(pdoInit); return status; }

    GetKbRawPdoContext(pdoDevice)->ParentContext = parentCtx;
    parentCtx->RawPdoDevice = pdoDevice;

    WDF_DEVICE_PNP_CAPABILITIES_INIT(&caps);
    caps.SurpriseRemovalOK = WdfTrue;
    WdfDeviceSetPnpCapabilities(pdoDevice, &caps);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoDeviceControl = MagicKbPdoIoctl;
    status = WdfIoQueueCreate(pdoDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(status)) return status;

    status = WdfDeviceCreateDeviceInterface(pdoDevice, &GUID_DEVINTERFACE_MAGICKEYBOARD_PDO, NULL);
    if (!NT_SUCCESS(status)) return status;

    return WdfFdoAddStaticChild(Device, pdoDevice);
}

VOID MagicKbPdoIoctl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                     _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                     _In_ ULONG IoControlCode)
{
    PKB_DEVICE_CONTEXT ctx = GetKbRawPdoContext(WdfIoQueueGetDevice(Queue))->ParentContext;
    NTSTATUS status;
    PVOID buf;

    UNREFERENCED_PARAMETER(OutputBufferLength);

    switch (IoControlCode) {

    case IOCTL_MAGICKB_HELLO_DRIVER:
        WdfRequestComplete(Request, STATUS_SUCCESS);
        return;

    case IOCTL_MAGICKB_GET_BATTERY:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(APPLE_BATTERY_REPORT), &buf, NULL);
        if (NT_SUCCESS(status)) {
            PAPPLE_BATTERY_REPORT bat = (PAPPLE_BATTERY_REPORT)buf;
            bat->report_id = BATTERY_REPORT_ID;
            bat->level = ctx->BatteryLevel;
            bat->charging = ctx->IsCharging ? 1 : 0;
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(APPLE_BATTERY_REPORT));
            return;
        }
        WdfRequestComplete(Request, status);
        return;

    case IOCTL_MAGICKB_GET_DIAG:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(KB_DIAG), &buf, NULL);
        if (NT_SUCCESS(status)) {
            KIRQL irql;
            KeAcquireSpinLock(&ctx->Lock, &irql);
            RtlCopyMemory(buf, &ctx->Diag, sizeof(KB_DIAG));
            KeReleaseSpinLock(&ctx->Lock, irql);
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(KB_DIAG));
            return;
        }
        WdfRequestComplete(Request, status);
        return;

    case IOCTL_MAGICKB_SET_SETTINGS:
        status = STATUS_INVALID_PARAMETER;
        if (InputBufferLength >= sizeof(KB_WIRE_SETTINGS)) {
            status = WdfRequestRetrieveInputBuffer(Request, sizeof(KB_WIRE_SETTINGS), &buf, NULL);
            if (NT_SUCCESS(status)) {
                if (((PKB_WIRE_SETTINGS)buf)->Version == KB_WIRE_VERSION)
                    ApplyWireSettings(ctx, (PKB_WIRE_SETTINGS)buf);
                else
                    status = STATUS_REVISION_MISMATCH;
            }
        }
        WdfRequestComplete(Request, status);
        return;

    default:
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
}
