#pragma once
/*
 * Shared Bluetooth L2CAP interception helpers.
 *
 * Our filters sit between HidBth.sys and the BTHENUM PDO, so the traffic we
 * see is IOCTL_INTERNAL_BTH_SUBMIT_BRB, not IOCTL_HID_*. HID input reports
 * arrive as BRB_L2CA_ACL_TRANSFER (direction IN) payloads that start with the
 * BT-HID transaction header 0xA1 (DATA | Input), followed by the report ID.
 */
#include <ntddk.h>
#include <wdf.h>
#include <bthdef.h>
#include <bthguid.h>
#include <bthioctl.h>
#include <bthddi.h>
#include <devpkey.h>
#include <ntstrsafe.h>

#define BTHID_PSM_CONTROL       0x11
#define BTHID_PSM_INTERRUPT     0x13
#define BTHID_DATA_INPUT        0xA1
#define BTHID_SET_REPORT_FEAT   0x53

typedef struct _BTH_CHANNELS {
    L2CAP_CHANNEL_HANDLE Control;
    L2CAP_CHANNEL_HANDLE Interrupt;
    L2CAP_CHANNEL_HANDLE SeenIn[2];   // channels HidBth keeps reads posted on
    BTH_ADDR             Address;
} BTH_CHANNELS, *PBTH_CHANNELS;

// When we load after the device connected, we never see the channel opens.
// HidBth keeps a read posted on both channels; once input data identifies
// the interrupt channel, the other read channel is the control channel.
static __forceinline VOID BthResolveControl(_Inout_ PBTH_CHANNELS Ch)
{
    if (Ch->Control != NULL || Ch->Interrupt == NULL) return;
    if (Ch->SeenIn[0] != NULL && Ch->SeenIn[0] != Ch->Interrupt) Ch->Control = Ch->SeenIn[0];
    else if (Ch->SeenIn[1] != NULL && Ch->SeenIn[1] != Ch->Interrupt) Ch->Control = Ch->SeenIn[1];
}

static __forceinline VOID BthTrackInRead(_Inout_ PBTH_CHANNELS Ch, _In_ L2CAP_CHANNEL_HANDLE H)
{
    if (H == NULL || H == Ch->SeenIn[0] || H == Ch->SeenIn[1]) return;
    if (Ch->SeenIn[0] == NULL) Ch->SeenIn[0] = H;
    else if (Ch->SeenIn[1] == NULL) Ch->SeenIn[1] = H;
    BthResolveControl(Ch);
}

static __forceinline VOID BthTrackInterrupt(_Inout_ PBTH_CHANNELS Ch, _In_ L2CAP_CHANNEL_HANDLE H)
{
    if (Ch->Interrupt == NULL && H != Ch->Control) Ch->Interrupt = H;
    BthResolveControl(Ch);
}

static __forceinline PBRB BthRequestBrb(_In_ WDFREQUEST Request)
{
    WDF_REQUEST_PARAMETERS p;
    WDF_REQUEST_PARAMETERS_INIT(&p);
    WdfRequestGetParameters(Request, &p);
    return (PBRB)p.Parameters.Others.Arg1;
}

static __forceinline PUCHAR BthAclBuffer(_In_ struct _BRB_L2CA_ACL_TRANSFER* Acl)
{
    if (Acl->Buffer != NULL) return (PUCHAR)Acl->Buffer;
    if (Acl->BufferMDL != NULL)
        return (PUCHAR)MmGetSystemAddressForMdlSafe(Acl->BufferMDL,
                                                    NormalPagePriority | MdlMappingNoExecute);
    return NULL;
}

// Record channel handles from a completed open. Requests carry the PSM;
// responses to device-initiated connects do not, so fall back to HID's
// connect order (control first, then interrupt).
static __forceinline BOOLEAN BthTrackOpen(_Inout_ PBTH_CHANNELS Ch, _In_ PBRB Brb)
{
    struct _BRB_L2CA_OPEN_CHANNEL* open = &Brb->BrbL2caOpenChannel;

    if (Brb->BrbHeader.Type == BRB_L2CA_OPEN_CHANNEL && open->Psm == BTHID_PSM_CONTROL) {
        Ch->Control = open->ChannelHandle;
    } else if (Brb->BrbHeader.Type == BRB_L2CA_OPEN_CHANNEL && open->Psm == BTHID_PSM_INTERRUPT) {
        Ch->Interrupt = open->ChannelHandle;
    } else if (Ch->Control == NULL) {
        Ch->Control = open->ChannelHandle;
    } else {
        Ch->Interrupt = open->ChannelHandle;
    }
    Ch->Address = open->BtAddress;
    return Ch->Interrupt == open->ChannelHandle;
}

static __forceinline VOID BthTrackClose(_Inout_ PBTH_CHANNELS Ch, _In_ PBRB Brb)
{
    L2CAP_CHANNEL_HANDLE h = Brb->BrbL2caCloseChannel.ChannelHandle;
    if (h == Ch->Control)   Ch->Control = NULL;
    if (h == Ch->Interrupt) Ch->Interrupt = NULL;
    if (h == Ch->SeenIn[0]) Ch->SeenIn[0] = NULL;
    if (h == Ch->SeenIn[1]) Ch->SeenIn[1] = NULL;
}

static __forceinline int BthHexVal(WCHAR c)
{
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    return -1;
}

// Build the raw-PDO instance ID in the form "<PID>-1-<BT MAC>", taken from
// the BTHENUM parent instance ID, e.g.
// (BTHENUM\{...}_VID&0001004C_PID&0269\7&xxxx&0&AABBCCDDEEFF_C00000000).
static NTSTATUS BthBuildPdoInstanceId(_In_ WDFDEVICE Device,
                                      _Out_writes_(Cch) PWCHAR Out, _In_ size_t Cch,
                                      _Out_ PUSHORT ProductId)
{
    WDF_DEVICE_PROPERTY_DATA prop;
    WDFMEMORY mem;
    DEVPROPTYPE type;
    PWCHAR id, pid, last, mac;
    size_t len, i;
    NTSTATUS status;
    USHORT p = 0;

    *ProductId = 0;
    WDF_DEVICE_PROPERTY_DATA_INIT(&prop, &DEVPKEY_Device_InstanceId);
    status = WdfDeviceAllocAndQueryPropertyEx(Device, &prop, NonPagedPoolNx,
                                              WDF_NO_OBJECT_ATTRIBUTES, &mem, &type);
    if (!NT_SUCCESS(status)) return status;

    id = (PWCHAR)WdfMemoryGetBuffer(mem, &len);
    len /= sizeof(WCHAR);

    pid = NULL; last = NULL;
    for (i = 0; i + 4 < len && id[i]; i++) {
        if ((id[i] == L'P' || id[i] == L'p') && (id[i+1] == L'I' || id[i+1] == L'i') &&
            (id[i+2] == L'D' || id[i+2] == L'd') && id[i+3] == L'&')
            pid = &id[i + 4];
    }
    for (i = 0; i < len && id[i]; i++)
        if (id[i] == L'&') last = &id[i];

    if (pid != NULL) {
        for (i = 0; i < 4; i++) {
            int v = BthHexVal(pid[i]);
            if (v < 0) break;
            p = (USHORT)((p << 4) | v);
        }
    }
    *ProductId = p;

    status = STATUS_NOT_FOUND;
    if (last != NULL && Cch >= 20) {
        static const WCHAR hex[] = L"0123456789ABCDEF";
        mac = last + 1;
        for (i = 0; i < 12 && BthHexVal(mac[i]) >= 0; i++) {}
        if (i == 12) {
            Out[0] = hex[(p >> 12) & 0xF];
            Out[1] = hex[(p >> 8) & 0xF];
            Out[2] = hex[(p >> 4) & 0xF];
            Out[3] = hex[p & 0xF];
            Out[4] = L'-'; Out[5] = L'1'; Out[6] = L'-';
            for (i = 0; i < 12; i++) Out[7 + i] = hex[BthHexVal(mac[i])];
            Out[19] = L'\0';
            status = STATUS_SUCCESS;
        }
    }
    WdfObjectDelete(mem);
    return status;
}
