#pragma once
#include <windows.h>

#define SERVICE_NAME          L"OpenMagicService"
#define SERVICE_DISPLAY_NAME  L"OpenMagic Service"

// Named pipes for service <-> app IPC
#define PIPE_MOUSE      L"\\\\.\\pipe\\OpenMagic_MM"
#define PIPE_KEYBOARD   L"\\\\.\\pipe\\OpenMagic_MK"
#define PIPE_TRACKPAD   L"\\\\.\\pipe\\OpenMagic_MT"

#define PIPE_BUFFER_SIZE  4096

// IPC message types
typedef enum {
    MSG_HELLO = 0,
    MSG_SETTINGS_CHANGED,
    MSG_DEVICE_CONNECTED,
    MSG_DEVICE_DISCONNECTED,
    MSG_BATTERY_UPDATE,
    MSG_GESTURE_EVENT,
    MSG_KEY_EVENT,
    MSG_SHUTDOWN
} IpcMessageType;

// IPC message header
#pragma pack(push, 1)
typedef struct {
    ULONG  size;
    ULONG  type;    // IpcMessageType
    ULONG  deviceId;
} IPC_HEADER;

typedef struct {
    IPC_HEADER header;
    BYTE       data[PIPE_BUFFER_SIZE - sizeof(IPC_HEADER)];
} IPC_MESSAGE;
#pragma pack(pop)

// Pipe server context
typedef struct {
    HANDLE   pipeHandle;
    HANDLE   thread;
    BOOL     running;
    LPCWSTR  pipeName;
} PipeServer;

// Service functions
void WINAPI ServiceMain(DWORD argc, LPWSTR* argv);
void WINAPI ServiceCtrlHandler(DWORD ctrlCode);
DWORD WINAPI PipeServerThread(LPVOID param);
DWORD WINAPI PipeClientThread(LPVOID param);
BOOL  InitializePipeServers(void);
void  ShutdownPipeServers(void);
