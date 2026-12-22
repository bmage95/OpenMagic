/*
 * OpenMagic - Magic Mouse KMDF Lower Filter Driver
 *
 * Sits below HidBth.sys on the BTHENUM device and intercepts L2CAP traffic
 * (IOCTL_INTERNAL_BTH_SUBMIT_BRB), below the Bluetooth HID class driver.
 *
 *  - Tracks the HID control (PSM 0x11) and interrupt (PSM 0x13) channels.
 *  - Sends the Apple "enable multi-touch" feature report on the control channel.
 *  - Parses touch frames out of input report 0x12 (0x29 on the 2009 mouse),
 *    hands them to user mode through a raw PDO, and trims the report back to
 *    the 8 bytes the stock HID descriptor declares so pointer motion and
 *    clicks keep flowing to Windows unchanged.
 */

#include <initguid.h>
#include "magicmouse.h"

DEFINE_GUID(GUID_DEVCLASS_HIDCLASS,
    0x745a17a0, 0x74d3, 0x11d0, 0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda);

#ifndef DECLARE_CONST_UNICODE_STRING
#define DECLARE_CONST_UNICODE_STRING(_var, _string) \
    const WCHAR _var##_buffer[] = _string; \
    const UNICODE_STRING _var = { sizeof(_string) - sizeof(WCHAR), sizeof(_string), (PWCH)_var##_buffer }
#endif

#define MT_RETRY_INTERVAL_100NS  (20000000ULL)   // 2 s between enable attempts

#ifdef ALLOC_PRAGMA
#pragma alloc_text(INIT, DriverEntry)
#pragma alloc_text(PAGE, MagicMouseDeviceAdd)
#pragma alloc_text(PAGE, MagicMousePrepareHardware)
#pragma alloc_text(PAGE, MagicMouseReleaseHardware)
#pragma alloc_text(PAGE, MagicMouseCreateRawPdo)
#pragma alloc_text(PAGE, MagicMouseReadSettings)
#endif

static VOID MagicMouseScheduleMtEnable(_In_ PDEVICE_CONTEXT Ctx, _In_ LONG DelayMs);

// ---------------------------------------------------------------------------
NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;

    WDF_DRIVER_CONFIG_INIT(&config, MagicMouseDeviceAdd);
    config.DriverPoolTag = DEVICE_TAG;

    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES,
                           &config, WDF_NO_HANDLE);
}

// ---------------------------------------------------------------------------
NTSTATUS MagicMouseDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDFDEVICE device;
    PDEVICE_CONTEXT ctx;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_TIMER_CONFIG timerConfig;

    UNREFERENCED_PARAMETER(Driver);
    PAGED_CODE();

    WdfFdoInitSetFilter(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = MagicMousePrepareHardware;
    pnp.EvtDeviceReleaseHardware = MagicMouseReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, DEVICE_CONTEXT);
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) return status;

    ctx = GetDeviceContext(device);
    RtlZeroMemory(ctx, sizeof(DEVICE_CONTEXT));
    ctx->Device = device;
    ctx->IoTarget = WdfDeviceGetIoTarget(device);
    KeInitializeSpinLock(&ctx->TouchLock);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoInternalDeviceControl = MagicMouseInternalIoctl;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &ctx->DefaultQueue);
    if (!NT_SUCCESS(status)) return status;

    WDF_TIMER_CONFIG_INIT(&timerConfig, MagicMouseMtTimer);
    timerConfig.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = device;
    status = WdfTimerCreate(&timerConfig, &attrs, &ctx->MtTimer);
    if (!NT_SUCCESS(status)) return status;

    MagicMouseReadSettings(ctx);

    // Non-fatal: the filter still forwards traffic without the PDO
    MagicMouseCreateRawPdo(device);

    switch (ctx->ProductId) {
    case MM1_PID: case MM1_PID_ALT: ctx->Model = MODEL_MM1; break;
    case MM3_PID:                   ctx->Model = MODEL_MM3; break;
    default:                        ctx->Model = MODEL_MM2; break;
    }

    return STATUS_SUCCESS;
}

// ---------------------------------------------------------------------------
NTSTATUS MagicMousePrepareHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST Raw,
                                   _In_ WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(Device);
    NTSTATUS status;

    UNREFERENCED_PARAMETER(Raw);
    UNREFERENCED_PARAMETER(Translated);
    PAGED_CODE();

    status = WdfIoTargetQueryForInterface(ctx->IoTarget,
                                          &GUID_BTHDDI_PROFILE_DRIVER_INTERFACE,
                                          (PINTERFACE)&ctx->BthIf,
                                          sizeof(ctx->BthIf),
                                          BTHDDI_PROFILE_DRIVER_INTERFACE_VERSION_FOR_QI,
                                          NULL);
    ctx->BthIfValid = NT_SUCCESS(status);
    return STATUS_SUCCESS;
}

NTSTATUS MagicMouseReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST Translated)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(Device);

    UNREFERENCED_PARAMETER(Translated);
    PAGED_CODE();

    WdfTimerStop(ctx->MtTimer, TRUE);
    if (ctx->BthIfValid) {
        ctx->BthIfValid = FALSE;
        ctx->BthIf.Interface.InterfaceDereference(ctx->BthIf.Interface.Context);
    }
    return STATUS_SUCCESS;
}

// ---------------------------------------------------------------------------
// InternalIoctl — every L2CAP request HidBth sends to the Bluetooth stack
// ---------------------------------------------------------------------------
VOID MagicMouseInternalIoctl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                             _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                             _In_ ULONG IoControlCode)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(WdfIoQueueGetDevice(Queue));
    PFN_WDF_REQUEST_COMPLETION_ROUTINE routine = NULL;
    WDFCONTEXT routineCtx = ctx;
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
                routine = MagicMouseOpenComplete;
                break;
            case BRB_L2CA_CLOSE_CHANNEL:
                BthTrackClose(&ctx->Channels, brb);
                break;
            case BRB_L2CA_ACL_TRANSFER: {
                struct _BRB_L2CA_ACL_TRANSFER* acl = &brb->BrbL2caAclTransfer;
                PMM_READ_TRACK t;
                if (!(acl->TransferFlags & ACL_TRANSFER_DIRECTION_IN)) break;
                BthTrackInRead(&ctx->Channels, acl->ChannelHandle);
                if (acl->BufferSize >= MM_READ_BUFFER) break;
                t = (PMM_READ_TRACK)ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(MM_READ_TRACK), DEVICE_TAG);
                if (t == NULL) break;
                t->Ctx = ctx;
                t->OrigBuffer = acl->Buffer;
                t->OrigMdl = acl->BufferMDL;
                t->OrigSize = acl->BufferSize;
                t->OrigFlags = acl->TransferFlags;
                acl->Buffer = t->Big;
                acl->BufferMDL = NULL;
                acl->BufferSize = MM_READ_BUFFER;
                acl->TransferFlags = t->OrigFlags | ACL_SHORT_TRANSFER_OK;
                routine = MagicMouseAclInComplete;
                routineCtx = t;
                break;
            }
            default:
                break;
            }
        }
    }

    if (routine != NULL) {
        WdfRequestFormatRequestUsingCurrentType(Request);
        WdfRequestSetCompletionRoutine(Request, routine, routineCtx);
        if (!WdfRequestSend(Request, ctx->IoTarget, WDF_NO_SEND_OPTIONS)) {
            if (routine == MagicMouseAclInComplete) {
                PMM_READ_TRACK t = (PMM_READ_TRACK)routineCtx;
                struct _BRB_L2CA_ACL_TRANSFER* acl = &BthRequestBrb(Request)->BrbL2caAclTransfer;
                acl->Buffer = t->OrigBuffer;
                acl->BufferMDL = t->OrigMdl;
                acl->BufferSize = t->OrigSize;
                acl->TransferFlags = t->OrigFlags;
                ExFreePoolWithTag(t, DEVICE_TAG);
            }
            WdfRequestComplete(Request, WdfRequestGetStatus(Request));
        }
        return;
    }

    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
    if (!WdfRequestSend(Request, ctx->IoTarget, &opts))
        WdfRequestComplete(Request, WdfRequestGetStatus(Request));
}

VOID MagicMouseOpenComplete(_In_ WDFREQUEST Request, _In_ WDFIOTARGET Target,
                            _In_ PWDF_REQUEST_COMPLETION_PARAMS Params, _In_ WDFCONTEXT Context)
{
    PDEVICE_CONTEXT ctx = (PDEVICE_CONTEXT)Context;
    NTSTATUS status = Params->IoStatus.Status;

    UNREFERENCED_PARAMETER(Target);

    if (NT_SUCCESS(status)) {
        if (BthTrackOpen(&ctx->Channels, BthRequestBrb(Request))) {
            // Interrupt channel is up: the HID connection is live
            ctx->MtLastSend = 0;
            MagicMouseScheduleMtEnable(ctx, 500);
        }
    }
    WdfRequestCompleteWithInformation(Request, status, Params->IoStatus.Information);
}

VOID MagicMouseAclInComplete(_In_ WDFREQUEST Request, _In_ WDFIOTARGET Target,
                             _In_ PWDF_REQUEST_COMPLETION_PARAMS Params, _In_ WDFCONTEXT Context)
{
    PMM_READ_TRACK t = (PMM_READ_TRACK)Context;
    PDEVICE_CONTEXT ctx = t->Ctx;
    NTSTATUS status = Params->IoStatus.Status;
    struct _BRB_L2CA_ACL_TRANSFER* acl = &BthRequestBrb(Request)->BrbL2caAclTransfer;
    PUCHAR data = t->Big;
    PUCHAR dest;
    ULONG got, deliver;

    UNREFERENCED_PARAMETER(Target);

    got = NT_SUCCESS(status) ? acl->BufferSize : 0;
    if (got > MM_READ_BUFFER) got = MM_READ_BUFFER;

    if (NT_SUCCESS(status)) {
        if (ctx->Channels.Address == 0) ctx->Channels.Address = acl->BtAddress;

        {
            MM_DIAG_ENTRY* e = &ctx->Diag.E[ctx->Diag.Count % MM_DIAG_RING];
            ULONG k;
            e->Channel = (acl->ChannelHandle == ctx->Channels.Interrupt) ? 1 :
                         (acl->ChannelHandle == ctx->Channels.Control) ? 2 : 0;
            e->BufferSize = got;
            e->Remaining = t->OrigSize;
            e->Information = (ULONG)Params->IoStatus.Information;
            for (k = 0; k < sizeof(e->Data); k++) e->Data[k] = (k < got) ? data[k] : 0;
            ctx->Diag.Count++;
        }

        // A stray tail of a split report on the interrupt channel: never give
        // it to HidBth. Post the read again and wait for the next real report.
        if (got > 0 && data[0] != BTHID_DATA_INPUT &&
            ctx->Channels.Interrupt != NULL && acl->ChannelHandle == ctx->Channels.Interrupt) {
            acl->Buffer = t->Big;
            acl->BufferMDL = NULL;
            acl->BufferSize = MM_READ_BUFFER;
            acl->TransferFlags = t->OrigFlags | ACL_SHORT_TRANSFER_OK;
            WdfRequestFormatRequestUsingCurrentType(Request);
            WdfRequestSetCompletionRoutine(Request, MagicMouseAclInComplete, t);
            if (WdfRequestSend(Request, ctx->IoTarget, WDF_NO_SEND_OPTIONS)) return;
            status = WdfRequestGetStatus(Request);
            got = 0;
        }
    }

    deliver = got;
    if (NT_SUCCESS(status) && got >= 2 && data[0] == BTHID_DATA_INPUT) {
        BthTrackInterrupt(&ctx->Channels, acl->ChannelHandle);
        if (MagicMouseProcessReport(ctx, data + 1, got - 1)) {
            deliver = 1 + MM2_PLAIN_REPORT_LEN;
            ctx->Diag.Trimmed++;
        }
    }
    if (deliver > t->OrigSize) deliver = t->OrigSize;

    // Hand HidBth its own buffer back with the (clean) report copied in
    acl->Buffer = t->OrigBuffer;
    acl->BufferMDL = t->OrigMdl;
    acl->TransferFlags = t->OrigFlags;
    acl->BufferSize = deliver;
    if (deliver > 0) {
        dest = BthAclBuffer(acl);
        if (dest != NULL) RtlCopyMemory(dest, data, deliver);
        else { acl->BufferSize = 0; status = STATUS_INSUFFICIENT_RESOURCES; }
    }
    ExFreePoolWithTag(t, DEVICE_TAG);

    WdfRequestCompleteWithInformation(Request, status, Params->IoStatus.Information);
}

// ---------------------------------------------------------------------------
// Touch parsing (byte layout from Linux hid-magicmouse.c)
// ---------------------------------------------------------------------------
static VOID ParseTouch(_In_reads_(8) PUCHAR t, _Out_ PAPPLE_TOUCH_POINT p)
{
    p->id          = (UCHAR)(((t[6] << 2) | (t[5] >> 6)) & 0x0F);
    p->x           = (SHORT)((LONG)(((ULONG)t[1] << 28) | ((ULONG)t[0] << 20)) >> 20);
    p->y           = (SHORT)-((LONG)(((ULONG)t[2] << 24) | ((ULONG)t[1] << 16)) >> 20);
    p->size        = (SHORT)(t[5] & 0x3F);
    p->orientation = (SHORT)((t[6] >> 2) - 32);
    p->major_axis  = t[3];
    p->minor_axis  = t[4];
    p->state       = (UCHAR)(t[7] & 0xF0);
}

static VOID PublishFrame(_In_ PDEVICE_CONTEXT Ctx, _In_ UCHAR ReportId, _In_ UCHAR Buttons,
                         _In_ SHORT Dx, _In_ SHORT Dy,
                         _In_reads_(Count * 8) PUCHAR Touches, _In_ ULONG Count)
{
    KIRQL irql;
    ULONG i;

    if (Count > MAX_TOUCHES) Count = MAX_TOUCHES;

    Ctx->Diag.Frames++;
    KeAcquireSpinLock(&Ctx->TouchLock, &irql);
    Ctx->Frame.report_id = ReportId;
    Ctx->Frame.button = Buttons;
    Ctx->Frame.touch_count = (UCHAR)Count;
    Ctx->Frame.sequence++;
    Ctx->Frame.mouse_dx = Dx;
    Ctx->Frame.mouse_dy = Dy;
    for (i = 0; i < Count; i++) ParseTouch(Touches + i * 8, &Ctx->Frame.touches[i]);
    KeReleaseSpinLock(&Ctx->TouchLock, irql);

    MagicMouseNotifyUserMode(Ctx);
}

// Returns TRUE when the report must be trimmed to MM2_PLAIN_REPORT_LEN
BOOLEAN MagicMouseProcessReport(_In_ PDEVICE_CONTEXT Ctx, _In_reads_(Length) PUCHAR r, _In_ ULONG Length)
{
    switch (r[0]) {

    case MM2_TOUCH_REPORT_ID:
        if (Length <= MM2_PLAIN_REPORT_LEN) {
            // Multi-touch is off (fresh connect or device reset): turn it on
            MagicMouseScheduleMtEnable(Ctx, 0);
            return FALSE;
        }
        if (Length >= 14) {
            PublishFrame(Ctx, r[0], r[1],
                         (SHORT)(r[2] | (r[3] << 8)), (SHORT)(r[4] | (r[5] << 8)),
                         r + 14, (Length - 14) / 8);
        }
        // Anything longer than the declared 8 bytes must be trimmed or
        // HidClass drops it and the pointer stops.
        return TRUE;

    case MM1_TOUCH_REPORT_ID:
        if (Length >= 6 && ((Length - 6) % 8) == 0)
            PublishFrame(Ctx, r[0], r[3], 0, 0, r + 6, (Length - 6) / 8);
        return FALSE;

    case BATTERY_REPORT_ID:
        if (Length >= 3) {
            Ctx->BatteryLevel = r[2];
            Ctx->IsCharging = (r[1] & 0x02) ? TRUE : FALSE;
        }
        return FALSE;

    default:
        return FALSE;
    }
}

// ---------------------------------------------------------------------------
// Multi-touch enable: SET_REPORT(Feature) on the control channel
//   Magic Mouse 2/3: F1 02 01     Magic Mouse 1: D7 01
// ---------------------------------------------------------------------------
static VOID MagicMouseScheduleMtEnable(_In_ PDEVICE_CONTEXT Ctx, _In_ LONG DelayMs)
{
    ULONGLONG now = KeQueryInterruptTime();

    if (!Ctx->BthIfValid) return;
    if (Ctx->MtLastSend != 0 && now - Ctx->MtLastSend < MT_RETRY_INTERVAL_100NS) return;
    if (InterlockedCompareExchange(&Ctx->MtSendPending, 1, 0) != 0) return;

    WdfTimerStart(Ctx->MtTimer, WDF_REL_TIMEOUT_IN_MS(DelayMs > 0 ? DelayMs : 1));
}

VOID MagicMouseMtTimer(_In_ WDFTIMER Timer)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext((WDFDEVICE)WdfTimerGetParentObject(Timer));
    struct _BRB_L2CA_ACL_TRANSFER* acl;
    PBRB brb = NULL;
    WDFREQUEST req = NULL;
    WDFMEMORY mem;
    WDF_OBJECT_ATTRIBUTES attrs;
    NTSTATUS status;
    ULONG n;

    ctx->MtLastSend = KeQueryInterruptTime();

    if (!ctx->BthIfValid || ctx->Channels.Control == NULL) goto Fail;

    brb = ctx->BthIf.BthAllocateBrb(BRB_L2CA_ACL_TRANSFER, DEVICE_TAG);
    if (brb == NULL) goto Fail;

    ctx->MtBuffer[0] = BTHID_SET_REPORT_FEAT;
    if (ctx->Model == MODEL_MM1) {
        ctx->MtBuffer[1] = 0xD7; ctx->MtBuffer[2] = 0x01; n = 3;
    } else {
        ctx->MtBuffer[1] = 0xF1; ctx->MtBuffer[2] = 0x02; ctx->MtBuffer[3] = 0x01; n = 4;
    }

    acl = &brb->BrbL2caAclTransfer;
    acl->BtAddress = ctx->Channels.Address;
    acl->ChannelHandle = ctx->Channels.Control;
    acl->TransferFlags = 0;   // direction OUT
    acl->BufferSize = n;
    acl->Buffer = ctx->MtBuffer;

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = ctx->Device;
    status = WdfRequestCreate(&attrs, ctx->IoTarget, &req);
    if (!NT_SUCCESS(status)) { req = NULL; goto Fail; }

    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = req;
    status = WdfMemoryCreatePreallocated(&attrs, brb, sizeof(*acl), &mem);
    if (!NT_SUCCESS(status)) goto Fail;

    status = WdfIoTargetFormatRequestForInternalIoctlOthers(ctx->IoTarget, req,
                IOCTL_INTERNAL_BTH_SUBMIT_BRB, mem, NULL, NULL, NULL, NULL, NULL);
    if (!NT_SUCCESS(status)) goto Fail;

    WdfRequestSetCompletionRoutine(req, MagicMouseMtSendComplete, brb);
    ctx->Diag.MtSends++;
    if (WdfRequestSend(req, ctx->IoTarget, WDF_NO_SEND_OPTIONS)) return;

Fail:
    if (req != NULL) WdfObjectDelete(req);
    if (brb != NULL) ctx->BthIf.BthFreeBrb(brb);
    InterlockedExchange(&ctx->MtSendPending, 0);
}

VOID MagicMouseMtSendComplete(_In_ WDFREQUEST Request, _In_ WDFIOTARGET Target,
                              _In_ PWDF_REQUEST_COMPLETION_PARAMS Params, _In_ WDFCONTEXT Context)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(WdfIoTargetGetDevice(Target));

    ctx->Diag.MtLastStatus = Params->IoStatus.Status;
    ctx->BthIf.BthFreeBrb((PBRB)Context);
    WdfObjectDelete(Request);
    InterlockedExchange(&ctx->MtSendPending, 0);
}

// ---------------------------------------------------------------------------
// User-mode delivery: complete every parked GET_TOUCH_DATA with the new frame
// ---------------------------------------------------------------------------
VOID MagicMouseNotifyUserMode(_In_ PDEVICE_CONTEXT Ctx)
{
    WDFREQUEST request;
    PVOID out;
    KIRQL irql;

    if (Ctx->PendingReads == NULL) return;

    while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->PendingReads, &request))) {
        if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(request, sizeof(MM2_TOUCH_REPORT), &out, NULL))) {
            KeAcquireSpinLock(&Ctx->TouchLock, &irql);
            RtlCopyMemory(out, &Ctx->Frame, sizeof(MM2_TOUCH_REPORT));
            KeReleaseSpinLock(&Ctx->TouchLock, irql);
            WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(MM2_TOUCH_REPORT));
        } else {
            WdfRequestComplete(request, STATUS_BUFFER_TOO_SMALL);
        }
    }
}

// ---------------------------------------------------------------------------
// Raw PDO — user-mode gesture engine and battery queries
// ---------------------------------------------------------------------------
NTSTATUS MagicMouseCreateRawPdo(_In_ WDFDEVICE Device)
{
    NTSTATUS status;
    PDEVICE_CONTEXT parentCtx = GetDeviceContext(Device);
    PWDFDEVICE_INIT pdoInit;
    WDFDEVICE pdoDevice;
    WDF_OBJECT_ATTRIBUTES pdoAttributes;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_DEVICE_PNP_CAPABILITIES caps;
    WCHAR instBuf[48];
    WCHAR descBuf[64];
    UNICODE_STRING inst, desc;
    DECLARE_CONST_UNICODE_STRING(deviceId, L"{7D55502A-2C87-441F-9993-0761990E0C7A}\\MagicMouseRawPdo");
    DECLARE_CONST_UNICODE_STRING(location, L"Magic Mouse");

    PAGED_CODE();

    if (!NT_SUCCESS(BthBuildPdoInstanceId(Device, instBuf, ARRAYSIZE(instBuf), &parentCtx->ProductId)))
        RtlStringCchCopyW(instBuf, ARRAYSIZE(instBuf), L"0000-1-OPENMAGIC");
    RtlInitUnicodeString(&inst, instBuf);

    RtlStringCchCopyW(descBuf, ARRAYSIZE(descBuf),
        (parentCtx->ProductId == MM1_PID || parentCtx->ProductId == MM1_PID_ALT) ?
            L"Magic Mouse 1 Bluetooth device interface" :
        (parentCtx->ProductId == MM3_PID) ?
            L"Magic Mouse 3 Bluetooth device interface" :
            L"Magic Mouse 2 Bluetooth device interface");
    RtlInitUnicodeString(&desc, descBuf);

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

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&pdoAttributes, RAW_PDO_CONTEXT);
    status = WdfDeviceCreate(&pdoInit, &pdoAttributes, &pdoDevice);
    if (!NT_SUCCESS(status)) { WdfDeviceInitFree(pdoInit); return status; }

    GetRawPdoContext(pdoDevice)->ParentContext = parentCtx;
    parentCtx->RawPdoDevice = pdoDevice;

    WDF_DEVICE_PNP_CAPABILITIES_INIT(&caps);
    caps.SurpriseRemovalOK = WdfTrue;
    WdfDeviceSetPnpCapabilities(pdoDevice, &caps);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoDeviceControl = MagicMousePdoIoctl;
    status = WdfIoQueueCreate(pdoDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchManual);
    status = WdfIoQueueCreate(pdoDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &parentCtx->PendingReads);
    if (!NT_SUCCESS(status)) return status;

    status = WdfDeviceCreateDeviceInterface(pdoDevice, &GUID_DEVINTERFACE_MAGICMOUSE_PDO, NULL);
    if (!NT_SUCCESS(status)) return status;

    return WdfFdoAddStaticChild(Device, pdoDevice);
}

VOID MagicMousePdoIoctl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                        _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                        _In_ ULONG IoControlCode)
{
    PDEVICE_CONTEXT ctx = GetRawPdoContext(WdfIoQueueGetDevice(Queue))->ParentContext;
    NTSTATUS status;
    PVOID buf;

    switch (IoControlCode) {

    case IOCTL_MAGICMOUSE_HELLO_DRIVER:
        // A gesture client is attached: make sure touch data is flowing
        ctx->MtLastSend = 0;
        MagicMouseScheduleMtEnable(ctx, 0);
        WdfRequestComplete(Request, STATUS_SUCCESS);
        return;

    case IOCTL_MAGICMOUSE_GET_TOUCH_DATA:
        if (OutputBufferLength < sizeof(MM2_TOUCH_REPORT)) {
            WdfRequestComplete(Request, STATUS_BUFFER_TOO_SMALL);
            return;
        }
        status = WdfRequestForwardToIoQueue(Request, ctx->PendingReads);
        if (!NT_SUCCESS(status)) WdfRequestComplete(Request, status);
        return;

    case IOCTL_MAGICMOUSE_GET_BATTERY:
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

    case IOCTL_MAGICMOUSE_GET_DIAG:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(MM_DIAG), &buf, NULL);
        if (NT_SUCCESS(status)) {
            ctx->Diag.HaveControl = ctx->Channels.Control != NULL;
            ctx->Diag.HaveInterrupt = ctx->Channels.Interrupt != NULL;
            ctx->Diag.BthIfValid = ctx->BthIfValid;
            RtlCopyMemory(buf, &ctx->Diag, sizeof(MM_DIAG));
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(MM_DIAG));
            return;
        }
        WdfRequestComplete(Request, status);
        return;

    case IOCTL_MAGICMOUSE_SET_SETTINGS:
        status = STATUS_BUFFER_TOO_SMALL;
        if (InputBufferLength >= sizeof(MOUSE_DRIVER_SETTINGS)) {
            status = WdfRequestRetrieveInputBuffer(Request, sizeof(MOUSE_DRIVER_SETTINGS), &buf, NULL);
            if (NT_SUCCESS(status)) RtlCopyMemory(&ctx->Settings, buf, sizeof(MOUSE_DRIVER_SETTINGS));
        }
        WdfRequestComplete(Request, status);
        return;

    default:
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }
}

// ---------------------------------------------------------------------------
NTSTATUS MagicMouseReadSettings(_In_ PDEVICE_CONTEXT Context)
{
    WDFKEY hKey = NULL;
    ULONG value;
    DECLARE_CONST_UNICODE_STRING(regPath, L"\\Registry\\Machine\\Software\\OpenMagic\\Driver");
    DECLARE_CONST_UNICODE_STRING(valDirectSdp, L"BthDirectSdp");
    DECLARE_CONST_UNICODE_STRING(valSmooth, L"BthSmoothScrolling");
    DECLARE_CONST_UNICODE_STRING(valKeepAlive, L"BthKeepAlive");
    DECLARE_CONST_UNICODE_STRING(valKeepAlivePeriod, L"BthKeepAlivePeriod");

    PAGED_CODE();

    Context->Settings.BthDirectSdp = TRUE;
    Context->Settings.BthSmoothScrolling = TRUE;
    Context->Settings.BthKeepAlive = FALSE;
    Context->Settings.BthKeepAlivePeriod = 2000;

    if (NT_SUCCESS(WdfRegistryOpenKey(NULL, &regPath, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valDirectSdp, &value)))
            Context->Settings.BthDirectSdp = (BOOLEAN)value;
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valSmooth, &value)))
            Context->Settings.BthSmoothScrolling = (BOOLEAN)value;
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valKeepAlive, &value)))
            Context->Settings.BthKeepAlive = (BOOLEAN)value;
        if (NT_SUCCESS(WdfRegistryQueryULong(hKey, &valKeepAlivePeriod, &value)))
            Context->Settings.BthKeepAlivePeriod = value;
        WdfRegistryClose(hKey);
    }
    return STATUS_SUCCESS;
}
